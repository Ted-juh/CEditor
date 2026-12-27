// RackHostTests — Hostage's live multi-part rack over the real AudioProcessorGraph.
//
// These drive the PRODUCTION graph host — the same topology, connections, transactions and
// mixer the app will run — with stub instruments instead of real VST3s, so the whole thing is
// provable on any machine with no plug-ins installed and no audio device opened. A stub
// instrument outputs a known DC level while any of its notes is held and records every MIDI
// message it receives, which turns routing, layering, splitting, mixing, panic and
// replacement into numeric assertions.
//
// The gain nodes ramp over one block to avoid clicks, so tests that change the mixer process
// one settle block before asserting a level — the same thing a listener's ear would do.

#include "InstrumentHost/InstrumentRackHost.h"
#include "InstrumentHost/InterfaceChannelMap.h"
#include "InstrumentHost/EffectAnalysis.h"
#include "InstrumentHost/PluginWorkerBoundary.h"
#include "StubSynthProcessor.h"
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace
{
int failures = 0;

void check (bool cond, const juce::String& label)
{
    std::cout << (cond ? "  PASS  " : "  FAIL  ") << label << std::endl;
    if (! cond) ++failures;
}

bool near (float value, float wanted, float tolerance = 0.001f)
{
    return std::abs (value - wanted) <= tolerance;
}

using conspire::host::InstrumentRackHost;
using conspire::host::Performance;
using conspire::host::PartMidiRules;
using conspire::host::LayerGroup;
using StubSynth = conspire::test::StubSynthProcessor;   // shared with InstrumentHostServiceTests

struct ThrowingWorkerSynth final : StubSynth, conspire::host::PluginWorkerBoundary
{
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override
    {
        throw std::runtime_error ("test isolated-worker failure");
    }

    void terminateWorker() noexcept override { terminated = true; }
    bool workerIsRunning() const noexcept override { return running; }

    bool terminated = false;
    bool running = true;
};

struct StoppedWorkerSynth final : StubSynth, conspire::host::PluginWorkerBoundary
{
    bool workerIsRunning() const noexcept override { return false; }
    void terminateWorker() noexcept override { terminated = true; }
    bool terminated = false;
};

struct ThrowingEffect final : conspire::test::StubEffectProcessor
{
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override
    {
        throw std::runtime_error ("test effect failure");
    }
};

int noteOnsIn (const StubSynth& stub)
{
    int count = 0;
    for (const auto& m : stub.received)
        if (m.isNoteOn())
            ++count;
    return count;
}

//==============================================================================
struct Rig
{
    Rig()
    {
        host.prepare (48000.0, 64);
    }

    /** Runs one block through the real graph; midi is consumed. */
    void process()
    {
        buffer.clear();
        host.getGraph().processBlock (buffer, midi);
        midi.clear();
    }

    /** One block for gain ramps to land, then one to assert on. */
    void settle()
    {
        process();
        process();
    }

    void noteOn (int channel, int note, int velocity = 100)
    {
        midi.addEvent (juce::MidiMessage::noteOn (channel, note, (juce::uint8) velocity), 0);
    }

    void noteOff (int channel, int note)
    {
        midi.addEvent (juce::MidiMessage::noteOff (channel, note), 0);
    }

    StubSynth* load (const juce::String& partId, float amp = 0.25f,
                     const juce::String& ceId = "stub.synth")
    {
        auto stub = std::make_unique<StubSynth> (amp);
        auto* raw = stub.get();
        const auto generation = host.beginLoad (partId);
        if (! host.commitLoad (partId, generation, std::move (stub),
                               { ceId, "C:\\VST3\\Stub.vst3", "Stub Synth", "Test" }))
            return nullptr;
        return raw;
    }

    float level (int channel = 0) const
    {
        return buffer.getSample (channel, buffer.getNumSamples() - 1);
    }

    InstrumentRackHost host;
    juce::AudioBuffer<float> buffer { 2, 64 };
    juce::MidiBuffer midi;
};

//==============================================================================
void testLayeringAndMixing()
{
    std::cout << "\nlayering and mixing" << std::endl;

    Rig rig;
    const auto a = rig.host.addPart();
    const auto b = rig.host.addPart();
    auto* stubA = rig.load (a, 0.25f);
    auto* stubB = rig.load (b, 0.5f);
    check (stubA != nullptr && stubB != nullptr, "both parts commit an instrument");
    check (near ((float) stubA->preparedRate, 48000.0f),
           "a committed instrument is prepared with the engine's rate");

    rig.noteOn (1, 60);
    rig.process();
    check (stubA->activeNotes == 1 && stubB->activeNotes == 1,
           "one incoming note reaches both parts — a layer by default");
    check (near (rig.level (0), 0.75f) && near (rig.level (1), 0.75f),
           "the stereo mix is the sum of both parts");

    check (rig.host.setVolume (b, 0.5f), "volume accepts");
    rig.settle();
    check (near (rig.level (0), 0.5f), "part volume scales its contribution");

    check (rig.host.setPan (b, -1.0f), "pan accepts");
    rig.settle();
    check (near (rig.level (0), 0.5f) && near (rig.level (1), 0.25f),
           "hard-left pan removes the part from the right side only");
}

void testSplitsAndRouting()
{
    std::cout << "\nsplits, channels, velocity and transpose" << std::endl;

    Rig rig;
    const auto low = rig.host.addPart();
    const auto high = rig.host.addPart();
    auto* stubLow = rig.load (low);
    auto* stubHigh = rig.load (high);

    PartMidiRules lowRules;
    lowRules.keyHigh = 59;
    PartMidiRules highRules;
    highRules.keyLow = 60;
    check (rig.host.setMidiRules (low, lowRules) && rig.host.setMidiRules (high, highRules),
           "key-split rules accept");

    rig.noteOn (1, 40);
    rig.process();
    check (stubLow->activeNotes == 1 && stubHigh->activeNotes == 0,
           "a low note plays the low side of the split only");

    rig.noteOff (1, 40);
    rig.noteOn (1, 72);
    rig.process();
    check (stubLow->activeNotes == 0 && stubHigh->activeNotes == 1,
           "a high note plays the high side only");
    rig.noteOff (1, 72);
    rig.process();

    PartMidiRules channelTwo;
    channelTwo.channel = 2;
    rig.host.setMidiRules (high, channelTwo);
    rig.noteOn (1, 72);
    rig.process();
    check (stubHigh->activeNotes == 0, "a channel rule shuts out other channels");
    rig.noteOff (1, 72);
    rig.process();

    PartMidiRules transposed;
    transposed.transpose = 12;
    rig.host.setMidiRules (low, transposed);
    stubLow->received.clear();
    rig.noteOn (1, 60);
    rig.process();
    check (! stubLow->received.empty()
             && stubLow->received.front().isNoteOn()
             && stubLow->received.front().getNoteNumber() == 72,
           "transpose reaches the instrument as the shifted note");

    // The core invariant, proven through the whole graph: exclude the key, then release.
    PartMidiRules excluding;
    excluding.keyLow = 0;
    excluding.keyHigh = 10;
    rig.host.setMidiRules (low, excluding);
    stubLow->received.clear();
    rig.noteOff (1, 60);
    rig.process();
    check (! stubLow->received.empty() && stubLow->received.front().isNoteOff()
             && stubLow->received.front().getNoteNumber() == 72
             && stubLow->activeNotes == 0,
           "the note-off follows the note the instrument actually received");
}

void testMuteSoloDisable()
{
    std::cout << "\nmute, solo, disable" << std::endl;

    Rig rig;
    const auto a = rig.host.addPart();
    const auto b = rig.host.addPart();
    auto* stubA = rig.load (a, 0.25f);
    auto* stubB = rig.load (b, 0.5f);

    rig.noteOn (1, 60);
    rig.settle();
    check (near (rig.level(), 0.75f), "both parts sounding to start");

    rig.host.setMute (a, true);
    rig.settle();
    check (near (rig.level(), 0.5f), "mute silences the part's audio");
    check (stubA->activeNotes == 1, "without touching its notes or state");

    rig.host.setMute (a, false);
    rig.host.setSolo (b, true);
    rig.settle();
    check (near (rig.level(), 0.5f), "solo leaves only the soloed part audible");

    rig.host.setSolo (b, false);
    rig.settle();
    check (near (rig.level(), 0.75f), "releasing solo restores the mix");

    stubA->received.clear();
    rig.host.setEnabled (a, false);
    rig.settle();
    bool aGotPanic = false;
    for (const auto& m : stubA->received)
        if (m.isNoteOff() || (m.isController() && m.getControllerNumber() == 123))
            aGotPanic = true;
    check (aGotPanic && stubA->activeNotes == 0, "disabling a part panics its notes");
    check (near (rig.level(), 0.5f), "and removes it from the mix");

    rig.noteOn (1, 62);
    rig.process();
    check (stubA->activeNotes == 0 && stubB->activeNotes == 2,
           "a disabled part receives no new notes; the rest of the rack does");
}

void testLoadTransactions()
{
    std::cout << "\nload transactions" << std::endl;

    Rig rig;
    const auto a = rig.host.addPart();
    const auto b = rig.host.addPart();
    auto* stubA = rig.load (a, 0.25f);
    rig.load (b, 0.5f);

    rig.noteOn (1, 60);
    rig.settle();
    check (near (rig.level(), 0.75f), "two instruments sounding before the replacement");

    // The rapid-selection race: two tickets, the older callback loses.
    const auto stale = rig.host.beginLoad (a);
    const auto fresh = rig.host.beginLoad (a);
    check (! rig.host.commitLoad (a, stale, std::make_unique<StubSynth> (0.9f),
                                  { "stub.other", "", "Other", "Test" }),
           "a stale generation is refused");
    check (rig.host.getInstrument (a) == stubA,
           "and the part still holds the instrument it had");

    auto replacement = std::make_unique<StubSynth> (0.125f);
    auto* stubA2 = replacement.get();
    check (rig.host.commitLoad (a, fresh, std::move (replacement),
                                { "stub.other", "", "Other", "Test" }),
           "the newest generation commits");
    check (rig.host.getInstrument (a) == stubA2, "and the part now holds the replacement");

    rig.settle();
    check (noteOnsIn (*stubA2) == 0 && stubA2->received.empty(),
           "the replacement receives no stray note-offs from its predecessor's notes");
    check (near (rig.level(), 0.5f),
           "the other part kept sounding through the whole replacement");

    rig.noteOn (1, 64);
    rig.settle();
    check (stubA2->activeNotes == 1 && near (rig.level(), 0.625f),
           "the replacement plays from the next note on");

    const auto abandoned = rig.host.beginLoad (b);
    juce::ignoreUnused (abandoned);   // the candidate failed to construct; nothing commits
    check (rig.host.partHasInstrument (b) && near (rig.level(), 0.625f),
           "a load that never commits leaves the previous instrument untouched");

    check (! rig.host.commitLoad ("no-such-part", 1, std::make_unique<StubSynth>(), {}),
           "an unknown part is refused");
    check (rig.host.beginLoad ("no-such-part") == 0, "beginLoad refuses it too");
}

void testStateCaptureRestore()
{
    std::cout << "\ncapture and restore" << std::endl;

    Rig rig;
    const auto a = rig.host.addPart();
    const auto b = rig.host.addPart();
    auto* stubA = rig.load (a, 0.25f, "stub.alpha");
    rig.load (b, 0.5f, "stub.beta");
    stubA->patch = 17;
    check(!rig.host.holdPartSoundMark(a, true), "selecting a part creates no mark");
    check(rig.host.markPartSound(a), "mark captures the current plug-in");
    stubA->patch = 42;
    const auto working = rig.host.captureTargetBlob(a);
    check(rig.host.holdPartSoundMark(a, true) && stubA->patch == 17, "holding recalls the marked patch");
    check(rig.host.captureTargetBlob(a) == working && rig.host.captureState().findPart(a)->stateBlobBase64 == *working,
          "document and history captures retain the working sound during comparison");
    check(!rig.host.hasPartSoundMark(b), "the other part has its own mark");
    check(rig.host.holdPartSoundMark(a, false) && stubA->patch == 42, "release recalls the working patch");

    PartMidiRules split;
    split.keyHigh = 59;
    rig.host.setMidiRules (a, split);
    rig.host.setVolume (a, 0.7f);
    rig.host.focusPart (b);

    // Through real JSON, like the document will actually travel.
    const auto json = juce::JSON::toString (rig.host.captureState().toVar());

    Performance restored;
    check (Performance::fromVar (juce::JSON::parse (json), restored), "the capture parses back");

    Rig rig2;
    const auto unresolved = rig2.host.loadModel (restored);
    check (unresolved.size() == 2, "loadModel reports every part awaiting its instrument");
    check (rig2.host.getPerformance().focusedPartId == b, "focus restores");
    check (! rig2.host.partHasInstrument (a), "structure first — no instruments yet");

    for (const auto& u : unresolved)
    {
        auto stub = std::make_unique<StubSynth>();
        auto* raw = stub.get();
        const auto generation = rig2.host.beginLoad (u.partId);
        check (rig2.host.commitLoad (u.partId, generation, std::move (stub),
                                     { u.ceId, u.modulePath, "Stub Synth", "Test" }),
               "an unresolved part commits through the normal transaction");
        if (u.partId == a)
            check (raw->patch == 42, "matching identity restores the captured state");
    }

    const auto* partA = rig2.host.getPerformance().findPart (a);
    check (partA != nullptr && partA->midi.keyHigh == 59
             && juce::approximatelyEqual (partA->volume, 0.7f),
           "rules and mixer values restore");

    // A different class must not inherit the blob.
    check(rig2.host.markPartSound(a), "the restored instrument can acquire its own mark");
    const auto generation = rig2.host.beginLoad (a);
    auto other = std::make_unique<StubSynth>();
    auto* otherRaw = other.get();
    rig2.host.commitLoad (a, generation, std::move (other),
                          { "stub.gamma", "", "Other", "Test" });
    check(!rig2.host.hasPartSoundMark(a), "replacing an instrument invalidates its sound mark");
    check (otherRaw->patch == 0, "a different class identity gets no restored state");
    check (rig2.host.getPerformance().findPart (a)->stateBlobBase64.isEmpty(),
           "and the stale blob is cleared rather than kept misleading");
}

void testWillBeRemovedHook()
{
    std::cout << "\nonInstrumentWillBeRemoved" << std::endl;

    Rig rig;
    std::vector<juce::String> fired;
    bool firedBeforeDestruction = true;
    std::shared_ptr<bool> watchedFlag;

    rig.host.onInstrumentWillBeRemoved = [&] (const juce::String& partId, juce::AudioProcessor& p)
    {
        fired.push_back (partId);
        if (auto* stub = dynamic_cast<StubSynth*> (&p);
            stub != nullptr && stub->destroyedFlag != nullptr && *stub->destroyedFlag)
            firedBeforeDestruction = false;
        juce::ignoreUnused (watchedFlag);
    };

    const auto a = rig.host.addPart();
    const auto b = rig.host.addPart();

    auto* stubA = rig.load (a, 0.25f);
    watchedFlag = std::make_shared<bool> (false);
    stubA->destroyedFlag = watchedFlag;

    // Replacement destroys the old instrument.
    rig.load (a, 0.5f);
    check (fired.size() == 1 && fired.back() == a, "replacement announces the old instrument");
    check (*watchedFlag, "which is then actually destroyed");

    // Unload destroys.
    rig.load (b, 0.25f);
    fired.clear();
    rig.host.unloadInstrument (b);
    check (fired.size() == 1 && fired.back() == b, "unload announces");

    // Part removal destroys.
    fired.clear();
    rig.host.removePart (a);
    check (fired.size() == 1 && fired.back() == a, "part removal announces");

    // A whole-rack teardown announces every live instrument.
    const auto c = rig.host.addPart();
    rig.load (c, 0.25f);
    fired.clear();
    rig.host.loadModel (Performance::create());
    check (fired.size() == 1 && fired.back() == c, "loadModel teardown announces");

    check (firedBeforeDestruction,
           "every announcement arrived while the instrument was still alive");
}

void testUnloadAndRemove()
{
    std::cout << "\nunload and remove" << std::endl;

    Rig rig;
    const auto a = rig.host.addPart();
    const auto b = rig.host.addPart();
    auto* stubA = rig.load (a, 0.25f, "stub.alpha");
    rig.load (b, 0.5f, "stub.beta");
    stubA->patch = 7;

    check (rig.host.unloadInstrument (a), "unload accepts a loaded part");
    check (! rig.host.partHasInstrument (a), "the instrument is gone");
    check (rig.host.getPerformance().findPart (a) != nullptr
             && rig.host.getPerformance().findPart (a)->pluginCeId == "stub.alpha",
           "the part and its identity remain");

    auto* reloaded = rig.load (a, 0.25f, "stub.alpha");
    check (reloaded != nullptr && reloaded->patch == 7,
           "reloading the same class resumes from the state captured at unload");

    rig.noteOn (1, 60);
    rig.settle();
    check (near (rig.level(), 0.75f), "both parts sounding before removal");

    check (rig.host.removePart (a), "removePart accepts");
    check (rig.host.getPerformance().findPart (a) == nullptr, "the part leaves the document");
    rig.settle();
    check (near (rig.level(), 0.5f), "its audio leaves the mix, the other part plays on");

    check (! rig.host.removePart (a), "removing it again is refused");
}
} // namespace

// Plug-in delay compensation: it happens, and it is not this code that does it.
//
// This file used to carry a comment saying the opposite — "the graph does not compensate
// parallel paths (a live rack keeps every path as fast as its plug-ins allow)" — and a
// compensation pass was written against it before anyone checked. juce::AudioProcessorGraph
// has done PDC all along: RenderSequenceBuilder::createRenderingOpsForNode takes
// getInputLatencyForNode over every node's inputs and inserts DelayChannelOps for the shorter
// ones (juce_AudioProcessorGraph.cpp, JUCE 8.0.7, around lines 1136-1258). Adding a second
// pass on top made the FAST path arrive 128 samples LATE — compensated twice.
//
// So this test exists to stop the claim coming back. It is not testing our code; it is
// pinning a behaviour of JUCE's that the rack depends on and that nothing else here would
// notice losing.
//
// The stub effect it uses reports its latency AND incurs it. Against one that reports without
// delaying — StubEffectProcessor, which is right for the amplitude tests it serves — the graph
// would align paths that were never misaligned and this test would pass while proving nothing.
// One part driving another: the destination takes the source's chain OUTPUT — after its
// zone and its modules — and the source keeps playing its own instrument too.
void testInputMidiOutput()
{
    struct Tracker final : conspire::test::StubEffectProcessor
    {
        bool producesMidi() const override { return true; }
        bool held=false, fail=false;
        void processBlock(juce::AudioBuffer<float>& audio,juce::MidiBuffer& midi) override
        {
            if (fail) throw std::runtime_error("input tracker failed");
            const bool high=audio.getMagnitude(0,0,audio.getNumSamples())>0.1f;
            midi.clear();
            if (held!=high)
                midi.addEvent(high ? juce::MidiMessage::noteOn(1,63,(juce::uint8)100) : juce::MidiMessage::noteOff(1,63),0);
            held=high;
        }
    };
    Rig rig;
    rig.host.prepare(48000,64,2);
    const auto input=rig.host.addLiveInput();
    rig.host.configureLiveInput(input,0,false,0);
    const auto target=rig.host.addPart();
    auto* synth=rig.load(target);
    check(rig.host.setPartMidiSource(target,input),"a guitar input is available as an instrument MIDI source");
    rig.noteOn(1,60); rig.process();
    check(synth->activeNotes==0,"an input without a MIDI-producing insert stays silent");
    const auto effect=rig.host.addEffectSlot(input);
    rig.host.commitEffectLoad(effect,rig.host.beginEffectLoad(effect),std::make_unique<Tracker>(),{"pitch","stub","Pitch tracker","Test"});
    const auto render=[&](float level)
    {
        rig.buffer.clear();
        juce::FloatVectorOperations::fill(rig.buffer.getWritePointer(0),level,64);
        rig.midi.clear();
        rig.host.getGraph().processBlock(rig.buffer,rig.midi);
    };
    render(.3f);
    check(synth->activeNotes==1 && synth->received.back().getNoteNumber()==63,
          "the pitch tracker plays its detected note on the selected instrument");
    rig.host.setEffectBypassed(effect,true); render(.3f);
    check(synth->activeNotes==0,"bypassing the generating insert releases its sounding notes");
    rig.host.setEffectBypassed(effect,false); render(0); render(.3f);
    check(synth->activeNotes==1,"the same input can play again after bypass");
    rig.host.removeEffectSlot(effect); render(.3f);
    check(synth->activeNotes==0 && rig.host.getPerformance().findPart(target)->midiSourcePartId==input,
          "removing the generator releases the sound and retains the chosen input");
    const auto replacement=rig.host.addEffectSlot(input);
    auto tracker=std::make_unique<Tracker>();
    auto* control=tracker.get();
    rig.host.commitEffectLoad(replacement,rig.host.beginEffectLoad(replacement),std::move(tracker),{"pitch","stub","Pitch tracker","Test"});
    render(.3f);
    control->fail=true;
    render(.3f);
    auto failures=rig.host.takeProcessorFailures();
    render(.3f);
    check(failures.size()==1 && synth->activeNotes==0,"a failed pitch tracker releases the destination instrument");
}

void testMidiRouting()
{
    std::cout << "\none part driving another" << std::endl;

    Rig rig;
    const auto a = rig.host.addPart();
    const auto b = rig.host.addPart();
    auto* stubA = rig.load (a);
    auto* stubB = rig.load (b);

    // A transposes up an octave. Routed through A, B must hear the SHIFTED note: that is the
    // difference between "after A's chain" and "a copy of the keyboard".
    PartMidiRules up;
    up.transpose = 12;
    rig.host.setMidiRules (a, up);

    check (rig.host.setPartMidiSource (b, a), "B takes its MIDI from A");
    check (rig.host.getPerformance().findPart (b)->midiSourcePartId == a, "and the document says so");

    stubA->received.clear();
    stubB->received.clear();
    rig.noteOn (1, 60);
    rig.process();
    check (! stubA->received.empty() && stubA->received.front().getNoteNumber() == 72,
           "A still plays its own instrument, transposed");
    check (! stubB->received.empty() && stubB->received.front().isNoteOn()
             && stubB->received.front().getNoteNumber() == 72,
           "and B hears A's output — the transposed note, not the keyboard's");
    rig.noteOff (1, 60);
    rig.process();
    check (stubA->activeNotes == 0 && stubB->activeNotes == 0, "the release reaches both");

    // B's own zone still applies to what arrives: one rule for notes, however they came.
    PartMidiRules bass;
    bass.keyHigh = 48;
    rig.host.setMidiRules (b, bass);
    stubB->received.clear();
    rig.noteOn (1, 60);
    rig.process();
    check (stubB->received.empty(), "B's zone filters the routed note like a keyboard note");
    rig.noteOff (1, 60);
    rig.process();
    rig.host.setMidiRules (b, {});

    // Loops are refused at the model: A from B while B is from A, and a part from itself.
    check (! rig.host.setPartMidiSource (a, b), "A from B would loop and is refused");
    check (! rig.host.setPartMidiSource (a, a), "a part cannot take its MIDI from itself");
    check (! rig.host.setPartMidiSource (b, "no-such-part"), "an unknown source is refused");
    check (rig.host.getPerformance().findPart (a)->midiSourcePartId.isEmpty(), "and nothing changed");

    // A chain of three: C from B from A. The keyboard reaches C through both.
    const auto c = rig.host.addPart();
    auto* stubC = rig.load (c);
    check (rig.host.setPartMidiSource (c, b), "C from B");
    check (! rig.host.setPartMidiSource (a, c), "A from C would close the loop through B");
    stubC->received.clear();
    rig.noteOn (1, 60);
    rig.process();
    check (! stubC->received.empty() && stubC->received.front().getNoteNumber() == 72,
           "C hears the note through B and A");
    rig.noteOff (1, 60);
    rig.process();

    auto& set=const_cast<Performance&>(rig.host.getPerformance()).setlist;
    set.transpose=3;
    rig.host.refreshShowTranspose();
    stubC->received.clear();
    rig.noteOn(1,60); rig.process();
    check (!stubC->received.empty() && stubC->received.front().getNoteNumber()==75,
           "three chained instruments apply the set transpose only once");
    rig.noteOff(1,60); rig.process();
    set.transpose=0;
    rig.host.refreshShowTranspose();

    // Back to the keyboard: an empty source is the default feed again.
    check (rig.host.setPartMidiSource (b, {}), "B back to the keyboard");
    stubB->received.clear();
    rig.noteOn (1, 60);
    rig.process();
    check (! stubB->received.empty() && stubB->received.front().getNoteNumber() == 60,
           "and hears the keyboard's note untransposed");
    rig.noteOff (1, 60);
    rig.process();

    // Removing a source hands its dependents back to the keyboard, never wires them to nothing.
    rig.host.setPartMidiSource (c, a);
    rig.host.removePart (a);
    check (rig.host.getPerformance().findPart (c)->midiSourcePartId.isEmpty(),
           "C is back on the keyboard once A is gone");
    stubC->received.clear();
    rig.noteOn (1, 62);
    rig.process();
    check (! stubC->received.empty() && stubC->received.front().getNoteNumber() == 62,
           "and plays");
    rig.noteOff (1, 62);
    rig.process();

    // The routing survives a save and a load.
    rig.host.setPartMidiSource (c, b);
    const auto saved = rig.host.captureState().toVar();
    Rig rig2;
    const auto unresolved = rig2.host.loadModel ([&saved]
    {
        Performance restored;
        Performance::fromVar (saved, restored);
        return restored;
    }());
    check (rig2.host.getPerformance().findPart (c) != nullptr
             && rig2.host.getPerformance().findPart (c)->midiSourcePartId == b,
           "a restored rack keeps who drives whom");
}

void testLatencyCompensation()
{
    std::cout << "\nplug-in delay compensation" << std::endl;

    constexpr int lateBy = 128;

    Rig rig;
    const auto fast = rig.host.addPart();
    const auto slow = rig.host.addPart();
    rig.load (fast);
    rig.load (slow);

    const auto busId = rig.host.addBus ("Layer");
    rig.host.setPartDestination (fast, busId);
    rig.host.setPartDestination (slow, busId);

    // One insert on the slow part, which really does hold its signal back.
    const auto effectId = rig.host.addEffectSlot (slow);
    const auto generation = rig.host.beginEffectLoad (effectId);
    rig.host.commitEffectLoad (effectId, generation,
                               std::make_unique<conspire::test::DelayingEffectProcessor> (lateBy),
                               { "stub-delay", {}, "Delay", "Test" });

    check (rig.host.partLatencySamples (slow) == lateBy,
           "the reported cost of a part is what its plug-ins cost");
    check (rig.host.partLatencySamples (fast) == 0, "and a part with no inserts costs nothing");

    // Where the sound starts, in samples from the note. Both parts hold a DC level while a
    // note is down, so the summed output is a staircase: one step per part arriving. One step
    // means they arrived together; two means a flam.
    const auto firstAbove = [&rig] (float threshold)
    {
        rig.noteOn (1, 60);
        for (int block = 0, offset = 0; block < 16; ++block, offset += rig.buffer.getNumSamples())
        {
            rig.process();
            const auto* samples = rig.buffer.getReadPointer (0);
            for (int i = 0; i < rig.buffer.getNumSamples(); ++i)
                if (std::abs (samples[i]) > threshold)
                    return offset + i;
        }
        return -1;
    };

    const auto reset = [&rig]
    {
        rig.noteOff (1, 60);
        for (int i = 0; i < 12; ++i)
            rig.process();
    };

    const auto anything = firstAbove (0.01f);
    reset();
    const auto both = firstAbove (0.3f);          // one part alone is 0.25
    reset();

    check (anything >= 0 && both >= 0, "the rack makes sound at all");
    check (anything == both,
           "the layered parts start together — one step in the output, not two");
    check (anything == lateBy,
           "and both arrive when the slower one does, which is the whole of compensation");

    // The graph's own number, which is the one worth reporting anywhere. It is not a sum this
    // file computes; it is what the render sequence actually costs.
    check (rig.host.getGraph().getLatencySamples() == lateBy,
           "the graph reports the same latency it is compensating for");
    check (rig.host.graphLatencySamples() == lateBy, "and the rack passes that number on");

    // A return chain is on the master path too, and a sum walked over PARTS cannot see it.
    // This is the case that made the hand-rolled report wrong rather than merely redundant:
    // the DAW is told one number for the whole instance, and a short one puts every note
    // early against every other track in the project.
    constexpr int wetLatency = 512;
    const auto returnId = rig.host.addReturn ("Verb");
    rig.host.setSendLevel (fast, returnId, 1.0f);
    const auto wetEffect = rig.host.addEffectSlot (returnId);
    const auto wetGeneration = rig.host.beginEffectLoad (wetEffect);
    rig.host.commitEffectLoad (wetEffect, wetGeneration,
                               std::make_unique<conspire::test::DelayingEffectProcessor> (wetLatency),
                               { "stub-delay", {}, "Delay", "Test" });

    check (rig.host.graphLatencySamples() == wetLatency,
           "a laggy return is the longest path, and the graph knows it");
    int worstPart = 0;
    for (const auto& part : rig.host.getPerformance().parts)
        worstPart = juce::jmax (worstPart, rig.host.partLatencySamples (part.partId));
    check (worstPart + rig.host.masterLatencySamples() < rig.host.graphLatencySamples(),
           "while a sum walked over parts and the master chain comes out SHORT — which is "
           "exactly what the product used to hand the DAW");
}

void testConfigurationMidiDelivery()
{
    std::cout << "\nconfiguration MIDI delivery" << std::endl;

    juce::uint8 payload[] { 0x7f, 0x7f, 0x08, 0x02, 0x00, 0x00 };
    juce::MidiBuffer messages;
    messages.addEvent (juce::MidiMessage::createSysExMessage (payload, 6), 0);

    Rig software;
    const auto softwarePart = software.host.addPart();
    auto* stub = software.load (softwarePart);
    check (stub != nullptr && software.host.sendPartMidi (softwarePart, messages),
           "configuration MIDI queues for a loaded software instrument");
    check (stub != nullptr && stub->received.empty(), "the controlling thread does not call the plug-in directly");
    software.process();
    check (stub != nullptr && stub->received.size() == 1 && stub->received[0].isSysEx(),
           "the queued MTS message reaches the instrument in its next audio block");

    Rig hardware;
    const auto hardwarePart = hardware.host.addPart();
    InstrumentRackHost::HardwareConfig config;
    config.midiOutputId = "capture";
    config.midiOutputName = "Capture output";
    check (hardware.host.setHardwareConfig (hardwarePart, config), "a hardware destination configures");
    std::vector<juce::MidiMessage> captured;
    hardware.host.setHardwareMidiSink (hardwarePart, [&captured] (const juce::MidiBuffer& buffer)
    {
        for (const auto metadata : buffer)
            captured.push_back (metadata.getMessage());
    });
    check (hardware.host.sendPartMidi (hardwarePart, messages)
             && captured.size() == 1 && captured[0].isSysEx(),
           "the same configuration path sends immediately to hardware");
}

void testProcessorFailureContainment()
{
    std::cout << "\nprocessor failure containment" << std::endl;

    {
        Rig rig;
        const auto broken = rig.host.addPart();
        const auto healthy = rig.host.addPart();
        const auto generation = rig.host.beginLoad (broken);
        auto worker = std::make_unique<ThrowingWorkerSynth>();
        auto* workerBoundary = worker.get();
        check (rig.host.commitLoad (broken, generation, std::move (worker),
                                    { "throwing-synth", {}, "Throwing Synth", "Test" }),
               "a throwing instrument commits behind the guard");
        rig.load (healthy, 0.5f);

        rig.noteOn (1, 60);
        rig.process();
        check (near (rig.level(), 0.5f),
               "an instrument exception is silenced while another part keeps sounding");
        check (! rig.host.partHasInstrument (broken),
               "the failed instrument is no longer exposed to the editor or parameter path");
        const auto incidents = rig.host.takeProcessorFailures();
        check (incidents.size() == 1 && incidents[0].targetId == broken
                 && incidents[0].name == "Throwing Synth" && ! incidents[0].effect,
               "the controlling thread receives one named instrument incident");
        check (workerBoundary->terminated,
               "the controlling thread terminates a failed isolated worker even without retry");
        check (rig.host.takeProcessorFailures().isEmpty(),
               "the incident edge is consumed once rather than reported every block");
    }

    {
        Rig rig;
        const auto part = rig.host.addPart();
        auto worker = std::make_unique<StoppedWorkerSynth>();
        auto* workerBoundary = worker.get();
        check (rig.host.commitLoad (part, rig.host.beginLoad (part), std::move (worker),
                                    { "stopped-worker", {}, "Stopped Worker", "Test" }),
               "a worker fixture commits without starting transport");
        const auto incidents = rig.host.takeProcessorFailures();
        check (incidents.size() == 1 && incidents[0].targetId == part,
               "control-thread polling detects a worker that died while transport was stopped");
        check (workerBoundary->terminated,
               "the stopped worker is terminated through the same failure boundary");
    }

    {
        Rig rig;
        const auto part = rig.host.addPart();
        rig.load (part, 0.25f);
        const auto effectId = rig.host.addEffectSlot (part);
        rig.host.setEffectFailSilent (effectId, true);
        rig.noteOn (1, 60);
        rig.process();
        check (near (rig.level(), 0.0f), "an unresolved fail-silent insert closes the path");
        rig.host.setEffectBypassed (effectId, true);
        rig.process();
        check (near (rig.level(), 0.25f), "explicit bypass of an unresolved insert restores the dry signal");
        rig.host.setEffectBypassed (effectId, false);
        const auto generation = rig.host.beginEffectLoad (effectId);
        check (rig.host.commitEffectLoad (effectId, generation,
                                          std::make_unique<ThrowingEffect>(),
                                          { "throwing-effect", {}, "Throwing Effect", "Test" }),
               "a throwing effect commits behind the guard");

        rig.noteOn (1, 60);
        rig.process();
        check (near (rig.level(), 0.0f), "a failed amp simulator configured for silence stays quiet");
        rig.host.setEffectFailSilent (effectId, false);
        rig.process();
        check (near (rig.level(), 0.25f),
               "an effect exception restores the dry block instead of interrupting the part");
        check (! rig.host.effectHasProcessor (effectId),
               "the failed effect is no longer exposed for direct calls");
        const auto incidents = rig.host.takeProcessorFailures();
        check (incidents.size() == 1 && incidents[0].targetId == effectId
                 && incidents[0].name == "Throwing Effect" && incidents[0].effect,
               "the controlling thread receives one named effect incident");
    }
}

void testSongTail()
{
    Rig rig;
    auto old=rig.host.addPart();
    auto* oldSynth=rig.load(old,.16f);
    rig.noteOn(1,60); rig.settle();
    Performance next;
    rig.host.loadModel(std::move(next),true);
    rig.process();
    check(near(rig.level(),.16f),"a held note continues across the actual replacement of a setlist rack");
    auto fresh=rig.host.addPart();
    auto* newSynth=rig.load(fresh,.24f);
    rig.noteOn(1,67); rig.settle();
    check(near(rig.level(),.4f) && oldSynth->activeNotes==1 && newSynth->activeNotes==1,
          "a new note sounds in the new rack beside the old chord and never retriggers the old instrument");
    for (int pedal : {66,69})
    {
        rig.midi.addEvent (juce::MidiMessage::controllerEvent (1,pedal,0), 0);
        rig.process();
        check (std::any_of (oldSynth->received.begin(),oldSynth->received.end(),[&](const auto& m) {
            return m.isControllerOfType (pedal) && m.getControllerValue()==0;
        }), "retired song receives release for hold pedal " + juce::String (pedal));
    }
    rig.noteOff(1,60); rig.process();
    check(oldSynth->activeNotes==0,"a physical key release reaches the retired instrument");
    rig.host.panicAll(); rig.settle();
    check(near(rig.level(),0),"Panic silences both songs");
}

void testSmoothEffectBypass()
{
    {
        conspire::host::EffectAnalysis analysis;
        analysis.prepare (10240);
        // Four 100 ms windows in one callback, with no intermediate UI polls.
        juce::AudioBuffer<float> input (1,4096), output (1,4096);
        input.clear(); output.clear();
        std::fill_n (input.getWritePointer (0),1024,.5f);
        std::fill_n (output.getWritePointer (0),1024,.5f);
        std::fill_n (output.getWritePointer (0,1024),1024,.25f);
        analysis.before (input); analysis.after (output);
        auto reading = analysis.reading();
        auto levels = reading["outputHistory"];
        check (levels.size()==40 && std::abs ((float)levels[36]+6.02f)<.1f
               && std::abs ((float)levels[37]+12.04f)<.1f && (float)levels[38]<-80.f,
               "late UI poll preserves the actual loud, quiet and silent effect windows");
        check (std::abs ((float)reading["tail"]-.1f)<.001f && reading["label"].toString()=="Silent",
               "a tail between UI polls is measured in audio time and ends at silence");
        analysis.prepare (48000);
        check (analysis.reading().isVoid(), "restarting audio clears the previous effect reading");
    }
    struct Delay final : conspire::test::StubEffectProcessor
    {
        Delay() {setLatencySamples(0);}
        double getTailLengthSeconds() const override {return .03;}
        void processBlock(juce::AudioBuffer<float>& audio,juce::MidiBuffer&) override
        {
            for(int n=0;n<audio.getNumSamples();++n)
            {
                float wet=echo[(size_t)position];
                echo[(size_t)position]=audio.getSample(0,n)*.5f;
                position=(position+1)%(int)echo.size();
                for(int ch=0;ch<audio.getNumChannels();++ch) audio.setSample(ch,n,wet);
            }
        }
        std::array<float,768> echo {};
        int position=0;
    };
    Rig rig;
    const auto id=rig.host.addPart();
    rig.load(id);
    const auto effect=rig.host.addEffectSlot(id);
    const auto generation=rig.host.beginEffectLoad(effect);
    rig.host.commitEffectLoad(effect,generation,std::make_unique<Delay>(),{"echo",{},"Echo","Test"});
    rig.noteOn(1,60);
    for(int i=0;i<15;++i) rig.process();
    const auto wet=rig.level();
    for(int i=0;i<150;++i) rig.process();
    const auto tap=rig.host.effectMeasurement(effect);
    check(tap.isObject() && std::abs((float)tap["gain"]+6.02f)<.1f && tap["inputBands"].size()==8
          && tap["outputHistory"].size()==40,"the insert tap measures a half-amplitude echo and provides spectrum and level history");
    rig.host.setEffectMix(effect,0.5f);
    for (int i=0;i<12;++i) rig.process();
    check (near (rig.level(), .1875f), "half-wet insert blends the delayed signal with the original");
    rig.host.setEffectMix(effect,0);
    for (int i=0;i<12;++i) rig.process();
    check (near (rig.level(), .25f), "dry insert mix keeps the rack signal and the effect stays loaded");
    rig.host.setEffectMix(effect,1);
    for (int i=0;i<12;++i) rig.process();
    rig.host.setEffectBypassed(effect,true);
    rig.process();
    check(wet>.1f && std::abs(rig.buffer.getSample(0,0)-wet)<.005f,
          "bypassing a live echo starts from the previous output without a level jump");
    for(int i=0;i<4;++i) rig.process();
    check(rig.level()>.32f,"the old echo still sounds beside the bypassed dry instrument");
    for(int i=0;i<35;++i) rig.process();
    check(near(rig.level(),.25f),"the effect stops receiving new input and its tail decays to the dry level");
}

void testLayerVoiceAllocationAndCrossfade()
{
    std::cout << "\nlayer voice allocation, dynamic layers and crossfade" << std::endl;

    {
        Rig rig;
        const auto a = rig.host.addPart();
        const auto b = rig.host.addPart();
        const auto ordinary = rig.host.addPart();
        auto* stubA = rig.load (a);
        auto* stubB = rig.load (b);
        auto* stubOrdinary = rig.load (ordinary);

        LayerGroup group;
        group.layerGroupId = "voices";
        group.allocation = "roundRobin";
        group.members.add ({ a, 0.0f, 1.0f, 0.0f });
        group.members.add ({ b, 0.0f, 1.0f, 0.0f });
        const_cast<Performance&> (rig.host.getPerformance()).layerGroups.add (group);
        rig.host.refreshLayerRouting();

        rig.noteOn (1, 60);
        rig.process();
        rig.noteOn (1, 64);
        rig.process();
        const auto attack = rig.host.lastLayerNote();
        check (attack.key == 64 && attack.channel == 1 && attack.serial >= 2
                 && attack.velocityByPart[0] == 0 && attack.percentByPart[1] == 100
                 && attack.velocityByPart[2] == attack.velocity,
               "the Layers view receives the actual round-robin winner and ungrouped destination");
        check (stubA->activeNotes == 1 && stubB->activeNotes == 1,
               "round-robin assigns successive notes to successive layer members");
        check (stubOrdinary->activeNotes == 2,
               "an ungrouped part retains the ordinary keyboard fan-out");

        rig.noteOff (1, 60);
        rig.noteOff (1, 64);
        rig.process();
        check (stubA->activeNotes == 0 && stubB->activeNotes == 0,
               "note-offs return to the destinations chosen by their note-ons");
    }

    {
        Rig rig;
        const auto soft = rig.host.addPart();
        const auto hard = rig.host.addPart();
        auto* softStub = rig.load (soft);
        auto* hardStub = rig.load (hard);

        LayerGroup group;
        group.layerGroupId = "velocity";
        group.source = "velocity";
        group.members.add ({ soft, 0.0f, 0.49f, 0.0f });
        group.members.add ({ hard, 0.5f, 1.0f, 0.0f });
        const_cast<Performance&> (rig.host.getPerformance()).layerGroups.add (group);
        rig.host.refreshLayerRouting();

        rig.noteOn (1, 60, 30);
        rig.process();
        check (softStub->activeNotes == 1 && hardStub->activeNotes == 0,
               "a soft strike reaches only the soft velocity layer");
        rig.noteOff (1, 60);
        rig.process();
        rig.noteOn (1, 62, 110);
        rig.process();
        check (softStub->activeNotes == 0 && hardStub->activeNotes == 1,
               "a hard strike reaches only the hard velocity layer");
    }

    {
        Rig rig;
        const auto left = rig.host.addPart();
        const auto right = rig.host.addPart();
        rig.load (left, 0.25f);
        rig.load (right, 0.5f);
        const auto macroId = rig.host.addMacro ("Blend");

        LayerGroup group;
        group.layerGroupId = "morph";
        group.source = "macro";
        group.macroId = macroId;
        group.members.add ({ left, 0.0f, 0.45f, 0.05f });
        group.members.add ({ right, 0.55f, 1.0f, 0.05f });
        const_cast<Performance&> (rig.host.getPerformance()).layerGroups.add (group);
        rig.host.refreshLayerRouting();

        rig.noteOn (1, 60);
        rig.settle();
        check (near (rig.level(), 0.25f),
               "a macro crossfade starts on the first instrument while both hold the note");
        rig.host.setLayerMacroValue (macroId, 1.0f);
        rig.settle();
        check (near (rig.level(), 0.5f),
               "moving the macro morphs held audio to the second instrument");
    }
}

void testStereoMeters()
{
    std::cout << "\nstereo output meters" << std::endl;
    conspire::host::StereoPeakMeter meter;
    juce::AudioBuffer<float> audio (2, 64);
    audio.clear();
    audio.setSample (0, 2, -1.25f);
    audio.setSample (1, 4, 0.3f);
    meter.capture (audio);
    check (near (audio.getSample (0, 2), -1.25f), "meter capture leaves audio untouched");
    audio.clear();
    meter.capture (audio);
    const auto peak = meter.drain();
    check (near (peak.left, 1.25f) && near (peak.right, 0.3f),
           "stereo peaks retain a one-sample overload across quieter blocks");
    const auto empty = meter.drain();
    check (near (empty.left, 0) && near (empty.right, 0), "draining starts a fresh interval");

    Rig rig;
    const auto part = rig.host.addPart();
    rig.load (part, 0.8f);
    const auto bus = rig.host.addBus ("Synths");
    const auto send = rig.host.addReturn ("Space");
    rig.host.setPartDestination (part, bus);
    rig.host.setVolume (part, 0.5f);
    rig.host.setPan (part, 0.5f);
    rig.host.setSendLevel (part, send, 0.5f);
    rig.host.setBusLevel (bus, 0.5f);
    rig.host.setReturnLevel (send, 0.5f);
    rig.host.setMasterLevel (0.5f);
    for (const auto& chain : { part, bus, send, juce::String ("master") })
    {
        const auto id = rig.host.addEffectSlot (chain);
        check (rig.host.commitEffectLoad (id, rig.host.beginEffectLoad (id),
                   std::make_unique<conspire::test::StubEffectProcessor> (0.5f),
                   { "stub.effect", "stub", "Half", "Test" }), "meter fixture installs its insert");
    }
    rig.noteOn (1, 60);
    for (int i = 0; i < 64; ++i) rig.process(); // settle ramps and graph latency compensation
    rig.host.drainMeters();
    rig.process();
    const auto readings = rig.host.drainMeters();
    auto expect = [&] (const juce::String& id, float left, float right)
    {
        for (const auto& reading : readings)
            if (reading.id == id)
            {
                check (near (reading.left, left) && near (reading.right, right),
                       "post-insert/fader meter matches stereo audio for " + id);
                return;
            }
        check (false, "missing meter " + id);
    };
    expect (part, 0.1f, 0.2f);
    expect (bus, 0.025f, 0.05f);
    expect (send, 0.0125f, 0.025f);
    expect ("@master", 0.009375f, 0.01875f);
    check (near (rig.level (0), 0.009375f) && near (rig.level (1), 0.01875f),
           "metering does not change the final mix");
    rig.host.setMute (part, true);
    for (int i = 0; i < 64; ++i) rig.process();
    rig.host.drainMeters();
    rig.process();
    for (const auto& reading : rig.host.drainMeters())
        check (near (reading.left, 0) && near (reading.right, 0), "mute reaches downstream output meters");
    rig.host.removePart (part);
    rig.host.removeBus (bus);
    rig.host.removeReturn (send);
    const auto remaining = rig.host.drainMeters();
    check (remaining.size() == 2 && remaining[0].id == "@master" && remaining[1].id == "@output:0", "removed channels leave no dangling meter entries");
}

void testSoundcheckMeter()
{
    std::cout << "\nSoundcheck peak and RMS" << std::endl;
    conspire::host::SoundcheckMeter meter;
    conspire::host::SoundcheckMeter::Reading reading;
    juce::AudioBuffer<float> audio (2, 4);
    audio.clear();
    meter.capture (audio, 48000);
    check (meter.read (reading) && reading.samples == 0, "inactive measurement has no samples");
    meter.start (1);
    meter.capture (audio, 48000);
    check (meter.read (reading) && reading.token == 1 && reading.samples == 8 && reading.energy == 0,
           "processed silence is a real zero-level measurement");
    for (int channel = 0; channel < 2; ++channel)
        for (int sample = 0; sample < 4; ++sample) audio.setSample (channel, sample, -0.5f);
    meter.capture (audio, 48000);
    check (meter.read (reading) && reading.samples == 16 && near (reading.peak, 0.5f)
           && near ((float) std::sqrt (reading.energy / reading.samples), std::sqrt (0.125f)),
           "RMS includes the silent passage instead of averaging block peaks");
    check (near (audio.getSample (0, 0), -0.5f), "soundcheck leaves the audio unchanged");
    meter.stop();
    meter.capture (audio, 48000);
    meter.read (reading);
    check (reading.samples == 16, "stopped measurement no longer accumulates");
    meter.start (2);
    meter.capture (audio, 48000);
    audio.setSize (2, 12); audio.clear();
    meter.capture (audio, 48000);
    meter.read (reading);
    check (reading.token == 2 && reading.samples == 32 && near ((float) reading.energy, 2)
           && near ((float) std::sqrt (reading.energy / reading.samples), 0.25f),
           "new passage resets and unequal block sizes are weighted by samples");
    meter.start (3);
    audio.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
    meter.capture (audio, 48000); meter.read (reading);
    check (reading.invalid, "nonfinite audio invalidates the passage");

    Rig rig;
    const auto part = rig.host.addPart();
    rig.load (part, 0.8f);
    rig.host.setMasterLevel (0.5f);
    rig.noteOn (1, 60); rig.settle();
    rig.host.soundcheckMeter.start (1); rig.process(); rig.host.soundcheckMeter.stop();
    rig.host.soundcheckMeter.read (reading);
    check (reading.samples == 128 && near (reading.peak, 0.4f)
           && near ((float) std::sqrt (reading.energy / reading.samples), 0.4f),
           "real graph soundcheck measures the main output after the master fader");
    check (near ((float) reading.seconds, 64.0f / 48000.0f, 0.000001f), "duration counts frames, not stereo samples");
}

void testGroupSolo()
{
    Rig r;
    auto& host=r.host;
    host.setOutputPairs(2);
    host.prepare(48000,64);
    r.buffer.setSize(4,64);
    const auto a=host.addPart(), b=host.addPart();
    r.load(a,.1f); r.load(b,.2f);
    const auto group=host.addBus("Band"), keys=host.addBus("Keys");
    host.setBusDestination(keys,group);
    host.setPartDestination(a,keys);
    const auto monitor=host.addReturn("Wedge");
    host.setReturnOutput(monitor,1);
    host.setSendLevel(a,monitor,.5f);
    host.setSendLevel(b,monitor,.5f);
    r.noteOn(1,60); r.settle();
    check(near(r.level(),.3f) && near(r.level(2),.15f),"desk fixture includes dry paths and monitor sends");
    host.setGroupSwitch(keys,true,true); r.settle();
    check(near(r.level(),.1f) && near(r.level(2),.05f),"soloing a nested bus passes its parent and its source sends");
    host.setGroupSwitch(monitor,true,true); r.settle();
    check(near(r.level(),.1f) && near(r.level(2),.15f),"adding a soloed return includes both sends without restoring other dry paths");
    host.setGroupSwitch(keys,true,false); r.settle();
    check(near(r.level(),0) && near(r.level(2),.15f),"soloing a monitor alone leaves PA silent");
    host.setGroupSwitch(monitor,false,true); r.settle();
    host.setReturnLevel(monitor,.5f); r.settle();
    check(near(r.level(2),0),"the return stays muted while its fader moves");
    Performance read;
    check(Performance::fromVar(host.getPerformance().toVar(),read) && read.findReturn(monitor)->mute
          && !read.findReturn(monitor)->solo,"group mute survives reload and group solo clears");
    host.clearSolos(); r.settle();
    check(near(r.level(),.3f) && near(r.level(2),0),"clear solos restores PA and preserves monitor mute");
}

void testShowTranspose()
{
    using namespace conspire;
    perf::Setlist set;
    set.transpose=-3;
    perf::SetlistItem song;
    song.itemId="first";
    song.transpose=5;
    set.items.add(song);
    check (set.playingTranspose()==-3, "set transpose applies before recalling a song");
    set.currentIndex=0;
    perf::Setlist restored;
    check (perf::setlistFromVar(perf::setlistToVar(set),restored) && restored.playingTranspose()==2,
           "song and show transpose survive save and add at recall");
    host::PartMidiFilterProcessor filter;
    filter.prepareToPlay(48000,64);
    host::PartMidiRules rules;
    rules.transpose=12;
    rules.keyLow=60;
    rules.keyHigh=60;
    filter.getCore().setRules(rules);
    filter.setShowTranspose(restored.playingTranspose());
    juce::AudioBuffer<float> audio(2,64);
    juce::MidiBuffer midi;
    const auto play=[&] (juce::MidiMessage message)
    {
        midi.clear();
        midi.addEvent(message,3);
        filter.processBlock(audio,midi);
        for (const auto event : midi)
            if (event.getMessage().isNoteOnOrOff()) return event.getMessage().getNoteNumber();
        return -1;
    };
    check (play(juce::MidiMessage::noteOn(1,60,(juce::uint8)100))==74,"show key adds to the part key after zone selection");
    filter.setShowTranspose(-3);
    check (play(juce::MidiMessage::noteOff(1,60))==74,"changing the show key releases the pitch already sounding");
    check (play(juce::MidiMessage::noteOn(1,60,(juce::uint8)100))==69,"the next attack uses the new key");
}

void testHeldModulePreview()
{
    conspire::host::PartMidiFilterProcessor filter;
    filter.prepareToPlay(48000,64);
    juce::AudioBuffer<float> audio(2,64);
    juce::MidiBuffer midi;
    auto render = [&] {
        filter.processBlock(audio,midi);
        juce::Array<int> notes;
        for (const auto event : midi)
            if (auto m=event.getMessage(); m.isNoteOnOrOff())
                notes.add(m.isNoteOn()?m.getNoteNumber():-m.getNoteNumber());
        midi.clear();
        return notes;
    };
    midi.addEvent(juce::MidiMessage::noteOn(1,60,(juce::uint8)90),0);
    midi.addEvent(juce::MidiMessage::noteOn(1,67,(juce::uint8)110),0);
    check(render()==juce::Array<int>{60,67},"preview begins with the unmodified chord");
    auto slot=conspire::perf::MidiSlot::create("key","preview");
    slot.fx.transpose=12;
    filter.previewModule({slot});
    check(render()==juce::Array<int>{-60,-67,72,79},"preview replays both held keys through the proposed module");
    filter.previewModule({});
    check(render()==juce::Array<int>{-72,-79,60,67},"cancelling restores the original held chord");
    midi.addEvent(juce::MidiMessage::noteOff(1,60),0);
    midi.addEvent(juce::MidiMessage::noteOff(1,67),0);
    check(render()==juce::Array<int>{-60,-67} && render().isEmpty(),"releases leave no audition notes sounding");
}

void testPanicReachesMidiInserts()
{
    std::cout << "\npanic reaches MIDI inserts" << std::endl;
    conspire::host::PartMidiFilterProcessor processor;
    processor.prepareToPlay (48000.0, 64);

    auto latch = conspire::perf::MidiSlot::create ("latch", "latch-1");
    latch.mod.latchOn = true;
    processor.setMidiChain ({ latch });

    juce::AudioBuffer<float> audio (2, 64);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    midi.addEvent (juce::MidiMessage::noteOff (1, 60), 12);
    processor.processBlock (audio, midi);

    int noteOns = 0, noteOffs = 0;
    for (const auto metadata : midi)
    {
        noteOns += metadata.getMessage().isNoteOn() ? 1 : 0;
        noteOffs += metadata.getMessage().isNoteOff() ? 1 : 0;
    }
    check (noteOns == 1 && noteOffs == 0, "the latch holds its note after the key is released");

    processor.requestPanic();
    midi.clear();
    processor.processBlock (audio, midi);
    noteOffs = 0;
    for (const auto metadata : midi)
        noteOffs += metadata.getMessage().isNoteOff()
                    && metadata.getMessage().getNoteNumber() == 60 ? 1 : 0;
    check (noteOffs == 1, "panic releases the note held inside the MIDI insert chain");
}


void testPartShortcutBanks()
{
    Rig r;
    const auto page=r.host.addControlPage("Manual",true);
    auto* row=new juce::DynamicObject();
    const juce::var keepRowAlive(row);
    row->setProperty("id",page);
    row->setProperty("shortcut",0);
    row->setProperty("sequential",true);
    r.host.setControllerNavigation(juce::var(juce::Array<juce::var>{juce::var(row)}));
    const auto first=r.host.addPart(), second=r.host.addPart();
    r.load(first); r.load(second);
    const auto& rack=r.host.getPerformance();
    check(rack.shortcutBanks.size()==2 && rack.shortcutBanks[0].index==1 && rack.shortcutBanks[1].index==2,
          "two instances get distinct banks and preserve the manual bank");
    check(r.host.renameShortcutBank(2,second,"Lead") && !r.host.renameShortcutBank(2,first,"wrong"),
          "bank renaming addresses the instance");
    r.load(second);
    conspire::host::Performance recalled;
    check(conspire::host::Performance::fromVar(rack.toVar(),recalled) && recalled.shortcutBanks.size()==2
          && recalled.bankName(recalled.shortcutBanks[1])=="Lead" && recalled.bankName(recalled.shortcutBanks[0])=="Stub Synth",
          "replacing and recalling instruments retains independent bank names");
    auto legacy=rack.toVar();
    legacy.getDynamicObject()->removeProperty("shortcutBanks");
    check(conspire::host::Performance::fromVar(legacy,recalled) && recalled.shortcutBanks.size()==2
          && recalled.controlShortcuts()==rack.controlShortcuts(),"older racks gain banks without moving shortcuts");
    row->setProperty("shortcut",10);
    r.host.setControllerNavigation(juce::var(juce::Array<juce::var>{juce::var(row)}));
    r.host.removePart(second);
    check(rack.shortcutBanks[1].partId.isEmpty() && rack.controlShortcuts().contains(10),"deleting a part retains assigned bank as manual");
    r.host.removeControlPage(page);
    check(!rack.controlShortcuts().contains(10) && !rack.findPage(page),"removing ADSR clears the shortcut");
}

void testMasterEq()
{
    using namespace conspire::host;
    auto measure = [] (const MasterEqSettings& settings, double rate, double hz)
    {
        MasterEqDSP dsp; dsp.set(settings); dsp.prepare(rate);
        juce::AudioBuffer<float> audio(2, 256);
        double energy = 0; int count = 0;
        for (int block = 0; block < 160; ++block)
        {
            for (int n = 0; n < 256; ++n)
            {
                const auto x = (float) (0.1 * std::sin(2 * juce::MathConstants<double>::pi * hz * (block * 256 + n) / rate));
                audio.setSample(0,n,x); audio.setSample(1,n,x);
            }
            dsp.process(audio);
            for (int n = 0; n < 256; ++n)
            {
                const auto y = audio.getSample(0,n);
                if (!std::isfinite(y) || y != audio.getSample(1,n)) return -999.0;
                if (block > 80) { energy += y*y; ++count; }
            }
        }
        return 20 * std::log10(std::sqrt(energy/count) / (0.1/std::sqrt(2.0)));
    };
    for (double rate : {44100.0, 48000.0, 96000.0})
    {
        MasterEqSettings settings; settings.enabled=true;
        settings.graphic=true;
        for (int b=0;b<8;++b)
        {
            settings.graphicGain[b]=6;
            check(std::abs(measure(settings,rate,settings.centres[b])-6)<0.10,
                  "graphic EQ applies displayed gain at its band's centre");
            settings.graphicGain[b]=0;
        }
        settings.selectSize(4);
        settings.graphicGain[0]=-9; settings.graphicGain[3]=6;
        check(measure(settings,rate,35)<-8 && measure(settings,rate,16000)>5,
              "four-band bass and treble shelves extend to the spectrum edges");
        settings.selectSize(16); settings.graphicGain[10]=-7;
        settings.selectSize(32); settings.graphicGain={}; settings.graphicGain[22]=6;
        check(std::abs(measure(settings,rate,2500)-6)<0.1,"32-band bell reaches marked gain");
        MasterEqSettings restored;
        restored.update(settings.toVar());
        restored.selectSize(16);
        check(restored.graphicGain[10]==-7,"inactive 16-band edits survive serialization");
        restored.selectSize(4);
        check(restored.graphicGain[0]==-9 && restored.graphicGain[3]==6,"both shelf edits survive size changes");
        settings.graphic=false;

        check(std::abs(measure(settings,rate,500)) < 0.05, "flat EQ preserves stereo level");
        settings.gain[1]=6;
        check(std::abs(measure(settings,rate,500)-6) < 0.05, "bell boosts centre frequency by 6 dB");
        settings.gain[1]=-6;
        check(std::abs(measure(settings,rate,500)+6) < 0.05, "bell cuts centre frequency by 6 dB");
        settings.enabled=false; settings.output=12;
        check(std::abs(measure(settings,rate,500)) < 0.05, "bypass bypasses bands and output trim");
        settings.enabled=true; settings.gain[1]=0; settings.output=-6;
        check(std::abs(measure(settings,rate,500)+6) < 0.05, "EQ output trim applies once");
    }
    Rig rig;
    const auto part = rig.host.addPart();
    rig.load(part, 0.25f);
    rig.settle();
    const auto dry = rig.level();
    MasterEqSettings eq; eq.enabled=true; eq.output=-6;
    rig.host.setMasterEq(eq.toVar());
    for (int i=0;i<240;++i) rig.process();
    check(std::abs(rig.level() - dry * std::pow(10.0f,-6.0f/20.0f)) < 0.0001f,
          "Master EQ is in the real master signal path");
    eq.enabled=false; rig.host.setMasterEq(eq.toVar());
    for (int i=0;i<240;++i) rig.process();
    check(std::abs(rig.level()-dry)<0.0001f, "bypassing master EQ restores graph output");

    Performance source = Performance::create(), restored;
    source.masterEq.graphic=true; source.masterEq.graphicGain[5]=-7; source.masterEq.userCurves[1][2]=3;
    source.masterEq.enabled=true; source.masterEq.gain[2]=-4.5; source.masterEq.frequency[2]=3200;
    source.masterEq.q[2]=2.1; source.masterEq.output=-3;
    check(Performance::fromVar(juce::JSON::parse(juce::JSON::toString(source.toVar())),restored)
          && juce::JSON::toString(source.masterEq.toVar()) == juce::JSON::toString(restored.masterEq.toVar()),
          "all Master EQ settings survive rack JSON round trip");
}

int main()
{
    std::cout << "RackHost tests" << std::endl;
    {
        struct Headphones final : conspire::host::ListenDevice
        {
            float peak=0;
            std::map<std::string,std::string> outputs() override { return {}; }
            bool select(const std::string&,int) override { return true; }
            void write(const float* left,const float*,int frames,int) noexcept override
            {
                peak=0;
                for(int i=0;i<frames;++i) peak=std::max(peak,std::abs(left[i]));
            }
        };
        Rig rig;
        auto phones=std::make_shared<Headphones>();
        rig.host.attachListenDevice(phones);
        auto one=rig.host.addPart(), two=rig.host.addPart();
        rig.load(one,0.125f);rig.load(two,0.375f);
        rig.host.setListenPair(-1,true);
        rig.host.setMute(two,true);
        rig.host.listenTo(two);
        rig.noteOn(1,60);rig.settle();
        check(near(rig.level(),0.125f) && near(phones->peak,0.375f),
              "external headphones receive muted part two while the stereo Main carries only part one");
        rig.host.listenTo(two,false);rig.settle();
        check(near(rig.level(),0.125f) && near(phones->peak,0),
              "releasing Listen silences only the external headphone feed");
        rig.host.listenTo(two);rig.host.setStandbyOutputs(true);rig.settle();
        phones->peak=0;rig.settle();
        check(near(phones->peak,0) && near(rig.level(),0),"spare mode cannot leak headphone audio");
    }
    {
        conspire::host::InputPerformanceTools tools;
        tools.prepare(48000);
        juce::AudioBuffer<float> audio(2,4096);
        audio.clear();
        tools.command("tune");
        for(int n=0;n<4096;++n)
            audio.setSample(0,n,(float)std::sin(n*juce::MathConstants<double>::twoPi*440/48000));
        tools.process(audio);
        check(near((float)tools.state()["frequency"],440,2) && audio.getMagnitude(0,4096)==0,
              "Live input tuner identifies A4 while silencing its output");
        const auto tone = [&](int channel, double frequency, float offset)
        {
            audio.clear();
            for (int n=0; n<audio.getNumSamples(); ++n)
                audio.setSample (channel,n,offset + .1f * (float)std::sin (n*juce::MathConstants<double>::twoPi*frequency/48000));
            tools.process (audio);
            return (float)tools.state()["frequency"];
        };
        check (near (tone (0,41.2,0),41.2f,.5f), "a low bass E uses its full period rather than the initial correlation slope");
        check (near (tone (1,110,.7f),110,.8f), "a right-channel A2 is recognised even with a large DC offset");
        check (tone (0,0,.4f)==0, "constant input does not report a note");
        tone (0,440,0);
        tools.command ("endTune");
        tools.command ("tune");
        check ((float)tools.state()["frequency"]==0, "reopening the tuner waits for a fresh window");
        juce::AudioBuffer<float> half (2,2048);
        half.clear();
        for(int n=0;n<2048;++n) half.setSample(0,n,(float)std::sin(n*juce::MathConstants<double>::twoPi*440/48000));
        tools.process (half);
        tools.command ("endTune");
        tools.command ("tune");
        half.clear(); tools.process (half);
        check ((float)tools.state()["frequency"]==0, "half a pitch window from a previous tuning session is discarded");
        tools.prepare (44100);
        audio.clear(); audio.setSample (1,0,1); tools.process (audio);
        check ((bool)tools.state()["tuning"] && audio.getMagnitude (0,4096)==0,
               "repreparing the audio device keeps the active tuner muted");
        tools.prepare (48000);
        tools.command("endTune");
        tools.command("record");
        audio.clear(); audio.setSample(0,0,0.25f); tools.process(audio);
        tools.command ("record");
        check (near ((float)(double)tools.state()["seconds"],4096.f/48000.f,.00001f),
               "a repeated Record command keeps the start of the take");
        tools.command("overdub"); audio.clear(); audio.setSample(0,0,0.5f); tools.process(audio);
        tools.command("play"); audio.clear(); tools.process(audio);
        check(near(audio.getSample(0,0),0.75f),"Live input loop preserves recorded and overdubbed audio");
        tools.command("stop"); audio.clear(); tools.process(audio);
        check(audio.getMagnitude(0,4096)==0,"Stopped input loop passes silence");
        tools.prepare (48000);
        tools.command ("play"); audio.clear(); tools.process (audio);
        check (near (audio.getSample (0,0),.75f), "same-rate preparation retains loop content and stopped playback can resume");
        tools.prepare (44100);
        check (tools.state()["mode"].toString()=="Empty" && (double)tools.state()["seconds"]==0,
               "a sample-rate change clears a loop recorded on the old clock");
        tools.command ("record");
        juce::AudioBuffer<float> mono (1,4); mono.clear(); mono.setSample (0,0,.3f);
        tools.process (mono); tools.command ("overdub");
        mono.clear(); mono.setSample (0,0,.2f); tools.process (mono);
        tools.command ("play"); audio.clear(); tools.process (audio);
        check (near (audio.getSample (0,0),.5f) && near (audio.getSample (1,0),.5f),
               "mono recording and overdub supply both channels when played in stereo");
        std::atomic<bool> polling {false}, done {false};
        std::thread display ([&]
        {
            do
            {
                tools.state();
                polling.store (true);
            } while (! done.load());
        });
        while (! polling.load()) std::this_thread::yield();
        juce::AudioBuffer<float> playback (2,4);
        bool continuous = true;
        for (int block = 0; block < 10000; ++block)
        {
            playback.clear();
            tools.process (playback);
            if (! near (playback.getSample (0,0),.5f)) continuous = false;
        }
        done.store (true);
        display.join();
        check (continuous, "loop playback remains continuous while another thread polls its status");
        tools.command("clear");
        check((double)tools.state()["seconds"]==0,"Clearing an input loop resets its length");
    }

    {
        InstrumentRackHost host;
        host.setOutputPairs (2);
        host.prepare (48000, 256);
        juce::AudioBuffer<float> audio (4, 256);
        juce::MidiBuffer midi;
        const auto renderClick = [&] (int pair)
        {
            host.setPracticeClickPair (pair);
            host.practiceClick (true);
            audio.clear();
            host.getGraph().processBlock (audio, midi);
        };
        renderClick (1);
        check (audio.getMagnitude (0, 0, 256) == 0 && audio.getMagnitude (1, 0, 256) == 0
               && audio.getMagnitude (2, 0, 256) > 0.01 && audio.getMagnitude (3, 0, 256) > 0.01,
               "Practice count-in reaches only its designated auxiliary pair");
        for (int pair : { -1, 0, 7 })
        {
            renderClick (pair);
            check (audio.getMagnitude (0, 256) == 0, "An unavailable or main click destination stays silent");
        }
    }
    {
        InstrumentRackHost host;
        const auto part = host.addPart();
        host.setSolo (part, true);
        auto stored = host.getPerformance().toVar();
        auto& parts = *stored["parts"].getArray();
        check (! parts.getLast().hasProperty ("solo"), "Solo is excluded from stored racks");
        parts.getReference (parts.size()-1).getDynamicObject()->setProperty ("solo", true);
        Performance restored;
        check (Performance::fromVar (stored, restored) && ! restored.parts.getLast().solo,
               "A legacy solo flag cannot silence the restored show");
        host.clearSolos();
        check (! host.getPerformance().findPart (part)->solo, "Stage can clear every solo in one action");
    }
    {
        Rig rig;
        rig.host.setOutputPairs (2);
        rig.host.prepare (48000,64);
        rig.buffer.setSize (4,64);
        auto part = rig.host.addPart();
        rig.load (part);
        auto monitor = rig.host.addReturn ("In-ears");
        rig.host.setReturnOutput (monitor,1);
        rig.host.setSendLevel (part,monitor,1.0f);
        rig.host.setPreFaderSend (part,monitor,true);
        rig.host.setVolume (part,0.0f);
        rig.noteOn (1,60);
        rig.settle();
        check (near (rig.level(),0.0f) && near (rig.level(2),0.25f), "Pre-fader monitor keeps sounding with the PA fader down");
        rig.host.setMonitorPan (part,monitor,1.0f);
        rig.settle();
        check (near (rig.level(2),0.0f) && near (rig.level(3),0.25f), "monitor pan moves only the mix right");
        rig.host.setSendLevel (part,monitor,0.5f);
        rig.settle();
        check (near (rig.level(2),0.0f) && near (rig.level(3),0.125f), "monitor send gain retains its stereo position");
        rig.host.setMonitorPan (part,monitor,0.0f);
        rig.host.setSendLevel (part,monitor,1.0f);
        rig.host.setMute (part,true);
        rig.settle();
        check (near (rig.level(2),0.0f), "Mute still closes the pre-fader monitor send");
        rig.host.setListenPair (1);
        rig.host.listenTo (part);
        rig.settle();
        check (near (rig.level(),0) && near (rig.level(2),0.25f), "Listen hears a muted part only in the headphones");
        const auto second = rig.host.addPart();
        rig.load(second);
        rig.host.setMute(second,true);
        rig.noteOn(1,64);
        rig.host.listenTo(second);
        rig.settle();
        check(near(rig.level(),0) && near(rig.level(2),0.5f),
              "Listen sums two muted instruments into headphones and keeps Main silent");
        rig.host.listenTo(part,false);
        rig.settle();
        check(!rig.host.listenedStrips().contains(part) && rig.host.listenedStrips().contains(second)
              && near(rig.level(2),0.25f),"removing one Listen leaves the second audible");
        rig.host.listenTo(second,false);
        rig.host.listenTo(part);
        rig.host.setMute (part,false);
        rig.settle();
        check (near (rig.level(2),0.3125f), "Headphones retain the monitor mix at quarter gain under Listen");
        rig.host.listenTo ({});
        rig.settle();
        check (near (rig.level(2),0.25f), "Leaving Listen restores monitor level");
        rig.host.setPreFaderSend (part,monitor,false);
        rig.settle();
        check (near (rig.level(2),0.0f), "Post-fader monitor follows the PA fader");
    }
    {
        Rig rig;
        rig.host.setOutputPairs (3);
        rig.host.prepare (48000,64,2);
        rig.buffer.setSize (6,64);
        const auto mix=rig.host.addReturn ("Drummer");
        const auto other=rig.host.addReturn ("Keys");
        rig.host.setReturnOutput (mix,1);
        rig.host.setReturnOutput (other,2);
        rig.host.setReturnLevel (mix,0.5f);
        const auto speak = [&]
        {
            for (int n=0;n<3;++n)
            {
                rig.buffer.clear();
                juce::FloatVectorOperations::fill (rig.buffer.getWritePointer(1),0.3f,64);
                rig.host.getGraph().processBlock(rig.buffer,rig.midi);
            }
        };
        check (!rig.host.beginTalkback(3,mix),"talkback rejects a missing microphone channel");
        speak();
        check (near(rig.level(2),0),"talkback starts silent");
        check (rig.host.beginTalkback(1,mix),"holding TALK opens the selected mono microphone");
        speak();
        check (near(rig.level(0),0) && near(rig.level(1),0) && near(rig.level(2),.15f)
               && near(rig.level(3),.15f) && near(rig.level(4),0) && near(rig.level(5),0),
               "only the selected monitor receives speech, at its own master level");
        rig.host.setStandbyOutputs(true);
        rig.host.setOutputPairs(3);
        speak();
        check(near(rig.level(2),0) && near(rig.level(3),0),"standby mutes a live monitor even after rewiring outputs");
        rig.host.setStandbyOutputs(false);
        speak();
        check(near(rig.level(2),.15f),"explicit takeover restores the saved monitor gain");
        rig.host.endTalkback();
        speak();
        check (near(rig.level(2),0) && near(rig.level(3),0),"releasing TALK closes the microphone");
        rig.host.beginTalkback(1,mix);
        rig.host.setReturnOutput(mix,0);
        speak();
        check (rig.host.talkbackMix().isEmpty() && near(rig.level(0),0) && near(rig.level(1),0)
               && !rig.host.beginTalkback(1,mix),"rerouting a held monitor to Main cancels the microphone");
    }
    {
        Rig rig;
        rig.host.setOutputPairs (2);
        rig.host.prepare (48000,64);
        rig.buffer.setSize (4,64);
        auto main = rig.host.addPart(), aux = rig.host.addPart();
        rig.load(main,0.25f);
        rig.load(aux,0.9f);
        rig.host.setPartOutputPair (aux,1);
        rig.host.setOutputLevel (1,2.0f);
        rig.noteOn(1,60);
        rig.settle();
        auto readings = rig.host.drainMeters();
        const auto* peak = std::find_if (readings.begin(),readings.end(),[] (const auto& r) {return r.id == "@output:1";});
        check (near(rig.level(),0.25f) && near(rig.level(2),1.0f) && peak != readings.end()
               && peak->reductionDb > 4.9f && peak->left <= 1.00001f,
               "Aux limiter meters the protected signal and leaves the main pair independent");
        rig.host.setOutputPairs (1);
        rig.settle();
        check (near(rig.level(),0.25f) && near(rig.level(2),0), "An unavailable auxiliary part stays off the main mix");
        rig.host.setOutputPairs (2);
        rig.settle();
        check (near(rig.level(2),1.0f), "Restoring the output pairs reconnects the saved auxiliary route");
        Performance saved;
        check (Performance::fromVar(rig.host.getPerformance().toVar(),saved) && near(saved.outputLevels[1],2.0f),
               "Pair trim survives rack recall");
    }
    {
        using conspire::host::InterfaceChannelMap;
        InterfaceChannelMap routes;
        const auto stage = InterfaceChannelMap::deviceKey ("ALSA","Stage");
        const auto rehearsal = InterfaceChannelMap::deviceKey ("ALSA","Rehearsal");
        routes.set (stage,"Vocal mic",3);
        routes.set (rehearsal,"Vocal mic",0);
        InterfaceChannelMap saved;
        saved.read(routes.toXml());
        check (saved.resolve(stage,"Vocal mic",1,4)==3 && saved.resolve(rehearsal,"Vocal mic",2,2)==0
               && saved.resolve(stage,"Vocal mic",2,4)==-1 && saved.resolve("unknown","Vocal mic",1,8)==-1,
               "Named inputs resolve by interface and stay silent when missing or too narrow");
        Rig rig;
        rig.host.prepare(48000,64,2);
        const auto id = rig.host.addLiveInput();
        rig.host.bindInputConnection(id,"Vocal mic",1);
        auto stored = rig.host.getPerformance().toVar();
        check (stored["parts"][0]["inputConnection"].toString()=="Vocal mic"
               && !stored["parts"][0].hasProperty("audioReturnChannel"),"A portable rack stores the input name alone");
        Performance loaded;
        check (Performance::fromVar(stored,loaded) && loaded.findPart(id)->audioReturnChannel==-1,
               "A named input loads disconnected until mapped on the local interface");
        rig.host.setMute(id,false);
        auto block = [&] {
            rig.buffer.clear();
            for (int i=0;i<64;++i) rig.buffer.setSample(1,i,0.3f);
            rig.host.getGraph().processBlock(rig.buffer,rig.midi);
        };
        block(); block();
        check (near(rig.level(),0.3f),"Mapped mono input uses the specified channel");
        rig.host.bindInputConnection(id,"Vocal mic",-1);
        block(); block();
        check (near(rig.level(),0) && near(rig.level(1),0),"Unmapping a named input closes both outputs");
    }
    {
        Rig rig;
        rig.host.setOutputPairs(2);
        rig.host.prepare(48000,64);
        rig.buffer.setSize(4,64);
        auto part=rig.host.addPart();
        rig.load(part,0.25f);
        rig.host.bindOutputConnection(0,"Front of house",1);
        rig.host.bindOutputConnection(1,"Wedge",-1);
        rig.noteOn(1,60);
        rig.settle();
        check (near(rig.level(),0) && near(rig.level(2),0.25f),"The main mix follows the named output to its physical pair");
        rig.host.setPracticeClickPair(1);
        rig.host.setListenPair(1);
        rig.host.practiceClick(true);
        rig.settle();
        check (!rig.host.listenTo(part) && near(rig.buffer.getMagnitude(2,0,64),0.25f),
               "Listen and count-in cannot leak onto a remapped PA");
        rig.host.setPartOutputPair(part,1);
        rig.settle();
        check (near(rig.buffer.getMagnitude(0,64),0),"An unresolved named monitor stays silent");
        rig.host.bindOutputConnection(0,"Front of house",-1);
        rig.host.setPartOutputPair(part,0);
        rig.settle();
        check (near(rig.level(),0.25f) && near(rig.level(2),0),"Unmapped main falls back to outputs one and two");
        rig.host.identifyOutput(1);
        rig.settle();
        check (near(rig.level(),0.25f) && rig.buffer.getMagnitude(2,0,64)>0.001f
               && rig.buffer.getMagnitude(2,0,64)<=0.033f,"Output identification is quiet and confined to the requested pair");
        Performance saved;
        check (Performance::fromVar(rig.host.getPerformance().toVar(),saved) && saved.outputNames[1]=="Wedge",
               "Named output slots survive rack recall");
    }
    {
        Rig rig;
        const auto id=rig.host.addPart();
        rig.host.setHardwareConfig(id,{});
        rig.host.bindMidiConnection(id,"Bass synth","os-port","Synth MIDI 1");
        const auto stored=rig.host.getPerformance().toVar()["parts"][0];
        check (stored["midiConnection"].toString()=="Bass synth" && !stored.hasProperty("midiOutputId")
               && !stored.hasProperty("midiOutputName"),"A portable hardware connection contains no local port identifiers");
    }
    testPartShortcutBanks();
    testMasterEq();
    testLayeringAndMixing();
    testSplitsAndRouting();
    testMuteSoloDisable();
    testLoadTransactions();
    testStateCaptureRestore();
    testWillBeRemovedHook();
    testUnloadAndRemove();
    testInputMidiOutput();
    testMidiRouting();
    testLatencyCompensation();
    testConfigurationMidiDelivery();
    testProcessorFailureContainment();
    testSongTail();
    testSmoothEffectBypass();
    testLayerVoiceAllocationAndCrossfade();
    testStereoMeters();
    testSoundcheckMeter();
    testGroupSolo();
    testShowTranspose();
    testHeldModulePreview();
    testPanicReachesMidiInserts();

    std::cout << (failures == 0 ? "\nALL PASSED" : "\nFAILURES: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
