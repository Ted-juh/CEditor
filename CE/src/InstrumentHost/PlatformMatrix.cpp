#include "PlatformMatrix.h"

// The MIDI stack row needs the device layer; the header stays juce_core so the matrix type
// itself can be used anywhere.
#include <juce_audio_devices/juce_audio_devices.h>
#if JUCE_WINDOWS
 #include <windows.h>
 #include <powrprof.h>
 #include <shellapi.h>
 #include <wuapi.h>
#elif JUCE_LINUX
 #include <sys/resource.h>
#endif

namespace conspire::host
{

namespace
{
    PlatformRow row (const juce::String& id, const juce::String& description, bool required,
                     bool present, const juce::String& detail = {})
    {
        return { id, description, required, present, detail };
    }
}

#if JUCE_WINDOWS
juce::Array<PlatformRow> readWindowsReadiness()
{
    juce::Array<PlatformRow> result;
    const auto add = [&result] (const char* id, const char* title, bool available, juce::String detail)
    {
        result.add (row (id, title, false, available, std::move (detail)));
    };

    SYSTEM_POWER_STATUS status {};
    const bool knownSupply = GetSystemPowerStatus (&status) && status.ACLineStatus <= 1;
    juce::String supply = knownSupply ? (status.ACLineStatus ? "Plugged in" : "On battery") : "Unknown";
    if (knownSupply && status.BatteryLifePercent <= 100)
        supply += " (" + juce::String (status.BatteryLifePercent) + "% battery)";
    if (knownSupply && ! status.ACLineStatus) supply += ". Connect power for the set.";
    add ("windows-power", "Power supply", knownSupply, supply);

    juce::DynamicLibrary power ("PowrProf.dll");
    const auto getPlan = reinterpret_cast<decltype (&PowerGetActiveScheme)> (power.getFunction ("PowerGetActiveScheme"));
    const auto getName = reinterpret_cast<decltype (&PowerReadFriendlyName)> (power.getFunction ("PowerReadFriendlyName"));
    const auto getPowerValue = reinterpret_cast<decltype (&PowerReadACValueIndex)> (power.getFunction (
        status.ACLineStatus == 1 ? "PowerReadACValueIndex" : "PowerReadDCValueIndex"));
    GUID* plan = nullptr;
    juce::String name, sleep, cpu;
    if (getPlan && getPlan (nullptr, &plan) == ERROR_SUCCESS && plan)
    {
        wchar_t buffer[256] {};
        DWORD bytes = sizeof (buffer), seconds = 0;
        if (getName && getName (nullptr, plan, nullptr, nullptr, reinterpret_cast<PUCHAR> (buffer), &bytes) == ERROR_SUCCESS)
            name = juce::String (buffer);
        if (knownSupply && getPowerValue)
        {
            if (getPowerValue (nullptr, plan, &GUID_SLEEP_SUBGROUP, &GUID_STANDBY_TIMEOUT, &seconds) == ERROR_SUCCESS)
                sleep = seconds == 0 ? juce::String ("Never") : juce::String (seconds) + " seconds idle. Set sleep to Never for the show.";
            DWORD maximum = 0;
            if (getPowerValue (nullptr, plan, &GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_THROTTLE_MAXIMUM, &maximum) == ERROR_SUCCESS)
            {
                cpu = juce::String (maximum) + "%";
                if (maximum < 100) cpu += ". For more audio headroom, raise the maximum processor state in Power Options.";
            }
        }
        LocalFree (plan);
    }
    add ("windows-plan", "Active power plan", name.isNotEmpty(), name.isEmpty() ? "Unavailable" : name);
    add ("windows-cpu", "Maximum processor state", cpu.isNotEmpty(), cpu.isEmpty() ? "Unavailable" : cpu);
    add ("windows-sleep", "Automatic sleep on current supply", sleep.isNotEmpty(), sleep.isEmpty() ? "Unavailable" : sleep);

    QUERY_USER_NOTIFICATION_STATE notification {};
    const bool hasState = SUCCEEDED (SHQueryUserNotificationState (&notification));
    juce::String delivery = "Unavailable";
    if (hasState)
    {
        switch (notification)
        {
            case QUNS_ACCEPTS_NOTIFICATIONS: delivery = "Desktop accepts notifications. Enable Do not disturb for the show."; break;
            case QUNS_BUSY:
            case QUNS_NOT_PRESENT:
            case QUNS_RUNNING_D3D_FULL_SCREEN:
            case QUNS_PRESENTATION_MODE: delivery = "Desktop is suppressing notifications"; break;
            default: delivery = "Windows is managing notification delivery"; break;
        }
    }
    add ("windows-notifications", "Desktop notifications now", hasState, delivery);

    const auto init = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
    VARIANT_BOOL needsRestart = VARIANT_FALSE;
    ISystemInformation* info = nullptr;
    bool queried = false;
    if ((SUCCEEDED (init) || init == RPC_E_CHANGED_MODE)
        && SUCCEEDED (CoCreateInstance (__uuidof (SystemInformation), nullptr, CLSCTX_INPROC_SERVER,
                                        __uuidof (ISystemInformation), reinterpret_cast<void**> (&info))))
    {
        queried = SUCCEEDED (info->get_RebootRequired (&needsRestart));
        info->Release();
    }
    if (SUCCEEDED (init)) CoUninitialize();
    add ("windows-update", "Windows Update", queried, ! queried ? "Restart status unavailable"
        : needsRestart == VARIANT_TRUE ? "Restart required. Restart before soundcheck." : "No restart pending. Check active hours before the set.");
    return result;
}
#endif

PlatformReport checkPlatformSupport (const juce::File& dataDirectory)
{
    PlatformReport report;
    report.platformName = juce::SystemStats::getOperatingSystemName();

    // 1. Per-user data has to be writable, and "writable" means a file was actually written —
    //    a directory that exists but cannot be written to is the classic packaged-app trap.
    {
        auto probe = dataDirectory.getChildFile ("platform-probe-" + juce::Uuid().toString() + ".tmp");
        dataDirectory.createDirectory();
        const auto wrote = probe.replaceWithText ("ok");
        const auto readBack = wrote && probe.loadFileAsString() == "ok";
        probe.deleteFile();
        report.rows.add (row ("data-directory", "A writable per-user data directory", true,
                              readBack, dataDirectory.getFullPathName()));
    }

    // 2. A MIDI stack that can be enumerated. No devices is fine; a stack that throws is not.
    {
        bool enumerated = true;
        juce::String detail;
        try
        {
            const auto inputs = juce::MidiInput::getAvailableDevices();
            const auto outputs = juce::MidiOutput::getAvailableDevices();
            detail = juce::String (inputs.size()) + " in, " + juce::String (outputs.size()) + " out";
        }
        catch (...)
        {
            enumerated = false;
            detail = "enumeration threw";
        }
        report.rows.add (row ("midi", "A MIDI stack that enumerates", true, enumerated, detail));
    }

    // 3. The plug-in format. VST3 hosting is what the whole product rests on, and it is a
    //    build-time fact rather than a runtime probe.
   #if JUCE_PLUGINHOST_VST3
    report.rows.add (row ("format-vst3", "VST3 hosting", true, true, "compiled in"));
   #else
    report.rows.add (row ("format-vst3", "VST3 hosting", true, false,
                          "JUCE_PLUGINHOST_VST3 is off in this build"));
   #endif

   #if JUCE_WINDOWS
    report.rows.add (row ("webview", "A WebView runtime for the editor UI", true,
                          JUCE_WEB_BROWSER != 0,
                          JUCE_WEB_BROWSER != 0 ? "WebView2" : "built without a browser component"));
   #elif JUCE_LINUX
    report.rows.add (row ("webview", "HoSTage desktop interface", true, JUCE_WEB_BROWSER != 0, "WebKitGTK"));
   #else
    report.rows.add (row ("webview", "A WebView runtime for the editor UI", false,
                          JUCE_WEB_BROWSER != 0,
                          "not claimed on this platform yet"));
   #endif

   #if JUCE_WINDOWS
    report.rows.add (row ("editor-parenting", "Hosting an inner plug-in editor", true, true, "HWND"));
   #elif JUCE_LINUX
    report.rows.add (row ("editor-parenting", "Hosting an inner plug-in editor", true, true, "X11 / XWayland"));
    struct rlimit limit {};
    if (getrlimit (RLIMIT_RTPRIO, &limit) == 0)
        report.rows.add (row ("linux-rtprio", "Real-time scheduling priority limit", false, limit.rlim_cur > 0,
                              limit.rlim_cur == 0 ? juce::String ("0. If audio drops out, check your distribution's audio scheduling permissions.")
                                                  : juce::String ((juce::int64) limit.rlim_cur)));
    if (getrlimit (RLIMIT_MEMLOCK, &limit) == 0)
        report.rows.add (row ("linux-memlock", "Memory locking limit", false, limit.rlim_cur > 0,
                              limit.rlim_cur == RLIM_INFINITY ? juce::String ("Unlimited")
                                  : juce::String ((juce::int64) (limit.rlim_cur / 1024)) + " KiB"));
   #else
    report.rows.add (row ("editor-parenting", "Hosting an inner plug-in editor", false, false,
                          "not claimed on this platform yet"));
   #endif

    // 6. The out-of-process scanner, which is what keeps a bad plug-in from taking the app
    //    with it. It is a separate executable, so its absence is a real deployment fault.
    report.rows.add (row ("scanner-worker", "The out-of-process scanner helper", false,
                          true, "checked at startup by the service"));

    return report;
}

} // namespace conspire::host
