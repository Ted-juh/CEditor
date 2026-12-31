// The helpers beside the service, once each: they compile beside HostService.h (whose forward
// declarations they define), and each group does its one main thing.
#include "HostService.h"
#include "ParameterModel.h"
#include "AutomationTouch.h"
#include "HeldGesture.h"
#include "TimedParameterBlock.h"
#include "PlaybackLabels.h"
#include <future>
#include "HostedParameterGroups.h"
#include "SetlistSoundcheck.h"
#include "StandaloneAudioContinuity.h"
#include "InputSignalProbe.h"
#include "AudioLoopbackProbe.h"
#include "SnapshotStore.h"
#include "AudioFile.h"
#include "BackingFilePlayer.h"
#include "MidiClockSender.h"
#include "OneShotSampler.h"
#include "BuiltInEffects.h"
#include "FeedbackFinder.h"
#include "HostShow.h"
#include "HostageManifest.h"
#include "PlayerCreator.h"
#include "ProductBuilder.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

using namespace conspire::host;
namespace player = conspire::player;
namespace product = conspire::product;
namespace txt = conspire::txt;

namespace
{
struct FakeParameter : cr::Parameter, HostedParameter, HostedParameterGroup, HiddenParameter
{
    FakeParameter (std::string idToUse, std::string nameToUse, std::string groupToUse)
        : id (std::move (idToUse)), shownName (std::move (nameToUse)), group (std::move (groupToUse)) {}
    float getValue() const override { return value; }
    void setValue (float v) override { value = v; }
    std::string getName (int) const override { return shownName; }
    std::string getParameterID() const override { return id; }
    std::string groupPath() const override { return group; }
    bool isHidden() const override { return hidden; }
    std::string id, shownName, group;
    float value = 0;
    bool hidden = false;
};

/** A worker plug-in as its proxy presents it: parameters in the order this build lists them. */
struct OrderedSynth : cr::Processor, cr::ParameterOwner
{
    void prepare (double, int) override {}
    void process (cr::AudioBlock&, cr::MidiEvents&) override {}
    std::vector<cr::Parameter*> getParameters() override
    {
        std::vector<cr::Parameter*> list;
        for (auto& p : parameters) list.push_back (&p);
        return list;
    }
    std::vector<FakeParameter> parameters;
};

struct FakeSynth : cr::Processor, cr::ParameterOwner, ListenableProcessor
{
    FakeSynth()
    {
        parameters.emplace_back ("cutoff", "Cutoff", "Filter");
        parameters.emplace_back ("reso", "Resonance", "Filter");
        parameters.emplace_back ("", "Meter", "");
        for (int i = 0; i < 3; ++i) parameters[(size_t) i].index = i;
    }
    void prepare (double, int) override {}
    void process (cr::AudioBlock&, cr::MidiEvents&) override {}
    std::vector<cr::Parameter*> getParameters() override { return { &parameters[0], &parameters[1], &parameters[2] }; }
    void addListener (ProcessorListener* l) override { listener = l; }
    void removeListener (ProcessorListener* l) override { if (listener == l) listener = nullptr; }
    std::vector<FakeParameter> parameters;
    ProcessorListener* listener = nullptr;
};

void touch (const fs::path& file, const std::string& text = "x")
{
    fs::create_directories (file.parent_path());
    std::ofstream (file, std::ios::binary) << text;
}
}

int main()
{
    int failures = 0;
    const auto check = [&] (bool ok, const char* what) { if (! ok) { std::printf ("FAILED: %s\n", what); ++failures; } };

    // A reused MIDI handle can belong to an entirely different synth.
    {
        std::map<std::string, std::string> ports { { "1", "B" }, { "2", "A" } };
        bool ambiguous = false;
        check (availableMidiPort (ports, "1", "A") == "2", "follow the named device when its handle changes");
        check (availableMidiPort (ports, "1", "C", &ambiguous).empty() && ! ambiguous, "do not use a reassigned handle");
        ports["3"] = "A";
        check (availableMidiPort (ports, "1", "A", &ambiguous).empty() && ambiguous, "refuse two matching names");
        check (availableMidiPort (ports, "2", "A") == "2", "an exact match wins among duplicate names");
        check (availableMidiPort (ports, "1", "") == "1", "an unnamed route still uses its handle");

        cr::MidiSend send;
        send.setOutChannel (9);
        cr::MidiEvents oldPort (32, 96), moved (32, 96), notes (2, 6);
        notes.noteOn (0, 1, 60, 100);
        notes.controller (0, 1, 64, 127);
        send.setSink ([&] (const auto& events) { oldPort.addAll (events); });
        send.process (notes);
        oldPort.clear();
        send.setSink ([&] (const auto& events) { moved.addAll (events); }, cr::MidiSend::Handover::carry);
        check (oldPort.empty() && moved.empty(), "renumbering sends nothing to either handle");
        send.setSink ({});
        bool off = false, up = false;
        for (const auto e : moved)
        {
            off |= e.channel() == 9 && e.isNoteOff() && e.note() == 60;
            up |= e.channel() == 9 && e.isController (64) && e.controllerValue() == 0;
        }
        check (off && up && oldPort.empty(), "release held notes and pedals on the moved device's output channel");
        send.setSink ([&] (const auto& events) { oldPort.addAll (events); });
        send.process (notes);
        oldPort.clear();
        send.setSink ({}, cr::MidiSend::Handover::forget);
        send.setSink ([&] (const auto& events) { oldPort.addAll (events); });
        send.setSink ({});
        check (oldPort.empty(), "forget held events when the device is gone");
    }

    // -- the parameter model -------------------------------------------------------------------
    {
        EditorOverride edit;
        check (edit.suppress (10, true) && edit.suppress (11, false), "a delayed editor report keeps priority");
        edit.reported (11);
        check (edit.suppress (12, false) && edit.suppress (12, false) && ! edit.suppress (13, false),
               "all lane points already in flight are ignored without extending the hold");
        std::vector<int> filled;
        fillHeldSteps (14.2, 18.2, 16, [&] (int step) { filled.push_back (step); });
        check (filled == std::vector<int> { 15, 0, 1 }, "held overdub crosses the loop without overwriting its endpoints");
        filled.clear();
        fillHeldSteps (0, 40, 64, [&] (int step) { filled.push_back (step); });
        check (filled.size() == 39 && filled.front() == 1 && filled.back() == 39, "a stationary hand fills every passed step");
        conspire::perf::TimedParameterBlock lane;
        lane.prepare (2);
        lane.requestRefresh (1);
        check (! lane.takeRefresh (0) && lane.takeRefresh (1) && ! lane.takeRefresh (1),
               "a touch requests one fresh lane value for only its own parameter");
        AutomationTouch touch, other;
        touch.editorGesture (true, 0);
        touch.hostGesture (true, 10);
        touch.hostGesture (false, 12);
        check (touch.suspended (500) && ! other.suspended (500), "independent editor hold survives host release");
        touch.editorGesture (false, 500);
        check (touch.suspended (749) && ! touch.suspended (750), "release resumes at 250 ms");
        touch.editorEdit (800);
        touch.editorEdit (1000);
        check (touch.suspended (1200) && ! touch.suspended (1250), "each unbracketed edit renews the pause");
        std::promise<void> started, release;
        auto gate = release.get_future();
        PlaybackLabels labels ([&] (int, float v, int)
        {
            if (v == 0.25f)
            {
                started.set_value();
                gate.wait();
                return std::string();
            }
            return std::to_string (v);
        });
        labels.remember (0, "1.5 s");
        check (labels.request (0, 0.25f, 32) == "1.5 s", "playback immediately returns the last good label");
        started.get_future().wait();
        check (labels.request (0, 0.5f, 32) == "1.5 s", "a blocked lookup leaves the UI cache readable");
        labels.request (0, 0.75f, 32);
        release.set_value();
        bool refreshed = false;
        for (int i = 0; i < 500 && ! refreshed; ++i)
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
            refreshed = labels.takeReady().contains (0);
        }
        check (refreshed && labels.request (0, 0.75f, 32) == std::to_string (0.75f),
               "a missed reply cannot displace the latest queued label");
        labels.stop();

        int attempts = 0;
        PlaybackLabels retry ([&] (int, float, int)
        {
            return ++attempts < 3 ? std::string() : std::string ("3.46 s");
        });
        retry.request (17, 0.35f, 32, true);
        bool recovered = false;
        for (int i = 0; i < 500 && ! recovered; ++i)
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
            recovered = retry.takeReady().contains (17);
        }
        check (recovered && retry.request (17, 0.35f, 32) == "3.46 s",
               "the final label recovers from two busy replies without another edit");
        retry.stop();
        FakeSynth synth;
        const auto inventory = describeParameters (synth);
        check (inventory.descriptors.size() == 3 && inventory.descriptors[0].definitionId == "cutoff"
               && inventory.descriptors[0].group == "Filter" && inventory.descriptors[2].definitionId == "#2",
               "descriptors carry the plug-in's id and group, and #index without one");
        const auto pages = generateControlPages ("part1", "ce.fake", "Fake", inventory);
        check (pages.size() == 1 && pages[0].name == "Filter" && pages[0].slots[0].binding.parameterId == "cutoff"
               && pages[0].slots[1].binding.parameterId == "reso" && pages[0].slots[2].binding.isEmpty(),
               "a generated page holds the named parameters and leaves out the #index one");
        ParameterDescriptor freq; freq.name = "Freq";
        check (suggestSwapParameter (freq, inventory).kind == SwapMatchKind::alias, "Freq is offered Cutoff by alias");

        // A hidden MIDI-mapping row before a visible parameter, then an update that lists them the
        // other way round: the binding saved by ID still finds the visible one, at its new index,
        // and an old "#<index>" address binds nothing.
        OrderedSynth before;
        before.parameters.emplace_back ("1000", "CC 1 channel 1", "");
        before.parameters.back().hidden = true;
        before.parameters.emplace_back ("0", "Cutoff", "Filter");
        for (int i = 0; i < 2; ++i) before.parameters[(size_t) i].index = i;
        const auto first = describeParameters (before);
        const auto firstPages = generateControlPages ("part1", "ce.fake", "Fake", first);
        check (first.descriptors.size() == 1 && first.descriptors[0].definitionId == "0" && first.descriptors[0].index == 1
               && firstPages.size() == 1 && firstPages[0].slots[0].binding.parameterId == "0",
               "a hidden row is left out, and ID 0 is a real ID a generated page binds");
        OrderedSynth after;
        after.parameters.emplace_back ("0", "Cutoff", "Filter");
        after.parameters.emplace_back ("1000", "CC 1 channel 1", "");
        after.parameters.back().hidden = true;
        for (int i = 0; i < 2; ++i) after.parameters[(size_t) i].index = i;
        const auto second = describeParameters (after);
        const auto* found = second.find (firstPages[0].slots[0].binding.parameterId);
        check (found != nullptr && found->index == 0 && second.find ("#1") == nullptr,
               "a binding by ID survives a reorder, and an old #index binds nothing");

        PartParameterSync sync ("part1", synth);
        synth.listener->processorParameterChanged (&synth, 1, 0.5f);
        synth.listener->processorParameterChangeGestureBegin (&synth, 0);
        std::set<int> changed; std::vector<PartParameterSync::Gesture> gestures;
        check (sync.drain (changed, gestures) && changed == std::set<int> { 1 } && gestures.size() == 1 && gestures[0].begin,
               "a change and a gesture reach the controlling thread");
        const auto drain = [&]
        {
            changed.clear();
            gestures.clear();
            return sync.drain (changed, gestures);
        };
        const auto batch = [&]
        {
            for (int i : { 0, 1 })
                synth.listener->processorParameterChanged (&synth, i, 0.75f);
        };
        batch();
        check (drain() && sync.countsAsTouch (0) && ! sync.countsAsTouch (1),
               "a held gesture singles out one change in a batch");
        synth.listener->processorParameterChangeGestureEnd (&synth, 0);
        batch();
        check (drain() && sync.countsAsTouch (0), "include the final gesture value");
        batch();
        check (drain() && changed.size() == 2 && ! sync.countsAsTouch (0) && ! sync.countsAsTouch (1),
               "a preset updates both values without touching either");
        for (int i = 0; i < 2048; ++i)
            synth.listener->processorParameterPlayback (&synth, 1);
        check (drain() && changed == std::set<int> { 1 } && sync.edits().empty() && ! sync.countsAsTouch (1),
               "dense playback coalesces to one display refresh without an edit");
        check (! drain(), "playback drains once");
        synth.listener->processorParameterLabelChanged (&synth, 1);
        check (drain() && changed == std::set<int> { 1 } && sync.edits().empty() && ! sync.countsAsTouch (1),
               "a label alone refreshes the display without a touch");
        check (! drain(), "a label drains once");
        for (bool labelFirst : { true, false })
        {
            if (labelFirst) synth.listener->processorParameterLabelChanged (&synth, 1);
            synth.listener->processorParameterChanged (&synth, 1, 0.3f);
            if (! labelFirst) synth.listener->processorParameterLabelChanged (&synth, 1);
            synth.listener->processorParameterLabelChanged (&synth, 0);
            check (drain() && changed == std::set<int> { 0, 1 } && sync.edits() == std::set<int> { 1 }
                   && sync.countsAsTouch (1), "label refresh and hand edit in one drain preserve the edit");
        }
        synth.listener->processorParameterPlayback (&synth, 0);
        synth.listener->processorParameterChanged (&synth, 1, 0.5f);
        check (drain() && changed.size() == 2 && sync.edits() == std::set<int> { 1 } && sync.countsAsTouch (1),
               "one manual change remains learnable alongside playback");
    }

    const auto folder = fs::temp_directory_path() / ("hostage-extras-" + cb::uuidHex());
    fs::create_directories (folder);

    // -- the audio side ------------------------------------------------------------------------
    {
        constexpr double pi = 3.14159265358979323846;
        std::vector<float> left (48000), right (48000);
        for (size_t i = 0; i < left.size(); ++i) left[i] = right[i] = 0.5f * (float) std::sin (2 * pi * 440 * (double) i / 48000);
        const float* channels[] { left.data(), right.data() };
        check (audiofile::writeWav16 (folder / "kick.wav", channels, 2, 48000, 48000), "a WAV is written");

        OneShotSampler pads (folder);
        check (pads.load (0, "kick.wav", "Kick").wasOk(), "a pad loads our own WAV");
        pads.prepare (48000, 512);
        cr::AudioBuffer out (2, 512);
        auto block = out.block();
        cr::MidiEvents midi (16, 64);
        midi.noteOn (0, 1, 36, 127);
        pads.process (block, midi);
        float peak = 0;
        for (int i = 0; i < 512; ++i) peak = std::max (peak, std::abs (out.channel (0)[i]));
        check (peak > 0.3f, "the pad sounds on its note");
        const auto state = pads.getState();
        OneShotSampler again (folder);
        again.setState (state.data(), state.size());
        check (textOf (prop (itemOf (again.settings(), 0), "asset")) == "kick.wav", "the kit comes back from its state");

        // HoSTage's own effects: each makes sound of a click and a note, none runs away, and the
        // reverb goes on after the sound has stopped and has died away when its Decay is over.
        for (const auto& record : builtin::effectsModule().classes)
        {
            auto effect = builtin::createEffect (record.ceId, [] { return 120.0; });
            check (effect != nullptr && builtin::isEffect (*effect), ("HoSTage makes its own " + record.name).c_str());
            if (effect == nullptr) continue;
            effect->prepare (48000, 512);
            cr::AudioBuffer audio (2, 512);
            const auto blockPeak = [&] (bool sounding, int at)
            {
                auto run = audio.block();
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 512; ++i)
                        audio.channel (c)[i] = sounding ? 0.5f * (float) std::sin (2 * pi * 440 * (at + i) / 48000) : 0.0f;
                midi.clear();
                effect->process (run, midi);
                float most = 0;
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 512; ++i) most = std::max (most, std::isfinite (audio.channel (c)[i]) ? std::abs (audio.channel (c)[i]) : 100.0f);
                return most;
            };
            float loudest = 0, after = 0, end = 0;
            for (int b = 0; b < 94; ++b) loudest = std::max (loudest, blockPeak (true, b * 512));
            for (int b = 0; b < 94; ++b) after = std::max (after, blockPeak (false, 0));
            for (int b = 0; b < 470; ++b) end = blockPeak (false, 0);
            check (loudest > 0.02f && loudest < 2.0f, (record.name + " passes a note at a sensible level").c_str());
            check (end < 0.001f, (record.name + " falls silent in the end").c_str());
            if (record.name == "Reverb") check (after > 0.01f, "Reverb goes on after the note");
            const auto kept = effect->getState();
            check (effect->trySetState (kept.data(), kept.size()), (record.name + " takes its own state back").c_str());
        }

        // A song's stem beside the rack: silent while stopped, sounding once the clock runs,
        // from the region's start, at a device rate that is not the file's.
        {
            conspire::perf::PerformanceEngine engine;
            engine.prepare (44100, 512, 1);
            BackingFilePlayer stems (engine);
            stems.prepare (44100, 512);
            check (! stems.select ({ { pathText (folder / "missing.wav"), 0.0, 0.0, false } }).empty(), "a stem that is not there is refused");
            check (stems.select ({ { pathText (folder / "kick.wav"), 0.25, 0.75, true } }).empty(), "a stem is taken");
            cr::AudioBuffer heard (2, 512);
            auto heardBlock = heard.block();
            cr::MidiEvents none (16, 64);
            conspire::perf::MidiBuffer live;
            const auto peakOfBlock = [&]
            {
                engine.processBlock (512, live);
                stems.process (heardBlock, none);
                float most = 0;
                for (int i = 0; i < 512; ++i) most = std::max (most, std::abs (heard.channel (1)[i]));
                return most;
            };
            check (peakOfBlock() == 0.0f, "a stem is silent while the engine is stopped");
            engine.getTransport().start();
            float loudest = 0;
            for (int i = 0; i < 100; ++i) loudest = std::max (loudest, peakOfBlock());   // past the half second: it loops
            check (loudest > 0.3f && loudest < 0.6f, "a stem sounds while the engine runs");
            float last = 0;
            for (int i = 0; i < 20; ++i) { std::this_thread::sleep_for (std::chrono::milliseconds (10)); last = peakOfBlock(); }
            check (last > 0.3f, "the disk thread keeps a looping stem fed");
        }

        // Two stems follow the transport together. Each file is a ramp in one channel, so a
        // sample heard says which frame of the file it is: the left channel is the first stem's
        // place and the right channel the second's.
        {
            std::vector<float> ramp (48000), quiet (48000, 0.0f);
            for (size_t i = 0; i < ramp.size(); ++i) ramp[i] = 0.9f * (float) i / 48000.0f;
            const float* onLeft[] { ramp.data(), quiet.data() };
            const float* onRight[] { quiet.data(), ramp.data() };
            check (audiofile::writeWav16 (folder / "ramp-left.wav", onLeft, 2, 48000, 48000)
                   && audiofile::writeWav16 (folder / "ramp-right.wav", onRight, 2, 48000, 48000), "two ramps are written");
            conspire::perf::PerformanceEngine engine;
            engine.prepare (44100, 512, 1);
            BackingFilePlayer stems (engine);
            stems.prepare (44100, 512);
            check (stems.select ({ { pathText (folder / "ramp-left.wav"), 0.25, 0.75, true },
                                   { pathText (folder / "ramp-right.wav"), 0.25, 0.75, true } }).empty(), "two stems are taken");
            cr::AudioBuffer heard (2, 512);
            auto heardBlock = heard.block();
            cr::MidiEvents none (16, 64);
            conspire::perf::MidiBuffer live;
            // What the ramp reads `frames` device frames after the region's start (at 0.25 s).
            const auto rampAfter = [] (int frames) { return 0.9f * (0.25f + (float) frames / 44100.0f); };
            // Plays a block that starts `since` frames after Play: how many of its frames sounded,
            // or -1 when one of them was not at the transport's place or the two stems differed.
            const auto soundingIn = [&] (int since)
            {
                engine.processBlock (512, live);
                stems.process (heardBlock, none);
                int sounding = 0;
                for (int i = 0; i < 512; ++i)
                {
                    const auto first = heard.channel (0)[i], second = heard.channel (1)[i];
                    if (first == 0.0f && second == 0.0f) continue;
                    // 0.0001 on this ramp is about five frames.
                    if (first != second || std::abs (first - rampAfter (since + i)) > 0.0001f) return -1;
                    ++sounding;
                }
                return sounding;
            };
            engine.getTransport().start();
            check (soundingIn (0) == 512, "the stems start at the region's start, together");
            bool kept = true;
            for (int i = 1; i < 30; ++i) kept = soundingIn (i * 512) == 512 && kept;
            check (kept, "the stems run on with the transport");

            // Play again while playing: the transport goes back to its top, and so do the stems.
            // The disk thread has to read the start again, so some blocks are silent; what sounds
            // after them is where the transport is by then, in both stems.
            engine.getTransport().start();
            int sounded = 0, lastBlock = 0;
            bool inPlace = true;
            for (int i = 0; i < 40; ++i)             // 40 blocks: short of the loop's end
            {
                lastBlock = soundingIn (i * 512);
                inPlace = inPlace && lastBlock >= 0;
                sounded += std::max (0, lastBlock);
                std::this_thread::sleep_for (std::chrono::milliseconds (2));
            }
            check (inPlace, "a second Play restarts the stems, sample for sample together");
            check (sounded > 0 && lastBlock == 512, "the stems sound again after the second Play");

            // The playhead moved while playing: the stems go as far as it went.
            const auto tempo = engine.getTransport().getTempo();
            engine.getTransport().setPosition (engine.getTransport().getPositionPpq() - tempo / 60.0 * 0.2);   // 0.2 s back
            const int ahead = 40 * 512 - 8820;
            sounded = 0;
            inPlace = true;
            for (int i = 0; i < 3; ++i)
            {
                lastBlock = soundingIn (ahead + i * 512);
                inPlace = inPlace && lastBlock >= 0;
                sounded += std::max (0, lastBlock);
                std::this_thread::sleep_for (std::chrono::milliseconds (20));
            }
            check (inPlace && sounded > 0, "the stems follow a jump of the playhead");

            // A block the audio thread cannot take the stems in (the main thread has them: here
            // prepare(), over and over) is silent and counted, so the block after it sounds, in
            // place. It used to be read as a jump: a seek, and silence until the disk thread had
            // met it, so never one silent block alone. A stem this short is read whole when it
            // is taken, so nothing here waits for the disk.
            bool alone = false, anySilent = false;
            inPlace = true;
            for (int attempt = 0; attempt < 200 && ! alone; ++attempt)
            {
                check (stems.select ({ { pathText (folder / "ramp-left.wav"), 0.25, 0.0, false },
                                       { pathText (folder / "ramp-right.wav"), 0.25, 0.0, false } }).empty(), "two stems are taken again");
                // New stems start with the first block that gets them: that one first, alone.
                int before = soundingIn (0), silent = 0;
                inPlace = inPlace && before == 512;
                std::atomic<bool> busy { true };
                std::thread other ([&] { while (busy) { stems.prepare (44100, 512); std::this_thread::yield(); } });
                for (int i = 1; i < 60; ++i)             // 60 blocks: short of the stems' end
                {
                    const int now = soundingIn (i * 512);
                    inPlace = inPlace && now >= 0;
                    anySilent = anySilent || now == 0;
                    alone = alone || (now == 512 && before == 0 && silent == 1);
                    silent = now == 0 ? silent + 1 : 0;
                    before = now;
                }
                busy = false;
                other.join();
            }
            check (inPlace, "the stems stay with the transport past blocks the audio thread could not take them in");
            // Where the two threads never met there is nothing to tell.
            check (alone || ! anySilent, "a block the audio thread could not take the stems in is not read as a jump");

            // A loop of a few frames is taken at once (it used to be a seek for each repeat), and
            // a stem that does not loop plays to its last frame and is then silent.
            check (stems.select ({ { pathText (folder / "ramp-left.wav"), 0.5, 0.5001, true } }).empty(), "a loop of a few frames is taken");
            engine.processBlock (512, live);
            stems.process (heardBlock, none);
            check (std::abs (heard.channel (0)[300] - 0.45f) < 0.001f, "a loop of a few frames sounds");
            check (stems.select ({ { pathText (folder / "ramp-left.wav"), 0.5, 0.5 + 100.0 / 48000.0, false } }).empty(), "a short stem is taken");
            engine.processBlock (512, live);
            stems.process (heardBlock, none);
            // 100 file frames are 91.875 device frames: frame 91 lies in the last file frame.
            check (heard.channel (0)[91] > 0.1f && heard.channel (0)[93] == 0.0f, "a stem that does not loop plays its last frame and stops");
        }

        // The clock's sender: the audio thread queues a block's messages, a thread sends them.
        {
            using Bytes = std::vector<std::uint8_t>;
            struct Heard
            {
                std::mutex guard;
                std::vector<std::pair<std::uint8_t, std::chrono::steady_clock::time_point>> sent;
                Bytes statuses()
                {
                    const std::scoped_lock lock (guard);
                    Bytes all;
                    for (const auto& one : sent) all.push_back (one.first);
                    return all;
                }
            };
            const auto into = [] (Heard& heard)
            {
                return [&heard] (const std::uint8_t* bytes, std::size_t size)
                {
                    const std::scoped_lock lock (heard.guard);
                    if (size > 0) heard.sent.emplace_back (bytes[0], std::chrono::steady_clock::now());
                };
            };
            const std::uint8_t tick = 0xf8, start = 0xfa, stop = 0xfc;
            cr::MidiEvents block (4096, 8192);

            // In the order queued, each no earlier than its time; finish() sends what waits.
            {
                Heard heard;
                MidiClockSender sender (into (heard));
                const auto began = std::chrono::steady_clock::now();
                block.clear();
                block.add (0, &start, 1);
                block.add (0, &tick, 1);
                block.add (2400, &tick, 1);              // 50 ms on
                block.add (2400, &stop, 1);
                sender.push (block, 48000.0);
                for (int i = 0; i < 400 && heard.statuses().size() < 4; ++i) std::this_thread::sleep_for (std::chrono::milliseconds (5));
                sender.finish();
                check (heard.statuses() == Bytes { start, tick, tick, stop }, "the clock's messages go out in the order queued");
                check (heard.sent.size() == 4 && heard.sent[2].second - began >= std::chrono::milliseconds (49),
                       "a clock tick is not sent before its time");
            }

            // A port that is stuck while ticks pour in: ticks are lost, Start and Stop are not.
            {
                Heard heard;
                std::atomic<bool> stuck { true };
                {
                    MidiClockSender sender ([&, send = into (heard)] (const std::uint8_t* bytes, std::size_t size)
                    {
                        while (stuck) std::this_thread::sleep_for (std::chrono::milliseconds (1));
                        send (bytes, size);
                    });
                    block.clear();
                    block.add (0, &start, 1);
                    for (int i = 0; i < 3000; ++i) block.add (0, &tick, 1);
                    block.add (0, &stop, 1);
                    block.add (0, &start, 1);
                    block.add (0, &stop, 1);
                    sender.push (block, 48000.0);
                    check (sender.lostMessages() > 0 && sender.lostMessages() < 3000, "a flood of clock ticks loses ticks");
                    stuck = false;
                }                                        // the destructor is finish()
                Bytes transport;
                for (const auto status : heard.statuses()) if (status != tick) transport.push_back (status);
                check (transport == Bytes { start, stop, start, stop }, "a flood of clock ticks does not push Start and Stop out");
            }

            // finish() sends a Stop that waits and leaves the ticks that wait: nothing stale.
            {
                Heard heard;
                MidiClockSender sender (into (heard));
                block.clear();
                block.add (96000, &tick, 1);             // two seconds on
                block.add (97000, &tick, 1);
                block.add (98000, &stop, 1);
                sender.push (block, 48000.0);
                const auto began = std::chrono::steady_clock::now();
                sender.finish();
                check (heard.statuses() == Bytes { stop } && std::chrono::steady_clock::now() - began < std::chrono::seconds (1),
                       "ending the clock sends its Stop at once and no ticks after it");
            }

            // Blocks called for unevenly, two straight after one another every 100 ms, each
            // 50 ms long with a tick at its start: the ticks go out 50 ms apart, not in pairs.
            {
                Heard heard;
                MidiClockSender sender (into (heard));
                for (int pair = 0; pair < 6; ++pair)
                {
                    for (int i = 0; i < 2; ++i)
                    {
                        block.clear();
                        block.add (0, &tick, 1);
                        sender.push (block, 48000.0, 2400);
                    }
                    std::this_thread::sleep_for (std::chrono::milliseconds (100));
                }
                sender.finish();
                auto closest = (std::chrono::steady_clock::duration::max)();   // in brackets: windows.h may have a max of its own
                for (size_t i = 1; i < heard.sent.size(); ++i)
                    closest = std::min (closest, heard.sent[i].second - heard.sent[i - 1].second);
                check (heard.sent.size() == 12 && closest >= std::chrono::milliseconds (25),
                       "blocks that follow one another give evenly spaced clock ticks");
            }
        }

        SnapshotStore store (folder / "snapshots");
        cr::AudioBuffer render (2, 96000);
        for (int i = 0; i < 96000; ++i) render.channel (0)[i] = render.channel (1)[i] = 0.5f * (float) std::sin (2 * pi * 440 * i / 48000.0);
        check (store.put ("fp:1/2", render, 48000), "a snapshot is stored");
        const auto back = store.get ("fp:1/2");
        float backPeak = 0;
        for (int i = 0; i < back.frames(); ++i) backPeak = std::max (backPeak, std::abs (back.channel (0)[i]));
        check (back.channels() == 1 && back.frames() == 32000 && std::abs (backPeak - 0.5f) < 0.02f && store.count() == 1,
               "it reads back as two seconds of 16 kHz mono");

        FeedbackTap tap;
        tap.listen (true);
        tap.prepare (48000);
        cr::AudioBuffer feed (2, 4096);
        long long n = 0;
        for (int w = 0; w < 7; ++w)
        {
            for (int i = 0; i < 4096; ++i, ++n) feed.channel (0)[i] = feed.channel (1)[i] = 0.3f * (float) std::sin (2 * pi * 1000 * (double) n / 48000);
            tap.process (feed.block());
        }
        FeedbackFinder finder;
        const auto nowMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now().time_since_epoch()).count();
        const int hz = finder.poll (tap, nowMs);
        check (std::abs (hz - 1000) <= 2, "a steady 1 kHz tone is found");
    }

    // -- products and shows --------------------------------------------------------------------
    {
        check (show::fileNameFor ("Friday: Paradiso") == "Friday Paradiso.hostageshow" && show::fileNameFor ("../..").empty(),
               "a show's file name");

        const auto install = folder / "install";
        player::Template from;
        from.standalone = install / "HoSTage";
        from.companions = { install / "HoSTagePluginScanner", install / "HoSTagePluginWorker" };
        from.vst3Bundle = install / "HoSTage.vst3";
        touch (from.standalone); touch (from.companions[0]); touch (from.companions[1]);
        touch (from.vst3Bundle / "Contents" / "x86_64-linux" / "HoSTage.so");
        touch (from.vst3Bundle / "Contents" / "Resources" / "shows" / "Theirs.hostageshow");
        from.webRoot = install / "web" / "dist";
        touch (from.webRoot / "host.html", "<html></html>");
        touch (folder / "Gig.hostageshow", "{}");
        fs::create_directories (folder / "out");

        player::Request request;
        request.name = "Stage: Left";
        request.appId = "8f3a0000-0000-4000-8000-000000000001";
        request.shows = { folder / "Gig.hostageshow" };
        request.destination = folder / "out";
        const auto made = player::plan (from, request);
        fs::path actual;
        const auto result = player::execute (made, &actual);
        const auto manifest = readHostageManifestBeside (actual / "Standalone");
        check (result.wasOk() && made.notes.empty() && manifest.player && manifest.appId == "8F3A0000-0000-4000-8000-000000000001"
               && manifest.showFileName == "Gig.hostageshow"
               && fs::is_regular_file (actual / "Standalone" / "Stage Left")
               && fs::is_regular_file (actual / "Standalone" / "web" / "dist" / "host.html")
               && fs::is_regular_file (actual / "VST3" / "HoSTage.vst3" / "Contents" / "web" / "dist" / "host.html")
               && fs::is_regular_file (actual / "VST3" / "HoSTage.vst3" / "Contents" / "x86_64-linux" / "HoSTagePluginWorker")
               && ! fs::exists (actual / "VST3" / "HoSTage.vst3" / "Contents" / "Resources" / "shows" / "Theirs.hostageshow")
               && fs::is_regular_file (actual / "VST3" / "HoSTage.vst3" / "Contents" / "Resources" / "shows" / "Gig.hostageshow"),
               "a player is made: programs, helpers, manifest and show, and not the template's own show");

       #if defined (_WIN32)
        const auto common = folder / "Common";
        const auto local = folder / L"\u0414\u0430\u043D\u043D\u044B\u0435";
        const auto systemBundle = common / "VST3" / "System.vst3";
        const auto userBundle = local / "Programs" / "Common" / "VST3" / "User.vst3";
        const auto binary = fs::path ("Contents") / "x86_64-win" / "hostage.json";
        const auto json = R"({"product":{"name":"Gig","appId":"8F3A0000-0000-4000-8000-000000000001"}})";
        const auto oldCommon = cb::pathFromEnvironment ("CommonProgramFiles");
        const auto oldLocal = cb::pathFromEnvironment ("LOCALAPPDATA");
        _wputenv_s (L"CommonProgramFiles", common.c_str());
        _wputenv_s (L"LOCALAPPDATA", local.c_str());
        touch (userBundle / binary, json);
        const auto standalone = install / "Standalone" / "Gig.exe";
        check (player::findSiblingVst3 (standalone, hostageOwnAppId).empty(), "skip another product's user bundle");
        check (player::findSiblingVst3 (standalone, manifest.appId) == userBundle, "find the matching per-user VST3");
        touch (systemBundle / binary, json);
        check (player::findSiblingVst3 (standalone, manifest.appId) == systemBundle, "prefer a matching system VST3");
        _wputenv_s (L"LOCALAPPDATA", oldLocal.c_str());
        _wputenv_s (L"CommonProgramFiles", oldCommon.c_str());
       #endif

        product::Request build;
        build.project = product::Project::fromVar (fromJson (R"({"productName":"Super Rack!","version":"1.0","appId":")"
                                                             + std::string (hostageOwnAppId) + "\"}"));
        build.show = folder / "Gig.hostageshow";
        build.destination = folder / "out";
        const auto problems = product::problemsWith (from, build, true);
        check (problems.size() == 1 && txt::contains (problems[0], "HoSTage's own")
               && product::setupFileName (build.project) == "SuperRack-Setup-1.0.exe",
               "a product may not take HoSTage's own identity");
    }

    std::error_code ignored;
    fs::remove_all (folder, ignored);
    if (failures == 0) std::printf ("all extras checks passed\n");
    return failures == 0 ? 0 : 1;
}
