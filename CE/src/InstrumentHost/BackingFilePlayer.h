#pragma once

#include "Performance/PerformanceEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace conspire::host
{
// The song owns the trim and loop. Disk reads run ahead on a shared thread and each
// stem advances at its original speed, independently of the performance tempo.
class BackingFilePlayer final : public juce::AudioProcessor
{
public:
    explicit BackingFilePlayer (perf::PerformanceEngine& clock)
        : AudioProcessor (BusesProperties().withOutput ("Backing", juce::AudioChannelSet::stereo(), true)),
          engine (clock)
    {
        formats.registerBasicFormats();
    }

    struct FileRegion
    {
        juce::File file;
        double startSeconds = 0.0, endSeconds = 0.0; // zero end means the entire file
        bool loop = false;
    };

    // Controlling thread. Build new readers before replacing the audible set. A failed
    // recall clears the previous song's stems, so they cannot play under the wrong song.
    juce::Result select (const std::vector<FileRegion>& regions)
    {
        const std::scoped_lock guard (setup);
        std::vector<std::unique_ptr<Stem>> next;
        for (const auto& region : regions)
        {
            auto reader = std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (region.file));
            if (! reader || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
                return fail (region, "Cannot read backing file");
            const auto rate = reader->sampleRate;
            const auto seconds = (double) reader->lengthInSamples / rate;
            if (! std::isfinite (region.startSeconds) || ! std::isfinite (region.endSeconds)
                || region.startSeconds < 0 || region.startSeconds >= seconds || region.endSeconds < 0)
                return fail (region, "Invalid backing file range");
            const auto first = std::llround (region.startSeconds * rate);
            const auto end = region.endSeconds > 0 && region.endSeconds < seconds
                           ? std::llround (region.endSeconds * rate) : reader->lengthInSamples;
            if (end <= first) return fail (region, "Empty backing file range");
            if (! disk.isThreadRunning() && ! disk.startThread())
                return fail (region, "Could not start backing file playback");
            auto section = std::make_unique<juce::AudioSubsectionReader> (reader.release(), first, end-first, true);
            auto stem = std::make_unique<Stem> (std::move (section), region.loop, disk, rate);
            if (prepared) stem->prepare (outputRate, blockSize);
            next.push_back (std::move (stem));
        }
        swapStems (next);
        return juce::Result::ok();
    }

    void prepareToPlay (double rate, int size) override
    {
        const std::scoped_lock setupGuard (setup);
        const juce::SpinLock::ScopedLockType guard (lock);
        outputRate = rate;
        blockSize = juce::jmax (1, size);
        scratch.setSize (2, blockSize);
        for (auto& stem : stems) stem->prepare (rate, blockSize);
        prepared = true;
    }
    void releaseResources() override
    {
        const std::scoped_lock setupGuard (setup);
        const juce::SpinLock::ScopedLockType guard (lock);
        for (auto& stem : stems) stem->resampler.releaseResources();
        prepared = false;
    }
    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        audio.clear();
        const auto& time = engine.lastBlockTime();
        const juce::SpinLock::ScopedTryLockType guard (lock);
        if (! guard.isLocked() || stems.empty() || ! prepared) return;
        if (time.justStarted && time.startPpq == 0)
            for (auto& stem : stems) stem->rewind();
        if (! time.playing) return;
        for (int offset = time.leadingSamples; offset < audio.getNumSamples();)
        {
            const auto count = juce::jmin (blockSize, audio.getNumSamples() - offset);
            for (auto& stem : stems)
            {
                stem->resampler.getNextAudioBlock ({ &scratch, 0, count });
                for (int ch = 0; ch < juce::jmin (2, audio.getNumChannels()); ++ch)
                    audio.addFrom (ch, offset, scratch, ch, 0, count);
            }
            offset += count;
        }
    }

    const juce::String getName() const override { return "Backing files"; }
    bool acceptsMidi() const override { return true; } // graph dependency on the transport node
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

private:
    struct Stem
    {
        Stem (std::unique_ptr<juce::AudioSubsectionReader> section, bool loop,
              juce::TimeSliceThread& disk, double rate)
            : region (section.release(), true), cache (&region, disk, false, 65536, 2),
              resampler (&cache, false, 2), fileRate (rate) { region.setLooping (loop); }
        void prepare (double outputRate, int size)
        {
            resampler.setResamplingRatio (fileRate / outputRate);
            resampler.prepareToPlay (size, outputRate);
        }
        void rewind()
        {
            cache.setNextReadPosition (0);
            resampler.flushBuffers();
        }
        juce::AudioFormatReaderSource region;
        juce::BufferingAudioSource cache;
        juce::ResamplingAudioSource resampler;
        double fileRate;
    };
    void swapStems (std::vector<std::unique_ptr<Stem>>& next)
    {
        const juce::SpinLock::ScopedLockType guard (lock);
        stems.swap (next);
    }
    juce::Result fail (const FileRegion& region, const juce::String& reason)
    {
        std::vector<std::unique_ptr<Stem>> empty;
        swapStems (empty);
        return juce::Result::fail (reason + ": " + region.file.getFileName());
    }
    perf::PerformanceEngine& engine;
    juce::AudioFormatManager formats;
    juce::TimeSliceThread disk { "HoSTage backing files" };
    std::mutex setup;
    juce::SpinLock lock;
    std::vector<std::unique_ptr<Stem>> stems;
    juce::AudioBuffer<float> scratch;
    double outputRate = 44100;
    int blockSize = 512;
    bool prepared = false;
};
}
