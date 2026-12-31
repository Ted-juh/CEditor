// Engine.h — the rack's audio engine underneath RackHost (private to cr_rack).
//
// Units are the persistent pieces that make sound (a fader, an insert, an instrument, a part's
// MIDI filter); they keep their state across routing changes. A Plan is one complete routing:
// the units in the order they run, which channel of which unit sums into which channel of
// which, and the delays that line parallel paths up. Plans are built on the main thread, never
// changed after, and handed to the audio thread through one atomic pointer.

#pragma once

#include <cr/LayerRouter.h>
#include <cr/MidiFilter.h>
#include <cr/Processor.h>
#include <cr/RackHost.h>
#include <cr/Stages.h>
#include <cr/Taps.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace cr::engine
{

/** True when every sample in the block is a number: none is NaN or infinite. It reads the bits
    (an exponent of all ones), so it holds whatever the compiler assumes about floating point. */
inline bool allFinite (const AudioBlock& audio) noexcept
{
    bool bad = false;
    for (int c = 0; c < audio.channels(); ++c)
    {
        const float* samples = audio.channel (c);
        for (int i = 0; i < audio.frames(); ++i)
        {
            std::uint32_t bits;
            std::memcpy (&bits, samples + i, sizeof (bits));
            bad = bad || (bits & 0x7f800000u) == 0x7f800000u;
        }
    }
    return ! bad;
}

struct Unit
{
    virtual ~Unit() = default;
    virtual int ins() const { return 2; }
    virtual int outs() const { return 2; }
    virtual int latency() const { return 0; }
    virtual void prepare (double sampleRate, int maxFrames) { (void) sampleRate; (void) maxFrames; }
    /** The block holds max(ins, outs) channels: input in, output out. */
    virtual void run (const AudioBlock& audio, const MidiEvents* midiIn) noexcept = 0;
    virtual const MidiEvents* midiOut() const { return nullptr; }
    /** Main thread, on a prepared unit, while it may be playing: asks a hosted processor for its
        latency again (a plug-in may change it after prepare: a lookahead switched on, say). */
    virtual void rereadLatency() {}

    /** Main thread: prepares a unit that is new, or that the rack re-prepared since (the
        generation moves on every RackHost::prepare, which runs with the audio stopped). */
    void prepareOnce (double sampleRate, int maxFrames, unsigned generation)
    {
        if (generation == preparedGeneration) return;
        prepare (sampleRate, maxFrames);
        preparedGeneration = generation;
    }

private:
    unsigned preparedGeneration = 0;
};

struct GainUnit final : Unit
{
    explicit GainUnit (GainStage::Options options = {}) : stage (options) {}
    void prepare (double rate, int) override { stage.prepare (rate); }
    void run (const AudioBlock& audio, const MidiEvents*) noexcept override { stage.process (audio); }
    GainStage stage;
};

struct DuckerUnit final : Unit
{
    int ins() const override { return 4; }
    void prepare (double rate, int) override { ducker.prepare (rate); }
    void run (const AudioBlock& audio, const MidiEvents*) noexcept override { ducker.process (audio); }
    Ducker ducker;
};

/** The head of a part's MIDI path: the layer router's private list for a grouped part, or
    whatever feeds it (the keyboard, another part's chain output), through the zone filter, plus
    MIDI the main thread queued for this part. Its output is also the part's chain output. */
struct PartMidiUnit final : Unit
{
    PartMidiUnit()
    {
        out.reserve (1024, 1024 * 3);
        input.reserve (1024, 1024 * 3);
        queued.reserve (1024, 16384);
    }
    int ins() const override  { return 0; }
    int outs() const override { return 0; }
    void prepare (double rate, int maxFrames) override
    {
        const int events = std::max (1024, maxFrames * 4);
        out.reserve (events, events * 3);
        input.reserve (events, events * 3);
        if (stage != nullptr) stage->prepare (rate, maxFrames);
    }

    /** Main thread: MIDI for the next block (a tuning table, a program change). All of it or
        none: false when it does not all fit (a SysEx longer than the list holds), and then
        nothing of it is sent, so a caller told "not sent" can send it again whole. */
    bool queue (const MidiEvents& messages)
    {
        while (queueBusy.test_and_set (std::memory_order_acquire)) {}
        const bool fitted = queued.size() + messages.size() <= queued.capacity()
                         && queued.bytesUsed() + messages.bytesUsed() <= queued.byteCapacity()
                         && queued.addAll (messages, 0);
        queueBusy.clear (std::memory_order_release);
        return fitted;
    }

    void run (const AudioBlock& audio, const MidiEvents* midiIn) noexcept override
    {
        const auto index = partIndex.load();
        const auto* layers = router.load (std::memory_order_acquire);
        const MidiEvents& in = layers != nullptr && layers->routesPart (index) ? layers->outputFor (index)
                             : midiIn != nullptr ? *midiIn : empty;
        if (stage != nullptr)
        {
            // The stage reads the input before the zone (articulation triggers), on a copy.
            input.clear();
            input.addAll (in, 0);
            stage->processInput (input, audio.frames());
            filter.process (input, out);
        }
        else
            filter.process (in, out);
        if (! queueBusy.test_and_set (std::memory_order_acquire))
        {
            for (const auto event : queued) out.add (0, event.data, event.size);
            queued.clear();
            queueBusy.clear (std::memory_order_release);
        }
        if (stage != nullptr) stage->process (out, audio.frames());
    }
    const MidiEvents* midiOut() const override { return &out; }

    PartMidiFilter filter;
    /** The performance system's share of the part's MIDI: set before the unit joins a plan,
        never changed after (a new stage is a new unit). */
    std::shared_ptr<PartMidiStage> stage;
    std::atomic<int> partIndex { -1 };
    // Set by the main thread after the unit may already be in a plan the audio thread plays.
    std::atomic<const LayerRouter*> router { nullptr };

private:
    MidiEvents out, queued, input;
    const MidiEvents empty;
    std::atomic_flag queueBusy = ATOMIC_FLAG_INIT;
};

/** An audition player as a unit: no inputs, a stereo output. */
struct PlayerUnit final : Unit
{
    int ins() const override { return 0; }
    void prepare (double rate, int) override { player.prepare (rate); }
    void run (const AudioBlock& audio, const MidiEvents*) noexcept override { player.process (audio); }
    AuditionPlayer player;
};

/** A hosted processor behind a guard: anything it throws takes it out of the sound and is
    reported once to the main thread. */
struct ProcessorUnit : Unit
{
    explicit ProcessorUnit (std::unique_ptr<Processor> p) : processor (std::move (p))
    {
        guarded ([&] { inputCount = std::max (0, processor->inputChannels());
                       outputCount = std::max (0, processor->outputChannels()); });
        midi.reserve (2048, 2048 * 3);
    }

    int ins() const override     { return inputCount; }
    int outs() const override    { return outputCount; }
    int latency() const override { return latencySamples.load (std::memory_order_relaxed); }

    void rereadLatency() override
    {
        const int before = latencySamples.load (std::memory_order_relaxed);
        int now = before;
        guarded ([&] { now = std::max (0, processor->latency()); });
        if (now == before) return;
        latencyChanged (now);
        latencySamples.store (now, std::memory_order_relaxed);
    }

    template <typename Fn> void guarded (Fn&& fn) noexcept
    {
        if (disabled.load (std::memory_order_acquire)) return;
        try { fn(); } catch (...) { trip(); }
    }

    void trip() noexcept
    {
        disabled.store (true, std::memory_order_release);
        failed.store (true, std::memory_order_release);
    }

    bool isDisabled() const noexcept { return disabled.load (std::memory_order_acquire); }
    bool takeFailure() noexcept      { return failed.exchange (false, std::memory_order_acq_rel); }
    Processor* available() const noexcept { return isDisabled() ? nullptr : processor.get(); }

    void prepareProcessor (double rate, int maxFrames)
    {
        const int events = std::max (2048, maxFrames * 8);
        midi.reserve (events, events * 3);
        guarded ([&] { processor->prepare (rate, maxFrames); latencySamples = std::max (0, processor->latency()); });
    }

    void releaseProcessor() { guarded ([&] { processor->release(); }); }

    std::unique_ptr<Processor> processor;
    int inputCount = 0, outputCount = 0;
    // Written on the main thread (prepare, rereadLatency), which plans by it.
    std::atomic<int> latencySamples { 0 };
    std::atomic<bool> disabled { false }, failed { false };
    MidiEvents midi;

protected:
    /** Main thread: the processor's latency is about to become `samples`. */
    virtual void latencyChanged (int samples) { (void) samples; }
};

struct InstrumentUnit final : ProcessorUnit
{
    explicit InstrumentUnit (std::unique_ptr<Processor> p) : ProcessorUnit (std::move (p))
    {
        guarded ([&] { emitsMidi = processor->producesMidi(); });
        produced.reserve (2048, 2048 * 3);
    }
    void prepare (double rate, int maxFrames) override
    {
        prepareProcessor (rate, maxFrames);
        const int events = std::max (2048, maxFrames * 8);
        produced.reserve (events, events * 3);
    }
    void run (const AudioBlock& audio, const MidiEvents* midiIn) noexcept override
    {
        produced.clear();
        // A processor that is out of the sound sends no releases of its own: say so, and the
        // part's plug-in MIDI output lets go of what it was left holding.
        if (isDisabled()) { audio.clear(); if (emitsMidi) produced.markLost(); return; }
        midi.clear();
        if (midiIn != nullptr) midi.addAll (*midiIn);
        try { auto block = audio; processor->process (block, midi); }
        catch (...) { trip(); audio.clear(); if (emitsMidi) produced.markLost(); return; }
        if (processor->processFailed()) { trip(); audio.clear(); if (emitsMidi) produced.markLost(); return; }
        // One sample that is not a number would stay in every filter and smoother after this
        // unit: the block is silence instead, and the plug-in plays on when it has recovered.
        if (! allFinite (audio)) audio.clear();
        if (emitsMidi)
        {
            const auto* own = processor->producedMidi();
            produced.addAll (own != nullptr ? *own : midi);
            if (processor->producedMidiLost()) produced.markLost();
        }
    }
    /** Only what the plug-in itself sent: never the MIDI it was fed (the part's plug-in MIDI
        output reads this). */
    const MidiEvents* midiOut() const override { return &produced; }

    bool emitsMidi = false;

private:
    MidiEvents produced;
};

/** An insert: bypass with a 5 ms crossfade, a wet/dry mix, the dry path delayed by the
    effect's latency, its tail let out after bypass, and on failure either the dry signal or
    silence (fail silent). */
struct EffectUnit final : ProcessorUnit
{
    using ProcessorUnit::ProcessorUnit;

    void setFailSilent (bool silent) noexcept { failSilent.store (silent); }
    void setWet (float wet) noexcept          { requestedWet.store (wet); }
    void setBypass (bool bypass, bool initial = false) noexcept
    {
        if (bypass && ! initial) readTail();   // its settings may have made it longer since it was prepared
        requestedBypass.store (bypass);
        if (initial) wetFeed = bypass ? 0.0 : 1.0;
    }

    void prepare (double rate, int maxFrames) override
    {
        prepareProcessor (rate, maxFrames);
        const int channels = std::max (1, std::max (ins(), outs()));
        dry.allocate (channels, std::max (1, maxFrames));
        wetFeed = requestedBypass.load() ? 0.0 : 1.0;
        wetLevel = requestedWet.load();
        feedStep = 1.0 / std::max (1.0, rate * .005);
        tailRate = rate;
        readTail();
        remainingTail = 0;
        const int delay = std::max (1, latency());
        dryDelay.allocate (channels, delay);
        delayIndex = 0;
        dryLatency = latency();
        delayChannels = channels;
        delayPending.store (false, std::memory_order_release);
        bypassMix.allocate (channels, std::max (1, maxFrames));
        gains.assign ((size_t) std::max (1, maxFrames), 0.0);
    }

    void run (const AudioBlock& audio, const MidiEvents* midiIn) noexcept override
    {
        midi.clear();
        if (midiIn != nullptr) midi.addAll (*midiIn);
        const int frames = audio.frames();
        const bool bypass = requestedBypass.load();
        const bool dryOnFailure = (bypass || ! failSilent.load (std::memory_order_relaxed)) && frames <= dry.frames();
        if (dryOnFailure)
            for (int c = 0; c < std::min (audio.channels(), dry.channels()); ++c)
                std::copy (audio.channel (c), audio.channel (c) + frames, dry.channel (c));

        // A latency the plug-in changed while playing: the main thread made the dry delay for it.
        if (delayPending.load (std::memory_order_acquire) && ! handoverBusy.test_and_set (std::memory_order_acquire))
        {
            if (delayPending.exchange (false, std::memory_order_acq_rel))
            {
                std::swap (dryDelay, pendingDelay);
                dryLatency = pendingLatency;
                delayIndex = 0;
            }
            handoverBusy.clear (std::memory_order_release);
        }
        const int lat = dryLatency;
        if (bypass && wetFeed == 0 && remainingTail == 0 && lat == 0)
            return;
        const double targetWet = requestedWet.load();
        const auto tail = tailSamples.load (std::memory_order_relaxed);
        const bool mix = (bypass || wetFeed < 1 || targetWet < 1 || wetLevel < 1 || lat > 0)
                         && frames <= bypassMix.frames() && ! isDisabled();
        bool processWet = true;
        if (mix)
        {
            const bool delayed = lat > 0 && lat == dryDelay.frames();
            const bool wasFeeding = wetFeed > 0;
            const int channels = std::min (audio.channels(), bypassMix.channels());
            for (int n = 0; n < frames; ++n)
            {
                wetFeed = bypass ? std::max (0.0, wetFeed - feedStep) : std::min (1.0, wetFeed + feedStep);
                wetLevel += std::clamp (targetWet - wetLevel, -feedStep, feedStep);
                gains[(size_t) n] = wetLevel * ((tail > 0 || delayed) ? 1.0 : wetFeed);
                for (int ch = 0; ch < channels; ++ch)
                {
                    const double input = audio.channel (ch)[n];
                    double drySample = input * (1.0 - wetFeed * wetLevel);
                    if (delayed)
                    {
                        const auto previous = dryDelay.channel (ch)[delayIndex];
                        dryDelay.channel (ch)[delayIndex] = (float) drySample;
                        drySample = previous;
                    }
                    bypassMix.channel (ch)[n] = (float) drySample;
                    if (tail > 0 || delayed) audio.channel (ch)[n] = (float) (input * wetFeed);
                }
                if (delayed && ++delayIndex == lat) delayIndex = 0;
            }
            if (wasFeeding || wetFeed > 0)
                remainingTail = tail + lat;
            else
            {
                processWet = remainingTail > 0;
                remainingTail = std::max (0LL, remainingTail - frames);
            }
            if (! processWet) audio.clear();
        }

        if (processWet && ! isDisabled())
        {
            try { auto block = audio; processor->process (block, midi); }
            catch (...) { trip(); }
            if (! isDisabled() && processor->processFailed()) trip();
            // A wet signal that is not a number is silence (see InstrumentUnit::run); the dry
            // side, which the plug-in never touched, still goes out.
            if (! isDisabled() && ! allFinite (audio)) audio.clear();
        }

        if (! isDisabled())
        {
            if (mix)
                for (int ch = 0; ch < std::min (audio.channels(), bypassMix.channels()); ++ch)
                    for (int n = 0; n < frames; ++n)
                        audio.channel (ch)[n] = (float) (audio.channel (ch)[n] * gains[(size_t) n] + bypassMix.channel (ch)[n]);
            return;
        }
        if (dryOnFailure)
        {
            for (int c = 0; c < audio.channels(); ++c)
                if (c < dry.channels()) std::copy (dry.channel (c), dry.channel (c) + frames, audio.channel (c));
                else audio.clear (c);
        }
        else
            audio.clear();
    }

    const MidiEvents* midiOut() const override { return &midi; }

protected:
    /** Main thread, perhaps while the unit plays: a dry delay of the new length is made here and
        the audio thread takes it at its next block (the one it had comes back in its place, and
        is freed here the next time, or with the unit). */
    void latencyChanged (int samples) override
    {
        AudioBuffer fresh (std::max (1, delayChannels), std::max (1, samples));
        while (handoverBusy.test_and_set (std::memory_order_acquire)) {}
        std::swap (pendingDelay, fresh);
        pendingLatency = samples;
        delayPending.store (true, std::memory_order_release);
        handoverBusy.clear (std::memory_order_release);
    }

private:
    /** Main thread: how long the effect goes on sounding with its settings as they are now. */
    void readTail() noexcept
    {
        double seconds = 0;
        guarded ([&] { seconds = processor->tailSeconds(); });
        tailSamples.store ((long long) (std::clamp (std::isnan (seconds) ? 0.0 : seconds, 0.0, 600.0) * tailRate), std::memory_order_relaxed);
    }

    // The dry delay's length as the audio thread has it: latency() moves first, on the main
    // thread, and the buffer follows through pendingDelay under handoverBusy.
    int dryLatency = 0, delayChannels = 1, pendingLatency = 0;
    AudioBuffer pendingDelay;
    std::atomic<bool> delayPending { false };
    std::atomic_flag handoverBusy = ATOMIC_FLAG_INIT;
    std::atomic<bool> requestedBypass { false }, failSilent { false };
    std::atomic<float> requestedWet { 1 };
    double wetLevel = 1, wetFeed = 1.0, feedStep = 1.0;
    std::atomic<long long> tailSamples { 0 };
    long long remainingTail = 0;
    double tailRate = 48000;
    int delayIndex = 0;
    AudioBuffer dry, dryDelay, bypassMix;
    std::vector<double> gains;
};

struct MidiSendUnit final : Unit
{
    explicit MidiSendUnit (MidiSend::Mode mode = MidiSend::Mode::rechannel) : send (mode) {}
    int ins() const override  { return 0; }
    int outs() const override { return 0; }
    void prepare (double, int maxFrames) override { send.prepare (maxFrames); }
    void run (const AudioBlock&, const MidiEvents* midiIn) noexcept override { if (midiIn != nullptr) send.process (*midiIn); }
    MidiSend send;
};

// -- plans -----------------------------------------------------------------------------------------

struct Wire
{
    int source = 0, sourceChannel = 0, destChannel = 0;
    int delay = 0;        // samples this wire is held back to meet the slowest path into the sum
    int line = -1;        // its delay line in the plan, when delay > 0
};

struct PlanNode
{
    enum Kind { unit, deviceInput, deviceOutput };
    Kind kind = unit;
    Unit* processor = nullptr;
    std::vector<Wire> wires;
    AudioBuffer buffer;
    const MidiEvents* midiIn = nullptr;
};

struct DelayLine
{
    std::vector<float> samples;
    int position = 0;
};

/** The delay lines of the plan built last, by the wire each holds back: which channel of which
    unit into which channel of which (no unit: the device's side). The next plan takes a line
    whose wire and length are unchanged as it is, with what is in flight, so an edit elsewhere in
    the rack is not heard on it. Only the audio thread reads or writes a line's samples, and it
    plays one plan at a time, so two plans may hold the same line. Main thread. */
struct DelayKey
{
    std::weak_ptr<Unit> source, dest;
    int sourceChannel = 0, destChannel = 0;
};

struct DelayKeyOrder
{
    bool operator() (const DelayKey& a, const DelayKey& b) const noexcept
    {
        if (a.source.owner_before (b.source)) return true;
        if (b.source.owner_before (a.source)) return false;
        if (a.dest.owner_before (b.dest)) return true;
        if (b.dest.owner_before (a.dest)) return false;
        return a.sourceChannel != b.sourceChannel ? a.sourceChannel < b.sourceChannel : a.destChannel < b.destChannel;
    }
};

using DelayLines = std::map<DelayKey, std::shared_ptr<DelayLine>, DelayKeyOrder>;

struct Plan
{
    std::vector<std::shared_ptr<Unit>> keep;   // every unit this plan runs stays alive with it
    std::vector<PlanNode> nodes;               // in the order they run
    std::vector<std::shared_ptr<DelayLine>> delays;   // some shared with the plan before (DelayLines)
    LayerRouter::Configuration layers;
    std::uint64_t layerRevision = 0;
    MidiEvents blockMidi;                      // the block's live MIDI, which parts read
    int maxFrames = 0;
    int latency = 0;
    Plan* nextRetired = nullptr;
};

/** Collects units and wires the way the old rack's rewire did, then orders and sizes them. */
class Builder
{
public:
    Builder (int inputs, int outputs)
    {
        nodes.push_back ({ nullptr, PlanNode::deviceInput, 0, inputs });
        nodes.push_back ({ nullptr, PlanNode::deviceOutput, outputs, 0 });
    }

    static constexpr int input = 0, output = 1;

    int add (const std::shared_ptr<Unit>& unit)
    {
        if (unit == nullptr) return -1;
        if (const auto it = index.find (unit.get()); it != index.end()) return it->second;
        nodes.push_back ({ unit, PlanNode::unit, unit->ins(), unit->outs() });
        return index[unit.get()] = (int) nodes.size() - 1;
    }

    void wire (int from, int fromChannel, int to, int toChannel)
    {
        if (from < 0 || to < 0) return;
        if (wires[to].insert ({ from, fromChannel, toChannel }).second)
            ordered[to].push_back ({ from, fromChannel, toChannel });
    }

    void order (int before, int after)
    {
        if (before >= 0 && after >= 0) afters[after].insert (before);
    }

    /** `to` reads the MIDI `from` produces (and runs after it). */
    void midi (int from, int to)
    {
        if (from < 0 || to < 0) return;
        nodes[(size_t) to].midiFrom = from;
        order (from, to);
    }

    /** `to` reads the block's live MIDI. */
    void keyboard (int to)
    {
        if (to >= 0) nodes[(size_t) to].keyboard = true;
    }

    /** One stereo pair is the rack's currency: a mono source feeds both sides, a mono
        destination sums both, several sources into one destination sum. */
    void connectAudioPair (int from, int firstChannel, bool stereo, int to)
    {
        if (from < 0 || to < 0) return;
        const int destIns = to == output ? 2 : std::max (1, nodes[(size_t) to].ins);
        const int right = stereo ? firstChannel + 1 : firstChannel;
        if (destIns >= 2)
        {
            wire (from, firstChannel, to, 0);
            wire (from, right, to, 1);
        }
        else
        {
            wire (from, firstChannel, to, 0);
            if (right != firstChannel) wire (from, right, to, 0);
        }
    }

    /** The wires into `to` so far, as (from, fromChannel, toChannel). */
    std::vector<std::array<int, 3>> wiresInto (int to) const
    {
        std::vector<std::array<int, 3>> out;
        if (const auto it = ordered.find (to); it != ordered.end())
            for (const auto& e : it->second) out.push_back ({ e.from, e.fromChannel, e.toChannel });
        return out;
    }

    void connectAudio (int from, int to)
    {
        if (from < 0) return;
        connectAudioPair (from, 0, nodes[(size_t) from].outs >= 2, to);
    }

    int outsOf (int node) const { return node >= 0 ? nodes[(size_t) node].outs : 0; }

    /** `lines`, when given, holds the delay lines of the plan built before and leaves with
        this plan's (see DelayLines). */
    std::unique_ptr<Plan> build (int maxFrames, DelayLines* lines = nullptr)
    {
        DelayLines used;
        auto plan = std::make_unique<Plan>();
        plan->maxFrames = maxFrames;
        plan->blockMidi.reserve (std::max (4096, maxFrames * 16), std::max (4096, maxFrames * 16) * 3);

        // Order: every node after the nodes it reads from (Kahn). A node caught in a cycle, which
        // the model refuses to make, runs last and without the wires that close the cycle.
        const int count = (int) nodes.size();
        std::vector<std::set<int>> preds ((size_t) count);
        for (int n = 0; n < count; ++n)
        {
            for (const auto& w : ordered[n]) if (w.from != n) preds[(size_t) n].insert (w.from);
            for (int b : afters[n]) if (b != n) preds[(size_t) n].insert (b);
        }
        std::vector<std::vector<int>> succs ((size_t) count);
        std::vector<int> waiting ((size_t) count, 0);
        for (int n = 0; n < count; ++n)
        {
            waiting[(size_t) n] = (int) preds[(size_t) n].size();
            for (int p : preds[(size_t) n]) succs[(size_t) p].push_back (n);
        }
        std::vector<int> sequence;
        std::vector<bool> placed ((size_t) count, false);
        for (int n = 0; n < count; ++n)
            if (waiting[(size_t) n] == 0) { sequence.push_back (n); placed[(size_t) n] = true; }
        for (size_t i = 0; i < sequence.size(); ++i)
            for (int s : succs[(size_t) sequence[i]])
                if (--waiting[(size_t) s] == 0 && ! placed[(size_t) s]) { sequence.push_back (s); placed[(size_t) s] = true; }
        for (int n = 0; n < count; ++n)
            if (! placed[(size_t) n]) sequence.push_back (n);

        std::vector<int> position ((size_t) count);
        for (int i = 0; i < count; ++i) position[(size_t) sequence[(size_t) i]] = i;

        // Latency: a node's input waits for its slowest source; faster sources are delayed.
        std::vector<int> outLatency ((size_t) count, 0);
        plan->nodes.resize ((size_t) count);
        for (int i = 0; i < count; ++i)
        {
            const int n = sequence[(size_t) i];
            const auto& source = nodes[(size_t) n];
            auto& node = plan->nodes[(size_t) i];
            node.kind = source.kind;
            node.processor = source.unit.get();
            if (source.unit != nullptr) plan->keep.push_back (source.unit);
            const int channels = std::max (source.ins, source.outs);
            node.buffer.allocate (channels, maxFrames);

            int inLatency = 0;
            for (const auto& w : ordered[n])
            {
                const int from = position[(size_t) w.from];
                if (from >= i || w.fromChannel >= std::max (nodes[(size_t) w.from].ins, nodes[(size_t) w.from].outs)
                    || w.toChannel >= channels)
                    continue;
                node.wires.push_back ({ from, w.fromChannel, w.toChannel });
                inLatency = std::max (inLatency, outLatency[(size_t) from]);
            }
            for (auto& w : node.wires)
            {
                w.delay = inLatency - outLatency[(size_t) w.source];
                if (w.delay > 0)
                {
                    w.line = (int) plan->delays.size();
                    const DelayKey key { nodes[(size_t) sequence[(size_t) w.source]].unit, source.unit, w.sourceChannel, w.destChannel };
                    std::shared_ptr<DelayLine> line;
                    if (lines != nullptr)
                        if (const auto it = lines->find (key); it != lines->end() && (int) it->second->samples.size() == w.delay)
                            line = it->second;
                    if (line == nullptr)
                    {
                        line = std::make_shared<DelayLine>();
                        line->samples.assign ((size_t) w.delay, 0.0f);
                    }
                    used[key] = line;
                    plan->delays.push_back (std::move (line));
                }
            }
            outLatency[(size_t) i] = inLatency + (source.unit != nullptr ? source.unit->latency() : 0);
            if (source.kind == PlanNode::deviceOutput) plan->latency = inLatency;

            if (source.keyboard) node.midiIn = &plan->blockMidi;
            if (source.midiFrom >= 0)
                if (const auto* from = nodes[(size_t) source.midiFrom].unit.get()) node.midiIn = from->midiOut();
        }
        if (lines != nullptr) *lines = std::move (used);
        return plan;
    }

private:
    struct Node
    {
        std::shared_ptr<Unit> unit;
        PlanNode::Kind kind = PlanNode::unit;
        int ins = 0, outs = 0;
        int midiFrom = -1;
        bool keyboard = false;
    };
    struct Edge
    {
        int from, fromChannel, toChannel;
        bool operator< (const Edge& o) const
        {
            return from != o.from ? from < o.from : fromChannel != o.fromChannel ? fromChannel < o.fromChannel : toChannel < o.toChannel;
        }
    };

    std::vector<Node> nodes;
    std::map<const Unit*, int> index;
    std::map<int, std::set<Edge>> wires;
    std::map<int, std::vector<Edge>> ordered;
    std::map<int, std::set<int>> afters;
};

/** Audio thread: renders one piece of at most plan.maxFrames frames. */
inline void render (Plan& plan, const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                    int offset, int frames) noexcept
{
    for (auto& node : plan.nodes)
    {
        const auto block = node.buffer.block (frames);
        if (node.kind == PlanNode::deviceInput)
        {
            for (int c = 0; c < block.channels(); ++c)
                if (c < numInputs && inputs != nullptr && inputs[c] != nullptr)
                    std::copy (inputs[c] + offset, inputs[c] + offset + frames, block.channel (c));
                else
                    block.clear (c);
            // An input that is not a number (a driver's bad block) is silence, as a plug-in's is.
            if (! allFinite (block)) block.clear();
            continue;
        }

        block.clear();
        for (const auto& w : node.wires)
        {
            const float* from = plan.nodes[(size_t) w.source].buffer.channel (w.sourceChannel);
            float* to = block.channel (w.destChannel);
            if (w.line < 0)
            {
                for (int i = 0; i < frames; ++i) to[i] += from[i];
                continue;
            }
            auto& line = *plan.delays[(size_t) w.line];
            const int length = (int) line.samples.size();
            for (int i = 0; i < frames; ++i)
            {
                auto& slot = line.samples[(size_t) line.position];
                to[i] += slot;
                slot = from[i];
                if (++line.position == length) line.position = 0;
            }
        }

        if (node.kind == PlanNode::deviceOutput)
        {
            for (int c = 0; c < numOutputs; ++c)
                if (outputs[c] != nullptr)
                {
                    if (c < block.channels()) std::copy (block.channel (c), block.channel (c) + frames, outputs[c] + offset);
                    else std::fill (outputs[c] + offset, outputs[c] + offset + frames, 0.0f);
                }
            continue;
        }
        node.processor->run (block, node.midiIn);
    }
}

} // namespace cr::engine
