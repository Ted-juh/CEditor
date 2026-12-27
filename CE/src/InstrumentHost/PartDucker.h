#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>

namespace conspire::host
{
/** The second input drives the gain of the first. Only the programme pair reaches the output. */
class PartDucker final : public juce::AudioProcessor
{
public:
    PartDucker() : AudioProcessor (BusesProperties()
        .withInput ("Programme", juce::AudioChannelSet::stereo(), true)
        .withInput ("Key", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Out", juce::AudioChannelSet::stereo(), true)) {}

    void setDepth (float db) { floorGain.store (juce::Decibels::decibelsToGain (-db)); }
    void prepareToPlay (double rate, int) override
    {
        const auto step = [rate](double seconds) { return (float) -std::expm1 (-1.0 / (seconds * juce::jmax (1.0, rate))); };
        attack = step (0.008);
        release = step (0.18);
        gain = 1.f;
    }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        auto key = getBusBuffer (buffer, true, 1);
        auto out = getBusBuffer (buffer, false, 0);
        const auto* leftKey = key.getReadPointer (0);
        const auto* rightKey = key.getReadPointer (1);
        auto* left = out.getWritePointer (0);
        auto* right = out.getWritePointer (1);
        const auto minimum = floorGain.load();
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float peak = juce::jmax (std::abs (leftKey[i]), std::abs (rightKey[i]));
            // Below -36 dBFS the key is quiet. At -12 dBFS it requests the full cut.
            const float amount = std::isfinite (peak) ? juce::jlimit (0.f, 1.f, (peak - 0.015849f) / (0.251189f - 0.015849f)) : 0.f;
            const float target = 1.f + amount * (minimum - 1.f);
            gain += (target - gain) * (target < gain ? attack : release);
            left[i] *= gain;
            right[i] *= gain;
        }
    }
    const juce::String getName() const override { return "Part ducking"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
private:
    std::atomic<float> floorGain {0.251189f};
    float gain = 1, attack = 1, release = 1;
};
}
