// Drive the real two-slot bridge without a process, timers or scheduler assumptions.
#include "PluginWorkerBlockBridge.h"
#include <cstdio>
#include <cstdlib>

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
}
