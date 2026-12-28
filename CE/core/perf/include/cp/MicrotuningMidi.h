#pragma once

#include <cr/Microtuning.h>
#include <vector>
#include "PerfSupport.h"

namespace conspire::perf
{

/** Universal Real-Time SysEx, Single Note Tuning Change (08 02), tuning program 0 by
    default. MIDI's count byte tops out at 127, so a full keyboard is intentionally two
    messages. Each note is encoded as semitone plus a 14-bit fraction. */
inline std::vector<MidiMessage> mtsSingleNoteTuningMessages (const Microtuning& tuning)
{
    std::vector<MidiMessage> messages;
    for (int first = 0; first < 128; first += 127)
    {
        const auto count = std::min (127, 128 - first);
        std::vector<std::uint8_t> body;
        body.reserve ((size_t) 6 + (size_t) count * 4);
        body.push_back (0x7f); // universal real-time
        body.push_back ((std::uint8_t) clampTo (0, 127, tuning.mtsDeviceId));
        body.push_back (0x08); // MIDI Tuning Standard
        body.push_back (0x02); // single-note tuning change, no bank
        body.push_back ((std::uint8_t) clampTo (0, 127, tuning.mtsProgram));
        body.push_back ((std::uint8_t) count);

        for (int note = first; note < first + count; ++note)
        {
            auto pitch = clampTo (0.0, 127.99993896484375,
                                       tunedMidiPitch (tuning, note));
            auto semitone = clampTo (0, 127, (int) std::floor (pitch));
            auto fraction = roundToInt ((pitch - (double) semitone) * 16384.0);
            if (fraction >= 16384)
            {
                fraction = 0;
                semitone = std::min (127, semitone + 1);
            }
            fraction = clampTo (0, 16383, fraction);
            body.push_back ((std::uint8_t) note);
            body.push_back ((std::uint8_t) semitone);
            body.push_back ((std::uint8_t) ((fraction >> 7) & 0x7f));
            body.push_back ((std::uint8_t) (fraction & 0x7f));
        }

        messages.push_back (MidiMessage::createSysExMessage (body.data(), (int) body.size()));
    }
    return messages;
}

} // namespace conspire::perf
