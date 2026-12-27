#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <juce_audio_basics/juce_audio_basics.h>
#include "PatternModel.h"

namespace conspire::perf
{

/** Converts one expressive MIDI dialect into another without allocating on the audio thread.

    MPE notes are channel-per-note. Its three conventional dimensions are pitch bend, CC74
    timbre and channel pressure; ordinary poly aftertouch carries a note number instead, while
    channel pressure and CC are monophonic. Converting from polyphonic to monophonic is
    necessarily lossy, so `mpeCollapse` states the rule rather than choosing one invisibly. */
class MpeTransformerEngine
{
public:
    void setSettings (const NoteModuleSettings& next) noexcept
    {
        if (settings.mpeEnabled != next.mpeEnabled || settings.mpeInput != next.mpeInput
            || settings.mpeInputCc != next.mpeInputCc)
            channelExpression.fill (std::nullopt);
        settings = next;
    }

    void process (const juce::MidiBuffer& in, juce::MidiBuffer& out)
    {
        out.clear();
        if (! settings.mpeEnabled && ! hasActiveVoices())
        {
            out.addEvents (in, 0, -1, 0);
            return;
        }

        for (const auto metadata : in)
        {
            const auto message = metadata.getMessage();
            const auto position = metadata.samplePosition;

            if (message.isNoteOn())
            {
                const bool inZone = message.getChannel() >= settings.mpeMemberFirst
                                 && message.getChannel() <= settings.mpeMemberLast;
                if (settings.mpeEnabled && (settings.mpeInput != "mpe" || inZone))
                    noteOn (message, out, position);
                else
                    out.addEvent (message, position);
                continue;
            }

            if (message.isNoteOff())
            {
                if (auto* voice = findVoice (message.getChannel(), message.getNoteNumber()))
                {
                    auto transformed = message;
                    transformed.setChannel (voice->outputChannel);
                    releaseVoice (*voice, out, position, transformed);
                    updateAggregateAfterRelease (out, position);
                }
                else if (!sounding (message.getChannel(), message.getNoteNumber()))
                {
                    // The original member may have been stolen by another input finger.
                    out.addEvent (message, position);
                }
                continue;
            }

            if (message.isAllNotesOff() || message.isAllSoundOff())
            {
                std::array<bool, 16> destinations {};
                for (auto& voice : voices)
                    if (voice.active && voice.inputChannel == message.getChannel())
                    {
                        destinations[voice.outputChannel - 1] = true;
                        releaseVoice (voice, out, position);
                    }
                destinations[message.getChannel() - 1] = true;
                for (const auto& voice : voices)
                    if (voice.active)
                        destinations[voice.outputChannel - 1] = false;
                for (int ch = 0; ch < 16; ++ch)
                    if (destinations[ch])
                    {
                        auto release = message;
                        release.setChannel (ch + 1);
                        out.addEvent (release, position);
                    }
                updateAggregateAfterRelease (out, position);
                continue;
            }

            if (message.isControllerOfType (121))
                channelExpression[(size_t) message.getChannel() - 1].reset();
            if (! settings.mpeEnabled || ! isSourceExpression (message))
            {
                out.addEvent (message, position);
                continue;
            }

            const auto value = sourceValue (message);
            const auto sourceIsPerNote = settings.mpeInput == "mpe"
                                      || settings.mpeInput == "poly aftertouch";
            Voice* sourceVoice = nullptr;
            if (settings.mpeInput == "mpe")
                sourceVoice = findVoiceOnInputChannel (message.getChannel());
            else if (settings.mpeInput == "poly aftertouch")
                sourceVoice = findVoice (message.getChannel(), message.getNoteNumber());

            // A per-note gesture with no sounding note has no destination. Suppress it rather
            // than turning stale MPE traffic into a global control jump.
            if (sourceIsPerNote && sourceVoice == nullptr)
                continue;

            if (sourceVoice != nullptr)
                sourceVoice->expression = value;
            else
                channelExpression[(size_t) message.getChannel() - 1] = value;

            if (settings.mpeOutput == "mpe" || settings.mpeOutput == "poly aftertouch")
            {
                if (sourceIsPerNote)
                {
                    emitExpression (out, position, value, *sourceVoice);
                }
                else
                {
                    for (const auto& voice : voices)
                        if (voice.active && voice.inputChannel == message.getChannel())
                            emitExpression (out, position, value, voice);
                }
            }
            else
            {
                emitGlobalExpression (out, position,
                                      sourceIsPerNote ? collapsedValue (value) : value);
            }
        }
    }

    void allNotesOff (juce::MidiBuffer& out, int position)
    {
        if (!hasActiveVoices()) return;
        for (auto& voice : voices)
            if (voice.active)
                releaseVoice (voice, out, position);
        updateAggregateAfterRelease (out, position);
    }

private:
    struct Voice
    {
        bool active = false;
        int inputChannel = 0;
        int note = 0;
        int outputChannel = 0;
        float expression = 0.0f;
        std::uint64_t age = 0;
    };

    static constexpr int maxTrackedVoices = 32;
    std::array<Voice, maxTrackedVoices> voices {};
    std::array<std::optional<float>, 16> channelExpression {};
    NoteModuleSettings settings;
    std::uint64_t ageCounter = 0;
    int nextMemberChannel = 2;

    bool hasActiveVoices() const noexcept
    {
        for (const auto& voice : voices)
            if (voice.active)
                return true;
        return false;
    }

    Voice* findVoice (int inputChannel, int note) noexcept
    {
        Voice* newest = nullptr;
        for (auto& voice : voices)
            if (voice.active && voice.inputChannel == inputChannel && voice.note == note
                && (newest == nullptr || voice.age > newest->age))
                newest = &voice;
        return newest;
    }

    Voice* findVoiceOnInputChannel (int channel) noexcept
    {
        Voice* newest = nullptr;
        for (auto& voice : voices)
            if (voice.active && voice.inputChannel == channel
                && (newest == nullptr || voice.age > newest->age))
                newest = &voice;
        return newest;
    }

    bool sounding (int channel, int note) const noexcept
    {
        for (const auto& voice : voices)
            if (voice.active && voice.outputChannel == channel && voice.note == note) return true;
        return false;
    }

    void releaseVoice (Voice& voice, juce::MidiBuffer& out, int position, const juce::MidiMessage& release)
    {
        voice = {};
        if (!sounding (release.getChannel(), release.getNoteNumber()))
            out.addEvent (release, position);
    }

    void releaseVoice (Voice& voice, juce::MidiBuffer& out, int position)
    {
        releaseVoice (voice, out, position, juce::MidiMessage::noteOff (voice.outputChannel, voice.note));
    }

    int allocateMemberChannel (juce::MidiBuffer& out, int position)
    {
        const auto first = juce::jlimit (1, 16, settings.mpeMemberFirst);
        const auto last = juce::jlimit (first, 16, settings.mpeMemberLast);
        nextMemberChannel = juce::jlimit (first, last, nextMemberChannel);

        for (int offset = 0; offset <= last - first; ++offset)
        {
            const auto channel = first + ((nextMemberChannel - first + offset) % (last - first + 1));
            bool inUse = false;
            for (const auto& voice : voices)
                inUse = inUse || (voice.active && voice.outputChannel == channel);
            if (! inUse)
            {
                nextMemberChannel = channel == last ? first : channel + 1;
                return channel;
            }
        }

        Voice* oldest = nullptr;
        for (auto& voice : voices)
            if (voice.active && voice.outputChannel >= first && voice.outputChannel <= last
                && (oldest == nullptr || voice.age < oldest->age))
                oldest = &voice;
        if (oldest == nullptr)
            return first;
        const auto channel = oldest->outputChannel;
        releaseVoice (*oldest, out, position);
        return channel;
    }

    Voice& allocateVoice (juce::MidiBuffer& out, int position)
    {
        for (auto& voice : voices)
            if (! voice.active)
                return voice;

        auto* oldest = &voices.front();
        for (auto& voice : voices)
            if (voice.age < oldest->age)
                oldest = &voice;
        releaseVoice (*oldest, out, position);
        return *oldest;
    }

    void resetMpeChannel (juce::MidiBuffer& out, int channel, int position) const
    {
        out.addEvent (juce::MidiMessage::pitchWheel (channel, 8192), position);
        out.addEvent (juce::MidiMessage::controllerEvent (channel, 74, 64), position);
        out.addEvent (juce::MidiMessage::channelPressureChange (channel, 0), position);
    }

    void noteOn (const juce::MidiMessage& message, juce::MidiBuffer& out, int position)
    {
        // One MPE member channel represents one finger. A controller that reuses it without
        // releasing the old key is healed here rather than leaving the old destination stuck.
        // Ordinary MIDI can also retrigger the same channel/note before its note-off; that is
        // one logical voice too, so end its old transformed destination before replacing it.
        const bool aggregate = usesAggregate();
        const float oldAggregate = aggregate ? collapsedValue (0.0f) : 0.0f;
        auto* previous = settings.mpeInput == "mpe"
                       ? findVoiceOnInputChannel (message.getChannel())
                       : findVoice (message.getChannel(), message.getNoteNumber());
        if (previous != nullptr)
            releaseVoice (*previous, out, position);

        auto outputChannel = message.getChannel();
        if (settings.mpeOutput == "mpe")
        {
            outputChannel = allocateMemberChannel (out, position);
            resetMpeChannel (out, outputChannel, position);
        }
        else if (settings.mpeInput == "mpe")
        {
            outputChannel = juce::jlimit (1, 16, settings.mpeOutputChannel);
        }

        auto& voice = allocateVoice (out, position);
        const bool alreadySounding = sounding (outputChannel, message.getNoteNumber());
        voice.active = true;
        voice.inputChannel = message.getChannel();
        voice.note = message.getNoteNumber();
        voice.outputChannel = outputChannel;
        voice.expression = 0.0f;
        voice.age = ++ageCounter;

        auto transformed = message;
        transformed.setChannel (outputChannel);
        const auto& expression = channelExpression[(size_t) voice.inputChannel - 1];
        if (expression && settings.mpeOutput == "mpe")
            emitExpression (out, position, *expression, voice);
        if (aggregate)
        {
            const float next = collapsedValue (0.0f);
            if (value7 (next) != value7 (oldAggregate)) emitGlobalExpression (out, position, next);
        }
        if (!alreadySounding)
            out.addEvent (transformed, position);
        if (expression && settings.mpeOutput == "poly aftertouch")
            emitExpression (out, position, *expression, voice);
    }

    bool isMpeAxisMessage (const juce::MidiMessage& message, const juce::String& axis) const noexcept
    {
        if (message.getChannel() < settings.mpeMemberFirst
            || message.getChannel() > settings.mpeMemberLast)
            return false;
        if (axis == "pitch bend") return message.isPitchWheel();
        if (axis == "timbre")     return message.isController() && message.getControllerNumber() == 74;
        return message.isChannelPressure();
    }

    bool isSourceExpression (const juce::MidiMessage& message) const noexcept
    {
        if (settings.mpeInput == "mpe")
            return isMpeAxisMessage (message, settings.mpeInputAxis);
        if (settings.mpeInput == "poly aftertouch")
            return message.isAftertouch();
        if (settings.mpeInput == "channel pressure")
            return message.isChannelPressure();
        return message.isController() && message.getControllerNumber() == settings.mpeInputCc;
    }

    float sourceValue (const juce::MidiMessage& message) const noexcept
    {
        if (message.isPitchWheel())
            return (float) message.getPitchWheelValue() / 16383.0f;
        if (message.isAftertouch())
            return (float) message.getAfterTouchValue() / 127.0f;
        if (message.isChannelPressure())
            return (float) message.getChannelPressureValue() / 127.0f;
        return (float) message.getControllerValue() / 127.0f;
    }

    bool usesAggregate() const noexcept
    {
        return settings.mpeEnabled && settings.mpeCollapse != "latest"
            && (settings.mpeInput == "poly aftertouch" || settings.mpeInput == "mpe")
            && (settings.mpeOutput == "channel pressure" || settings.mpeOutput == "cc");
    }

    void updateAggregateAfterRelease (juce::MidiBuffer& out, int position) const
    {
        if (usesAggregate())
            emitGlobalExpression (out, position, collapsedValue (0.0f));
    }

    float collapsedValue (float latest) const noexcept
    {
        if (settings.mpeCollapse == "latest")
            return latest;
        float sum = 0.0f, highest = 0.0f;
        int count = 0;
        for (const auto& voice : voices)
            if (voice.active)
            {
                sum += voice.expression;
                highest = juce::jmax (highest, voice.expression);
                ++count;
            }
        if (settings.mpeCollapse == "highest")
            return highest;
        return count > 0 ? sum / (float) count : latest;
    }

    static int value7 (float normalized) noexcept
    {
        return juce::jlimit (0, 127, juce::roundToInt (normalized * 127.0f));
    }

    void emitMpeAxis (juce::MidiBuffer& out, int position, int channel, float value) const
    {
        if (settings.mpeOutputAxis == "pitch bend")
            out.addEvent (juce::MidiMessage::pitchWheel (
                              channel, juce::jlimit (0, 16383,
                                                    juce::roundToInt (value * 16383.0f))), position);
        else if (settings.mpeOutputAxis == "timbre")
            out.addEvent (juce::MidiMessage::controllerEvent (channel, 74, value7 (value)), position);
        else
            out.addEvent (juce::MidiMessage::channelPressureChange (channel, value7 (value)), position);
    }

    void emitExpression (juce::MidiBuffer& out, int position, float value,
                         const Voice& voice) const
    {
        if (settings.mpeOutput == "mpe")
            emitMpeAxis (out, position, voice.outputChannel, value);
        else
            out.addEvent (juce::MidiMessage::aftertouchChange (
                              voice.outputChannel, voice.note, value7 (value)), position);
    }

    void emitGlobalExpression (juce::MidiBuffer& out, int position, float value) const
    {
        const auto channel = juce::jlimit (1, 16, settings.mpeOutputChannel);
        if (settings.mpeOutput == "cc")
            out.addEvent (juce::MidiMessage::controllerEvent (
                              channel, juce::jlimit (0, 127, settings.mpeOutputCc),
                              value7 (value)), position);
        else
            out.addEvent (juce::MidiMessage::channelPressureChange (channel, value7 (value)), position);
    }
};

} // namespace conspire::perf
