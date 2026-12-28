// cr/ChannelStrip.h — a live input's channel strip: high-pass, gate, four-band EQ, compressor.
//
// Sits on the input after its trim. The detectors link left and right, so a transient on one
// side cannot pull a stereo source across the mix. Settings arrive from the main thread through
// a flag the audio thread only tries: it never waits, and a change it misses lands next block.

#pragma once

#include "Dsp.h"

#include <cv/Value.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace cr
{

struct ChannelStripSettings
{
    bool highPass = false, gate = false, equalizer = false, compressor = false;
    float highPassHz = 80, gateDb = -50, thresholdDb = -18, ratio = 4;
    std::array<float, 4> hz { 100, 500, 2500, 10000 }, gain {};

    cv::Value toVar() const;
    /** Applies the fields present; false (and nothing changed) when any is out of range. */
    bool update (const cv::Value& fields);
};

class ChannelStripDsp
{
public:
    void set (const ChannelStripSettings& next) noexcept
    {
        while (busy.test_and_set (std::memory_order_acquire)) {}
        pending = next;
        busy.clear (std::memory_order_release);
        changed.store (true);
    }

    void prepare (double rate) noexcept
    {
        sampleRate = std::max (1.0, rate);
        attack = (float) -std::expm1 (-1.0 / (0.005 * sampleRate));
        release = (float) -std::expm1 (-1.0 / (0.100 * sampleRate));
        gateGain = compGain = 1;
        gateOpen = true;
        gateEnvelope = compEnvelope = 0;
        for (auto& channel : filters) for (auto& filter : channel) filter.reset();
        for (auto& mix : wet) mix.reset (sampleRate, 0.005);
        update (true);
    }

    /** Returns the deepest gain reduction this block, in dB. */
    float process (const AudioBlock& audio) noexcept
    {
        if (changed.load()) update (false);
        if (! current.highPass && ! current.gate && ! current.equalizer && ! current.compressor
            && std::none_of (wet.begin(), wet.end(), [] (const auto& m) { return m.smoothing(); }))
            return 0;
        const int channels = std::min (2, audio.channels());
        float lowest = 1;
        for (int i = 0; i < audio.frames(); ++i)
        {
            const float hp = wet[0].next(), gate = wet[1].next(), eq = wet[2].next(), comp = wet[3].next();
            float x[2] {}, peak = 0;
            for (int ch = 0; ch < channels; ++ch)
            {
                auto v = audio.channel (ch)[i];
                if (hp > 0) v += hp * (filters[(size_t) ch][0].process (v) - v);
                x[ch] = v;
                peak = std::max (peak, std::abs (v));
            }
            gateEnvelope = std::max (peak, gateEnvelope * (1 - release));
            gateOpen = gateEnvelope >= gateThreshold || (gateOpen && gateEnvelope > gateThreshold * 0.708f);
            gateGain += ((gateOpen ? 1.f : 0.f) - gateGain) * (gateOpen ? attack : release);
            const float g = 1 + gate * (gateGain - 1);
            peak = 0;
            for (int ch = 0; ch < channels; ++ch)
            {
                float v = x[ch] * g;
                if (eq > 0)
                {
                    float filtered = v;
                    for (size_t b = 1; b <= 4; ++b) filtered = filters[(size_t) ch][b].process (filtered);
                    v += eq * (filtered - v);
                }
                x[ch] = v;
                peak = std::max (peak, std::abs (v));
            }
            compEnvelope = std::max (peak, compEnvelope * (1 - release));
            const float desired = compEnvelope > compThreshold ? std::pow (compEnvelope / compThreshold, exponent) : 1.f;
            compGain += (desired - compGain) * (desired < compGain ? attack : release);
            const float reduction = 1 + comp * (compGain - 1);
            lowest = std::min (lowest, reduction);
            for (int ch = 0; ch < channels; ++ch) audio.channel (ch)[i] = x[ch] * reduction;
        }
        return -gainToDecibels (lowest);
    }

private:
    void update (bool preparing) noexcept
    {
        if (busy.test_and_set (std::memory_order_acquire)) { changed.store (true); return; }
        current = pending;
        changed.store (false);
        busy.clear (std::memory_order_release);

        const std::array<bool, 4> on { current.highPass, current.gate, current.equalizer, current.compressor };
        for (size_t i = 0; i < on.size(); ++i)
            if (preparing) wet[i].setCurrentAndTarget (on[i] ? 1.f : 0.f);
            else wet[i].setTarget (on[i] ? 1.f : 0.f);
        gateThreshold = decibelsToGain (current.gateDb);
        compThreshold = decibelsToGain (current.thresholdDb);
        exponent = 1.f / current.ratio - 1;
        const auto limit = [this] (float hz) { return std::min ((double) hz, sampleRate * 0.45); };
        for (auto& channel : filters)
        {
            channel[0].set (Biquad::highPass (sampleRate, limit (current.highPassHz)));
            for (size_t i = 0; i < 4; ++i)
            {
                const auto f = limit (current.hz[i]);
                const auto g = (double) decibelsToGain (current.gain[i]);
                channel[i + 1].set (i == 0 ? Biquad::lowShelf (sampleRate, f, 0.707, g)
                                  : i == 3 ? Biquad::highShelf (sampleRate, f, 0.707, g)
                                           : Biquad::peak (sampleRate, f, 1.0, g));
            }
        }
    }

    ChannelStripSettings current, pending;
    std::atomic_flag busy = ATOMIC_FLAG_INIT;
    std::atomic<bool> changed { true };
    std::array<std::array<BiquadFilter, 5>, 2> filters;
    std::array<LinearSmoother, 4> wet;
    double sampleRate = 44100;
    float attack = 1, release = 1, gateGain = 1, compGain = 1, gateThreshold = 0, compThreshold = 1, exponent = 0;
    float gateEnvelope = 0, compEnvelope = 0;
    bool gateOpen = true;
};

} // namespace cr
