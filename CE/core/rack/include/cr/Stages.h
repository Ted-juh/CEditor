// cr/Stages.h — the rack's own audio stages: the gain/pan stage every fader, send, return level,
// bus level, input trim and output pair is made of; the part ducker; the hardware MIDI sender.
//
// Every setter a main thread calls is an atomic store, or a flag the audio thread only tries.

#pragma once

#include "ChannelStrip.h"
#include "InputTools.h"
#include "LayerRouter.h"
#include "MasterEq.h"
#include "Taps.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cmath>
#include <functional>
#include <memory>

namespace cr
{

/** What a part's performance stage does to the part's sound (the engine's gate and duck lanes);
    RackHost.h's PartMidiStage is one. Audio thread. */
class PartAudioShaper
{
public:
    virtual ~PartAudioShaper() = default;
    virtual void processAudio (const AudioBlock& audio) noexcept { (void) audio; }
};

/** A ramped stereo multiply with what hangs off a fader: a meter, an optional master EQ before
    it, an optional channel strip after it, an optional output limiter, a layer gain. */
class GainStage
{
public:
    struct Options
    {
        bool meter = false;
        bool meterBeforeGain = false;   // an input trim meters what arrives, and carries a strip
        bool limiter = false;           // an output pair: nothing over 0 dBFS leaves
        bool feedback = false;          // the master and the return levels: notch and finder windows
        bool inputTools = false;        // a live input's trim: the looper, tuner and beatbox capture
        SoundcheckMeter* soundcheck = nullptr;   // the master: what the soundcheck measures
    };

    GainStage() = default;
    explicit GainStage (Options o)
        : strip (o.meterBeforeGain ? std::make_unique<ChannelStripDsp>() : nullptr),
          feedback (o.feedback ? std::make_unique<FeedbackTap>() : nullptr),
          tools (o.inputTools ? std::make_unique<InputPerformanceTools>() : nullptr),
          soundcheck (o.soundcheck),
          meterEnabled (o.meter), meterInput (o.meterBeforeGain), limitOutput (o.limiter) {}

    FeedbackTap* feedbackTap() const noexcept { return feedback.get(); }
    InputPerformanceTools* inputTools() const noexcept { return tools.get(); }
    /** Any thread; the sink must outlive the stage (RackHost keeps every one it was given). */
    void setListenSink (ListenSink* sink) noexcept { listenSink.store (sink); }
    void setSendExternalListen (bool on) noexcept { sendExternalListen.store (on); }

    /** Any thread. `audible` folds enabled/mute/solo into one decision already made; the linear
        pan law keeps the centre at unity, so volume alone predicts the level. */
    void setVolumePan (float volume, float pan, bool audible) noexcept
    {
        targetLeft.store (audible ? volume * std::min (1.0f, 1.0f - pan) : 0.0f);
        targetRight.store (audible ? volume * std::min (1.0f, 1.0f + pan) : 0.0f);
    }

    void setLayerRouter (const LayerRouter* router, int partIndexToUse) noexcept
    {
        layerPart.store (router != nullptr ? partIndexToUse : -1);
        layerRouter.store (router);
    }

    /** A part's fader: the performance stage whose gate and duck lanes shape the sound, after
        the EQ and before the gain (as the old fader ran the engine's gates). Null for none; the
        stage must outlive the plan this fader plays in (RackHost keeps it with the part). */
    void setPartStage (PartAudioShaper* stageToUse) noexcept { partStage.store (stageToUse); }

    void setMasterEq (const MasterEqSettings& settings) noexcept { eq.set (settings); eqActive.store (true); }
    void setChannelStrip (const ChannelStripSettings& settings) noexcept { if (strip) strip->set (settings); }
    void setStandby (bool muted) noexcept { standby.store (muted); }

    float drainReductionDb() noexcept { return worstReduction.exchange (0.0f); }
    PeakMeter::Reading drainMeter() noexcept { return meter.drain(); }

    void prepare (double sampleRate) noexcept
    {
        // Snap on prepare: a restored mixer position must not fade in from silence.
        releaseStep = (float) -std::expm1 (-1.0 / (0.08 * std::max (1.0, sampleRate)));
        measurementRate = sampleRate;
        if (feedback) feedback->prepare (sampleRate);
        if (tools) tools->prepare (sampleRate);
        limiterGain = 1.0f;
        eq.prepare (sampleRate);
        if (strip) strip->prepare (sampleRate);
        currentLeft = targetLeft.load();
        currentRight = targetRight.load();
        meter.drain();
    }

    void process (const AudioBlock& audio) noexcept
    {
        if (standby.load()) { audio.clear(); return; }
        if (meterInput) meter.capture (audio);
        if (eqActive.load()) eq.process (audio);
        if (auto* stage = partStage.load()) stage->processAudio (audio);

        const auto frames = audio.frames();
        const auto* router = layerRouter.load();
        const auto layerGain = router != nullptr ? router->gainForPart (layerPart.load()) : 1.0f;
        const float newLeft = targetLeft.load() * layerGain;
        const float newRight = targetRight.load() * layerGain;

        if (audio.channels() > 0) ramp (audio.channel (0), frames, currentLeft, newLeft);
        if (audio.channels() > 1) ramp (audio.channel (1), frames, currentRight, newRight);
        currentLeft = newLeft;
        currentRight = newRight;

        if (tools) tools->process (audio);
        if (strip) recordReduction (strip->process (audio));
        if (limitOutput && frames > 0 && audio.channels() >= 2)
        {
            auto* left = audio.channel (0);
            auto* right = audio.channel (1);
            float lowest = 1.0f;
            for (int i = 0; i < frames; ++i)
            {
                if (! std::isfinite (left[i])) left[i] = 0;
                if (! std::isfinite (right[i])) right[i] = 0;
                const auto peak = std::max (std::abs (left[i]), std::abs (right[i]));
                const auto ceiling = peak > 1.0f ? 1.0f / peak : 1.0f;
                limiterGain = std::min (ceiling, limiterGain + releaseStep * (1.0f - limiterGain));
                left[i] *= limiterGain;
                right[i] *= limiterGain;
                lowest = std::min (lowest, limiterGain);
            }
            recordReduction (-gainToDecibels (lowest));
        }
        if (sendExternalListen.load (std::memory_order_relaxed) && audio.channels() >= 2)
            if (auto* sink = listenSink.load()) sink->write (audio.channel (0), audio.channel (1), frames, (int) measurementRate);
        if (feedback) feedback->process (audio);
        if (meterEnabled && ! meterInput) meter.capture (audio);
        if (soundcheck != nullptr) soundcheck->capture (audio, measurementRate);
    }

private:
    static void ramp (float* samples, int frames, float from, float to) noexcept
    {
        if (from == to)
        {
            if (to != 1.0f) for (int i = 0; i < frames; ++i) samples[i] *= to;
            return;
        }
        const float step = (to - from) / (float) std::max (1, frames);
        float g = from;
        for (int i = 0; i < frames; ++i) { samples[i] *= g; g += step; }
    }

    void recordReduction (float reduction) noexcept
    {
        auto seen = worstReduction.load();
        while (seen < reduction && ! worstReduction.compare_exchange_weak (seen, reduction)) {}
    }

    std::atomic<float> targetLeft { 1.0f }, targetRight { 1.0f };
    float currentLeft = 1.0f, currentRight = 1.0f;
    std::atomic<const LayerRouter*> layerRouter { nullptr };
    std::atomic<PartAudioShaper*> partStage { nullptr };
    std::atomic<int> layerPart { -1 };
    std::atomic<bool> standby { false }, eqActive { false };
    MasterEqDsp eq;
    std::unique_ptr<ChannelStripDsp> strip;
    std::unique_ptr<FeedbackTap> feedback;
    std::unique_ptr<InputPerformanceTools> tools;
    SoundcheckMeter* soundcheck = nullptr;
    std::atomic<ListenSink*> listenSink { nullptr };
    std::atomic<bool> sendExternalListen { false };
    double measurementRate = 44100.0;
    bool meterEnabled = false, meterInput = false, limitOutput = false;
    float limiterGain = 1.0f, releaseStep = 1.0f;
    std::atomic<float> worstReduction { 0.0f };
    PeakMeter meter;
};

/** A part's ducker: the key (another part's pre-fader signal) pulls the programme down. */
class Ducker
{
public:
    void setDepth (float db) noexcept { floorGain.store (decibelsToGain (-db)); }

    void prepare (double rate) noexcept
    {
        const auto step = [rate] (double seconds) { return (float) -std::expm1 (-1.0 / (seconds * std::max (1.0, rate))); };
        attack = step (0.008);
        release = step (0.18);
        gain = 1.f;
    }

    /** Channels 0-1 are the programme, 2-3 the key; only the programme is written. */
    void process (const AudioBlock& audio) noexcept
    {
        if (audio.channels() < 4) return;
        const float* keyLeft = audio.channel (2);
        const float* keyRight = audio.channel (3);
        float* left = audio.channel (0);
        float* right = audio.channel (1);
        const auto minimum = floorGain.load();
        for (int i = 0; i < audio.frames(); ++i)
        {
            const float peak = std::max (std::abs (keyLeft[i]), std::abs (keyRight[i]));
            // Below -36 dBFS the key is quiet; at -12 dBFS it asks for the full cut.
            const float amount = std::isfinite (peak) ? std::clamp ((peak - 0.015849f) / (0.251189f - 0.015849f), 0.f, 1.f) : 0.f;
            const float target = 1.f + amount * (minimum - 1.f);
            gain += (target - gain) * (target < gain ? attack : release);
            left[i] *= gain;
            right[i] *= gain;
        }
    }

private:
    std::atomic<float> floorGain { 0.251189f };
    float gain = 1, attack = 1, release = 1;
};

/** The end of a hardware part's MIDI path: the part's filtered MIDI, rechannelled to the synth's
    channel, handed to a sink (the opened MIDI output, or a capture in a test). The sink is
    swapped under a flag the audio thread only tries; a release the audio thread could not
    deliver is made good by resetting that channel on the next delivery.

    A software part's plug-in MIDI output is the same sender in its other mode (`asSent`): the
    plug-in's channels are kept as it sent them, and the notes and pedals it left on are
    remembered, so a sink that is swapped or taken away is sent their releases first, and so is
    the sink itself when the list says some of the plug-in's MIDI was lost (its releases may have
    been in it). */
class MidiSend
{
public:
    using Sink = std::function<void (const MidiEvents&)>;
    enum class Mode { rechannel, asSent };
    /** What a new sink does with what the old one holds: the old one is sent its
        releases; or the same device under a new handle carries on holding them; or the old
        handle names nothing that held them any more, and they are forgotten. */
    enum class Handover { release, carry, forget };

    explicit MidiSend (Mode modeToUse = Mode::rechannel) : mode (modeToUse)
    {
        releases.reserve (16 * 128 + 16 * 5, (16 * 128 + 16 * 5) * 3);
        rechannelled.reserve (4096, 4096 * 3);
        carried.reserve (4096, 4096 * 3);
        aged.reserve (4096, 4096 * 3);
    }

    void setSink (Sink newSink, Handover handover = Handover::release)
    {
        lock();
        const auto missed = missedReleases.exchange (0);
        if (handover == Handover::release)
        {
            flushReleases (missed);
            releaseHeldLocked();
        }
        else if (handover == Handover::forget) forgetHeldLocked();
        sink = std::move (newSink);
        // During renumbering even a pending panic must not go to a reused handle.
        if (handover == Handover::carry) flushReleases (missed);
        unlock();
    }

    /** Main thread: releases what the sink was left holding, as when the part's
        instrument goes or changes under held notes. */
    void releaseHeld()
    {
        lock();
        releaseHeldLocked();
        unlock();
    }

    void setOutChannel (int channel1to16) noexcept { outChannel.store (std::clamp (channel1to16, 1, 16)); }

    /** Main thread: straight through the sink, outside any audio block, not rechannelled. */
    void sendNow (const MidiEvents& messages)
    {
        lock();
        if (sink) { sink (messages); remember (messages); }
        unlock();
    }

    void prepare (int maxFrames)
    {
        const int events = std::max (4096, maxFrames * 16);
        rechannelled.reserve (events, events * 3);
        carried.reserve (events, events * 3);
        aged.reserve (events, events * 3);
    }

    void process (const MidiEvents& midi) noexcept
    {
        const auto channel = outChannel.load();
        const bool keep = mode == Mode::asSent;
        const bool lost = keep && midi.lostBefore();
        if (keep && midi.empty() && ! lost && carried.empty()
            && missedReleases.load (std::memory_order_relaxed) == 0
            && ! releasePending.load (std::memory_order_relaxed))
            return;
        rechannelled.clear();
        for (const auto event : midi)
        {
            if (! keep && event.channel() > 0 && event.size <= 3)
            {
                std::uint8_t bytes[3] { (std::uint8_t) ((event.status() & 0xf0) | (channel - 1)),
                                        (std::uint8_t) event.byte1(), (std::uint8_t) event.byte2() };
                rechannelled.add (event.time, bytes, event.size);
            }
            else
                rechannelled.add (event);
        }

        if (busy.test_and_set (std::memory_order_acquire))
        {
            // The main thread has the sink (it is sending, or swapping it). This block's
            // messages wait for the next block rather than being dropped: a note-on lost here
            // was a note that never played. Only what the waiting list has no room for is
            // lost, and a release among that still resets its channel.
            // What already waited is now more than a block old. A note that starts that late
            // is not the note that was played (a long send from the main thread would end in
            // a burst of them), so its note-on is taken out, and its note-off with it. The
            // releases and everything else still go.
            std::array<std::bitset<128>, 16> taken {};
            if (! carried.empty()) dropWaitingNoteOns (taken);
            for (const auto event : rechannelled)
                if (takenOff (taken, event)) continue;      // the end of a note taken out above
                else if (! carried.add (0, event.data, event.size) && isRelease (event) && event.channel() > 0)
                    missedReleases.fetch_or (1u << (event.channel() - 1));
            if (lost) releasePending.store (true);
            return;
        }
        if (sink)
        {
            // In the order it happened: the release owed for MIDI lost before what waited (sent
            // after it, it would cut the notes that waited as soon as they began), what waited,
            // the channels whose releases did not fit in the wait, then this block.
            if (releasePending.exchange (false)) releaseHeldLocked();
            if (! carried.empty())
            {
                sink (carried);
                remember (carried);
            }
            flushReleases (missedReleases.exchange (0));
            // Before anything new: what the lost MIDI might have let go of is let go of here.
            if (lost) releaseHeldLocked();
            if (! rechannelled.empty())
            {
                sink (rechannelled);
                remember (rechannelled);
            }
        }
        carried.clear();
        busy.clear (std::memory_order_release);
    }

private:
    static bool isRelease (const MidiEvent& e) noexcept
    {
        if (e.isNoteOff()) return true;
        if (! e.isController()) return false;
        const int n = e.controllerNumber();
        return ((n == 64 || n == 66 || n == 69) && e.controllerValue() < 64) || n == 120 || n == 123;
    }

    /** Audio thread: takes the note-ons out of `carried`, and for each the note-off that
        follows it there (`taken` keeps the ones whose note-off has not come yet). A note-off with no note-on before it in the list ends a note the sink
        already has, and stays. Allocates nothing: `aged` was reserved as `carried` was. */
    void dropWaitingNoteOns (std::array<std::bitset<128>, 16>& taken) noexcept
    {
        aged.clear();
        for (const auto event : carried)
        {
            const int c = event.channel() - 1;
            if (c >= 0 && event.isNoteOn())
            {
                taken[(size_t) c][(size_t) event.note()] = true;
                continue;
            }
            if (takenOff (taken, event)) continue;
            aged.add (0, event.data, event.size);
        }
        carried.swap (aged);
    }

    /** True for the note-off of a note whose note-on was taken out; it is counted off. */
    static bool takenOff (std::array<std::bitset<128>, 16>& taken, const MidiEvent& event) noexcept
    {
        const int c = event.channel() - 1;
        if (c < 0 || ! event.isNoteOff() || ! taken[(size_t) c][(size_t) event.note()]) return false;
        taken[(size_t) c][(size_t) event.note()] = false;
        return true;
    }

    void lock() noexcept   { while (busy.test_and_set (std::memory_order_acquire)) {} }
    void unlock() noexcept { busy.clear (std::memory_order_release); }

    /** What the sink was sent that it still holds: the notes on, and the pedals down. */
    void remember (const MidiEvents& sent) noexcept
    {
        for (const auto e : sent)
        {
            const int c = e.channel() - 1;
            if (c < 0) continue;
            if (e.isNoteOn()) held[(size_t) c][(size_t) e.note()] = true;
            else if (e.isNoteOff()) held[(size_t) c][(size_t) e.note()] = false;
            else if (e.isController (64) || e.isController (66) || e.isController (69))
            {
                const unsigned bit = e.controllerNumber() == 64 ? 1u : e.controllerNumber() == 66 ? 2u : 4u;
                pedals[(size_t) c] = e.controllerValue() >= 64 ? (pedals[(size_t) c] | bit) : (pedals[(size_t) c] & ~bit);
            }
            else if (e.isController (120) || e.isController (123)) held[(size_t) c] = {};
        }
    }

    void forgetHeldLocked() noexcept
    {
        for (auto& notes : held) notes.reset();
        pedals.fill (0);
        releasePending.store (false);
    }

    /** Under the flag, on either thread: bounded (16 x 128 notes at most, into a list reserved
        for them), and it allocates nothing. */
    void releaseHeldLocked()
    {
        releases.clear();
        for (int c = 0; c < 16; ++c)
        {
            if (held[(size_t) c].none() && pedals[(size_t) c] == 0) continue;
            for (int note = 0; note < 128; ++note)
                if (held[(size_t) c][(size_t) note]) releases.noteOff (0, c + 1, note);
            for (const auto& [bit, number] : { std::pair { 1u, 64 }, std::pair { 2u, 66 }, std::pair { 4u, 69 } })
                if ((pedals[(size_t) c] & bit) != 0) releases.controller (0, c + 1, number, 0);
            held[(size_t) c] = {};
            pedals[(size_t) c] = 0;
        }
        if (sink && ! releases.empty()) sink (releases);
    }

    void flushReleases (unsigned channels)
    {
        if (! sink || channels == 0) return;
        releases.clear();
        for (int channel = 1; channel <= 16; ++channel)
            if ((channels & (1u << (channel - 1))) != 0)
                for (auto controller : { 120, 64, 66, 69, 123 })
                    releases.controller (0, channel, controller, 0);
        sink (releases);
    }

    const Mode mode;
    std::atomic_flag busy = ATOMIC_FLAG_INIT;
    Sink sink;
    std::array<std::bitset<128>, 16> held {};
    std::array<unsigned, 16> pedals {};
    std::atomic<int> outChannel { 1 };
    std::atomic<unsigned> missedReleases { 0 };
    std::atomic<bool> releasePending { false };
    MidiEvents rechannelled, releases;
    MidiEvents carried;   // audio thread only: blocks that found the flag taken, for the next
    MidiEvents aged;      // audio thread only: where `carried` is rebuilt without its old note-ons
};

} // namespace cr
