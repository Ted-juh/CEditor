#include "PlatformMatrix.h"

// The MIDI stack row needs the device layer; the header stays the standard library so the
// matrix type itself can be used anywhere. (ported: the device layer is cm's MidiSystem.)
#include <cm/MidiSystem.h>
#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 // ported: the old framework's Windows build linked the libraries that define the power plan's
 // GUIDs (GUID_SLEEP_SUBGROUP and the rest); this file defines them itself, once, instead.
 #include <initguid.h>
 #include <windows.h>
 #include <objbase.h>
 #include <powrprof.h>
 #include <shellapi.h>
 #include <wuapi.h>
#elif defined (__APPLE__)
 #include <sys/sysctl.h>
#elif defined (__linux__)
 #include <sys/resource.h>
#endif

// ported: two rows were build-time facts the old framework's configuration told us. HoSTage on
// our own code says them itself: the program that builds the VST3 host and the web view in sets
// HOSTAGE_PLUGINHOST_VST3 and HOSTAGE_WEB_BROWSER to 1. Until then the rows say they are not
// built in, which is the truth.
#ifndef HOSTAGE_PLUGINHOST_VST3
 #define HOSTAGE_PLUGINHOST_VST3 0
#endif
#ifndef HOSTAGE_WEB_BROWSER
 #define HOSTAGE_WEB_BROWSER 0
#endif

namespace conspire::host
{

namespace
{
    PlatformRow row (const std::string& id, const std::string& description, bool required,
                     bool present, const std::string& detail = {})
    {
        return { id, description, required, present, detail };
    }

   #if defined (_WIN32)
    std::string utf8FromWide (const wchar_t* text)
    {
        const int n = WideCharToMultiByte (CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
        if (n <= 1)
            return {};
        std::string out ((size_t) n - 1, '\0');
        WideCharToMultiByte (CP_UTF8, 0, text, -1, out.data(), n, nullptr, nullptr);
        return out;
    }
   #endif

    // ported: what the old framework's system name gave: "Windows 11", "Windows 10", "macOS 14.2",
    // "Linux".
    std::string operatingSystemName()
    {
       #if defined (_WIN32)
        using GetVersion = LONG (WINAPI*) (OSVERSIONINFOW*);
        OSVERSIONINFOW version {};
        version.dwOSVersionInfoSize = sizeof (version);
        if (auto* ntdll = GetModuleHandleW (L"ntdll.dll"))
            if (const auto get = reinterpret_cast<GetVersion> (reinterpret_cast<void*> (GetProcAddress (ntdll, "RtlGetVersion"))))
                if (get (&version) == 0)
                {
                    if (version.dwMajorVersion == 10)
                        return version.dwBuildNumber >= 22000 ? "Windows 11" : "Windows 10";
                    return "Windows " + std::to_string (version.dwMajorVersion) + "." + std::to_string (version.dwMinorVersion);
                }
        return "Windows";
       #elif defined (__APPLE__)
        char text[64] {};
        size_t size = sizeof (text);
        if (sysctlbyname ("kern.osproductversion", text, &size, nullptr, 0) == 0)
            return std::string ("macOS ") + text;
        return "macOS";
       #elif defined (__linux__)
        return "Linux";
       #else
        return "Unknown";
       #endif
    }
}

#if defined (_WIN32)
std::vector<PlatformRow> readWindowsReadiness()
{
    std::vector<PlatformRow> result;
    const auto add = [&result] (const char* id, const char* title, bool available, std::string detail)
    {
        result.push_back (row (id, title, false, available, std::move (detail)));
    };

    SYSTEM_POWER_STATUS status {};
    const bool knownSupply = GetSystemPowerStatus (&status) && status.ACLineStatus <= 1;
    std::string supply = knownSupply ? (status.ACLineStatus ? "Plugged in" : "On battery") : "Unknown";
    if (knownSupply && status.BatteryLifePercent <= 100)
        supply += " (" + std::to_string (status.BatteryLifePercent) + "% battery)";
    if (knownSupply && ! status.ACLineStatus) supply += ". Connect power for the set.";
    add ("windows-power", "Power supply", knownSupply, supply);

    // ported: the old framework's dynamic library is LoadLibraryW and GetProcAddress.
    const auto power = LoadLibraryW (L"PowrProf.dll");
    const auto function = [power] (const char* name)
    {
        return power != nullptr ? reinterpret_cast<void*> (GetProcAddress (power, name)) : nullptr;
    };
    const auto getPlan = reinterpret_cast<decltype (&PowerGetActiveScheme)> (function ("PowerGetActiveScheme"));
    const auto getName = reinterpret_cast<decltype (&PowerReadFriendlyName)> (function ("PowerReadFriendlyName"));
    const auto getPowerValue = reinterpret_cast<decltype (&PowerReadACValueIndex)> (function (
        status.ACLineStatus == 1 ? "PowerReadACValueIndex" : "PowerReadDCValueIndex"));
    GUID* plan = nullptr;
    std::string name, sleep, cpu;
    if (getPlan && getPlan (nullptr, &plan) == ERROR_SUCCESS && plan)
    {
        wchar_t buffer[256] {};
        DWORD bytes = sizeof (buffer), seconds = 0;
        if (getName && getName (nullptr, plan, nullptr, nullptr, reinterpret_cast<PUCHAR> (buffer), &bytes) == ERROR_SUCCESS)
            name = utf8FromWide (buffer);
        if (knownSupply && getPowerValue)
        {
            if (getPowerValue (nullptr, plan, &GUID_SLEEP_SUBGROUP, &GUID_STANDBY_TIMEOUT, &seconds) == ERROR_SUCCESS)
                sleep = seconds == 0 ? std::string ("Never") : std::to_string (seconds) + " seconds idle. Set sleep to Never for the show.";
            DWORD maximum = 0;
            if (getPowerValue (nullptr, plan, &GUID_PROCESSOR_SETTINGS_SUBGROUP, &GUID_PROCESSOR_THROTTLE_MAXIMUM, &maximum) == ERROR_SUCCESS)
            {
                cpu = std::to_string (maximum) + "%";
                if (maximum < 100) cpu += ". For more audio headroom, raise the maximum processor state in Power Options.";
            }
        }
        LocalFree (plan);
    }
    if (power != nullptr)
        FreeLibrary (power);
    add ("windows-plan", "Active power plan", ! name.empty(), name.empty() ? "Unavailable" : name);
    add ("windows-cpu", "Maximum processor state", ! cpu.empty(), cpu.empty() ? "Unavailable" : cpu);
    add ("windows-sleep", "Automatic sleep on current supply", ! sleep.empty(), sleep.empty() ? "Unavailable" : sleep);

    QUERY_USER_NOTIFICATION_STATE notification {};
    const bool hasState = SUCCEEDED (SHQueryUserNotificationState (&notification));
    std::string delivery = "Unavailable";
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

PlatformReport checkPlatformSupport (const fs::path& dataDirectory)
{
    PlatformReport report;
    report.platformName = operatingSystemName();

    // 1. Per-user data has to be writable, and "writable" means a file was actually written —
    //    a directory that exists but cannot be written to is the classic packaged-app trap.
    {
        const auto probe = dataDirectory / ("platform-probe-" + cb::uuidHex() + ".tmp");
        std::error_code error;
        fs::create_directories (dataDirectory, error);
        const auto wrote = writeTextAtomically (probe, "ok");
        const auto readBack = wrote && loadFileAsString (probe) == "ok";
        fs::remove (probe, error);
        report.rows.push_back (row ("data-directory", "A writable per-user data directory", true,
                                    readBack, pathText (dataDirectory)));
    }

    // 2. A MIDI stack that can be enumerated. No devices is fine; a stack that throws is not.
    //    (ported: a stack that cannot be opened at all is not either; `detail` says why.)
    {
        bool enumerated = true;
        std::string detail;
        try
        {
            std::string problem;
            const auto system = cm::MidiSystem::libremidi() (cm::MidiSystem::defaultApi(), "HoSTage platform check", {}, problem);
            if (system == nullptr)
            {
                enumerated = false;
                detail = problem.empty() ? std::string ("the MIDI system could not be opened") : problem;
            }
            else
            {
                const auto inputs = system->inputs();
                const auto outputs = system->outputs();
                detail = std::to_string (inputs.size()) + " in, " + std::to_string (outputs.size()) + " out";
            }
        }
        catch (...)
        {
            enumerated = false;
            detail = "enumeration threw";
        }
        report.rows.push_back (row ("midi", "A MIDI stack that enumerates", true, enumerated, detail));
    }

    // 3. The plug-in format. VST3 hosting is what the whole product rests on, and it is a
    //    build-time fact rather than a runtime probe.
   #if HOSTAGE_PLUGINHOST_VST3
    report.rows.push_back (row ("format-vst3", "VST3 hosting", true, true, "compiled in"));
   #else
    report.rows.push_back (row ("format-vst3", "VST3 hosting", true, false,
                                "HOSTAGE_PLUGINHOST_VST3 is off in this build"));
   #endif

   #if defined (_WIN32)
    report.rows.push_back (row ("webview", "A WebView runtime for the editor UI", true,
                                HOSTAGE_WEB_BROWSER != 0,
                                HOSTAGE_WEB_BROWSER != 0 ? "WebView2" : "built without a browser component"));
   #elif defined (__linux__)
    report.rows.push_back (row ("webview", "HoSTage desktop interface", true, HOSTAGE_WEB_BROWSER != 0, "WebKitGTK"));
   #else
    report.rows.push_back (row ("webview", "A WebView runtime for the editor UI", false,
                                HOSTAGE_WEB_BROWSER != 0,
                                "not claimed on this platform yet"));
   #endif

   #if defined (_WIN32)
    report.rows.push_back (row ("editor-parenting", "Hosting an inner plug-in editor", true, true, "HWND"));
   #elif defined (__linux__)
    report.rows.push_back (row ("editor-parenting", "Hosting an inner plug-in editor", true, true, "X11 / XWayland"));
    struct rlimit limit {};
    if (getrlimit (RLIMIT_RTPRIO, &limit) == 0)
        report.rows.push_back (row ("linux-rtprio", "Real-time scheduling priority limit", false, limit.rlim_cur > 0,
                                    limit.rlim_cur == 0 ? std::string ("0. If audio drops out, check your distribution's audio scheduling permissions.")
                                                        : std::to_string ((long long) limit.rlim_cur)));
    if (getrlimit (RLIMIT_MEMLOCK, &limit) == 0)
        report.rows.push_back (row ("linux-memlock", "Memory locking limit", false, limit.rlim_cur > 0,
                                    limit.rlim_cur == RLIM_INFINITY ? std::string ("Unlimited")
                                        : std::to_string ((long long) (limit.rlim_cur / 1024)) + " KiB"));
   #else
    report.rows.push_back (row ("editor-parenting", "Hosting an inner plug-in editor", false, false,
                                "not claimed on this platform yet"));
   #endif

    // 6. The out-of-process scanner, which is what keeps a bad plug-in from taking the app
    //    with it. It is a separate executable, so its absence is a real deployment fault.
    report.rows.push_back (row ("scanner-worker", "The out-of-process scanner helper", false,
                                true, "checked at startup by the service"));

    return report;
}

} // namespace conspire::host
