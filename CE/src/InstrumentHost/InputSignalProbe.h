#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <array>
#include <atomic>
#include <cmath>

namespace ceditor::host
{
// Read-only audio callback. Only the first eligible onset is kept between UI polls.
class InputSignalProbe final : public juce::AudioIODeviceCallback
{
public:
    void arm (const std::array<bool,64>& allowed, int width)
    {
        eligible = allowed;
        stereo = width == 2;
        first.store (-1);
        for (auto& peak : peaks) peak.store (0);
    }
    int detected() const noexcept { return first.load(); }
    float takePeak (int ch) noexcept { return peaks[(size_t)ch].exchange (0.0f); }

    void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext (const float* const* ins, int nIn, float* const* outs,
        int nOut, int count, const juce::AudioIODeviceCallbackContext&) override
    {
        for (int i=0;i<nOut;++i)
            if (outs[i]) juce::FloatVectorOperations::clear (outs[i],count);
        const int n = juce::jmin (64,nIn);
        int earliest = count, chosen = -1;
        for (int ch=0;ch<n;++ch)
        {
            const float* input = ins[ch];
            if (!input) continue;
            float peak = 0;
            for (int i=0;i<count;++i)
            {
                const auto level = std::abs (input[i]);
                peak = juce::jmax (peak,level);
                const int candidate = stereo ? ch - ch%2 : ch;
                if (i < earliest && level >= 0.0158f && eligible[(size_t)candidate])
                {
                    earliest=i;
                    chosen=candidate;
                }
            }
            auto held = peaks[(size_t)ch].load();
            while (peak > held && !peaks[(size_t)ch].compare_exchange_weak (held,peak)) {}
        }
        int idle = -1;
        if (chosen >= 0) first.compare_exchange_strong (idle,chosen);
    }
private:
    std::array<std::atomic<float>,64> peaks {};
    std::array<bool,64> eligible {};
    std::atomic<int> first {-1};
    bool stereo = false;
};
}
