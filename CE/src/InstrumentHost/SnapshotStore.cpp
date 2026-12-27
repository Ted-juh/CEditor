#include "SnapshotStore.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <filesystem>
#include <limits>

namespace conspire::host
{

namespace
{

/** Keys come from fingerprints and record ids, both of which are ours but neither of which is
    promised to be a legal filename. Anything outside a conservative set is replaced, and a key
    that loses characters that way gets a hash suffix so two different keys cannot collapse into
    one file — which would serve one preset's audio for another's, silently. */
juce::String safeName (const juce::String& key)
{
    juce::String out;
    bool substituted = false;
    for (int i = 0; i < key.length(); ++i)
    {
        const auto c = key[i];
        if (juce::CharacterFunctions::isLetterOrDigit (c) || c == '-' || c == '_')
            out << c;
        else
        {
            out << '_';
            substituted = true;
        }
    }

    if (out.length() > 96)
    {
        out = out.substring (0, 96);
        substituted = true;
    }

    if (substituted)
        out << '-' << juce::String::toHexString (key.hashCode64()).getLastCharacters (12);

    return out;
}

} // namespace

juce::String snapshotKeyFor (const juce::String& fingerprint, const juce::String& recordId)
{
    return fingerprint.isNotEmpty() ? fingerprint : recordId;
}

SnapshotStore::SnapshotStore (juce::File directory) : dir (std::move (directory))
{
    formats.registerBasicFormats();
}

juce::File SnapshotStore::fileFor (const juce::String& key) const
{
    return dir.getChildFile (safeName (key) + ".flac");
}

bool SnapshotStore::put (const juce::String& key, const juce::AudioBuffer<float>& audio,
                         double sampleRate)
{
    if (key.isEmpty() || audio.getNumSamples() <= 0 || audio.getNumChannels() <= 0
        || ! std::isfinite (sampleRate) || sampleRate <= 0.0)
        return false;

    // Down to mono first: this is a preview, and the width is a number in the profile.
    juce::AudioBuffer<float> mono (1, audio.getNumSamples());
    mono.clear();
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        mono.addFrom (0, 0, audio, channel, 0, audio.getNumSamples(),
                      1.0f / (float) audio.getNumChannels());

    // A wide preset with opposite-polarity channels can cancel in a mono
    // preview. Keep the strongest channel when mixing loses over 20 dB.
    int strongest = 0;
    float strongestRms = 0;
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        const auto level = audio.getRMSLevel (channel, 0, audio.getNumSamples());
        if (level > strongestRms) { strongestRms = level; strongest = channel; }
    }
    if (mono.getRMSLevel (0, 0, mono.getNumSamples()) < .1f * strongestRms)
        mono.copyFrom (0, 0, audio, strongest, 0, mono.getNumSamples());

    const auto ratio = sampleRate / (double) snapshotSampleRate;
    const auto frames = mono.getNumSamples() / ratio;
    if (frames > std::numeric_limits<int>::max()) return false;
    const auto outSamples = juce::jmax (1, (int) frames);
    juce::AudioBuffer<float> resampled (1, outSamples);
    resampled.clear();
    {
        juce::LagrangeInterpolator interpolator;
        interpolator.process (ratio, mono.getReadPointer (0), resampled.getWritePointer (0),
                              outSamples, mono.getNumSamples(), 0);
    }

    if (! dir.createDirectory())
        return false;

    // Written beside the real name and moved into place, so a snapshot that exists is a
    // snapshot that is complete — a half-written FLAC would read back as a decode failure on
    // every future browse rather than as a miss.
    const auto destination = fileFor (key);
    juce::TemporaryFile temporary (destination, dir.getChildFile (juce::Uuid().toString() + ".part"));

    {
        juce::FlacAudioFormat flac;
        auto stream = std::make_unique<juce::FileOutputStream> (temporary.getFile());
        if (! stream->openedOk())
            return false;

        std::unique_ptr<juce::AudioFormatWriter> writer (
            flac.createWriterFor (stream.get(), (double) snapshotSampleRate, 1, 16, {}, 5));
        if (writer == nullptr)
            return false;
        stream.release();   // the writer owns it now

        if (! writer->writeFromAudioSampleBuffer (resampled, 0, resampled.getNumSamples()))
            return false;
    }

    std::error_code error;
    std::filesystem::rename (std::filesystem::u8path (temporary.getFile().getFullPathName().toRawUTF8()),
                             std::filesystem::u8path (destination.getFullPathName().toRawUTF8()), error);
    return ! error;
}

juce::AudioBuffer<float> SnapshotStore::get (const juce::String& key)
{
    juce::AudioBuffer<float> out;
    const auto file = fileFor (key);
    if (! file.existsAsFile())
        return out;

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0
        || reader->lengthInSamples > std::numeric_limits<int>::max()
        || reader->numChannels != 1 || reader->sampleRate != snapshotSampleRate)
        return out;

    out.setSize (1, (int) reader->lengthInSamples);
    if (! reader->read (&out, 0, out.getNumSamples(), 0, true, false)) return {};

    // Heard, so it survives the next sweep. This is the whole of the eviction policy: the
    // snapshots you actually browse are the ones that stay.
    file.setLastModificationTime (juce::Time::getCurrentTime());
    return out;
}

bool SnapshotStore::has (const juce::String& key) const
{
    return fileFor (key).existsAsFile();
}

bool SnapshotStore::remove (const juce::String& key)
{
    return fileFor (key).deleteFile();
}

juce::int64 SnapshotStore::bytes() const
{
    juce::int64 total = 0;
    for (const auto& file : dir.findChildFiles (juce::File::findFiles, false, "*.flac"))
        total += file.getSize();
    return total;
}

int SnapshotStore::count() const
{
    return dir.findChildFiles (juce::File::findFiles, false, "*.flac").size();
}

int SnapshotStore::sweep (juce::int64 budgetBytes)
{
    auto files = dir.findChildFiles (juce::File::findFiles, false, "*.flac");

    juce::int64 total = 0;
    for (const auto& file : files)
        total += file.getSize();

    if (total <= budgetBytes)
        return 0;

    // Oldest first, where "old" means least recently heard — get() touches what it reads.
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getLastModificationTime() < b.getLastModificationTime(); });

    int removed = 0;
    for (const auto& file : files)
    {
        if (total <= budgetBytes)
            break;
        const auto size = file.getSize();
        if (file.deleteFile())
        {
            total -= size;
            ++removed;
        }
    }

    return removed;
}

} // namespace conspire::host
