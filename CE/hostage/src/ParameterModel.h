#pragma once

#include "HostTypes.h"
#include "HostForward.h"
#include "ProcessorListener.h"

#include <cr/Parameter.h>
#include <cr/Processor.h>
#include <cr/RackModel.h>

#include <atomic>
#include <set>

// ParameterModel — Hostage's authoritative parameter layer.
//
// Everything that will ever address a plug-in parameter — the Web UI now, hardware pages and
// macros and automation later — goes through the records here instead of inventing its own
// addressing. Two ideas, kept deliberately small (baseline §18.4.3):
//
// THE DESCRIPTOR is per plug-in-class parameter and stable across sessions. Its definitionId
// is the plug-in's own parameter ID where one exists (the old framework's hosted VST3 parameters
// carried theirs; ported: a parameter that knows it derives from HostedParameter), and "#<index>"
// only as the fallback for plug-ins that expose nothing better.
// Display names are metadata, never identity. Duplicate IDs — they happen in the wild — are
// made unique by suffixing the index, and the collision is recorded as a warning instead of
// silently letting two parameters answer to one address.
//
// THE SYNC is the plug-in→CONspire half of the bidirectional path (§18.4.5). Vendor editors
// and automation report through a processor listener (ported: ProcessorListener, in
// ProcessorListener.h; it was the old framework's), and those callbacks may arrive on the
// audio thread — so the listener only marks WHICH parameter changed, into a fixed lock-free
// FIFO, and never reads values, formats text, allocates or locks. The controlling thread
// drains the marks and reads the CURRENT value per parameter — later than the callback saw,
// which is exactly right: coalescing to the freshest value is the point. A burst that
// overflows the FIFO degrades to "treat every parameter as changed", which costs one full
// snapshot and loses nothing.

namespace conspire::host
{

struct ParameterDescriptor
{
    std::string definitionId;    // stable address half: the plug-in's paramID, or "#<index>"
    int index = 0;               // native index in this processor, the plug-in-facing identity
    std::string name;
    std::string label;           // unit text, e.g. "Hz" — empty for most
    std::string group;           // " / "-joined group path where the plug-in exposes one
    float defaultValue = 0.0f;   // normalized
    int numSteps = 0;
    bool discrete = false;
    bool boolean = false;
    bool automatable = true;
    bool metaParameter = false;
};

struct ParameterInventory
{
    std::vector<ParameterDescriptor> descriptors;
    StringList warnings;

    const ParameterDescriptor* find (const std::string& definitionId) const
    {
        for (const auto& d : descriptors)
            if (d.definitionId == definitionId)
                return &d;
        // Older isolated workers exposed their parameters to the rack only as #index.
        if (txt::startsWith (definitionId, '#'))
        {
            const int index = txt::intValue (txt::substring (definitionId, 1));
            if (index>=0 && definitionId=="#"+std::to_string(index))
                for(const auto& descriptor:descriptors)
                    if(descriptor.index==index) return &descriptor;
        }
        return nullptr;
    }
};

enum class SwapMatchKind { none, guess, alias, exact };
struct SwapMatch
{
    SwapMatchKind kind = SwapMatchKind::none;
    std::string definitionId;
};
SwapMatch suggestSwapParameter(const ParameterDescriptor& oldParameter, const ParameterInventory& replacement);

/** Walks a live processor's host-visible parameters into descriptors. (ported: the parameters
    are the processor's when it is also a cr::ParameterOwner; a processor that is not has none.) */
ParameterInventory describeParameters (cr::Processor& processor);

/** The automatic first pass (baseline §18.5.7): a useful initial set of pages straight from
    the registry, before anyone authors anything. Includes clearly named, automatable
    parameters; excludes meta parameters and anything whose id needed a fallback or a
    collision suffix (the "#" cases — a page slot deserves a real identity). The plug-in's
    own group hierarchy survives: one run of pages per group in first-appearance order,
    chunked by `slotsPerPage`, named after the group. Pages come back marked generated and
    stamped with the part whose registry produced them, so regeneration replaces exactly
    these and never a user-authored page. */
std::vector<ControlPage> generateControlPages (const std::string& partId,
                                               const std::string& pluginCeId,
                                               const std::string& pluginName,
                                               const ParameterInventory& inventory,
                                               int slotsPerPage = 8);

class PartParameterSync final : private ProcessorListener
{
public:
    PartParameterSync (std::string partIdToUse, cr::Processor& processorToWatch)
        : partId (std::move (partIdToUse)), processor (processorToWatch),
          // ported: a processor that cannot be listened to never reports a change; drain()
          // then only ever reports an overflow nobody caused, which is none.
          listenable (dynamic_cast<ListenableProcessor*> (&processorToWatch))
    {
        if (listenable != nullptr) listenable->addListener (this);
    }

    ~PartParameterSync() override
    {
        if (listenable != nullptr) listenable->removeListener (this);
    }

    PartParameterSync (const PartParameterSync&) = delete;
    PartParameterSync& operator= (const PartParameterSync&) = delete;

    struct Gesture { int index; bool begin; };

    // The page follows every change. Only edits go to modulation, recording
    // and learn. A batch without individual gestures is usually a preset.
    const std::set<int>& edits() const noexcept { return edited; }
    bool countsAsTouch (int index) const
    {
        return edited.contains (index) && (edited.size() == 1 || bracketed.contains (index));
    }

    /** Controlling thread only. Collects the coalesced changed indices and the gesture
        boundaries since the last drain; returns true when anything arrived. On overflow
        every parameter index counts as changed. */
    bool drain (std::set<int>& changedIndices, std::vector<Gesture>& gestures)
    {
        bool any = false;

        // A processor that gathers its changes rather than calling back as they happen (the
        // worker proxy) hands them over now, on this thread, into the FIFO read below.
        if (listenable != nullptr)
            listenable->deliverPendingChanges();

        if (overflowed.exchange (false))
        {
            auto* owner = dynamic_cast<cr::ParameterOwner*> (&processor);
            const int count = owner != nullptr ? (int) owner->getParameters().size() : 0;
            for (int i = 0; i < count; ++i)
                changedIndices.insert (i);
            any = ! changedIndices.empty();
        }

        for (;;)
        {
            // ported: the old framework's lock-free FIFO, ours now: one writer, one reader.
            const auto read = readIndex.load (std::memory_order_relaxed);
            if (read == writeIndex.load (std::memory_order_acquire))
                break;

            const auto event = events[(size_t) read];
            readIndex.store ((read + 1) % capacity, std::memory_order_release);
            if (event.kind == valueChanged) changedIndices.insert (event.index);
            else                            gestures.push_back ({ event.index, event.kind == gestureBegan });
            any = true;
        }

        bracketed = held;
        for (const auto& gesture : gestures)
        {
            if (gesture.begin)
            {
                held.insert (gesture.index);
                bracketed.insert (gesture.index);
            }
            else held.erase (gesture.index);
        }
        edited = changedIndices;
        for (const auto index : playback)
        {
            edited.erase (index);
            changedIndices.insert (index);
        }
        any = any || ! playback.empty();
        playback.clear();
        // Merge text refreshes only after edits and touches have been classified.
        // A late answer can arrive with the next hand edit of the same knob.
        changedIndices.insert (labels.begin(), labels.end());
        any = any || ! labels.empty();
        labels.clear();
        return any;
    }

    /** Controlling thread only. True once when the plug-in has announced, since the last
        call, that its program list changed — the old framework forwarded a VST3's
        notifyProgramListChange and restartComponent as a "program changed" detail. A plug-in
        that fills its program names in after its bank loads announces exactly this, and the
        library that ingested the names at load time has to look again. */
    bool takeProgramsChanged()                            { return programsChanged.exchange (false); }

    const std::string partId;

private:
    enum Kind : int { valueChanged = 0, gestureBegan = 1, gestureEnded = 2 };

    // May run on the audio thread: marks only, no reads, no allocation, no locks.
    void push (int index, Kind kind)
    {
        const auto write = writeIndex.load (std::memory_order_relaxed);
        const auto next = (write + 1) % capacity;
        if (next == readIndex.load (std::memory_order_acquire))
        {
            overflowed.store (true, std::memory_order_relaxed);
            return;
        }
        events[(size_t) write] = { index, kind };
        writeIndex.store (next, std::memory_order_release);
    }

    // Only called during deliverPendingChanges. Bypass the fixed listener
    // FIFO so a dense playback pass cannot overflow it into a bank of edits.
    void processorParameterPlayback (cr::Processor*, int index) override
    {
        playback.insert (index);
    }

    void processorParameterLabelChanged (cr::Processor*, int index) override
    {
        labels.insert (index);
    }

    std::set<int> labels, playback, edited, held, bracketed;
    void processorParameterChanged (cr::Processor*, int index, float) override
    {
        push (index, valueChanged);
    }

    void processorParameterChangeGestureBegin (cr::Processor*, int index) override
    {
        push (index, gestureBegan);
    }

    void processorParameterChangeGestureEnd (cr::Processor*, int index) override
    {
        push (index, gestureEnded);
    }

    void processorChanged (cr::Processor*, const ChangeDetails& details) override
    {
        if (details.programChanged)
            programsChanged.store (true, std::memory_order_relaxed);
    }

    struct Event { int index; int kind; };

    cr::Processor& processor;
    ListenableProcessor* const listenable;
    static constexpr int capacity = 1024;
    std::atomic<int> readIndex { 0 }, writeIndex { 0 };
    Event events[capacity] = {};
    std::atomic<bool> overflowed { false };
    std::atomic<bool> programsChanged { false };
};

} // namespace conspire::host
