// Reducer and session-sequence tests for the CTRL49 control surface. The reducer cases
// are the C# self-test (Ctrl49UnifiedStateV1.RunSelfTest) ported one-for-one, so the C++
// port is verified to behave identically to the reducer proven live in the PowerShell
// unified demonstrator. The session case checks the startup frame sequence shape.

#include "ControlSurface/Ctrl49Reducer.h"
#include "ControlSurface/Ctrl49Session.h"

#include <algorithm>
#include <iostream>
#include <string>

namespace
{
using conspire::ctrl49::Bytes;
using conspire::ctrl49::Ctrl49Reducer;
using conspire::ctrl49::buildKeepalive;

int failures = 0;

void check (bool cond, const std::string& label)
{
    std::cout << (cond ? "  PASS  " : "  FAIL  ") << label << std::endl;
    if (! cond) ++failures;
}

// Feeds one 3-byte CC message; returns whether the reducer acted.
bool feed (Ctrl49Reducer& r, std::uint8_t status, std::uint8_t d1, std::uint8_t d2)
{
    const std::uint8_t msg[3] { status, d1, d2 };
    return r.process (msg, 3).has_value();
}
} // namespace

int main()
{
    using namespace conspire::ctrl49;

    std::cout << "Ctrl49 reducer test\n-------------------\n";

    {   // --- ported C# self-test ------------------------------------------------------------------
        Ctrl49Reducer r;

        const std::uint8_t enc1up[3] { 0xB0, 0x0B, 0x01 };
        auto action = r.process (enc1up, 3);
        check (action.has_value() && action->render && r.activeSlot() == 0
                   && r.displayArguments()[6] == 65,
               "Encoder 1 increments page-1 slot 1 to 65");

        feed (r, 0xB0, 0x0B, 0x7F);
        check (r.displayArguments()[6] == 64, "Relative encoder decrement interpreted as -1");

        const std::uint8_t switch2[3] { 0xB0, 0x14, 0x7F };
        const auto pressed = r.process (switch2, 3);
        check (r.activeSlot() == 1 && r.displayArguments()[15] == 1,
               "Switch 2 selects and toggles slot 2 on");
        check (pressed.has_value() && pressed->switchChanged && pressed->switchSlot == 1 && pressed->switchDown,
               "and reports the press, for timing");

        feed (r, 0xB0, 0x28, 0x7F);
        check (r.page() == 1, "Page Right selects page 2");
        feed (r, 0xB0, 0x23, 0x7F);
        check (r.page() == 0, "Main mode button selects page 1");

        feed (r, 0xB0, 0x3A, 0x7F);           // Shift down
        auto bank = [&] { const std::uint8_t m[3] { 0xB0, 0x2B, 0x7F };
                          return r.process (m, 3); }();
        check (bank.has_value() && bank->bankChanged && r.padBank() == 1,
               "Shift + Pad Bank B selects Bank B");

        // Shift + Page Left / Right steps the setlist and leaves the page where it is.
        const auto pageBefore = r.page();
        auto nextSong = [&] { const std::uint8_t m[3] { 0xB0, 0x28, 0x7F }; return r.process (m, 3); }();
        check (nextSong.has_value() && nextSong->setlistStep == 1 && ! nextSong->pageChanged
                 && r.page() == pageBefore,
               "Shift + Page Right is the next song, not the next page");
        auto previousSong = [&] { const std::uint8_t m[3] { 0xB0, 0x27, 0x7F }; return r.process (m, 3); }();
        check (previousSong.has_value() && previousSong->setlistStep == -1 && r.page() == pageBefore,
               "and Shift + Page Left the previous song");

        const std::uint8_t padStrike[3] { 0xB0, 0x01, 0x63 };
        auto pad = r.process (padStrike, 3);
        check (pad.has_value() && pad->padChanged && pad->velocity == 99,
               "Pad strike produces a pad-feedback action (velocity 99)");
        // Shift is still down from the bank choice above: the strike says so (LIVE reads it as
        // "the lane ends here"), and one after Shift is let go does not.
        check (pad->shiftHeld, "a pad struck with Shift held says Shift was held");
        feed (r, 0xB0, 0x3A, 0x00);           // Shift up
        pad = r.process (padStrike, 3);
        check (pad.has_value() && pad->padChanged && ! pad->shiftHeld, "and one struck without it does not");

        feed (r, 0xB0, 0x39, 0x7F);           // Time Division down
        const std::uint8_t switch3[3] { 0xB0, 0x15, 0x7F };  // Switch 3 -> division 3
        const auto division = r.process (switch3, 3);
        check (r.division() == 3, "Time Division + Switch 3 retained as division 3");
        check (division.has_value() && ! division->switchChanged,
               "and is a division choice, not a switch press anybody should time");

        check (r.displayArguments().size() == 22, "Display-state payload is exactly 22 bytes");
    }

    {   // --- messages that must change nothing -----------------------------------------------------
        Ctrl49Reducer r;
        const std::uint8_t poly[3] { 0xA0, 0x01, 0x40 };
        check (! r.process (poly, 3).has_value(), "Poly pressure produces no action");
        const std::uint8_t shortMsg[2] { 0xB0, 0x0B };
        check (! r.process (shortMsg, 2).has_value(), "Sub-3-byte message produces no action");
        check (! r.process (nullptr, 0).has_value(), "Null message produces no action");
        // The release changes no state and asks for no redraw — it is only reported, so a host
        // can tell a long press from a short one.
        const std::uint8_t switchUp[3] { 0xB0, 0x13, 0x00 };
        const auto released = r.process (switchUp, 3);
        check (released.has_value() && ! released->render && released->switchChanged
                   && released->switchSlot == 0 && ! released->switchDown
                   && r.displayArguments()[14] == 0,
               "Switch release is reported, changes nothing and redraws nothing");
    }

    {   // --- per-page value isolation --------------------------------------------------------------
        Ctrl49Reducer r;
        feed (r, 0xB0, 0x0B, 0x01);           // page 1 slot 1 -> 65
        feed (r, 0xB0, 0x28, 0x7F);           // Page Right to page 2
        check (r.displayArguments()[6] == 64, "Page 2 slot 1 still default 64 (pages isolated)");
        feed (r, 0xB0, 0x27, 0x7F);           // Page Left back to page 1
        check (r.displayArguments()[6] == 65, "Page 1 slot 1 retained 65 across page switch");
    }

    {   // --- scene/setlist page recall --------------------------------------------------------------
        Ctrl49Reducer r;
        r.setPageCount (3);
        feed (r, 0xB0, 0x0B, 0x01);           // page 1 slot 1 -> 65
        check (r.setPage (2) && r.page() == 2 && r.activeSlot() == 0,
               "Programmatic recall selects the requested controller page");
        check (! r.setPage (2), "Recalling the visible page does not request a redraw");
        check (r.setPage (99) == false && r.page() == 2,
               "Programmatic recall clamps at the host's real page count");
        feed (r, 0xB0, 0x27, 0x7F);           // Page Left from recalled page
        check (r.page() == 1,
               "Physical Page Left continues from the recalled page instead of stale state");
        r.setPage (-10);
        check (r.page() == 0 && r.displayArguments()[6] == 65,
               "Recall clamps at page one and preserves each page's values");
    }

    {   // --- more pages than the four mode buttons -------------------------------------------------
        Ctrl49Reducer r;
        r.setPageCount (12);
        check (r.pageCount() == 12, "A host with twelve pages gets twelve, not the four mode buttons' worth");
        for (int i = 0; i < 9; ++i)
            feed (r, 0xB0, 0x28, 0x7F);       // Page Right x9 -> page 10
        check (r.page() == 9, "Page Right walks past the fourth page");
        feed (r, 0xB0, 0x0B, 0x01);           // page 10 slot 1 -> 65
        check (r.displayArguments()[0] == 9 && r.displayArguments()[6] == 65,
               "A page beyond the fourth keeps its own values");
        for (int i = 0; i < 3; ++i)
            feed (r, 0xB0, 0x28, 0x7F);       // pages 11, 12, then wrap to page 1
        check (r.page() == 0 && r.displayArguments()[6] == 64, "Page Right wraps at the real count");
        r.setPageCount (3);
        r.setPageCount (12);
        r.setPage (9);
        check (r.displayArguments()[6] == 65, "Shrinking the count and growing it back keeps a page's values");
    }

    std::cout << "\nCtrl49 session sequence test\n----------------------------\n";

    {   // --- startup sequence shape ----------------------------------------------------------------
        // A 3,405-byte source uploads as 3,406 bytes (the session appends the NUL) in
        // 9 object frames. The startup sequence interleaves setup around them; verify the
        // object frames and key milestones land.
        Bytes rawLua (3405, static_cast<std::uint8_t> ('-'));
        const auto seq = Ctrl49Session::buildStartupSequence (rawLua);

        // The terminator is the session's job now — the hardware found the one caller that
        // trusted the old comment: an unterminated page reads on into device RAM and dies
        // as "Lua Main Body Error". Identical sequences with and without a caller NUL is
        // the proof nobody can get this wrong from either side any more.
        Bytes preTerminated = rawLua;
        preTerminated.push_back (0x00);
        {
            const auto again = Ctrl49Session::buildStartupSequence (preTerminated);
            bool identical = again.size() == seq.size();
            for (std::size_t i = 0; identical && i < seq.size(); ++i)
                identical = again[i].frame == seq[i].frame;
            check (identical, "caller-terminated and plain source upload identically");
        }

        auto isFrame = [] (const Bytes& f, std::uint8_t type, std::uint8_t cmd)
        { return f.size() >= 8 && f[6] == type && f[7] == cmd; };

        int beginCount = 0, chunkCount = 0, endCount = 0, bindCount = 0;
        for (const auto& step : seq)
        {
            if (isFrame (step.frame, 0x05, 0x00)) ++beginCount;
            if (isFrame (step.frame, 0x05, 0x01)) ++chunkCount;
            if (isFrame (step.frame, 0x05, 0x0B)) ++endCount;
            if (isFrame (step.frame, 0x02, 0x3A)) ++bindCount;
        }
        check (beginCount == 1 && endCount == 1 && chunkCount == 7,
               "Startup uploads the Lua object as 1 begin + 7 chunks + 1 end");
        check (bindCount == 1, "Startup binds the Lua object exactly once");

        check (isFrame (seq.front().frame, 0x03, 0x08), "Startup opens with an identity query");
        const auto& last = seq.back().frame;
        check (isFrame (last, 0x02, 0x3B), "Startup ends with a draw call");

        // The begin frame must precede every chunk, which must precede the end.
        int firstChunk = -1, begin = -1, end = -1;
        for (int i = 0; i < static_cast<int> (seq.size()); ++i)
        {
            if (begin < 0 && isFrame (seq[i].frame, 0x05, 0x00)) begin = i;
            if (firstChunk < 0 && isFrame (seq[i].frame, 0x05, 0x01)) firstChunk = i;
            if (isFrame (seq[i].frame, 0x05, 0x0B)) end = i;
        }
        check (begin < firstChunk && firstChunk < end, "Object frames are ordered begin < chunk < end");
    }

    {   // --- PNG asset upload lands before the bind ------------------------------------------------
        // Two object keys must appear: the Lua (type 0x0010, id 0x0101) and the PNG asset
        // (type 0x000E). Object-begin frames carry the 4-byte key at payload offset 0.
        Bytes rawLua (600, static_cast<std::uint8_t> ('-'));
        Bytes png (200, static_cast<std::uint8_t> (0x7E));
        const std::vector<Ctrl49Session::PngAsset> assets { { 0x0200, png } };
        const auto seq = Ctrl49Session::buildStartupSequence (rawLua, assets);

        auto isFrame = [] (const Bytes& f, std::uint8_t type, std::uint8_t cmd)
        { return f.size() >= 8 && f[6] == type && f[7] == cmd; };

        int lastBeginBeforeBind = -1, bindIndex = -1;
        bool sawPngObject = false;
        for (int i = 0; i < static_cast<int> (seq.size()); ++i)
        {
            const Bytes& f = seq[i].frame;
            if (isFrame (f, 0x05, 0x00))
            {
                lastBeginBeforeBind = bindIndex < 0 ? i : lastBeginBeforeBind;
                // object key at payload start (offset 10): type high/low then id high/low
                if (f.size() >= 12 && f[10] == 0x00 && f[11] == 0x0E)  // PNG type 0x000E
                    sawPngObject = true;
            }
            if (isFrame (f, 0x02, 0x3A)) bindIndex = i;
        }
        check (sawPngObject, "PNG asset uploaded as an object of type 0x000E");
        check (lastBeginBeforeBind >= 0 && bindIndex > lastBeginBeforeBind,
               "All object uploads (Lua + PNG) precede the bind");
    }

    {   // --- keepalives during a long upload: opt-in, and nothing else moves ---------------------
        Bytes rawLua (600, static_cast<std::uint8_t> ('-'));
        Bytes png (512 * 10, static_cast<std::uint8_t> (0x7E));   // ~11 chunk frames
        const std::vector<Ctrl49Session::PngAsset> assets { { 0x0200, png } };
        const auto keepalive = buildKeepalive();
        const auto countKeepalives = [&keepalive] (const std::vector<Ctrl49Session::TimedFrame>& seq)
        {
            int n = 0;
            for (const auto& step : seq) n += step.frame == keepalive ? 1 : 0;
            return n;
        };

        const auto proven = Ctrl49Session::buildStartupSequence (rawLua, assets);
        const auto interleaved = Ctrl49Session::buildStartupSequence (rawLua, assets, 4);
        const auto same = [] (const std::vector<Ctrl49Session::TimedFrame>& a,
                              const std::vector<Ctrl49Session::TimedFrame>& b)
        {
            if (a.size() != b.size()) return false;
            for (std::size_t i = 0; i < a.size(); ++i)
                if (a[i].frame != b[i].frame || a[i].pauseMs != b[i].pauseMs) return false;
            return true;
        };
        check (same (proven, Ctrl49Session::buildStartupSequence (rawLua, assets, 0)),
               "without the option the startup sequence is the proven one, unchanged");
        const auto extra = countKeepalives (interleaved) - countKeepalives (proven);
        check (extra >= 2, "with it, keepalives are interleaved into the PNG upload");
        check (interleaved.size() == proven.size() + (std::size_t) extra,
               "and nothing is added but keepalives");
        std::vector<Bytes> provenFrames, interleavedFrames;
        for (const auto& step : proven) provenFrames.push_back (step.frame);
        for (const auto& step : interleaved) if (step.frame != keepalive) interleavedFrames.push_back (step.frame);
        std::vector<Bytes> provenWithout;
        for (const auto& f : provenFrames) if (f != keepalive) provenWithout.push_back (f);
        check (interleavedFrames == provenWithout, "every upload frame is still there, in order");
    }

    {   // --- the loading page is redrawn, and the watchdog fed, through the dwell -----------------
        struct Recorder final : IControllerOutput
        {
            std::vector<Bytes> frames;
            void sendSysEx (const Bytes& frame) override { frames.push_back (frame); }
        } out;

        Ctrl49SessionOptions options;
        options.loadingMilliseconds = 2500;
        int slept = 0;
        options.sleep = [&slept] (int ms) { slept += ms; };
        Ctrl49Session session (out, Bytes (100, static_cast<std::uint8_t> ('-')), options);

        const auto startup = Ctrl49Session::buildStartupSequence (Bytes (100, static_cast<std::uint8_t> ('-')));
        session.start();
        session.stop();

        const auto keepalive = buildKeepalive();
        const auto splashDraw = buildDraw (0x02, {});
        int keepalives = 0, splashDraws = 0;
        const auto dwellEnd = std::min (out.frames.size(), startup.size() + 12);
        for (std::size_t i = startup.size(); i < dwellEnd; ++i)
        {
            keepalives  += out.frames[i] == keepalive ? 1 : 0;
            splashDraws += out.frames[i] == splashDraw ? 1 : 0;
        }
        check (splashDraws == 6 && keepalives >= 6,
               "a 2.5 s loading page is redrawn six times with keepalives, never 900 ms without one");

        bool introSent = false;
        for (const auto& frame : out.frames)
            introSent = introSent || frame == Ctrl49Session::buildIntroFrame (0) || frame == Ctrl49Session::buildIntroFrame (1);
        check (! introSent, "a page that does not play in is never sent set_intro");
    }

    {   // --- the loading page plays in: a frame number and a redraw every 50 ms -----------------
        struct Recorder final : IControllerOutput
        {
            std::vector<Bytes> frames;
            void sendSysEx (const Bytes& frame) override { frames.push_back (frame); }
        } out;

        Ctrl49SessionOptions options;
        options.loadingMilliseconds = 2500;
        options.playIntro = true;
        options.sleep = [] (int) {};
        const Bytes page (100, static_cast<std::uint8_t> ('-'));
        Ctrl49Session session (out, page, options);
        session.start();
        session.stop();

        const auto startup = Ctrl49Session::buildStartupSequence (page);
        const auto init = buildLuaCall (Ctrl49Session::kTarget, "init", {});
        const auto draw = buildDraw (Ctrl49Session::kTarget, {});
        const auto initAt = std::find (out.frames.begin(), out.frames.end(), init) - out.frames.begin();
        check (initAt + 2 < (long) out.frames.size()
                   && out.frames[(size_t) initAt + 1] == Ctrl49Session::buildIntroFrame (0)
                   && out.frames[(size_t) initAt + 2] == draw,
               "the first draw after init is told frame 0, so the finished logo never flashes up first");
        check (out.frames.size() > startup.size()
                   && std::equal (startup.begin(), startup.end() - 1, out.frames.begin(),
                                  [] (const auto& step, const Bytes& sent) { return step.frame == sent; }),
               "everything before it is the proven startup, unchanged");

        // Through the dwell: frames 1..49 in order, each followed by its draw, a keepalive every
        // eighth frame (400 ms), and no frame for 2500 ms itself, where set_mode(1) takes over.
        int expected = 1, inOrder = 0, framesSinceKeepalive = 0, longestWithoutKeepalive = 0;
        bool eachDrawn = true;
        const auto keepalive = buildKeepalive();
        for (std::size_t i = (size_t) initAt + 3; i < out.frames.size(); ++i)
        {
            if (out.frames[i] == keepalive) { framesSinceKeepalive = 0; continue; }
            if (out.frames[i] != Ctrl49Session::buildIntroFrame (expected)) continue;
            ++inOrder;
            ++expected;
            longestWithoutKeepalive = std::max (longestWithoutKeepalive, ++framesSinceKeepalive);
            eachDrawn = eachDrawn && i + 1 < out.frames.size() && out.frames[i + 1] == draw;
        }
        check (inOrder == 49, "a 2.5 s dwell plays 49 frames, numbered in order (got " + std::to_string (inOrder) + ")");
        check (eachDrawn, "each frame is drawn as it is told");
        check (longestWithoutKeepalive <= 8, "a keepalive at least every 400 ms of frames, never 900 ms without one");
        check (Ctrl49Session::buildIntroFrame (300) == buildLuaCall (Ctrl49Session::kTarget, "set_intro", { 0x01, 0x2C }),
               "the frame goes high byte first");
    }

    {   // --- a PNG uploaded while the page runs ------------------------------------------------
        struct Recorder final : IControllerOutput
        {
            std::vector<Bytes> frames;
            void sendSysEx (const Bytes& frame) override { frames.push_back (frame); }
        } out;
        Ctrl49SessionOptions options;
        options.loadingMilliseconds = 0;
        int slept = 0;
        options.sleep = [&slept] (int ms) { slept += ms; };
        Ctrl49Session session (out, Bytes (100, static_cast<std::uint8_t> ('-')), options);
        Bytes png (512 * 3 + 7, static_cast<std::uint8_t> (0x5A));
        bool refused = false;
        try { session.uploadPng (0x0300, png); } catch (const std::logic_error&) { refused = true; }
        check (refused, "an upload before the session is ready is refused, not sent");

        session.start();
        const auto before = out.frames.size();
        slept = 0;
        const auto sent = session.uploadPng (0x0300, png);
        const std::vector<Bytes> live (out.frames.begin() + (long) before, out.frames.end());
        session.stop();

        const std::vector<Ctrl49Session::PngAsset> assets { { 0x0300, png } };
        const auto startup = Ctrl49Session::buildStartupSequence (Bytes (100, static_cast<std::uint8_t> ('-')), assets);
        const auto expected = Ctrl49Session::buildPngUpload (0x0300, png);
        int inStartup = 0;
        for (const auto& step : startup)
            for (const auto& frame : expected)
                inStartup += step.frame == frame ? 1 : 0;
        check (sent == expected.size() && expected.size() == 6,
               "1543 bytes and a NUL go as a begin, four chunks of at most 512 and an end");
        check (inStartup == (int) expected.size(), "the same frames an asset gets in the startup sequence");
        check (std::vector<Bytes> (live.begin(), live.begin() + (long) std::min (live.size(), expected.size())) == expected,
               "sent in order, nothing between them on one thread");
        check (slept == 2 * (int) expected.size(), "at the startup sequence's pace, 2 ms a frame");
    }

    {   // --- nothing a session sends is on the refuse list -------------------------------------
        // The refuse list (Ctrl49Protocol.h) is checked twice, when a frame is built and when the
        // session sends it. A whole session, start to stop with every kind of live traffic, must
        // pass both: if it did not, the list would be refusing what CONspire needs.
        struct Recorder final : IControllerOutput
        {
            std::vector<Bytes> frames;
            void sendSysEx (const Bytes& frame) override { frames.push_back (frame); }
        } out;
        Ctrl49SessionOptions options;
        options.loadingMilliseconds = 900;
        options.sleep = [] (int) {};
        const std::vector<Ctrl49Session::PngAsset> assets { { 0x0200, Bytes (700, 0x11) } };
        Ctrl49Session session (out, Bytes (100, static_cast<std::uint8_t> ('-')), assets, options);

        bool threw = false;
        try
        {
            session.start();
            session.callLua ("set_labels", { 0x01, 0x02 }, true);
            session.uploadPng (0x0301, Bytes (600, 0x22));
            session.setPadRgb (3, 10, 20, 30);
            session.setAllPadsRgb (255, 165, 0);
            session.setActivePadBank (2);
        }
        catch (const std::exception&) { threw = true; }
        session.stop();

        bool allPass = ! out.frames.empty();
        for (const auto& frame : out.frames)
            allPass = allPass && ! refusalReason (frame);
        check (! threw && allPass, "a whole session, start to stop, sends nothing the refuse list refuses");

        // The start-up's two setting frames, now built, are still the replay's bytes.
        const Bytes vipMode { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x04, 0x01, 0x00, 0x05,
                              0x0E, 0x40, 0x00, 0x00, 0x02, 0xF7 };
        const Bytes readTen { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x04, 0x02, 0x00, 0x01, 0x0A, 0xF7 };
        const auto startup = Ctrl49Session::buildStartupSequence (Bytes (100, static_cast<std::uint8_t> ('-')));
        int vipModes = 0, readTens = 0;
        for (const auto& step : startup)
        {
            vipModes += step.frame == vipMode ? 1 : 0;
            readTens += step.frame == readTen ? 1 : 0;
        }
        check (vipModes == 1 && readTens == 1,
               "the start-up still sends setting 14 = 2 and reads setting 10, byte for byte");
    }

    {   // --- a theme's images take longer to decode than the VIP timeout: it is off meanwhile -----
        struct Recorder final : IControllerOutput
        {
            std::vector<Bytes> frames;
            void sendSysEx (const Bytes& frame) override { frames.push_back (frame); }
        } out;

        Ctrl49SessionOptions options;
        options.sleep = [] (int) {};
        Ctrl49Session session (out, Bytes (100, static_cast<std::uint8_t> ('-')), options);
        session.start();
        session.callLua ("set_skin", { 0x03 }, true);
        session.callLua ("set_labels", { 0x01 }, true);
        session.stop();

        const auto off = buildSetSetting (setting::kDisableVipTimeout, 1);
        const auto on  = buildSetSetting (setting::kDisableVipTimeout, 0);
        const auto skin = std::find (out.frames.begin(), out.frames.end(), buildLuaCall (0x02, "set_skin", { 0x03 }));
        const bool found = skin != out.frames.end() && skin != out.frames.begin() && skin + 1 != out.frames.end();
        check (found && *(skin - 1) == off && *(skin + 1) == on,
               "the VIP timeout is off for exactly the set_skin call");
        check (std::count (out.frames.begin(), out.frames.end(), off) == 1
                   && std::count (out.frames.begin(), out.frames.end(), on) == 1,
               "no other call touches the VIP timeout");
    }

    {   // --- a keyboard that missed the request for VIP mode is asked again, once per report ------
        struct Recorder final : IControllerOutput
        {
            std::vector<Bytes> frames;
            void sendSysEx (const Bytes& frame) override { frames.push_back (frame); }
        } out;

        const auto request = buildSetSetting (setting::kRequestedMode, 2);
        const auto countRequests = [&] { return std::count (out.frames.begin(), out.frames.end(), request); };
        Ctrl49SessionOptions options;
        options.sleep = [] (int) {};
        options.vipModeMissing = [&out] { return out.frames.size() == 30; };
        Ctrl49Session session (out, Bytes (20000, static_cast<std::uint8_t> ('-')), options);
        session.start();
        session.stop();
        check (countRequests() == 2 && out.frames.size() > 31 && out.frames[30] == request,
               "a missed VIP mode is asked for again right away, during the upload");

        const Bytes own { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x03, 0x01, 0x00, 0x01, 0x01, 0xF7 };
        Bytes vip = own; vip[10] = 0x02;
        check (parseKeepaliveMode (own) == 1 && parseKeepaliveMode (vip) == kVipMode
                   && ! parseKeepaliveMode (buildKeepalive()),
               "the keyboard's mode is read from the answer to a keepalive");
    }

    std::cout << "-------------------\n"
              << (failures == 0 ? "ALL PASS" : std::to_string (failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
