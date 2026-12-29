// Drive the real two-slot bridge without a process, timers or scheduler assumptions.
#include "PluginWorkerBlockBridge.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace conspire::host::plugin_worker;

static void check (bool ok, const char* what)
{
    if (! ok)
    {
        std::fprintf (stderr, "FAILED: %s\n", what);
        std::exit (1);
    }
}

int main()
{
    alignas (DataPlaneHeader) std::byte memory[4096];
    auto plane = DataPlaneView::initialise (memory, sizeof memory, { 4, 1, 1, 4, 64 }, 1);
    check (bool (plane), "mapping");
    PluginWorkerBlockBridge bridge (plane, false);
    bridge.setPipelineLatency (4);
    float samples[4] {};
    float* channel = samples;
    cr::MidiEvents midi (8, 64);
    std::span<const ParameterEvent> parameters;
    bridge.prepareParameterHistory (4);
    int lateCalls = 0;
    int wakes = 0;
    auto process = [&] (bool signalled = false) {
        std::fill_n (samples, 4, float (wakes + 1));
        return bridge.process ({ &channel, 1, 4 }, midi, parameters, {}, [=] { return signalled; },
                               [&] { ++wakes; return true; },
                               [&] (const PluginWorkerBlockBridge::Result& late) {
                                   ++lateCalls;
                                   const auto events = plane.slotForSequence (late.renderedSequence).outputParameterCapacity();
                                   check (late.renderedSequence == 2 && late.outputParameterEvents == 2
                                          && events[0].normalizedValue == 0.5f, "late editor value");
                                   check (events[1].normalizedValue == 0.75f && events[1].flags == parameterGestureEnd,
                                          "retain release without undoing newer host write");
                               });
    };
    auto complete = [&] (std::uint64_t sequence, BlockStatus status = BlockStatus::processed) {
        auto block = plane.slotForSequence (sequence);
        std::fill_n (block.outputChannel (0), 4, 100.0 + sequence);
        check (block.finishOutput (sequence, 0, status), "worker completion");
        plane.getHeader()->latestOutputSequence.store (sequence);
    };

    check (process().publishedSequence == 1, "prime");
    check (process().fallbackUsed, "second callback arrives immediately");
    for (int i = 0; i < 8; ++i)
    {
        const ParameterEvent change { 3, 2, 0.75f };
        if (i == 0)
        {
            midi.add (1, 0x80, 60, 0);
            parameters = { &change, 1 };
        }
        auto result = process();
        parameters = {};
        check (! result.workerFailed && result.fallbackUsed, "burst must not restart worker");
        check (samples[0] == 0 && wakes == 2, "silence without publishing into a busy slot");
        check (plane.slotForSequence (1).inputChannel (0)[0] == 1, "preserve input");
    }

    // Both notifications can collapse into one. The worker takes the latest input only.
    auto second = plane.slotForSequence (2);
    second.outputParameterCapacity()[0] = { 1, 0, 0.5f };
    second.outputParameterCapacity()[1] = { 3, 0, 0.1f, parameterGestureEnd };
    second.getHeader()->outputParameterEvents = 2;
    complete (2);
    auto resumed = process (true);
    check (resumed.publishedSequence == 3 && ! resumed.workerOutputUsed && samples[0] == 0,
           "recover without replaying a stale output");
    auto next = plane.slotForSequence (3);
    check (next.getHeader()->inputParameterEvents == 1 && next.inputParameterCapacity()[0].sampleOffset == 0
           && next.inputParameterCapacity()[0].normalizedValue == 0.75f, "deferred parameter");
    check (next.getHeader()->inputMidiBytes == 11, "deferred note off");
    next.outputParameterCapacity()[0] = { 1, 0, 0.9f };
    next.getHeader()->outputParameterEvents = 1;
    complete (3);
    check (process (true).workerOutputUsed && samples[0] == 103, "next output on time");
    // A worker can finish each block just after the poll, in time for
    // slot reuse but too late for rendering. This used to trip missedDeadline.
    for (unsigned i = 4; i < 12; ++i)
    {
        auto late = process();
        check (! late.workerFailed && late.fallbackUsed && late.publishedSequence == i + 1,
               "consecutive missed deadlines are recoverable");
        complete (i);
    }
    check (lateCalls == 1, "late list once, no replay of on-time list");
    complete (12, BlockStatus::processorException);
    check (process (true).workerFailed, "processor exceptions still fail");

    PluginWorkerBlockBridge dead (plane, false);
    dead.notifyWorkerExit();
    const auto gone = dead.process ({ &channel, 1, 4 }, midi, [] { return false; }, [] { return true; });
    check (gone.workerFailed && gone.publishedSequence == 0
           && gone.failureReason == PluginWorkerBlockBridge::FailureReason::workerExited
           && dead.takeFailure() && ! dead.takeFailure(), "confirmed exit fails on next callback exactly once");

    // A stopped device makes no calls. With continuous audio, a stalled
    // worker gets two seconds at the current stream rate, even with full slots.
    alignas (DataPlaneHeader) std::byte stalledMemory[4096];
    auto stalledPlane = DataPlaneView::initialise (stalledMemory, sizeof stalledMemory, { 4, 1, 1, 4, 64 }, 1);
    PluginWorkerBlockBridge stalled (stalledPlane, false);
    stalled.setPipelineLatency (4, 8000.0);
    auto tick = [&] {
        return stalled.process ({ &channel, 1, 4 }, midi, [] { return false; }, [] { return true; });
    };
    check (tick().publishedSequence == 1, "prime stalled worker");
    for (int i = 0; i < 3999; ++i)
        check (! tick().workerFailed, "no early timeout");
    check (stalledPlane.slotForSequence (2).finishOutput (2, 0), "worker catches up");
    stalledPlane.getHeader()->latestOutputSequence.store (2);
    check (tick().publishedSequence == 3, "progress resets timeout");
    for (int i = 0; i < 3999; ++i)
        check (! tick().workerFailed, "fresh two-second budget after progress");
    const auto hung = tick();
    check (hung.workerFailed && hung.failureReason == PluginWorkerBlockBridge::FailureReason::missedDeadline,
           "two seconds of audio without a completion trips the worker");

    // The plug-in's own MIDI, and when some of it is lost. A dropped block is reported in the
    // callback that plays its place in the queue, after what was queued before it has gone out,
    // so a note-on ahead of it is let go with the rest. A late block is never played.
    std::vector<int> notesOut;
    auto send = [&] (DataPlaneView& onPlane, std::uint64_t sequence, bool on, int note, int time = 0) {
        cr::MidiEvents sent (1, 3);
        if (on) sent.noteOn (time, 1, note, 100); else sent.noteOff (time, 1, note);
        auto block = onPlane.slotForSequence (sequence);
        const auto encoded = encodeMidi (sent, block.outputMidiCapacity());
        check (block.finishOutput (sequence, encoded.bytes), "plug-in block");
        onPlane.getHeader()->latestOutputSequence.store (sequence);
    };
    auto play = [&] (PluginWorkerBlockBridge& bridgeToUse, bool signalled, int frames = 4) {
        midi.clear();
        bridgeToUse.process ({ &channel, 1, frames }, midi, [=] { return signalled; }, [] { return true; });
        for (const auto event : bridgeToUse.producedMidi())
            notesOut.push_back (event.isNoteOn() ? event.note() : -event.note());
        return bridgeToUse.producedMidiLost();
    };
    auto heard = [&] (int note) { return std::find (notesOut.begin(), notesOut.end(), note) != notesOut.end(); };

    alignas (DataPlaneHeader) std::byte ownMemory[4096];
    auto ownPlane = DataPlaneView::initialise (ownMemory, sizeof ownMemory, { 4, 1, 1, 4, 64 }, 1);
    PluginWorkerBlockBridge own (ownPlane, false);
    own.setPipelineLatency (4);
    check (! play (own, false), "publish 1");
    send (ownPlane, 1, true, 60);
    check (! play (own, true) && notesOut == std::vector<int> { 60 }, "the plug-in's note-on");
    check (play (own, false), "block 2 not back: lost");
    send (ownPlane, 2, false, 60);  // the note-off, too late
    send (ownPlane, 3, true, 62);
    check (! play (own, true) && ! heard (-60) && heard (62), "a late note-off is never played");
    // Block 4 is not back, and the next publication finds both slots the worker's: the skip
    // drops block 5 too, and throws its output away when it does come back.
    check (play (own, false), "block 4 not back: lost");
    check (play (own, false), "skipped: block 5 lost");
    send (ownPlane, 4, false, 62);
    send (ownPlane, 5, true, 64);
    check (! play (own, true), "the silence after a skip loses nothing more");
    send (ownPlane, 6, true, 66);
    check (! play (own, true) && heard (66) && ! heard (64) && ! heard (-62),
           "nothing from a dropped block is replayed");

    // Smaller host blocks leave part of a block in the queue. A note-on at its end goes out
    // before the loss behind it is reported.
    notesOut.clear();
    alignas (DataPlaneHeader) std::byte shiftMemory[4096];
    auto shiftPlane = DataPlaneView::initialise (shiftMemory, sizeof shiftMemory, { 4, 1, 1, 4, 64 }, 1);
    PluginWorkerBlockBridge shift (shiftPlane, false);
    shift.setPipelineLatency (4);
    play (shift, false);
    send (shiftPlane, 1, true, 70, 3);
    check (! play (shift, true, 2) && notesOut.empty(), "half of block 1");
    check (! play (shift, false, 2) && notesOut == std::vector<int> { 70 },
           "block 2 not back: the note-on queued ahead of it goes out first");
    send (shiftPlane, 2, false, 70);
    check (play (shift, false, 2) && notesOut == std::vector<int> { 70 }, "then the loss");
}
