#pragma once
#include <clap/clap.h>
#include <lv2/atom/atom.h>
#include <lv2/time/time.h>
#include <lv2/urid/urid.h>
#include <cmath>
#include <cstring>
#include <optional>

// Hosts may send only changes, at any frame in the input sequence. Keep
// musical time between updates and publish the latest position to PanelHost.
namespace lv2player
{
struct Time
{
    LV2_URID object {}, position {}, speed {}, bpm {}, beat {}, bar {}, barBeat {}, width {}, unit {};
    LV2_URID integer {}, longInt {}, real {}, precise {};
    double sampleRate {}, velocity {}, tempo {}, numerator {}, denominator {}, beats {};
    bool known = false, located = false;
    clap_event_transport_t transport {};

    void init (LV2_URID_Map& map, double rate)
    {
        auto id = [&] (const char* key) { return map.map (map.handle, key); };
        object = id (LV2_ATOM__Object);
        position = id (LV2_TIME__Position);
        speed = id (LV2_TIME__speed);
        bpm = id (LV2_TIME__beatsPerMinute);
        beat = id (LV2_TIME__beat);
        bar = id (LV2_TIME__bar);
        barBeat = id (LV2_TIME__barBeat);
        width = id (LV2_TIME__beatsPerBar);
        unit = id (LV2_TIME__beatUnit);
        integer = id (LV2_ATOM__Int);
        longInt = id (LV2_ATOM__Long);
        real = id (LV2_ATOM__Float);
        precise = id (LV2_ATOM__Double);
        sampleRate = rate;
    }

    template<class T>
    static double read (const LV2_Atom& atom)
    {
        T value;
        std::memcpy (&value, &atom + 1, sizeof value);
        return static_cast<double> (value);
    }

    std::optional<double> number (const LV2_Atom& atom) const
    {
        if (atom.type == real && atom.size == sizeof (float)) return read<float> (atom);
        if (atom.type == precise && atom.size == sizeof (double)) return read<double> (atom);
        if (atom.type == integer && atom.size == sizeof (int32_t)) return read<int32_t> (atom);
        if (atom.type == longInt && atom.size == sizeof (int64_t)) return read<int64_t> (atom);
        return {};
    }

    void advance (uint32_t frames)
    {
        if (located) beats += frames * velocity * tempo / (60 * sampleRate);
    }

    void accept (const LV2_Atom_Event& event, uint32_t frames, uint32_t& offset)
    {
        if (event.body.type != object || event.body.size < sizeof (LV2_Atom_Object_Body)
            || event.time.frames < offset || event.time.frames >= frames) return;
        auto* body = reinterpret_cast<const LV2_Atom_Object_Body*> (&event + 1);
        if (body->otype != position) return;
        auto current = static_cast<uint32_t> (event.time.frames);
        advance (current - offset);
        offset = current;
        known = true;
        std::optional<double> absolute, measure, within;
        auto* cursor = reinterpret_cast<const uint8_t*> (body + 1);
        auto remaining = event.body.size - sizeof (*body);
        while (remaining >= sizeof (LV2_Atom_Property_Body))
        {
            auto& prop = *reinterpret_cast<const LV2_Atom_Property_Body*> (cursor);
            auto bytes = sizeof prop + ((uint64_t (prop.value.size) + 7) & ~uint64_t (7));
            if (bytes > remaining) break;
            cursor += bytes;
            remaining -= bytes;
            auto n = number (prop.value);
            if (!n || !std::isfinite (*n)) continue;
            if (prop.key == speed) velocity = *n;
            if (prop.key == bpm && *n > 0) tempo = *n;
            if (prop.key == beat) absolute = n;
            if (prop.key == bar) measure = n;
            if (prop.key == barBeat) within = n;
            if (*n >= 1 && *n <= 65535 && std::floor (*n) == *n)
            {
                if (prop.key == width) numerator = *n;
                if (prop.key == unit) denominator = *n;
            }
        }
        if (!absolute && measure && within && numerator) absolute = *measure * numerator + *within;
        if (absolute) { beats = *absolute; located = true; }
    }

    const clap_event_transport_t* snapshot()
    {
        if (!known) return nullptr;
        transport.flags = velocity != 0 ? CLAP_TRANSPORT_IS_PLAYING : 0;
        if (tempo > 0)
        {
            transport.flags |= CLAP_TRANSPORT_HAS_TEMPO;
            transport.tempo = tempo;
        }
        if (numerator && denominator)
        {
            transport.flags |= CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
            transport.tsig_num = static_cast<uint16_t> (numerator);
            transport.tsig_denom = static_cast<uint16_t> (denominator);
        }
        const auto fixed = beats * CLAP_BEATTIME_FACTOR;
        if (located && fixed >= double (INT64_MIN) && fixed < double (INT64_MAX))
        {
            transport.flags |= CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
            transport.song_pos_beats = static_cast<clap_beattime> (fixed);
        }
        return &transport;
    }
};
}
