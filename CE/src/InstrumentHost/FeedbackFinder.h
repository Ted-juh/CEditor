#pragma once
#include "FeedbackTap.h"
#include <juce_dsp/juce_dsp.h>

namespace ceditor::host
{
class FeedbackFinder
{
public:
    // Called by the UI pump. A steady narrow peak is a candidate; only the
    // player's Apply command changes the sound.
    int poll (FeedbackTap& tap,double nowMs)
    {
        double rate=0;
        if (nowMs-lastWindowMs > 500) reset();
        if (!tap.take(samples,rate)) return candidate;
        lastWindowMs=nowMs;
        if (!(rate>0)) { reset(); return 0; }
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
        const int first=juce::jlimit(1,(int)powers.size()-2,(int)std::ceil(55/binHz));
        const int end=juce::jlimit(first+1,(int)powers.size()-1,(int)(16000/binHz)+1);
        const int peak=(int)std::distance(powers.begin(),std::max_element(powers.begin()+first,powers.begin()+end));
        double total=0;
        for (int i=first;i<end;++i) total+=powers[i];
        const double centre=powers[peak], left=powers[peak-1], right=powers[peak+1];
        if (!std::isfinite(total) || centre<FeedbackTap::size*FeedbackTap::size*1e-5
            || centre+left+right < 0.38*total)
        { reset(); return 0; }
        const double a=std::log(left+1e-12), b=std::log(centre+1e-12), c=std::log(right+1e-12);
        const double denominator=a-2*b+c;
        const double offset=denominator < -1e-6 ? juce::jlimit(-0.5,0.5,0.5*(a-c)/denominator) : 0;
        const double frequency=(peak+offset)*binHz;
        if (std::abs(frequency-lastHz)>std::max(binHz,frequency*.015))
        { stableSeconds=0; candidate=0; }
        stableSeconds+=FeedbackTap::size/rate;
        lastHz=frequency;
        if (stableSeconds>=.35) candidate=juce::jlimit(55,16000,juce::roundToInt(frequency));
        return candidate;
    }
    void reset() { lastHz=0; stableSeconds=0; candidate=0; }

private:
    juce::dsp::FFT fft {FeedbackTap::order};
    juce::dsp::WindowingFunction<float> window {FeedbackTap::size,juce::dsp::WindowingFunction<float>::hann};
    FeedbackTap::Window samples;
    std::array<float,FeedbackTap::size*2> scratch;
    std::array<float,FeedbackTap::size/2> powers;
    double lastHz=0,stableSeconds=0,lastWindowMs=0;
    int candidate=0;
};
}
