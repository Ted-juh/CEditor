#include "AudioFile.h"

#include <cmath>
#include <cstring>
#include <fstream>

namespace conspire::host::audiofile
{

namespace
{

enum class Encoding { integer, unsignedInteger, floating };

/** Where the samples are and how they are written. */
struct Layout
{
    Info info;
    Encoding encoding = Encoding::integer;
    int bits = 16;
    bool bigEndian = false;
    int bytesPerFrame = 0;
    std::uint64_t dataOffset = 0, dataBytes = 0;
};

std::uint32_t le32 (const unsigned char* p) { return (std::uint32_t) p[0] | ((std::uint32_t) p[1] << 8) | ((std::uint32_t) p[2] << 16) | ((std::uint32_t) p[3] << 24); }
std::uint16_t le16 (const unsigned char* p) { return (std::uint16_t) (p[0] | (p[1] << 8)); }
std::uint32_t be32 (const unsigned char* p) { return ((std::uint32_t) p[0] << 24) | ((std::uint32_t) p[1] << 16) | ((std::uint32_t) p[2] << 8) | (std::uint32_t) p[3]; }
std::uint16_t be16 (const unsigned char* p) { return (std::uint16_t) ((p[0] << 8) | p[1]); }

/** An 80-bit IEEE extended number (AIFF's sample rate). */
double extended80 (const unsigned char* p)
{
    const int exponent = ((p[0] & 0x7f) << 8) | p[1];
    std::uint64_t mantissa = 0;
    for (int i = 2; i < 10; ++i) mantissa = (mantissa << 8) | p[i];
    if (exponent == 0 && mantissa == 0) return 0;
    const double value = std::ldexp ((double) mantissa, exponent - 16383 - 63);
    return (p[0] & 0x80) ? -value : value;
}

bool readBytes (std::ifstream& in, unsigned char* into, std::size_t n)
{
    in.read (reinterpret_cast<char*> (into), (std::streamsize) n);
    return (std::size_t) in.gcount() == n;
}

bool finish (Layout& layout)
{
    auto& info = layout.info;
    if (info.channels <= 0 || info.channels > 64 || ! (info.sampleRate > 0) || ! std::isfinite (info.sampleRate))
        return false;
    const bool floatOk = layout.encoding == Encoding::floating && (layout.bits == 32 || layout.bits == 64);
    const bool intOk = layout.encoding != Encoding::floating && (layout.bits == 8 || layout.bits == 16 || layout.bits == 24 || layout.bits == 32);
    if (! floatOk && ! intOk) return false;
    layout.bytesPerFrame = info.channels * (layout.bits / 8);
    info.frames = (std::int64_t) (layout.dataBytes / (std::uint64_t) layout.bytesPerFrame);
    return true;
}

std::optional<Layout> parseWav (std::ifstream& in, std::uint64_t fileSize)
{
    Layout layout;
    bool haveFormat = false, haveData = false;
    std::uint64_t at = 12;
    unsigned char header[8];
    while (at + 8 <= fileSize && ! (haveFormat && haveData))
    {
        in.seekg ((std::streamoff) at);
        if (! readBytes (in, header, 8)) break;
        const std::uint64_t size = le32 (header + 4);
        const auto body = at + 8;
        if (std::memcmp (header, "fmt ", 4) == 0 && size >= 16)
        {
            unsigned char fmt[40] = {};
            if (! readBytes (in, fmt, (std::size_t) std::min<std::uint64_t> (size, sizeof (fmt)))) return {};
            auto format = le16 (fmt);
            layout.info.channels = le16 (fmt + 2);
            layout.info.sampleRate = le32 (fmt + 4);
            layout.bits = le16 (fmt + 14);
            if (format == 0xfffe && size >= 26) format = le16 (fmt + 24);   // the sub-format's tag
            if (format == 1) layout.encoding = layout.bits == 8 ? Encoding::unsignedInteger : Encoding::integer;
            else if (format == 3) layout.encoding = Encoding::floating;
            else return {};
            haveFormat = true;
        }
        else if (std::memcmp (header, "data", 4) == 0)
        {
            layout.dataOffset = body;
            layout.dataBytes = std::min<std::uint64_t> (size, fileSize > body ? fileSize - body : 0);
            haveData = true;
        }
        at = body + size + (size & 1);
    }
    if (! haveFormat || ! haveData || ! finish (layout)) return {};
    return layout;
}

std::optional<Layout> parseAiff (std::ifstream& in, std::uint64_t fileSize, bool compressed)
{
    Layout layout;
    layout.bigEndian = true;
    bool haveFormat = false, haveData = false;
    std::uint64_t at = 12;
    unsigned char header[8];
    while (at + 8 <= fileSize && ! (haveFormat && haveData))
    {
        in.seekg ((std::streamoff) at);
        if (! readBytes (in, header, 8)) break;
        const std::uint64_t size = be32 (header + 4);
        const auto body = at + 8;
        if (std::memcmp (header, "COMM", 4) == 0 && size >= 18)
        {
            unsigned char comm[22] = {};
            if (! readBytes (in, comm, (std::size_t) std::min<std::uint64_t> (size, sizeof (comm)))) return {};
            layout.info.channels = (int) be16 (comm);
            layout.bits = (int) be16 (comm + 6);
            layout.info.sampleRate = extended80 (comm + 8);
            if (compressed && size >= 22)
            {
                const auto* type = reinterpret_cast<const char*> (comm + 18);
                if (std::memcmp (type, "sowt", 4) == 0) layout.bigEndian = false;
                else if (std::memcmp (type, "fl32", 4) == 0 || std::memcmp (type, "FL32", 4) == 0) { layout.encoding = Encoding::floating; layout.bits = 32; }
                else if (std::memcmp (type, "fl64", 4) == 0 || std::memcmp (type, "FL64", 4) == 0) { layout.encoding = Encoding::floating; layout.bits = 64; }
                else if (std::memcmp (type, "NONE", 4) != 0 && std::memcmp (type, "twos", 4) != 0) return {};
            }
            haveFormat = true;
        }
        else if (std::memcmp (header, "SSND", 4) == 0 && size >= 8)
        {
            unsigned char ssnd[8];
            if (! readBytes (in, ssnd, 8)) return {};
            const std::uint64_t offset = be32 (ssnd);
            layout.dataOffset = body + 8 + offset;
            const auto end = std::min<std::uint64_t> (body + size, fileSize);
            layout.dataBytes = end > layout.dataOffset ? end - layout.dataOffset : 0;
            haveData = true;
        }
        at = body + size + (size & 1);
    }
    if (! haveFormat || ! haveData || ! finish (layout)) return {};
    return layout;
}

std::optional<Layout> open (std::ifstream& in, const fs::path& file)
{
    std::error_code error;
    const auto fileSize = (std::uint64_t) fs::file_size (file, error);
    if (error || fileSize < 12) return {};
    in.open (file, std::ios::binary);
    if (! in.is_open()) return {};
    unsigned char head[12];
    if (! readBytes (in, head, 12)) return {};
    if (std::memcmp (head, "RIFF", 4) == 0 && std::memcmp (head + 8, "WAVE", 4) == 0)
        return parseWav (in, fileSize);
    if (std::memcmp (head, "FORM", 4) == 0 && std::memcmp (head + 8, "AIFF", 4) == 0)
        return parseAiff (in, fileSize, false);
    if (std::memcmp (head, "FORM", 4) == 0 && std::memcmp (head + 8, "AIFC", 4) == 0)
        return parseAiff (in, fileSize, true);
    return {};
}

float sampleAt (const unsigned char* p, const Layout& layout)
{
    const int bytes = layout.bits / 8;
    if (layout.encoding == Encoding::floating)
    {
        unsigned char ordered[8];
        for (int i = 0; i < bytes; ++i) ordered[i] = layout.bigEndian ? p[bytes - 1 - i] : p[i];
        if (bytes == 4) { float f; std::memcpy (&f, ordered, 4); return std::isfinite (f) ? f : 0.0f; }
        double d; std::memcpy (&d, ordered, 8); return std::isfinite (d) ? (float) d : 0.0f;
    }
    std::uint32_t raw = 0;
    for (int i = 0; i < bytes; ++i)
        raw |= (std::uint32_t) (layout.bigEndian ? p[i] : p[bytes - 1 - i]) << (8 * (bytes - 1 - i));
    if (layout.encoding == Encoding::unsignedInteger)
        return ((float) raw - 128.0f) / 128.0f;
    const int shift = 32 - layout.bits;
    const auto value = (std::int32_t) (raw << shift);   // sign-extended through the top bits
    return (float) ((double) value / 2147483648.0);
}

} // namespace

std::optional<Info> readInfo (const fs::path& file)
{
    std::ifstream in;
    if (auto layout = open (in, file)) return layout->info;
    return {};
}

bool read (const fs::path& file, cr::AudioBuffer& out, Info& info, int maxChannels)
{
    out = {};
    std::ifstream in;
    const auto layout = open (in, file);
    if (! layout || layout->info.frames <= 0 || layout->info.frames > std::numeric_limits<int>::max()) return false;
    info = layout->info;
    const int frames = (int) layout->info.frames;
    const int channels = std::clamp (layout->info.channels, 1, std::max (1, maxChannels));
    cr::AudioBuffer buffer (channels, frames);

    in.clear();
    in.seekg ((std::streamoff) layout->dataOffset);
    const int bytesPerSample = layout->bits / 8;
    constexpr int chunkFrames = 16384;
    std::vector<unsigned char> raw ((size_t) chunkFrames * (size_t) layout->bytesPerFrame);
    for (int done = 0; done < frames;)
    {
        const int count = std::min (chunkFrames, frames - done);
        if (! readBytes (in, raw.data(), (size_t) count * (size_t) layout->bytesPerFrame)) return false;
        for (int f = 0; f < count; ++f)
        {
            const auto* frame = raw.data() + (size_t) f * (size_t) layout->bytesPerFrame;
            for (int c = 0; c < channels; ++c)
                buffer.channel (c)[done + f] = sampleAt (frame + c * bytesPerSample, *layout);
        }
        done += count;
    }
    out = std::move (buffer);
    return true;
}

struct Stream::State
{
    std::ifstream in;
    Layout layout;
    std::vector<unsigned char> raw;
};

Stream::Stream() = default;
Stream::~Stream() = default;

std::optional<Info> Stream::open (const fs::path& file)
{
    auto next = std::make_unique<State>();
    const auto layout = audiofile::open (next->in, file);
    if (! layout || layout->info.frames <= 0) { state.reset(); return {}; }
    next->layout = *layout;
    state = std::move (next);
    return state->layout.info;
}

int Stream::read (std::int64_t firstFrame, int count, float* left, float* right)
{
    if (state == nullptr || firstFrame < 0 || count <= 0) return 0;
    const auto& layout = state->layout;
    const auto available = layout.info.frames - firstFrame;
    if (available <= 0) return 0;
    const int frames = (int) std::min<std::int64_t> (count, available);
    const auto bytesPerFrame = (std::size_t) layout.bytesPerFrame;
    state->raw.resize ((std::size_t) frames * bytesPerFrame);
    state->in.clear();
    state->in.seekg ((std::streamoff) (layout.dataOffset + (std::uint64_t) firstFrame * bytesPerFrame));
    state->in.read (reinterpret_cast<char*> (state->raw.data()), (std::streamsize) state->raw.size());
    const int got = (int) ((std::size_t) state->in.gcount() / bytesPerFrame);
    const int bytesPerSample = layout.bits / 8;
    const bool stereo = layout.info.channels > 1;
    for (int f = 0; f < got; ++f)
    {
        const auto* frame = state->raw.data() + (std::size_t) f * bytesPerFrame;
        left[f] = sampleAt (frame, layout);
        right[f] = stereo ? sampleAt (frame + bytesPerSample, layout) : left[f];
    }
    return got;
}

bool writeWav16 (const fs::path& file, const float* const* channels, int numChannels, int frames, int sampleRate)
{
    if (numChannels <= 0 || frames < 0 || sampleRate <= 0) return false;
    const auto dataBytes = (std::uint64_t) frames * (std::uint64_t) numChannels * 2;
    if (dataBytes + 36 > 0xffffffffull) return false;

    std::string bytes;
    bytes.reserve ((size_t) dataBytes + 44);
    const auto put32 = [&bytes] (std::uint32_t v) { for (int i = 0; i < 4; ++i) bytes.push_back ((char) ((v >> (8 * i)) & 0xff)); };
    const auto put16 = [&bytes] (std::uint16_t v) { bytes.push_back ((char) (v & 0xff)); bytes.push_back ((char) (v >> 8)); };
    bytes += "RIFF"; put32 ((std::uint32_t) (36 + dataBytes)); bytes += "WAVE";
    bytes += "fmt "; put32 (16); put16 (1); put16 ((std::uint16_t) numChannels); put32 ((std::uint32_t) sampleRate);
    put32 ((std::uint32_t) sampleRate * (std::uint32_t) numChannels * 2); put16 ((std::uint16_t) (numChannels * 2)); put16 (16);
    bytes += "data"; put32 ((std::uint32_t) dataBytes);
    for (int f = 0; f < frames; ++f)
        for (int c = 0; c < numChannels; ++c)
        {
            const auto s = std::clamp (channels[c][f], -1.0f, 1.0f);
            put16 ((std::uint16_t) (std::int16_t) std::lround (s * 32767.0f));
        }

    std::ofstream out (file, std::ios::binary | std::ios::trunc);
    if (! out.is_open()) return false;
    out.write (bytes.data(), (std::streamsize) bytes.size());
    out.close();
    return ! out.fail();
}

} // namespace conspire::host::audiofile
