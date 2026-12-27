#pragma once

#include <array>
#include <atomic>
#include <limits>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include "PatternModel.h"

// ArticulationManagerEngine — turns named trigger notes into messages an instrument uses to
// select articulations. It deliberately wraps the musical MIDI chain rather than sitting inside
// it: trigger notes are controls, so a part's playable key zone must not reject them; generated
// keyswitches must not be transposed, harmonised or scale-folded on their way to the instrument.
//
// A trigger can emit a short keyswitch, bank-select + program change, or one CC. This covers the
// three practical formats exposed by orchestral plug-ins and hardware without putting scripts on
// the audio thread. Trigger note-on performs the action and trigger note-off is consumed.
//
// The controlling thread compiles a complete replacement. The audio thread takes it by
// swapping buffers under a try-lock and keeps its previous map if the publisher is busy.

namespace conspire::perf
{

class ArticulationManagerEngine
{
public:
    static constexpr int maxArticulations = 32;

    void setPartInputChannel (int channel) noexcept
    {
        partInputChannel.store (juce::jlimit (0, 16, channel));
    }

    void setPartEnabled (bool shouldBeEnabled) noexcept
    {
        partEnabled.store (shouldBeEnabled);
    }

    void setSlots (const juce::Array<MidiSlot>& slots)
    {
        std::vector<Compiled> replacement;

        for (const auto& slot : slots)
        {
            if (slot.type != "articulation" || slot.bypassed || ! slot.mod.articulationEnabled)
                continue;

            int slotEntries = 0;
            for (const auto& source : slot.mod.articulations)
            {
                if (slotEntries++ >= maxArticulations)
                    break;

                auto& destination = replacement.emplace_back();
                destination.identity = identityOf (slot.slotId, source.articulationId);
                destination.triggerNote = juce::jlimit (0, 127, source.triggerNote);
                destination.triggerChannel = juce::jlimit (0, 16, source.triggerChannel);
                destination.type = source.type == "program change" ? programChange
                                      : source.type == "cc" ? controller : keyswitch;
                destination.outputChannel = juce::jlimit (0, 16, source.outputChannel);
                destination.keyswitchNote = juce::jlimit (0, 127, source.keyswitchNote);
                destination.keyswitchVelocity = juce::jlimit (1, 127, source.keyswitchVelocity);
                destination.program = juce::jlimit (0, 127, source.program);
                destination.bankMsb = juce::jlimit (-1, 127, source.bankMsb);
                destination.bankLsb = juce::jlimit (-1, 127, source.bankLsb);
                destination.controllerNumber = juce::jlimit (0, 127, source.controller);
                destination.controllerValue = juce::jlimit (0, 127, source.controllerValue);
            }
        }

        const juce::SpinLock::ScopedLockType lock (mapLock);
        replacement.swap (pendingEntries);
        mapChanged = true;
    }

    static juce::int64 identityOf (const juce::String& slot, const juce::String& entry)
    {
        return (slot + "/" + entry).hashCode64();
    }

    bool selected (juce::int64 identity) const noexcept { return active.load() == identity; }

    // One producer (controller/UI) and one consumer (the part's audio callback).
    void requestSelection (juce::int64 identity)
    {
        auto region = pending.write (1);
        if (region.blockSize1) requests[(size_t) region.startIndex1] = identity;
    }

    enum class Source { live, sequencer };

    void resetTriggers() noexcept { consumed = {}; }

    /** Splits input into ordinary playable/configuration MIDI and articulation actions. Both
        outputs are cleared. Actions must be appended after the musical insert chain. */
    void process (const juce::MidiBuffer& input, juce::MidiBuffer& playable,
                  juce::MidiBuffer& actions, Source source = Source::live) noexcept
    {
        playable.clear();
        actions.clear();
        {
            const juce::SpinLock::ScopedTryLockType lock (mapLock);
            if (lock.isLocked() && mapChanged)
            {
                entries.swap (pendingEntries);
                mapChanged = false;
            }
        }
        auto& triggers = consumed[(size_t) source];
        const auto partChannel = partInputChannel.load();

        const bool enabled = partEnabled.load();
        {
            auto available = pending.read (pending.getNumReady());
            available.forEach ([&] (int i)
            {
                if (!enabled) return;
                for (const auto& entry : entries)
                {
                    if (entry.identity != requests[(size_t) i]) continue;
                    const int triggerChannel = entry.triggerChannel;
                    emitSelection (entry, triggerChannel ? triggerChannel : juce::jmax (1, partChannel), 0, actions);
                    break;
                }
            });
        }

        for (const auto metadata : input)
        {
            if (metadata.numBytes != 3)
            {
                playable.addEvent (metadata.data, metadata.numBytes, metadata.samplePosition);
                continue;
            }
            const auto message = metadata.getMessage();
            if (! message.isNoteOnOrOff())
            {
                if (message.isAllNotesOff() || message.isAllSoundOff())
                    triggers[(size_t) message.getChannel() - 1].fill (0);
                playable.addEvent (message, metadata.samplePosition);
                continue;
            }

            const auto incomingChannel = message.getChannel();
            const auto note = message.getNoteNumber();
            auto& captured = triggers[(size_t) incomingChannel - 1][(size_t) note];
            if (message.isNoteOff())
            {
                if (captured > 0) --captured;
                else playable.addEvent (message, metadata.samplePosition);
                continue;
            }
            if (!enabled)
            {
                playable.addEvent (message, metadata.samplePosition);
                continue;
            }
            const Compiled* matched = nullptr;
            for (const auto& candidate : entries)
            {
                if (candidate.triggerNote != note)
                    continue;
                const auto explicitChannel = candidate.triggerChannel;
                const auto acceptedChannel = explicitChannel > 0 ? explicitChannel : partChannel;
                if (acceptedChannel == 0 || acceptedChannel == incomingChannel)
                {
                    matched = &candidate;
                    break;
                }
            }

            if (matched == nullptr)
            {
                playable.addEvent (message, metadata.samplePosition);
                continue;
            }

            if (captured < std::numeric_limits<unsigned short>::max()) ++captured;
            emitSelection (*matched, incomingChannel, metadata.samplePosition, actions);
        }
    }

private:
    enum OutputType { keyswitch = 0, programChange, controller };
    struct Compiled
    {
        juce::int64 identity {0};
        int triggerNote { 24 };
        int triggerChannel { 0 };
        int type { keyswitch };
        int outputChannel { 0 };
        int keyswitchNote { 24 };
        int keyswitchVelocity { 100 };
        int program { 0 };
        int bankMsb { -1 };
        int bankLsb { -1 };
        int controllerNumber { 0 };
        int controllerValue { 127 };
    };

    void emitSelection (const Compiled& entry, int incomingChannel, int position, juce::MidiBuffer& actions) noexcept
    {
        active.store (entry.identity);
        const auto outputChannel = entry.outputChannel > 0
                                     ? entry.outputChannel : incomingChannel;
        switch (entry.type)
        {
            case programChange:
                if (const auto msb = entry.bankMsb; msb >= 0)
                    actions.addEvent (juce::MidiMessage::controllerEvent (outputChannel, 0, msb),
                                      position);
                if (const auto lsb = entry.bankLsb; lsb >= 0)
                    actions.addEvent (juce::MidiMessage::controllerEvent (outputChannel, 32, lsb),
                                      position);
                actions.addEvent (juce::MidiMessage::programChange (outputChannel,
                                                                     entry.program),
                                  position);
                break;
            case controller:
                actions.addEvent (juce::MidiMessage::controllerEvent (
                                      outputChannel, entry.controllerNumber,
                                      entry.controllerValue), position);
                break;
            case keyswitch:
            default:
            {
                const auto key = entry.keyswitchNote;
                actions.addEvent (juce::MidiMessage::noteOn (
                                      outputChannel, key,
                                      (juce::uint8) entry.keyswitchVelocity), position);
                // Most articulation engines latch on note-on; the paired release prevents a
                // library that tracks held keys from leaving a silent key logically down.
                actions.addEvent (juce::MidiMessage::noteOff (outputChannel, key), position);
                break;
            }
        }
    }

    juce::AbstractFifo pending {64};
    std::array<juce::int64,64> requests {};
    std::atomic<juce::int64> active {0};
    juce::SpinLock mapLock;
    bool mapChanged = false;
    std::vector<Compiled> pendingEntries, entries;
    std::array<std::array<std::array<unsigned short, 128>, 16>, 2> consumed {};
    std::atomic<int> partInputChannel { 0 };
    std::atomic<bool> partEnabled { true };
};

} // namespace conspire::perf
