#pragma once

#include "HostTypes.h"
#include <ca/AudioSystem.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace conspire::host
{
// A short coded click tolerates polarity reversal and rejects an unrelated loud transient.
// All storage is fixed before the driver callback starts. The published result counts samples
// between transmission and reception, including both interface buffers and converters.
// ported: a ca::AudioCallback (the old framework's device callback before).
class AudioLoopbackProbe final : public ca::AudioCallback
{
public:
    static constexpr int waiting = -1, noSignal = -2, deviceStopped = -3;

    void reset (double sampleRate)
    {
        elapsed = 0;
        limit = std::max (1024, roundToInt (sampleRate * 1.5));
        ring.fill (0.0f);
        result.store (waiting);
    }

    int samples() const noexcept { return result.load(); }

    void process (const float* input, float* output, int count) noexcept
    {
        for (int i = 0; i < count; ++i)
        {
            const float sample = input[i];
            output[i] = 0.0f;
            if (samples() != waiting) continue;

            const int age = elapsed - leadIn;
            if (isPositiveAndBelow (age, length))
                output[i] = amplitude * wave (age);
            ring[(size_t) elapsed % length] = sample;
            if (age >= length - 1 && std::abs (sample) > 0.0005f)
            {
                float dot = 0.0f, energy = 0.0f;
                for (int j = 0; j < length; ++j)
                {
                    const float value = ring[(size_t) (elapsed + 1 + j) % length];
                    dot += value * wave (j);
                    energy += value * value;
                }
                if (energy > length * 1.0e-6f && dot * dot > 0.85f * length * energy)
                    result.store (age - length + 1);
            }
            if (++elapsed >= limit && samples() == waiting) result.store (noSignal);
        }
    }

    void aboutToStart (const ca::StreamInfo&) override {}
    void stopped() override
    {
        int expected = waiting;
        result.compare_exchange_strong (expected, deviceStopped);
    }
    void process (const float* const* ins, int nIn,
        float* const* outs, int nOut, int count) override
    {
        for (int i = 1; i < nOut; ++i)
            if (outs[i]) std::fill (outs[i], outs[i] + count, 0.0f);
        if (nIn > 0 && ins[0] && nOut > 0 && outs[0]) process (ins[0], outs[0], count);
        else
        {
            if (nOut > 0 && outs[0]) std::fill (outs[0], outs[0] + count, 0.0f);
            stopped();
        }
    }
private:
    static constexpr int length = 62, leadIn = 512;
    static constexpr float amplitude = 0.05f;
    static float wave (int index) noexcept
    {
        constexpr unsigned code = 0x5e690f9b;
        return (code >> (index / 2) & 1u) ? 1.0f : -1.0f;
    }

    std::array<float, length> ring {};
    int elapsed = 0, limit = 0;
    std::atomic<int> result { deviceStopped };
};
}
