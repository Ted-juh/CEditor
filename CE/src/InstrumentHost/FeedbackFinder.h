#pragma once
#include "FeedbackTap.h"
#include <juce_dsp/juce_dsp.h>

namespace conspire::host
{
class FeedbackFinder
{
public:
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
    void clearTone() { anchorHz=stableSeconds=0; candidate=0; }

    void analyse (double rate)
    {
        powers.fill(0);
        for (const auto& channel : samples)
        {
            scratch.fill(0);
            std::copy(channel.begin(),channel.end(),scratch.begin());
            window.multiplyWithWindowingTable(scratch.data(),FeedbackTap::size);
            fft.performFrequencyOnlyForwardTransform(scratch.data(),true);
            for (size_t i=0;i<powers.size();++i) powers[i]+=scratch[i]*scratch[i];
        }
        const double binHz=rate/FeedbackTap::size;
        const int first=juce::jlimit(1,(int)powers.size()-2,juce::roundToInt(55/binHz));
        const int end=juce::jlimit(first+1,(int)powers.size()-1,juce::roundToInt(16000/binHz)+1);
        const int peak=(int)std::distance(powers.begin(),std::max_element(powers.begin()+first,powers.begin()+end));
        double total=0;
        for (const auto power : powers) total += power;
        const double centre=powers[peak], left=powers[peak-1], right=powers[peak+1];
        if (!std::isfinite(total) || centre<FeedbackTap::size*FeedbackTap::size*1e-5
            || centre < left || centre < right || centre+left+right < 0.38*total)
        { clearTone(); return; }
        const double a=std::log(left+1e-12), b=std::log(centre+1e-12), c=std::log(right+1e-12);
        const double denominator=a-2*b+c;
        const double offset=denominator < -1e-6 ? juce::jlimit(-0.5,0.5,0.5*(a-c)/denominator) : 0;
        const double frequency=(peak+offset)*binHz;
        const int hz = juce::roundToInt (frequency);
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

    juce::dsp::FFT fft {FeedbackTap::order};
    juce::dsp::WindowingFunction<float> window {FeedbackTap::size,juce::dsp::WindowingFunction<float>::hann};
    FeedbackTap::Window samples;
    std::array<float,FeedbackTap::size*2> scratch;
    std::array<float,FeedbackTap::size/2> powers;
    uint64_t generation=0, sequence=0;
    double anchorHz=0,stableSeconds=0,lastWindowMs=0,expiryMs=0;
    int candidate=0;
};
}
