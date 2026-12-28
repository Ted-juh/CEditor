// Common.h — what the backends share: picking devices and channels, the buffers a callback gets,
// and the factories AudioSystem::create calls.

#pragma once

#include "ca/AudioSystem.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace ca::detail
{

std::unique_ptr<AudioSystem> makeAlsaSystem();
std::unique_ptr<AudioSystem> makeWasapiSystem();
std::unique_ptr<AudioSystem> makeCoreAudioSystem();

/** Raises the calling thread to the realtime class where the system lets us (SCHED_FIFO on Linux,
    when the user may); quietly leaves it as it is where not. Windows threads use MMCSS instead. */
void raiseAudioThreadPriority();

/** The channels the setup asked for that the device has, or all of them when it asked for none. */
inline std::vector<int> activeChannels (const std::vector<int>& asked, int available)
{
    std::vector<int> out;
    if (asked.empty())
        for (int i = 0; i < available; ++i)
            out.push_back (i);
    else
        for (int c : asked)
            if (c >= 0 && c < available && std::find (out.begin(), out.end(), c) == out.end())
                out.push_back (c);
    std::sort (out.begin(), out.end());
    return out;
}

/** The device listed with this id, else the first with this name that has channels the right way. */
inline const DeviceInfo* findDevice (const std::vector<DeviceInfo>& list, const std::string& id,
                                     const std::string& name, bool input)
{
    for (const auto& d : list)
        if (d.id == id)
            return &d;
    if (! name.empty())
        for (const auto& d : list)
            if (d.name == name && (input ? d.inputChannels : d.outputChannels) > 0)
                return &d;
    return nullptr;
}

/** The common rate nearest to `wanted` among `rates`, or `wanted` when the list is empty. */
inline double nearestRate (const std::vector<double>& rates, double wanted)
{
    if (rates.empty())
        return wanted;
    double best = rates.front();
    for (double r : rates)
        if (std::abs (r - wanted) < std::abs (best - wanted))
            best = r;
    return best;
}

/** Non-interleaved float channels of one block, with the pointer arrays the callback takes. */
struct Block
{
    std::vector<std::vector<float>> in, out;
    std::vector<const float*> inPtrs;
    std::vector<float*> outPtrs;
    int frames = 0;

    void setSize (int numIn, int numOut, int numFrames)
    {
        frames = numFrames;
        in.assign ((size_t) numIn, std::vector<float> ((size_t) numFrames, 0.0f));
        out.assign ((size_t) numOut, std::vector<float> ((size_t) numFrames, 0.0f));
        inPtrs.clear();
        outPtrs.clear();
        for (auto& c : in) inPtrs.push_back (c.data());
        for (auto& c : out) outPtrs.push_back (c.data());
    }

    void clearOut()
    {
        for (auto& c : out)
            std::fill (c.begin(), c.end(), 0.0f);
    }

    void run (AudioCallback& cb)
    {
        clearOut();
        cb.process (inPtrs.data(), (int) in.size(), outPtrs.data(), (int) out.size(), frames);
    }
};

} // namespace ca::detail
