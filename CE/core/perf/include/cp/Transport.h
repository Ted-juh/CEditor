#pragma once

#include "PerfSupport.h"
#include "LinkSession.h"

#include <cr/Quantize.h>

#include <atomic>
#include <cmath>
#include <memory>

// Transport — Hostage's one timing authority.
//
// The audio engine owns musical time. Everything else — the WebView's playhead, the
// hardware's position display, the pattern scheduler — READS this; nothing else schedules
// musical events. That is the whole point of the baseline's "one native timing/event engine"
// rule: an arpeggiator that keeps its own clock and a step sequencer that keeps another is
// how two features end up a millisecond apart on stage.
//
// THE BLOCK CONTRACT. advance() is called once per audio block, on the audio thread, and
// returns the musical window that block covers: [startPpq, endPpq) plus the ppq-per-sample
// slope, so any event inside it converts to an exact sample offset. Position is in quarter
// notes (PPQ, the same unit the old framework, VST3 and every DAW speak), never in bars — bars are a
// presentation of ppq through the time signature and change meaning when the signature does.
//
// THREADING. Setters are atomic and safe from the message thread while audio runs: tempo and
// time signature take effect at the next block boundary, which is musically inaudible and
// keeps the block's own slope constant (a tempo change mid-block would make the sample
// offsets inside that block lie). start/stop/continue are requests the audio thread consumes
// at the top of advance() so a transport change never lands halfway through a block.
//
// EXTERNAL CLOCK. In external mode the transport is a slave: 0xF8 ticks (24 per quarter note)
// arrive with their sample offsets, tempo is derived from the interval between them, and the
// position follows the tick count rather than free-running. Because a stopped or unplugged
// master is silence rather than an error, clock loss has a defined fallback (§18.8.13): after
// `clockTimeoutMs` without a tick the transport stops itself and says why.
//
// DAW HOST SYNC (Stage 7, §18.9.3) is the third source, and deliberately the SAME contract:
// the outer VST3 reads its AudioPlayHead once per block and hands the host's tempo, signature,
// position and play state to applyHostPosition(); the transport then follows that position
// instead of integrating its own, exactly as it follows a MIDI master's tick count. There is
// still one transport — a source selector, not a second clock — which is what keeps Stage 6's
// sequencer, arpeggiators and hardware display agreeing about where bar three is whether the
// clock came from inside, from a cable, or from Cubase.

namespace conspire::perf
{

// ported: Quantize, quantizeName and quantizeFromName are the rack's now (cr/Quantize.h), since
// the saved model names them.

class Transport
{
public:
    /** The musical window one audio block covers. */
    struct BlockTime
    {
        double startPpq = 0.0;
        double endPpq = 0.0;
        double ppqPerSample = 0.0;
        bool playing = false;
        /** True on the block where playback started — the scheduler arms its state here. */
        bool justStarted = false;
        /** True on the block where playback stopped — the scheduler flushes its notes here. */
        bool justStopped = false;
        int leadingSamples = 0;
        double barPpq = 4;

        /** The sample offset inside this block for a position in the window; clamped so a
            boundary exactly at endPpq lands on the last sample rather than the next block. */
        int sampleFor (double ppq, int numSamples) const noexcept
        {
            if (ppqPerSample <= 0.0)
                return 0;
            const auto offset = (int) ((ppq - startPpq) / ppqPerSample);
            return clampTo (0, std::max (0, numSamples - 1), leadingSamples + offset);
        }

        bool contains (double ppq) const noexcept   { return ppq >= startPpq && ppq < endPpq; }
    };

    // -- message-thread setters ----------------------------------------------------------

    void setTempo (double bpm) noexcept
    {
        const auto tempo = clampTo (20.0, 300.0, bpm);
        tempoBpm.store (tempo);
        if (linkActive.load()) linkTempo.store (tempo);
    }

    void setLinkSession (std::unique_ptr<LinkSession> session)
    {
        // Destroy the previous network session after releasing the audio-thread lock.
        const SpinLock::ScopedLockType lock (linkLock);
        linkSession.swap (session);
        linkActive.store (linkSession != nullptr);
        linkTempo.store (0);
        linkNeedsAnchor = true;
        linkWaiting.store (false);
    }

    int linkPeers() const
    {
        const SpinLock::ScopedLockType lock (linkLock);
        return linkSession ? linkSession->peers() : -1;
    }

    void setLinkLatency (int micros) { linkLatency.store (std::max (0, micros)); }

    double getTempo() const noexcept                { return tempoBpm.load(); }

    void setTimeSignature (int numerator, int denominator) noexcept
    {
        tsNumerator.store (clampTo (1, 32, numerator));
        // Only the powers of two a musician can actually write.
        const int d = denominator >= 16 ? 16 : denominator >= 8 ? 8 : denominator >= 4 ? 4 : 2;
        tsDenominator.store (d);
    }

    int getTimeSignatureNumerator() const noexcept   { return tsNumerator.load(); }
    int getTimeSignatureDenominator() const noexcept { return tsDenominator.load(); }

    /** Quarter notes per bar under the current signature. */
    double barLengthPpq() const noexcept
    {
        return 4.0 * (double) tsNumerator.load() / (double) tsDenominator.load();
    }

    void start() noexcept                           { request.store (Request::start); }
    void stop() noexcept                            { request.store (Request::stop); }

    /** Start from wherever the position already is (the MIDI "continue" verb). */
    void continuePlayback() noexcept
    {
        request.store (Request::resume);
    }

    /** Moves the playhead. Takes effect at the next block; while playing this is a jump, and
        the scheduler treats it as one (its sounding notes are released). */
    void setPosition (double ppq) noexcept
    {
        requestedPosition.store (std::max (0.0, ppq));
        positionRequested.store (true);
    }

    // -- DAW host sync (Stage 7) ---------------------------------------------------------

    /** Turns host sync on. While on, the transport follows whatever applyHostPosition()
        reports and refuses local start/stop — the DAW's play button is the play button. */
    void setHostSyncEnabled (bool shouldFollowHost) noexcept
    {
        hostSync.store (shouldFollowHost);
        if (! shouldFollowHost)
            haveHostPosition.store (false);
    }

    bool isHostSyncEnabled() const noexcept         { return hostSync.load(); }
    /** True once the host has actually reported a position — a DAW that exposes no playhead
        leaves this false, and the transport keeps running on its own rather than freezing. */
    bool hasHostPosition() const noexcept           { return haveHostPosition.load(); }

    /** Audio thread, once per block, BEFORE advance(). Everything the host knows: its tempo,
        its signature, where its playhead is in quarter notes, and whether it is rolling. */
    void applyHostPosition (double tempo, int numerator, int denominator, double ppqPosition,
                            bool hostIsPlaying) noexcept
    {
        if (! hostSync.load())
            return;

        const bool hadHostPosition = haveHostPosition.exchange (true);

        if (tempo > 0.0)
        {
            tempoBpm.store (clampTo (20.0, 300.0, tempo));
            // The slope of a block is the host's own tempo, whatever it is: a block drawn at
            // the clamped one would end short of where a host playing at 400 starts its next.
            hostTempoBpm.store (tempo);
        }
        if (numerator > 0 && denominator > 0)
            setTimeSignature (numerator, denominator);

        // The host's position is the position. Following it rather than integrating our own
        // is what makes a loop jump, a locate or a tempo ramp land in the right place — the
        // same reason external clock follows its tick count.
        const auto position = std::max (0.0, ppqPosition);
        // Compare the new block with the end of the preceding host block. positionPpq still
        // contains that block's start while host sync is active, so comparing against it makes
        // ordinary forward playback look like a locate on every callback.
        // A host that ramps its tempo starts each block a little off where the last one's
        // slope pointed; that is not a locate, so half the last block's span is allowed.
        if (hadHostPosition && hostIsPlaying && hostPlaying.load()
            && std::abs (position - expectedHostPosition.load())
                 > std::max (1.0e-6, hostBlockSpan.load() * 0.5))
            hostJumped.store (true);

        positionPpq.store (position);

        hostPlaying.store (hostIsPlaying);
    }

    void setExternalClockEnabled (bool shouldSlave) noexcept
    {
        externalClock.store (shouldSlave);
        if (! shouldSlave)
        {
            // Leaving external mode retires the diagnostic with it: "no clock" is only a
            // fault while something is supposed to be sending one.
            clockSampleCounter.store (0);
            haveClock.store (false);
            externalJustStarted.store (false);
            externalJustStopped.store (false);
            externalClockLost.store (false);
        }
    }

    bool isExternalClockEnabled() const noexcept    { return externalClock.load(); }

    // -- readable from any thread ---------------------------------------------------------

    bool isPlaying() const noexcept                 { return playing.load(); }
    /** Status for controls: reflects a local start/stop request immediately, while the
        audio thread still remains the authority that applies it at the next block edge. */
    bool isPlayingOrPending() const noexcept
    {
        if (hostSync.load() && haveHostPosition.load())
            return hostPlaying.load();
        const auto pending = request.load();
        if (pending != Request::none) return pending != Request::stop;
        return playing.load() || linkWaiting.load();
    }
    double getPositionPpq() const noexcept          { return positionPpq.load(); }

    /** Bars/beats for display: bar and beat are 1-based, the way a musician counts. */
    void positionInBarsBeats (int& bar, int& beat, double& fractionOfBeat) const noexcept
    {
        barsBeatsAt (positionPpq.load(), bar, beat, fractionOfBeat);
    }

    void barsBeatsAt (double ppq, int& bar, int& beat, double& fractionOfBeat) const noexcept
    {
        const auto barPpq = barLengthPpq();
        const auto beatPpq = 4.0 / (double) tsDenominator.load();
        const auto barIndex = std::floor (ppq / barPpq);
        const auto intoBar = ppq - barIndex * barPpq;
        const auto beatIndex = std::floor (intoBar / beatPpq);
        bar = (int) barIndex + 1;
        beat = (int) beatIndex + 1;
        fractionOfBeat = (intoBar - beatIndex * beatPpq) / beatPpq;
    }

    /** True when external mode has lost its master (nothing to follow) — the UI says so
        rather than showing a transport that mysteriously will not run. */
    bool hasLostExternalClock() const noexcept      { return externalClockLost.load(); }

    // -- audio thread ---------------------------------------------------------------------

    /** Consumes any pending transport requests and advances the playhead by one block.
        A session change on the message thread never blocks this callback. */
    BlockTime advance (int numSamples, double sampleRate) noexcept
    {
        BlockTime block;
        block.barPpq=barLengthPpq();

        const bool followingHost = hostSync.load() && haveHostPosition.load();
        const auto pending = request.exchange (Request::none);
        const bool seek = positionRequested.exchange (false) && ! followingHost;
        if (seek)
        {
            positionPpq.store (requestedPosition.load());
            jumped.store (true);
        }

        const bool wasPlaying = playing.load();

        if (followingHost)
        {
            // The DAW's play button is the play button: local requests are consumed so they
            // cannot fire later, but they do not move a transport the host owns.
            playing.store (hostPlaying.load());
            if (hostJumped.exchange (false))
                jumped.store (true);
        }

        if (! followingHost && pending == Request::stop)
        {
            playing.store (false);
            linkWaiting.store (false);
        }

        const bool localStart = ! followingHost && (pending == Request::start || pending == Request::resume);
        if (localStart)
        {
            // "Start" rewinds, "continue" does not — the MIDI verbs, kept apart because a
            // player pressing start expects the top of the pattern.
            if (pending == Request::start)
            {
                if (wasPlaying) jumped.store (true);
                positionPpq.store (0.0);
            }
            if (externalClock.load() && ! haveClock.load()) clockSampleCounter.store (0);
            playing.store (true);
        }

        // External mode: the master's ticks move the playhead, so a slave that has heard
        // nothing recently must not free-run past its master.
        if (externalClock.load() && ! followingHost)
        {
            const auto samplesSinceTick = clockSampleCounter.fetch_add (numSamples) + numSamples;
            const auto timeoutSamples = (std::int64_t) (sampleRate * clockTimeoutMs / 1000.0);
            if ((haveClock.load() || playing.load()) && samplesSinceTick > timeoutSamples)
            {
                externalClockLost.store (true);
                haveClock.store (false);
                playing.store (false);
            }
        }
        else
        {
            externalClockLost.store (false);
        }

        const double phaseCorrection = linkActive.load()
            ? syncLinkBlock (block, localStart, seek, followingHost, sampleRate, numSamples) : 0.0;

        const bool nowPlaying = playing.load();
        block.playing = nowPlaying;
        block.justStarted = nowPlaying && ! wasPlaying;
        block.justStopped = wasPlaying && ! nowPlaying;

        const auto hostBpm = hostTempoBpm.load();
        const auto bpm = followingHost && hostBpm > 0.0 ? hostBpm : tempoBpm.load();
        block.ppqPerSample = sampleRate > 0.0 ? bpm / 60.0 * (1.0 + phaseCorrection) / sampleRate : 0.0;
        block.startPpq = positionPpq.load();
        if (nowPlaying && externalClock.load() && !followingHost)
        {
            if (seek || localStart || (!slaveWindowActive && slaveAnchorOffset < 0))
                anchorSlaveWindow (positionPpq.load(), 0);
            if (slaveAnchorOffset >= 0)
            {
                slaveWindowEnd = slaveAnchorPpq;
                block.leadingSamples = clampTo (0, numSamples, slaveAnchorOffset);
            }
            block.startPpq = slaveWindowEnd;
            if (lastPulseOffset >= block.leadingSamples)
            {
                // The master owns the phase. Correct the speed between pulses without
                // jumping back into a window that the sequencer already rendered.
                const double predicted = block.startPpq
                    + (lastPulseOffset - block.leadingSamples) * block.ppqPerSample;
                const double error = lastPulsePpq - predicted;
                block.ppqPerSample *= 1.0 + clampTo (-0.05, 0.05, error * 2.0);
            }
            slaveWindowActive = true;
        }
        else slaveWindowActive = false;
        slaveAnchorOffset = lastPulseOffset = -1;
        block.endPpq = nowPlaying ? block.startPpq + block.ppqPerSample * (numSamples - block.leadingSamples)
                                  : block.startPpq;

        if (slaveWindowActive) slaveWindowEnd = block.endPpq;

        if (followingHost)
        {
            expectedHostPosition.store (block.endPpq);
            hostBlockSpan.store (block.endPpq - block.startPpq);
        }

        // Under host sync the next block's start comes from the host, not from here: writing
        // an integrated position would fight the playhead and drift against it.
        if (nowPlaying && ! followingHost && ! externalClock.load())
            positionPpq.store (block.endPpq);

        if (externalClock.load())
        {
            const bool started = externalJustStarted.exchange (false);
            const bool stopped = externalJustStopped.exchange (false);
            block.justStarted |= ! followingHost && nowPlaying && started;
            block.justStopped |= ! followingHost && stopped;
        }

        return block;
    }

    /** True once per jump, for the scheduler to release what it was holding. */
    bool consumeJumped() noexcept                   { return jumped.exchange (false); }

    /** Audio thread: one 0xF8 tick from the master, at `sampleOffset` into the current block.
        Twenty-four ticks make a quarter note; the interval between them is the tempo. */
    void handleExternalClockTick (int sampleOffset, double sampleRate) noexcept
    {
        if (! externalClock.load() || (hostSync.load() && haveHostPosition.load()))
            return;

        // The counter is relative to the start of this callback. advance() adds its length.
        const auto samplesSinceLast = clockSampleCounter.exchange (-static_cast<std::int64_t> (sampleOffset)) + sampleOffset;
        externalClockLost.store (false);

        if (haveClock.load() && samplesSinceLast > 0 && sampleRate > 0.0)
        {
            const auto secondsPerTick = (double) samplesSinceLast / sampleRate;
            const auto bpm = 60.0 / (secondsPerTick * 24.0);
            if (bpm >= 20.0 && bpm <= 300.0)
            {
                // A light average: MIDI clock jitters, and a tempo readout that flickers is
                // worse than one that settles a beat late.
                const auto smoothed = tempoBpm.load() * 0.8 + bpm * 0.2;
                tempoBpm.store (smoothed);
            }
        }

        haveClock.store (true);

        // The tick itself is the position: one twenty-fourth of a quarter note. Following the
        // count rather than integrating our own tempo is what keeps a slave from drifting.
        if (playing.load())
        {
            lastPulseOffset = sampleOffset;
            lastPulsePpq = positionPpq.load();
            if (!slaveWindowActive && slaveAnchorOffset < 0) anchorSlaveWindow (lastPulsePpq, sampleOffset);
            positionPpq.store (lastPulsePpq + 1.0 / 24.0);
        }
    }

    /** Audio thread: 0xFA / 0xFB / 0xFC from the master. */
    void handleExternalTransport (bool isStart, bool isContinue, bool isStop, int offset = 0) noexcept
    {
        if (! externalClock.load() || (hostSync.load() && haveHostPosition.load()))
            return;

        if ((isStart || isContinue) && ! haveClock.load())
            clockSampleCounter.store (-static_cast<std::int64_t> (offset));
        if (isStop)
        {
            if (playing.exchange (false))
                externalJustStopped.store (true);
        }
        if (isStart)
        {
            anchorSlaveWindow (0.0, offset);
            positionPpq.store (0.0);
            if (playing.exchange (true))
                jumped.store (true);
            else
                externalJustStarted.store (true);
        }
        if (isContinue && !playing.exchange (true))
        {
            anchorSlaveWindow (positionPpq.load(), offset);
            externalJustStarted.store (true);
        }
    }

    /** Scans a block's MIDI for clock and transport bytes. Cheap, and only when slaved. */
    void consumeExternalClock (const MidiBuffer& midi, double sampleRate) noexcept
    {
        if (! externalClock.load() || (hostSync.load() && haveHostPosition.load()))
            return;

        for (const auto metadata : midi)
        {
            const auto message = metadata.getMessage();
            if (message.isMidiClock())
                handleExternalClockTick (metadata.samplePosition, sampleRate);
            else if (message.isSongPositionPointer())
            {
                positionPpq.store (message.getSongPositionPointerMidiBeat() / 4.0);
                anchorSlaveWindow (positionPpq.load(), metadata.samplePosition);
                jumped.store (true);
            }
            else if (message.isMidiStart() || message.isMidiContinue() || message.isMidiStop())
                handleExternalTransport (message.isMidiStart(), message.isMidiContinue(),
                                         message.isMidiStop(), metadata.samplePosition);
        }
    }

    // -- launch quantization ---------------------------------------------------------------

    /** The length of one quantization unit in quarter notes; 0 for `immediate`. */
    double quantizeLengthPpq (Quantize q) const noexcept
    {
        const auto beat = 4.0 / (double) tsDenominator.load();
        switch (q)
        {
            case Quantize::immediate: return 0.0;
            case Quantize::sixteenth: return beat * 0.25;
            case Quantize::eighth:    return beat * 0.5;
            case Quantize::beat:      return beat;
            case Quantize::halfBar:   return barLengthPpq() * 0.5;
            case Quantize::bar:       return barLengthPpq();
            case Quantize::twoBars:   return barLengthPpq() * 2.0;
            case Quantize::fourBars:  return barLengthPpq() * 4.0;
        }
        return barLengthPpq();
    }

    /** The first boundary at or after `fromPpq`. `immediate` returns fromPpq itself, so a
        caller can treat every launch the same way and let the quantization decide. */
    double nextBoundary (double fromPpq, Quantize q) const noexcept
    {
        const auto unit = quantizeLengthPpq (q);
        if (unit <= 0.0)
            return fromPpq;

        const auto index = std::ceil (fromPpq / unit - 1.0e-9);
        return index * unit;
    }

    static constexpr double clockTimeoutMs = 500.0;

private:
    // Audio-thread state. The displayed MIDI position counts received pulses. Render
    // windows interpolate between them so each sample of the song is scheduled once.
    void anchorSlaveWindow (double ppq, int offset) noexcept
    {
        slaveAnchorPpq = ppq;
        slaveAnchorOffset = offset;
    }
    bool slaveWindowActive = false;
    double slaveWindowEnd = 0.0, slaveAnchorPpq = 0.0, lastPulsePpq = 0.0;
    int slaveAnchorOffset = -1, lastPulseOffset = -1;

    double syncLinkBlock (BlockTime& block, bool localStart, bool seek, bool followingHost,
                          double sampleRate, int numSamples)
    {
        const SpinLock::ScopedTryLockType lock (linkLock);
        if (! lock.isLocked() || ! linkSession || sampleRate <= 0) return 0;
        if (followingHost || externalClock.load())
        {
            linkWaiting.store (false);
            linkNeedsAnchor = true;
            return 0;
        }
        double phaseCorrection = 0;
        const bool anchor = localStart || (playing.load() && (seek || linkNeedsAnchor))
                            || (linkWaiting.load() && seek);
        linkNeedsAnchor = false;
        const double target = anchor ? positionPpq.load() : -1.0;
        const auto clock = linkSession->read (barLengthPpq(), target, linkTempo.exchange (0), linkLatency.load());
        const double bpm = clampTo (20.0, 300.0, clock.tempo);
        tempoBpm.store (bpm);
        if (anchor)
        {
            linkStartBeat = target;
            linkWaiting.store (true);
        }
        if (linkWaiting.load())
        {
            const auto wait = (linkStartBeat - clock.beat) * 60.0 * sampleRate / bpm;
            if (std::ceil (wait) >= numSamples) playing.store (false);
            else
            {
                block.leadingSamples = clampTo (0, numSamples, (int) std::ceil (std::max (0.0, wait)));
                playing.store (true);
                linkWaiting.store (false);
            }
        }
        else if (playing.load())
        {
            // Adjust the slope, preserving contiguous musical windows and held notes
            // while the peer clock drifts against the audio interface's crystal.
            phaseCorrection = clampTo (-0.05, 0.05, (clock.beat - positionPpq.load()) * 2.0);
        }
        return phaseCorrection;
    }

    std::atomic<bool> linkActive { false };
    mutable SpinLock linkLock;
    std::unique_ptr<LinkSession> linkSession;
    std::atomic<double> linkTempo { 0 };
    std::atomic<int> linkLatency { 0 };
    std::atomic<bool> linkWaiting { false };
    bool linkNeedsAnchor = false;
    double linkStartBeat = 0;

    std::atomic<double> tempoBpm { 120.0 };
    std::atomic<int> tsNumerator { 4 };
    std::atomic<int> tsDenominator { 4 };
    std::atomic<double> positionPpq { 0.0 };
    std::atomic<double> expectedHostPosition { 0.0 };
    std::atomic<double> hostBlockSpan { 0.0 };      // beats the last host block covered
    std::atomic<double> hostTempoBpm { 0.0 };       // as the host gave it, not clamped; 0 = none yet
    std::atomic<double> requestedPosition { 0.0 };
    std::atomic<bool> playing { false };
    enum class Request { none, start, stop, resume };
    std::atomic<Request> request { Request::none };
    std::atomic<bool> positionRequested { false };
    std::atomic<bool> jumped { false };
    std::atomic<bool> externalClock { false };
    std::atomic<bool> hostSync { false };
    std::atomic<bool> haveHostPosition { false };
    std::atomic<bool> hostPlaying { false };
    std::atomic<bool> hostJumped { false };
    std::atomic<bool> externalJustStarted { false };
    std::atomic<bool> externalJustStopped { false };
    std::atomic<bool> haveClock { false };
    std::atomic<bool> externalClockLost { false };
    std::atomic<std::int64_t> clockSampleCounter { 0 };
};

} // namespace conspire::perf
