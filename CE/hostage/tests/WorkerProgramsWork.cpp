// The two worker programs work on a real plug-in (Modus Operandi plan, step 14): the scanner
// reports the module's classes, and the live worker loads the first one (or the one named) for
// IsolatedPluginProxy, plays a note through the shared mapping (an effect is fed a tone instead)
// and hands back its state.
//
//     HoSTageWorkerProgramsTests <scanner> <worker> <module.vst3 | module.clap | bundle.lv2> [class name or id] [--expect-refusal]
//     HoSTageWorkerProgramsTests <scanner> <worker> AudioUnit:system "AU-aumu-dls -appl"     (macOS)
//
// For a fixture known to reject the 64-byte probe, pass "" for the first class and
// --expect-refusal to check that a refusal reaches the proxy.
// With no module (HOSTAGE_TEST_PLUGIN unset when CTest runs it) it runs the plug-in the root build
// makes, the Panel Probe's CLAP, so that a plain ctest loads, plays and saves a real plug-in; its
// window is left alone then. The root build names it with --probe=<file>, anywhere after the
// worker, and builds it before this test; run by hand without that, it is looked for from the
// scanner's folder up (<build folder>/plugins). Built alone, with no such plug-in, it prints
// SKIPPED and returns 77, which CTest shows as skipped, having checked the scanner's argument only.
#include "WorkerArguments.h"
#include "ChildProcess.h"
#include "IsolatedPluginProxy.h"
#include "MiniXml.h"
#include "ParameterModel.h"

#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

using namespace conspire::host;

/** The Panel Probe's CLAP as the root build leaves it, looked for from the scanner's folder up
    (build/native/CE/hostage/Release/... to build/native/plugins); empty when it is not there. */
static std::string builtProbePlugin (const std::string& scanner)
{
    std::error_code error;
    auto folder = fs::absolute (cb::pathFromUtf8 (scanner), error).parent_path();
    for (int level = 0; level < 6 && ! error && ! folder.empty(); ++level, folder = folder.parent_path())
        for (const char* place : { "plugins/Panel Probe.clap", "plugins/CLAP/Panel Probe.clap" })
            if (std::error_code missing; fs::exists (folder / place, missing))
                return pathText (folder / place);
    return {};
}

static std::string scanModule (const std::string& scanner, const std::string& module)
{
    ChildProcess scan;
    std::string output;
    if (scan.start ({ scanner, "--scan", module }, true))
    {
        char buffer[4096];
        for (int read; (read = scan.readProcessOutput (buffer, sizeof (buffer))) > 0;)
            output.append (buffer, (size_t) read);
    }
    return output;
}

#ifdef _WIN32
int wmain (int argc, wchar_t** wide)
{
    auto argv = conspire::host::workerArguments (argc, wide);
#else
int main (int argc, char* raw[])
{
    std::vector<std::string> argv (raw, raw + argc);
#endif
    // --probe=<file>: the Panel Probe this build makes (empty where it makes none). Taken out,
    // so the other arguments keep their places.
    std::string namedProbe;
    for (size_t i = 3; i < argv.size();)
        if (argv[i].rfind ("--probe=", 0) == 0)
        {
            namedProbe = argv[i].substr (8);
            argv.erase (argv.begin() + static_cast<std::ptrdiff_t> (i));
        }
        else
            ++i;
    argc = static_cast<int> (argv.size());
    // Even without a plug-in the scanner echoes the requested module in its error report.
    if (argc >= 2)
    {
        const std::string missing = "missing module \xE2\x99\xAF \xE6\x97\xA5.clap";
        const auto result = xml::parse (scanModule (argv[1], missing));
        if (! result || result->getStringAttribute ("module") != missing)
        {
            std::printf ("FAIL  scanner did not receive the UTF-8 module path intact\n");
            return 1;
        }
    }
    std::string module = argc >= 4 ? std::string (argv[3]) : std::string();
    const bool ownProbe = module.empty() && argc >= 3;
    if (ownProbe)
        module = ! namedProbe.empty() ? namedProbe : builtProbePlugin (argv[1]);
    if (argc < 3 || module.empty())
    {
        std::printf ("SKIPPED  no plug-in was loaded, played or saved: none was named and the Panel Probe's CLAP is not"
                     " built beside this test (set HOSTAGE_TEST_PLUGIN to a .vst3, .clap or .lv2, or AudioUnit:system)\n");
        return 77;   // CTest's SKIP_RETURN_CODE: a run that loaded nothing is not shown as passed
    }
    if (ownProbe)
        std::printf ("note  no plug-in named: running the Panel Probe this build made, %s\n", module.c_str());
    int failures = 0;
    const auto check = [&failures] (bool condition, const std::string& what)
    {
        std::printf ("%s  %s\n", condition ? "ok  " : "FAIL", what.c_str());
        if (! condition) ++failures;
        return condition;
    };

    // -- the scanner ----------------------------------------------------------------------------
    const auto output = scanModule (argv[1], module);
    const auto report = xml::parse (output);
    const xml::Element* plugin = nullptr;
    const std::string wanted = argc > 4 ? argv[4] : "";
    if (report && report->hasTagName ("SCANRESULT"))
        for (const auto& child : report->children)
            if (child.hasTagName ("PLUGIN")
                && (wanted.empty() || child.getStringAttribute ("name") == wanted || child.getStringAttribute ("ceLv2Uri") == wanted
                    || child.getStringAttribute ("ceClapId") == wanted || child.getStringAttribute ("ceClassId") == wanted
                    || child.getStringAttribute ("ceAuComponent") == wanted
                    || child.getStringAttribute ("ceId") == wanted))
            { plugin = &child; break; }
    if (! check (plugin != nullptr, "the scanner reports a class: " + output.substr (0, 600)))
        return 1;
    check (! plugin->getStringAttribute ("ceId").empty() && ! plugin->getStringAttribute ("name").empty(),
           "it has a name and a ceId: " + plugin->getStringAttribute ("ceId"));

    // -- the live worker, through the proxy ------------------------------------------------------
    std::mutex lock;
    std::condition_variable done;
    std::unique_ptr<cr::Processor> processor;
    std::string error;
    bool finished = false;
    const auto temporary = fs::temp_directory_path() / ("hostage-programs-" + cb::uuidHex());
    fs::create_directories (temporary);
    IsolatedPluginProxy::launchAsync (cb::pathFromUtf8 (argv[2]), temporary, xml::toString (*plugin), 48000.0, 256,
        [&] (std::unique_ptr<cr::Processor> made, const std::string& why)
        {
            const std::scoped_lock hold (lock);
            processor = std::move (made);
            error = why;
            finished = true;
            done.notify_all();
        });
    {
        std::unique_lock hold (lock);
        done.wait_for (hold, std::chrono::seconds (60), [&] { return finished; });
    }
    if (! check (processor != nullptr, "the worker loads it: " + (error.empty() ? processor->name() : error)))
        return 1;

    processor->prepare (48000.0, 256);
    const int channels = std::max ({ 2, processor->inputChannels(), processor->outputChannels() });
    std::vector<std::vector<float>> rows ((size_t) channels, std::vector<float> (256));
    std::vector<float*> pointers;
    for (auto& row : rows) pointers.push_back (row.data());
    cr::MidiEvents midi;
    midi.reserve (64, 1024);
    double peak = 0.0;
    int blocks = 0;
    // An effect (audio in, not an instrument) is fed a 440 Hz tone; an instrument is played a note.
    const bool effect = plugin->getStringAttribute ("isInstrument") != "1" && processor->inputChannels() > 0;
    try
    {
        for (; blocks < 400; ++blocks)
        {
            for (auto& row : rows) std::fill (row.begin(), row.end(), 0.0f);
            if (effect)
                for (int c = 0; c < processor->inputChannels(); ++c)
                    for (int i = 0; i < 256; ++i)
                        rows[(size_t) c][(size_t) i] = 0.25f * (float) std::sin (2.0 * 3.14159265358979 * 440.0 * (blocks * 256 + i) / 48000.0);
            midi.clear();
            if (blocks == 2) midi.add (0, 0x90, 60, 110);
            if (blocks == 300) midi.add (0, 0x80, 60, 0);
            cr::AudioBlock audio (pointers.data(), channels, 256);
            processor->process (audio, midi);
            for (const auto& row : rows)
                for (const auto sample : row)
                    peak = std::max (peak, (double) std::abs (sample));
            std::this_thread::sleep_for (std::chrono::microseconds (5333));
        }
    }
    catch (const std::exception& e)
    {
        check (false, std::string ("processing: ") + e.what());
    }
    check (peak > 1.0e-4, std::string (effect ? "a tone fed" : "a note played") + " through the shared mapping comes back as sound (peak "
                              + std::to_string (peak) + " over " + std::to_string (blocks) + " blocks)");

    const auto state = processor->getState();
    check (! state.empty(), "the worker returns its state (" + std::to_string (state.size()) + " bytes)");
    processor->setState (state.data(), state.size());
    const auto again = processor->getState();
    check (! again.empty(), "and takes it back (" + std::to_string (again.size()) + " bytes after)");
    check (processor->trySetState (state.data(), state.size()), "a state the plug-in takes is reported taken");
    {
        // A VST3 may take bare component bytes. Surge XT returns success for this
        // probe while GAIA refuses it. Acceptance need not change the state.
        const bool expectRefusal = argc > 5 && std::string (argv[5]) == "--expect-refusal";
        const std::vector<std::uint8_t> probe (64, 0xEE);
        try
        {
            if (processor->trySetState (probe.data(), probe.size()))
            {
                check (! expectRefusal, expectRefusal ? "expected refusal but the worker reported acceptance"
                                                        : "the plug-in reported accepting the probe state");
                check (processor->trySetState (state.data(), state.size()), "the saved state restores after acceptance");
            }
            else
            {
                check (processor->getState() == again, "the worker reports refusal and retains the previous state");
            }
        }
        catch (const std::exception& e) { check (false, std::string ("state probe threw: ") + e.what()); }
    }
    {
        // A preset file's header whose chunk list lies past the end of 64 bits: read as a bare
        // state at most, and never followed. The VST3 worker used to read before the buffer here.
        std::vector<std::uint8_t> corrupt (64, 0x30);
        corrupt[0] = 'V'; corrupt[1] = 'S'; corrupt[2] = 'T'; corrupt[3] = '3';
        for (int i = 40; i < 48; ++i) corrupt[(size_t) i] = i == 40 ? 0xFC : 0xFF;
        try
        {
            if (processor->trySetState (corrupt.data(), corrupt.size()))
                processor->trySetState (state.data(), state.size());
            check (! processor->getState().empty(), "a state with a corrupt chunk list leaves the worker running");
        }
        catch (const std::exception& e) { check (false, std::string ("corrupt state: ") + e.what()); }
    }
    if (auto* proxy = dynamic_cast<IsolatedPluginProxy*> (processor.get()))
    {
        const auto parameters = proxy->getParameters();
        check (parameters.size() > 0, std::to_string (parameters.size()) + " parameters reported");
        if (! parameters.empty())
        {
            // The first parameter read, set by the host and read back.
            auto* first = parameters.front();
            const auto before = first->getValue();
            const auto target = before < 0.5f ? 0.75f : 0.25f;
            first->setValue (target);
            std::this_thread::sleep_for (std::chrono::milliseconds (200));
            check (std::abs (first->getValue() - target) < 0.2f,
                   "parameter \"" + first->getName (64) + "\" reads " + std::to_string (before) + " (" + first->getText (before, 32)
                       + "), set to " + std::to_string (target) + ", reads " + std::to_string (first->getValue())
                       + " (" + first->getCurrentValueAsText() + ")");

            // Listeners hear of a change: the service's parameter sync, as it drains.
            PartParameterSync sync ("part", *processor);
            (void) first->getCurrentValueAsText(); // prime the label for target
            first->setValueNotifyingHost (before);
            std::set<int> changed;
            std::vector<PartParameterSync::Gesture> gestures;
            sync.drain (changed, gestures);
            check (changed.count (first->getParameterIndex()) == 1,
                   "a parameter set again reaches the parameter sync (" + std::to_string (changed.size()) + " changed)");

            // Two points in one block should refresh the page once, without
            // sending either point back into recording or parameter learn.
            const auto index = first->getParameterIndex();
            first->beginChangeGesture();
            proxy->automationBlock()->append (index, 0, target);
            midi.clear();
            cr::AudioBlock block (pointers.data(), channels, 256);
            processor->process (block, midi);
            check (first->getValue() == before, "host touch holds its own parameter against playback");
            // Leave the async answer for the previous hand position in the
            // proxy until the next edit. Both notifications drain together.
            const auto cached = first->getCurrentValueAsText();
            for (int tries = 0; tries < 100 && first->getCurrentValueAsText() == cached; ++tries)
                std::this_thread::sleep_for (std::chrono::milliseconds (2));
            first->setValueNotifyingHost (target);
            changed.clear();
            gestures.clear();
            check (sync.drain (changed, gestures) && changed.contains (index)
                   && sync.edits().contains (index) && sync.countsAsTouch (index),
                   "a pending label does not mask the next hand edit");
            first->endChangeGesture();
            std::this_thread::sleep_for (std::chrono::milliseconds (300));
            proxy->automationBlock()->append (index, 0, before);
            proxy->automationBlock()->append (index, 128, target);
            midi.clear();
            processor->process (block, midi);
            changed.clear();
            gestures.clear();
            check (sync.drain (changed, gestures) && changed.contains (index)
                   && ! sync.edits().contains (index) && ! sync.countsAsTouch (index)
                   && std::abs (first->getValue() - target) < 0.0001f,
                   "automation refreshes the last value without reporting a touch or edit");
        }
        // Programs (an LV2 plug-in's presets): the second one chosen, where there is one.
        if (const auto programs = proxy->getNumPrograms(); programs > 1)
        {
            proxy->setCurrentProgram (1);
            std::this_thread::sleep_for (std::chrono::milliseconds (300));
            check (proxy->getCurrentProgram() == 1, std::to_string (programs) + " programs; the second, \""
                                                        + proxy->getProgramName (1) + "\", is chosen");
        }
    }

    // The editor, where there is a display: opened in a window of the worker's own (a host
    // window that does not exist makes it top-level), reported ready, and pictured. A Mac always
    // has a display; its picture is not taken yet (EditorSnapshot.cpp has no macOS capture).
   #if defined (__APPLE__)
    const bool display = true, pictured = false;
   #else
    const bool display = std::getenv ("DISPLAY") != nullptr, pictured = true;
   #endif
    auto* proxy = dynamic_cast<IsolatedPluginProxy*> (processor.get());
    // The latency the rack lines paths up by: the plug-in's own and the one block the pipeline
    // adds. The worker says the plug-in's again after every prepare, and that is no change.
    // Only the build's own probe is known to keep its latency: a plug-in that was named may
    // have changed it while it played, and rightly says so.
    if (proxy != nullptr)
    {
        const bool changed = proxy->takeLatencyChanged();
        check (processor->latency() >= 256 && ! (ownProbe && changed),
               "the latency is the plug-in's and one block (" + std::to_string (processor->latency())
                   + " samples)" + (ownProbe ? ", and is not reported changed" : changed ? ", reported changed" : ""));
    }
    if (proxy != nullptr && proxy->hasEditor() && display && ownProbe)
        std::printf ("skip  the editor: not opened for the build's own Panel Probe (name a plug-in to check one)\n");
    else if (proxy != nullptr && proxy->hasEditor() && display)
    {
        check (proxy->sendEditorOpen (proxy->floatingEditorOnly() ? 0 : 1), "the editor open is accepted");
        std::string state;
        std::int64_t window = 0;
        int width = 0, height = 0, stall = 0, openMs = 0, prewarmMs = 0;
        bool reused = false, prewarmed = false;
        for (int i = 0; i < 200 && state != "ready" && state != "failed"; ++i)
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (50));
            proxy->sendEditorStatus (state, window, width, height, stall, openMs, reused, prewarmMs, prewarmed);
        }
        check (state == "ready" && (proxy->floatingEditorOnly() ? window == 0 : window != 0), "the editor is ready: " + state + ", window " + std::to_string (window)
                                                    + ", " + std::to_string (width) + "x" + std::to_string (height));
        std::this_thread::sleep_for (std::chrono::milliseconds (pictured ? 1500 : 3000));
        if (pictured && ! proxy->floatingEditorOnly())
        {
            const auto png = proxy->requestEditorSnapshotPng();
            check (png.size() > 100, "its picture comes back (" + std::to_string (png.size()) + " bytes of PNG)");
        }
        // The sample rate changes with the editor open. An LV2 plug-in is made again for the new
        // rate, and its view with it (the view used to be left holding the instance freed).
        try
        {
            processor->prepare (44100.0, 256);
            for (int i = 0; i < 20; ++i)
            {
                midi.clear();
                cr::AudioBlock audio (pointers.data(), channels, 256);
                processor->process (audio, midi);
                std::this_thread::sleep_for (std::chrono::microseconds (5805));
            }
            proxy->sendEditorStatus (state, window, width, height, stall, openMs, reused, prewarmMs, prewarmed);
            check (! processor->getState().empty() && state != "failed",
                   "a new sample rate with the editor open leaves the worker running: editor " + state);
        }
        catch (const std::exception& e) { check (false, std::string ("rate change with the editor open: ") + e.what()); }
        proxy->sendEditorClose();
    }
    // A window it has but HoSTage cannot show (an LV2 UI that needs Gtk, say) is refused, saying why.
    if (proxy != nullptr && ! proxy->hasEditor() && ! proxy->editorNote().empty())
        check (! proxy->sendEditorOpen (1), "its window, which cannot be shown here, is refused: " + proxy->editorNote());

    processor->release();
    processor.reset();
    std::error_code ignored;
    fs::remove_all (temporary, ignored);
    std::printf ("%s\n", failures == 0 ? "all passed" : "FAILED");
    return failures == 0 ? 0 : 1;
}
