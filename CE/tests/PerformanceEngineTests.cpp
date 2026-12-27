// PerformanceEngineTests — Hostage's timing and event engine.
//
// What must hold, and why each is here rather than in a Windows-only smoke test:
//
//   The transport is the only clock.       Tempo, signature, start/continue/stop and the
//                                          block window are pure arithmetic; if bar three is
//                                          in the wrong place it is wrong for the sequencer,
//                                          the arp and the hardware display at once.
//   Compilation decides everything it can. Ties, ratchets, swing and microtiming are already
//                                          in the compiled events, so the audio thread never
//                                          reasons about intent.
//   Randomness is reproducible.            Probability and conditions roll from the pattern's
//                                          seed and the loop index — same seed, same show.
//   No note is ever orphaned.              Stop, jump, clip stop, scene change and panic all
//                                          release exactly what is sounding.
//   Polymeter is not a special case.       A 7-step lane against a 16-step lane is two lanes
//                                          with different lengths, nothing more.

#include "Performance/PerformanceEngine.h"
#include "Performance/ArticulationManager.h"
#include "Performance/MidiInsertRack.h"
#include <map>
#include <set>
#include <thread>
#include "Performance/ArpEngine.h"
#include "Performance/MidiFxChain.h"
#include "Performance/Microtuning.h"
#include "Performance/MidiBacking.h"
#include "InstrumentHost/PartMidiFilterCore.h"
#include "InstrumentHost/RecentPlay.h"
#include "Performance/MicrotuningMidi.h"
#include <iostream>
#include <vector>

namespace
{
int failures = 0;

void check (bool cond, const juce::String& label)
{
    std::cout << (cond ? "  PASS  " : "  FAIL  ") << label << std::endl;
    if (! cond) ++failures;
}

using namespace conspire::perf;

constexpr double sampleRate = 48000.0;
constexpr int blockSize = 256;

/** A lane of `stepCount` steps at `stepsPerBeat`, every `every`th step active. */
Lane makeNoteLane (const juce::String& id, const juce::String& partId, int stepCount,
                   int stepsPerBeat, int every, int note = 60)
{
    Lane lane;
    lane.laneId = id;
    lane.type = LaneType::note;
    lane.targetPartId = partId;
    lane.stepCount = stepCount;
    lane.stepsPerBeat = stepsPerBeat;
    lane.resizeSteps();

    for (int i = 0; i < stepCount; ++i)
        if (i % every == 0)
        {
            auto& step = lane.steps.getReference (i);
            step.active = true;
            step.note = note;
            step.velocity = 100;
            step.gate = 0.5f;
        }

    return lane;
}

/** The first message in a buffer — the iterator yields metadata, not messages. */
juce::MidiMessage firstMessage (const juce::MidiBuffer& buffer)
{
    for (const auto metadata : buffer)
        return metadata.getMessage();
    return {};
}

CompileContext contextForOnePart()
{
    CompileContext context;
    context.partIndexFor = [] (const juce::String& partId) { return partId == "p1" ? 0 : -1; };
    context.parameterResolves = [] (const juce::String&, const juce::String&, const juce::String&)
                                { return true; };
    return context;
}

/** Runs the engine for `blocks` blocks and collects everything one part received. */
struct Capture
{
    struct Event { int block; int sample; juce::MidiMessage message; };
    std::vector<Event> events;

    void run (PerformanceEngine& engine, int blocks, int partIndex = 0)
    {
        juce::MidiBuffer empty;
        for (int b = 0; b < blocks; ++b)
        {
            engine.processBlock (blockSize, empty);
            for (const auto metadata : engine.stagingFor (partIndex))
                events.push_back ({ b, metadata.samplePosition, metadata.getMessage() });
        }
    }

    int countNoteOns() const
    {
        int n = 0;
        for (const auto& event : events)
            n += event.message.isNoteOn() ? 1 : 0;
        return n;
    }

    int countNoteOffs() const
    {
        int n = 0;
        for (const auto& event : events)
            n += event.message.isNoteOff() ? 1 : 0;
        return n;
    }

    /** Absolute sample position of the nth note-on. */
    int noteOnSample (int index) const
    {
        int seen = 0;
        for (const auto& event : events)
            if (event.message.isNoteOn() && seen++ == index)
                return event.block * blockSize + event.sample;
        return -1;
    }

    void clear() { events.clear(); }
};

void testTransport()
{
    std::cout << "\ntransport: the one clock" << std::endl;

    Transport transport;
    transport.setTempo (120.0);
    transport.setTimeSignature (4, 4);

    // 120bpm = 2 quarter notes a second; one 48k block of 256 samples is a known slice.
    auto block = transport.advance (blockSize, sampleRate);
    check (! block.playing && juce::approximatelyEqual (block.startPpq, block.endPpq),
           "a stopped transport does not move");

    transport.start();
    block = transport.advance (blockSize, sampleRate);
    const auto expected = 2.0 * (double) blockSize / sampleRate;
    check (block.playing && block.justStarted,
           "start is consumed at the top of the block, not somewhere inside it");
    check (std::abs (block.endPpq - expected) < 1.0e-9,
           "one block advances exactly tempo/60/sampleRate per sample");

    // Bars and beats are a reading of ppq, so a signature change re-reads the same position.
    transport.setPosition (4.0);
    transport.advance (blockSize, sampleRate);
    int bar = 0, beat = 0; double fraction = 0.0;
    transport.positionInBarsBeats (bar, beat, fraction);
    check (bar == 2 && beat == 1, "four quarter notes into 4/4 is bar 2 beat 1");
    transport.setTimeSignature (3, 4);
    transport.positionInBarsBeats (bar, beat, fraction);
    check (bar == 2 && beat == 2, "the same position in 3/4 is bar 2 beat 2");

    // Quantized launch boundaries.
    transport.setTimeSignature (4, 4);
    check (std::abs (transport.nextBoundary (4.2, Quantize::bar) - 8.0) < 1.0e-9,
           "the next bar after 4.2 is 8.0");
    check (std::abs (transport.nextBoundary (4.0, Quantize::bar) - 4.0) < 1.0e-9,
           "a position already on the boundary is the boundary");
    check (std::abs (transport.nextBoundary (4.2, Quantize::beat) - 5.0) < 1.0e-9,
           "beat quantization lands on the next quarter note");
    check (std::abs (transport.nextBoundary (4.2, Quantize::immediate) - 4.2) < 1.0e-9,
           "immediate means now, so every launch path can share one code path");

    // Start rewinds; continue does not — the MIDI verbs, kept apart.
    transport.stop();
    transport.advance (blockSize, sampleRate);
    transport.setPosition (7.5);
    transport.advance (blockSize, sampleRate);
    transport.continuePlayback();
    block = transport.advance (blockSize, sampleRate);
    check (block.playing && std::abs (block.startPpq - 7.5) < 1.0e-9,
           "continue resumes where the playhead was");
    transport.start();
    block = transport.advance (blockSize, sampleRate);
    check (std::abs (block.startPpq) < 1.0e-9, "start goes back to the top");
    Transport buttons;
    buttons.start();
    buttons.stop();
    check (! buttons.isPlayingOrPending() && ! buttons.advance (256, sampleRate).playing,
           "Play followed by Stop before one callback stays stopped");
    buttons.setPosition (9);
    buttons.continuePlayback();
    buttons.start();
    check (buttons.advance (256, sampleRate).startPpq == 0,
           "Start supersedes a pending Continue and rewinds");
    buttons.consumeJumped(); // discard the earlier explicit seek
    buttons.start();
    buttons.advance (256, sampleRate);
    check (buttons.consumeJumped(), "restarting while rolling releases the scheduler's held notes");

}

void testRetrospectiveMidiJournal()
{
    std::cout << "\ncapture: always-listening retrospective MIDI journal" << std::endl;

    PerformanceEngine engine;
    engine.prepare (sampleRate, blockSize, 1);

    // Deliberately leave both song and transport absent/stopped. The history is meant to
    // rescue playing that happened before the person thought about recording it.
    juce::MidiBuffer played;
    played.addEvent (juce::MidiMessage::noteOn (2, 65, (juce::uint8) 109), 20);
    played.addEvent (juce::MidiMessage::controllerEvent (2, 74, 88), 100);
    played.addEvent (juce::MidiMessage::noteOff (2, 65), 200);
    engine.processBlock (blockSize, played);

    bool sawVelocity = false, sawCc = false, sawEnvelopeOn = false, sawEnvelopeOff = false;
    PerformanceEngine::OutEvent source;
    while (engine.popEvent (source))
    {
        if (source.type == PerformanceEngine::OutEvent::Type::envelopeGate)
        {
            sawEnvelopeOn = sawEnvelopeOn
                         || (source.index == 1 && source.data1 == 2 && source.data2 == 65
                             && std::abs (source.value - 109.0f / 127.0f) < 0.0001f);
            sawEnvelopeOff = sawEnvelopeOff
                          || (source.index == 0 && source.data1 == 2 && source.data2 == 65);
            continue;
        }
        if (source.type != PerformanceEngine::OutEvent::Type::modulationSource)
            continue;
        sawVelocity = sawVelocity
                   || (source.index == PerformanceEngine::velocitySource
                       && source.data1 == 2 && source.data2 == 65
                       && std::abs (source.value - 109.0f / 127.0f) < 0.0001f);
        sawCc = sawCc
             || (source.index == PerformanceEngine::midiCcSource
                 && source.data1 == 2 && source.data2 == 74
                 && std::abs (source.value - 88.0f / 127.0f) < 0.0001f);
    }
    check (sawVelocity && sawCc,
           "velocity and CC reach the modulation queue even with transport stopped");
    check (sawEnvelopeOn && sawEnvelopeOff,
           "note gates reach external envelopes even with transport stopped");

    const auto recent = engine.recentMidi (1.0);
    check (recent.events.size() == 3,
           "notes and expressive channel messages are remembered while stopped");
    check (recent.events.size() >= 2
             && recent.events.front().message().isNoteOn()
             && recent.events.front().message().getChannel() == 2
             && recent.events.front().message().getVelocity() == 109
             && recent.events.back().message().isNoteOff(),
           "the compact journal round-trips channel, velocity and note-off data");
    check (engine.hasRecentMidiNotes (1.0), "the message thread can report a capturable take");

    juce::MidiBuffer empty;
    for (int block = 0; block < 4; ++block)
        engine.processBlock (blockSize, empty);
    check (engine.recentMidi (0.005).events.empty() && ! engine.hasRecentMidiNotes (0.005),
           "requesting a short tail excludes events that have aged out of that window");
    MidiCaptureJournal journal;
    journal.prepare (1000);
    journal.appendBlock (played, 0);
    check (journal.retainedEventCount() == 0 && !journal.hasRecentNoteOn (1),
           "an empty callback cannot add phantom notes to retrospective capture");
    juce::MidiBuffer hit;
    hit.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 90), 0);
    journal.appendBlock (hit, 1000);
    MidiCaptureJournal simultaneous;
    simultaneous.prepare (1000);
    for (int i = 0; i < MidiCaptureJournal::maxEvents; ++i)
        hit.addEvent (juce::MidiMessage::controllerEvent (1, 7, 64), 0);
    simultaneous.appendBlock (hit, 1);
    check (simultaneous.snapshot (1).eventCapacityReached,
           "losing a message at the first sample of the window marks the capture incomplete");
    hit.clear();
    hit.addEvent (juce::MidiMessage::controllerEvent (1, 7, 64), 0);
    for (int i = 0; i < MidiCaptureJournal::maxEvents; ++i) journal.appendBlock (hit, 1);
    check (!journal.snapshot (33).eventCapacityReached,
           "a wrapped ring with only an older event evicted preserves a complete recent window");

}

void testExternalClock()
{
    std::cout << "\ntransport: following an external clock" << std::endl;

    Transport transport;
    transport.setExternalClockEnabled (true);
    transport.setTempo (120.0);

    // 24 ticks per quarter note at 120bpm = one tick every 1000 samples at 48k.
    juce::MidiBuffer clock;
    clock.addEvent (juce::MidiMessage::midiStart(), 0);
    transport.consumeExternalClock (clock, sampleRate);
    auto startBlock = transport.advance (blockSize, sampleRate);
    check (transport.isPlaying() && startBlock.justStarted,
           "the master's start starts the slave and reports the edge");

    for (int i = 0; i < 48; ++i)
    {
        juce::MidiBuffer tick;
        tick.addEvent (juce::MidiMessage::midiClock(), 0);
        // Four blocks of 250 samples between ticks = 1000 samples = 120bpm.
        for (int b = 0; b < 4; ++b)
        {
            transport.consumeExternalClock (b == 0 ? tick : juce::MidiBuffer(), sampleRate);
            transport.advance (250, sampleRate);
        }
    }

    check (std::abs (transport.getTempo() - 120.0) < 3.0,
           "tempo is derived from the interval between ticks");
    check (std::abs (transport.getPositionPpq() - 2.0) < 1.0e-9,
           "and the position advances exactly once per clock tick rather than also free-running");

    juce::MidiBuffer stop;
    stop.addEvent (juce::MidiMessage::midiStop(), 0);
    transport.consumeExternalClock (stop, sampleRate);
    const auto stopBlock = transport.advance (blockSize, sampleRate);
    check (! stopBlock.playing && stopBlock.justStopped,
           "the master's stop reports an edge so held notes can be released");

    juce::MidiBuffer resume;
    resume.addEvent (juce::MidiMessage::midiContinue(), 0);
    transport.consumeExternalClock (resume, sampleRate);
    transport.advance (blockSize, sampleRate);

    // Clock loss has a defined outcome: stop, and say so.
    for (int b = 0; b < 200; ++b)
        transport.advance (256, sampleRate);
    check (! transport.isPlaying() && transport.hasLostExternalClock(),
           "a master that goes silent stops the slave and is reported, not guessed at");

    transport.setExternalClockEnabled (false);
    transport.consumeExternalClock (stop, sampleRate);
    check (! transport.hasLostExternalClock(),
           "leaving external mode clears the diagnostic");
    Transport edges;
    edges.setExternalClockEnabled (true);
    edges.consumeExternalClock (clock, sampleRate);
    edges.consumeExternalClock (stop, sampleRate);
    const auto stopped = edges.advance (256, sampleRate);
    check (! stopped.playing && ! stopped.justStarted && stopped.justStopped,
           "MIDI Start and Stop in one buffer leave a single stopped edge");
    edges.consumeExternalClock (clock, sampleRate);
    edges.advance (256, sampleRate);
    edges.consumeExternalClock (clock, sampleRate);
    edges.advance (256, sampleRate);
    check (edges.consumeJumped(), "MIDI Start while rolling marks the rewind for held-note cleanup");

    Transport clockOnly;
    clockOnly.setExternalClockEnabled (true);
    for (int bpm : { 20, 200, 300 })
    {
        clockOnly.setTempo (120);
        const int interval = 120000 / bpm; // 48 kHz, 24 pulses per quarter
        for (int i = 0; i < 40; ++i)
        {
            juce::MidiBuffer pair;
            pair.addEvent (juce::MidiMessage::midiClock(), 100);
            pair.addEvent (juce::MidiMessage::midiClock(), 100 + interval);
            clockOnly.consumeExternalClock (pair, sampleRate);
            clockOnly.advance (2 * interval, sampleRate);
        }
        check (std::abs (clockOnly.getTempo() - bpm) < 0.01,
               "two timestamped pulses per callback converge to " + std::to_string (bpm) + " BPM");
    }

    Transport slave;
    slave.setExternalClockEnabled (true);
    juce::MidiBuffer locate;
    locate.addEvent (juce::MidiMessage::songPositionPointer (37), 0);
    locate.addEvent (juce::MidiMessage::midiContinue(), 100);
    slave.consumeExternalClock (locate, sampleRate);
    const auto located = slave.advance (24100, sampleRate);
    check (located.playing && located.startPpq == 9.25 && slave.consumeJumped(),
           "Song Position and Continue resume at the requested sixteenth note");
    check (slave.advance (1, sampleRate).justStopped && slave.hasLostExternalClock(),
           "Continue with no first pulse times out from its sample offset");

    slave.setHostSyncEnabled (true);
    slave.applyHostPosition (110, 4, 4, 12.5, true);
    slave.setPosition (2);
    slave.consumeExternalClock (clock, sampleRate);
    slave.consumeExternalClock (locate, sampleRate);
    slave.consumeExternalClock (stop, sampleRate);
    const auto hosted = slave.advance (48000, sampleRate);
    check (hosted.playing && hosted.startPpq == 12.5 && ! hosted.justStopped && ! slave.hasLostExternalClock(),
           "a reporting DAW retains its playhead despite local seek, incoming MIDI and clock timeout");

    // Drive an actual arp from a MIDI master. Smaller buffers contain no pulse on
    // most callbacks, larger ones contain several. Both must play the same grid.
    const auto clockedAttacks = [] (int bufferSize)
    {
        Transport master;
        master.setExternalClockEnabled (true);
        ArpEngine arp;
        ArpSettings cfg;
        cfg.enabled = true;
        cfg.stepsPerBeat = 4;
        arp.setSettings (cfg);
        juce::MidiBuffer source;
        source.addEvent (juce::MidiMessage::midiStart(), 113);
        source.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 113);
        for (int i = 113; i < 30000; i += 1000)
            source.addEvent (juce::MidiMessage::midiClock(), i);
        std::vector<int> attacks;
        for (int at = 0; at < 30000; at += bufferSize)
        {
            const int length = juce::jmin (bufferSize, 30000 - at);
            juce::MidiBuffer input, output;
            input.addEvents (source, at, length, -at);
            master.consumeExternalClock (input, sampleRate);
            arp.process (input, output, master.advance (length, sampleRate), length);
            for (auto e : output) if (e.getMessage().isNoteOn()) attacks.push_back (at + e.samplePosition);
        }
        return attacks;
    };
    const auto followsPulses = [] (const std::vector<int>& attacks)
    {
        if (attacks.size() != 5) return false;
        for (size_t i = 0; i < attacks.size(); ++i)
            if (std::abs (attacks[i] - (113 + (int) i * 6000)) > 1) return false;
        return true;
    };
    check (followsPulses (clockedAttacks (250)) && followsPulses (clockedAttacks (4096)),
           "external MIDI drives the same five timed arp notes with one or multiple callbacks per pulse");

}

// Stage 7 (§18.9.3): the DAW is a third clock SOURCE, not a second clock. The transport
// follows the host's playhead the way it follows a MIDI master — so a loop jump, a locate and
// a tempo ramp all land where the DAW says, and the sequencer, the arps and the hardware
// display keep agreeing with each other.
void testHostSync()
{
    std::cout << "\ntransport: following a DAW playhead" << std::endl;

    Transport transport;
    transport.setHostSyncEnabled (true);
    check (! transport.hasHostPosition(),
           "a DAW that never reports a position leaves the transport on its own clock");

    // A host that is stopped at bar 2 (ppq 4) with its own tempo and signature.
    transport.applyHostPosition (140.0, 3, 4, 4.0, false);
    auto block = transport.advance (blockSize, sampleRate);
    check (transport.hasHostPosition() && ! block.playing,
           "the host's stopped playhead stops the transport");
    check (std::abs (transport.getTempo() - 140.0) < 1.0e-9
             && transport.getTimeSignatureNumerator() == 3,
           "and its tempo and signature are adopted");
    check (std::abs (block.startPpq - 4.0) < 1.0e-9, "at the host's position");

    // Rolling: the position comes from the host every block, never integrated here.
    transport.applyHostPosition (140.0, 3, 4, 4.0, true);
    block = transport.advance (blockSize, sampleRate);
    check (block.playing && std::abs (block.startPpq - 4.0) < 1.0e-9, "rolling from there");
    check (! transport.consumeJumped(), "starting at the stopped host position is not a jump");

    const auto expectedNextPpq = block.endPpq;
    transport.applyHostPosition (140.0, 3, 4, expectedNextPpq, true);
    block = transport.advance (blockSize, sampleRate);
    check (! transport.consumeJumped(),
           "ordinary host progression starts at the preceding block end without a jump");

    transport.applyHostPosition (140.0, 3, 4, 4.5, true);
    block = transport.advance (blockSize, sampleRate);
    check (std::abs (block.startPpq - 4.5) < 1.0e-9,
           "the next block starts where the host says, not where we would have integrated to");

    // A loop jump backwards is a jump, and the scheduler is told so it can release notes.
    transport.applyHostPosition (140.0, 3, 4, 0.0, true);
    transport.advance (blockSize, sampleRate);
    check (transport.consumeJumped(), "a host locate reports as a jump");

    // Local transport control is refused while the DAW owns it: its play button is the one.
    transport.stop();
    transport.applyHostPosition (140.0, 3, 4, 1.0, true);
    block = transport.advance (blockSize, sampleRate);
    check (block.playing, "a local stop cannot stop a transport the host is driving");

    // Leaving host sync hands the clock back.
    transport.setHostSyncEnabled (false);
    check (! transport.hasHostPosition(), "and leaving host sync releases it");
    transport.stop();
    block = transport.advance (blockSize, sampleRate);
    check (! block.playing, "after which local control works again");
}

void testBuildTiming()
{
    auto pattern=Pattern::create("Step timing");
    auto row=makeNoteLane("control","p1",4,4,1);
    row.type=LaneType::parameter;row.targetId="p1";row.parameterId="#1";
    row.steps.getReference(1).value=.75f;pattern.lanes.add(row);
    row.laneId="gate";row.parameterId="@stepGate";row.steps.getReference(1).active=false;
    pattern.lanes.add(row);
    Clip clip;clip.clipId="fixture";clip.patternId=pattern.patternId;clip.launchQuantize=Quantize::immediate;
    auto song=compileSong({pattern},{clip},contextForOnePart());
    auto points=std::make_shared<TimedParameterBlock>();
    points->prepare (2);
    song->parameterTargets.front().timed=points;song->parameterTargets.front().parameter=1;
    PerformanceEngine engine;engine.prepare(sampleRate,blockSize,1);engine.setSong(std::move(song),1);
    engine.getTransport().setTempo(120);engine.getTransport().start();engine.launchClip(0);
    juce::MidiBuffer input;
    bool timed=false,gated=false;
    for(int block=0;block<24;++block)
    {
        engine.processBlock (blockSize, input);
        for (const auto& point : points->finish())
            if (point.value == .75f)
                timed = block * blockSize + point.offset == 6000;
        for(int i=0;i<engine.gateFor(0).count;++i)
            if(!engine.gateFor(0).edges[(size_t)i].open && block*blockSize+engine.gateFor(0).edges[(size_t)i].offset==6000)gated=true;
    }
    check(timed,"worker-bound parameter is scheduled at sample 6000 inside the block");
    check(gated,"built-in gate closes on the same sample as the parameter step");
    for (int i = 0; i < TimedParameterBlock::detailedPoints; ++i)
        points->append (0, i, .1f);
    points->append (0, 900, .7f);
    points->append (1, 850, .5f);
    points->append (0, 800, .3f);
    points->append (0, 900, .9f);
    const auto dense = points->finish();
    check (dense.size() == TimedParameterBlock::detailedPoints + 2
               && dense[dense.size() - 2].parameter == 1
               && dense[dense.size() - 2].value == .5f
               && dense.back().offset == 900 && dense.back().value == .9f,
           "dense automation retains each parameter's final value at its last sample");
    points->append (0, 7, .4f);
    const auto next = points->finish();
    check (next.size() == 1 && next.front().offset == 7 && points->finish().empty(),
           "the next block starts without previous saturation events");
    engine.padDuck(0,12,1,4,10,80,12);
    bool delayed=false;
    for(int b=0;b<3;++b){engine.processBlock(blockSize,input);for(int i=0;i<engine.duckFor(0).count;++i){
        const auto hit=engine.duckFor(0).hits[(size_t)i];
        if(b*blockSize+hit.offset==576 && hit.depth==12 && hit.hold==10 && hit.releaseMs==80)delayed=true;
    }}
    check(delayed,"measured external duck delay carries across blocks and keeps the envelope");
}

void testCompileAndPlay()
{
    std::cout << "\npatterns: compile, schedule, release" << std::endl;

    auto pattern = Pattern::create ("Test");
    pattern.lanes.add (makeNoteLane ("l1", "p1", 4, 4, 1));   // four sixteenths = one beat

    juce::Array<Clip> clips;
    Clip clip;
    clip.clipId = "c1";
    clip.patternId = pattern.patternId;
    clip.launchQuantize = Quantize::immediate;
    clips.add (clip);

    juce::Array<Pattern> patterns;
    patterns.add (pattern);

    auto song = compileSong (patterns, clips, contextForOnePart());
    check (song->patterns.size() == 1 && song->patterns[0].lanes.size() == 1
             && song->patterns[0].lanes[0].events.size() == 4,
           "four active steps compile into four events");
    check (std::abs (song->patterns[0].lanes[0].lengthPpq - 1.0) < 1.0e-9,
           "four sixteenths is one quarter note of lane");
    check (song->clips.size() == 1 && song->clips[0].patternIndex == 0,
           "the clip resolves to its pattern");

    PerformanceEngine engine;
    engine.prepare (sampleRate, blockSize, 1);
    engine.setSong (std::move (song), 1);
    engine.getTransport().setTempo (120.0);
    engine.getTransport().start();
    engine.launchClip (0);

    // One beat at 120bpm is 24000 samples ≈ 94 blocks of 256.
    // One beat is 24000 samples; 93 blocks of 256 is 23808 — one loop and not a sample more.
    Capture capture;
    capture.run (engine, 93);
    check (capture.countNoteOns() == 4, "one loop plays its four notes");
    check (capture.countNoteOffs() == 4, "and releases every one of them");

    // Sixteenths at 120bpm are 6000 samples apart; the first sits at zero.
    check (capture.noteOnSample (0) == 0, "the first note lands on the launch");
    check (std::abs (capture.noteOnSample (1) - 6000) <= 1,
           "and the next exactly one sixteenth later, inside the block it belongs to");
    check (std::abs (capture.noteOnSample (3) - 18000) <= 1,
           "sample-accurate all the way through the loop");

    // The loop repeats without drift.
    capture.clear();
    capture.run (engine, 93);
    check (capture.countNoteOns() == 4, "the loop repeats");
    // The next loop's first note is at absolute sample 24000; this capture began at 23808.
    check (std::abs (capture.noteOnSample (0) - 192) <= 1,
           "starting exactly one beat after the first, with no accumulated drift");
}

void testHeldFillSystem()
{
    std::cout << "\npatterns: held fills preserve clip phase" << std::endl;

    auto source = Pattern::create ("A");
    source.lanes.add (makeNoteLane ("source-lane", "p1", 4, 4, 2, 60));
    auto fill = Pattern::create ("D");
    fill.lanes.add (makeNoteLane ("fill-lane", "p1", 4, 4, 2, 72));

    juce::Array<Pattern> patterns;
    patterns.add (source);
    patterns.add (fill);
    Clip clip;
    clip.clipId = "clip";
    clip.patternId = source.patternId;
    clip.fillPatternId = fill.patternId;
    clip.launchQuantize = Quantize::immediate;
    juce::Array<Clip> clips;
    clips.add (clip);

    PerformanceEngine engine;
    engine.prepare (sampleRate, blockSize, 1);
    engine.setSong (compileSong (patterns, clips, contextForOnePart()), 1);
    engine.getTransport().setTempo (120.0);
    engine.getTransport().start();
    engine.launchClip (0);

    Capture opening;
    opening.run (engine, 1);
    check (opening.countNoteOns() == 1 && opening.events[0].message.getNoteNumber() == 60,
           "the authored pattern starts the clip");
    const auto phaseBeforeFill = engine.clipPhase (0);

    engine.setClipFill (0, 1, Quantize::immediate);
    Capture filling;
    filling.run (engine, 47);
    bool heardFill = false;
    for (const auto& event : filling.events)
        heardFill = heardFill || (event.message.isNoteOn() && event.message.getNoteNumber() == 72);
    check (heardFill && engine.isClipFillActive (0),
           "pressing Fill substitutes the alternate pattern without launching another clip");
    check (engine.clipPhase (0) > phaseBeforeFill,
           "the fill keeps advancing the original clip phase instead of restarting it");

    engine.setClipFill (0, -1, Quantize::immediate);
    Capture returned;
    returned.run (engine, 47);
    bool heardSourceAgain = false;
    for (const auto& event : returned.events)
        heardSourceAgain = heardSourceAgain
                           || (event.message.isNoteOn() && event.message.getNoteNumber() == 60);
    check (heardSourceAgain && ! engine.isClipFillActive (0),
           "releasing Fill returns to A at the continuing phase");
}

void testSwingRatchetsTiesMicrotiming()
{
    std::cout << "\npatterns: swing, ratchets, ties, microtiming" << std::endl;

    // Swing: the odd sixteenth moves later by swing * half a step.
    {
        auto pattern = Pattern::create ("Swung");
        pattern.swing = 0.5f;
        pattern.lanes.add (makeNoteLane ("l1", "p1", 4, 4, 1));
        juce::Array<Pattern> patterns; patterns.add (pattern);
        juce::Array<Clip> clips; Clip clip; clip.clipId = "c"; clip.patternId = pattern.patternId;
        clip.launchQuantize = Quantize::immediate; clips.add (clip);

        auto song = compileSong (patterns, clips, contextForOnePart());
        const auto& events = song->patterns[0].lanes[0].events;
        check (std::abs (events[0].ppq) < 1.0e-9 && std::abs (events[1].ppq - 0.3125) < 1.0e-9,
               "swing delays the odd steps and leaves the even ones alone");
    }

    // Ratchets: one step becomes N events inside the step.
    {
        auto pattern = Pattern::create ("Ratchet");
        auto lane = makeNoteLane ("l1", "p1", 4, 4, 4);
        lane.steps.getReference (0).ratchets = 3;
        pattern.lanes.add (lane);
        juce::Array<Pattern> patterns; patterns.add (pattern);
        juce::Array<Clip> clips; Clip clip; clip.clipId = "c"; clip.patternId = pattern.patternId;
        clip.launchQuantize = Quantize::immediate; clips.add (clip);

        auto song = compileSong (patterns, clips, contextForOnePart());
        const auto& events = song->patterns[0].lanes[0].events;
        check (events.size() == 3, "three ratchets compile into three events");
        check (std::abs (events[1].ppq - 1.0 / 12.0) < 1.0e-9,
               "spaced evenly across the step they subdivide");
    }

    // Ties: the following step extends the note instead of retriggering it.
    {
        auto pattern = Pattern::create ("Tied");
        auto lane = makeNoteLane ("l1", "p1", 4, 4, 4);
        lane.steps.getReference (0).gate = 1.0f;
        lane.steps.getReference (1).active = true;
        lane.steps.getReference (1).tie = true;
        pattern.lanes.add (lane);
        juce::Array<Pattern> patterns; patterns.add (pattern);
        juce::Array<Clip> clips; Clip clip; clip.clipId = "c"; clip.patternId = pattern.patternId;
        clip.launchQuantize = Quantize::immediate; clips.add (clip);

        auto song = compileSong (patterns, clips, contextForOnePart());
        const auto& events = song->patterns[0].lanes[0].events;
        check (events.size() == 1, "a tie is not an event of its own");
        check (std::abs (events[0].durationPpq - 0.5) < 1.0e-9,
               "it is length on the note before it");
    }

    // Microtiming: a per-step nudge, ahead or behind the grid.
    {
        auto pattern = Pattern::create ("Nudged");
        auto lane = makeNoteLane ("l1", "p1", 4, 4, 4);
        lane.steps.getReference (0).microtiming = 0.25f;
        pattern.lanes.add (lane);
        juce::Array<Pattern> patterns; patterns.add (pattern);
        juce::Array<Clip> clips; Clip clip; clip.clipId = "c"; clip.patternId = pattern.patternId;
        clip.launchQuantize = Quantize::immediate; clips.add (clip);

        auto song = compileSong (patterns, clips, contextForOnePart());
        check (std::abs (song->patterns[0].lanes[0].events[0].ppq - 0.0625) < 1.0e-9,
               "microtiming moves the event by a fraction of its step");
    }
}

void testProbabilityAndConditions()
{
    std::cout << "\npatterns: probability and conditions are reproducible" << std::endl;

    CompiledEvent event;
    event.probability = 50;
    event.seed = 12345;

    int played = 0;
    for (int loop = 0; loop < 1000; ++loop)
        played += eventPlaysOnLoop (event, loop, 0) ? 1 : 0;
    check (played > 400 && played < 600, "a 50% step plays about half the time");

    int replayed = 0;
    for (int loop = 0; loop < 1000; ++loop)
        replayed += eventPlaysOnLoop (event, loop, 0) ? 1 : 0;
    check (played == replayed, "and exactly the same times on the next run — a rehearsable show");

    event.probability = 100;
    event.conditionEvery = 3;
    event.conditionOffset = 1;
    check (! eventPlaysOnLoop (event, 0, 0) && eventPlaysOnLoop (event, 1, 0)
             && ! eventPlaysOnLoop (event, 2, 0) && eventPlaysOnLoop (event, 4, 0),
           "a 2:3 condition plays on the second loop of every three");

    event.probability = 0;
    event.conditionEvery = 1;
    check (! eventPlaysOnLoop (event, 0, 0), "zero probability never plays");
}

void testPolymeterAndEuclid()
{
    std::cout << "\npatterns: polymeter and euclidean fills" << std::endl;

    auto pattern = Pattern::create ("Poly");
    pattern.lanes.add (makeNoteLane ("l1", "p1", 4, 4, 4, 60));   // one hit every beat
    pattern.lanes.add (makeNoteLane ("l2", "p1", 3, 4, 3, 72));   // one hit every 3/4 beat
    juce::Array<Pattern> patterns; patterns.add (pattern);
    juce::Array<Clip> clips; Clip clip; clip.clipId = "c"; clip.patternId = pattern.patternId;
    clip.launchQuantize = Quantize::immediate; clips.add (clip);

    auto song = compileSong (patterns, clips, contextForOnePart());
    check (std::abs (song->patterns[0].lanes[0].lengthPpq - 1.0) < 1.0e-9
             && std::abs (song->patterns[0].lanes[1].lengthPpq - 0.75) < 1.0e-9,
           "each lane keeps its own loop length");
    check (std::abs (song->patterns[0].lengthPpq - 1.0) < 1.0e-9,
           "the pattern's own loop is the longest lane");

    PerformanceEngine engine;
    engine.prepare (sampleRate, blockSize, 1);
    engine.setSong (std::move (song), 1);
    engine.getTransport().setTempo (120.0);
    engine.getTransport().start();
    engine.launchClip (0);

    Capture capture;
    capture.run (engine, 281);   // three beats at 120bpm, less one block
    int low = 0, high = 0;
    for (const auto& e : capture.events)
        if (e.message.isNoteOn())
            (e.message.getNoteNumber() == 60 ? low : high) += 1;
    check (low == 3 && high == 4,
           "three beats give the 1-beat lane three hits and the 3/4-beat lane four");

    const auto euclid = euclideanPattern (8, 3, 0);
    juce::String shape;
    for (const auto hit : euclid)
        shape += hit ? "x" : ".";
    check (shape == "..x..x.x" || shape == "x..x..x." || shape == ".x..x..x",
           "E(3,8) distributes three hits evenly over eight steps (" + shape + ")");
    check (euclideanPattern (16, 0, 0).contains (true) == false, "no pulses is silence");
}

void testNoOrphanNotes()
{
    std::cout << "\npatterns: no orphan notes, ever" << std::endl;

    auto pattern = Pattern::create ("Long");
    auto lane = makeNoteLane ("l1", "p1", 4, 4, 4);
    lane.steps.getReference (0).gate = 4.0f;    // a note that outlives any single block
    pattern.lanes.add (lane);
    juce::Array<Pattern> patterns; patterns.add (pattern);
    juce::Array<Clip> clips; Clip clip; clip.clipId = "c"; clip.patternId = pattern.patternId;
    clip.launchQuantize = Quantize::immediate; clips.add (clip);

    PerformanceEngine engine;
    engine.prepare (sampleRate, blockSize, 1);
    engine.setSong (compileSong (patterns, clips, contextForOnePart()), 1);
    engine.getTransport().setTempo (120.0);
    engine.getTransport().start();
    engine.launchClip (0);

    Capture capture;
    capture.run (engine, 4);
    check (capture.countNoteOns() == 1 && capture.countNoteOffs() == 0,
           "a long note is still sounding");

    // Stopping the transport releases it.
    engine.getTransport().stop();
    capture.clear();
    capture.run (engine, 2);
    check (capture.countNoteOffs() == 1, "stopping the transport releases what was sounding");

    // A jump releases too.
    engine.getTransport().start();
    engine.launchClip (0);
    capture.clear();
    capture.run (engine, 4);
    check (capture.countNoteOns() == 1, "playing again");
    engine.getTransport().setPosition (16.0);
    capture.clear();
    capture.run (engine, 2);
    check (capture.countNoteOffs() == 1, "and jumping the playhead releases it too");

    // Panic, from anywhere.
    engine.getTransport().setPosition (0.0);
    engine.launchClip (0);
    capture.clear();
    capture.run (engine, 4);
    check (capture.countNoteOns() >= 1, "sounding again");
    engine.panic();
    capture.clear();
    capture.run (engine, 1);
    check (capture.countNoteOffs() >= 1, "panic releases everything and stops every clip");
    check (! engine.isClipActive (0), "including the clips themselves");
}

void testLaunchQuantizeAndScenes()
{
    std::cout << "\nclips and scenes: quantized launch" << std::endl;

    auto pattern = Pattern::create ("Bar");
    pattern.lanes.add (makeNoteLane ("l1", "p1", 4, 4, 4));   // one note at the top
    juce::Array<Pattern> patterns; patterns.add (pattern);

    juce::Array<Clip> clips;
    Clip a; a.clipId = "a"; a.patternId = pattern.patternId; a.launchQuantize = Quantize::bar;
    Clip b; b.clipId = "b"; b.patternId = pattern.patternId; b.launchQuantize = Quantize::bar;
    clips.add (a); clips.add (b);

    PerformanceEngine engine;
    engine.prepare (sampleRate, blockSize, 1);
    engine.setSong (compileSong (patterns, clips, contextForOnePart()), 7);
    engine.getTransport().setTempo (120.0);
    engine.getTransport().setTimeSignature (4, 4);
    engine.getTransport().start();

    // Launched a beat in, a bar-quantized clip waits for the bar line.
    Capture capture;
    capture.run (engine, 94);          // one beat
    engine.launchClip (0);
    capture.clear();
    capture.run (engine, 94);          // second beat: still waiting
    check (capture.countNoteOns() == 0 && engine.isClipPending (0),
           "a bar-quantized launch waits, and says it is waiting");

    capture.clear();
    capture.run (engine, 190);         // through the bar line
    check (capture.countNoteOns() >= 1 && engine.isClipActive (0),
           "and starts exactly at the bar");

    // A scene launches its clips together and announces itself with its token.
    juce::Array<int> sceneClips;
    sceneClips.add (1);
    engine.launchScene (sceneClips, true, Quantize::bar, 42);
    capture.clear();
    capture.run (engine, 380);

    bool sawScene = false;
    PerformanceEngine::OutEvent event;
    while (engine.popEvent (event))
        if (event.type == PerformanceEngine::OutEvent::Type::sceneApplied && event.index == 42)
            sawScene = event.generation == 7;
    check (sawScene, "a scene reports the moment it landed, with the song generation");
    check (engine.isClipActive (1) && ! engine.isClipActive (0),
           "its clips are running and the ones it omits were stopped");

    // A macro/mixer-only scene has no clip state to carry its token, but must still wait for
    // the requested boundary rather than applying as soon as the command queue is drained.
    PerformanceEngine emptySceneEngine;
    emptySceneEngine.prepare (sampleRate, blockSize, 1);
    emptySceneEngine.setSong (compileSong (patterns, clips, contextForOnePart()), 8);
    emptySceneEngine.getTransport().setTempo (120.0);
    emptySceneEngine.getTransport().setTimeSignature (4, 4);
    emptySceneEngine.getTransport().start();
    capture.run (emptySceneEngine, 94);   // roughly one beat into the bar
    while (emptySceneEngine.popEvent (event)) {}

    juce::Array<int> noSceneClips;
    emptySceneEngine.launchScene (noSceneClips, true, Quantize::bar, 43);
    capture.run (emptySceneEngine, 94);
    bool arrivedEarly = false;
    while (emptySceneEngine.popEvent (event))
        arrivedEarly = arrivedEarly || (event.type == PerformanceEngine::OutEvent::Type::sceneApplied
                                         && event.index == 43);
    check (! arrivedEarly, "an empty scene also waits for its musical boundary");

    capture.run (emptySceneEngine, 190);
    bool emptySceneLanded = false;
    while (emptySceneEngine.popEvent (event))
        emptySceneLanded = emptySceneLanded
                           || (event.type == PerformanceEngine::OutEvent::Type::sceneApplied
                               && event.index == 43 && event.generation == 8);
    check (emptySceneLanded, "and announces at the boundary without needing a dummy clip");
}

void testFrozenMidiUsesPostFxStaging()
{
    std::cout << "\nMIDI freeze: rendered clips bypass the part chain" << std::endl;

    auto pattern = Pattern::create ("Frozen notes");
    pattern.lanes.add (makeNoteLane ("frozen-lane", "p1", 4, 4, 4));
    juce::Array<Pattern> patterns; patterns.add (pattern);
    Clip clip;
    clip.clipId = "frozen";
    clip.patternId = pattern.patternId;
    clip.launchQuantize = Quantize::immediate;
    clip.frozenMidi = true;
    juce::Array<Clip> clips; clips.add (clip);

    PerformanceEngine engine;
    engine.prepare (sampleRate, blockSize, 1);
    engine.setSong (compileSong (patterns, clips, contextForOnePart()), 9);
    engine.getTransport().start();
    engine.launchClip (0, Quantize::immediate);
    juce::MidiBuffer input;
    engine.processBlock (blockSize, input);

    int ordinaryNotes = 0, renderedNotes = 0;
    for (const auto metadata : engine.stagingFor (0))
        ordinaryNotes += metadata.getMessage().isNoteOn() ? 1 : 0;
    for (const auto metadata : engine.postFxStagingFor (0))
        renderedNotes += metadata.getMessage().isNoteOn() ? 1 : 0;
    check (ordinaryNotes == 0 && renderedNotes == 1,
           "a frozen note leaves only through the post-MIDI-FX staging buffer");
}

void testParameterLanesAndGlide()
{
    std::cout << "\nautomation: parameter lanes leave through the queue" << std::endl;

    auto pattern = Pattern::create ("Auto");
    Lane lane;
    lane.laneId = "auto";
    lane.type = LaneType::parameter;
    lane.targetId = "p1";
    lane.parameterId = "cutoff";
    lane.stepCount = 4;
    lane.stepsPerBeat = 4;
    lane.resizeSteps();
    for (int i = 0; i < 4; ++i)
    {
        auto& step = lane.steps.getReference (i);
        step.active = true;
        step.value = (float) i / 3.0f;
    }
    pattern.lanes.add (lane);

    juce::Array<Pattern> patterns; patterns.add (pattern);
    juce::Array<Clip> clips; Clip clip; clip.clipId = "c"; clip.patternId = pattern.patternId;
    clip.launchQuantize = Quantize::immediate; clips.add (clip);

    auto song = compileSong (patterns, clips, contextForOnePart());
    check (song->parameterTargets.size() == 1
             && song->parameterTargets[0].parameterId == "cutoff",
           "a resolved automation lane registers its target once");

    PerformanceEngine engine;
    engine.prepare (sampleRate, blockSize, 1);
    engine.setSong (std::move (song), 3);
    engine.getTransport().setTempo (120.0);
    engine.getTransport().start();
    engine.launchClip (0);

    juce::MidiBuffer empty;
    for (int b = 0; b < 93; ++b)
        engine.processBlock (blockSize, empty);

    std::vector<float> values;
    PerformanceEngine::OutEvent event;
    while (engine.popEvent (event))
        if (event.type == PerformanceEngine::OutEvent::Type::parameterValue)
        {
            check (event.index == 0 && event.generation == 3, "carrying its target and generation");
            values.push_back (event.value);
        }

    check (values.size() == 4, "four steps deliver four values");
    check (! values.empty() && std::abs (values.back() - 1.0f) < 1.0e-6,
           "and the last is the value the last step holds");
    check (engine.stagingFor (0).isEmpty(),
           "a parameter lane emits no MIDI — it is not a CC in disguise");

    // An unresolved target is marked, never retargeted by name.
    CompileContext refusing;
    refusing.partIndexFor = [] (const juce::String&) { return 0; };
    refusing.parameterResolves = [] (const juce::String&, const juce::String&, const juce::String&)
                                 { return false; };
    auto unresolvedSong = compileSong (patterns, clips, refusing);
    check (unresolvedSong->parameterTargets.empty()
             && unresolvedSong->patterns[0].lanes[0].targetIndex == -1,
           "an unresolved automation lane compiles to silence, not to somebody else's parameter");
    patterns.getReference (0).lanes.getReference (0).glide = true;
    auto gliding = compileSong (patterns, clips, contextForOnePart());
    auto points = std::make_shared<TimedParameterBlock>();
    points->prepare (1);
    gliding->parameterTargets[0].parameter = 0;
    gliding->parameterTargets[0].timed = points;
    PerformanceEngine ramp;
    ramp.prepare (sampleRate, blockSize, 1);
    ramp.setSong (std::move (gliding), 1);
    ramp.getTransport().setTempo (120);
    ramp.getTransport().start();
    ramp.launchClip (0);
    float value = -1;
    int offset = -1;
    for (int i = 0; i < 82; ++i)
    {
        ramp.processBlock (blockSize, empty);
        for (const auto& point : points->finish()) { value = point.value; offset = point.offset; }
    }
    check (std::abs (value - 0.5f) < .01f, "glide is halfway back to the first value halfway through the wrap");
    check (offset == blockSize - 1, "end-of-block glide reaches the plug-in at the end of the rendered window");

}

void testLineSteeringAndSlide()
{
    auto pattern = Pattern::create ("Line");
    auto lane = makeNoteLane ("line", "p1", 4, 4, 1, 60);
    lane.lineFollow = "key";
    lane.lineLatch = true;
    pattern.lanes.add (lane);
    Clip clip;
    clip.clipId = "line-clip"; clip.patternId = pattern.patternId; clip.launchQuantize = Quantize::immediate;
    const auto firstPitch = [&] (juce::MidiBuffer input)
    {
        PerformanceEngine engine;
        engine.prepare (sampleRate, blockSize, 1);
        engine.setSong (compileSong ({pattern}, {clip}, contextForOnePart()), 1);
        engine.getTransport().start(); engine.launchClip (0);
        engine.processBlock (blockSize, input);
        for (auto m : engine.stagingFor (0))
            if (m.getMessage().isNoteOn()) return m.getMessage().getNoteNumber();
        return -1;
    };
    const auto on = [] (int ch, int note) { return juce::MidiMessage::noteOn (ch, note, (juce::uint8) 90); };
    juce::MidiBuffer keys;
    keys.addEvent (on (1, 65), 0);
    keys.addEvent (on (1, 70), 80);
    check (firstPitch (keys) == 65, "a later steering key cannot transpose an earlier note in the same block");
    keys.clear(); keys.addEvent (on (2, 66), 0);
    keys.addEvent (juce::MidiMessage::allNotesOff (1), 0);
    check (firstPitch (keys) == 66, "channel one's release leaves channel two's steering key held");
    keys.clear(); keys.addEvent (on (1, 65), 0); keys.addEvent (on (1, 70), 0);
    keys.addEvent (juce::MidiMessage::noteOff (1, 70), 0);
    check (firstPitch (keys) == 65, "a held steering key takes precedence over the last released key with latch enabled");
    keys.addEvent (juce::MidiMessage::noteOff (1, 65), 0);
    check (firstPitch (keys) == 70, "with all keys released latch recalls the last key struck");

    auto& line = pattern.lanes.getReference (0);
    pattern.swing = .6f;
    line.steps.getReference (0).slide = true;
    line.steps.getReference (1).microtiming = .15f;
    auto played = compileSong ({pattern}, {}, contextForOnePart());
    const auto& notes = played->patterns[0].lanes[0].events;
    check (notes[0].ppq + notes[0].durationPpq > notes[1].ppq,
           "a synth slide still overlaps its target when swing and a late nudge move that note");
    line.lineGlide = "cc";
    line.lineFollow = "off";
    line.steps.getReference (1).note = 62;
    PerformanceEngine ccEngine;
    ccEngine.prepare (sampleRate, blockSize, 1);
    ccEngine.setSong (compileSong ({pattern}, {clip}, contextForOnePart()), 1);
    ccEngine.getTransport().setTempo (120);
    ccEngine.getTransport().start(); ccEngine.launchClip (0);
    bool portamento = false, targetPlayedWithGlide = false;
    juce::MidiBuffer empty;
    for (int i = 0; i < 36; ++i)
    {
        ccEngine.processBlock (blockSize, empty);
        for (auto e : ccEngine.stagingFor (0))
        {
            const auto msg = e.getMessage();
            if (msg.isControllerOfType (65)) portamento = msg.getControllerValue() >= 64;
            if (msg.isNoteOn() && msg.getNoteNumber() == 62) targetPlayedWithGlide = portamento;
        }
    }
    check (targetPlayedWithGlide, "portamento remains enabled when the destination note actually sounds");
    ccEngine.stopClip (0, Quantize::immediate);
    ccEngine.processBlock (blockSize, empty);
    bool reset = false;
    for (auto e : ccEngine.stagingFor (0))
        reset |= e.getMessage().isControllerOfType (65) && e.getMessage().getControllerValue() == 0;
    check (reset, "stopping a portamento line releases the controller it enabled on the instrument");

}

void testFollowActions()
{
    std::cout << "\nclips: follow actions and one-shots" << std::endl;

    auto pattern = Pattern::create ("Beat");
    pattern.lanes.add (makeNoteLane ("l1", "p1", 4, 4, 4));
    juce::Array<Pattern> patterns; patterns.add (pattern);

    juce::Array<Clip> clips;
    Clip a; a.clipId = "a"; a.patternId = pattern.patternId; a.launchQuantize = Quantize::immediate;
    a.followClipId = "b"; a.followAfterLoops = 2;
    Clip b; b.clipId = "b"; b.patternId = pattern.patternId; b.launchQuantize = Quantize::immediate;
    b.loop = false;
    clips.add (a); clips.add (b);

    PerformanceEngine engine;
    engine.prepare (sampleRate, blockSize, 1);
    engine.setSong (compileSong (patterns, clips, contextForOnePart()), 1);
    engine.getTransport().setTempo (120.0);
    engine.getTransport().start();
    engine.launchClip (0);

    Capture capture;
    capture.run (engine, 200);   // two loops of one beat
    check (! engine.isClipActive (0) && engine.isClipActive (1),
           "after its follow count the clip hands over to the one it names");

    capture.clear();
    capture.run (engine, 200);
    check (! engine.isClipActive (1), "and a one-shot clip stops itself after a single loop");

    const auto runFollowAction = [&patterns] (const juce::String& action)
    {
        juce::Array<Clip> candidates;
        for (int i = 0; i < 3; ++i)
        {
            Clip candidate;
            candidate.clipId = "candidate-" + juce::String (i);
            candidate.patternId = patterns[0].patternId;
            candidate.launchQuantize = Quantize::immediate;
            if (i == 0)
            {
                candidate.followAction = action;
                candidate.followAfterLoops = 1;
            }
            candidates.add (candidate);
        }

        PerformanceEngine candidateEngine;
        candidateEngine.prepare (sampleRate, blockSize, 1);
        candidateEngine.setSong (compileSong (patterns, candidates, contextForOnePart()), 1);
        candidateEngine.getTransport().setTempo (120.0);
        candidateEngine.getTransport().start();
        candidateEngine.launchClip (0);
        Capture actionCapture;
        actionCapture.run (candidateEngine, 100);

        int active = -1;
        for (int i = 0; i < 3; ++i)
            if (candidateEngine.isClipActive (i))
                active = active < 0 ? i : -2;
        return active;
    };

    check (runFollowAction ("next") == 1,
           "Next follows document order without naming a target");
    const auto firstRandom = runFollowAction ("random");
    check ((firstRandom == 1 || firstRandom == 2) && runFollowAction ("random") == firstRandom,
           "Random chooses another clip reproducibly from the clip identity");
    check (runFollowAction ("stop") == -1,
           "Stop ends the clip after its loop count without launching another");
    {
        const auto run = [&] (bool follow)
        {
            auto target = Pattern::create ("Answer");
            target.lanes.add (makeNoteLane ("answer", "p1", 4, 4, 4, 72));
            Clip first = a, second = b;
            first.loop = follow;
            if (!follow) first.followClipId.clear();
            first.followAction = follow ? "clip" : "none";
            first.followAfterLoops = 1;
            second.patternId = target.patternId;
            PerformanceEngine sampler;
            sampler.prepare (sampleRate, 60001, 1);
            sampler.setSong (compileSong ({pattern, target}, {first, second}, contextForOnePart()), 1);
            sampler.getTransport().start();
            sampler.launchClip (0);
            juce::MidiBuffer keys;
            sampler.processBlock (60001, keys);
            std::vector<std::pair<int,int>> notes;
            for (auto e : sampler.stagingFor (0)) if (auto m = e.getMessage(); m.isNoteOn())
                notes.emplace_back (e.samplePosition, m.getNoteNumber());
            return notes;
        };
        using Notes = std::vector<std::pair<int,int>>;
        check (run (false) == Notes {{0, 60}},
               "a one-shot stops after one loop when a single callback spans several loops");
        check (run (true) == Notes {{0, 60}, {24000, 72}},
               "a follow target plays at the musical boundary in the same offline callback");
    }

    {
        auto fast = Pattern::create ("Grid");
        fast.lanes.add (makeNoteLane ("sixteenths", "p1", 4, 4, 1));
        Clip launch;
        launch.clipId = "relaunch"; launch.patternId = fast.patternId;
        launch.launchQuantize = Quantize::immediate;
        PerformanceEngine sampler;
        sampler.prepare (sampleRate, 26000, 1);
        sampler.setSong (compileSong ({fast}, {launch}, contextForOnePart()), 1);
        sampler.getTransport().start();
        sampler.launchClip (0);
        juce::MidiBuffer keys;
        sampler.processBlock (1000, keys);
        sampler.launchClip (0, Quantize::beat);
        sampler.processBlock (25000, keys);
        std::vector<int> ons, offs;
        for (auto e : sampler.stagingFor (0))
        {
            if (e.getMessage().isNoteOn()) ons.push_back (e.samplePosition);
            if (e.getMessage().isNoteOff()) offs.push_back (e.samplePosition);
        }
        check (ons == std::vector<int> ({5000,11000,17000,23000}),
               "a quantized relaunch plays the original part up to its requested beat");
        check (!offs.empty() && offs[0] == 2000,
               "a short gate ends at its authored sample even when another attack shares the callback");
    }

    {
        PerformanceEngine sampler;
        sampler.prepare (sampleRate, 25000, 1);
        sampler.setSong (compileSong (patterns, clips, contextForOnePart()), 1);
        sampler.getTransport().start();
        juce::MidiBuffer keys;
        sampler.processBlock (1000, keys);
        sampler.launchClip (0, Quantize::beat);
        sampler.armCapture (0, 0);
        keys.addEvent (juce::MidiMessage::noteOn (1, 55, (juce::uint8) 100), 500);
        keys.addEvent (juce::MidiMessage::noteOn (1, 75, (juce::uint8) 100), 23500);
        sampler.processBlock (25000, keys);
        std::vector<int> captured;
        PerformanceEngine::OutEvent event;
        while (sampler.popEvent (event))
            if (event.type == PerformanceEngine::OutEvent::Type::capturedNote) captured.push_back (event.data1);
        check (captured == std::vector<int> ({75}),
               "overdub ignores keys played before the armed clip starts within the same callback");
    }

}

// A VARIATION OF THE THING YOU ARE PLAYING. makePatternVariation does one pattern; what a
// performer wants on stage is a B version of the whole scene. A scene is heterogeneous, so
// "forty per cent different" has to mean something different per kind — and the kinds where it
// means NOTHING are the ones worth pinning, because inventing a midpoint that does not exist is
// silent and wrong.

// A GESTURE LIBRARY. There was a groove library for the timing of notes and no equivalent for the
// shape of a movement, though they are the same kind of reusable human artefact. What makes one
// possible is that a shape is stored against NORMALISED TIME rather than steps: read a wobble off
// a sixteen-step lane and it has to land on a thirty-two-step one meaning the same thing.

void testGestureLibrary()
{
    std::cout << "\ngestures: a movement you can keep and put somewhere else" << std::endl;

    const auto parameterLane = [] (const juce::String& laneId, int stepCount,
                                   std::initializer_list<std::pair<int, float>> values)
    {
        Lane lane;
        lane.laneId = laneId;
        lane.type = LaneType::parameter;
        lane.name = "Cutoff";
        lane.targetId = "p1";
        lane.parameterId = "cutoff";
        lane.stepCount = stepCount;
        lane.stepsPerBeat = 4;
        lane.resizeSteps();
        for (const auto& [index, value] : values)
        {
            auto& step = lane.steps.getReference (index);
            step.active = true;
            step.value = value;
        }
        return lane;
    };

    // -- reading one out --------------------------------------------------------------------
    {
        auto pattern = Pattern::create ("Sweep");
        pattern.lanes.add (parameterLane ("l1", 16, { { 0, 0.0f }, { 8, 1.0f }, { 15, 0.0f } }));

        const auto shape = gestureFromLane (pattern, "l1", "My sweep");
        check (shape.points.size() == gestureShapePoints,
               "a shape is a fixed curve over normalised time, whatever the lane's length");
        check (shape.name == "My sweep" && shape.source == "imported", "named as asked, and its own");
        check (shape.points.getFirst() < 0.1f, "it starts where the movement started");
        check (shape.points[gestureShapePoints / 2] > 0.8f, "peaks where the movement peaked");
        check (shape.points.getLast() < 0.4f, "and comes back down");

        // Only ACTIVE steps carry a value; the rest are what the lane's glide passes through.
        // Reading them would read zeroes nobody ever heard.
        auto sparse = Pattern::create ("Two");
        sparse.lanes.add (parameterLane ("l1", 16, { { 0, 0.2f }, { 15, 0.9f } }));
        const auto rising = gestureFromLane (sparse, "l1");
        check (rising.points.getFirst() < rising.points.getLast(),
               "two active steps twelve apart still describe going somewhere");
    }

    // -- and what has nothing to read ---------------------------------------------------------
    {
        // FOUR active steps, deliberately: with only one, this would pass because a single
        // value is not a movement, and the assertion would be testing the wrong rule while
        // reading as though it tested this one.
        auto notes = Pattern::create ("Beat");
        notes.lanes.add (makeNoteLane ("n1", "p1", 8, 4, 2));
        check (gestureFromLane (notes, "n1").points.isEmpty(),
               "a note lane has velocities, not a curve, and answers with nothing");
        check (gestureFromLane (notes).points.isEmpty(),
               "and asking a pattern with no curve lane at all is the same answer");

        auto single = Pattern::create ("One");
        single.lanes.add (parameterLane ("l1", 16, { { 4, 0.7f } }));
        check (gestureFromLane (single, "l1").points.isEmpty(),
               "one value is a position, not a movement — so there is nothing to keep");

        auto none = Pattern::create ("Empty");
        none.lanes.add (parameterLane ("l1", 16, {}));
        check (gestureFromLane (none, "l1").points.isEmpty(), "and a lane nothing moved on is empty");
    }

    // -- putting one on ------------------------------------------------------------------------
    {
        auto pattern = Pattern::create ("Target");
        pattern.lanes.add (parameterLane ("l1", 32, {}));
        pattern.lanes.add (makeNoteLane ("n1", "p1", 4, 4, 4));

        GestureShape rise;
        rise.gestureId = "g1";
        rise.name = "Rise";
        for (int i = 0; i < gestureShapePoints; ++i)
            rise.points.add ((float) i / (float) gestureShapePoints);

        check (applyGestureShape (pattern, rise, "l1", 1.0f), "a curve lane takes a gesture");
        const auto& lane = pattern.lanes.getReference (0);
        check (lane.glide, "and glides, because a gesture left stepping is a staircase");
        check (lane.steps.getFirst().value < 0.1f && lane.steps.getLast().value > 0.9f,
               "the shape is stretched across the lane's own length, not truncated to its own");
        bool allActive = true;
        for (const auto& step : lane.steps)
            allActive = allActive && step.active;
        check (allActive, "every step it writes sounds — a curve in inactive steps plays nothing");

        // A note lane is not somewhere a gesture can live, and saying so beats writing values
        // into a lane that has no use for them.
        check (! applyGestureShape (pattern, rise, "n1", 1.0f), "a note lane refuses");
        check (! applyGestureShape (pattern, rise, "nope", 1.0f), "so does a lane that is not there");
        check (! applyGestureShape (pattern, GestureShape{}, "l1", 1.0f), "and an empty shape does nothing");
    }

    // -- depth, which is not a blend -------------------------------------------------------
    {
        auto pattern = Pattern::create ("Depth");
        pattern.lanes.add (parameterLane ("l1", 16, {}));
        for (auto& step : pattern.lanes.getReference (0).steps)
            step.value = 0.9f;   // whatever happened to be in the lane

        // Low for the first half of the pass, high for the second: mean 0.5, and a period the
        // lane's sixteen steps can actually see. A shape that alternated every point would be
        // sampled only on the even ones here, which is aliasing rather than a depth bug.
        GestureShape wobble;
        wobble.gestureId = "g2";
        for (int i = 0; i < gestureShapePoints; ++i)
            wobble.points.add (i < gestureShapePoints / 2 ? 0.2f : 0.8f);

        applyGestureShape (pattern, wobble, "l1", 0.5f);
        const auto& lane = pattern.lanes.getReference (0);

        float low = 1.0f, high = 0.0f;
        for (const auto& step : lane.steps)
        {
            low = juce::jmin (low, step.value);
            high = juce::jmax (high, step.value);
        }
        // Half depth around the shape's OWN mean of 0.5, so 0.35..0.65 — not dragged toward the
        // 0.9 that happened to be in the lane, which would make the result depend on history.
        check (low > 0.3f && low < 0.4f && high > 0.6f && high < 0.7f,
               "depth scales the movement around its own centre, not toward what the lane held");

        // Zero depth is the movement flattened to its own centre, which is what "no movement"
        // means for a shape — and every value lands there rather than wherever it was.
        auto flatPattern = Pattern::create ("Flat");
        flatPattern.lanes.add (parameterLane ("l1", 16, {}));
        applyGestureShape (flatPattern, wobble, "l1", 0.0f);
        for (const auto& step : flatPattern.lanes.getReference (0).steps)
            check (std::abs (step.value - 0.5f) < 1.0e-5f, "no depth is flat at the centre");
    }

    // -- a shape repeats rather than running out ---------------------------------------------
    {
        GestureShape shape;
        for (int i = 0; i < gestureShapePoints; ++i)
            shape.points.add ((float) i / (float) gestureShapePoints);

        check (std::abs (shape.at (0.0f) - shape.at (1.0f)) < 1.0e-5f,
               "one full pass wraps to the start, so a shape on a longer lane repeats");
        check (shape.at (1.25f) > shape.at (1.0f), "and keeps going round rather than holding");
        check (shape.at (-0.25f) > 0.5f, "a negative phase wraps too rather than clamping to zero");
    }

    // -- the round trip, which is the whole promise ------------------------------------------
    {
        auto source = Pattern::create ("Source");
        source.lanes.add (parameterLane ("l1", 16, { { 0, 0.1f }, { 8, 0.9f }, { 15, 0.3f } }));
        const auto read = gestureFromLane (source, "l1");

        // Onto a lane of a DIFFERENT length: the point of storing against normalised time.
        auto longer = Pattern::create ("Longer");
        longer.lanes.add (parameterLane ("l2", 32, {}));
        check (applyGestureShape (longer, read, "l2", 1.0f), "a sixteen-step move lands on thirty-two");

        const auto& written = longer.lanes.getReference (0);
        check (written.steps.getFirst().value < 0.3f, "starting where it started");
        check (written.steps[16].value > 0.7f, "peaking half way through, not a quarter of the way");
        check (written.steps.getLast().value < 0.6f, "and ending where it ended");
    }

    // -- factory shapes, and what survives being written down ---------------------------------
    {
        const auto factory = GestureShape::factoryShapes();
        check (factory.size() == 4, "somebody with an empty library still has something to try");
        for (const auto& shape : factory)
        {
            check (shape.source == "factory" && shape.gestureId.isNotEmpty(), "each is a factory shape");
            check (shape.points.size() == gestureShapePoints, "at the stored resolution");
            for (const auto point : shape.points)
                check (point >= 0.0f && point <= 1.0f, "inside the scale it will be written to");
        }

        GestureShape restored;
        check (gestureShapeFromVar (gestureShapeToVar (factory.getFirst()), restored),
               "a shape serialises");
        check (restored.gestureId == factory.getFirst().gestureId
                 && restored.source == "factory"
                 && restored.points.size() == factory.getFirst().points.size(),
               "with its identity and its curve");

        GestureShape refused;
        check (! gestureShapeFromVar (gestureShapeToVar (GestureShape{}), refused),
               "and a shape with no id is refused rather than loaded as a nameless row");

        auto tooShort = gestureShapeToVar (factory.getFirst());
        tooShort.getDynamicObject()->setProperty ("points", juce::Array<juce::var> { 0.5 });
        check (! gestureShapeFromVar (tooShort, refused),
               "so is one point, which is a position and not a movement");
    }
}

void testSceneVariations()
{
    std::cout << "\nscenes: a B version of the thing you are playing" << std::endl;

    auto pattern = Pattern::create ("Beat");
    pattern.lanes.add (makeNoteLane ("l1", "p1", 4, 4, 4));
    juce::Array<Pattern> patterns; patterns.add (pattern);

    juce::Array<Clip> clips;
    Clip clip; clip.clipId = "clip-a"; clip.name = "Riff"; clip.patternId = pattern.patternId;
    clip.launchQuantize = Quantize::bar; clip.loop = true;
    clip.followAction = "clip"; clip.followClipId = "clip-b"; clip.followAfterLoops = 2;
    clips.add (clip);
    Clip other; other.clipId = "clip-b"; other.patternId = pattern.patternId;
    clips.add (other);

    Scene source;
    source.sceneId = "scene-1";
    source.name = "Verse";
    source.clipIds.add ("clip-a");
    source.tempo = 124.0;
    source.morphBeats = 4.0;
    source.launchQuantize = Quantize::bar;

    SceneSlot slot;
    slot.partId = "p1";
    slot.volume = 1.0f;  slot.applyVolume = true;
    slot.pan = 0.0f;     slot.applyPan = true;
    slot.mute = true;    slot.enabled = false;
    source.slots.add (slot);

    SceneMacroValue macro; macro.macroId = "m1"; macro.value = 0.5f;
    source.macros.add (macro);

    SceneParameterValue cutoff;  cutoff.targetId = "p1";  cutoff.parameterId = "cutoff";
    cutoff.value = 0.5f;
    SceneParameterValue wave;    wave.targetId = "p1";    wave.parameterId = "wave";
    wave.value = 0.25f;
    source.parameters.add (cutoff);
    source.parameters.add (wave);

    // Only `cutoff` has a midpoint. A five-way waveform selector does not, and the caller is the
    // only thing that knows — a SceneParameterValue is a bare float with no kind beside it.
    const SceneParameterIsContinuous isContinuous =
        [] (const juce::String&, const juce::String& parameterId) { return parameterId == "cutoff"; };

    Scene b;
    makeSceneVariation (source, 'B', 0.5f, patterns, clips, b, isContinuous);

    check (b.sceneId != source.sceneId && b.name == "Verse B",
           "a variation is a new scene, named after the one it came from");
    check (b.variationLabel == "B" && b.variationGroupId == "scene-1"
             && b.variationSourceSceneId == "scene-1",
           "and the family is traceable after somebody renames all four");

    // -- the clips ------------------------------------------------------------------------
    check (b.clipIds.size() == 1 && b.clipIds[0] != "clip-a",
           "the variation launches its own clip, not the source's");
    check (clips.size() == 3, "which was appended rather than moved out from under the source");
    check (source.clipIds.size() == 1 && source.clipIds[0] == "clip-a",
           "and the source scene is untouched — nothing is taken from a set that is playing");

    const Clip* made = nullptr;
    for (const auto& candidate : clips)
        if (candidate.clipId == b.clipIds[0])
            made = &candidate;
    check (made != nullptr && made->name == "Riff B", "the new clip says which variation it is");
    check (made != nullptr && made->patternId != pattern.patternId,
           "and plays the varied pattern rather than the original");
    check (made != nullptr && made->launchQuantize == Quantize::bar && made->loop,
           "launch behaviour is inherited: the B section starts the way the A section does");
    // A follow names a clip in the SOURCE scene. Carrying it over would make the variation hand
    // off into the section it is a variation of, which is never what was meant.
    check (made != nullptr && made->followAction == "none" && made->followClipId.isEmpty()
             && made->followAfterLoops == 0,
           "but the follow does not come with it");

    const Pattern* varied = nullptr;
    for (const auto& candidate : patterns)
        if (made != nullptr && candidate.patternId == made->patternId)
            varied = &candidate;
    check (varied != nullptr && varied->variationLabel == "B"
             && varied->variationGroupId == pattern.patternId,
           "the pattern it plays is that pattern's own B, in the same variation group");

    // -- what a percentage means, per kind ---------------------------------------------------
    check (! b.slots.isEmpty() && b.slots.getReference (0).volume != slot.volume,
           "a level moves, because a level has a midpoint");
    check (b.slots.getReference (0).pan != slot.pan, "so does pan");
    check (b.slots.getReference (0).mute == true && b.slots.getReference (0).enabled == false,
           "a mute does NOT — there is no such thing as forty per cent muted, and flipping it "
           "would be the program overruling a decision somebody made");
    check (b.macros.getReference (0).value != macro.value, "a macro value moves");
    check (b.parameters.getReference (0).value != cutoff.value, "a continuous parameter moves");
    check (b.parameters.getReference (1).value == wave.value,
           "and a stepped one is held: a waveform four tenths of the way to somewhere is a byte "
           "the synth cannot read");

    check (b.tempo == 124.0 && b.morphBeats == 4.0 && b.launchQuantize == Quantize::bar,
           "structure is copied, not varied — a variation is of the sound, not of the set");

    // Levels stay inside their scales however hard it is pushed.
    {
        Scene extreme;
        Scene loud = source;
        loud.slots.getReference (0).volume = 2.0f;
        loud.slots.getReference (0).pan = 1.0f;
        loud.macros.getReference (0).value = 1.0f;
        juce::Array<Pattern> p2 = patterns; juce::Array<Clip> c2 = clips;
        makeSceneVariation (loud, 'D', 1.0f, p2, c2, extreme, isContinuous);
        check (extreme.slots.getReference (0).volume <= 2.0f
                 && extreme.slots.getReference (0).volume >= 0.0f,
               "a nudge cannot push a level off its own scale");
        check (std::abs (extreme.slots.getReference (0).pan) <= 1.0f, "nor pan off its");
        check (extreme.macros.getReference (0).value <= 1.0f
                 && extreme.macros.getReference (0).value >= 0.0f, "nor a macro off its");
    }

    // -- deterministic, because a variation you cannot rehearse is not a variation ----------
    {
        juce::Array<Pattern> p3 = patterns; juce::Array<Clip> c3 = clips;
        Scene again;
        makeSceneVariation (source, 'B', 0.5f, p3, c3, again, isContinuous);
        check (std::abs (again.slots.getReference (0).volume - b.slots.getReference (0).volume) < 1.0e-6f
                 && std::abs (again.macros.getReference (0).value - b.macros.getReference (0).value) < 1.0e-6f,
               "asking twice gives the same scene");

        Scene c;
        juce::Array<Pattern> p4 = patterns; juce::Array<Clip> c4 = clips;
        makeSceneVariation (source, 'C', 0.5f, p4, c4, c, isContinuous);
        check (std::abs (c.macros.getReference (0).value - b.macros.getReference (0).value) > 1.0e-6f,
               "and B and C are different scenes rather than the same one twice");
    }

    // -- agreeing with createPatternVariations ----------------------------------------------
    // Both address a variation by its group and its label, so B is B whichever made it. Minting
    // a rival B would leave two patterns claiming the same slot in one family.
    {
        juce::Array<Pattern> p5 = patterns;
        juce::Array<Clip> c5 = clips;
        const auto before = p5.size();
        Scene second;
        makeSceneVariation (source, 'B', 0.5f, p5, c5, second, isContinuous);
        check (p5.size() == before,
               "a pattern variation that already exists is reused, not generated again");
        check (second.clipIds[0] != b.clipIds[0],
               "though the clip that launches it is this scene's own");
    }

    {
        auto savedClips = clips;
        for (auto& clip : savedClips)
        {
            auto saved = clipToVar (clip);
            saved.getDynamicObject()->removeProperty ("variationSourceClipId");
            clipFromVar (saved, clip);
        }
        auto savedPatterns = patterns;
        Scene regenerated;
        makeSceneVariation (source, 'B', .5f, savedPatterns, savedClips, regenerated, isContinuous, &b);
        check (regenerated.clipIds == b.clipIds && savedClips.size() == clips.size(),
               "an identifiable legacy scene variation keeps its launch clip on first regeneration");
    }

    // A scene naming a clip that has since been removed varies what it actually launches now.
    {
        Scene stale = source;
        stale.clipIds.add ("clip-gone");
        juce::Array<Pattern> p6 = patterns; juce::Array<Clip> c6 = clips;
        Scene out;
        makeSceneVariation (stale, 'B', 0.5f, p6, c6, out, isContinuous);
        check (! out.clipIds.contains ("clip-gone") && out.clipIds.size() == 1,
               "a clip the performance no longer has is skipped rather than carried");
    }

    // With no classifier at all, every plug-in parameter is held. Unknown means hold, and
    // holding is always safe.
    {
        juce::Array<Pattern> p7 = patterns; juce::Array<Clip> c7 = clips;
        Scene cautious;
        makeSceneVariation (source, 'B', 0.5f, p7, c7, cautious, {});
        check (cautious.parameters.getReference (0).value == cutoff.value
                 && cautious.parameters.getReference (1).value == wave.value,
               "without a way to tell continuous from stepped, nothing is moved");
        check (cautious.macros.getReference (0).value != macro.value,
               "but a macro is continuous by construction and still moves");
    }

    // Written down and read back.
    {
        Scene restored;
        check (sceneFromVar (sceneToVar (b), restored), "a varied scene serialises");
        check (restored.variationLabel == "B" && restored.variationGroupId == "scene-1"
                 && restored.variationSourceSceneId == "scene-1"
                 && std::abs (restored.variationAmount - 0.5f) < 1.0e-6f,
               "with its family intact");

        auto damaged = sceneToVar (b);
        damaged.getDynamicObject()->setProperty ("variationLabel", "Q");
        Scene odd;
        sceneFromVar (damaged, odd);
        check (odd.variationLabel.isEmpty(),
               "and a label outside A-D reads as a plain scene rather than a family nobody can "
               "find the rest of");
    }
}

void testSongSwapWhilePlaying()
{
    std::cout << "\nedits: a new song swaps without corrupting the old one" << std::endl;

    auto pattern = Pattern::create ("A");
    pattern.lanes.add (makeNoteLane ("l1", "p1", 4, 4, 1, 60));
    juce::Array<Pattern> patterns; patterns.add (pattern);
    juce::Array<Clip> clips; Clip clip; clip.clipId = "c"; clip.patternId = pattern.patternId;
    clip.launchQuantize = Quantize::immediate; clips.add (clip);

    PerformanceEngine engine;
    engine.prepare (sampleRate, blockSize, 1);
    engine.setSong (compileSong (patterns, clips, contextForOnePart()), 1);
    engine.getTransport().setTempo (120.0);
    engine.getTransport().start();
    engine.launchClip (0);

    Capture capture;
    capture.run (engine, 20);
    const auto before = capture.countNoteOns();
    check (before >= 1, "the first song is playing");

    // Edit: same pattern id, different note. The clip keeps running across the swap.
    auto edited = pattern;
    edited.lanes.getReference (0) = makeNoteLane ("l1", "p1", 4, 4, 1, 67);
    juce::Array<Pattern> editedPatterns; editedPatterns.add (edited);
    engine.setSong (compileSong (editedPatterns, clips, contextForOnePart()), 2);

    capture.clear();
    capture.run (engine, 90);
    bool sawNewNote = false;
    for (const auto& e : capture.events)
        sawNewNote = sawNewNote || (e.message.isNoteOn() && e.message.getNoteNumber() == 67);
    check (sawNewNote, "the edit is audible on the next event");
    check (engine.isClipActive (0), "and the clip never stopped");
    check (capture.countNoteOns() == capture.countNoteOffs()
             || capture.countNoteOns() - capture.countNoteOffs() <= 1,
           "with no notes stranded across the swap");
}

void testArpeggiator()
{
    std::cout << "\narpeggiator: a mode over the same clock" << std::endl;

    ArpEngine arp;
    ArpSettings settings;
    settings.enabled = true;
    settings.mode = ArpSettings::Mode::up;
    settings.stepsPerBeat = 4;
    settings.gate = 0.5f;
    arp.setSettings (settings);

    Transport transport;
    transport.setTempo (120.0);
    transport.start();

    juce::MidiBuffer in, out;
    in.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    in.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
    in.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0);

    {
        ArpEngine timed;
        timed.setSettings (settings);
        juce::MidiBuffer late, output;
        late.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), 128);
        auto clock = Transport::BlockTime {};
        clock.playing = true; clock.ppqPerSample = 1.0 / 24000; clock.endPpq = 256 * clock.ppqPerSample;
        timed.process (late, output, clock, 256);
        check (output.isEmpty(), "an arpeggiator key arriving after the grid cannot sound early");
        ArpEngine gated;
        auto shortGate = settings; shortGate.gate = .1f; gated.setSettings (shortGate);
        juce::MidiBuffer hit;
        hit.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), 0);
        clock.endPpq = 1024 * clock.ppqPerSample;
        gated.process (hit, output, clock, 1024);
        bool gateReleased = false;
        for (auto e : output) gateReleased |= e.getMessage().isNoteOff() && std::abs (e.samplePosition - 600) <= 1;
        check (gateReleased, "an arpeggiator gate that ends inside the attack block releases there");
    }
    {
        ArpEngine tracked;
        auto latched = settings; latched.latch = true; tracked.setSettings (latched);
        juce::MidiBuffer notes, output;
        const auto hit = [&] (int n) { notes.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 90), 0); };
        const auto lift = [&] (int n) { notes.addEvent (juce::MidiMessage::noteOff (1, n), 0); };
        hit (60); hit (64); lift (60); hit (67); lift (64); lift (67); hit (72);
        tracked.process (notes, output, {}, 256);
        auto held = tracked.walkSnapshot();
        check (held.count == 1 && held.notes[0] == 72, "a released overlapping latched chord gives way to the next chord");
        notes.clear(); lift (72); tracked.process (notes, output, {}, 256);
        tracked.setSettings (settings); notes.clear(); tracked.process (notes, output, {}, 256);
        check (tracked.walkSnapshot().count == 0, "turning arp latch off releases the parked chord");
        ArpEngine channels; channels.setSettings (settings);
        notes.clear(); hit (60);
        notes.addEvent (juce::MidiMessage::noteOn (2, 60, (juce::uint8) 80), 0); lift (60);
        channels.process (notes, output, {}, 256);
        check (channels.walkSnapshot().count == 1, "one channel releasing a shared pitch leaves the other held");
        notes.clear(); notes.addEvent (juce::MidiMessage::noteOn (2, 65, (juce::uint8) 80), 0);
        notes.addEvent (juce::MidiMessage::allNotesOff (2), 0);
        channels.process (notes, output, {}, 256);
        check (channels.walkSnapshot().count == 0, "MIDI All Notes Off clears the originating channel from the arp pool");
    }

    {
        ArpEngine switched;
        juce::MidiBuffer input, output;
        input.addEvent (juce::MidiMessage::noteOn (5, 70, (juce::uint8) 90), 0);
        switched.process (input, output, {}, 256);
        switched.setSettings (settings);
        input.clear(); input.addEvent (juce::MidiMessage::noteOff (5, 70), 32);
        switched.process (input, output, {}, 256);
        bool released = false;
        for (auto e : output) released |= e.getMessage().isNoteOff() && e.getMessage().getChannel() == 5;
        check (released, "enabling the arp releases notes passed through while it was disabled");
    }
    {
        ArpEngine walk;
        auto order = settings;
        order.mode = ArpSettings::Mode::order; order.octaves = 2; order.octaveOrder = "interleaved";
        walk.setSettings (order);
        juce::MidiBuffer keys, notes;
        keys.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0);
        keys.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 30), 0);
        walk.process (keys, notes, {}, 256);
        const auto predicted = ArpEngine::forecast (order, walk.walkSnapshot());
        check (predicted[0] == 67 && predicted[1] == 79 && predicted[2] == 60 && predicted[3] == 72,
               "interleaved octaves visit keys in the selected as-played order");

        ArpEngine chord;
        auto voices = settings; voices.mode = ArpSettings::Mode::chord; voices.octaves = 4;
        voices.ratchetPattern = {4};
        chord.setSettings (voices);
        keys.clear();
        for (int n = 0; n < 12; ++n)
            keys.addEvent (juce::MidiMessage::noteOn (1, 36+n, (juce::uint8) (40+n)), 0);
        Transport clock; clock.start(); clock.setTempo (120);
        chord.process (keys, notes, clock.advance (6000, sampleRate), 6000);
        std::array<int, 4> quantities {};
        bool strengths = true;
        for (auto e : notes) if (auto msg = e.getMessage(); msg.isNoteOn())
        {
            ++quantities[(size_t) juce::jlimit (0, 3, juce::roundToInt (e.samplePosition / 1500.0))];
            strengths &= msg.getVelocity() == 40 + (msg.getNoteNumber() - 36) % 12;
        }
        check (strengths, "the chord arp preserves each finger's velocity when the lane says as played");
        check (quantities == std::array<int, 4>{48,48,48,48}, "a four-octave chromatic chord voices every note of every ratchet");
    }

    {
        ArpEngine swung;
        auto settingsWithSwing = settings;
        settingsWithSwing.swing = .75f; settingsWithSwing.ratchetPattern = {1, 4, 1};
        swung.setSettings (settingsWithSwing);
        juce::MidiBuffer keys, notes;
        keys.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        keys.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
        Transport clock; clock.setTempo (120); clock.start();
        swung.process (keys, notes, clock.advance (13500, sampleRate), 13500);
        int inTime = 0;
        for (auto e : notes) if (auto m = e.getMessage(); m.isNoteOn() && m.getNoteNumber() == 64 && e.samplePosition < 12000) ++inTime;
        check (inTime == 4, "all four ratchets fit between the swung offbeat and the next downbeat");
    }

    {
        // Play the same short phrase live and in a large offline buffer. The input
        // includes a key lift between ratchets and a chord change on a grid boundary.
        const auto render = [&] (int size)
        {
            ArpEngine player;
            auto cfg = settings; cfg.ratchetPattern = {2, 4, 1}; cfg.swing = .6f;
            player.setSettings (cfg);
            juce::MidiBuffer phrase;
            phrase.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), 0);
            phrase.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 80), 5900);
            phrase.addEvent (juce::MidiMessage::noteOff (1, 60), 8450);
            phrase.addEvent (juce::MidiMessage::noteOff (1, 64), 12000);
            phrase.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 70), 12000);
            using Packet = std::pair<int, int>;
            std::vector<Packet> result;
            Transport clock; clock.start(); clock.setTempo (120);
            for (int sample = 0; sample < 24000; sample += size)
            {
                const int count = juce::jmin (size, 24000 - sample);
                juce::MidiBuffer input, output;
                input.addEvents (phrase, sample, count, -sample);
                player.process (input, output, clock.advance (count, sampleRate), count);
                for (auto e : output) if (auto m = e.getMessage(); m.isNoteOnOrOff())
                    result.emplace_back (sample + e.samplePosition, (m.isNoteOn() ? 1 : -1) * m.getNoteNumber());
            }
            return result;
        };
        const auto small = render (256);
        const auto offline = render (24000);
        check (small.size() == offline.size() && !small.empty()
                 && std::equal (small.begin(), small.end(), offline.begin(), [] (auto a, auto b)
                     { return a.second == b.second && std::abs (a.first - b.first) <= 1; }),
               "live and offline block sizes render the same swung ratchets, chord changes and gates");
    }

    {
        ArpEngine arpAfterSeek;
        auto cfg = settings;
        cfg.ratchetPattern = {4};
        arpAfterSeek.setSettings (cfg);
        Transport timeline;
        timeline.start();
        juce::MidiBuffer keys, output;
        keys.addEvent (juce::MidiMessage::noteOn (1, 65, (juce::uint8) 90), 0);
        arpAfterSeek.process (keys, output, timeline.advance (128, sampleRate), 128);
        timeline.setPosition (8.05);  // between steps, with three hits pending at the old position
        keys.clear();
        arpAfterSeek.process (keys, output, timeline.advance (128, sampleRate), 128);
        check (output.getNumEvents() == 1 && firstMessage (output).isNoteOff(),
               "seeking releases the old arp gate and discards its queued ratchets");
    }

    using Mode = ArpSettings::Mode;
    const std::pair<Mode, std::vector<int>> walks[] {
        { Mode::upDownDouble, {60,64,67,67,64,60} },
        { Mode::converge, {60,67,64,60,67,64} },
        { Mode::diverge, {64,67,60,64,67,60} },
        { Mode::pinky, {60,67,64,67,60,67} },
        { Mode::thumb, {60,64,60,67,60,64} }
    };
    for (const auto& [mode, expected] : walks)
    {
        ArpEngine walk;
        ArpSettings config = settings;
        config.mode = mode;
        walk.setSettings (config);
        Transport clock;
        clock.setTempo (120.0);
        clock.start();
        std::vector<int> emitted;
        for (int b = 0; b < 200 && emitted.size() < expected.size(); ++b)
        {
            juce::MidiBuffer notes;
            walk.process (b == 0 ? in : juce::MidiBuffer(), notes, clock.advance (blockSize, sampleRate), blockSize);
            for (const auto event : notes)
                if (event.getMessage().isNoteOn()) emitted.push_back (event.getMessage().getNoteNumber());
        }
        check (emitted == expected, std::string (ArpSettings::modeName (mode)) + " plays its chord walk");
        const auto forecast = ArpEngine::forecast (config, walk.walkSnapshot());
        std::vector<int> continued;
        for (int b = 0; b < 220 && continued.size() < expected.size(); ++b)
        {
            juce::MidiBuffer more;
            walk.process ({}, more, clock.advance (blockSize, sampleRate), blockSize);
            for (const auto event : more)
                if (event.getMessage().isNoteOn()) continued.push_back (event.getMessage().getNoteNumber());
        }
        check (continued.size() == expected.size() && std::equal (continued.begin(), continued.end(), forecast.begin()),
               std::string (ArpSettings::modeName (mode)) + " screen contour follows the next live notes without advancing them");

        check (ArpSettings::modeFromName (ArpSettings::modeName (mode)) == mode,
               "the walk can be reopened by name");
    }

    {
        ArpSettings placed=settings;
        placed.mode=Mode::pattern;
        placed.notePattern={117, 5};
        placed.rootNote=65;
        placed.noteFollow="key";
        placed.kindPattern={1,0};
        placed.accent=22;
        placed.resetBars=2;
        ArpSettings restored;
        arpFromVar(arpToVar(placed),restored);
        check(restored.notePattern==placed.notePattern && restored.accent==22 && restored.resetBars==2,
              "full-range notes, accent and bar reset reopen from the rack");
        const auto firstNotes=[&](const ArpSettings& values)
        {
            ArpEngine player; player.setSettings(values);
            Transport time;time.setTempo(120);time.start();
            std::vector<int> pitches;
            for(int b=0;b<120 && pitches.size()<4;++b)
            {
                juce::MidiBuffer output;
                player.process(b==0?in:juce::MidiBuffer(),output,time.advance(blockSize,sampleRate),blockSize);
                for(const auto event:output)
                    if(event.getMessage().isNoteOn())
                    {
                        pitches.push_back(event.getMessage().getNoteNumber());
                        pitches.push_back(event.getMessage().getVelocity());
                    }
            }
            return pitches;
        };
        check(firstNotes(restored)==std::vector<int>{112,122,0,100},
              "a held key transposes the full-range roll and accents only the marked step");
        restored.noteFollow="off";
        check(firstNotes(restored)==std::vector<int>{117,122,5,100},"Follow Off preserves absolute pitches");
        restored.noteFollow="chord";
        check(firstNotes(restored)==std::vector<int>{112,122,0,100},"Follow Chord picks pitches in the held chord");
        ArpSettings walk=settings;
        walk.velocityPattern={0,100,100};
        check(firstNotes(walk)==std::vector<int>{60,100,64,100},"a rest advances the lane without consuming a note of the walk");
        walk.velocityPattern.clear();
        walk.kindPattern = {0, 3, 0};
        check (firstNotes (walk) == std::vector<int>{60, 100, 64, 100},
               "a typed tie continues the note without consuming another walk pitch");
    }

    std::vector<int> played;
    for (int b = 0; b < 93; ++b)   // one beat, less a block
    {
        const auto block = transport.advance (blockSize, sampleRate);
        arp.process (b == 0 ? in : juce::MidiBuffer(), out, block, blockSize);
        for (const auto metadata : out)
            if (metadata.getMessage().isNoteOn())
                played.push_back (metadata.getMessage().getNoteNumber());
    }

    check (played.size() == 4, "one beat of sixteenths is four arp steps");
    check (played.size() >= 3 && played[0] == 60 && played[1] == 64 && played[2] == 67,
           "up mode walks the held chord upward");
    check (played.size() >= 4 && played[3] == 60, "and wraps to the bottom");
    {
        // What a screen reads: the notes sounding, and every note started since it last looked,
        // so a step shorter than a redraw still shows once.
        const auto seen = arp.takeNotes();
        const auto has = [&seen] (int n) { return ((seen[(size_t) (n >> 6)] >> (n & 63)) & 1) != 0; };
        check (has (60) && has (64) && has (67) && ! has (62),
               "takeNotes has every note the arp played since it was last asked, and nothing else");
        const auto again = arp.takeNotes();
        const auto live = (again[0] | again[1]) != 0;
        int sounding = 0;
        for (int n = 0; n < 128; ++n)
            sounding += (int) ((again[(size_t) (n >> 6)] >> (n & 63)) & 1);
        check (sounding <= 1 && (live || sounding == 0),
               "asked again at once, only the note still sounding (if any) is left");
    }

    // Down mode over two octaves. A fresh chord restarts the walk (the grid keeps running),
    // so the first note of the new chord is the mode's first note.
    juce::MidiBuffer lift;
    lift.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
    lift.addEvent (juce::MidiMessage::noteOff (1, 64), 0);
    lift.addEvent (juce::MidiMessage::noteOff (1, 67), 0);
    const auto lifted = transport.advance (blockSize, sampleRate);
    arp.process (lift, out, lifted, blockSize);

    settings.mode = ArpSettings::Mode::down;
    settings.octaves = 2;
    arp.setSettings (settings);
    played.clear();
    for (int b = 0; b < 93; ++b)
    {
        const auto block = transport.advance (blockSize, sampleRate);
        arp.process (b == 0 ? in : juce::MidiBuffer(), out, block, blockSize);
        for (const auto metadata : out)
            if (metadata.getMessage().isNoteOn())
                played.push_back (metadata.getMessage().getNoteNumber());
    }
    check (! played.empty() && played[0] == 79,
           "down mode over two octaves starts at the top of the upper octave");

    // Releasing the keys ends the arp and strands nothing.
    juce::MidiBuffer release;
    release.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
    release.addEvent (juce::MidiMessage::noteOff (1, 64), 0);
    release.addEvent (juce::MidiMessage::noteOff (1, 67), 0);
    int ons = 0;
    for (int b = 0; b < 40; ++b)
    {
        const auto block = transport.advance (blockSize, sampleRate);
        arp.process (b == 0 ? release : juce::MidiBuffer(), out, block, blockSize);
        for (const auto metadata : out)
            ons += metadata.getMessage().isNoteOn() ? 1 : 0;
    }
    check (ons == 0, "releasing the chord stops the arp");

    juce::MidiBuffer leftovers;
    arp.allNotesOff (leftovers, 0);
    check (leftovers.isEmpty(), "and left nothing sounding behind it");

    // Latch keeps the chord after the keys are up.
    settings.mode = ArpSettings::Mode::up;
    settings.octaves = 1;
    settings.latch = true;
    arp.setSettings (settings);

    juce::MidiBuffer chord;
    chord.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100), 0);
    chord.addEvent (juce::MidiMessage::noteOff (1, 48), 10);
    ons = 0;
    for (int b = 0; b < 100; ++b)
    {
        const auto block = transport.advance (blockSize, sampleRate);
        arp.process (b == 0 ? chord : juce::MidiBuffer(), out, block, blockSize);
        for (const auto metadata : out)
            ons += metadata.getMessage().isNoteOn() ? 1 : 0;
    }
    check (ons >= 3, "latched, the arp keeps running after the key comes up");

    // --- the drawable pattern: rests, long patterns, and the playhead -----------------------
    // Velocity 0 is a rest — the grid advances, nothing sounds — and the pattern may now be
    // up to 32 steps, both of which the step-grid UI depends on.
    {
        ArpEngine drawn;
        ArpSettings drawnSettings;
        drawnSettings.enabled = true;
        drawnSettings.mode = ArpSettings::Mode::up;
        drawnSettings.stepsPerBeat = 4;
        drawnSettings.gate = 0.5f;
        drawnSettings.velocityPattern = { 100, 0, 90, 0 };   // sound, rest, sound, rest
        drawn.setSettings (drawnSettings);
        check (drawn.patternStep() == -1, "idle, the playhead reports nowhere");

        Transport clock;
        clock.setTempo (120.0);
        clock.start();

        juce::MidiBuffer hold, stepped;
        hold.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);

        std::vector<int> velocitiesHeard;
        for (int b = 0; b < 186; ++b)   // two beats = eight sixteenth steps
        {
            const auto block = clock.advance (blockSize, sampleRate);
            drawn.process (b == 0 ? hold : juce::MidiBuffer(), stepped, block, blockSize);
            for (const auto metadata : stepped)
                if (metadata.getMessage().isNoteOn())
                    velocitiesHeard.push_back (metadata.getMessage().getVelocity());
        }
        check (velocitiesHeard.size() == 4,
               "eight steps of a sound-rest pattern sound exactly four times");
        check (velocitiesHeard.size() >= 2
                 && velocitiesHeard[0] == 100 && velocitiesHeard[1] == 90,
               "each sounding step carries its own drawn velocity");
        check (drawn.patternStep() >= 0 && drawn.patternStep() < 4,
               "the playhead reports a live pattern position while held");

        juce::MidiBuffer flush;
        drawn.allNotesOff (flush, 0);
        check (drawn.patternStep() == -1, "and reports nowhere again once silenced");
        drawn.takeNotes();
        const auto after = drawn.takeNotes();
        check (after[0] == 0 && after[1] == 0, "and nothing sounds after all notes off");
    }

    {
        // Twelve distinct velocities, all used: the old eight-step cap is really gone.
        ArpEngine wide;
        ArpSettings wideSettings;
        wideSettings.enabled = true;
        wideSettings.stepsPerBeat = 4;
        wideSettings.velocityPattern.clear();
        for (int i = 0; i < 12; ++i)
            wideSettings.velocityPattern.add (40 + i);
        wide.setSettings (wideSettings);

        Transport clock;
        clock.setTempo (120.0);
        clock.start();

        juce::MidiBuffer hold, stepped;
        hold.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);

        std::vector<int> velocitiesHeard;
        for (int b = 0; b < 279; ++b)   // three beats = twelve sixteenth steps
        {
            const auto block = clock.advance (blockSize, sampleRate);
            wide.process (b == 0 ? hold : juce::MidiBuffer(), stepped, block, blockSize);
            for (const auto metadata : stepped)
                if (metadata.getMessage().isNoteOn())
                    velocitiesHeard.push_back (metadata.getMessage().getVelocity());
        }
        check (velocitiesHeard.size() == 12, "a twelve-step pattern cycles all twelve steps");
        bool allDistinct = velocitiesHeard.size() == 12;
        for (size_t i = 0; allDistinct && i < velocitiesHeard.size(); ++i)
            allDistinct = velocitiesHeard[i] == 40 + (int) i;
        check (allDistinct, "in order, one velocity per step, none truncated at eight");
    }

    {
        // --- pattern mode: the DRAWN melody ---------------------------------------------
        // Each step names which note of the held pool plays (0 = lowest, octave-extended),
        // -1 rests, and a degree past the pool clamps to the top instead of wrapping into
        // a different note than the one drawn.
        ArpEngine melodic;
        ArpSettings drawnSettings;
        drawnSettings.enabled = true;
        drawnSettings.mode = ArpSettings::Mode::pattern;
        drawnSettings.stepsPerBeat = 4;
        drawnSettings.gate = 0.5f;
        drawnSettings.octaves = 2;
        drawnSettings.degreePattern = { 0, 2, 1, -1, 3, 9 };   // C E4? -> see asserts below
        melodic.setSettings (drawnSettings);

        Transport clock;
        clock.setTempo (120.0);
        clock.start();

        juce::MidiBuffer hold, stepped;
        hold.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        hold.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
        hold.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0);

        std::vector<int> played;
        for (int b = 0; b < 140; ++b)   // six sixteenth steps and change
        {
            const auto block = clock.advance (blockSize, sampleRate);
            melodic.process (b == 0 ? hold : juce::MidiBuffer(), stepped, block, blockSize);
            for (const auto metadata : stepped)
                if (metadata.getMessage().isNoteOn())
                    played.push_back (metadata.getMessage().getNoteNumber());
        }

        // Pool over two octaves: 60 64 67 72 76 79. Drawn: 0->60, 2->67, 1->64, rest,
        // 3->72 (the octave row), 9 clamps to the pool top 79.
        check (played.size() == 5, "six drawn steps with one rest sound five notes");
        check (played.size() >= 3 && played[0] == 60 && played[1] == 67 && played[2] == 64,
               "the drawn degrees play the drawn notes, not a walk");
        check (played.size() >= 4 && played[3] == 72,
               "a degree above the held count reaches the octave extension");
        check (played.size() >= 5 && played[4] == 79,
               "a degree past the whole pool clamps to the top");
        check (melodic.patternStep() >= 0 && melodic.patternStep() < 6,
               "the playhead reports the drawn grid's position");
    }

    {
        // --- semitone rows: the FREE drawing --------------------------------------------
        // Rows are offsets around the ground note (the lowest held key, row 12 = ground),
        // so one finger transposes the whole riff chromatically — and the riff may hold
        // notes the chord does not, which the degree grid cannot.
        ArpEngine free;
        ArpSettings freeSettings;
        freeSettings.enabled = true;
        freeSettings.mode = ArpSettings::Mode::pattern;
        freeSettings.patternSemitones = true;
        freeSettings.stepsPerBeat = 4;
        freeSettings.gate = 0.5f;
        freeSettings.degreePattern = { 12, 19, 24, -1, 10 };   // ground, +7, +12, rest, -2
        free.setSettings (freeSettings);

        auto runHolding = [&] (int ground)
        {
            Transport clock;
            clock.setTempo (120.0);
            clock.start();
            juce::MidiBuffer hold, stepped;
            hold.addEvent (juce::MidiMessage::noteOn (1, ground, (juce::uint8) 100), 0);
            std::vector<int> played;
            for (int b = 0; b < 116; ++b)   // five sixteenth steps
            {
                const auto block = clock.advance (blockSize, sampleRate);
                free.process (b == 0 ? hold : juce::MidiBuffer(), stepped, block, blockSize);
                for (const auto metadata : stepped)
                    if (metadata.getMessage().isNoteOn())
                        played.push_back (metadata.getMessage().getNoteNumber());
            }
            juce::MidiBuffer lift, flush;
            lift.addEvent (juce::MidiMessage::noteOff (1, ground), 0);
            free.process (lift, flush, clock.advance (blockSize, sampleRate), blockSize);
            return played;
        };

        const auto fromC = runHolding (60);
        check (fromC.size() == 4, "five drawn steps with one rest sound four notes");
        check (fromC.size() >= 4 && fromC[0] == 60 && fromC[1] == 67 && fromC[2] == 72
                 && fromC[3] == 58,
               "rows play as offsets: ground, a fifth up, an octave up, a tone below");

        const auto fromF = runHolding (65);
        check (fromF.size() >= 3 && fromF[0] == 65 && fromF[1] == 72 && fromF[2] == 77,
               "and the same drawing transposes with the finger — that is the point");
    }

    // --- the step lane: repeats, octave jumps, chance, ties and the feel --------------------
    {
        struct Hit { int block; int sample; bool on; int note; };
        // Holds `keys` for `blocks` blocks (one beat is ~93), then lets go and drains.
        auto runLane = [] (const ArpSettings& s, std::initializer_list<int> keys, int blocks)
        {
            ArpEngine lane;
            lane.setSettings (s);
            Transport clock;
            clock.setTempo (120.0);
            clock.start();
            std::vector<Hit> hits;
            juce::MidiBuffer hold, lift;
            for (const auto key : keys)
            {
                hold.addEvent (juce::MidiMessage::noteOn (1, key, (juce::uint8) 100), 0);
                lift.addEvent (juce::MidiMessage::noteOff (1, key), 0);
            }
            for (int b = 0; b < blocks + 40; ++b)
            {
                juce::MidiBuffer out;
                lane.process (b == 0 ? hold : b == blocks ? lift : juce::MidiBuffer(), out,
                              clock.advance (blockSize, sampleRate), blockSize);
                for (const auto metadata : out)
                    if (metadata.getMessage().isNoteOnOrOff())
                        hits.push_back ({ b, metadata.samplePosition, metadata.getMessage().isNoteOn(),
                                          metadata.getMessage().getNoteNumber() });
            }
            juce::MidiBuffer rest;
            lane.allNotesOff (rest, 0);
            for (const auto metadata : rest)
                hits.push_back ({ blocks + 40, 0, false, metadata.getMessage().getNoteNumber() });
            return hits;
        };
        auto ons = [] (const std::vector<Hit>& hits)
        {
            std::vector<int> notes;
            for (const auto& h : hits)
                if (h.on) notes.push_back (h.note);
            return notes;
        };
        auto balanced = [] (const std::vector<Hit>& hits)
        {
            std::map<int, int> sounding;
            for (const auto& h : hits)
                sounding[h.note] += h.on ? 1 : -1;
            for (const auto& [note, count] : sounding)
                if (count != 0)
                    return false;
            return true;
        };

        ArpSettings s;
        s.enabled = true;
        s.mode = ArpSettings::Mode::up;
        s.stepsPerBeat = 4;
        s.gate = 0.5f;

        s.ratchetPattern = { 2, 1, 1, 4 };
        auto hits = runLane (s, { 60 }, 92);
        check (ons (hits).size() == 2 + 1 + 1 + 4, "repeats: a step plays its hits inside its own time");
        check (balanced (hits), "and every repeat ends");
        s.ratchetPattern.clear();

        s.octavePattern = { 0, 1, 0, -1 };
        check (ons (runLane (s, { 60 }, 92)) == std::vector<int> ({ 60, 72, 60, 48 }),
               "octave jumps move a step up or down by whole octaves");
        s.octavePattern.clear();

        s.chancePattern = { 0 };
        check (ons (runLane (s, { 60, 64 }, 92)).empty(), "a step with no chance never plays");
        s.chancePattern = { 100, 0 };
        check (ons (runLane (s, { 60, 64 }, 92)).size() == 2,
               "and the lane keeps counting through the skipped ones");
        s.chancePattern.clear();

        s.tiePattern = { 1, 0 };
        hits = runLane (s, { 60, 64 }, 50);
        int firstOff = -1, secondOn = -1;
        for (int i = 0; i < (int) hits.size(); ++i)
        {
            if (! hits[(size_t) i].on && hits[(size_t) i].note == 60 && firstOff < 0) firstOff = i;
            if (hits[(size_t) i].on && hits[(size_t) i].note == 64 && secondOn < 0) secondOn = i;
        }
        check (firstOff > secondOn && secondOn >= 0,
               "a tied step is still sounding when the next one starts: legato");
        check (balanced (hits), "and it ends after all");
        s.tiePattern.clear();

        s.feel = "triplet";
        check (ons (runLane (s, { 60 }, 92)).size() == 6, "triplet sixteenths are six to the beat");
        s.feel = "dotted";
        const auto dotted = ons (runLane (s, { 60 }, 185));   // two beats
        check (dotted.size() == 6, "dotted sixteenths fall every 3/8 beat: six in two beats");

        ArpSettings saved = s;
        saved.ratchetPattern = { 1, 3 };
        saved.tiePattern = { 0, 1 };
        saved.octavePattern = { -2, 2 };
        saved.chancePattern = { 100, 40 };
        ArpSettings restored;
        arpFromVar (arpToVar (saved), restored);
        check (restored.ratchetPattern == saved.ratchetPattern && restored.tiePattern == saved.tiePattern
                 && restored.octavePattern == saved.octavePattern
                 && restored.chancePattern == saved.chancePattern && restored.feel == "dotted",
               "the lane's rows and the feel survive the trip");
    }
}

// The MIDI insert chain: the event chain stops being welded to the part. What must hold is
// that ORDER is now a decision (chord into arp and arp into chord differ, and both are
// reachable), that a bypassed module is inert, that several of a kind work, and — the one
// that bites — that changing the chain under a held chord strands nothing.
void testMidiInsertRack()
{
    std::cout << "\nMIDI inserts: a chain, not a welded order" << std::endl;

    auto slot = [] (const juce::String& type)
    {
        return MidiSlot::create (type, "slot-" + type);
    };

    auto notesFrom = [] (MidiInsertRack& rack, int key)
    {
        Transport clock;
        clock.setTempo (120.0);
        juce::MidiBuffer press, out;
        press.addEvent (juce::MidiMessage::noteOn (1, key, (juce::uint8) 100), 0);
        rack.process (press, out, clock.advance (blockSize, sampleRate), blockSize);
        std::vector<int> notes;
        for (const auto metadata : out)
            if (metadata.getMessage().isNoteOn())
                notes.push_back (metadata.getMessage().getNoteNumber());
        std::sort (notes.begin(), notes.end());
        return notes;
    };

    {
        // Order is the whole point. Transpose +12 then chord builds the triad ON the
        // transposed note; chord then transpose moves the whole triad. Same two modules,
        // deliberately different results — the welded chain could only ever do one.
        auto transpose = slot ("transpose");
        transpose.fx.transpose = 12;
        auto chord = slot ("chord");
        chord.fx.chord = MidiFxSettings::ChordType::triad;

        MidiInsertRack up;
        up.prepare (blockSize);
        up.setSlots ({ transpose, chord });
        check (notesFrom (up, 60) == std::vector<int> { 72, 76, 79 },
               "transpose then chord: the triad is built on the transposed note");

        MidiInsertRack down;
        down.prepare (blockSize);
        down.setSlots ({ chord, transpose });
        check (notesFrom (down, 60) == std::vector<int> { 72, 76, 79 },
               "chord then transpose: the whole triad moves — same notes here by symmetry");

        // Where the order genuinely diverges: a scale fold after a chord repairs the chord,
        // before it only repairs the key.
        auto scale = slot ("scale");
        scale.fx.constrainToScale = true;
        scale.fx.scaleType = "major";
        scale.fx.scaleRoot = 0;
        auto minorish = slot ("chord");
        minorish.fx.chord = MidiFxSettings::ChordType::triadFirstInversion;

        MidiInsertRack foldAfter;
        foldAfter.prepare (blockSize);
        foldAfter.setSlots ({ minorish, scale });
        const auto after = notesFrom (foldAfter, 60);
        MidiInsertRack foldBefore;
        foldBefore.prepare (blockSize);
        foldBefore.setSlots ({ scale, minorish });
        const auto before = notesFrom (foldBefore, 60);
        check (after != before,
               "a scale fold before or after a chord is audibly not the same chain");
    }

    {
        // The Key module: transpose and scale in one, snapping or dropping what falls outside.
        check (slot ("transpose").type == "key" && slot ("scale").type == "key",
               "Transpose and Scale are the Key module now, by their old names too");
        auto key = slot ("key");
        key.fx.transpose = 2;
        key.fx.constrainToScale = true;
        key.fx.scaleType = "major";
        key.fx.scaleRoot = 0;
        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ key });
        check (notesFrom (rack, 60) == std::vector<int> { 62 } && notesFrom (rack, 62) == std::vector<int> { 64 },
               "a Key module transposes and folds in one place");
        check (notesFrom (rack, 61) == std::vector<int> { 64 }, "snap: C# up a tone is D#, which snaps up to E");

        key.fx.scaleFold = "drop";
        rack.setSlots ({ key });
        check (notesFrom (rack, 61).empty(), "drop: a note that lands outside the scale is not played");
        check (notesFrom (rack, 60) == std::vector<int> { 62 }, "and the ones inside still are");

        // The song key reaches the modules that follow it, and only those.
        auto follows = slot ("key");
        follows.fx.constrainToScale = true;
        follows.fx.scaleType = "major";
        follows.fx.followSongKey = true;
        auto own = MidiSlot::create ("key", "slot-key-own");
        own.fx.followSongKey = false;
        own.fx.scaleType = "dorian";
        const auto resolved = withSongKey ({ follows, own }, "minor", 9);
        check (resolved[0].fx.scaleType == "minor" && resolved[0].fx.scaleRoot == 9
                 && resolved[1].fx.scaleType == "dorian",
               "following modules take the song key; one with its own key keeps it");
        check (MidiSlot::create ("chord", "x").fx.followSongKey, "a module added now follows the song key");

        auto melodic = MidiSlot::create ("sequencer", "lead");
        check (melodic.arp.mode == ArpSettings::Mode::pattern && !melodic.arp.enabled
               && !melodic.arp.notePattern.isEmpty(), "a new sequencer has editable pitches and starts bypass-transparent");
        auto drawn = MidiSlot::create ("arp", "older-drawing");
        drawn.arp.mode = ArpSettings::Mode::pattern;
        drawn.arp.degreePattern = {0, -1, 2};
        auto saved = midiSlotToVar (drawn);
        MidiSlot reopened;
        midiSlotFromVar (saved, reopened);
        check (reopened.type == "arp", "a newly authored NOTES arp stays an arp");
        saved.getDynamicObject()->removeProperty ("moduleVersion");
        midiSlotFromVar (saved, reopened);
        check (reopened.type == "sequencer" && reopened.slotId == drawn.slotId
               && reopened.arp.degreePattern == drawn.arp.degreePattern,
               "an old Drawn arp opens as a sequencer with the same notes, rests and identity");

        MidiSlot old;
        auto* stored = new juce::DynamicObject();
        stored->setProperty ("slotId", "s1");
        stored->setProperty ("type", "scale");
        midiSlotFromVar (juce::var (stored), old);
        check (old.type == "key" && ! old.fx.followSongKey,
               "a saved Scale module loads as Key, keeping its own scale until told otherwise");
    }

    {
        // Several of a kind: two transposes stack, which the one-of-each chain could not do.
        auto octave = slot ("transpose");
        octave.fx.transpose = 12;
        auto fifth = MidiSlot::create ("transpose", "slot-transpose-2");
        fifth.fx.transpose = 7;

        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ octave, fifth });
        check (notesFrom (rack, 60) == std::vector<int> { 79 }, "two transposes stack");

        // Bypass is inert, not removed: the module keeps its place and its settings.
        fifth.bypassed = true;
        rack.setSlots ({ octave, fifth });
        check (notesFrom (rack, 60) == std::vector<int> { 72 },
               "a bypassed module passes its input through untouched");
    }

    {
        // The one that bites: retype a slot while a chord is sounding. The module holding
        // those notes is about to be destroyed, so the chain owes their releases — and pays
        // them on the next block rather than leaving a stuck chord behind.
        auto chord = slot ("chord");
        chord.fx.chord = MidiFxSettings::ChordType::triad;

        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ chord });

        Transport clock;
        clock.setTempo (120.0);
        juce::MidiBuffer press, sounding;
        press.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        rack.process (press, sounding, clock.advance (blockSize, sampleRate), blockSize);
        int ons = 0;
        for (const auto metadata : sounding) ons += metadata.getMessage().isNoteOn() ? 1 : 0;
        check (ons == 3, "the chord is sounding three notes");

        // Swap the chorder out for a transpose — the held triad has nowhere to be released
        // from any more.
        rack.setSlots ({ slot ("transpose") });
        juce::MidiBuffer nothing, afterSwap;
        rack.process (nothing, afterSwap, clock.advance (blockSize, sampleRate), blockSize);
        std::vector<int> released;
        for (const auto metadata : afterSwap)
            if (metadata.getMessage().isNoteOff())
                released.push_back (metadata.getMessage().getNoteNumber());
        std::sort (released.begin(), released.end());
        check (released == std::vector<int> { 60, 64, 67 },
               "every note the retired module was holding is released by the new chain");
    }

    {
        // Changing a live transform back to its transparent setting must still route the release
        // through the module: it remembers the pitch it actually emitted before the edit.
        auto transpose = slot ("transpose");
        transpose.fx.transpose = 12;
        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ transpose });

        Transport clock;
        juce::MidiBuffer press, output;
        press.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        rack.process (press, output, clock.advance (blockSize, sampleRate), blockSize);

        transpose.fx.transpose = 0;
        rack.setSlots ({ transpose });
        juce::MidiBuffer release;
        release.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        rack.process (release, output, clock.advance (blockSize, sampleRate), blockSize);

        bool releasedTransposedPitch = false;
        for (const auto metadata : output)
            releasedTransposedPitch = releasedTransposedPitch
                || (metadata.getMessage().isNoteOff()
                    && metadata.getMessage().getNoteNumber() == 72);
        check (releasedTransposedPitch,
               "a transform made transparent mid-note still releases its previously emitted pitch");
    }

    {
        // An empty chain is a wire, and panic reaches every module.
        MidiInsertRack rack;
        rack.prepare (blockSize);
        check (notesFrom (rack, 60) == std::vector<int> { 60 }, "an empty chain passes notes through");

        auto chord = slot ("chord");
        chord.fx.chord = MidiFxSettings::ChordType::seventh;
        rack.setSlots ({ chord });
        (void) notesFrom (rack, 48);
        juce::MidiBuffer panic;
        rack.allNotesOff (panic, 0);
        int offs = 0;
        for (const auto metadata : panic) offs += metadata.getMessage().isNoteOff() ? 1 : 0;
        check (offs == 4, "panic releases every voice the chain is holding");
    }

    {
        // Migration is the promise that nothing changes for anybody: a pre-chain part's two
        // settings blocks become two slots, in the order the welded code ran them.
        MidiFxSettings legacyFx;
        legacyFx.transpose = 5;
        legacyFx.scaleType = "dorian";
        ArpSettings legacyArp;
        legacyArp.enabled = true;
        legacyArp.mode = ArpSettings::Mode::down;

        const auto chain = migrateLegacyEventChain (legacyFx, legacyArp);
        check (chain.size() == 2 && chain[0].type == "fx" && chain[1].type == "arp",
               "a migrated part is note shaping first, then the arpeggiator");
        check (chain[0].fx.transpose == 5 && chain[1].arp.mode == ArpSettings::Mode::down,
               "carrying the settings it always had");
        check (chain[1].fx.scaleType == "dorian",
               "and the arp keeps the scale it used to read from the shared block");
    }
}

void testMidiFxChain()
{
    std::cout << "\nMIDI FX: a defined chain, in a defined order" << std::endl;

    MidiFxChain chain;
    MidiFxSettings settings;
    settings.transpose = 12;
    chain.setSettings (settings);

    juce::MidiBuffer in, out;
    in.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    chain.process (in, out);
    check (out.getNumEvents() == 1 && firstMessage (out).getNoteNumber() == 72,
           "transpose moves the note");

    // The invariant: the note-off follows what was SENT, even after the rules change.
    settings.transpose = 0;
    chain.setSettings (settings);
    juce::MidiBuffer release;
    release.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
    chain.process (release, out);
    check (out.getNumEvents() == 1 && firstMessage (out).getNoteNumber() == 72
             && firstMessage (out).isNoteOff(),
           "and the release still finds the note that is actually sounding");

    {
        MidiFxChain smartTranspose;
        MidiFxSettings smart;
        smart.transpose = 2;
        smart.transposeMode = "diatonic";
        smart.scaleRoot = 0;
        smart.scaleType = "major";
        smartTranspose.setSettings (smart);

        juce::MidiBuffer phrase, shifted;
        phrase.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        phrase.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100), 1);
        phrase.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 2);
        smartTranspose.process (phrase, shifted);
        std::vector<int> notes;
        for (const auto metadata : shifted)
            if (metadata.getMessage().isNoteOn())
                notes.push_back (metadata.getMessage().getNoteNumber());
        check (notes == std::vector<int> ({ 64, 65, 67 }),
               "smart transpose moves C, D, E up two C-major degrees to E, F, G");

        smart.transpose = -2;
        smartTranspose.setSettings (smart);
        phrase.clear();
        phrase.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        phrase.addEvent (juce::MidiMessage::noteOff (1, 62), 1);
        phrase.addEvent (juce::MidiMessage::noteOff (1, 64), 2);
        smartTranspose.process (phrase, shifted);
        notes.clear();
        for (const auto metadata : shifted)
            if (metadata.getMessage().isNoteOff())
                notes.push_back (metadata.getMessage().getNoteNumber());
        check (notes == std::vector<int> ({ 64, 65, 67 }),
               "smart-transposed releases follow the notes already sounding after an edit");

        smart.transposeMode = "chromatic";
        smart.transpose = 2;
        smartTranspose.setSettings (smart);
        phrase.clear();
        phrase.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        smartTranspose.process (phrase, shifted);
        check (shifted.getNumEvents() == 1 && firstMessage (shifted).getNoteNumber() == 62,
               "chromatic transpose retains the original semitone behaviour");
    }

    // Scale constraint moves notes to the nearest member.
    settings.constrainToScale = true;
    settings.scaleType = "major";
    settings.scaleRoot = 0;
    chain.setSettings (settings);
    in.clear();
    in.addEvent (juce::MidiMessage::noteOn (1, 61, (juce::uint8) 100), 0);   // C#
    chain.process (in, out);
    check (out.getNumEvents() == 1 && firstMessage (out).getNoteNumber() == 62,
           "C sharp folds into the nearest note of C major");

    // Chord generation stacks voices, and all of them are released together.
    settings.constrainToScale = false;
    settings.chord = MidiFxSettings::ChordType::triad;
    chain.setSettings (settings);
    in.clear();
    in.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    chain.process (in, out);
    int ons = 0;
    for (const auto metadata : out)
        ons += metadata.getMessage().isNoteOn() ? 1 : 0;
    check (ons == 3, "a triad plays three notes from one key");

    release.clear();
    release.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
    chain.process (release, out);
    int offs = 0;
    for (const auto metadata : out)
        offs += metadata.getMessage().isNoteOff() ? 1 : 0;
    check (offs == 3, "and one key release takes all three with it");

    // Velocity: scale then fixed.
    settings.chord = MidiFxSettings::ChordType::off;
    settings.velocityScale = 0.5f;
    chain.setSettings (settings);
    in.clear();
    in.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100), 0);
    chain.process (in, out);
    check (firstMessage (out).getVelocity() == 50, "velocity scaling applies");

    settings.velocityFixed = 90;
    chain.setSettings (settings);
    in.clear();
    in.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 20), 0);
    chain.process (in, out);
    check (firstMessage (out).getVelocity() == 90, "a fixed velocity overrides the scale");

    {
        MidiFxChain response;
        MidiFxSettings shaped;
        check (response.isTransparent(),
               "a fresh velocity/expression designer preserves the legacy stream exactly");

        shaped.velocityInputMin = 20;
        shaped.velocityInputMax = 100;
        shaped.velocityOutputMin = 30;
        shaped.velocityOutputMax = 110;
        shaped.velocityCurve = MidiFxSettings::ResponseCurve::hard;
        response.setSettings (shaped);
        juce::MidiBuffer press, result;
        press.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 60), 0);
        response.process (press, result);
        check ((int) firstMessage (result).getVelocity() == 50,
               "device range, instrument range and a hard curve shape note velocity together");

        shaped.velocityCurve = MidiFxSettings::ResponseCurve::custom;
        shaped.velocityInputMin = 1;
        shaped.velocityInputMax = 127;
        shaped.velocityOutputMin = 1;
        shaped.velocityOutputMax = 127;
        shaped.velocityCurveValues = { 0, 0, 0, 0, 127, 127, 127, 127, 127 };
        response.setSettings (shaped);
        press.clear();
        press.addEvent (juce::MidiMessage::noteOn (1, 61, (juce::uint8) 64), 0);
        response.process (press, result);
        check ((int) firstMessage (result).getVelocity() == 127,
               "a custom nine-point response curve is used on the real-time note path");

        shaped.expressionEnabled = true;
        shaped.expressionSource = "cc";
        shaped.expressionCc = 11;
        shaped.expressionCurve = MidiFxSettings::ResponseCurve::linear;
        shaped.expressionInputMin = 20;
        shaped.expressionInputMax = 100;
        shaped.expressionOutputMin = 0;
        shaped.expressionOutputMax = 127;
        response.setSettings (shaped);
        juce::MidiBuffer expression;
        expression.addEvent (juce::MidiMessage::controllerEvent (3, 11, 60), 4);
        expression.addEvent (juce::MidiMessage::controllerEvent (3, 1, 60), 5);
        response.process (expression, result);
        std::vector<int> values;
        for (const auto metadata : result)
            if (metadata.getMessage().isController())
                values.push_back (metadata.getMessage().getControllerValue());
        check (values == std::vector<int> ({ 64, 60 }),
               "the selected expression message is normalized and unrelated controllers pass through");

        shaped.expressionSource = "poly aftertouch";
        shaped.expressionCurve = MidiFxSettings::ResponseCurve::hard;
        shaped.expressionInputMin = 0;
        shaped.expressionInputMax = 127;
        response.setSettings (shaped);
        expression.clear();
        expression.addEvent (juce::MidiMessage::aftertouchChange (2, 72, 64), 0);
        response.process (expression, result);
        check (firstMessage (result).isAftertouch()
                 && firstMessage (result).getNoteNumber() == 72
                 && firstMessage (result).getAfterTouchValue() == 32,
               "poly-aftertouch keeps its note identity while its pressure is curved");
    }

    {
        // --- the chorder's diatonic half: one finger, the chord OF that degree ----------
        MidiFxChain diatonicChain;
        MidiFxSettings diatonicSettings;
        diatonicSettings.scaleType = "major";
        diatonicSettings.scaleRoot = 0;
        diatonicSettings.chord = MidiFxSettings::ChordType::diatonic;
        diatonicChain.setSettings (diatonicSettings);

        auto notesFor = [] (MidiFxChain& fx, int key)
        {
            juce::MidiBuffer press, result;
            press.addEvent (juce::MidiMessage::noteOn (1, key, (juce::uint8) 100), 0);
            fx.process (press, result);
            std::vector<int> notes;
            for (const auto metadata : result)
                if (metadata.getMessage().isNoteOn())
                    notes.push_back (metadata.getMessage().getNoteNumber());
            juce::MidiBuffer lift, flush;
            lift.addEvent (juce::MidiMessage::noteOff (1, key), 0);
            fx.process (lift, flush);
            return notes;
        };

        check (notesFor (diatonicChain, 62) == std::vector<int> { 62, 65, 69 },
               "D in C major plays D minor — the degree's own chord, not a shape");
        check (notesFor (diatonicChain, 71) == std::vector<int> { 71, 74, 77 },
               "and B plays B diminished, because that is what lives on that degree");

        diatonicSettings.chord = MidiFxSettings::ChordType::diatonicSeventh;
        diatonicChain.setSettings (diatonicSettings);
        check (notesFor (diatonicChain, 60) == std::vector<int> { 60, 64, 67, 71 },
               "the seventh flavour stacks one more scale third");

        // --- Smart Chorder register and motion -----------------------------------------
        MidiFxChain smart;
        MidiFxSettings smartSettings;
        smartSettings.chord = MidiFxSettings::ChordType::triad;
        smartSettings.chordInversion = 1;
        smart.setSettings (smartSettings);
        check (notesFor (smart, 60) == std::vector<int> { 64, 67, 72 },
               "the inversion control rotates the lowest chord voice upward");

        smartSettings.chordInversion = 0;
        smartSettings.chordVoicing = MidiFxSettings::ChordVoicing::open;
        smart.setSettings (smartSettings);
        check (notesFor (smart, 60) == std::vector<int> { 60, 67, 76 },
               "open voicing spreads a triad without changing its chord tones");

        MidiFxChain leading;
        smartSettings.chordVoicing = MidiFxSettings::ChordVoicing::close;
        smartSettings.chordVoiceLeading = true;
        leading.setSettings (smartSettings);
        check (notesFor (leading, 60) == std::vector<int> { 60, 64, 67 },
               "voice leading starts from the played register when there is no history");
        check (notesFor (leading, 65) == std::vector<int> { 60, 65, 69 },
               "then chooses F/C so C stays put and the other voices move minimally");

        // --- and its key-map layer: a key plays its set chord, exactly -----------------
        MidiFxChain learned;
        MidiFxSettings learnedSettings;
        learnedSettings.chordKeyMap = true;
        learnedSettings.mapKey (60, learnedSettings.findOrAddSetChord ({ 60, 63, 67, 72 }));
        learned.setSettings (learnedSettings);

        check (notesFor (learned, 60) == std::vector<int> { 60, 63, 67, 72 },
               "a mapped key plays exactly the chord in the set");
        check (notesFor (learned, 61) == std::vector<int> { 61 },
               "an unmapped key passes through plain when nothing follows");

        learnedSettings.chord = MidiFxSettings::ChordType::triad;
        learned.setSettings (learnedSettings);
        check (notesFor (learned, 60) == std::vector<int> { 60, 63, 67, 72 }
                 && notesFor (learned, 62) == std::vector<int> { 62, 66, 69 },
               "with following on too, the mapped key keeps its chord and the rest follow");

        learnedSettings.chordKeyMap = false;
        learned.setSettings (learnedSettings);
        check (notesFor (learned, 60) == std::vector<int> { 60, 64, 67 },
               "switching the key map off keeps the map but stops playing it");
        learnedSettings.chordKeyMap = true;
        learnedSettings.chord = MidiFxSettings::ChordType::off;

        learnedSettings.transpose = 2;
        learned.setSettings (learnedSettings);
        check (notesFor (learned, 60) == std::vector<int> { 62, 65, 69, 74 },
               "transpose moves a mapped chord with its key");
        learnedSettings.transpose = 0;

        // Six voices release cleanly: press a wide mapped chord, lift, count the offs.
        learnedSettings.mapKey (48, learnedSettings.findOrAddSetChord ({ 48, 52, 55, 60, 64, 67 }));
        learned.setSettings (learnedSettings);
        juce::MidiBuffer press, sound, lift, silence;
        press.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100), 0);
        learned.process (press, sound);
        lift.addEvent (juce::MidiMessage::noteOff (1, 48), 0);
        learned.process (lift, silence);
        int ons = 0, offs = 0;
        for (const auto metadata : sound) ons += metadata.getMessage().isNoteOn() ? 1 : 0;
        for (const auto metadata : silence) offs += metadata.getMessage().isNoteOff() ? 1 : 0;
        check (ons == 6 && offs == 6, "six captured voices sound and all six release");

        // Removing a chord from the set unmaps its keys and renumbers the rest.
        learnedSettings.removeSetChord (0);
        check (learnedSettings.chordSet.size() == 1 && learnedSettings.keyMap.size() == 1
                 && learnedSettings.keyMap[0].key == 48 && learnedSettings.keyMap[0].chord == 0,
               "removing a set chord forgets its key and keeps the others pointing right");
        check (learnedSettings.findOrAddSetChord ({ 67, 48, 52, 55, 60, 64 }) == 0,
               "the same notes in any order are the same set chord, not a second copy");
    }

    {
        // --- pads and the progression: chords of the set, from a pad or in order ----------
        MidiFxSettings settings;
        const auto c = settings.findOrAddSetChord ({ 60, 64, 67 });
        const auto am = settings.findOrAddSetChord ({ 57, 60, 64 });
        const auto f = settings.findOrAddSetChord ({ 53, 57, 60 });
        const auto g = settings.findOrAddSetChord ({ 55, 59, 62 });
        settings.chordPads = true;
        settings.padMap = { c, am, -1, -1, -1, -1, -1, -1, f };   // A1 = C, A2 = Am, B1 = F
        MidiFxChain chords;
        chords.setSettings (settings);

        auto block = [&chords] (juce::MidiBuffer in = {})
        {
            juce::MidiBuffer out;
            chords.process (in, out);
            std::vector<std::pair<bool, int>> events;
            for (const auto metadata : out)
                if (metadata.getMessage().isNoteOnOrOff())
                    events.push_back ({ metadata.getMessage().isNoteOn(), metadata.getMessage().getNoteNumber() });
            return events;
        };
        using Ev = std::vector<std::pair<bool, int>>;

        check (chords.triggerPad (1, 90) && block() == Ev { { true, 57 }, { true, 60 }, { true, 64 } },
               "a struck pad plays its set chord");
        check (chords.lastSetChord() == am && chords.soundingPads() == 2u,
               "and says which set chord that was, and that pad 2 sounds");
        chords.triggerPad (1, 0);
        check (block() == Ev { { false, 57 }, { false, 60 }, { false, 64 } } && chords.soundingPads() == 0u,
               "letting go releases exactly what it played");
        chords.triggerPad (8, 100);
        check (block().size() == 3 && chords.lastSetChord() == f, "bank B starts at pad index 8");
        chords.triggerPad (2, 100);
        check (block().empty(), "an empty pad plays nothing");
        chords.triggerPad (0, 100);
        chords.triggerPad (0, 100);
        const auto restruck = block();
        check (restruck.size() == 3 + 3 + 3,
               "a pad struck twice restrikes: its notes end before they start again");
        juce::MidiBuffer panic;
        chords.allNotesOff (panic, 0);
        auto released = 0;
        for (const auto metadata : panic)
            released += metadata.getMessage().isNoteOff() ? 1 : 0;
        check (released == 6, "panic releases every sounding pad");

        // The progression: each press plays the next step, whatever the key.
        settings.chordProgression = true;
        settings.progression = { c, am, f, g };
        settings.progressionLow = 36;
        settings.progressionHigh = 59;
        chords.setSettings (settings);
        auto press = [&block] (int key)
        {
            juce::MidiBuffer on, off;
            on.addEvent (juce::MidiMessage::noteOn (1, key, (juce::uint8) 100), 0);
            std::vector<int> notes;
            for (const auto& [isOn, note] : block (on))
                if (isOn) notes.push_back (note);
            off.addEvent (juce::MidiMessage::noteOff (1, key), 0);
            block (off);
            return notes;
        };
        check (press (48) == std::vector<int> ({ 60, 64, 67 }) && press (40) == std::vector<int> ({ 57, 60, 64 })
                 && press (50) == std::vector<int> ({ 53, 57, 60 }) && press (48) == std::vector<int> ({ 55, 59, 62 })
                 && press (48) == std::vector<int> ({ 60, 64, 67 }),
               "each press in range plays the next chord of the progression, and it wraps");
        check (press (72) == std::vector<int> ({ 72 }), "a key above the range plays alone");
        chords.moveProgression (2, true);
        block();
        check (chords.progressionStep() == 2 && press (48) == std::vector<int> ({ 53, 57, 60 }),
               "a step command jumps to a step");
        chords.moveProgression (-1, false);
        block();
        check (press (48) == std::vector<int> ({ 53, 57, 60 }), "and a relative one steps back");

        settings.progressionAdvance = "pedal";
        chords.setSettings (settings);
        chords.moveProgression (0, true);
        block();
        check (press (48) == std::vector<int> ({ 60, 64, 67 }) && press (52) == std::vector<int> ({ 60, 64, 67 }),
               "with the pedal stepping, keys replay the current chord");
        juce::MidiBuffer pedal;
        pedal.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0);
        pedal.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 1);
        juce::MidiBuffer pedalOut;
        chords.process (pedal, pedalOut);
        check (pedalOut.isEmpty() && press (48) == std::vector<int> ({ 57, 60, 64 }),
               "one press of the pedal is one step, and the pedal itself is consumed");

        // Removing a set chord lets go of it everywhere and renumbers what follows.
        settings.removeSetChord (am);
        check (settings.padMap[0] == c && settings.padMap[1] == -1 && settings.padMap[8] == f - 1
                 && settings.progression == juce::Array<int> { c, f - 1, g - 1 },
               "removing a chord empties its pads, drops its steps and renumbers the rest");

        MidiFxSettings restored;
        midiFxFromVar (midiFxToVar (settings), restored);
        check (restored.chordPads && restored.padMap == settings.padMap
                 && restored.chordProgression && restored.progression == settings.progression
                 && restored.progressionAdvance == "pedal" && restored.progressionLow == 36
                 && restored.progressionHigh == 59,
               "pads and the progression survive the trip");

        check (MidiFxSettings::chordNameOf ({ 60, 64, 67 }) == "C"
                 && MidiFxSettings::chordNameOf ({ 64, 67, 72 }) == "C/E"
                 && MidiFxSettings::chordNameOf ({ 57, 60, 64, 67 }) == "Am7"
                 && MidiFxSettings::chordNameOf ({ 60, 63, 66, 70 }) == "Cm7b5"
                 && MidiFxSettings::chordNameOf ({ 55, 60, 62 }) == "Gsus4"
                 && MidiFxSettings::chordNameOf ({ 66, 69, 72 }) == "F#dim"
                 && MidiFxSettings::chordNameOf ({ 60, 61 }) == "C.C#",
               "chords are named the way the editor names them, in ASCII for the screen");
    }

    {
        // --- the builder's shapes, the follow range, the bass and the top voice ----------
        MidiFxChain chords;
        MidiFxSettings settings;
        auto shapeAt = [&] (MidiFxSettings::ChordType type, int key)
        {
            settings.chord = type;
            chords.setSettings (settings);
            juce::MidiBuffer press, result, lift, flush;
            press.addEvent (juce::MidiMessage::noteOn (1, key, (juce::uint8) 100), 0);
            chords.process (press, result);
            std::vector<int> notes;
            for (const auto metadata : result)
                notes.push_back (metadata.getMessage().getNoteNumber());
            lift.addEvent (juce::MidiMessage::noteOff (1, key), 0);
            chords.process (lift, flush);
            return notes;
        };
        using T = MidiFxSettings::ChordType;
        check (shapeAt (T::minor, 60) == std::vector<int> { 60, 63, 67 }
                 && shapeAt (T::major7, 60) == std::vector<int> { 60, 64, 67, 71 }
                 && shapeAt (T::minor7, 60) == std::vector<int> { 60, 63, 67, 70 }
                 && shapeAt (T::sus2, 60) == std::vector<int> { 60, 62, 67 }
                 && shapeAt (T::sus4, 60) == std::vector<int> { 60, 65, 67 }
                 && shapeAt (T::sixth, 60) == std::vector<int> { 60, 64, 67, 69 }
                 && shapeAt (T::add9, 60) == std::vector<int> { 60, 64, 67, 74 }
                 && shapeAt (T::ninth, 60) == std::vector<int> { 60, 64, 67, 70, 74 }
                 && shapeAt (T::diminished, 60) == std::vector<int> { 60, 63, 66 }
                 && shapeAt (T::augmented, 60) == std::vector<int> { 60, 64, 68 }
                 && shapeAt (T::halfDiminished, 60) == std::vector<int> { 60, 63, 66, 70 },
               "every builder shape plays its intervals on the key");
        check (MidiFxSettings::chordTypeFromName ("m7b5") == T::halfDiminished
                 && MidiFxSettings::chordTypeFromName (MidiFxSettings::chordTypeName (T::add9)) == T::add9,
               "and each shape's name reads back as itself");

        settings.chordFollowLow = 0;
        settings.chordFollowHigh = 59;
        check (shapeAt (T::minor, 48) == std::vector<int> { 48, 51, 55 }
                 && shapeAt (T::minor, 60) == std::vector<int> { 60 },
               "following stops at the top of its range — a split with melody above");
        settings.chordFollowHigh = 127;

        settings.chordFollow = false;
        check (shapeAt (T::minor, 60) == std::vector<int> { 60 },
               "the follow light off keeps the shape and plays the key alone");
        settings.chordFollow = true;

        settings.chordBass = true;
        check (shapeAt (T::triad, 60) == std::vector<int> { 60, 64, 67, 48 },
               "the bass adds the chord's root an octave down");
        settings.chordBass = false;

        settings.chordTopAccent = 20;
        settings.chord = T::triad;
        chords.setSettings (settings);
        juce::MidiBuffer press, result;
        press.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        chords.process (press, result);
        std::vector<int> velocities;
        for (const auto metadata : result)
            velocities.push_back (metadata.getMessage().getVelocity());
        check (velocities == std::vector<int> { 100, 100, 120 },
               "the top voice is played harder by the accent, the others as played");
    }
}

void testScalesAndSerialization()
{
    std::cout << "\nmodel: scales and the document round trip" << std::endl;

    const auto major = scaleMask ("major", 0);
    check ((major & (1 << 0)) != 0 && (major & (1 << 1)) == 0 && (major & (1 << 4)) != 0,
           "C major holds C and E and not C sharp");
    check (constrainNoteToScale (61, major) == 62, "a foreign note moves to the nearest member");
    check (constrainNoteToScale (60, scaleMask ("nonsense", 0)) == 60,
           "an unknown scale name is chromatic, never a muted keyboard");

    auto pattern = Pattern::create ("Round trip");
    pattern.swing = 0.25f;
    pattern.variationGroupId = "variations-1";
    pattern.variationLabel = "A";
    pattern.variationSourcePatternId = pattern.patternId;
    pattern.variationAmount = 0.85f;
    pattern.appliedGrooveId = "@hostage-mpc54";
    pattern.appliedGrooveAmount = 0.75f;
    auto lane = makeNoteLane ("l1", "p1", 7, 6, 2, 48);
    lane.steps.getReference (0).probability = 60;
    lane.steps.getReference (0).ratchets = 3;
    lane.steps.getReference (2).microtiming = -0.25f;
    lane.type = LaneType::chord;
    lane.lockSourceLaneId = "source-lane";
    lane.steps.getReference (0).chordNotes.add (55);
    pattern.lanes.add (lane);

    Pattern restored;
    check (patternFromVar (patternToVar (pattern), restored), "a pattern serializes and parses");
    check (restored.lanes.size() == 1 && restored.lanes[0].stepCount == 7
             && restored.lanes[0].stepsPerBeat == 6
             && restored.lanes[0].steps[0].ratchets == 3
             && restored.lanes[0].steps[0].probability == 60
             && std::abs (restored.lanes[0].steps[2].microtiming + 0.25f) < 1.0e-6f
             && restored.lanes[0].steps[0].chordNotes.contains (55)
             && restored.lanes[0].lockSourceLaneId == "source-lane"
             && restored.variationGroupId == "variations-1"
             && restored.variationLabel == "A"
             && restored.variationSourcePatternId == pattern.patternId
             && std::abs (restored.variationAmount - 0.85f) < 1.0e-6f
             && restored.appliedGrooveId == "@hostage-mpc54"
             && std::abs (restored.appliedGrooveAmount - 0.75f) < 1.0e-6f
             && std::abs (restored.swing - 0.25f) < 1.0e-6f,
           "with every step property, parameter-lock link and variation identity intact");
    check (restored.seed == pattern.seed, "and the seed, so the same dice roll again");

    const auto factoryGrooves = GrooveTemplate::factoryTemplates();
    check (factoryGrooves.size() == 3
             && factoryGrooves[0].name.containsIgnoreCase ("MPC-style")
             && factoryGrooves[0].timingOffsets.size() == 16,
           "factory groove templates are reusable 16-step feels");
    GrooveTemplate restoredGroove;
    check (grooveTemplateFromVar (grooveTemplateToVar (factoryGrooves[1]), restoredGroove)
             && restoredGroove.grooveId == factoryGrooves[1].grooveId
             && restoredGroove.timingOffsets.size() == 16
             && restoredGroove.velocityMultipliers.size() == 16,
           "groove timing and velocity accents survive the document round trip");

    auto grooved = Pattern::create ("Pocket");
    auto grooveLane = makeNoteLane ("groove-lane", "p1", 16, 4, 4, 60);
    for (auto& step : grooveLane.steps)
    {
        step.active = true;
        step.velocity = 100;
    }
    grooved.lanes.add (grooveLane);
    applyGrooveTemplate (grooved, factoryGrooves[1], 0.5f, true);
    check (std::abs (grooved.lanes[0].steps[1].microtiming - 0.12f) < 1.0e-6f
             && grooved.lanes[0].steps[0].velocity == 105
             && grooved.appliedGrooveId == factoryGrooves[1].grooveId
             && std::abs (grooved.appliedGrooveAmount - 0.5f) < 1.0e-6f,
           "a groove commits scaled timing and accents into editable pattern steps");

    // -- reading a feel back out ----------------------------------------------------------
    //
    // The property that makes extraction trustworthy: a groove read from a lane at that lane's
    // own rate scales by laneRate/grooveRate == 1 on the way back in, so the timing that comes
    // out is the timing that went in. Everything else here is a guard on the edges.
    {
        auto worn = Pattern::create ("Worn");
        auto wornLane = makeNoteLane ("worn-lane", "p1", 16, 4, 4, 60);
        for (auto& step : wornLane.steps)
            step.active = true;
        worn.lanes.add (wornLane);
        applyGrooveTemplate (worn, factoryGrooves[0], 1.0f, false);

        const auto stolen = grooveFromLane (worn, {}, "Stolen");
        check (stolen.timingOffsets.size() == 16 && stolen.stepsPerBeat == 4,
               "a feel reads back as one offset per step, at the lane's own rate");

        bool timingMatches = stolen.timingOffsets.size() == factoryGrooves[0].timingOffsets.size();
        for (int i = 0; timingMatches && i < stolen.timingOffsets.size(); ++i)
            timingMatches = std::abs (stolen.timingOffsets[i]
                                        - factoryGrooves[0].timingOffsets[i]) < 1.0e-6f;
        check (timingMatches, "and it is the same timing that was applied — the round trip is exact");

        // Applying what came out reproduces the steps it came from, which is the whole claim.
        auto again = Pattern::create ("Again");
        auto againLane = makeNoteLane ("again-lane", "p1", 16, 4, 4, 60);
        for (auto& step : againLane.steps)
            step.active = true;
        again.lanes.add (againLane);
        applyGrooveTemplate (again, stolen, 1.0f, false);
        bool sameSteps = true;
        for (int i = 0; sameSteps && i < 16; ++i)
            sameSteps = std::abs (again.lanes[0].steps[i].microtiming
                                    - worn.lanes[0].steps[i].microtiming) < 1.0e-6f;
        check (sameSteps, "so wearing the stolen feel lands every step where the original sat");

        check (stolen.grooveId.isEmpty(), "the id is the caller's to mint, not the reader's");
        check (stolen.source == "imported", "and a read groove is never marked factory");
    }

    // Velocity is a MULTIPLIER, so it is read relative to the mean of the active steps and does
    // NOT round trip — applyGrooveTemplate multiplies, so feeding it back would square each
    // velocity about that mean. Asserted rather than left to be discovered.
    {
        auto dynamics = Pattern::create ("Dynamics");
        Lane lane;
        lane.laneId = "dyn";
        lane.type = LaneType::note;
        lane.stepCount = 4;
        lane.stepsPerBeat = 4;
        lane.resizeSteps();
        const int velocities[] { 50, 150, 100, 100 };   // mean of the active pair is 100
        for (int i = 0; i < 4; ++i)
        {
            auto& step = lane.steps.getReference (i);
            step.active = i < 2;
            step.velocity = velocities[i];
        }
        dynamics.lanes.add (lane);

        const auto read = grooveFromLane (dynamics);
        check (read.velocityMultipliers.size() == 4
                 && std::abs (read.velocityMultipliers[0] - 0.5f) < 1.0e-6f
                 && std::abs (read.velocityMultipliers[1] - 1.5f) < 1.0e-6f,
               "velocity reads as each active step over the mean of the active steps");
        check (std::abs (read.velocityMultipliers[2] - 1.0f) < 1.0e-6f,
               "and a step that never sounds keeps 1.0 rather than silencing what lands on it");
    }

    {
        auto quiet = Pattern::create ("Quiet");
        auto oneHit = makeNoteLane ("one", "p1", 8, 4, 8, 60);   // a single active step
        quiet.lanes.add (oneHit);
        const auto read = grooveFromLane (quiet);
        check (read.timingOffsets.size() == 8 && read.velocityMultipliers.isEmpty(),
               "one active step has no dynamics to describe, so no multipliers are invented");
    }

    {
        // A cc lane has microtiming and nobody means it when they say groove, so an unnamed
        // read skips it and takes the notes.
        auto mixed = Pattern::create ("Mixed");
        Lane cc;
        cc.laneId = "cc";
        cc.type = LaneType::cc;
        cc.stepCount = 4;
        cc.stepsPerBeat = 2;
        cc.resizeSteps();
        mixed.lanes.add (cc);
        mixed.lanes.add (makeNoteLane ("notes-after", "p1", 16, 4, 4, 60));
        check (grooveFromLane (mixed).stepsPerBeat == 4,
               "an unnamed read takes the first note lane, not a cc lane that happens to be first");
        check (grooveFromLane (mixed, "cc").stepsPerBeat == 2,
               "but a named lane is taken as asked, cc or not");

        check (grooveFromLane (Pattern::create ("Bare")).timingOffsets.isEmpty(),
               "a pattern with no lanes reads as nothing, for the caller to refuse");
        check (grooveFromLane (mixed, "no-such-lane").timingOffsets.isEmpty(),
               "and so does a lane id that is not there");
    }

    {
        // The service stores at most 64 offsets; reading more would be silently truncated.
        auto longPattern = Pattern::create ("Long");
        longPattern.lanes.add (makeNoteLane ("long", "p1", 96, 4, 4, 60));
        check (grooveFromLane (longPattern).timingOffsets.size() == 64,
               "a lane longer than the stored cap stops at the cap rather than being truncated later");
    }

    Pattern source = Pattern::create ("Pulse");
    source.seed = 12345;
    source.variationGroupId = "variation-group";
    source.variationLabel = "A";
    source.variationSourcePatternId = source.patternId;
    auto notes = makeNoteLane ("notes", "p1", 16, 4, 4, 60);
    source.lanes.add (notes);
    Lane locks;
    locks.laneId = "locks";
    locks.type = LaneType::parameter;
    locks.lockSourceLaneId = notes.laneId;
    locks.stepCount = 16;
    locks.resizeSteps();
    for (int i = 0; i < locks.steps.size(); ++i)
    {
        locks.steps.getReference (i).active = notes.steps.getReference (i).active;
        locks.steps.getReference (i).value = (float) i / 15.0f;
    }
    source.lanes.add (locks);

    source.kitMode = "repeat";
    source.kitRate = 8;
    source.energyEnabled = true;
    source.energy = -35;
    source.appliedGrooveId = "saved-groove";
    const auto feel = makePatternVariation (source, 'B', 0.55f);
    const auto sparse = makePatternVariation (source, 'C', 0.55f);
    const auto fill = makePatternVariation (source, 'D', 0.55f);
    const auto activeSteps = [] (const Lane& candidate)
    {
        int active = 0;
        for (const auto& step : candidate.steps)
            active += step.active ? 1 : 0;
        return active;
    };
    check (feel.kitMode == source.kitMode && feel.kitRate == source.kitRate
             && feel.energyEnabled && feel.energy == source.energy
             && feel.appliedGrooveId == source.appliedGrooveId,
           "variation retains the source kit, Energy and applied groove");
    auto highSeed = feel;
    highSeed.seed = 0xf1234567u;
    Pattern reopened;
    auto saved = patternToVar (highSeed);
    check (patternFromVar (saved, reopened) && reopened.seed == highSeed.seed,
           "a variation retains all 32 bits of its playback seed on reopen");
    saved.getDynamicObject()->setProperty ("seed", (int) highSeed.seed);
    check (patternFromVar (saved, reopened) && reopened.seed == highSeed.seed,
           "a legacy signed variation seed restores the original bits");
    const auto zeroFill = makePatternVariation (source, 'D', 0.0f);
    const auto firstRoll = [] (const Pattern& p)
    {
        return compileSong ({p}, {}, {})->patterns[0].lanes[0].events.front().seed;
    };
    check (firstRoll (feel) == firstRoll (makePatternVariation (source, 'B', 0.55f)),
           "regenerating a variation repeats its compiled probability rolls");
    check (firstRoll (zeroFill) == firstRoll (source),
           "zero variation amount keeps the source probability roll");
    check (activeSteps (zeroFill.lanes[0]) == activeSteps (source.lanes[0]),
           "zero variation amount preserves the authored hit pattern");
    check (feel.variationLabel == "B" && sparse.variationLabel == "C"
             && fill.variationLabel == "D" && feel.patternId != source.patternId,
           "A generates independent, labelled B/C/D patterns");
    check (feel.lanes[0].steps[0].velocity != source.lanes[0].steps[0].velocity
             || std::abs (feel.lanes[0].steps[0].microtiming
                           - source.lanes[0].steps[0].microtiming) > 1.0e-6f,
           "B changes feel without moving steps");
    check (activeSteps (sparse.lanes[0]) > 0
             && activeSteps (sparse.lanes[0]) < activeSteps (source.lanes[0]),
           "C is sparser but never empties a phrase");
    check (activeSteps (fill.lanes[0]) > activeSteps (source.lanes[0]),
           "D adds a real editable fill in the final quarter");
    check (sparse.lanes[1].lockSourceLaneId == sparse.lanes[0].laneId
             && fill.lanes[1].lockSourceLaneId == fill.lanes[0].laneId,
           "generated parameter-lock lanes point at the generated note lane");
    bool locksFollowNotes = true;
    for (int i = 0; i < sparse.lanes[1].steps.size(); ++i)
        locksFollowNotes = locksFollowNotes
                           && (! sparse.lanes[1].steps[i].active || sparse.lanes[0].steps[i].active);
    check (locksFollowNotes && ! fill.lanes[1].steps[13].active
                            && ! fill.lanes[1].steps[15].active,
           "sparse locks follow removed notes and fill notes do not invent locks");

    auto locked = source;
    auto& trigger = locked.lanes.getReference (0);
    auto& lock = locked.lanes.getReference (1);
    trigger.steps.getReference (0).probability = 48;
    lock.steps.getReference (0).probability = 48;
    trigger.steps.getReference (4).active = false;
    trigger.steps.getReference (8).microtiming = .25f;
    auto scheduled = compileSong ({locked}, {}, contextForOnePart());
    const auto& writes = scheduled->patterns[0].lanes[1].events;
    check (std::none_of (writes.begin(), writes.end(), [] (const auto& e) { return e.ppq == 1.; })
             && std::any_of (writes.begin(), writes.end(), [] (const auto& e) { return e.ppq == 2.0625; }),
           "a stored lock follows its current trigger's activity and timing after a grid replacement");
    Clip lockedClip;
    lockedClip.clipId = "locked";
    lockedClip.patternId = locked.patternId;
    lockedClip.launchQuantize = Quantize::immediate;
    trigger.stepCount = lock.stepCount = 1;
    trigger.resizeSteps(); lock.resizeSteps();
    lock.type = LaneType::cc; lock.ccNumber = 74; lock.targetPartId = "p1";
    PerformanceEngine lockedEngine;
    lockedEngine.prepare (sampleRate, blockSize, 1);
    lockedEngine.setSong (compileSong ({locked}, {lockedClip}, contextForOnePart()), 1);
    lockedEngine.getTransport().setTempo (120);
    lockedEngine.getTransport().start();
    lockedEngine.launchClip (0);
    bool matched = true, sounded = false;
    juce::MidiBuffer live;
    for (int i = 0; i < 1000; ++i)
    {
        lockedEngine.processBlock (blockSize, live);
        bool note = false, cc = false;
        for (auto m : lockedEngine.stagingFor (0)) { note |= m.getMessage().isNoteOn(); cc |= m.getMessage().isControllerOfType (74); }
        matched &= note == cc; sounded |= note;
    }
    check (matched && sounded, "probabilistic notes and their CC locks make the same decision on each loop");

    Clip loopClip;
    loopClip.clipId = "loop-1";
    loopClip.patternId = pattern.patternId;
    loopClip.name = "Layer 1";
    loopClip.looperLayer = true;
    loopClip.overdubPasses = 3;
    loopClip.gestureClip = true;
    loopClip.gesturePasses = 2;
    loopClip.frozenMidi = true;
    loopClip.frozenFromClipId = "source-clip";
    loopClip.frozenCycles = 4;
    loopClip.frozenNoteCount = 27;
    loopClip.followAction = "random";
    loopClip.followAfterLoops = 4;
    loopClip.fillPatternId = "variation-d";
    loopClip.fillQuantize = Quantize::beat;
    loopClip.fillCc = 80;
    loopClip.fillChannel = 2;
    Clip restoredClip;
    check (clipFromVar (clipToVar (loopClip), restoredClip)
             && restoredClip.looperLayer && restoredClip.overdubPasses == 3
             && restoredClip.gestureClip && restoredClip.gesturePasses == 2
             && restoredClip.frozenMidi && restoredClip.frozenFromClipId == "source-clip"
             && restoredClip.frozenCycles == 4 && restoredClip.frozenNoteCount == 27
             && restoredClip.followAction == "random" && restoredClip.followAfterLoops == 4
             && restoredClip.fillPatternId == "variation-d"
             && restoredClip.fillQuantize == Quantize::beat
             && restoredClip.fillCc == 80 && restoredClip.fillChannel == 2,
           "recorded roles and held-fill/pedal settings survive the session round trip");

    Scene scene;
    scene.sceneId = "s1";
    scene.name = "Verse";
    scene.clipIds.add ("c1");
    scene.slots.add ({ "p1", true, false, 0.8f, true });
    scene.macros.add ({ "m1", 0.5f });
    scene.parameters.add ({ "p1", "synth-1", "cutoff", 0.65f });
    scene.tempo = 96.0;
    scene.morphBeats = 4.0;
    Scene restoredScene;
    check (sceneFromVar (sceneToVar (scene), restoredScene)
             && restoredScene.name == "Verse"
             && restoredScene.clipIds.contains ("c1")
             && restoredScene.slots.size() == 1
             && std::abs (restoredScene.slots[0].volume - 0.8f) < 1.0e-6f
             && restoredScene.macros.size() == 1
             && restoredScene.parameters.size() == 1
             && restoredScene.parameters[0].parameterId == "cutoff"
             && std::abs (restoredScene.tempo - 96.0) < 1.0e-9
             && std::abs (restoredScene.morphBeats - 4.0) < 1.0e-9,
           "a scene carries its clips, slots, macros, mapped parameters, tempo and morph time");

    Setlist setlist;
    setlist.items.add ({ "i1", "Opener", "s1", "rack-capture-1", "page-filter",
                         "count in on the hats", 128.0, 245 });
    setlist.currentIndex = 0;
    setlist.preloadAhead = 2;
    Setlist restoredSetlist;
    check (setlistFromVar (setlistToVar (setlist), restoredSetlist)
             && restoredSetlist.items.size() == 1
             && restoredSetlist.items[0].rackRecordId == "rack-capture-1"
             && restoredSetlist.items[0].pageId == "page-filter"
             && restoredSetlist.items[0].notes == "count in on the hats"
             && restoredSetlist.items[0].plannedSeconds == 245
             && restoredSetlist.currentIndex == 0
             && restoredSetlist.preloadAhead == 2,
           "and a setlist keeps full-rack/page recall, preload policy, notes, planned length and its place");

    setlist.items.getReference (0).sections.items.add ({ "x1", "Intro", "s1", 8 });
    setlist.items.getReference (0).sections.loop = true;
    Setlist withSections;
    check (setlistFromVar (setlistToVar (setlist), withSections)
             && withSections.items[0].sections.items.size() == 1
             && withSections.items[0].sections.items[0].bars == 8
             && withSections.items[0].sections.loop,
           "a song keeps its own sections and whether they loop");

    Arrangement arrangement;
    arrangement.items.add ({ "a1", "Intro", "s1", 2 });
    arrangement.items.add ({ "a2", "Verse", "s1", 8 });
    arrangement.loop = true;
    Arrangement restoredArrangement;
    check (arrangementFromVar (arrangementToVar (arrangement), restoredArrangement)
             && restoredArrangement.items.size() == 2
             && restoredArrangement.items[0].bars == 2
             && restoredArrangement.items[1].name == "Verse"
             && restoredArrangement.loop,
           "and the compact arranger keeps scene order, bar counts and looping");

    ArpSettings arp;
    arp.enabled = true;
    arp.mode = ArpSettings::Mode::upDown;
    arp.octaves = 3;
    arp.velocityPattern.add (127);
    arp.velocityPattern.add (80);
    arp.mode = ArpSettings::Mode::pattern;
    arp.degreePattern.add (0);
    arp.degreePattern.add (-1);
    arp.degreePattern.add (5);
    arp.patternSemitones = true;
    ArpSettings restoredArp;
    arpFromVar (arpToVar (arp), restoredArp);
    check (restoredArp.enabled && restoredArp.mode == ArpSettings::Mode::pattern
             && restoredArp.octaves == 3 && restoredArp.velocityPattern.size() == 2,
           "arp settings round trip, accents and the drawn mode included");
    check (restoredArp.degreePattern.size() == 3 && restoredArp.degreePattern[1] == -1
             && restoredArp.degreePattern[2] == 5,
           "the drawn melody survives the trip, rests included");
    check (restoredArp.patternSemitones, "and remembers whether rows are degrees or semitones");

    MidiFxSettings fx;
    fx.transpose = -7;
    fx.transposeMode = "diatonic";
    fx.chord = MidiFxSettings::ChordType::seventh;
    fx.chordInversion = 2;
    fx.chordVoicing = MidiFxSettings::ChordVoicing::drop2;
    fx.chordVoiceLeading = true;
    fx.chordFollowHigh = 59;
    fx.chordBass = true;
    fx.chordTopAccent = 12;
    fx.chordKeyMap = true;
    {
        const auto index = fx.findOrAddSetChord ({ 60, 64, 67 });
        fx.chordSet.getReference (index).name = "Home";
        fx.chordSet.getReference (index).root = 60;
        fx.chordSet.getReference (index).quality = "triad";
        fx.mapKey (62, index);
    }
    fx.constrainToScale = true;
    fx.scaleType = "dorian";
    fx.responseProfileName = "CTRL49 studio";
    fx.velocityCurve = MidiFxSettings::ResponseCurve::custom;
    fx.velocityInputMin = 18;
    fx.velocityInputMax = 116;
    fx.velocityOutputMin = 25;
    fx.velocityOutputMax = 120;
    fx.velocityCurveValues = { 0, 8, 20, 38, 62, 82, 101, 116, 127 };
    fx.expressionEnabled = true;
    fx.expressionSource = "channel pressure";
    fx.expressionCurve = MidiFxSettings::ResponseCurve::soft;
    fx.expressionInputMin = 4;
    fx.expressionInputMax = 110;
    fx.expressionOutputMin = 10;
    fx.expressionOutputMax = 118;
    MidiFxSettings restoredFx;
    midiFxFromVar (midiFxToVar (fx), restoredFx);
    check (restoredFx.transpose == -7 && restoredFx.transposeMode == "diatonic"
             && restoredFx.chord == MidiFxSettings::ChordType::seventh
             && restoredFx.scaleType == "dorian" && restoredFx.chordInversion == 2
             && restoredFx.chordVoicing == MidiFxSettings::ChordVoicing::drop2
             && restoredFx.chordVoiceLeading
             && restoredFx.responseProfileName == "CTRL49 studio"
             && restoredFx.velocityCurve == MidiFxSettings::ResponseCurve::custom
             && restoredFx.velocityInputMin == 18 && restoredFx.velocityInputMax == 116
             && restoredFx.velocityOutputMin == 25 && restoredFx.velocityOutputMax == 120
             && restoredFx.velocityCurveValues.size() == MidiFxSettings::responseCurvePoints
             && restoredFx.expressionEnabled
             && restoredFx.expressionSource == "channel pressure"
             && restoredFx.expressionCurve == MidiFxSettings::ResponseCurve::soft
             && restoredFx.expressionInputMin == 4 && restoredFx.expressionInputMax == 110
             && restoredFx.expressionOutputMin == 10 && restoredFx.expressionOutputMax == 118,
           "and so do the MIDI FX");
    check (restoredFx.chordSet.size() == 1 && restoredFx.chordSet[0].name == "Home"
             && restoredFx.chordSet[0].notes == juce::Array<int> { 60, 64, 67 }
             && restoredFx.chordSet[0].root == 60 && restoredFx.chordSet[0].quality == "triad"
             && restoredFx.keyMap.size() == 1 && restoredFx.keyMap[0].key == 62
             && restoredFx.keyMap[0].chord == 0,
           "the chord set and the key map survive the trip");
    check (restoredFx.chordFollow && restoredFx.chordKeyMap && restoredFx.chordFollowHigh == 59
             && restoredFx.chordBass && restoredFx.chordTopAccent == 12,
           "and so do the layers' lights, the follow range, the bass and the accent");

    {
        // A save from before the set: "custom keys" and offsets from each key.
        auto* old = new juce::DynamicObject();
        old->setProperty ("chord", "custom keys");
        auto* kc = new juce::DynamicObject();
        kc->setProperty ("key", 62);
        kc->setProperty ("offsets", juce::Array<juce::var> { -2, 2, 5 });
        old->setProperty ("keyChords", juce::Array<juce::var> { juce::var (kc) });
        MidiFxSettings migrated;
        midiFxFromVar (juce::var (old), migrated);
        check (migrated.chordKeyMap && ! migrated.chordFollow
                 && migrated.chordSet.size() == 1
                 && migrated.chordSet[0].notes == juce::Array<int> { 60, 64, 67 }
                 && migrated.keyMap.size() == 1 && migrated.keyMap[0].key == 62,
               "an old learned key chord becomes a set chord its key points at");

        auto* shaped = new juce::DynamicObject();
        shaped->setProperty ("chord", "seventh");
        MidiFxSettings following;
        midiFxFromVar (juce::var (shaped), following);
        check (following.chordFollow && ! following.chordKeyMap
                 && following.chord == MidiFxSettings::ChordType::seventh,
               "and an old shape becomes the follow layer, on");
    }

    NoteModuleSettings strum;
    strum.strumBeats = 0.5;
    strum.strumPattern = NoteModuleSettings::StrumPattern::outsideIn;
    strum.strumCurve = 0.65f;
    strum.strumVelocityRamp = -24;
    NoteModuleSettings restoredStrum;
    noteModuleFromVar (noteModuleToVar (strum), restoredStrum);
    check (restoredStrum.strumBeats == 0.5
             && restoredStrum.strumPattern == NoteModuleSettings::StrumPattern::outsideIn
             && juce::approximatelyEqual (restoredStrum.strumCurve, 0.65f)
             && restoredStrum.strumVelocityRamp == -24,
           "the Strummer's pattern, feel and dynamic sweep survive the trip");

    NoteModuleSettings humanize;
    humanize.humanizeTimingBeats = 0.03;
    humanize.humanizeVelocity = 18;
    humanize.humanizeGatePercent = 35;
    humanize.humanizePreserveChords = true;
    humanize.humanizeProtectBeats = true;
    NoteModuleSettings restoredHumanize;
    noteModuleFromVar (noteModuleToVar (humanize), restoredHumanize);
    check (restoredHumanize.humanizeTimingBeats == 0.03
             && restoredHumanize.humanizeVelocity == 18
             && restoredHumanize.humanizeGatePercent == 35
             && restoredHumanize.humanizePreserveChords
             && restoredHumanize.humanizeProtectBeats,
           "the Humanizer's timing, dynamics, gate and musical constraints survive the trip");

    NoteModuleSettings mpe;
    mpe.mpeEnabled = true;
    mpe.mpeInput = "poly aftertouch";
    mpe.mpeOutput = "mpe";
    mpe.mpeOutputAxis = "timbre";
    mpe.mpeInputCc = 11;
    mpe.mpeOutputCc = 1;
    mpe.mpeOutputChannel = 16;
    mpe.mpeMemberFirst = 1;
    mpe.mpeMemberLast = 15;
    mpe.mpeCollapse = "highest";
    NoteModuleSettings restoredMpe;
    noteModuleFromVar (noteModuleToVar (mpe), restoredMpe);
    check (restoredMpe.mpeEnabled && restoredMpe.mpeInput == "poly aftertouch"
             && restoredMpe.mpeOutput == "mpe" && restoredMpe.mpeOutputAxis == "timbre"
             && restoredMpe.mpeInputCc == 11 && restoredMpe.mpeOutputCc == 1
             && restoredMpe.mpeOutputChannel == 16 && restoredMpe.mpeMemberFirst == 1
             && restoredMpe.mpeMemberLast == 15 && restoredMpe.mpeCollapse == "highest",
           "the MPE transform, zone and poly-to-mono rule survive the session round trip");

    NoteModuleSettings articulationSettings;
    articulationSettings.articulationEnabled = true;
    articulationSettings.articulationMapName = "Solo strings";
    NoteModuleSettings::Articulation articulation;
    articulation.articulationId = "spiccato";
    articulation.name = "Spiccato";
    articulation.triggerNote = 25;
    articulation.triggerChannel = 2;
    articulation.type = "program change";
    articulation.outputChannel = 5;
    articulation.program = 16;
    articulation.bankMsb = 3;
    articulation.bankLsb = 9;
    articulationSettings.articulations.add (articulation);
    NoteModuleSettings restoredArticulations;
    noteModuleFromVar (noteModuleToVar (articulationSettings), restoredArticulations);
    check (restoredArticulations.articulationEnabled
             && restoredArticulations.articulationMapName == "Solo strings"
             && restoredArticulations.articulations.size() == 1
             && restoredArticulations.articulations[0].articulationId == "spiccato"
             && restoredArticulations.articulations[0].name == "Spiccato"
             && restoredArticulations.articulations[0].triggerNote == 25
             && restoredArticulations.articulations[0].triggerChannel == 2
             && restoredArticulations.articulations[0].type == "program change"
             && restoredArticulations.articulations[0].outputChannel == 5
             && restoredArticulations.articulations[0].program == 16
             && restoredArticulations.articulations[0].bankMsb == 3
             && restoredArticulations.articulations[0].bankLsb == 9,
           "the named articulation map and bank/program action survive the session round trip");
    auto damagedMap = noteModuleToVar (articulationSettings);
    damagedMap.getDynamicObject()->getProperty ("articulations").getArray()->insert (0, juce::var());
    NoteModuleSettings recoveredMap;
    noteModuleFromVar (damagedMap, recoveredMap);
    check (recoveredMap.articulations.size() == 1 && recoveredMap.articulations[0].name == "Spiccato",
           "an unreadable articulation row preserves the valid entries after it");


    auto* legacyStrumObject = new juce::DynamicObject();
    legacyStrumObject->setProperty ("strumBeats", 0.25);
    legacyStrumObject->setProperty ("strumDown", true);
    NoteModuleSettings legacyStrum;
    noteModuleFromVar (juce::var (legacyStrumObject), legacyStrum);
    check (legacyStrum.strumPattern == NoteModuleSettings::StrumPattern::descending,
           "a session written before stroke patterns keeps its high-to-low direction");
}

} // namespace

// The later MIDI note modules. What each one must do, and — the half that matters more —
// what none of them may do: leave a note sounding.
//
// Every module here either invents notes or swallows the note-off for one it passed on, so
// every one of them owns something. A module that emits and forgets is a stuck note, which on
// stage is the only bug that matters.
void testNoteModules()
{
    std::cout << "\nthe later MIDI note modules" << std::endl;

    const auto slot = [] (const juce::String& type)
    {
        return MidiSlot::create (type, "slot-" + type);
    };

    // Runs a press-and-release through a rack and collects everything, block by block, with
    // the sample offset each event landed on.
    struct Event { int block; int sample; bool on; int note; int velocity; };
    const auto run = [] (MidiInsertRack& rack, juce::MidiBuffer input, int blocks)
    {
        Transport clock;
        clock.setTempo (120.0);
        std::vector<Event> events;
        for (int block = 0; block < blocks; ++block)
        {
            juce::MidiBuffer out;
            rack.process (input, out, clock.advance (blockSize, sampleRate), blockSize);
            input.clear();
            for (const auto metadata : out)
            {
                const auto message = metadata.getMessage();
                if (message.isNoteOnOrOff())
                    events.push_back ({ block, metadata.samplePosition, message.isNoteOn(),
                                        message.getNoteNumber(), (int) message.getVelocity() });
            }
        }
        return events;
    };
    const auto onsOf = [] (const std::vector<Event>& events)
    {
        int count = 0;
        for (const auto& event : events)
            if (event.on) ++count;
        return count;
    };
    const auto balanced = [] (const std::vector<Event>& events)
    {
        std::map<int, int> sounding;
        for (const auto& event : events)
            sounding[event.note] += event.on ? 1 : -1;
        for (const auto& [note, count] : sounding)
            if (count != 0)
                return false;
        return true;
    };

    // Every module is transparent until it is set up. This is a rule the file already had and
    // these six nearly broke — an inserted module must not change the sound by existing.
    for (const auto* type : { "echo", "strum", "humanize", "chance", "length", "latch" })
    {
        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ slot (type) });

        juce::MidiBuffer input;
        input.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        input.addEvent (juce::MidiMessage::noteOff (1, 60), 40);
        const auto events = run (rack, input, 4);
        check (events.size() == 2 && events[0].on && ! events[1].on
                 && events[0].note == 60 && events[0].velocity == 100,
               juce::String ("a fresh ") + type + " passes the note through untouched");
    }

    // -- echo ---------------------------------------------------------------------------
    {
        auto echo = slot ("echo");
        echo.mod.echoRepeats = 3;
        echo.mod.echoStepBeats = 0.25;
        echo.mod.echoFeedback = 0.6f;
        echo.mod.echoTranspose = 12;

        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ echo });

        juce::MidiBuffer input;
        input.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        input.addEvent (juce::MidiMessage::noteOff (1, 60), 20);
        const auto events = run (rack, input, 200);

        check (onsOf (events) == 4, "the note plus three repeats");
        check (balanced (events), "and every one of them ends — nothing is left sounding");

        std::vector<int> notes, velocities;
        for (const auto& event : events)
            if (event.on) { notes.push_back (event.note); velocities.push_back (event.velocity); }
        check (notes == std::vector<int> ({ 60, 72, 84, 96 }), "each repeat climbs an octave");
        check (velocities[1] < velocities[0] && velocities[2] < velocities[1]
                 && velocities[3] < velocities[2],
               "and each is quieter than the one before");

        // Off the top of the keyboard the chain stops rather than wrapping to a bass note.
        auto high = echo;
        high.mod.echoTranspose = 24;
        MidiInsertRack ceiling;
        ceiling.prepare (blockSize);
        ceiling.setSlots ({ high });
        juce::MidiBuffer top;
        top.addEvent (juce::MidiMessage::noteOn (1, 100, (juce::uint8) 100), 0);
        top.addEvent (juce::MidiMessage::noteOff (1, 100), 20);
        const auto ceilingEvents = run (ceiling, top, 200);
        bool wrapped = false;
        for (const auto& event : ceilingEvents)
            wrapped = wrapped || event.note < 100;
        check (! wrapped, "a repeat past the top of the keyboard is dropped, never wrapped");
        check (balanced (ceilingEvents), "and what did sound still stops");
    }

    // -- strum in guitar mode -------------------------------------------------------------
    {
        auto shape = [] (std::initializer_list<int> chord)
        {
            std::vector<int> notes (chord);
            int out[StrumEngine::strings], owner[StrumEngine::strings];
            const auto count = StrumEngine::guitarVoicing (notes.data(), (int) notes.size(), out, owner);
            return std::vector<int> (out, out + count);
        };
        check (shape ({ 60, 64, 67 }) == std::vector<int> ({ 48, 52, 55, 60, 64 }),
               "guitar mode frets C major as the open C chord (x32010)");
        check (shape ({ 55, 59, 62 }) == std::vector<int> ({ 43, 47, 50, 55, 59, 67 }),
               "G major as the open G (320003)");
        check (shape ({ 57, 60, 64 }) == std::vector<int> ({ 45, 52, 57, 60, 64 }),
               "A minor as x02210");
        check (shape ({ 62, 66, 69 }) == std::vector<int> ({ 50, 57, 62, 66 }),
               "and D major as xx0232, the bass on the lowest sounding string");

        auto guitar = slot ("strum");
        guitar.mod.strumBeats = 0.25;
        guitar.mod.strumGuitar = true;
        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ guitar });

        // Hold the chord well past the strum, then let go: every string must stop.
        Transport clock;
        clock.setTempo (120.0);
        std::vector<Event> events;
        for (int block = 0; block < 300; ++block)
        {
            juce::MidiBuffer in, out;
            if (block == 0)
                for (const auto note : { 60, 64, 67 })
                    in.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
            if (block == 150)
                for (const auto note : { 60, 64, 67 })
                    in.addEvent (juce::MidiMessage::noteOff (1, note), 0);
            rack.process (in, out, clock.advance (blockSize, sampleRate), blockSize);
            for (const auto metadata : out)
            {
                const auto message = metadata.getMessage();
                if (message.isNoteOnOrOff())
                    events.push_back ({ block, metadata.samplePosition, message.isNoteOn(),
                                        message.getNoteNumber(), message.getVelocity() });
            }
        }
        std::vector<int> strung;
        for (const auto& event : events)
            if (event.on) strung.push_back (event.note);
        check (strung == std::vector<int> ({ 48, 52, 55, 60, 64 }),
               "a played C major goes out as the five strings, strummed low to high");
        check (balanced (events), "and releasing the three keys stops all five strings");

        // Released inside the collection window, before the strings were dealt.
        MidiInsertRack quick;
        quick.prepare (blockSize);
        quick.setSlots ({ guitar });
        juce::MidiBuffer stab;
        for (const auto note : { 57, 60, 64 })
        {
            stab.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 90), 0);
            stab.addEvent (juce::MidiMessage::noteOff (1, note), 20);
        }
        const auto stabbed = run (quick, stab, 300);
        check (onsOf (stabbed) == 5 && balanced (stabbed),
               "a stab released before the strum still sounds every string and ends every one");
    }

    // -- strum and humanize extras: stroke by velocity, harder is faster, rhythm re-strums,
    //    lay back, swing, beat accents and a frozen roll -------------------------------------
    {
        // A timed script through one rack: {block, sample, message}. Parked transport, so
        // block b sample s is at (b * 256 + s) / 24000 beats.
        struct At { int block; int sample; juce::MidiMessage message; };
        const auto play = [] (const MidiSlot& s, std::vector<At> script, int blocks)
        {
            MidiInsertRack rack;
            rack.prepare (blockSize);
            rack.setSlots ({ s });
            Transport clock;
            clock.setTempo (120.0);
            std::vector<Event> events;
            for (int block = 0; block < blocks; ++block)
            {
                juce::MidiBuffer in, out;
                for (const auto& a : script)
                    if (a.block == block)
                        in.addEvent (a.message, a.sample);
                rack.process (in, out, clock.advance (blockSize, sampleRate), blockSize);
                for (const auto metadata : out)
                    if (metadata.getMessage().isNoteOnOrOff())
                        events.push_back ({ block, metadata.samplePosition, metadata.getMessage().isNoteOn(),
                                            metadata.getMessage().getNoteNumber(), metadata.getMessage().getVelocity() });
            }
            return events;
        };
        const auto on  = [] (int note, int velocity = 100) { return juce::MidiMessage::noteOn (1, note, (juce::uint8) velocity); };
        const auto off = [] (int note) { return juce::MidiMessage::noteOff (1, note); };
        const auto onsIn = [] (const std::vector<Event>& events)
        {
            std::vector<int> notes;
            for (const auto& e : events) if (e.on) notes.push_back (e.note);
            return notes;
        };

        auto strum = slot ("strum");
        strum.mod.strumBeats = 0.25;
        strum.mod.strumPattern = NoteModuleSettings::StrumPattern::byVelocity;
        check (onsIn (play (strum, { { 0, 0, on (60, 127) }, { 0, 1, on (64, 127) }, { 0, 2, on (67, 127) } }, 60))
                 == std::vector<int> ({ 67, 64, 60 })
               && onsIn (play (strum, { { 0, 0, on (60, 50) }, { 0, 1, on (64, 50) }, { 0, 2, on (67, 50) } }, 60))
                 == std::vector<int> ({ 60, 64, 67 }),
               "by velocity: a hard hit strums down, a soft one up");

        strum.mod.strumPattern = NoteModuleSettings::StrumPattern::ascending;
        strum.mod.strumHarderFaster = true;
        const auto spanOf = [&] (int velocity)
        {
            const auto events = play (strum, { { 0, 0, on (60, velocity) }, { 0, 1, on (64, velocity) }, { 0, 2, on (67, velocity) } }, 80);
            int first = -1, last = -1;
            for (const auto& e : events) if (e.on) { if (first < 0) first = e.block; last = e.block; }
            return last - first;
        };
        check (spanOf (127) < spanOf (20), "harder is faster: a hard hit strums tighter than a soft one");
        strum.mod.strumHarderFaster = false;

        strum.mod.strumBeats = 0.0625;
        strum.mod.strumRepeatPerBeat = 4;
        const auto rhythm = play (strum, { { 0, 0, on (60) }, { 0, 1, on (64) }, { 0, 2, on (67) },
                                            { 93, 0, off (60) }, { 93, 0, off (64) }, { 93, 0, off (67) } }, 160);
        check (onsIn (rhythm).size() == 12, "re-strum: a chord held for a beat is struck on each quarter of it");
        check (balanced (rhythm), "and every strike ends when the keys come up");
        const auto struck = onsIn (rhythm);
        const std::vector<int> firstTwoStrokes (struck.begin() + 3, struck.begin() + 6);
        check (firstTwoStrokes == std::vector<int> ({ 67, 64, 60 }), "the strokes alternate: the next one is a down-stroke");

        auto human = slot ("humanize");
        human.mod.humanizeLayBackBeats = 0.1;
        const auto laidBack = play (human, { { 0, 0, on (60) }, { 20, 0, off (60) } }, 40);
        check (! laidBack.empty() && laidBack[0].on && laidBack[0].block == 9, "lay back: every note a tenth of a beat late");
        human.mod.humanizeLayBackBeats = 0.0;

        human.mod.humanizeSwing = 0.5f;
        const auto swung = play (human, { { 0, 0, on (60) }, { 23, 112, on (62) }, { 40, 0, off (60) }, { 40, 0, off (62) } }, 60);
        int onBeatBlock = -1, offBeatBlock = -1;
        for (const auto& e : swung)
        {
            if (e.on && e.note == 60) onBeatBlock = e.block;
            if (e.on && e.note == 62) offBeatBlock = e.block;
        }
        check (onBeatBlock == 0 && offBeatBlock == 29, "swing: the off-beat sixteenth moves late, the on-beat stays");
        human.mod.humanizeSwing = 0.0f;

        human.mod.humanizeAccent = 20;
        std::vector<int> accented;
        for (const auto& e : play (human, { { 0, 0, on (60) }, { 47, 0, on (62) }, { 60, 0, off (60) }, { 60, 0, off (62) } }, 70))
            if (e.on) accented.push_back (e.velocity);
        check (accented == std::vector<int> ({ 120, 100 }), "accent: a note on the beat is louder, one between is not");
        human.mod.humanizeAccent = 0;

        human.mod.humanizeVelocity = 30;
        human.mod.humanizeFreeze = true;
        std::vector<int> frozenVelocities;
        for (const auto& e : play (human, { { 0, 0, on (60) }, { 10, 0, off (60) },
                                            { 375, 0, on (60) }, { 385, 0, off (60) } }, 400))
            if (e.on) frozenVelocities.push_back (e.velocity);
        check (frozenVelocities.size() == 2 && frozenVelocities[0] == frozenVelocities[1],
               "freeze: the same note in the same place of the bar varies the same way");

        NoteModuleSettings saved;
        saved.strumPattern = NoteModuleSettings::StrumPattern::byVelocity;
        saved.strumHarderFaster = true;
        saved.strumRepeatPerBeat = 3;
        saved.humanizeLayBackBeats = 0.05;
        saved.humanizeSwing = 0.4f;
        saved.humanizeSwingGrid = 0.5;
        saved.humanizeAccent = 12;
        saved.humanizeFreeze = true;
        saved.humanizeSeed = 77;
        NoteModuleSettings restored;
        noteModuleFromVar (noteModuleToVar (saved), restored);
        check (restored.strumPattern == NoteModuleSettings::StrumPattern::byVelocity && restored.strumHarderFaster
                 && restored.strumRepeatPerBeat == 3 && restored.humanizeLayBackBeats == 0.05
                 && juce::approximatelyEqual (restored.humanizeSwing, 0.4f) && restored.humanizeSwingGrid == 0.5
                 && restored.humanizeAccent == 12 && restored.humanizeFreeze && restored.humanizeSeed == 77,
               "the strum and humanize extras survive the trip");
    }

    // -- every module: the Amount scales the effect, the light counts what it changed ------
    {
        auto strum = slot ("strum");
        strum.mod.strumBeats = 0.5;
        strum.amount = 0.0f;
        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ strum });
        juce::MidiBuffer chord;
        for (const auto note : { 60, 64, 67 })
            chord.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
        std::set<int> blocks;
        for (const auto& e : run (rack, chord, 60))
            if (e.on) blocks.insert (e.block);
        check (blocks.size() == 1, "Amount 0: a strum plays the chord at once");
        strum.amount = 1.0f;
        rack.setSlots ({ strum });
        std::set<int> spread;
        juce::MidiBuffer again;
        for (const auto note : { 48, 52, 55 })
            again.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
        for (const auto& e : run (rack, again, 80))
            if (e.on) spread.insert (e.block);
        check (spread.size() == 3, "and at full Amount it spreads again, the settings untouched");

        auto chance = slot ("chance");
        chance.mod.chance = 0.0f;
        chance.amount = 0.0f;
        MidiInsertRack thinning;
        thinning.prepare (blockSize);
        thinning.setSlots ({ chance });
        juce::MidiBuffer note;
        note.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        check (onsOf (run (thinning, note, 2)) == 1, "Amount 0 on Chance lets every note through");

        auto key = slot ("key");
        key.fx.transpose = 12;
        auto idle = MidiSlot::create ("key", "slot-key-idle");
        MidiInsertRack lights;
        lights.prepare (blockSize);
        lights.setSlots ({ idle, key });
        run (lights, note, 2);
        std::array<MidiInsertRack::ModuleActivity, MidiInsertRack::maxSlots> counts;
        const auto n = lights.moduleActivity (counts);
        check (n == 2 && counts[0].count == 0 && counts[1].count > 0,
               "the light counts only the module that changed something");
    }

    // -- strum --------------------------------------------------------------------------
    {
        auto strum = slot ("strum");
        strum.mod.strumBeats = 0.25;

        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ strum });

        // A chord arriving together, deliberately out of pitch order.
        juce::MidiBuffer chord;
        chord.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0);
        chord.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 1);
        chord.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 2);
        const auto events = run (rack, chord, 200);

        std::vector<int> order;
        for (const auto& event : events)
            if (event.on) order.push_back (event.note);
        check (order == std::vector<int> ({ 60, 64, 67 }),
               "the chord comes out low to high, whatever order the keys were hit in");

        // Spread means spread: the last note is genuinely later than the first.
        int firstBlock = -1, lastBlock = -1;
        for (const auto& event : events)
            if (event.on) { if (firstBlock < 0) firstBlock = event.block; lastBlock = event.block; }
        check (lastBlock > firstBlock, "and they are spread over time rather than stacked");

        // Downwards is the same notes, the other way round — the case arrival order alone
        // could never do, which is why the module collects before it deals.
        auto down = strum;
        down.mod.strumDown = true;
        MidiInsertRack downwards;
        downwards.prepare (blockSize);
        downwards.setSlots ({ down });
        juce::MidiBuffer again;
        again.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        again.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 1);
        again.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 2);
        std::vector<int> downOrder;
        for (const auto& event : run (downwards, again, 200))
            if (event.on) downOrder.push_back (event.note);
        check (downOrder == std::vector<int> ({ 67, 64, 60 }), "downwards strums high to low");

        // Guitar/harp patterns are actual deal orders, not labels on the same ramp.
        auto expressive = strum;
        expressive.mod.strumPattern = NoteModuleSettings::StrumPattern::outsideIn;
        expressive.mod.strumCurve = 1.0f;
        expressive.mod.strumVelocityRamp = -30;
        MidiInsertRack harp;
        harp.prepare (blockSize);
        harp.setSlots ({ expressive });
        juce::MidiBuffer four;
        four.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0);
        four.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 1);
        four.addEvent (juce::MidiMessage::noteOn (1, 72, (juce::uint8) 100), 2);
        four.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 3);
        std::vector<int> harpOrder, harpVelocity;
        for (const auto& event : run (harp, four, 200))
            if (event.on)
            {
                harpOrder.push_back (event.note);
                harpVelocity.push_back (event.velocity);
            }
        check (harpOrder == std::vector<int> ({ 60, 72, 64, 67 }),
               "outside-in plucks the outer strings first, then works inward");
        check (harpVelocity.size() == 4 && harpVelocity.front() == 100
                 && harpVelocity.back() == 70,
               "the dynamic sweep reaches its exact first and last velocities");

        // Delaying only the note-on silently shortens the later strings. Each release must
        // move by that string's own delay, retaining the duration that was played.
        MidiInsertRack durations;
        durations.prepare (blockSize);
        durations.setSlots ({ strum });
        juce::MidiBuffer shortChord;
        const int shortNotes[] { 60, 64, 67 };
        for (int i = 0; i < 3; ++i)
        {
            const auto note = shortNotes[i];
            shortChord.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), i);
            shortChord.addEvent (juce::MidiMessage::noteOff (1, note), 40 + i);
        }
        std::map<int, int> beganAt, endedAt;
        for (const auto& event : run (durations, shortChord, 200))
        {
            const auto absoluteSample = event.block * blockSize + event.sample;
            if (event.on) beganAt[event.note] = absoluteSample;
            else endedAt[event.note] = absoluteSample;
        }
        bool lengthsPreserved = beganAt.size() == 3 && endedAt.size() == 3;
        for (const auto& [note, began] : beganAt)
            lengthsPreserved = lengthsPreserved && std::abs (endedAt[note] - began - 40) <= 1;
        check (lengthsPreserved,
               "every string keeps the played note length after its staggered start");
    }

    // -- humanize -----------------------------------------------------------------------
    {
        auto humanize = slot ("humanize");
        humanize.mod.humanizeTimingBeats = 0.05;
        humanize.mod.humanizeVelocity = 20;

        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ humanize });

        // The same note, over and over: the point is that it does NOT come out identical.
        std::vector<int> velocities;
        std::vector<int> positions;
        Transport clock;
        clock.setTempo (120.0);
        for (int i = 0; i < 24; ++i)
        {
            juce::MidiBuffer input, out;
            input.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 64), 0);
            input.addEvent (juce::MidiMessage::noteOff (1, 60), 30);
            rack.process (input, out, clock.advance (blockSize, sampleRate), blockSize);
            const auto collect = [&velocities, &positions] (const juce::MidiBuffer& buffer)
            {
                for (const auto metadata : buffer)
                    if (metadata.getMessage().isNoteOn())
                    {
                        velocities.push_back ((int) metadata.getMessage().getVelocity());
                        positions.push_back (metadata.samplePosition);
                    }
            };
            collect (out);
            // The settle blocks count too. Humanize can only push a note LATER, so most of
            // them land in a block after the one they arrived in — reading only the first
            // block would measure the module's latency rather than its output.
            for (int settle = 0; settle < 3; ++settle)
            {
                juce::MidiBuffer none, tail;
                rack.process (none, tail, clock.advance (blockSize, sampleRate), blockSize);
                collect (tail);
            }
        }
        check (velocities.size() > 12, "the notes come through");
        check (std::set<int> (velocities.begin(), velocities.end()).size() > 3,
               "velocity varies rather than repeating one value");
        check (std::set<int> (positions.begin(), positions.end()).size() > 1,
               "and so does when they land");
        bool outOfBounds = false;
        for (const auto velocity : velocities)
            outOfBounds = outOfBounds || velocity < 44 || velocity > 84;
        check (! outOfBounds, "within the bounds asked for, never outside");

        auto constrained = slot ("humanize");
        constrained.mod.humanizeTimingBeats = 0.08;
        constrained.mod.humanizeGatePercent = 100;
        constrained.mod.humanizePreserveChords = true;
        constrained.mod.humanizeProtectBeats = true;
        MidiInsertRack musical;
        musical.prepare (blockSize);
        musical.setSlots ({ constrained });

        juce::MidiBuffer chord;
        chord.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), 0);
        chord.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 90), 0);
        chord.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 90), 0);
        chord.addEvent (juce::MidiMessage::noteOff (1, 60), 40);
        chord.addEvent (juce::MidiMessage::noteOff (1, 64), 40);
        chord.addEvent (juce::MidiMessage::noteOff (1, 67), 40);
        const auto protectedChord = run (musical, chord, 8);
        std::set<int> attackTimes;
        std::map<int, int> attackAt, releaseAt;
        for (const auto& event : protectedChord)
        {
            const auto absolute = event.block * blockSize + event.sample;
            if (event.on)
            {
                attackTimes.insert (absolute);
                attackAt[event.note] = absolute;
            }
            else
                releaseAt[event.note] = absolute;
        }
        check (attackTimes == std::set<int> { 0 },
               "beat protect keeps the downbeat exact and chord lock keeps its tones together");
        bool validGates = attackAt.size() == 3 && releaseAt.size() == 3;
        for (const auto& [note, attack] : attackAt)
            validGates = validGates && releaseAt[note] > attack;
        check (validGates, "gate variation never releases a chord tone before it sounds");

        auto variedGate = slot ("humanize");
        variedGate.mod.humanizeGatePercent = 100;
        MidiInsertRack gates;
        gates.prepare (blockSize);
        gates.setSlots ({ variedGate });
        juce::MidiBuffer notes;
        for (int i = 0; i < 12; ++i)
        {
            notes.addEvent (juce::MidiMessage::noteOn (1, 48 + i, (juce::uint8) 90), i * 8);
            notes.addEvent (juce::MidiMessage::noteOff (1, 48 + i), i * 8 + 4);
        }
        const auto gated = run (gates, notes, 4);
        attackAt.clear();
        releaseAt.clear();
        for (const auto& event : gated)
        {
            const auto absolute = event.block * blockSize + event.sample;
            (event.on ? attackAt : releaseAt)[event.note] = absolute;
        }
        std::set<int> gateLengths;
        for (const auto& [note, attack] : attackAt)
            if (releaseAt.count (note) != 0)
                gateLengths.insert (releaseAt[note] - attack);
        check (gateLengths.size() > 1,
               "gate humanizing produces bounded duration variation, not one fixed gate");
    }

    // -- chance -------------------------------------------------------------------------
    {
        auto chance = slot ("chance");
        chance.mod.chance = 0.0f;
        MidiInsertRack none;
        none.prepare (blockSize);
        none.setSlots ({ chance });
        juce::MidiBuffer input;
        input.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        input.addEvent (juce::MidiMessage::noteOff (1, 60), 20);
        const auto silent = run (none, input, 4);
        check (silent.empty(), "at zero chance nothing gets through — the note AND its note-off");

        chance.mod.chance = 1.0f;
        MidiInsertRack all;
        all.prepare (blockSize);
        all.setSlots ({ chance });
        juce::MidiBuffer again;
        again.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        again.addEvent (juce::MidiMessage::noteOff (1, 60), 20);
        check (run (all, again, 4).size() == 2, "and at full chance everything does");

        // The half that is easy to get wrong: rolling again on the note-off would let a
        // dropped note's OFF through, or a passed note's off be swallowed. Either is a stuck
        // note or a phantom one, so the decision is remembered, not repeated.
        chance.mod.chance = 0.5f;
        MidiInsertRack half;
        half.prepare (blockSize);
        half.setSlots ({ chance });
        std::vector<Event> everything;
        Transport clock;
        clock.setTempo (120.0);
        for (int i = 0; i < 200; ++i)
        {
            juce::MidiBuffer press, out;
            press.addEvent (juce::MidiMessage::noteOn (1, 60 + (i % 5), (juce::uint8) 100), 0);
            press.addEvent (juce::MidiMessage::noteOff (1, 60 + (i % 5)), 30);
            half.process (press, out, clock.advance (blockSize, sampleRate), blockSize);
            for (const auto metadata : out)
                if (metadata.getMessage().isNoteOnOrOff())
                    everything.push_back ({ i, metadata.samplePosition,
                                            metadata.getMessage().isNoteOn(),
                                            metadata.getMessage().getNoteNumber(), 0 });
        }
        check (! everything.empty() && (int) everything.size() < 400,
               "at half chance some get through and some do not");
        check (balanced (everything),
               "and every note that sounded stopped — the decision is remembered, not re-rolled");
    }

    // -- length -------------------------------------------------------------------------
    {
        auto length = slot ("length");
        length.mod.lengthBeats = 0.25;

        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ length });

        // Held far longer than the fixed length: the module's own note-off must win.
        juce::MidiBuffer input;
        input.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        Transport clock;
        clock.setTempo (120.0);
        std::vector<Event> events;
        for (int block = 0; block < 200; ++block)
        {
            juce::MidiBuffer out;
            rack.process (input, out, clock.advance (blockSize, sampleRate), blockSize);
            input.clear();
            if (block == 150)
                input.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            for (const auto metadata : out)
                if (metadata.getMessage().isNoteOnOrOff())
                    events.push_back ({ block, metadata.samplePosition,
                                        metadata.getMessage().isNoteOn(),
                                        metadata.getMessage().getNoteNumber(), 0 });
        }
        check (onsOf (events) == 1 && balanced (events), "one note, ended once");
        int offBlock = -1;
        for (const auto& event : events)
            if (! event.on) offBlock = event.block;
        check (offBlock >= 0 && offBlock < 150,
               "and it ended at the length asked for, not when the key came up");

        // Legato: a new note releases the last one, so only one thing sounds at a time.
        auto joined = slot ("length");
        joined.mod.legato = true;
        MidiInsertRack legato;
        legato.prepare (blockSize);
        legato.setSlots ({ joined });
        juce::MidiBuffer first;
        first.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        first.addEvent (juce::MidiMessage::noteOff (1, 60), 10);
        std::vector<Event> legatoEvents;
        Transport legatoClock;
        legatoClock.setTempo (120.0);
        for (int block = 0; block < 8; ++block)
        {
            juce::MidiBuffer out;
            legato.process (first, out, legatoClock.advance (blockSize, sampleRate), blockSize);
            first.clear();
            if (block == 2)
            {
                first.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
                first.addEvent (juce::MidiMessage::noteOff (1, 64), 10);
            }
            for (const auto metadata : out)
                if (metadata.getMessage().isNoteOnOrOff())
                    legatoEvents.push_back ({ block, metadata.samplePosition,
                                              metadata.getMessage().isNoteOn(),
                                              metadata.getMessage().getNoteNumber(), 0 });
        }
        int soundingAtOnce = 0, peak = 0;
        for (const auto& event : legatoEvents)
        {
            soundingAtOnce += event.on ? 1 : -1;
            peak = juce::jmax (peak, soundingAtOnce);
        }
        check (peak == 1, "legato joins notes rather than stacking them");

        juce::MidiBuffer panic;
        legato.allNotesOff (panic, 0);
        check (! panic.isEmpty(), "and what it is holding is released on panic");
    }

    // -- latch --------------------------------------------------------------------------
    {
        auto latch = slot ("latch");
        latch.mod.latchOn = true;

        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ latch });

        juce::MidiBuffer chord;
        chord.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        chord.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 1);
        chord.addEvent (juce::MidiMessage::noteOff (1, 60), 30);
        chord.addEvent (juce::MidiMessage::noteOff (1, 64), 31);
        const auto held = run (rack, chord, 4);
        check (onsOf (held) == 2, "the chord sounds");
        check (! balanced (held), "and keeps sounding after the keys came up — that is the feature");

        // A new phrase replaces it wholesale, which is what every hardware latch means.
        juce::MidiBuffer next;
        next.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0);
        juce::MidiBuffer out;
        Transport clock;
        clock.setTempo (120.0);
        rack.process (next, out, clock.advance (blockSize, sampleRate), blockSize);
        int offs = 0;
        for (const auto metadata : out)
            if (metadata.getMessage().isNoteOff())
                ++offs;
        check (offs == 2, "and the next phrase releases the whole of the last one first");

        juce::MidiBuffer panic;
        rack.allNotesOff (panic, 0);
        check (! panic.isEmpty(), "panic reaches what a latch is holding");
    }

    // -- the small modules' new options: echo feel/scale/floor/shorter, chance keeping the
    //    beat and dropping soft notes first, length at most/at least, latch add/toggle/pedal.
    {
        // Feeds `script` (block -> messages) through a rack and records every note event. The
        // transport is parked, so block b starts at b * 256 / 48000 * 2 beats (~0.0107 beat).
        const auto play = [] (MidiInsertRack& rack, const std::map<int, juce::MidiBuffer>& script, int blocks)
        {
            Transport clock;
            clock.setTempo (120.0);
            std::vector<Event> events;
            for (int block = 0; block < blocks; ++block)
            {
                juce::MidiBuffer out;
                const auto found = script.find (block);
                rack.process (found != script.end() ? found->second : juce::MidiBuffer(), out,
                              clock.advance (blockSize, sampleRate), blockSize);
                for (const auto metadata : out)
                {
                    const auto message = metadata.getMessage();
                    if (message.isNoteOnOrOff())
                        events.push_back ({ block, metadata.samplePosition, message.isNoteOn(),
                                            message.getNoteNumber(), message.getVelocity() });
                }
            }
            return events;
        };
        const auto rackOf = [] (const MidiSlot& s)
        {
            auto rack = std::make_unique<MidiInsertRack>();
            rack->prepare (blockSize);
            rack->setSlots ({ s });
            return rack;
        };
        const auto on  = [] (int note, int velocity = 100) { return juce::MidiMessage::noteOn (1, note, (juce::uint8) velocity); };
        const auto off = [] (int note) { return juce::MidiMessage::noteOff (1, note); };
        const auto buffer = [] (std::initializer_list<juce::MidiMessage> messages)
        {
            juce::MidiBuffer b;
            for (const auto& m : messages)
                b.addEvent (m, 0);
            return b;
        };

        auto echo = slot ("echo");
        echo.mod.echoRepeats = 2;
        echo.mod.echoStepBeats = 0.5;
        echo.mod.echoFeel = "dotted";
        auto events = play (*rackOf (echo), { { 0, buffer ({ on (60), off (60) }) } }, 200);
        std::vector<int> onBlocks;
        for (const auto& e : events) if (e.on) onBlocks.push_back (e.block);
        check (onBlocks.size() == 3 && onBlocks[1] == 70 && onBlocks[2] == 140,
               "a dotted echo repeats every three sixteenths");

        echo.mod.echoFeel = "straight";
        echo.mod.echoTranspose = 2;
        echo.mod.echoScaleClimb = true;
        echo.fx.scaleType = "major";
        echo.fx.scaleRoot = 0;
        std::vector<int> climbed;
        for (const auto& e : play (*rackOf (echo), { { 0, buffer ({ on (60), off (60) }) } }, 120))
            if (e.on) climbed.push_back (e.note);
        check (climbed == std::vector<int> ({ 60, 64, 67 }), "climbing in the scale goes C, E, G, not C, D, E");

        echo.mod.echoTranspose = 0;
        echo.mod.echoScaleClimb = false;
        echo.mod.echoRepeats = 3;
        echo.mod.echoFeedback = 0.1f;
        echo.mod.echoFloor = 40;
        std::vector<int> loudness;
        for (const auto& e : play (*rackOf (echo), { { 0, buffer ({ on (60), off (60) }) } }, 200))
            if (e.on) loudness.push_back (e.velocity);
        check (loudness == std::vector<int> ({ 100, 40, 40, 40 }), "repeats stop getting quieter at the floor");

        echo.mod.echoFeedback = 0.7f;
        echo.mod.echoFloor = 1;
        echo.mod.echoRepeats = 2;
        echo.mod.echoShorter = true;
        std::map<int, int> began, lasted;
        for (const auto& e : play (*rackOf (echo), { { 0, buffer ({ on (60), off (60) }) } }, 200))
        {
            if (e.on) began[(int) began.size()] = e.block;
            else if ((int) lasted.size() < (int) began.size()) lasted[(int) lasted.size()] = e.block - began[(int) lasted.size()];
        }
        check (lasted.size() == 3 && lasted[2] < lasted[1], "each repeat is shorter than the one before");

        auto chance = slot ("chance");
        chance.mod.chance = 0.0f;
        chance.mod.chanceKeepDownbeats = true;
        std::vector<int> kept;
        for (const auto& e : play (*rackOf (chance), { { 0, buffer ({ on (60), off (60) }) },
                                                        { 20, buffer ({ on (62), off (62) }) },
                                                        { 94, buffer ({ on (64), off (64) }) } }, 100))
            if (e.on) kept.push_back (e.note);
        check (kept == std::vector<int> ({ 60, 64 }), "at no chance, only the notes on the beat get through");

        chance.mod.chance = 0.5f;
        chance.mod.chanceKeepDownbeats = false;
        chance.mod.chanceSoftFirst = true;
        auto weightedRack = rackOf (chance);
        int soft = 0, loud = 0;
        for (int i = 0; i < 400; ++i)
        {
            const auto velocity = i % 2 == 0 ? 10 : 127;
            for (const auto& e : play (*weightedRack, { { 0, buffer ({ on (60, velocity), off (60) }) } }, 1))
                if (e.on) (velocity == 10 ? soft : loud) += 1;
        }
        check (loud > soft + 60, "soft notes drop first: loud ones get through far more often");

        auto length = slot ("length");
        length.mod.lengthBeats = 0.25;
        length.mod.lengthMode = "at most";
        auto endOf = [&] (const MidiSlot& s, int releaseBlock)
        {
            int end = -1;
            for (const auto& e : play (*rackOf (s), { { 0, buffer ({ on (60) }) }, { releaseBlock, buffer ({ off (60) }) } }, 120))
                if (! e.on) end = end < 0 ? e.block : -2;   // -2: more than one off
            return end;
        };
        check (endOf (length, 10) == 10, "at most: a short note ends where you let go");
        check (endOf (length, 60) == 23, "and a long one is cut at the length, with one off only");
        length.mod.lengthMode = "at least";
        check (endOf (length, 5) == 23, "at least: a tap rings on to the length");
        check (endOf (length, 60) == 60, "and a longer note ends as played");

        auto latch = slot ("latch");
        latch.mod.latchOn = true;
        latch.mod.latchMode = "add";
        events = play (*rackOf (latch), { { 0, buffer ({ on (60), on (64), off (60), off (64) }) },
                                          { 5, buffer ({ on (67), off (67) }) } }, 10);
        check (onsOf (events) == 3 && ! balanced (events) && [&] { for (auto& e : events) if (! e.on) return false; return true; }(),
               "add: a new phrase joins what is held instead of replacing it");

        latch.mod.latchMode = "toggle";
        events = play (*rackOf (latch), { { 0, buffer ({ on (60), on (64), off (60), off (64) }) },
                                          { 5, buffer ({ on (64), off (64) }) } }, 10);
        check (onsOf (events) == 2 && events.back().note == 64 && ! events.back().on,
               "toggle: playing a held note again lets go of just that note");

        latch.mod.latchMode = "replace";
        latch.mod.latchPedalRelease = true;
        auto pedalRack = rackOf (latch);
        juce::MidiBuffer pedal;
        pedal.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0);
        events = play (*pedalRack, { { 0, buffer ({ on (60), off (60) }) }, { 5, pedal } }, 10);
        check (balanced (events), "the pedal lets go of everything held");

        NoteModuleSettings saved;
        saved.echoFeel = "triplet";
        saved.echoScaleClimb = true;
        saved.echoShorter = true;
        saved.echoFloor = 33;
        saved.chanceKeepDownbeats = true;
        saved.chanceSoftFirst = true;
        saved.lengthMode = "at least";
        saved.latchMode = "toggle";
        saved.latchPedalRelease = true;
        NoteModuleSettings restored;
        noteModuleFromVar (noteModuleToVar (saved), restored);
        check (restored.echoFeel == "triplet" && restored.echoScaleClimb && restored.echoShorter
                 && restored.echoFloor == 33 && restored.chanceKeepDownbeats && restored.chanceSoftFirst
                 && restored.lengthMode == "at least" && restored.latchMode == "toggle"
                 && restored.latchPedalRelease,
               "the small modules' new options survive the trip");
    }

    // Retyping a slot must release what the old module was holding — the same rule the arp
    // and the chorder already answer to, now with several more ways to break it.
    {
        auto latch = slot ("latch");
        latch.mod.latchOn = true;
        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ latch });

        juce::MidiBuffer chord, out;
        chord.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        chord.addEvent (juce::MidiMessage::noteOff (1, 60), 20);
        Transport clock;
        clock.setTempo (120.0);
        rack.process (chord, out, clock.advance (blockSize, sampleRate), blockSize);

        rack.setSlots ({ slot ("chance") });      // same id, different type
        juce::MidiBuffer after, flushed;
        rack.process (after, flushed, clock.advance (blockSize, sampleRate), blockSize);
        bool released = false;
        for (const auto metadata : flushed)
            if (metadata.getMessage().isNoteOff() && metadata.getMessage().getNoteNumber() == 60)
                released = true;
        check (released, "retyping a slot releases what the old module was holding");
    }
}

void testMicrotuning()
{
    std::cout << "\nScala and MIDI Tuning Standard" << std::endl;

    Microtuning tuning;
    juce::String error;
    check (scalaTuningFromText (R"SCL(! a comment
Five-limit triad scale
3
5/4
3/2 ! comments may trail values
2/1
)SCL", "five-limit.scl", tuning, error),
           "a Scala scale parses ratios, inline comments and its implicit 1/1");
    check (tuning.enabled && tuning.name == "Five-limit triad scale"
             && tuning.sourceName == "five-limit.scl" && tuning.degreesCents.size() == 4,
           "the imported scale keeps its identity and declared degrees");
    check (std::abs ((tunedMidiPitch (tuning, 61) - tunedMidiPitch (tuning, 60))
                       * 100.0 - 386.3137139) < 0.001,
           "a 5/4 degree becomes its exact cents interval");
    check (std::abs (tunedMidiPitch (tuning, tuning.referenceMidiNote) - 69.0) < 0.000001,
           "A4 at 440 Hz remains the absolute reference pitch");

    Microtuning refused;
    check (! scalaTuningFromText ("Broken\n2\n100.0\n", "broken.scl", refused, error)
             && error.isNotEmpty(),
           "a truncated Scala table is refused with a useful error");

    const auto messages = mtsSingleNoteTuningMessages (tuning);
    check (messages.size() == 2, "a full 128-key MTS table splits at the 127-entry count limit");
    if (messages.size() == 2)
    {
        const auto& first = messages.getReference (0);
        const auto* data = first.getSysExData();
        check (first.isSysEx() && first.getSysExDataSize() == 6 + 127 * 4
                 && data[0] == 0x7f && data[1] == 0x7f
                 && data[2] == 0x08 && data[3] == 0x02
                 && data[4] == 0 && data[5] == 127,
               "the first message is a universal real-time single-note tuning change");
        const auto& last = messages.getReference (1);
        const auto* lastData = last.getSysExData();
        check (last.getSysExDataSize() == 10 && lastData[5] == 1 && lastData[6] == 127,
               "the second message carries the final MIDI key");
    }
}

void testMpeTransformer()
{
    std::cout << "\nMPE expression transformer" << std::endl;

    {
        NoteModuleSettings settings;
        settings.mpeEnabled = true;
        settings.mpeInput = "poly aftertouch";
        settings.mpeOutput = "mpe";
        settings.mpeOutputAxis = "pressure";
        settings.mpeMemberFirst = 2;
        settings.mpeMemberLast = 3;

        MpeTransformerEngine transformer;
        transformer.setSettings (settings);
        juce::MidiBuffer input, output;
        input.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        input.addEvent (juce::MidiMessage::aftertouchChange (1, 60, 96), 10);
        input.addEvent (juce::MidiMessage::noteOff (1, 60), 20);
        transformer.process (input, output);

        bool began = false, expressed = false, ended = false;
        for (const auto metadata : output)
        {
            const auto message = metadata.getMessage();
            began = began || (message.isNoteOn() && message.getChannel() == 2
                              && message.getNoteNumber() == 60);
            expressed = expressed || (message.isChannelPressure() && message.getChannel() == 2
                                      && message.getChannelPressureValue() == 96);
            ended = ended || (message.isNoteOff() && message.getChannel() == 2
                              && message.getNoteNumber() == 60);
        }
        check (began && expressed && ended,
               "poly aftertouch becomes per-note MPE pressure on the allocated member channel");
    }

    {
        NoteModuleSettings settings;
        settings.mpeEnabled = true;
        settings.mpeInput = "mpe";
        settings.mpeInputAxis = "pressure";
        settings.mpeOutput = "poly aftertouch";
        settings.mpeOutputChannel = 1;

        MpeTransformerEngine transformer;
        transformer.setSettings (settings);
        juce::MidiBuffer input, output;
        input.addEvent (juce::MidiMessage::noteOn (4, 64, (juce::uint8) 90), 0);
        input.addEvent (juce::MidiMessage::channelPressureChange (4, 80), 8);
        input.addEvent (juce::MidiMessage::noteOff (4, 64), 16);
        transformer.process (input, output);

        bool began = false, expressed = false, ended = false;
        for (const auto metadata : output)
        {
            const auto message = metadata.getMessage();
            began = began || (message.isNoteOn() && message.getChannel() == 1
                              && message.getNoteNumber() == 64);
            expressed = expressed || (message.isAftertouch() && message.getChannel() == 1
                                      && message.getNoteNumber() == 64
                                      && message.getAfterTouchValue() == 80);
            ended = ended || (message.isNoteOff() && message.getChannel() == 1
                              && message.getNoteNumber() == 64);
        }
        check (began && expressed && ended,
               "MPE pressure becomes poly aftertouch and the note returns on the base channel");
    }

    {
        NoteModuleSettings settings;
        settings.mpeEnabled = true;
        settings.mpeInput = "cc";
        settings.mpeInputCc = 1;
        settings.mpeOutput = "mpe";
        settings.mpeOutputAxis = "timbre";
        settings.mpeMemberFirst = 2;
        settings.mpeMemberLast = 4;

        MpeTransformerEngine transformer;
        transformer.setSettings (settings);
        juce::MidiBuffer input, output;
        input.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        input.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 1);
        input.addEvent (juce::MidiMessage::controllerEvent (1, 1, 70), 20);
        transformer.process (input, output);

        std::set<int> expressionChannels;
        for (const auto metadata : output)
        {
            const auto message = metadata.getMessage();
            if (metadata.samplePosition == 20 && message.isController()
                && message.getControllerNumber() == 74 && message.getControllerValue() == 70)
                expressionChannels.insert (message.getChannel());
        }
        check (expressionChannels == std::set<int> ({ 2, 3 }),
               "a global CC can fan out as MPE timbre to every sounding member channel");
    }

    {
        NoteModuleSettings settings;
        settings.mpeEnabled = true;
        settings.mpeInput = "mpe";
        settings.mpeInputAxis = "pressure";
        settings.mpeOutput = "cc";
        settings.mpeOutputCc = 11;
        settings.mpeOutputChannel = 1;
        settings.mpeCollapse = "highest";

        MpeTransformerEngine transformer;
        transformer.setSettings (settings);
        juce::MidiBuffer input, output;
        input.addEvent (juce::MidiMessage::noteOn (2, 60, (juce::uint8) 100), 0);
        input.addEvent (juce::MidiMessage::noteOn (3, 64, (juce::uint8) 100), 1);
        input.addEvent (juce::MidiMessage::channelPressureChange (2, 40), 10);
        input.addEvent (juce::MidiMessage::channelPressureChange (3, 90), 20);
        transformer.process (input, output);

        std::vector<int> values;
        for (const auto metadata : output)
        {
            const auto message = metadata.getMessage();
            if (message.isController() && message.getControllerNumber() == 11)
                values.push_back (message.getControllerValue());
        }
        check (values == std::vector<int> ({ 40, 90 }),
               "the explicit highest rule collapses per-note MPE into one CC predictably");
    }

    {
        NoteModuleSettings settings;
        settings.mpeEnabled = true;
        settings.mpeInput = "poly aftertouch";
        settings.mpeOutput = "mpe";
        settings.mpeMemberFirst = 2;
        settings.mpeMemberLast = 2;

        MpeTransformerEngine transformer;
        transformer.setSettings (settings);
        juce::MidiBuffer input, output;
        input.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        input.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 1);
        transformer.process (input, output);

        std::vector<std::pair<bool, int>> notes;
        for (const auto metadata : output)
        {
            const auto message = metadata.getMessage();
            if (message.isNoteOnOrOff())
                notes.emplace_back (message.isNoteOn(), message.getNoteNumber());
        }
        check (notes == std::vector<std::pair<bool, int>> ({ { true, 60 }, { false, 60 },
                                                             { true, 64 } }),
               "member-channel exhaustion releases the oldest voice before reusing its channel");
    }

    {
        NoteModuleSettings cfg;
        cfg.mpeEnabled = true;
        cfg.mpeInput = "mpe";
        cfg.mpeOutput = "channel pressure";
        cfg.mpeOutputChannel = 5;
        cfg.mpeMemberFirst = 2;
        cfg.mpeMemberLast = 8;
        MpeTransformerEngine transform;
        transform.setSettings (cfg);
        juce::MidiBuffer input, output;
        input.addEvent (juce::MidiMessage::noteOn (16, 60, (juce::uint8) 100), 1);
        input.addEvent (juce::MidiMessage::noteOn (16, 64, (juce::uint8) 100), 2);
        transform.process (input, output);
        bool transparent = output.getNumEvents() == 2;
        for (auto e : output) transparent &= e.getMessage().isNoteOn() && e.getMessage().getChannel() == 16;
        check (transparent, "a second instrument outside the MPE zone keeps its polyphony and channel");

        input.clear();
        input.addEvent (juce::MidiMessage::noteOn (2, 67, (juce::uint8) 100), 0);
        input.addEvent (juce::MidiMessage::noteOn (3, 67, (juce::uint8) 90), 1);
        input.addEvent (juce::MidiMessage::noteOff (2, 67), 2);
        input.addEvent (juce::MidiMessage::noteOff (3, 67), 3);
        transform.process (input, output);
        std::vector<int> noteEdges;
        for (auto e : output) if (e.getMessage().isNoteOnOrOff()) noteEdges.push_back (e.samplePosition);
        check (noteEdges == std::vector<int> ({0, 3}),
               "two MPE fingers collapsed to the same pitch sound until both release it");
    }

    {
        NoteModuleSettings cfg;
        cfg.mpeEnabled = true;
        cfg.mpeInput = "cc";
        cfg.mpeInputCc = 11;
        cfg.mpeOutput = "mpe";
        cfg.mpeOutputAxis = "timbre";
        MpeTransformerEngine transform;
        transform.setSettings (cfg);
        juce::MidiBuffer input, output;
        input.addEvent (juce::MidiMessage::controllerEvent (1, 11, 96), 0);
        input.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 1);
        input.addEvent (juce::MidiMessage::noteOn (4, 64, (juce::uint8) 100), 2);
        input.addEvent (juce::MidiMessage::controllerEvent (1, 11, 23), 3);
        transform.process (input, output);
        bool inherited = false, crossed = false;
        for (auto e : output) if (auto m = e.getMessage(); m.isControllerOfType (74))
        {
            inherited |= e.samplePosition == 1 && m.getControllerValue() == 96;
            crossed |= e.samplePosition == 3 && m.getChannel() == 3;
        }
        check (inherited, "a new MPE finger inherits the input channel's current expression pedal");
        check (!crossed, "moving one input channel's expression pedal leaves other channels' fingers alone");
    }

    {
        NoteModuleSettings cfg;
        cfg.mpeEnabled = true;
        cfg.mpeInput = "poly aftertouch";
        cfg.mpeOutput = "mpe";
        cfg.mpeMemberFirst = cfg.mpeMemberLast = 2;
        MpeTransformerEngine transform;
        transform.setSettings (cfg);
        juce::MidiBuffer input, output;
        input.addEvent (juce::MidiMessage::noteOn (2, 60, (juce::uint8) 90), 0);
        input.addEvent (juce::MidiMessage::noteOn (3, 60, (juce::uint8) 100), 1);
        input.addEvent (juce::MidiMessage::noteOff (2, 60), 2);
        input.addEvent (juce::MidiMessage::noteOff (3, 60), 3);
        transform.process (input, output);
        std::vector<int> releases;
        for (auto e : output) if (e.getMessage().isNoteOff()) releases.push_back (e.samplePosition);
        check (releases == std::vector<int> ({1, 3}),
               "releasing a stolen MPE voice cannot silence the new owner of its member channel");
    }

    {
        NoteModuleSettings cfg;
        cfg.mpeEnabled = true;
        cfg.mpeInput = "poly aftertouch";
        cfg.mpeOutput = "cc";
        cfg.mpeCollapse = "average";
        cfg.mpeOutputCc = 11;
        MpeTransformerEngine transform;
        transform.setSettings (cfg);
        juce::MidiBuffer input, output;
        input.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), 0);
        input.addEvent (juce::MidiMessage::aftertouchChange (1, 60, 100), 1);
        input.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 2);
        transform.process (input, output);
        bool meanChanged = false;
        for (auto e : output)
            meanChanged |= e.samplePosition == 2 && e.getMessage().isControllerOfType (11)
                                                 && e.getMessage().getControllerValue() == 50;
        check (meanChanged, "adding a finger immediately updates the mean pressure of the chord");
        output.clear();
        transform.allNotesOff (output, 0);
        bool reset = false;
        for (auto e : output)
            reset |= e.getMessage().isControllerOfType (11) && e.getMessage().getControllerValue() == 0;
        check (reset, "flushing the expression insert returns its aggregate controller to rest");
    }

    {
        auto slot = MidiSlot::create ("mpe", "mpe-bypass");
        slot.mod.mpeEnabled = true;
        slot.mod.mpeInput = "poly aftertouch";
        slot.mod.mpeOutput = "mpe";
        MidiInsertRack rack;
        rack.prepare (blockSize);
        rack.setSlots ({ slot });

        Transport clock;
        juce::MidiBuffer held, sound;
        held.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0);
        rack.process (held, sound, clock.advance (blockSize, sampleRate), blockSize);

        slot.bypassed = true;
        rack.setSlots ({ slot });
        juce::MidiBuffer empty, release;
        rack.process (empty, release, clock.advance (blockSize, sampleRate), blockSize);
        bool ended = false;
        for (const auto metadata : release)
            ended = ended || (metadata.getMessage().isNoteOff()
                              && metadata.getMessage().getNoteNumber() == 67);
        check (ended, "bypassing the transformer while a note is held emits its owed note-off");
    }
}

void testArticulationManager()
{
    std::cout << "\narticulation manager" << std::endl;

    ArticulationManagerEngine manager;
    manager.setPartInputChannel (2);

    juce::MidiBuffer input, playable, actions;
    input.addEvent (juce::MidiMessage::noteOn (2, 12, (juce::uint8) 100), 0);
    manager.process (input, playable, actions);
    check (playable.getNumEvents() == 1 && actions.isEmpty(),
           "an empty articulation manager is a transparent wire");

    auto slot = MidiSlot::create ("articulation", "articulations");
    slot.mod.articulationEnabled = true;
    NoteModuleSettings::Articulation keyswitch;
    keyswitch.articulationId = "legato";
    keyswitch.name = "Legato";
    keyswitch.triggerNote = 12;
    keyswitch.keyswitchNote = 24;
    keyswitch.keyswitchVelocity = 77;
    keyswitch.outputChannel = 4;
    slot.mod.articulations.add (keyswitch);
    manager.setSlots ({ slot });

    input.clear();
    input.addEvent (juce::MidiMessage::noteOn (2, 12, (juce::uint8) 100), 3);
    input.addEvent (juce::MidiMessage::noteOff (2, 12), 9);
    input.addEvent (juce::MidiMessage::noteOn (2, 60, (juce::uint8) 90), 12);
    manager.process (input, playable, actions);
    check (playable.getNumEvents() == 1 && firstMessage (playable).isNoteOn()
             && firstMessage (playable).getNoteNumber() == 60,
           "a trigger is consumed in both directions while ordinary notes keep playing");
    std::vector<juce::MidiMessage> keyMessages;
    for (const auto metadata : actions)
        keyMessages.push_back (metadata.getMessage());
    check (keyMessages.size() == 2 && keyMessages[0].isNoteOn()
             && keyMessages[0].getChannel() == 4 && keyMessages[0].getNoteNumber() == 24
             && (int) keyMessages[0].getVelocity() == 77 && keyMessages[1].isNoteOff(),
           "a mapped key emits a bounded keyswitch press and release on its output channel");

    input.clear();
    input.addEvent (juce::MidiMessage::noteOn (1, 12, (juce::uint8) 100), 0);
    manager.process (input, playable, actions);
    check (playable.getNumEvents() == 1 && actions.isEmpty(),
           "an inherited trigger channel follows the part's MIDI channel");

    auto& mapped = slot.mod.articulations.getReference (0);
    mapped.triggerNote = 13;
    mapped.triggerChannel = 0;
    mapped.type = "program change";
    mapped.outputChannel = 0;
    mapped.bankMsb = 3;
    mapped.bankLsb = 9;
    mapped.program = 16;
    manager.setSlots ({ slot });
    input.clear();
    input.addEvent (juce::MidiMessage::noteOn (2, 13, (juce::uint8) 100), 0);
    manager.process (input, playable, actions);
    std::vector<juce::MidiMessage> programMessages;
    for (const auto metadata : actions)
        programMessages.push_back (metadata.getMessage());
    check (programMessages.size() == 3
             && programMessages[0].isController() && programMessages[0].getControllerNumber() == 0
             && programMessages[0].getControllerValue() == 3
             && programMessages[1].isController() && programMessages[1].getControllerNumber() == 32
             && programMessages[1].getControllerValue() == 9
             && programMessages[2].isProgramChange() && programMessages[2].getProgramChangeNumber() == 16
             && programMessages[2].getChannel() == 2,
           "bank MSB and LSB precede program change, on the trigger channel when output is same");

    mapped.triggerNote = 14;
    mapped.type = "cc";
    mapped.outputChannel = 6;
    mapped.controller = 58;
    mapped.controllerValue = 91;
    manager.setSlots ({ slot });
    input.clear();
    input.addEvent (juce::MidiMessage::noteOn (2, 14, (juce::uint8) 100), 0);
    manager.process (input, playable, actions);
    const auto cc = firstMessage (actions);
    check (actions.getNumEvents() == 1 && cc.isController() && cc.getChannel() == 6
             && cc.getControllerNumber() == 58 && cc.getControllerValue() == 91,
           "an articulation can select a library through a CC value");

    slot.bypassed = true;
    manager.setSlots ({ slot });
    manager.process (input, playable, actions);
    check (playable.getNumEvents() == 1 && actions.isEmpty(),
           "bypassing an articulation map restores the trigger note unchanged");

    ArticulationManagerEngine remapped;
    input.clear();
    input.addEvent (juce::MidiMessage::noteOn (2, 14, (juce::uint8) 80), 0);
    remapped.process (input, playable, actions);
    slot.bypassed = false;
    remapped.setSlots ({slot});
    input.clear();
    input.addEvent (juce::MidiMessage::noteOff (2, 14), 7);
    remapped.process (input, playable, actions);
    check (playable.getNumEvents() == 1 && firstMessage (playable).isNoteOff(),
           "adding a trigger to a held playable key still releases the instrument");
    input.clear();
    input.addEvent (juce::MidiMessage::noteOn (2, 14, (juce::uint8) 80), 0);
    remapped.process (input, playable, actions);
    remapped.setSlots ({});
    input.clear();
    input.addEvent (juce::MidiMessage::noteOff (2, 14), 7);
    remapped.process (input, playable, actions);
    check (playable.isEmpty(), "a removed articulation consumes the release of its own trigger");

    auto full = slot;
    full.mod.articulations.clearQuick();
    for (int i = 0; i < ArticulationManagerEngine::maxArticulations; ++i)
    {
        auto entry = keyswitch;
        entry.triggerNote = 32 + i;
        entry.articulationId = juce::String (i);
        full.mod.articulations.add (entry);
    }
    remapped.setSlots ({full, slot});
    input.clear();
    input.addEvent (juce::MidiMessage::noteOn (2, 14, (juce::uint8) 80), 0);
    remapped.process (input, playable, actions);
    check (playable.isEmpty() && actions.getNumEvents() == 1 && firstMessage (actions).isController(),
           "a full articulation map leaves the following slot's map playable");

    // Reapply the same mapping while repeatedly triggering a note. At every
    // instant the complete map should handle the key and consume its release.
    input.addEvent (juce::MidiMessage::noteOff (2, 14), 1);
    ArticulationManagerEngine concurrent;
    const juce::Array<MidiSlot> map {slot, full};
    concurrent.setSlots (map);
    concurrent.process (input, playable, actions);
    std::atomic<bool> running {true};
    std::thread writer ([&] { while (running.load()) concurrent.setSlots (map); });
    bool alwaysMapped = true;
    for (int i = 0; i < 20000 && alwaysMapped; ++i)
    {
        concurrent.process (input, playable, actions);
        alwaysMapped = playable.isEmpty() && actions.getNumEvents() == 1;
    }
    running.store (false);
    writer.join();
    check (alwaysMapped, "publishing an unchanged map never leaks an articulation trigger");
}

void testPerformanceReplayMidi()
{
    std::cout << "\nperformance replay: sample-timed universal MIDI" << std::endl;

    PerformanceEngine engine;
    engine.prepare (sampleRate, blockSize, 1);
    check (engine.scheduleReplayMidi (juce::MidiMessage::noteOn (3, 64, (juce::uint8) 101), 300),
           "a channel-voice event enters the bounded replay queue");

    juce::MidiBuffer input;
    engine.processBlock (blockSize, input);
    check (input.isEmpty(), "a future replay event does not arrive a block early");

    input.clear();
    engine.processBlock (blockSize, input);
    bool found = false;
    for (const auto metadata : input)
        found = found || (metadata.samplePosition == 44
                          && metadata.getMessage().isNoteOn()
                          && metadata.getMessage().getChannel() == 3
                          && metadata.getMessage().getNoteNumber() == 64
                          && (int) metadata.getMessage().getVelocity() == 101);
    check (found, "replay MIDI lands at its exact sample offset at the universal inlet");
    check (! engine.hasReplayMidiPending(), "the replay queue reports empty after delivery");

    check (engine.scheduleReplayMidi (juce::MidiMessage::noteOff (3, 64), 2000),
           "a second event can be scheduled");
    engine.clearReplayMidi();
    input.clear();
    engine.processBlock (blockSize, input);
    check (input.isEmpty() && ! engine.hasReplayMidiPending(),
           "cancelling a replay invalidates future MIDI without touching live input");
}

void testHeldNoteBoundaries()
{
    using Msg = juce::MidiMessage;
    const auto press = [] (int key) { return Msg::noteOn (1, key, (juce::uint8) 100); };
    juce::MidiBuffer input, output;
    MidiInsertRack rack;
    rack.prepare (128);
    auto octave = MidiSlot::create ("transpose", "octave");
    auto fifth = MidiSlot::create ("transpose", "fifth");
    octave.fx.transpose = 12;
    fifth.fx.transpose = 7;
    rack.setSlots ({octave, fifth});
    input.addEvent (press (60), 0);
    rack.process (input, output, {}, 128);
    check (firstMessage (output).getNoteNumber() == 79, "the two inserts sound MIDI note 79");
    rack.setSlots ({fifth});
    input.clear();
    rack.process (input, output, {}, 128);
    check (output.getNumEvents() == 1 && firstMessage (output).isNoteOff()
           && firstMessage (output).getNoteNumber() == 79, "removing the first insert releases the final output pitch");

    conspire::host::PartMidiFilterCore filter;
    conspire::host::PartMidiRules rules;
    rules.transpose = 12;
    filter.setRules (rules);
    input.addEvent (press (60), 0);
    filter.process (input, output);
    rules.transpose = 0;
    filter.setRules (rules);
    input.clear();
    input.addEvent (Msg::aftertouchChange (1,60,100), 0);
    filter.process (input, output);
    check (firstMessage (output).isAftertouch() && firstMessage (output).getNoteNumber() == 72,
           "poly pressure follows the sounding voice across a transpose edit");

    conspire::host::RecentPlay recent;
    recent.add (1, press (60));
    recent.add (1.1, press (60));
    recent.add (1.2, Msg::noteOff (1,60));
    const auto phrase = recent.phrase (4, 1, 4);
    check (phrase.size() == 4 && phrase.getLast().message.isNoteOff() && phrase.getLast().beat == 4,
           "overlapping strikes receive individual releases including the phrase boundary");

    for (int pedal : {64,66,69})
    {
        juce::MidiMessageSequence seq;
        seq.addEvent (press (60));
        seq.addEvent (Msg::controllerEvent (1,pedal,127), 0.1);
        seq.addEvent (Msg::noteOff (1,60), 0.2);
        seq.addEvent (Msg::controllerEvent (1,pedal,0), 0.9);
        seq.updateMatchedPairs();
        auto region = std::make_unique<MidiBackingRegion>();
        region->seconds = 0.5;
        region->appendTrack (seq, 0, 0.5);
        MidiBackingPlayer player;
        player.select (std::move (region));
        Transport::BlockTime playing {};
        playing.playing = true;
        output.clear();
        player.render (output, playing, 600, 1000, false, true);
        bool released = false;
        for (const auto e : output)
            released |= e.samplePosition == 500 && e.getMessage().isControllerOfType (pedal)
                        && e.getMessage().getControllerValue() == 0;
        check (released, "backing boundary releases hold controller " + juce::String (pedal));
        if (pedal == 64)
        {
            MidiBackingRegion trim;
            trim.appendTrack (seq, 0.5, 1);
            check (trim.events.size() == 4 && trim.events[0].isSustainPedalOn()
                   && trim.events[1].isNoteOn() && trim.events[2].isNoteOff()
                   && trim.events[3].isSustainPedalOff(), "trim reconstructs the ringing chord under the held pedal");
        }
    }

    for (const bool cutSound : { false, true })
    {
        juce::MidiMessageSequence seq;
        seq.addEvent (press (60));
        seq.addEvent (cutSound ? Msg::allSoundOff (1) : Msg::allNotesOff (1), 0.1);
        seq.addEvent (Msg::channelPressureChange (1, 44), 0.2);
        seq.addEvent (press (62), 0.3); // no explicit release in this file
        seq.addEvent (Msg::noteOff (1,60), 1);
        seq.updateMatchedPairs();
        MidiBackingRegion trimmed;
        trimmed.appendTrack (seq, 0.5, 0.9);
        check (trimmed.events.size() == 2 && trimmed.events[0].isChannelPressure()
               && trimmed.events[0].getChannelPressureValue() == 44 && trimmed.events[1].isNoteOn()
               && trimmed.events[1].getNoteNumber() == 62,
               "trim restores pressure and the surviving open key after "
               + juce::String (cutSound ? "All Sound Off" : "All Notes Off"));
    }

    juce::MidiMessageSequence banks;
    banks.addEvent (Msg::controllerEvent (1, 0, 4));
    banks.addEvent (Msg::programChange (1, 12), 1);
    banks.addEvent (Msg::controllerEvent (1, 0, 7), 2);
    banks.addEvent (Msg::controllerEvent (2, 32, 9), 2);
    MidiBackingRegion recalled;
    recalled.appendTrack (banks, 3, 4);
    check (recalled.events.size() == 4 && recalled.events[0].isControllerOfType (0)
           && recalled.events[0].getControllerValue() == 4 && recalled.events[1].isProgramChange()
           && recalled.events[1].getProgramChangeNumber() == 12 && recalled.events[2].getControllerValue() == 7
           && recalled.events[3].isControllerOfType (32) && recalled.events[3].getChannel() == 2,
           "trim recalls a partial active bank before its program and preserves later pending banks");
    NoteModuleSettings settings;
    settings.mpeEnabled = true;
    settings.mpeInput = "cc";
    settings.mpeOutput = "mpe";
    MpeTransformerEngine transformer;
    transformer.setSettings (settings);
    input.clear();
    input.addEvent (press (60), 0);
    input.addEvent (Msg::allNotesOff (1), 1);
    input.addEvent (Msg::controllerEvent (1,settings.mpeInputCc,100), 2);
    transformer.process (input, output);
    bool releasedMember = false, stale = false;
    for (const auto e : output)
    {
        releasedMember |= e.getMessage().isNoteOff() && e.getMessage().getChannel() == 2;
        stale |= e.samplePosition == 2;
    }
    check (releasedMember && ! stale, "All Notes Off releases the MPE member and ends expression routing");
    for (const auto mode : {"highest", "average"})
    {
        settings.mpeCollapse = mode;
        settings.mpeInput = "poly aftertouch";
        settings.mpeOutput = "cc";
        transformer.setSettings (settings);
        input.clear();
        input.addEvent (press (60), 0);
        input.addEvent (press (64), 1);
        input.addEvent (Msg::aftertouchChange (1,60,100), 2);
        input.addEvent (Msg::aftertouchChange (1,64,30), 3);
        input.addEvent (Msg::noteOff (1,60), 4);
        input.addEvent (Msg::noteOff (1,64), 5);
        transformer.process (input, output);
        bool lower = false, zero = false;
        for (const auto e : output)
            if (e.getMessage().isControllerOfType (settings.mpeOutputCc))
            {
                lower |= e.samplePosition == 4 && e.getMessage().getControllerValue() == 30;
                zero |= e.samplePosition == 5 && e.getMessage().getControllerValue() == 0;
            }
        check (lower && zero, juce::String (mode) + " pressure follows the remaining voices");
    }

    PerformanceEngine engine;
    engine.prepare (1000, 128, 1);
    juce::MidiMessageSequence audition;
    audition.addEvent (press (60), 0.02);
    audition.addEvent (Msg::noteOff (1,60), 0.42);
    engine.setAuditionPhrase (audition);
    for (int block = 0; block < 4; ++block)
    {
        input.clear();
        engine.processBlock (128, input);
        if (block == 0 || block == 3)
            check (input.getNumEvents() == 1 && (*input.begin()).samplePosition == (block == 0 ? 20 : 36)
                   && firstMessage (input).isNoteOn() == (block == 0), "audition event lands at its scheduled sample");
        else check (input.isEmpty(), "audition holds the note through intermediate blocks");
    }
    engine.setAuditionPhrase (audition);
    input.clear();
    engine.processBlock (128, input);
    engine.setAuditionPhrase ({});
    input.clear();
    engine.processBlock (128, input);
    check (input.getNumEvents() == 1 && firstMessage (input).isNoteOff(), "cancelling an audition releases its sounding key");
}

int main()
{
    testHeldNoteBoundaries();
    std::cout << "Performance engine tests" << std::endl;

    testTransport();
    testRetrospectiveMidiJournal();
    testExternalClock();
    testHostSync();
    testBuildTiming();
    testCompileAndPlay();
    testHeldFillSystem();
    testSwingRatchetsTiesMicrotiming();
    testProbabilityAndConditions();
    testPolymeterAndEuclid();
    testNoOrphanNotes();
    testLaunchQuantizeAndScenes();
    testFrozenMidiUsesPostFxStaging();
    testParameterLanesAndGlide();
    testLineSteeringAndSlide();
    testFollowActions();
    testSceneVariations();
    testGestureLibrary();
    testSongSwapWhilePlaying();
    testArpeggiator();
    testMidiFxChain();
    testMidiInsertRack();
    testNoteModules();
    testScalesAndSerialization();
    testMicrotuning();
    testMpeTransformer();
    testArticulationManager();
    testPerformanceReplayMidi();

    std::cout << (failures == 0 ? "\nALL PASSED" : "\nFAILURES: " + std::to_string (failures))
              << std::endl;
    return failures == 0 ? 0 : 1;
}
