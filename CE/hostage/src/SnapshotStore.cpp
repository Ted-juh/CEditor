#include "SnapshotStore.h"
#include "AudioFile.h"

#include <filesystem>
#include <limits>

namespace conspire::host
{

namespace
{

/** 64-bit FNV-1a of the text's bytes. (ported: the old framework's own 64-bit string hash
    before; a substituted key's file name changes once, which a cache takes as a miss.) */
std::uint64_t fnv1a64 (std::string_view text)
{
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto c : text)
    {
        hash ^= (unsigned char) c;
        hash *= 1099511628211ull;
    }
    return hash;
}

/** Keys come from fingerprints and record ids, both of which are ours but neither of which is
    promised to be a legal filename. Anything outside a conservative set is replaced, and a key
    that loses characters that way gets a hash suffix so two different keys cannot collapse into
    one file — which would serve one preset's audio for another's, silently. (ported: the set is
    ASCII letters and digits, '-' and '_'; a byte of any other character is replaced.) */
std::string safeName (const std::string& key)
{
    std::string out;
    bool substituted = false;
    for (const auto c : key)
    {
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_')
            out += c;
        else
        {
            out += '_';
            substituted = true;
        }
    }

    if (out.size() > 96)
    {
        out = out.substr (0, 96);
        substituted = true;
    }

    if (substituted)
        out += '-' + txt::getLastCharacters (txt::toHexString ((long long) fnv1a64 (key)), 12);

    return out;
}

/** Every file in `dir` with this extension (".wav"), not looking in sub-folders. */
std::vector<fs::path> filesWithExtension (const fs::path& dir, const char* extension)
{
    std::vector<fs::path> found;
    std::error_code error;
    for (fs::directory_iterator it (dir, error), end; ! error && it != end; it.increment (error))
        if (it->is_regular_file (error) && cb::lowerExtension (it->path()) == extension + 1)
            found.push_back (it->path());
    return found;
}

std::int64_t sizeOf (const fs::path& file)
{
    std::error_code error;
    const auto size = fs::file_size (file, error);
    return error ? 0 : (std::int64_t) size;
}

/** A 4-point Lagrange read of `in` at fractional position `t` past `index`, zero beyond its ends.
    (ported: the old framework's interpolator did this; ours.) */
float lagrange (const float* in, int length, int index, double t)
{
    const auto at = [in, length] (int i) { return i >= 0 && i < length ? (double) in[i] : 0.0; };
    const double xm1 = at (index - 1), x0 = at (index), x1 = at (index + 1), x2 = at (index + 2);
    const double cm1 = -t * (t - 1.0) * (t - 2.0) / 6.0;
    const double c0  = (t + 1.0) * (t - 1.0) * (t - 2.0) / 2.0;
    const double c1  = -(t + 1.0) * t * (t - 2.0) / 2.0;
    const double c2  = (t + 1.0) * t * (t - 1.0) / 6.0;
    return (float) (cm1 * xm1 + c0 * x0 + c1 * x1 + c2 * x2);
}

float rmsLevel (const float* data, int frames)
{
    if (frames <= 0) return 0.0f;
    double sum = 0;
    for (int i = 0; i < frames; ++i) sum += (double) data[i] * data[i];
    return (float) std::sqrt (sum / frames);
}

} // namespace

std::string snapshotKeyFor (const std::string& fingerprint, const std::string& recordId)
{
    return ! fingerprint.empty() ? fingerprint : recordId;
}

SnapshotStore::SnapshotStore (fs::path directory) : dir (std::move (directory))
{
}

fs::path SnapshotStore::fileFor (const std::string& key) const
{
    return dir / cb::pathFromUtf8 (safeName (key) + ".wav");
}

bool SnapshotStore::put (const std::string& key, const cr::AudioBuffer& audio,
                         double sampleRate)
{
    if (key.empty() || audio.frames() <= 0 || audio.channels() <= 0
        || ! std::isfinite (sampleRate) || sampleRate <= 0.0)
        return false;

    // Down to mono first: this is a preview, and the width is a number in the profile.
    const int frames = audio.frames();
    std::vector<float> mono ((size_t) frames, 0.0f);
    for (int channel = 0; channel < audio.channels(); ++channel)
        for (int i = 0; i < frames; ++i)
            mono[(size_t) i] += audio.channel (channel)[i] * (1.0f / (float) audio.channels());

    // A wide preset with opposite-polarity channels can cancel in a mono
    // preview. Keep the strongest channel when mixing loses over 20 dB.
    int strongest = 0;
    float strongestRms = 0;
    for (int channel = 0; channel < audio.channels(); ++channel)
    {
        const auto level = rmsLevel (audio.channel (channel), frames);
        if (level > strongestRms) { strongestRms = level; strongest = channel; }
    }
    if (rmsLevel (mono.data(), frames) < .1f * strongestRms)
        std::copy (audio.channel (strongest), audio.channel (strongest) + frames, mono.begin());

    const auto ratio = sampleRate / (double) snapshotSampleRate;
    const auto outFrames = frames / ratio;
    if (outFrames > std::numeric_limits<int>::max()) return false;
    const auto outSamples = std::max (1, (int) outFrames);
    std::vector<float> resampled ((size_t) outSamples, 0.0f);
    for (int i = 0; i < outSamples; ++i)
    {
        const double position = i * ratio;
        const auto index = (int) position;
        resampled[(size_t) i] = lagrange (mono.data(), frames, index, position - index);
    }

    std::error_code error;
    fs::create_directories (dir, error);
    if (! fs::is_directory (dir))
        return false;

    // Written beside the real name and moved into place, so a snapshot that exists is a
    // snapshot that is complete — a half-written file would read back as a decode failure on
    // every future browse rather than as a miss.
    const auto destination = fileFor (key);
    const auto temporary = dir / cb::pathFromUtf8 (cb::uuidHex() + ".part");
    const float* channels[] { resampled.data() };
    if (! audiofile::writeWav16 (temporary, channels, 1, outSamples, snapshotSampleRate))
    {
        fs::remove (temporary, error);
        return false;
    }

    fs::rename (temporary, destination, error);
    if (error) fs::remove (temporary, error);
    return fs::is_regular_file (destination) && ! fs::exists (temporary);
}

cr::AudioBuffer SnapshotStore::get (const std::string& key)
{
    cr::AudioBuffer out;
    const auto file = fileFor (key);
    if (! fs::is_regular_file (file))
        return out;

    const auto info = audiofile::readInfo (file);
    if (! info || info->frames <= 0
        || info->frames > std::numeric_limits<int>::max()
        || info->channels != 1 || info->sampleRate != snapshotSampleRate)
        return out;

    audiofile::Info read;
    if (! audiofile::read (file, out, read, 1)) return {};

    // Heard, so it survives the next sweep. This is the whole of the eviction policy: the
    // snapshots you actually browse are the ones that stay.
    std::error_code error;
    fs::last_write_time (file, fs::file_time_type::clock::now(), error);
    return out;
}

bool SnapshotStore::has (const std::string& key) const
{
    return fs::is_regular_file (fileFor (key));
}

bool SnapshotStore::remove (const std::string& key)
{
    std::error_code error;
    return fs::remove (fileFor (key), error);
}

std::int64_t SnapshotStore::bytes() const
{
    std::int64_t total = 0;
    for (const auto& file : filesWithExtension (dir, ".wav"))
        total += sizeOf (file);
    return total;
}

int SnapshotStore::count() const
{
    return (int) filesWithExtension (dir, ".wav").size();
}

int SnapshotStore::sweep (std::int64_t budgetBytes)
{
    int removed = 0;
    std::error_code error;

    // ported: an older build's FLAC snapshots are never read again; they go first, whatever the
    // budget.
    for (const auto& stale : filesWithExtension (dir, ".flac"))
        if (fs::remove (stale, error))
            ++removed;

    auto files = filesWithExtension (dir, ".wav");

    std::int64_t total = 0;
    for (const auto& file : files)
        total += sizeOf (file);

    if (total <= budgetBytes)
        return removed;

    // Oldest first, where "old" means least recently heard — get() touches what it reads.
    std::vector<std::pair<fs::file_time_type, fs::path>> byAge;
    for (const auto& file : files)
        byAge.emplace_back (fs::last_write_time (file, error), file);
    std::sort (byAge.begin(), byAge.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

    for (const auto& [time, file] : byAge)
    {
        if (total <= budgetBytes)
            break;
        const auto size = sizeOf (file);
        if (fs::remove (file, error))
        {
            total -= size;
            ++removed;
        }
    }

    return removed;
}

} // namespace conspire::host
