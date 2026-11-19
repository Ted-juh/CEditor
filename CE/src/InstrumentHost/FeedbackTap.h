#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>

namespace ceditor::host
{
// Lives only on Main and return nodes. The message thread consumes completed stereo
// windows; the audio thread never waits for the analyser.
class FeedbackTap
{
public:
    static constexpr int order = 12, size = 1 << order;
    using Window = std::array<std::array<float,size>,2>;

    void listen (bool enabled)
    {
        const juce::SpinLock::ScopedLockType guard (lock);
        count = 0;
        listening.store (enabled);
    }

    bool isListening() const { return listening.load(); }

    bool take (Window& destination, double& sampleRate)
    {
        const juce::SpinLock::ScopedLockType guard (lock);
        if (count != size) return false;
        destination = samples;
        sampleRate = capturedRate;
        count = 0;
        return true;
    }

    void prepare (double rate)
    {
        currentRate = rate;
        blend.reset (rate,0.008);
        blend.setCurrentAndTargetValue (1);
        active = 0;
        appliedHz = requestedHz.load();
        configure (active,appliedHz);
        const juce::SpinLock::ScopedLockType guard (lock);
        count = 0;
    }

    void setNotch (int hz) { requestedHz.store (hz); }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int channels = juce::jmin (2,buffer.getNumChannels());
        if (!channels) return;
        const int desired = requestedHz.load();
        if (desired != appliedHz && !blend.isSmoothing())
        {
            active = 1-active;
            appliedHz = desired;
            configure (active,desired);
            blend.setCurrentAndTargetValue (0);
            blend.setTargetValue (1);
        }
        if (blend.isSmoothing() || enabled[active])
        {
            juce::ScopedNoDenormals denormals;
            for (int i=0;i<buffer.getNumSamples();++i)
            {
                const float mix=blend.getNextValue();
                for (int ch=0;ch<channels;++ch)
                {
                    auto& sample=buffer.getWritePointer(ch)[i];
                    const auto filtered=enabled[active] ? filters[active][ch].processSingleSampleRaw(sample) : sample;
                    if (mix<1)
                    {
                        const auto old=enabled[1-active] ? filters[1-active][ch].processSingleSampleRaw(sample) : sample;
                        sample=old+mix*(filtered-old);
                    }
                    else sample=filtered;
                }
            }
        }
        if (!listening.load()) return;
        const juce::SpinLock::ScopedTryLockType guard (lock);
        if (!guard.isLocked() || !listening.load()) return;
        const int amount=juce::jmin (size-count,buffer.getNumSamples());
        if (amount == 0) return;
        for (int ch=0;ch<2;++ch)
            std::copy_n (buffer.getReadPointer (juce::jmin(ch,channels-1)),amount,samples[ch].data()+count);
        capturedRate=currentRate;
        count+=amount;
    }

private:
    void configure (int bank,int hz)
    {
        enabled[bank] = hz > 0 && hz < currentRate * 0.49;
        if (!enabled[bank]) return;
        const auto c = juce::IIRCoefficients::makePeakFilter (currentRate,(double)hz,8.0,juce::Decibels::decibelsToGain(-12.0));
        for (auto& filter: filters[bank]) { filter.reset(); filter.setCoefficients(c); }
    }
    std::array<std::array<juce::SingleThreadedIIRFilter,2>,2> filters;
    juce::SmoothedValue<float> blend;
    int active=0, appliedHz=0, count=0;
    bool enabled[2] {};
    double currentRate=44100, capturedRate=44100;
    Window samples {};
    std::atomic<bool> listening {false};
    std::atomic<int> requestedHz {0};
    juce::SpinLock lock;
};
}
