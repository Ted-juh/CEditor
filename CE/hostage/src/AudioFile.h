#pragma once

#include "HostTypes.h"
#include <cr/Audio.h>

#include <cstdint>
#include <memory>
#include <optional>

// AudioFile — the audio files HoSTage reads and writes, on our own code (ported: the old
// framework's format readers and writers did this for the sample pads and the snapshot store).
//
// Read: WAV (PCM 8, 16, 24 and 32 bit, 32 and 64-bit float, the extensible header) and AIFF or
// AIFF-C (PCM big- or little-endian, 32 and 64-bit float). Nothing compressed: no FLAC, Ogg or
// MP3. Written: WAV, 16-bit PCM, which is all the snapshot store needs.

namespace conspire::host::audiofile
{

struct Info
{
    double sampleRate = 0;
    int channels = 0;
    std::int64_t frames = 0;
};

/** The file's rate, channels and length, read from its header alone; nothing when it is not a
    file this reads. */
std::optional<Info> readInfo (const fs::path& file);

/** The file's first `maxChannels` channels, as floats in -1..1, into `out` (sized here). False,
    with `out` left empty, when it cannot be read whole. */
bool read (const fs::path& file, cr::AudioBuffer& out, Info& info, int maxChannels = 2);

/** A file read a piece at a time (the backing-file player reads ahead of what it plays). Kept
    open while it lives; every call is on the one thread that owns it. */
class Stream
{
public:
    Stream();
    ~Stream();
    Stream (const Stream&) = delete;
    Stream& operator= (const Stream&) = delete;

    /** The file's rate, channels and length; nothing when it is not a file this reads. */
    std::optional<Info> open (const fs::path& file);

    /** `count` frames from `firstFrame` into `left` and `right` (a mono file's one channel into
        both). Returns the frames read: fewer than asked at the file's end, or when a read fails. */
    int read (std::int64_t firstFrame, int count, float* left, float* right);

private:
    struct State;
    std::unique_ptr<State> state;
};

/** Writes `numChannels` channels of `frames` floats as a 16-bit WAV, clipped to -1..1. */
bool writeWav16 (const fs::path& file, const float* const* channels, int numChannels, int frames, int sampleRate);

} // namespace conspire::host::audiofile
