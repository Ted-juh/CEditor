#pragma once
#include "HostTypes.h"
#include <cr/Taps.h>   // ported: FeedbackTap is the rack's now (cr::FeedbackTap)
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace conspire::host
{
using cr::FeedbackTap;

class FeedbackFinder
{
public:
    FeedbackFinder()
    {
        // ported: the old framework's FFT and Hann window, ours. The window is scaled so its
        // mean is 1, so a steady tone keeps its level through it.
        double sum = 0;
        for (int i = 0; i < FeedbackTap::size; ++i)
            sum += window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / (FeedbackTap::size - 1)));
        for (auto& w : window) w = (float) (w * FeedbackTap::size / sum);
        for (int i = 0; i < FeedbackTap::size / 2; ++i)
            twiddles[(size_t) i] = std::polar (1.0f, (float) (-2.0 * pi * i / FeedbackTap::size));
    }

    // Called by the UI pump. A steady narrow peak is a candidate; only the
    // player's Apply command changes the sound.
    int poll (FeedbackTap& tap,double nowMs)
    {
        for (int i=0; i<FeedbackTap::backlog; ++i)
        {
            FeedbackTap::Stamp stamp;
            const bool available = tap.take (samples, stamp);
            if (stamp.generation != generation)
            {
                reset();
                generation = stamp.generation;
            }
            if (!available) break;
            const double maxGap = std::max (500.0, 2000.0 * FeedbackTap::size / stamp.rate);
            if (stamp.sequence != sequence + 1 || stamp.endMs-lastWindowMs > maxGap)
                clearTone();
            sequence = stamp.sequence;
            lastWindowMs = stamp.endMs;
            expiryMs = stamp.endMs + maxGap;
            if (nowMs <= expiryMs) analyse (stamp.rate);
            else clearTone();
        }
        if (nowMs > expiryMs) clearTone();
        return candidate;
    }

    void reset()
    {
        clearTone();
        lastWindowMs = expiryMs = 0;
        sequence = generation = 0;
    }

private:
    static constexpr double pi = 3.14159265358979323846;

    void clearTone() { anchorHz=stableSeconds=0; candidate=0; }

    /** |X[k]| for k in 0..size/2 of what is in bins (the windowed channel), into scratch
        (ported: what the old framework's frequency-only transform gave). Iterative radix-2, in
        place. */
    void magnitudes()
    {
        constexpr int n = FeedbackTap::size;
        for (int i = 0, j = 0; i < n; ++i)
        {
            if (i < j) std::swap (bins[(size_t) i], bins[(size_t) j]);
            int bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
        }
        for (int length = 2; length <= n; length <<= 1)
        {
            const int step = n / length;
            for (int start = 0; start < n; start += length)
                for (int k = 0; k < length / 2; ++k)
                {
                    const auto w = twiddles[(size_t) (k * step)];
                    const auto a = bins[(size_t) (start + k)];
                    const auto b = bins[(size_t) (start + k + length / 2)] * w;
                    bins[(size_t) (start + k)] = a + b;
                    bins[(size_t) (start + k + length / 2)] = a - b;
                }
        }
        for (int k = 0; k <= n / 2; ++k) scratch[(size_t) k] = std::abs (bins[(size_t) k]);
    }

    void analyse (double rate)
    {
        powers.fill(0);
        for (const auto& channel : samples)
        {
            scratch.fill(0);
            for (int i = 0; i < FeedbackTap::size; ++i)
                bins[(size_t) i] = { channel[(size_t) i] * window[(size_t) i], 0.0f };
            magnitudes();
            for (size_t i=0;i<powers.size();++i) powers[i]+=scratch[i]*scratch[i];
        }
        const double binHz=rate/FeedbackTap::size;
        const int first=clampTo(1,(int)powers.size()-2,roundToInt(55/binHz));
        const int end=clampTo(first+1,(int)powers.size()-1,roundToInt(16000/binHz)+1);
        const int peak=(int)std::distance(powers.begin(),std::max_element(powers.begin()+first,powers.begin()+end));
        double total=0;
        for (const auto power : powers) total += power;
        const double centre=powers[(size_t)peak], left=powers[(size_t)peak-1], right=powers[(size_t)peak+1];
        if (!std::isfinite(total) || centre<FeedbackTap::size*FeedbackTap::size*1e-5
            || centre < left || centre < right || centre+left+right < 0.38*total)
        { clearTone(); return; }
        const double a=std::log(left+1e-12), b=std::log(centre+1e-12), c=std::log(right+1e-12);
        const double denominator=a-2*b+c;
        const double offset=denominator < -1e-6 ? clampTo(-0.5,0.5,0.5*(a-c)/denominator) : 0;
        const double frequency=(peak+offset)*binHz;
        const int hz = roundToInt (frequency);
        if (! FeedbackTap::supportsNotch (hz, rate))
        { clearTone(); return; }
        if (anchorHz == 0 || std::abs (frequency-anchorHz) > std::max (binHz,anchorHz*.015))
        {
            clearTone();
            anchorHz = frequency;
        }
        stableSeconds += FeedbackTap::size/rate;
        if (stableSeconds >= .35) candidate = hz;
    }

    std::array<float,FeedbackTap::size> window {};
    std::array<std::complex<float>,FeedbackTap::size/2> twiddles {};
    std::array<std::complex<float>,FeedbackTap::size> bins {};
    FeedbackTap::Window samples;
    std::array<float,FeedbackTap::size*2> scratch;
    std::array<float,FeedbackTap::size/2> powers;
    uint64_t generation=0, sequence=0;
    double anchorHz=0,stableSeconds=0,lastWindowMs=0,expiryMs=0;
    int candidate=0;
};
}
