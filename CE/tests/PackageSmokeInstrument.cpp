#include <juce_audio_processors/juce_audio_processors.h>

// Installed-worker fixture. A MIDI note gates a quiet square wave, independent of audio hardware.
class PackageSmokeInstrument final : public juce::AudioProcessor
{
public:
    PackageSmokeInstrument() : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)) {}
    const juce::String getName() const override { return "Package Smoke"; }
    void prepareToPlay (double, int) override { sounding = false; phase = 0; }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& out, juce::MidiBuffer& midi) override
    {
        for (const auto event : midi)
        {
            const auto message = event.getMessage();
            if (message.isNoteOnOrOff()) sounding = message.isNoteOn();
        }
        for (int frame = 0; frame < out.getNumSamples(); ++frame)
        {
            const auto value = sounding ? ((++phase & 64) ? .125f : -.125f) : 0.f;
            for (int ch = 0; ch < out.getNumChannels(); ++ch) out.setSample (ch, frame, value);
        }
        midi.clear();
    }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& block) override { block.replaceAll ("tone", 4); }
    void setStateInformation (const void*, int) override {}
private:
    bool sounding = false;
    unsigned phase = 0;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PackageSmokeInstrument(); }
