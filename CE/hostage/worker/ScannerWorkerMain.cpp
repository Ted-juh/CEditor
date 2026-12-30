// HoSTagePluginScanner — the out-of-process scanner and auditioner.
//
// Loading a third-party plug-in to ask it what it is runs that vendor's code, and a plug-in that
// crashes on load must take a disposable process down with it, never HoSTage. So the coordinator
// (PluginScannerCoordinator) starts this program once per module:
//
//     HoSTagePluginScanner --scan <module>
//         prints <SCANRESULT module="..."><PLUGIN .../>...</SCANRESULT>, or an <ERROR message=.../>
//         inside it and a nonzero exit, on stdout.
//     HoSTagePluginScanner --scan AudioUnit:system
//         the same, for every Audio Unit the system has registered (macOS; audioUnitModule, AudioUnitModule.h).
//     HoSTagePluginScanner --audition <job.json>
//         loads the job's plug-in once and plays every preset in it through the sonic probe,
//         printing one line per event (SonicAnalysisJob.h), so a preset that kills the process
//         is the one named last.
//
// ported (Modus Operandi plan, step 14): the program is our own code now; VST3 is scanned on the
// format's interface headers and CLAP on its own, on every platform the program builds for (the
// old one scanned CLAP on Linux only). LV2 bundles are read by our own Turtle reader, without running
// the plug-in (Lv2World.h). The PLUGIN element carries what the catalogue reads, by the same names
// (Description.cpp). Audio Units are components the system knows, not files, so they are one
// "module" of their own, scanned by asking the system (AuHost.cpp).

#include "WorkerArguments.h"
#include "HostedPlugin.h"
#include "MessageLoop.h"
#include "WorkerCommon.h"

#include "MiniXml.h"
#include "PluginSnapshotPath.h"
#include "SnapshotStore.h"
#include "SonicAnalysisJob.h"
#include "VendorPreset.h"

#include <cb/Files.h>
#include <cv/Json.h>

#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>

#if defined (__linux__)
 #include <dlfcn.h>
#endif

namespace
{
using namespace conspire::host;
using conspire::host::worker::HostedPlugin;

int runScan (const std::string& modulePath);
int runAudition (const fs::path& jobFile);

void print (const xml::Element& element) { std::cout << xml::toString (element) << std::endl; }

/** The largest-scale PNG of a bundle's Snapshots folder, the old "_2.0x" naming. */
float scaleOf (const fs::path& png)
{
    const auto name = conspire::host::worker::utf8OfPath (png.stem());
    const auto underscore = name.rfind ('_');
    if (underscore == std::string::npos) return 1.0f;
    auto tail = name.substr (underscore + 1);
    if (tail.empty() || (tail.back() != 'x' && tail.back() != 'X')) return 1.0f;
    tail.pop_back();
    try { return std::stof (tail); } catch (...) { return 0.0f; }
}

bool isPng (const fs::path& file)
{
    std::ifstream input (file, std::ios::binary);
    unsigned char head[8] {};
    return input.read (reinterpret_cast<char*> (head), 8)
        && head[0] == 0x89 && head[1] == 'P' && head[2] == 'N' && head[3] == 'G';
}

int runScan (const std::string& modulePath)
{
    xml::Element out;
    out.tag = "SCANRESULT";
    out.setAttribute ("module", modulePath);
    const auto addError = [&out] (const std::string& message)
    {
        xml::Element error;
        error.tag = "ERROR";
        error.setAttribute ("message", message);
        out.children.push_back (std::move (error));
    };

    std::string error;
    if (modulePath == audioUnitModule)
    {
       #if defined (__APPLE__)
        for (const auto& found : worker::scanAudioUnits (error))
            if (auto element = xml::parse (worker::descriptionXml (found)))
                out.children.push_back (std::move (*element));
       #else
        error = "Audio Units are hosted on macOS only";
       #endif
        if (! error.empty()) addError (error);
        print (out);
        return error.empty() ? 0 : 2;
    }

    const auto moduleFile = cb::pathFromUtf8 (modulePath);
    std::error_code fileError;
    if (! fs::exists (moduleFile, fileError))
    {
        addError ("module does not exist: " + modulePath);
        print (out);
        return 2;
    }

    const auto extension = cb::lowerExtension (moduleFile);
    if (extension == "clap")
    {
        for (const auto& found : worker::scanClapModule (moduleFile, error))
            if (auto element = xml::parse (worker::descriptionXml (found)))
                out.children.push_back (std::move (*element));
        if (! error.empty()) addError (error);
        print (out);
        return error.empty() ? 0 : 2;
    }
    if (extension == "lv2")
    {
        for (const auto& found : worker::scanLv2Bundle (moduleFile, error))
            if (auto element = xml::parse (worker::descriptionXml (found)))
                out.children.push_back (std::move (*element));
        if (! error.empty()) addError (error);
        print (out);
        return error.empty() ? 0 : 2;
    }
    if (extension != "vst3")
    {
        addError ("not a module this scanner reads: " + modulePath);
        print (out);
        return 2;
    }

    const auto classes = worker::scanVst3Module (moduleFile, error);
    if (! error.empty() && classes.empty())
    {
        addError (error);
        print (out);
        return 2;
    }

    // The artwork: the module's moduleinfo.json names a snapshot per class (the largest scale
    // wins); a module with one class and a Snapshots folder of loose PNGs gets the largest.
    const auto bundle = fs::is_directory (moduleFile, fileError) ? moduleFile : moduleFile.parent_path();
    const auto resources = bundle / "Contents" / "Resources";
    std::map<std::string, std::string> snapshotByClassName;
    if (const auto info = cb::readFile (resources / "moduleinfo.json"))
    {
        cv::Value parsed;
        try { parsed = cv::parse (*info); }
        catch (...) {}
        if (const auto* entries = arrayOf (prop (parsed, "Classes")))
            for (const auto& entry : *entries)
            {
                const auto className = textOf (prop (entry, "Name"));
                float best = 0.0f;
                std::string bestPath;
                if (const auto* shots = arrayOf (prop (entry, "Snapshots")))
                    for (const auto& shot : *shots)
                    {
                        const auto scale = static_cast<float> (doubleOf (propOr (shot, "Scale Factor",
                                                                       propOr (shot, "ScaleFactor", 1.0))));
                        const auto relative = textOf (prop (shot, "Path"));
                        if (! isSafeVst3SnapshotRelativePath (relative))
                            continue;
                        const auto snapshot = validatedVst3Snapshot (moduleFile, relative);
                        if (snapshot.empty() || scale < best)
                            continue;
                        best = scale;
                        bestPath = cb::utf8FromPath (snapshot);
                    }
                if (! className.empty() && ! bestPath.empty())
                    snapshotByClassName[className] = bestPath;
            }
    }

    std::string loneSnapshot;
    if (classes.size() == 1)
    {
        float best = 0.0f;
        for (const auto& item : fs::directory_iterator (resources / "Snapshots", fileError))
            if (cb::lowerExtension (item.path()) == "png")
                if (const auto scale = scaleOf (item.path()); scale >= best)
                {
                    best = scale;
                    loneSnapshot = cb::utf8FromPath (item.path());
                }
    }

    for (const auto& found : classes)
    {
        const auto named = snapshotByClassName.find (found.name);
        auto artwork = named != snapshotByClassName.end() ? named->second : loneSnapshot;
        if (! artwork.empty() && ! isPng (cb::pathFromUtf8 (artwork)))
            artwork.clear();
        if (auto element = xml::parse (worker::descriptionXml (found, artwork)))
            out.children.push_back (std::move (*element));
    }

    print (out);
    return 0;
}

/** The probe's view of a hosted plug-in. ported: the probe drove the old framework's processor
    by these names; this forwards them to HostedPlugin. */
class AuditionAdapter final : public AuditionTarget
{
public:
    explicit AuditionAdapter (HostedPlugin& pluginToUse) : plugin (pluginToUse) {}

    void setNonRealtime (bool offline) override { plugin.setNonRealtime (offline); }
    void prepareToPlay (double sampleRate, int blockSize) override
    {
        plugin.prepare (sampleRate, blockSize, false);
        maxBlock = blockSize;
        midiIn.reserve (1024, 16384);
        midiOut.reserve (1024, 16384);
    }
    int getLatencySamples() const override { return plugin.latencySamples(); }
    int getTotalNumOutputChannels() const override { return plugin.totalOutputs(); }
    int getTotalNumInputChannels() const override { return plugin.totalInputs(); }
    void processBlock (float* const* channels, int numChannels, int numSamples,
                       const std::vector<ProbeEvent>& midi) override
    {
        midiIn.clear();
        for (const auto& event : midi)
            midiIn.add (event.sample, event.message.getRawData(), event.message.getRawDataSize());
        worker::ProcessCall call;
        call.frames = std::min (numSamples, maxBlock);
        call.channels = numChannels;
        call.f32 = const_cast<float**> (channels);
        call.midiIn = &midiIn;
        call.midiOut = &midiOut;
        plugin.process (call);
        // Past the block the plug-in was prepared for nothing was rendered: silence, not
        // whatever the caller's buffer held.
        for (int channel = 0; channel < numChannels && call.frames < numSamples; ++channel)
            std::fill (channels[channel] + std::max (0, call.frames), channels[channel] + numSamples, 0.0f);
    }
    void releaseResources() override { plugin.release(); }
    int getNumPrograms() override { return plugin.numPrograms(); }
    void setCurrentProgram (int index) override { plugin.setCurrentProgram (index); }
    void setStateInformation (const void* data, int sizeInBytes) override
    {
        plugin.setState (static_cast<const std::uint8_t*> (data), static_cast<size_t> (std::max (0, sizeInBytes)));
    }

private:
    HostedPlugin& plugin;
    int maxBlock = 0;
    cr::MidiEvents midiIn, midiOut;
};

int runAudition (const fs::path& jobFile)
{
    const auto fatal = [] (const std::string& detail)
    {
        std::cout << analysisFatalLine (detail) << std::endl;
        return 2;
    };

    AnalysisJob job;
    const auto text = cb::readFile (jobFile);
    if (! text)
        return fatal ("job file not found: " + cb::utf8FromPath (jobFile));
    if (! analysisJobFromJson (*text, job))
        return fatal ("job file is not an audition job: " + cb::utf8FromPath (jobFile));

    std::string error;
    auto instrument = worker::loadFromDescription (job.descriptionXml, error);
    if (instrument == nullptr)
        return fatal (error.empty() ? std::string ("the plug-in would not load") : error);
    AuditionAdapter target (*instrument);

    const auto applyState = [&instrument] (AuditionTarget& processor, const AnalysisPreset& preset) -> std::string
    {
        if (! isVendorPresetSource (preset.sourceType))
            return applyPresetStatePlain (processor, preset);
        const auto file = cb::pathFromUtf8 (preset.sourceLocator);
        std::error_code fileError;
        if (! fs::is_regular_file (file, fileError))
            return "The vendor preset could not be read: " + preset.name;
        if (! worker::applyVendorPresetInWorker (*instrument, file))
            return "The plug-in refused this preset: " + preset.name;
        return {};
    };

    std::unique_ptr<SnapshotStore> store;
    KeepRender keep;
    if (! job.snapshotDirectory.empty())
    {
        store = std::make_unique<SnapshotStore> (job.snapshotDirectory);
        keep = [&store] (const AnalysisPreset& preset, const ProbeRender& loud, bool silent)
        {
            const auto key = snapshotKeyFor (preset.fingerprint, preset.recordId);
            if (silent) { store->remove (key); return; }
            cr::AudioBuffer audio (loud.audio.getNumChannels(), loud.audio.getNumSamples());
            for (int channel = 0; channel < audio.channels(); ++channel)
                std::copy_n (loud.audio.getReadPointer (channel), audio.frames(), audio.channel (channel));
            store->put (key, audio, loud.sampleRate);
        };
    }

    measurePresets (job, target, applyState,
        [] (const AnalysisEvent& event)
        {
            if (event.kind == AnalysisEvent::Kind::trying)
                std::cout << analysisTryingLine (event.recordId) << std::endl;
            else if (event.kind == AnalysisEvent::Kind::finding)
                std::cout << analysisFindingLine (event.finding) << std::endl;
        }, {}, keep);

    instrument.reset();
    std::cout << analysisDoneLine() << std::endl;
    return 0;
}
} // namespace

#ifdef _WIN32
int wmain (int argc, wchar_t** wide)
{
    const auto argv = conspire::host::workerArguments (argc, wide);
#else
int main (int argc, char* argv[])
{
#endif
   #if defined (__linux__)
    if (auto* initThreads = reinterpret_cast<int (*)()> (::dlsym (RTLD_DEFAULT, "XInitThreads"))) initThreads();
   #endif
    if (argc == 3 && std::string (argv[1]) == "--scan")
        return runScan (argv[2]);
    if (argc == 3 && std::string (argv[1]) == "--audition")
        return runAudition (cb::pathFromUtf8 (argv[2]));

    std::cerr << "usage: HoSTagePluginScanner --scan <path-to-module>" << std::endl;
    std::cerr << "       HoSTagePluginScanner --scan " << audioUnitModule << "   (every Audio Unit, macOS)" << std::endl;
    std::cerr << "       HoSTagePluginScanner --audition <path-to-job-json>" << std::endl;
    return 64;
}
