// cr/MasterEq.h — the master EQ: a four-band parametric (low shelf, two peaks, high shelf) or a
// graphic EQ of 4, 8, 16 or 32 bands, with an output trim, on the main pair before the fader.
//
// Settings are published from the main thread as a block of atomics under a revision counter;
// the audio thread reads them only when the counter says the block is whole, smooths every
// parameter, and never allocates or locks.

#pragma once

#include "Dsp.h"

#include <cv/Value.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace cr
{

struct MasterEqSettings
{
    bool enabled = false;
    float output = 0;
    std::array<float, 4> frequency { 100, 500, 2500, 10000 };
    std::array<float, 4> gain {};
    std::array<float, 4> q { 0.707f, 1, 1, 0.707f };

    using Curve = std::array<float, 32>;
    static constexpr std::array<int, 8> centres { 63, 125, 250, 500, 1000, 2000, 4000, 8000 };
    static constexpr std::array<const char*, 5> presets { "Flat", "Warm", "Presence", "User 1", "User 2" };
    bool graphic = false;
    Curve graphicGain {};
    std::array<Curve, 2> userCurves {};
    int preset = 0;   // -1: a curve edited by hand

    int bandCount = 8, bank = 0;
    struct SavedSize
    {
        Curve gain {};
        std::array<Curve, 2> users {};
        int preset = 0;
        bool visited = false;
    };
    std::array<SavedSize, 4> sizes {};

    static int sizeIndex (int n) { return n == 4 ? 0 : n == 8 ? 1 : n == 16 ? 2 : 3; }
    static int hz (int count, int i);
    static Curve interpolate (const Curve& old, int from, int to);
    void selectSize (int count);
    Curve curveFor (int index) const;

    cv::Value toVar() const;
    void update (const cv::Value& value);
};

class MasterEqDsp
{
public:
    void set (const MasterEqSettings& s) noexcept
    {
        revision.fetch_add (1);
        for (int stage = 0; stage < stages; ++stage)
        {
            const bool broad = s.graphic && s.bandCount == 4;
            const bool shelfLayout = ! s.graphic || broad;
            const int band = shelfLayout ? (stage == stages - 1 ? 3 : std::min (stage, 2))
                                         : std::clamp (stage - 1, 0, s.bandCount - 1);
            const bool used = shelfLayout ? stage <= 2 || stage == stages - 1 : stage >= 1 && stage <= s.bandCount;
            const float width = s.bandCount == 4 ? 0.707f : s.bandCount == 8 ? 1.414f : s.bandCount == 16 ? 2.2f : 4.32f;
            parameters[(size_t) stage * 3].store (s.graphic ? (float) MasterEqSettings::hz (s.bandCount, band) : s.frequency[(size_t) band]);
            parameters[(size_t) stage * 3 + 1].store (used ? (s.graphic ? s.graphicGain[(size_t) band] : s.gain[(size_t) band]) : 0.0f);
            parameters[(size_t) stage * 3 + 2].store (s.graphic ? width : s.q[(size_t) band]);
        }
        parameters[stages * 3].store (s.enabled ? 1.0f : 0.0f);
        parameters[stages * 3 + 1].store (s.output);
        revision.fetch_add (1);
    }

    void prepare (double sampleRate) noexcept
    {
        rate = sampleRate;
        read();
        current = target;
        states = {};
        lastFilterParams.fill (-1.0f);
    }

    void process (const AudioBlock& audio) noexcept
    {
        read();
        if (rate <= 0) return;
        for (int start = 0; start < audio.frames(); start += 32)
        {
            const int count = std::min (32, audio.frames() - start);
            const auto blend = (float) (1.0 - std::exp (-count / (rate * 0.02)));
            for (size_t i = 0; i < (size_t) parameterCount; ++i)
            {
                const auto next = current[i] + blend * (target[i] - current[i]);
                current[i] = next == current[i] || std::abs (next - target[i]) < 0.00001f ? target[i] : next;
            }

            std::array<int, stages> active {};
            int activeCount = 0;
            for (int b = 0; b < stages; ++b)
            {
                const auto k = (size_t) (3 * b);
                if (current[k + 1] == 0) { states[0][(size_t) b] = {}; states[1][(size_t) b] = {}; continue; }
                active[(size_t) activeCount++] = b;
                if (lastFilterParams[k] == current[k] && lastFilterParams[k + 1] == current[k + 1]
                    && lastFilterParams[k + 2] == current[k + 2]) continue;
                for (size_t j = 0; j < 3; ++j) lastFilterParams[k + j] = current[k + j];
                const double frequency = std::clamp ((double) current[k], 1.0, rate * 0.45);
                const double g = std::pow (10.0, current[k + 1] / 20.0);
                const double width = std::max (0.2, (double) current[k + 2]);
                coefficients[(size_t) b] = b == 0 ? Biquad::lowShelf (rate, frequency, width, g)
                                         : b == stages - 1 ? Biquad::highShelf (rate, frequency, width, g)
                                                           : Biquad::peak (rate, frequency, width, g);
            }
            const auto output = (float) std::pow (10.0, current[stages * 3 + 1] / 20.0);
            const auto mix = current[stages * 3];
            for (int ch = 0; ch < std::min (2, audio.channels()); ++ch)
                for (int n = start; n < start + count; ++n)
                {
                    const float dry = audio.channel (ch)[n];
                    double wet = dry;
                    for (int j = 0; j < activeCount; ++j)
                    {
                        const auto b = (size_t) active[(size_t) j];
                        const auto* c = coefficients[b].c;
                        auto& z = states[(size_t) ch][b];
                        const double y = c[0] * wet + z[0];
                        z[0] = c[1] * wet - c[3] * y + z[1];
                        z[1] = c[2] * wet - c[4] * y;
                        wet = y;
                    }
                    audio.channel (ch)[n] = dry + mix * ((float) wet * output - dry);
                }
        }
        // A sample that was not a number would stay in a band's memory, and the output with it,
        // until the next prepare: a band that holds one starts again from nothing.
        for (auto& channel : states)
            for (auto& z : channel)
                if (! std::isfinite (z[0]) || ! std::isfinite (z[1])) z = {};
    }

private:
    static constexpr int stages = 34, parameterCount = stages * 3 + 2;

    void read() noexcept
    {
        const auto before = revision.load();
        if (before & 1) return;
        std::array<float, parameterCount> values;
        for (size_t i = 0; i < (size_t) parameterCount; ++i) values[i] = parameters[i].load();
        if (revision.load() == before) target = values;
    }

    std::array<std::atomic<float>, parameterCount> parameters {};
    std::atomic<unsigned> revision { 0 };
    std::array<float, parameterCount> target {}, current {};
    std::array<std::array<std::array<double, 2>, stages>, 2> states {};
    std::array<Biquad, stages> coefficients {};
    std::array<float, stages * 3> lastFilterParams {};
    double rate = 0;
};

} // namespace cr
