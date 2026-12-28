#pragma once
#include "HostTypes.h"
#include <ca/AudioSystem.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace conspire::host
{
// Read-only audio callback. Only the first eligible onset is kept between UI polls.
// ported: a ca::AudioCallback; the active inputs come from the stream's info, as device channel
// indices, where the old device gave them as a bit mask.
class InputSignalProbe final : public ca::AudioCallback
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

    void setActiveInputs (const std::vector<int>& activeInputs)
    {
        int next = 0;
        for (const int channel : activeInputs)
            if (channel >= 0 && next < 64) physicalInputs[(size_t) next++] = channel;
        mappedInputs = next;
    }
    void aboutToStart (const ca::StreamInfo& info) override
    {
        setActiveInputs (info.activeInputs);
    }
    void stopped() override {}
    void process (const float* const* ins, int nIn, float* const* outs, int nOut, int count) override
    {
        for (int i=0;i<nOut;++i)
            if (outs[i]) std::fill (outs[i],outs[i]+count,0.0f);
        const int n = std::min (64,nIn);
        int earliest = count, chosen = -1;
        for (int ch=0;ch<n;++ch)
        {
            // Most drivers pack the enabled inputs. Some supply the entire pointer
            // array with nulls for disabled channels.
            const int physical = mappedInputs == nIn ? physicalInputs[(size_t)ch] : ch;
            if (! isPositiveAndBelow (physical, 64)) continue;
            const float* input = ins[ch];
            if (!input) continue;
            float peak = 0;
            for (int i=0;i<count;++i)
            {
                const auto level = std::abs (input[i]);
                peak = std::max (peak,level);
                const int candidate = stereo ? physical - physical%2 : physical;
                if (i < earliest && level >= 0.0158f && eligible[(size_t)candidate])
                {
                    earliest=i;
                    chosen=candidate;
                }
            }
            auto held = peaks[(size_t)physical].load();
            while (peak > held && !peaks[(size_t)physical].compare_exchange_weak (held,peak)) {}
        }
        int idle = -1;
        if (chosen >= 0) first.compare_exchange_strong (idle,chosen);
    }
private:
    std::array<std::atomic<float>,64> peaks {};
    std::array<bool,64> eligible {};
    std::atomic<int> first {-1};
    std::array<int,64> physicalInputs {};
    int mappedInputs = -1;
    bool stereo = false;
};
}
