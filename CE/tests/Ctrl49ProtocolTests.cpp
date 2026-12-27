// Golden-byte tests for conspire::ctrl49 — the CTRL49 vendor SysEx protocol library.
//
// Expected byte strings come from the reverse-engineering handoff
// (CTRL49_CONspire_Complete_Engineering_Handoff.md): frames either proven live on the
// physical keyboard or decoded exactly from the captured VIP replay. Vectors marked
// "derived" follow the documented layouts/algorithms but were not printed verbatim in
// the handoff.

#include "ControlSurface/Ctrl49Protocol.h"

#include <iomanip>
#include <iostream>
#include <sstream>

namespace
{
using conspire::ctrl49::Bytes;

int failures = 0;

std::string hex (const Bytes& bytes)
{
    std::ostringstream out;
    for (std::size_t i = 0; i < bytes.size(); ++i)
        out << (i ? " " : "") << std::uppercase << std::hex << std::setw (2)
            << std::setfill ('0') << static_cast<int> (bytes[i]);
    return out.str();
}

void check (bool cond, const std::string& label)
{
    std::cout << (cond ? "  PASS  " : "  FAIL  ") << label << std::endl;
    if (! cond) ++failures;
}

void checkBytes (const Bytes& actual, const Bytes& expected, const std::string& label)
{
    const bool ok = actual == expected;
    check (ok, label);
    if (! ok)
    {
        std::cout << "          expected: " << hex (expected) << "\n";
        std::cout << "          actual:   " << hex (actual) << std::endl;
    }
}

template <typename Fn>
void checkThrows (Fn&& fn, const std::string& label)
{
    bool threw = false;
    try { fn(); }
    catch (const std::invalid_argument&) { threw = true; }
    check (threw, label);
}
} // namespace

int main()
{
    using namespace conspire::ctrl49;

    std::cout << "Ctrl49 protocol test\n--------------------\n";

    // --- base-128 ---------------------------------------------------------------------------------
    checkBytes (encodeBase128 (160, 2), { 0x01, 0x20 }, "base-128: 160 -> 01 20");
    checkBytes (encodeBase128 (44, 2),  { 0x00, 0x2C }, "base-128: 44 -> 00 2C");
    checkBytes (encodeBase128 (3406, 4), { 0x00, 0x00, 0x1A, 0x4E }, "base-128: 3406 -> 00 00 1A 4E");
    check (decodeBase128 (Bytes { 0x01, 0x20 }.data(), 2) == 160, "base-128 decode: 01 20 -> 160");
    check (decodeBase128 (Bytes { 0x02, 0x01 }.data(), 2) == 0x0101, "base-128 decode: 02 01 -> 0x0101");
    checkThrows ([] { encodeBase128 (0x4000, 2); }, "base-128: 0x4000 does not fit two digits");

    // --- MIDI-7 bitstream -------------------------------------------------------------------------
    checkBytes (encodeMidi7 ({ 0xFF }), { 0x7F, 0x01 }, "MIDI-7: FF -> 7F 01 (derived)");
    checkBytes (encodeMidi7 ({ 0x69, 0x6E, 0x69, 0x74 }), { 0x69, 0x5C, 0x25, 0x23, 0x07 },
                "MIDI-7: 'init' -> 69 5C 25 23 07 (derived)");
    check (encodeMidi7 (Bytes (512, 0x55)).size() == 586, "MIDI-7: 512 raw bytes -> 586 encoded");
    check (encodeMidi7 ({}).empty(), "MIDI-7: empty in, empty out");

    {   // round-trip with deterministic pseudo-random data across chunk-relevant sizes
        bool ok = true;
        std::uint32_t seed = 0x12345678;
        for (const std::size_t size : { std::size_t (1), std::size_t (7), std::size_t (8),
                                        std::size_t (334), std::size_t (512) })
        {
            Bytes raw (size);
            for (auto& b : raw)
            {
                seed = seed * 1664525u + 1013904223u;
                b = static_cast<std::uint8_t> (seed >> 24);
            }
            if (decodeMidi7 (encodeMidi7 (raw), raw.size()) != raw)
                ok = false;
        }
        check (ok, "MIDI-7: encode/decode round-trips (1, 7, 8, 334, 512 bytes)");
    }

    // --- session frames (PROVEN-LIVE) -------------------------------------------------------------
    checkBytes (buildIdentityQuery(),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x03, 0x08, 0x00, 0x00, 0xF7 },
                "identity query 03/08");
    checkBytes (buildKeepalive(),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x03, 0x00, 0x00, 0x00, 0xF7 },
                "keepalive 03/00");

    // --- display runtime frames (PROVEN-LIVE / PROVEN-REPLAY) --------------------------------------
    checkBytes (buildBindLua (2, 0x0101),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x02, 0x3A, 0x00, 0x05,
                  0x02, 0x02, 0x10, 0x02, 0x01, 0xF7 },
                "bind target 2 to Lua 0x0101 (02/3A)");
    checkBytes (buildSetLayerPosition (0x20, 2, 0, 0),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x02, 0x0E, 0x00, 0x08,
                  0x20, 0x0D, 0x02, 0x02, 0x00, 0x00, 0x00, 0x00, 0xF7 },
                "position target 2 at (0,0), group 0x20 (02/0E)");
    checkBytes (buildSetLayerPosition (0x21, 6, 160, 44),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x02, 0x0E, 0x00, 0x08,
                  0x21, 0x0D, 0x02, 0x06, 0x01, 0x20, 0x00, 0x2C, 0xF7 },
                "position target 6 at (160,44), group 0x21 (02/0E)");
    checkBytes (buildCreateTarget (2),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x02, 0x39, 0x00, 0x02, 0x02, 0x02, 0xF7 },
                "create target 2 (02/39)");
    checkBytes (buildSceneBegin (0x20),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x02, 0x0D, 0x00, 0x02, 0x20, 0x01, 0xF7 },
                "scene begin group 0x20 (02/0D)");
    checkBytes (buildSceneActivate (0x20),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x02, 0x10, 0x00, 0x01, 0x20, 0xF7 },
                "scene activate group 0x20 (02/10)");

    // --- Lua call / draw (documented layout; encoded name derived) ---------------------------------
    checkBytes (buildLuaCall (2, "init", {}),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x02, 0x3C, 0x00, 0x0F,
                  0x02, 0x02,
                  0x00, 0x04, 0x00, 0x05, 0x69, 0x5C, 0x25, 0x23, 0x07,
                  0x00, 0x00, 0x00, 0x00, 0xF7 },
                "Lua call init() on target 2 (02/3C, derived)");
    checkBytes (buildDraw (2, { 0x01 }),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x02, 0x3B, 0x00, 0x08,
                  0x02, 0x02, 0x00, 0x01, 0x00, 0x02, 0x01, 0x00, 0xF7 },
                "draw([01]) on target 2 (02/3B, derived)");

    // --- LEDs and pad RGB (PROVEN-LIVE) ------------------------------------------------------------
    checkBytes (buildLedLevel (kLedPadBankA, kLedOn),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x04, 0x05, 0x00, 0x02, 0x2A, 0x7F, 0xF7 },
                "bank A LED on (04/05)");
    checkBytes (buildPadRgb (1, 255, 165, 0),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x04, 0x06, 0x00, 0x09,
                  0x01, 0x00, 0x00, 0x01, 0x7F, 0x01, 0x25, 0x00, 0x00, 0xF7 },
                "pad 1 RGB orange 255,165,0 (04/06)");
    checkThrows ([] { buildPadRgb (0, 1, 2, 3); }, "pad RGB rejects pad ID 0");
    checkThrows ([] { buildPadRgb (9, 1, 2, 3); }, "pad RGB rejects pad ID 9");

    // --- object upload (documented layout) ---------------------------------------------------------
    const ObjectKey landingLua { kObjectTypeLua, 0x0101 };
    checkBytes (objectKeyBytes (landingLua), { 0x00, 0x10, 0x02, 0x01 },
                "object key Lua 0x0101 -> 00 10 02 01");
    checkBytes (buildObjectBegin (landingLua, 3406),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x05, 0x00, 0x00, 0x09,
                  0x00, 0x10, 0x02, 0x01, 0x00, 0x00, 0x1A, 0x4E, 0x04, 0xF7 },
                "object begin: Lua 0x0101, 3406 raw bytes, flags 04 (05/00, derived)");
    checkBytes (buildObjectEnd (landingLua),
                { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x05, 0x0B, 0x00, 0x05,
                  0x00, 0x10, 0x02, 0x01, 0x01, 0xF7 },
                "object end: status 1 (05/0B, derived)");

    {   // The proven minimal-loader shape: 3,406 raw bytes (3,405 source + NUL) uploads as
        // one begin, seven <=512-byte chunks, one end — nine frames total.
        Bytes raw (3406, 0x2A);
        const auto frames = buildObjectUpload (landingLua, raw);
        check (frames.size() == 9, "upload of 3406 bytes -> 9 frames (begin + 7 chunks + end)");

        // Chunk frame layout: header(8) + length(2) + key(4) + rawSize(4) + offset(4)
        // + encodedSize(2) + encoded data + F7. A full 512-byte chunk encodes to 586.
        check (frames[1].size() == 8 + 2 + 4 + 4 + 4 + 2 + 586 + 1,
               "first chunk frame: 512 raw -> 586 encoded bytes");

        // Last chunk carries the remainder: 3406 - 6*512 = 334 raw -> 382 encoded.
        check (frames[7].size() == 8 + 2 + 4 + 4 + 4 + 2 + 382 + 1,
               "last chunk frame: 334 raw -> 382 encoded bytes");

        // Every byte of every frame between F0 and F7 must be MIDI-safe.
        bool safe = true;
        for (const auto& frame : frames)
            for (std::size_t i = 1; i + 1 < frame.size(); ++i)
                if (frame[i] >= 0x80)
                    safe = false;
        check (safe, "all upload frame bytes are MIDI-safe (< 0x80)");
    }

    // --- frame validation -------------------------------------------------------------------------
    checkThrows ([] { buildFrame (0x02, 0x3B, { 0x80 }); }, "frame rejects payload byte >= 0x80");
    checkThrows ([] { buildFrame (0x02, 0x3B, Bytes (1001, 0x00)); },
                 "frame rejects a payload over the device's 1000-byte limit");
    check (buildFrame (0x02, 0x3B, Bytes (1000, 0x00)).size() == 1000 + 11, "and takes exactly 1000");
    {   // the largest upload chunk the session sends stays inside it
        const auto chunks = buildObjectUpload (ObjectKey { 0x000E, 0x0200 }, Bytes (512, 0xFF));
        check (chunks.size() == 3 && chunks[1].size() - 11 <= kMaxPayloadBytes,
               "a full 512-byte upload chunk fits the frame limit");
    }

    // --- device settings and the ping (VIP's frames from the USB captures, fourth reading) -----------
    {
        const Bytes h { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08 };
        const auto frame = [&h] (std::uint8_t type, std::uint8_t command, const Bytes& payload)
        {
            Bytes f = h;
            f.push_back (type);
            f.push_back (command);
            f.push_back (static_cast<std::uint8_t> (payload.size() >> 7));
            f.push_back (static_cast<std::uint8_t> (payload.size() & 0x7F));
            f.insert (f.end(), payload.begin(), payload.end());
            f.push_back (0xF7);
            return f;
        };

        checkBytes (buildSetSetting (setting::kRequestedMode, 2), frame (0x04, 0x01, { 0x0E, 0x40, 0x00, 0x00, 0x02 }),
                    "04/01 setting 14 = 2: VIP's first setting write, byte for byte");
        checkBytes (buildSetSetting (setting::kRequestedMode, 1), frame (0x04, 0x01, { 0x0E, 0x40, 0x00, 0x00, 0x01 }),
                    "04/01 setting 14 = 1: what VIP sends when it closes");
        checkBytes (buildSetSetting (setting::kRequestedMode2, 0), frame (0x04, 0x01, { 0x0F, 0x40, 0x00, 0x00, 0x00 }),
                    "04/01 setting 15 = 0: what VIP writes at every start");
        checkBytes (buildSetSetting (setting::kOctave, -2), frame (0x04, 0x01, { 0x16, 0x3F, 0x7F, 0x7F, 0x7E }),
                    "04/01 octave -2: a negative travels as 2^27 - 2 (derived)");
        check (tempoToSettingValue (120.0) == (120 << 16), "tempo 120 BPM is 120 << 16 (16.16)");
        checkBytes (buildSetSetting (setting::kInternalTempo, tempoToSettingValue (120.0)),
                    frame (0x04, 0x01, { 0x1D, 0x43, 0x60, 0x00, 0x00 }),
                    "04/01 internal tempo 120.0 (derived)");
        checkThrows ([] { buildSetSetting (setting::kOctave, 1 << 27); },
                     "04/01 refuses a value past the wire's 28 bits");
        checkThrows ([] { buildSetSetting (36, 1); }, "04/01 refuses a factory reset (setting 36)");
        checkThrows ([] { buildSetSetting (setting::kRequestedMode, 3); }, "04/01 refuses setting 14 = 3");

        checkBytes (buildReadSetting (setting::kTimeDivState), frame (0x04, 0x02, { 0x0A }),
                    "04/02 read setting 10: VIP's first read, byte for byte");
        checkBytes (buildReadSetting (setting::kInternalTempo), frame (0x04, 0x02, { 0x1D }),
                    "04/02 read setting 29, as VIP reads the tempo");
        checkThrows ([] { buildReadSetting (static_cast<std::uint8_t> (kLastSettingId + 1)); },
                     "04/02 refuses an id past the table");

        // The keyboard's answers, captured.
        {
            const auto channel = parseSettingReply (frame (0x04, 0x02, { 0x12, 0x40, 0x00, 0x00, 0x01 }));
            const auto octave  = parseSettingReply (frame (0x04, 0x02, { 0x16, 0x40, 0x00, 0x00, 0x00 }));
            const auto tempo   = parseSettingReply (frame (0x04, 0x02, { 0x1D, 0x41, 0x2C, 0x00, 0x00 }));
            check (channel && channel->id == setting::kCommonChannel && channel->value == 1,
                   "a captured answer: common channel (18) is 1");
            check (octave && octave->id == setting::kOctave && octave->value == 0, "a captured answer: octave (22) is 0");
            check (tempo && tempo->id == setting::kInternalTempo && settingValueToTempo (tempo->value) == 43.0,
                   "a captured answer: the tempo (29) the CTRL49 reported, 43.0");
            const auto negative = parseSettingReply (frame (0x04, 0x02, { 0x16, 0x3F, 0x7F, 0x7F, 0x7E }));
            check (negative && negative->value == -2, "an answer of -2 reads back as -2");
        }
        check (! parseSettingReply (buildReadSetting (setting::kOctave)) && ! parseSettingReply (buildKeepalive())
                 && ! parseSettingReply (frame (0x04, 0x02, { 0x16, 0x40, 0x00 })),
               "a host's own read, another frame or a short answer is not a setting answer");

        checkBytes (buildPing(), frame (0x06, 0x02, {}), "06/02 ping");
        check (isPingReply (frame (0x06, 0x03, { 0x00 })), "06/03 with one zero byte is the ping's answer");
        check (! isPingReply (buildPing()) && ! isPingReply (frame (0x03, 0x01, { 0x02 }))
                 && ! isPingReply (frame (0x06, 0x03, {})),
               "the ping itself, a keepalive answer or an empty 06/03 is not");
        check (! refusalReason (buildPing()), "the ping passes the refuse list");
    }

    // --- refusals (tools/ctrl49/README.md: second, ninth and eleventh readings) --------------------
    {
        // A setting write as the keyboard reads it: id, then the value + 2^27 in four digits.
        const auto settingWrite = [] (std::uint8_t id, std::int64_t value)
        {
            Bytes payload { id };
            const Bytes digits = encodeBase128 (static_cast<std::uint32_t> (value + 0x08000000), 4);
            payload.insert (payload.end(), digits.begin(), digits.end());
            return payload;
        };
        const auto refused = [] (std::uint8_t type, std::uint8_t command, const Bytes& payload)
        {
            bool threw = false;
            try { buildFrame (type, command, payload); }
            catch (const std::invalid_argument&) { threw = true; }
            return refusalReason (type, command, payload).has_value() && threw;
        };
        const auto allowed = [] (std::uint8_t type, std::uint8_t command, const Bytes& payload)
        {
            if (refusalReason (type, command, payload)) return false;
            try { buildFrame (type, command, payload); return true; }
            catch (const std::invalid_argument&) { return false; }
        };

        // Restarts, update mode, flash writes: refused whatever they carry.
        check (refused (0x03, 0x02, {}), "03/02 (restart) is refused");
        check (refused (0x03, 0x06, {}), "03/06 (update mode) is refused");
        check (refused (0x03, 0x07, {}), "03/07 (writes the requested mode back) is refused");
        check (refused (0x06, 0x00, {}) && refused (0x06, 0x01, {}),
               "06/00 and 06/01 (firmware renewal and restart) are refused");
        check (refused (0x05, 0x02, objectKeyBytes ({ kObjectTypeLua, 0x0101 })),
               "05/02 (write an object to flash) is refused");
        check (refused (0x05, 0x04, { 0x02 }), "05/04 (erase a storage area) is refused");
        check (refused (0x05, 0x06, {}), "05/06 (mark the asset flash valid) is refused");
        check (refused (0x04, 0x00, { 0x00, 0x01, 0x00, 0x05 }), "04/00 (press a panel control) is refused");
        check (refused (0x04, 0x04, objectKeyBytes ({ 0x0020, 0x0000 })), "04/04 (object into a preset) is refused");
        check (refused (0x04, 0x07, { 0x7F, 0x01 }) && refused (0x04, 0x08, {}),
               "04/07 and 04/08 (preset editing and saving) are refused");

        // The object begin: only the RAM state goes out.
        const ObjectKey lua { kObjectTypeLua, 0x0101 };
        {
            const Bytes begin = buildObjectBegin (lua, 3406);
            check (allowed (0x05, 0x00, Bytes (begin.begin() + 10, begin.end() - 1)),
                   "05/00 with storage state 4 (RAM) is built");
        }
        checkThrows ([&lua] { buildObjectBegin (lua, 3406, 0x02); },
                     "05/00 with storage state 2 (a flash area) is refused");
        check (refused (0x05, 0x00, { 0x00, 0x10, 0x02, 0x01, 0x00, 0x00, 0x1A, 0x4E }),
               "and so is a 05/00 without its storage state");

        // Settings: the session's own write, and the ones HoSTage could use, pass.
        check (allowed (0x04, 0x01, { 0x0E, 0x40, 0x00, 0x00, 0x02 }),
               "the session's own 04/01 (setting 14 = 2, VIP mode) is built byte for byte");
        check (allowed (0x04, 0x01, settingWrite (14, 1)), "setting 14 = 1 (leave VIP mode) is allowed");
        check (allowed (0x04, 0x01, settingWrite (15, 0)), "setting 15 = 0 (as VIP writes it) is allowed");
        check (allowed (0x04, 0x01, settingWrite (16, 1)), "setting 16 = 1 (VIP timeout off) is allowed");
        check (allowed (0x04, 0x01, settingWrite (20, 3)), "setting 20 = 3 (brightness) is allowed");
        check (allowed (0x04, 0x01, settingWrite (22, -2)), "setting 22 = -2 (octave, a negative) is allowed");
        check (allowed (0x04, 0x01, settingWrite (29, 120 << 16)), "setting 29 = 120.0 (tempo) is allowed");

        // ... and every write that switches modes, writes flash, resets or reads past the table does not.
        check (refused (0x04, 0x01, settingWrite (14, 3)), "setting 14 = 3 (toward update mode) is refused");
        check (refused (0x04, 0x01, settingWrite (14, 0)), "setting 14 = 0 is refused");
        check (refused (0x04, 0x01, settingWrite (15, 1)), "setting 15 = 1 is refused");
        check (refused (0x04, 0x01, settingWrite (13, 2)), "setting 13 (firmware mode) is refused");
        check (refused (0x04, 0x01, settingWrite (9, 0)), "setting 9 (no name) is refused");
        bool flashOrReset = true;
        for (std::uint8_t id = 33; id <= 37; ++id)
            flashOrReset = flashOrReset && refused (0x04, 0x01, settingWrite (id, 1));
        check (flashOrReset, "settings 33-37 (save, versions, factory reset, send program) are refused");
        check (refused (0x04, 0x01, settingWrite (38, 0)) && refused (0x04, 0x01, settingWrite (127, 0)),
               "setting ids past the table are refused");
        check (refused (0x04, 0x01, { 0x14, 0x40 }), "a truncated setting write is refused");

        // Setting reads: anything in the table, nothing past it.
        check (allowed (0x04, 0x02, { 0x0A }), "the session's own 04/02 (read setting 10) is built");
        check (allowed (0x04, 0x02, { kLastSettingId }), "reading the last setting (37) is allowed");
        check (refused (0x04, 0x02, { 38 }) && refused (0x04, 0x02, {}),
               "reading past the table, or with no id, is refused");

        // Everything CONspire builds still builds.
        check (allowed (0x01, 0x00, { 0x01, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }),
               "01/00 (background colour), as the session sends it, is built");
        check (! refusalReason (buildKeepalive()) && ! refusalReason (buildIdentityQuery())
                 && ! refusalReason (buildLedLevel (kLedPadBankA, kLedOn))
                 && ! refusalReason (buildPadRgb (1, 255, 165, 0)) && ! refusalReason (buildDraw (2, {})),
               "keepalive, identity, LED, pad RGB and draw frames all pass the frame check");
        {
            bool uploadPasses = true;
            for (const auto& frame : buildObjectUpload (lua, Bytes (3406, 0x2A)))
                uploadPasses = uploadPasses && ! refusalReason (frame);
            check (uploadPasses, "every frame of an object upload passes the frame check");
        }

        // The frame check also refuses what is not a CTRL49 frame at all.
        check (refusalReason (Bytes { 0xF0, 0x47, 0x00, 0x2E, 0x70, 0x00, 0x00, 0xF7 }).has_value(),
               "the Akai updater's F0 47 ... is refused");
        {
            auto truncated = buildKeepalive();
            truncated.pop_back();
            auto mislabelled = buildDraw (2, {});
            mislabelled[9] = static_cast<std::uint8_t> (mislabelled[9] + 1);
            check (refusalReason (truncated).has_value() && refusalReason (mislabelled).has_value()
                     && refusalReason (Bytes {}).has_value(),
                   "a truncated, mislabelled or empty frame is refused");
        }
        check (refusalReason (Bytes { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x06, 0x00, 0x00, 0x00, 0xF7 }).has_value()
                 && refusalReason (Bytes { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x03, 0x02, 0x00, 0x00, 0xF7 }).has_value(),
               "a hand-made 06/00 or 03/02 frame is refused");
        {
            const auto why = refusalReason (0x05, 0x06, {});
            check (why && why->rfind ("05/06: ", 0) == 0, "a refusal names the command first");
        }
    }

    // --- replies ----------------------------------------------------------------------------------
    {   // captured from VIP's startup: draw acknowledged OK
        const Bytes ok { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x02, 0x3D, 0x00, 0x04, 0x0D, 0x02, 0x39, 0x40, 0xF7 };
        const auto ack = parseAck (ok);
        check (ack && ack->command == 0x39 && ack->ok() && ackStatusName (ack->status) == "OK",
               "a captured 02/3D reply parses to its command and OK");
        auto refused = ok;
        refused[12] = 0x3C;
        refused[13] = kAckScriptError;
        const auto bad = parseAck (refused);
        check (bad && ! bad->ok() && ackStatusName (bad->status) == "Lua script error"
                 && displayCommandName (bad->command) == "Lua call",
               "a refusal names what was refused and why");
        check (! parseAck (buildKeepalive()) && ! parseAck (Bytes { 0xB0, 0x28, 0x7F }),
               "anything that is not an acknowledgement is not one");
        check (ackStatusName (0x55) == "status 0x55", "an unseen status is shown, not hidden");
    }

    std::cout << "--------------------\n"
              << (failures == 0 ? "ALL PASS" : std::to_string (failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
