// cr/Audio.h — the rack's audio block: channels × frames of float.
//
// AudioBuffer owns its samples and is sized on the main thread (allocate); AudioBlock is a view
// over some of its channels and frames, which is what a processor is handed on the audio thread.
// Nothing here allocates once a buffer is allocated.

#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace cr
{

class AudioBlock
{
public:
    AudioBlock() = default;
    AudioBlock (float* const* channelPointers, int numChannels, int numFrames) noexcept
        : pointers (channelPointers), channelCount (numChannels), frameCount (numFrames) {}

    int channels() const noexcept           { return channelCount; }
    int frames() const noexcept             { return frameCount; }
    float* channel (int index) const noexcept { return pointers[index]; }
    float* const* data() const noexcept     { return pointers; }

    /** The same channels, fewer frames (a block split at a MIDI event, or a short final chunk). */
    AudioBlock withFrames (int numFrames) const noexcept
    {
        return { pointers, channelCount, std::min (numFrames, frameCount) };
    }

    /** Channels [first, first + count) of this block. */
    AudioBlock withChannels (int first, int count) const noexcept
    {
        return { pointers + first, std::max (0, std::min (count, channelCount - first)), frameCount };
    }

    void clear() const noexcept
    {
        for (int c = 0; c < channelCount; ++c)
            std::fill (pointers[c], pointers[c] + frameCount, 0.0f);
    }

    void clear (int channelIndex) const noexcept
    {
        std::fill (pointers[channelIndex], pointers[channelIndex] + frameCount, 0.0f);
    }

private:
    float* const* pointers = nullptr;
    int channelCount = 0;
    int frameCount = 0;
};

class AudioBuffer
{
public:
    AudioBuffer() = default;
    AudioBuffer (int numChannels, int numFrames) { allocate (numChannels, numFrames); }

    AudioBuffer (const AudioBuffer& other) { *this = other; }
    AudioBuffer& operator= (const AudioBuffer& other)
    {
        if (this != &other)
        {
            samples = other.samples;
            channelCount = other.channelCount;
            frameCount = other.frameCount;
            rebuildPointers();
        }
        return *this;
    }
    AudioBuffer (AudioBuffer&&) noexcept = default;
    AudioBuffer& operator= (AudioBuffer&&) noexcept = default;

    /** Main thread: sizes the buffer and clears it. */
    void allocate (int numChannels, int numFrames)
    {
        channelCount = std::max (0, numChannels);
        frameCount = std::max (0, numFrames);
        samples.assign ((size_t) channelCount * (size_t) frameCount, 0.0f);
        rebuildPointers();
    }

    int channels() const noexcept { return channelCount; }
    int frames() const noexcept   { return frameCount; }
    float* channel (int index) noexcept { return pointers[(size_t) index]; }
    const float* channel (int index) const noexcept { return pointers[(size_t) index]; }

    AudioBlock block() noexcept               { return { pointers.data(), channelCount, frameCount }; }
    AudioBlock block (int numFrames) noexcept { return { pointers.data(), channelCount, std::min (numFrames, frameCount) }; }

    void clear() noexcept { std::fill (samples.begin(), samples.end(), 0.0f); }

private:
    void rebuildPointers()
    {
        pointers.resize ((size_t) channelCount);
        for (int c = 0; c < channelCount; ++c)
            pointers[(size_t) c] = samples.data() + (size_t) c * (size_t) frameCount;
    }

    std::vector<float> samples;
    std::vector<float*> pointers;
    int channelCount = 0;
    int frameCount = 0;
};

} // namespace cr
