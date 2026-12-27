#include "InstrumentHost/PluginWorkerBlockBridge.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <utility>

namespace
{
int failures = 0;

void check (bool condition, const char* label)
{
    std::cout << (condition ? "  PASS  " : "  FAIL  ") << label << std::endl;
    if (! condition)
        ++failures;
}

using namespace conspire::host::plugin_worker;

struct Fixture
{
    DataPlaneConfig config { 16, 2, 2, 32, 256 };
    size_t bytes = requiredDataPlaneBytes (config);
    juce::MemoryBlock storage { bytes + alignof (DataPlaneHeader) - 1, true };
    DataPlaneView plane;

    Fixture()
    {
        const auto raw = reinterpret_cast<std::uintptr_t> (storage.getData());
        auto* aligned = reinterpret_cast<void*> (alignUp (raw, alignof (DataPlaneHeader)));
        plane = DataPlaneView::initialise (aligned, bytes, config, 1);
    }

    void complete (juce::uint64 sequence, double gain,
                   BlockStatus status = BlockStatus::processed)
    {
        const auto block = plane.slotForSequence (sequence);
        const auto* header = block.getHeader();
        for (juce::uint32 channel = 0; channel < header->numOutputChannels; ++channel)
            for (juce::uint32 frame = 0; frame < header->numFrames; ++frame)
                block.outputChannel (channel)[frame] = block.inputChannel (channel)[frame] * gain;
        const auto midi = std::span<const std::byte> (block.inputMidiCapacity().data(),
                                                      header->inputMidiBytes);
        std::copy (midi.begin(), midi.end(), block.outputMidiCapacity().begin());
        block.finishOutput (sequence, header->inputMidiBytes, status);
        plane.getHeader()->latestOutputSequence.store (sequence, std::memory_order_release);
    }
};

juce::AudioBuffer<float> audioBlock (float value, int samples = 16)
{
    juce::AudioBuffer<float> audio (2, samples);
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
            audio.setSample (channel, frame, value);
    return audio;
}

void testOverflowKeepsReleases()
{
    Fixture fixture;
    PluginWorkerBlockBridge bridge (fixture.plane, false);
    auto audio = audioBlock (0.0f);
    juce::MidiBuffer midi;
    for (int i = 0; i < 64; ++i)
        midi.addEvent (juce::MidiMessage::noteOn (2, i, (juce::uint8) 100), 0);
    midi.addEvent (juce::MidiMessage::noteOff (2, 60), 9);
    midi.addEvent (juce::MidiMessage::controllerEvent (2, 64, 0), 12);
    const auto published = bridge.process (audio, midi, [] { return false; }, [] { return true; });
    const auto block = fixture.plane.slotForSequence (1);
    juce::MidiBuffer decoded;
    const auto encoded = block.inputMidiCapacity().first (block.getHeader()->inputMidiBytes);
    const bool valid = decodeMidi (encoded, decoded, 16);
    check (published.inputMidiOverflow && valid && decoded.getNumEvents() == 2
               && (*decoded.begin()).getMessage().isNoteOff()
               && (*decoded.begin()).samplePosition == 9,
           "worker MIDI input overflow retains releases and their sample offsets");

    midi.clear();
    for (int i = 0; i < 64; ++i)
        midi.addEvent (juce::MidiMessage::noteOff ((i % 2) + 2, i), 9);
    const auto reset = encodeMidiKeepingReleases (midi, block.outputMidiCapacity());
    check (reset.overflow && decodeMidi (block.outputMidiCapacity().first (reset.bytes), decoded, 16)
               && decoded.getNumEvents() == 10 && (*decoded.begin()).getMessage().isAllSoundOff(),
           "release saturation sends a compact reset for each affected channel");
}

void testVariableHostBlocksKeepSampleContinuity()
{
    std::cout << "\nvariable host block sizes" << std::endl;
    Fixture fixture;
    PluginWorkerBlockBridge bridge (fixture.plane, true);
    bool outputSignal = false;
    auto poll = [&] { return std::exchange (outputSignal, false); };
    auto signal = [] { return true; };

    auto firstAudio = audioBlock (0.25f, 8);
    juce::MidiBuffer firstMidi;
    firstMidi.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100), 2);
    bridge.process (firstAudio, firstMidi, poll, signal);
    fixture.complete (1, 1.0);
    outputSignal = true;

    auto secondAudio = audioBlock (0.5f, 16);
    juce::MidiBuffer secondMidi;
    const auto second = bridge.process (secondAudio, secondMidi, poll, signal);
    bool firstHalfSilent = true, secondHalfFromFirstBlock = true;
    for (int frame = 0; frame < 8; ++frame)
    {
        firstHalfSilent = firstHalfSilent && std::abs (secondAudio.getSample (0, frame)) < 0.00001f;
        secondHalfFromFirstBlock = secondHalfFromFirstBlock
            && std::abs (secondAudio.getSample (0, frame + 8) - 0.25f) < 0.00001f;
    }
    check (second.workerOutputUsed && ! second.workerFailed
             && firstHalfSilent && secondHalfFromFirstBlock,
           "a short block followed by a long block preserves a fixed sample delay without failure");
    check (secondMidi.getNumEvents() == 1 && (*secondMidi.begin()).samplePosition == 10,
           "MIDI crosses a block-size boundary at the same fixed sample delay");

    fixture.complete (2, 1.0);
    outputSignal = true;
    auto thirdAudio = audioBlock (0.75f, 4);
    juce::MidiBuffer thirdMidi;
    const auto third = bridge.process (thirdAudio, thirdMidi, poll, signal);
    bool fromSecondBlock = true;
    for (int frame = 0; frame < thirdAudio.getNumSamples(); ++frame)
        fromSecondBlock = fromSecondBlock
            && std::abs (thirdAudio.getSample (0, frame) - 0.5f) < 0.00001f;
    check (third.workerOutputUsed && ! third.workerFailed && fromSecondBlock,
           "a following short block continues the worker stream without a dropout or restart");
}

void testOneBlockPipeline()
{
    std::cout << "\none-block worker pipeline" << std::endl;
    Fixture fixture;
    PluginWorkerBlockBridge bridge (fixture.plane, true);
    bool outputSignal = false;
    auto poll = [&] { return std::exchange (outputSignal, false); };
    auto signal = [] { return true; };

    auto firstAudio = audioBlock (0.4f);
    juce::MidiBuffer firstMidi;
    firstMidi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 2);
    const auto first = bridge.process (firstAudio, firstMidi, poll, signal);
    check (first.publishedSequence == 1 && first.fallbackUsed
             && std::abs (firstAudio.getSample (0, 0)) < 0.00001f,
           "the startup block publishes input and returns pipeline silence");

    fixture.complete (1, 0.5);
    outputSignal = true;
    auto secondAudio = audioBlock (0.8f);
    juce::MidiBuffer secondMidi;
    const auto second = bridge.process (secondAudio, secondMidi, poll, signal);
    check (second.workerOutputUsed && second.renderedSequence == 1
             && std::abs (secondAudio.getSample (0, 0) - 0.2f) < 0.00001f,
           "block N renders the worker's exact block N-1 output");
    check (secondMidi.getNumEvents() == 1 && (*secondMidi.begin()).samplePosition == 2,
           "sample-positioned worker MIDI returns with the same delayed block");
}

void testDryAndSilentFallback()
{
    std::cout << "\nlate-worker fallback" << std::endl;
    Fixture effectFixture;
    PluginWorkerBlockBridge effect (effectFixture.plane, true, 3);
    auto noOutput = [] { return false; };
    auto signal = [] { return true; };

    auto first = audioBlock (0.3f);
    juce::MidiBuffer midi;
    effect.process (first, midi, noOutput, signal);
    auto second = audioBlock (0.7f);
    midi.clear();
    const auto late = effect.process (second, midi, noOutput, signal);
    check (late.fallbackUsed && std::abs (second.getSample (0, 0) - 0.3f) < 0.00001f,
           "a late effect returns the previous dry block at declared latency");
    check (midi.getNumEvents() == 0,
           "an empty preceding effect block does not invent fallback MIDI");

    effect.setFailSilent (true);
    auto third = audioBlock (0.5f);
    effect.process (third, midi, noOutput, signal);
    check (third.getMagnitude (0, 0, third.getNumSamples()) == 0.0f,
           "a late worker honours a fail-silent insert before its failure threshold");

    Fixture midiEffectFixture;
    PluginWorkerBlockBridge midiEffect (
        midiEffectFixture.plane, true, PluginWorkerBlockBridge::ChannelCounts { 0, 0 }, 3);
    juce::AudioBuffer<float> noAudio (0, 16);
    juce::MidiBuffer firstMidi;
    firstMidi.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 96), 5);
    midiEffect.process (noAudio, firstMidi, noOutput, signal);
    juce::MidiBuffer nextMidi;
    midiEffect.process (noAudio, nextMidi, noOutput, signal);
    check (nextMidi.getNumEvents() == 1 && (*nextMidi.begin()).samplePosition == 5,
           "a late MIDI effect passes its preceding MIDI block instead of silencing notes");

    Fixture instrumentFixture;
    PluginWorkerBlockBridge instrument (instrumentFixture.plane, false, 3);
    auto synthFirst = audioBlock (0.6f);
    instrument.process (synthFirst, midi, noOutput, signal);
    auto synthSecond = audioBlock (0.9f);
    instrument.process (synthSecond, midi, noOutput, signal);
    check (std::abs (synthSecond.getSample (0, 0)) < 0.00001f,
           "a late instrument returns silence, never dry input");
}

void testFailureEdges()
{
    std::cout << "\nworker failure edge" << std::endl;
    Fixture fixture;
    PluginWorkerBlockBridge bridge (fixture.plane, true, 2);
    auto noOutput = [] { return false; };
    auto signal = [] { return true; };
    juce::MidiBuffer midi;

    auto one = audioBlock (0.1f);
    bridge.process (one, midi, noOutput, signal);
    auto two = audioBlock (0.2f);
    bridge.process (two, midi, noOutput, signal);
    auto three = audioBlock (0.3f);
    const auto failed = bridge.process (three, midi, noOutput, signal);
    check (failed.workerFailed && bridge.hasFailed()
             && failed.failureReason == PluginWorkerBlockBridge::FailureReason::slotStillOwned,
           "the bridge fails before reusing a slot still owned by a hung worker");
    check (bridge.takeFailure() && ! bridge.takeFailure(),
           "failure is exposed as one consumable edge");

    Fixture exceptionFixture;
    PluginWorkerBlockBridge exceptionBridge (exceptionFixture.plane, false, 8);
    bool output = false;
    auto poll = [&] { return std::exchange (output, false); };
    auto first = audioBlock (0.2f);
    exceptionBridge.process (first, midi, poll, signal);
    exceptionFixture.complete (1, 0.0, BlockStatus::processorException);
    output = true;
    auto second = audioBlock (0.2f);
    const auto exception = exceptionBridge.process (second, midi, poll, signal);
    check (exception.workerFailed && exceptionBridge.takeFailure()
             && exception.failureReason == PluginWorkerBlockBridge::FailureReason::processorException,
           "a reported processor exception trips immediately");

    Fixture signalFixture;
    PluginWorkerBlockBridge signalBridge (signalFixture.plane, true);
    auto block = audioBlock (0.5f);
    const auto disconnected = signalBridge.process (block, midi, noOutput, [] { return false; });
    check (disconnected.workerFailed && signalBridge.takeFailure()
             && disconnected.failureReason == PluginWorkerBlockBridge::FailureReason::inputSignalFailed,
           "a broken input wake connection trips immediately");
}

void testNegotiatedChannelShape()
{
    std::cout << "\nnegotiated channel shape" << std::endl;
    auto signal = [] { return true; };
    auto noOutput = [] { return false; };
    juce::MidiBuffer midi;

    Fixture monoFixture;
    PluginWorkerBlockBridge mono (
        monoFixture.plane, true, PluginWorkerBlockBridge::ChannelCounts { 1, 1 });
    auto stereo = audioBlock (0.4f);
    mono.process (stereo, midi, noOutput, signal);
    const auto* monoHeader = monoFixture.plane.slotForSequence (1).getHeader();
    check (monoHeader->numInputChannels == 1 && monoHeader->numOutputChannels == 1,
           "reserved capacity does not turn a negotiated mono plug-in into stereo");

    Fixture midiFixture;
    PluginWorkerBlockBridge midiOnly (
        midiFixture.plane, false, PluginWorkerBlockBridge::ChannelCounts { 0, 0 });
    juce::AudioBuffer<float> noAudio (0, 16);
    midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 4);
    midiOnly.process (noAudio, midi, noOutput, signal);
    const auto* midiHeader = midiFixture.plane.slotForSequence (1).getHeader();
    check (midiHeader->numInputChannels == 0 && midiHeader->numOutputChannels == 0,
           "a MIDI-only plug-in receives a zero-channel audio buffer");
}
} // namespace

int main()
{
    testOneBlockPipeline();
    testOverflowKeepsReleases();
    testVariableHostBlocksKeepSampleContinuity();
    testDryAndSilentFallback();
    testFailureEdges();
    testNegotiatedChannelShape();
    std::cout << "\n" << failures << " failure(s)" << std::endl;
    return failures == 0 ? 0 : 1;
}
