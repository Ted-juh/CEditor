// cr/Dsp.h — the small pieces of signal processing the rack's own stages are built from:
// decibels, a linear smoother, the second-order filters of the master EQ and the channel strip
// (the formulas of Robert Bristow-Johnson's "Audio EQ Cookbook"), and a stereo peak meter that
// the main thread drains.

#pragma once

#include "Audio.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace cr
{

constexpr double pi = 3.14159265358979323846;

/** -100 dB and below is silence, both ways. */
inline float decibelsToGain (float db) noexcept
{
    return db > -100.0f ? std::pow (10.0f, db * 0.05f) : 0.0f;
}

inline float gainToDecibels (float gain) noexcept
{
    return gain > 0.0f ? std::max (-100.0f, 20.0f * std::log10 (gain)) : -100.0f;
}

/** A value that moves to its target in a straight line over a fixed time. */
class LinearSmoother
{
public:
    void reset (double sampleRate, double seconds) noexcept
    {
        steps = std::max (1, (int) std::floor (sampleRate * seconds));
        setCurrentAndTarget (target);
    }
    void setCurrentAndTarget (float value) noexcept { current = target = value; remaining = 0; }
    void setTarget (float value) noexcept
    {
        if (value == target) return;
        target = value;
        remaining = steps;
        increment = (target - current) / (float) steps;
    }
    float next() noexcept
    {
        if (remaining <= 0) return target;
        if (--remaining == 0) current = target;
        else current += increment;
        return current;
    }
    bool smoothing() const noexcept { return remaining > 0; }

private:
    float current = 0, target = 0, increment = 0;
    int steps = 1, remaining = 0;
};

/** Normalised second-order coefficients: y = c0 x + c1 x1 + c2 x2 - c3 y1 - c4 y2. */
struct Biquad
{
    double c[5] { 1, 0, 0, 0, 0 };

    static Biquad normalised (double b0, double b1, double b2, double a0, double a1, double a2) noexcept
    {
        Biquad q;
        const double inv = 1.0 / a0;
        q.c[0] = b0 * inv; q.c[1] = b1 * inv; q.c[2] = b2 * inv; q.c[3] = a1 * inv; q.c[4] = a2 * inv;
        return q;
    }

    static Biquad highPass (double rate, double hz, double q = 0.70710678118654752) noexcept
    {
        const double w = 2.0 * pi * hz / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        return normalised ((1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
    }

    /** `gain` is linear amplitude at the shelf; the cookbook's A is its square root. */
    static Biquad lowShelf (double rate, double hz, double q, double gain) noexcept
    {
        const double a = std::sqrt (std::max (gain, 0.0)), w = 2.0 * pi * hz / rate;
        const double cw = std::cos (w), beta = std::sin (w) * std::sqrt (a) / q;
        return normalised (a * ((a + 1) - (a - 1) * cw + beta),
                           2 * a * ((a - 1) - (a + 1) * cw),
                           a * ((a + 1) - (a - 1) * cw - beta),
                           (a + 1) + (a - 1) * cw + beta,
                           -2 * ((a - 1) + (a + 1) * cw),
                           (a + 1) + (a - 1) * cw - beta);
    }

    static Biquad highShelf (double rate, double hz, double q, double gain) noexcept
    {
        const double a = std::sqrt (std::max (gain, 0.0)), w = 2.0 * pi * hz / rate;
        const double cw = std::cos (w), beta = std::sin (w) * std::sqrt (a) / q;
        return normalised (a * ((a + 1) + (a - 1) * cw + beta),
                           -2 * a * ((a - 1) + (a + 1) * cw),
                           a * ((a + 1) + (a - 1) * cw - beta),
                           (a + 1) - (a - 1) * cw + beta,
                           2 * ((a - 1) - (a + 1) * cw),
                           (a + 1) - (a - 1) * cw - beta);
    }

    static Biquad peak (double rate, double hz, double q, double gain) noexcept
    {
        const double a = std::sqrt (std::max (gain, 0.0)), w = 2.0 * pi * hz / rate;
        const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        return normalised (1 + alpha * a, -2 * cw, 1 - alpha * a, 1 + alpha / a, -2 * cw, 1 - alpha / a);
    }
};

/** One channel of a second-order filter, transposed direct form II. */
class BiquadFilter
{
public:
    void set (const Biquad& q) noexcept { coefficients = q; }
    void reset() noexcept { z0 = z1 = 0; }
    float process (float x) noexcept
    {
        const auto* c = coefficients.c;
        const double y = c[0] * x + z0;
        z0 = c[1] * x - c[3] * y + z1;
        z1 = c[2] * x - c[4] * y;
        return (float) y;
    }

private:
    Biquad coefficients;
    double z0 = 0, z1 = 0;
};

/** Peaks since the last drain, per side. The audio thread captures; any thread drains. */
class PeakMeter
{
public:
    struct Reading { float left = 0, right = 0; };

    void capture (const AudioBlock& audio) noexcept
    {
        if (audio.channels() <= 0) return;
        float peaks[2] {};
        for (int c = 0; c < std::min (2, audio.channels()); ++c)
        {
            const float* samples = audio.channel (c);
            for (int i = 0; i < audio.frames(); ++i)
                peaks[c] = std::max (peaks[c], std::abs (samples[i]));
        }
        if (audio.channels() == 1) peaks[1] = peaks[0];
        raise (left, peaks[0]);
        raise (right, peaks[1]);
    }

    Reading drain() noexcept { return { left.exchange (0.0f), right.exchange (0.0f) }; }

private:
    static void raise (std::atomic<float>& slot, float value) noexcept
    {
        if (! std::isfinite (value)) return;
        auto seen = slot.load();
        while (seen < value && ! slot.compare_exchange_weak (seen, value)) {}
    }

    std::atomic<float> left { 0.0f }, right { 0.0f };
};

} // namespace cr
