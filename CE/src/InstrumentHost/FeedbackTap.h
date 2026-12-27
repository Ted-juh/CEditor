#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

namespace conspire::host
{
// Lives only on Main and return nodes. The message thread consumes completed stereo
// windows; the audio thread never waits for the analyser.
class FeedbackTap
{
public:
    static constexpr int order = 12, size = 1 << order;
    using Window = std::array<std::array<float,size>,2>;

    static constexpr int backlog = 8;
    struct Stamp
    {
        uint64_t generation = 0, sequence = 0;
        double rate = 0, endMs = 0;
    };

    void listen (bool enabled)
    {
        const juce::SpinLock::ScopedLockType guard (lock);
        resetCapture();
        if (enabled) windows.resize (backlog + 1); // includes the unfinished window
        else std::vector<Window>().swap (windows);
        listening.store (enabled);
    }

    bool isListening() const { return listening.load(); }

    bool take (Window& destination, Stamp& stamp)
    {
        const juce::SpinLock::ScopedLockType guard (lock);
        stamp.generation = generation;
        if (! ready) return false;
        destination = windows[readIndex];
        stamp = stamps[readIndex];
        readIndex = (readIndex + 1) % (backlog + 1);
        --ready;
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
        resetCapture();
    }

    static bool supportsNotch (int hz, double rate)
    {
        return hz >= 55 && hz <= 16000 && hz < rate * 0.49;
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
        if (!guard.isLocked()) { missedBlock = true; return; }
        if (!listening.load() || !std::isfinite (currentRate) || currentRate <= 0) return;
        if (missedBlock) { resetCapture(); missedBlock = false; }

        const auto blockEnd = juce::Time::getMillisecondCounterHiRes();
        for (int offset=0; offset<buffer.getNumSamples();)
        {
            const int amount = std::min (size-count, buffer.getNumSamples()-offset);
            for (int ch=0; ch<2; ++ch)
                std::copy_n (buffer.getReadPointer (std::min (ch, channels-1), offset), amount,
                             windows[writeIndex][ch].data()+count);
            offset += amount;
            count += amount;
            if (count != size) continue;

            stamps[writeIndex] = { generation, ++sequence, currentRate,
                                   blockEnd - 1000.0 * (buffer.getNumSamples()-offset) / currentRate };
            writeIndex = (writeIndex + 1) % (backlog + 1);
            if (ready == backlog) readIndex = (readIndex + 1) % (backlog + 1);
            else ++ready;
            count = 0;
        }
    }

private:
    void resetCapture()
    {
        ++generation;
        sequence = 0;
        count = ready = readIndex = writeIndex = 0;
    }

    void configure (int bank,int hz)
    {
        enabled[bank] = supportsNotch (hz, currentRate);
        if (!enabled[bank]) return;
        const auto c = juce::IIRCoefficients::makePeakFilter (currentRate,(double)hz,8.0,juce::Decibels::decibelsToGain(-12.0));
        for (auto& filter: filters[bank]) { filter.reset(); filter.setCoefficients(c); }
    }
    std::array<std::array<juce::SingleThreadedIIRFilter,2>,2> filters;
    juce::SmoothedValue<float> blend;
    int active=0, appliedHz=0, count=0;
    bool enabled[2] {};
    double currentRate=44100;
    bool missedBlock=false; // audio thread only
    uint64_t generation=0, sequence=0;
    int ready=0, readIndex=0, writeIndex=0;
    std::vector<Window> windows;
    std::array<Stamp,backlog+1> stamps {};
    std::atomic<bool> listening {false};
    std::atomic<int> requestedHz {0};
    juce::SpinLock lock;
};
}
