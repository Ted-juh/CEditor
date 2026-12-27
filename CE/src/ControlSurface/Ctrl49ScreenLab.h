// Ctrl49ScreenLab — the host half of the CTRL49 screen lab (tools/ctrl49/screen-lab).
//
// The lab answers two questions the screen's design has left open since the first knob test:
// how far pre-rendered PNGs can take the look beyond flat rectangles, and how much the device
// can draw before it stutters or its watchdog gives up. Two Lua pages ask them — a showcase
// and a stress test — and this file is everything the host sends them: the payloads, and the
// maths the device cannot do (it has no exp, no sqrt, and no need for either).
//
// Pure std, no I/O, header-only: the Windows tool (Ctrl49ScreenLab.cpp) sends these bytes, the
// portable tests check them, and the browser preview renders the pages from the same bytes, so
// what you see in the preview is what the keyboard is sent.

#pragma once

#include "Ctrl49Protocol.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace conspire::ctrl49::lab
{

// --- the showcase ------------------------------------------------------------------------------

inline constexpr int kShowcasePages = 6;   // faders, pads, sequencer, envelope, meters, animation
inline constexpr const char* kShowcasePageNames[kShowcasePages] {
    "FADERS", "PADS", "SEQUENCER", "ENVELOPE", "METERS", "ANIMATION" };
inline constexpr int kAnimationPage = 5;

// The envelope graph's geometry, shared with Hostage_Showcase.lua: 110 columns of 4 px.
inline constexpr int kEnvelopeWidth   = 440;
inline constexpr int kEnvelopeHeight  = 140;
inline constexpr int kEnvelopeColumns = kEnvelopeWidth / 4;
inline constexpr int kEnvelopeTop     = kEnvelopeHeight - 8;   // the peak's height in pixels

inline constexpr int kVuFrames = 48;       // frames in vu_needle.png

/** Everything that moves on the showcase, once a frame:
    [page][frameLo][e1..e8][lastEncoder][playhead][vuLeft][vuRight][padsLit][frameHi].
    Encoders are 0..127, lastEncoder 0..7, playhead 0..15, the VU values are needle frames,
    padsLit has bit N set for pad N+1. The frame counter is 16 bits so an animation's loop
    does not jump when an 8-bit counter would wrap; its high byte is last, so the layout of
    everything before it is what it always was. */
inline Bytes buildShowcaseFrame (int page, int frame, const std::array<int, 8>& encoders,
                                 int lastEncoder, int playhead, int vuLeft, int vuRight,
                                 std::uint8_t padsLit)
{
    Bytes out;
    out.push_back ((std::uint8_t) std::clamp (page, 0, kShowcasePages - 1));
    out.push_back ((std::uint8_t) (frame & 0xFF));
    for (const auto value : encoders)
        out.push_back ((std::uint8_t) std::clamp (value, 0, 127));
    out.push_back ((std::uint8_t) std::clamp (lastEncoder, 0, 7));
    out.push_back ((std::uint8_t) std::clamp (playhead, 0, 15));
    out.push_back ((std::uint8_t) std::clamp (vuLeft, 0, kVuFrames - 1));
    out.push_back ((std::uint8_t) std::clamp (vuRight, 0, kVuFrames - 1));
    out.push_back (padsLit);
    out.push_back ((std::uint8_t) ((frame >> 8) & 0xFF));
    return out;
}

/** The device keeps no time: every animation frame is a redraw the host asks for. The
    animation page's E1 sets how many per second (5-30), so how smooth each rate looks can be
    seen on the unit; every other showcase page redraws at the proven 10. */
inline int animationFps (int e1) { return 5 + std::clamp (e1, 0, 127) * 25 / 127; }

inline int showcaseIntervalMs (int page, int e1)
{
    return page == kAnimationPage ? 1000 / animationFps (e1) : 100;
}

/** An envelope stage time for an encoder value: 1 ms at 0 to 10 s at 127, exponential, the way
    every synth's envelope knob feels. */
inline double envelopeMilliseconds (int value)
{
    return std::pow (10000.0, std::clamp (value, 0, 127) / 127.0);
}

inline std::string envelopeTimeText (int value)
{
    const auto ms = envelopeMilliseconds (value);
    char text[16];
    if (ms < 1000.0)
        std::snprintf (text, sizeof text, "%d ms", (int) std::lround (ms));
    else
        std::snprintf (text, sizeof text, "%.1f s", ms / 1000.0);
    return text;
}

/** The envelope page's picture, computed where exp() exists:
    [110 column heights 0..132][attackCol][decayEndCol][releaseStartCol][sustainHeight]
    then four length-prefixed ASCII readouts (attack, decay, sustain, release).

    Width is proportional to each stage's LOGARITHMIC time, so every knob position moves the
    picture — a linear time axis would squash the first 90% of a knob's travel into a sliver. */
inline Bytes buildEnvelope (int attack, int decay, int sustain, int release)
{
    const auto stageWidth = [] (int value) { return 8.0 + std::clamp (value, 0, 127) * 1.1; };
    auto a = stageWidth (attack), d = stageWidth (decay), r = stageWidth (release);
    const auto room = (double) kEnvelopeWidth - 40.0;           // the sustain keeps 40 px at least
    if (const auto total = a + d + r; total > room)
    {
        a *= room / total; d *= room / total; r *= room / total;
    }
    const auto hold = kEnvelopeWidth - a - d - r;
    const auto level = std::clamp (sustain, 0, 127) / 127.0;

    Bytes out;
    for (int column = 0; column < kEnvelopeColumns; ++column)
    {
        const auto x = column * 4.0;
        double v;
        if (x < a)                  v = 1.0 - std::exp (-4.0 * x / a);
        else if (x < a + d)         v = level + (1.0 - level) * std::exp (-4.0 * (x - a) / d);
        else if (x < a + d + hold)  v = level;
        else                        v = level * std::exp (-4.0 * (x - a - d - hold) / r);
        out.push_back ((std::uint8_t) std::lround (std::clamp (v, 0.0, 1.0) * kEnvelopeTop));
    }
    const auto column = [] (double x) { return (std::uint8_t) std::clamp ((int) std::lround (x / 4.0), 0, kEnvelopeColumns - 1); };
    out.push_back (column (a));
    out.push_back (column (a + d));
    out.push_back (column (a + d + hold));
    out.push_back ((std::uint8_t) std::lround (level * kEnvelopeTop));

    const auto text = [&out] (const std::string& s)
    {
        out.push_back ((std::uint8_t) s.size());
        out.insert (out.end(), s.begin(), s.end());
    };
    text (envelopeTimeText (attack));
    text (envelopeTimeText (decay));
    text (std::to_string ((int) std::lround (level * 100.0)) + " %");
    text (envelopeTimeText (release));
    return out;
}

/** A needle frame for a level 0..1. The scale is a VU's: the needle's travel is not linear in
    amplitude, so the level is mapped through dB (-20 dB at rest, +3 dB at the peg). */
inline int vuFrame (double level)
{
    const auto db = 20.0 * std::log10 (std::max (level, 1.0e-4));
    const auto position = std::clamp ((db + 20.0) / 23.0, 0.0, 1.0);
    return (int) std::lround (position * (kVuFrames - 1));
}

/** Something for the meters to show when the lab has no audio: two channels of pseudo program
    material — a slow swell with a beat on it — deterministic per frame, scaled by gain 0..127. */
inline double demoLevel (int channel, int frame, int gain)
{
    const auto t = frame / 10.0;
    const auto swell = 0.55 + 0.25 * std::sin (t * 0.7 + channel * 0.9);
    const auto beat = (frame % 5 == 0) ? 0.25 : 0.0;
    return std::clamp ((swell + beat) * (std::clamp (gain, 0, 127) / 100.0), 0.0, 1.5);
}

// --- the stress test ---------------------------------------------------------------------------

/** How hard the stress page works, from its encoders. Every quantity is a count per redraw.
    E1 rectangles (x16), E2 sprite blits (x8), E3 text boxes, E4 full-screen image blits (0-7),
    E5 1 MB memory blocks decoded (0-6 on top of the page's two early ones, and never
    un-decoded: the device has no free; see Hostage_Stress.lua for why two), E6 the
    redraw rate (1-30 per second). E7 and E8 are unused. */
struct StressLoad
{
    int rects = 0;
    int images = 0;
    int texts = 0;
    int fullScreens = 0;
    int memoryBlocks = 0;
    int fps = 10;
};

inline constexpr int kStressMemoryBlocks = 6;    // Hostage_Stress.lua: #BLOCKS less its two early ones

inline StressLoad stressLoad (const std::array<int, 8>& e)
{
    StressLoad load;
    load.rects        = std::clamp (e[0], 0, 127) * 16;
    load.images       = std::clamp (e[1], 0, 127) * 8;
    load.texts        = std::clamp (e[2], 0, 127);
    load.fullScreens  = std::clamp (e[3], 0, 127) / 16;
    load.memoryBlocks = std::clamp (e[4], 0, 127) * kStressMemoryBlocks / 127;
    load.fps          = 1 + std::clamp (e[5], 0, 127) * 29 / 127;
    return load;
}

/** [rects/16][images/8][texts][fullScreens][memoryBlocks][fps][frameHi][frameLo] */
inline Bytes buildStressFrame (const StressLoad& load, int frame)
{
    return { (std::uint8_t) (load.rects / 16), (std::uint8_t) (load.images / 8),
             (std::uint8_t) load.texts, (std::uint8_t) load.fullScreens,
             (std::uint8_t) load.memoryBlocks, (std::uint8_t) load.fps,
             (std::uint8_t) ((frame >> 8) & 0xFF), (std::uint8_t) (frame & 0xFF) };
}

/** One line for the console — what to write down when the screen starts to stutter. */
inline std::string describe (const StressLoad& load)
{
    return std::to_string (load.rects) + " rects, " + std::to_string (load.images) + " sprites, "
         + std::to_string (load.texts) + " texts, " + std::to_string (load.fullScreens)
         + " full-screen blits, " + std::to_string (load.memoryBlocks) + " MB extra decoded, "
         + std::to_string (load.fps) + " redraws/s ("
         + std::to_string ((load.rects + load.images + load.texts + load.fullScreens) * load.fps)
         + " draw calls/s)";
}

// --- the script-size probe ----------------------------------------------------------------------
//
// How large a page script the keyboard takes. The protocol carries an object's size in 28 bits,
// so the limit is the keyboard's memory, and only the keyboard can say where it is. The probe is a
// page of real code, not padding: small distinct functions kept in a table, so the keyboard has to
// parse, compile and hold all of it, as it would a page that grew. The page draws its own size,
// the number of functions it holds and what two of them return, so a page that ran is told apart
// from one that only arrived.

/** A Lua page of at least targetBytes (and less than 100 bytes more), saying it is kb KB. */
inline std::string buildSizeProbe (std::size_t targetBytes, int kb)
{
    std::string lua =
        "-- CTRL49 screen lab: the script-size probe, " + std::to_string (kb) + " KB of real code.\n"
        "-- Generated by Ctrl49ScreenLab.h (buildSizeProbe); not edited by hand.\n"
        "F = {}\n"
        "local KB = " + std::to_string (kb) + "\n"
        "local WHITE, GREY, GREEN, BLACK, ORANGE = 0xFFFFFFFF, 0xFFAAB2BF, 0xFF3FBF7F, 0xFF07090D, 0xFFFF9408\n"
        "local TITLE, SIZE, STATE, DIAG\n"
        "local ready = false\n"
        "local function box (size, colour)\n"
        "    local t = text_data.new()\n"
        "    text_data.set(t, { text = \"\", color = colour, font = 10, font_size = size, just_ver = 1,\n"
        "                       just_hor = 1, bk_color = 0x00000000, border_width_top = 0,\n"
        "                       border_width_bottom = 0, border_width_left = 0, border_width_right = 0 })\n"
        "    return t\n"
        "end\n"
        "local function guarded (f, ...)\n"
        "    if type(f) ~= \"function\" or type(pcall) ~= \"function\" then return nil end\n"
        "    local ok, v = pcall(f, ...)\n"
        "    if ok then return v end\n"
        "    return nil\n"
        "end\n"
        "function init (args)\n"
        "    if ready then return end\n"
        "    TITLE = box(15, GREY); SIZE = box(48, WHITE); STATE = box(15, GREEN); DIAG = box(11, GREY)\n"
        "    ready = true\n"
        "end\n"
        "function set_mode (args) end\n"
        "function draw (args)\n"
        "    if not ready then init(\"\") end\n"
        "    draw_rect(0, 0, 480, 272, BLACK)\n"
        "    draw_rect(0, 0, 480, 3, ORANGE)\n"
        "    text_data.set(TITLE, { text = \"SCRIPT SIZE TEST\" })\n"
        "    draw_text(TITLE, 0, 30, 480, 24)\n"
        "    text_data.set(SIZE, { text = KB .. \" KB\" })\n"
        "    draw_text(SIZE, 0, 76, 480, 64)\n"
        "    local n = #F\n"
        "    text_data.set(STATE, { text = \"RUNNING  -  \" .. n .. \" FUNCTIONS  -  CHECK \" .. (F[1](1) + F[n](1)) })\n"
        "    draw_text(STATE, 0, 160, 480, 24)\n"
        "    local heap, dev = guarded(collectgarbage, \"count\"), guarded(mem_usage, 0)\n"
        "    text_data.set(DIAG, { text = \"LUA \" .. (type(heap) == \"number\" and tostring(heap - heap % 1) or \"?\")\n"
        "                               .. \" KB  -  DEV \" .. (type(dev) == \"number\" and tostring(dev) or \"?\") })\n"
        "    draw_text(DIAG, 0, 220, 480, 20)\n"
        "end\n";
    for (int i = 1; lua.size() < targetBytes; ++i)
    {
        const auto n = std::to_string (i);
        lua += "F[" + n + "]=function(a) local t={a,a+1,\"s" + n + "\"} return t[1]+t[2]+#t[3] end\n";
    }
    return lua;
}

/** Which sizes to try, in KB: doubling from 64 until one fails (or 2048 passes), then three halvings
    of the gap between the largest that ran and the smallest that did not, to 8 KB at the finest. */
struct SizeSweep
{
    static constexpr int kStartKb = 64;
    static constexpr int kMaxKb = 2048;
    static constexpr int kRefinements = 3;

    int lastOk = 0;          // the largest size that loaded and ran
    int firstFail = 0;       // the smallest that did not; 0 while none has failed
    int refinements = 0;

    /** The next size to try, or 0 when the sweep has its answer. */
    int next() const
    {
        if (firstFail == 0)
            return lastOk == 0 ? kStartKb : (lastOk * 2 <= kMaxKb ? lastOk * 2 : 0);
        if (refinements >= kRefinements)
            return 0;
        int mid = (lastOk + firstFail) / 2;
        mid -= mid % 8;
        if (mid <= lastOk)
            mid = lastOk + 8;
        return mid < firstFail ? mid : 0;
    }

    void record (int kb, bool ok)
    {
        if (firstFail != 0)
            ++refinements;
        (ok ? lastOk : firstFail) = kb;
    }

    std::string answer() const
    {
        if (firstFail == 0)
            return "Every size up to " + std::to_string (lastOk) + " KB loaded and ran.";
        return "Largest script that loaded and ran: " + std::to_string (lastOk) + " KB. Smallest that did not: "
             + std::to_string (firstFail) + " KB.";
    }
};

} // namespace conspire::ctrl49::lab
