#include "Ctrl49Session.h"

#include <algorithm>
#include <chrono>

namespace conspire::ctrl49
{

namespace
{
    constexpr int kKeepaliveTickMs = 10;

    void defaultSleep (int milliseconds)
    {
        std::this_thread::sleep_for (std::chrono::milliseconds (milliseconds));
    }

    Bytes padOrangeFrame (std::uint8_t pad)
    {
        return buildPadRgb (pad, 255, 165, 0);  // captured VIP profile
    }
} // namespace

std::vector<Ctrl49Session::TimedFrame>
Ctrl49Session::buildStartupSequence (const Bytes& rawLua, const std::vector<PngAsset>& assets,
                                     int keepaliveEveryUploadFrames)
{
    const ObjectKey key { kObjectTypeLua, kLuaObjectId };

    // The Lua object needs the same NUL terminator the PNGs get — the device reads the
    // source as a C string, and an unterminated upload runs on into whatever RAM follows,
    // which surfaces on the hardware as "Lua Main Body Error" over garbage tokens. Owned
    // HERE, idempotently, because the one caller that appended it itself (the bridge exe)
    // worked and every caller that trusted the parameter comment did not.
    Bytes terminated = rawLua;
    if (terminated.empty() || terminated.back() != 0x00)
        terminated.push_back (0x00);
    const std::vector<Bytes> objectFrames = buildObjectUpload (key, terminated);

    // PNG assets: raw file bytes + one NUL terminator, per the object convention.
    std::vector<std::vector<Bytes>> assetFrames;
    assetFrames.reserve (assets.size());
    std::size_t assetFrameCount = 0;
    for (const auto& asset : assets)
    {
        Bytes raw = asset.png;
        raw.push_back (0x00);
        assetFrames.push_back (buildObjectUpload (ObjectKey { kObjectTypePng, asset.id }, raw));
        assetFrameCount += assetFrames.back().size();
    }

    std::vector<TimedFrame> sequence;
    sequence.reserve (objectFrames.size() + assetFrameCount + 24);

    sequence.push_back ({ buildIdentityQuery(), 2 });
    sequence.push_back ({ buildKeepalive(), 2 });

    // Request VIP mode (setting 14 = 2), VIP's own first setting write; the bytes are the replay's.
    sequence.push_back ({ buildSetSetting (setting::kRequestedMode, 2), 2 });

    sequence.push_back ({ buildSceneBegin (0x20), 2 });
    sequence.push_back ({ buildCreateTarget (kTarget), 2 });

    // The replay begins the splash object at this point.
    sequence.push_back ({ objectFrames.front(), 2 });

    sequence.push_back ({ buildSetLayerPosition (0x20, kTarget, 0, 0), 2 });
    sequence.push_back ({ buildFrame (0x01, 0x00, { 0x01, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }), 2 });
    sequence.push_back ({ buildSceneActivate (0x20), 2 });

    // Proven controller/LED setup: bank A selected, pads to the captured orange profile.
    sequence.push_back ({ buildLedLevel (kLedPadBankA, kLedOn), 1 });
    sequence.push_back ({ buildLedLevel (kLedPadBankB, kLedOff), 1 });
    sequence.push_back ({ buildLedLevel (kLedPadBankC, kLedOff), 1 });
    sequence.push_back ({ buildLedLevel (kLedPadBankD, kLedOff), 1 });
    for (std::uint8_t pad = 1; pad <= 8; ++pad)
        sequence.push_back ({ padOrangeFrame (pad), 1 });
    sequence.push_back ({ buildReadSetting (setting::kTimeDivState), 2 });  // as VIP reads it

    sequence.push_back ({ buildIdentityQuery(), 2 });

    for (std::size_t index = 1; index < objectFrames.size(); ++index)
    {
        sequence.push_back ({ objectFrames[index], 2 });
       #if defined (__linux__)
        // ALSA paces the Lua upload too; keep the device watchdog fed throughout it.
        if (keepaliveEveryUploadFrames > 0 && index % static_cast<size_t> (keepaliveEveryUploadFrames) == 0)
            sequence.push_back ({ buildKeepalive(), 2 });
       #endif
    }

    // Upload PNG assets before bind/init so the page's decode_image calls succeed.
    int sinceKeepalive = 0;
    for (const auto& frames : assetFrames)
        for (const auto& frame : frames)
        {
            sequence.push_back ({ frame, 2 });
            if (keepaliveEveryUploadFrames > 0 && ++sinceKeepalive >= keepaliveEveryUploadFrames)
            {
                sequence.push_back ({ buildKeepalive(), 2 });
                sinceKeepalive = 0;
            }
        }

    sequence.push_back ({ buildBindLua (kTarget, kLuaObjectId), 8 });
    sequence.push_back ({ buildLuaCall (kTarget, "init", {}), 3 });
    sequence.push_back ({ buildDraw (kTarget, {}), 3 });

    return sequence;
}

Ctrl49Session::Ctrl49Session (IControllerOutput& output, Bytes rawLua, Ctrl49SessionOptions options)
    : Ctrl49Session (output, std::move (rawLua), {}, std::move (options))
{
}

Ctrl49Session::Ctrl49Session (IControllerOutput& output, Bytes rawLua,
                              std::vector<PngAsset> assets, Ctrl49SessionOptions options)
    : output_ (output), rawLua_ (std::move (rawLua)),
      assets_ (std::move (assets)), options_ (std::move (options))
{
    if (! options_.sleep)
        options_.sleep = defaultSleep;
    if (! options_.log)
        options_.log = [] (const std::string&) {};
}

Ctrl49Session::~Ctrl49Session()
{
    stop();
}

std::string Ctrl49Session::failure() const
{
    std::lock_guard<std::mutex> lock (failureMutex_);
    return failure_;
}

void Ctrl49Session::sendLocked (const Bytes& frame)
{
    // The last guard before the cable. buildFrame already refuses to build these, so this only
    // trips on a frame put together some other way, or on bytes that are no CTRL49 frame at all.
    if (const auto why = refusalReason (frame))
        throw std::invalid_argument ("refused to send " + *why);
    output_.sendSysEx (frame);
}

// The start-up asks for VIP mode once, among its first frames. A keyboard still being set up by
// the host when they arrive answers everything and stays on its own screen: seen on macOS, where
// the frames wait in the driver and then go out in one burst.
void Ctrl49Session::requestVipModeAgainLocked()
{
    if (options_.vipModeMissing && options_.vipModeMissing())
        sendLocked (buildSetSetting (setting::kRequestedMode, 2));
}

void Ctrl49Session::start()
{
    if (ready_.load() || keepaliveThread_.joinable())
        throw std::logic_error ("CTRL49 session already started");

    stopRequested_.store (false);

    options_.log ("Starting CTRL49 display session: uploading one original Lua page.");
    {
        auto sequence = buildStartupSequence (rawLua_, assets_, options_.keepaliveEveryUploadFrames);
        // The sequence ends init, draw. A page that plays in draws its finished splash until it
        // is told a frame, so the first draw is told frame 0; otherwise the keyboard could show
        // the whole logo for a moment before the fade began.
        if (options_.playIntro)
            sequence.insert (sequence.end() - 1, { buildIntroFrame (0), 2 });

        std::lock_guard<std::mutex> lock (midiMutex_);
        for (const auto& step : sequence)
        {
            sendLocked (step.frame);
            if (step.pauseMs > 0)
                options_.sleep (step.pauseMs);
            requestVipModeAgainLocked();
        }
    }

    // The loading page. One draw straight after init was not enough: on the keyboard the HoSTage
    // splash never appeared (black until the landing page), while every later redraw — the same
    // frame — lands. The first draw follows init by 3 ms, and init decodes the page's images,
    // so it is re-sent through the dwell, with a keepalive, every 400 ms (the watchdog allows ~900): a draw the device
    // was not ready for is followed by one it is, and the watchdog is fed while it waits.
    //
    // A page that plays in (playIntro) is redrawn every kIntroFrameMs instead, each draw told its
    // frame. The frame is counted from the time waited, not read off a clock: every frame sent is
    // the next one, so a slow send stretches the intro a little rather than skipping part of it.
    // The keepalive keeps its 400 ms.
    options_.log ("Loading page displayed.");
    const int frameMs = options_.playIntro ? kIntroFrameMs : 400;
    int sinceKeepalive = 0;
    for (int waited = 0; waited < options_.loadingMilliseconds;)
    {
        const auto step = std::min (frameMs, options_.loadingMilliseconds - waited);
        options_.sleep (step);
        waited += step;
        sinceKeepalive += step;
        if (waited < options_.loadingMilliseconds)
        {
            std::lock_guard<std::mutex> lock (midiMutex_);
            if (sinceKeepalive >= 400)
            {
                sendLocked (buildKeepalive());
                sinceKeepalive = 0;
            }
            requestVipModeAgainLocked();
            if (options_.playIntro)
                sendLocked (buildIntroFrame (waited / kIntroFrameMs));
            sendLocked (buildDraw (kTarget, {}));
        }
    }

    {
        std::lock_guard<std::mutex> lock (midiMutex_);
        sendLocked (buildKeepalive());
        options_.sleep (2);
        sendLocked (buildLuaCall (kTarget, "set_mode", { 0x01 }));
        options_.sleep (3);
        sendLocked (buildDraw (kTarget, { 0x01 }));
        options_.sleep (3);
    }

    ready_.store (true);
    options_.log ("Landing page displayed; session ready.");

    keepaliveThread_ = std::thread (&Ctrl49Session::keepaliveLoop, this);
}

void Ctrl49Session::keepaliveLoop()
{
    using clock = std::chrono::steady_clock;
    auto next = clock::now() + std::chrono::milliseconds (kKeepaliveIntervalMs);

    while (! stopRequested_.load())
    {
        if (clock::now() < next)
        {
            defaultSleep (kKeepaliveTickMs);
            continue;
        }
        try
        {
            std::lock_guard<std::mutex> lock (midiMutex_);
            sendLocked (buildKeepalive());
            requestVipModeAgainLocked();
        }
        catch (const std::exception& error)
        {
            std::lock_guard<std::mutex> lock (failureMutex_);
            failure_ = std::string ("keepalive failed: ") + error.what();
            ready_.store (false);
            return;
        }
        // From now, not from when this one was due: after a send that blocked, or the computer
        // asleep, the ones missed must not all go out back to back.
        next = clock::now() + std::chrono::milliseconds (kKeepaliveIntervalMs);
    }
}

void Ctrl49Session::stop()
{
    if (stopRequested_.exchange (true))
    {
        if (keepaliveThread_.joinable())
            keepaliveThread_.join();
        return;
    }

    if (keepaliveThread_.joinable())
        keepaliveThread_.join();

    if (ready_.load())
    {
        // Restore the captured VIP pad profile so the keyboard looks stock when the
        // watchdog returns it to its normal screen.
        try
        {
            std::lock_guard<std::mutex> lock (midiMutex_);
            for (std::uint8_t pad = 1; pad <= 8; ++pad)
                sendLocked (padOrangeFrame (pad));
        }
        catch (const std::exception&)
        {
            // Teardown is best-effort; the device watchdog recovers regardless.
        }
    }

    ready_.store (false);
    options_.log ("CTRL49 session stopped; keyboard watchdog may restore the normal screen.");
}

std::vector<Bytes> Ctrl49Session::buildPngUpload (std::uint16_t id, const Bytes& png)
{
    Bytes raw = png;
    raw.push_back (0x00);
    return buildObjectUpload (ObjectKey { kObjectTypePng, id }, raw);
}

Bytes Ctrl49Session::buildIntroFrame (int frame)
{
    const auto clamped = static_cast<std::uint16_t> (std::clamp (frame, 0, 0xFFFF));
    return buildLuaCall (kTarget, "set_intro", { static_cast<std::uint8_t> (clamped >> 8),
                                                 static_cast<std::uint8_t> (clamped & 0xFF) });
}

std::size_t Ctrl49Session::uploadPng (std::uint16_t id, const Bytes& png)
{
    if (! ready_.load())
        throw std::logic_error ("CTRL49 session is not ready");

    const auto frames = buildPngUpload (id, png);
    for (const auto& frame : frames)
    {
        {
            std::lock_guard<std::mutex> lock (midiMutex_);
            sendLocked (frame);
        }
        options_.sleep (2);     // the startup sequence's pace between upload frames
    }
    return frames.size();
}

void Ctrl49Session::callLua (const std::string& function, const Bytes& args, bool redraw)
{
    if (! ready_.load())
        throw std::logic_error ("CTRL49 session is not ready");

    std::lock_guard<std::mutex> lock (midiMutex_);
    // The first set_skin of a theme decodes its images, and the keyboard reads nothing until that
    // is done: 3.3 s measured for live_knobs.png, where its VIP timeout is 3 s. The keepalives then
    // wait unread and its own screen comes back. So the timeout is off for this one call; the write
    // that turns it on again is itself a frame, which starts the 3 s afresh.
    const bool decodesImages = function == "set_skin";
    if (decodesImages)
        sendLocked (buildSetSetting (setting::kDisableVipTimeout, 1));
    sendLocked (buildLuaCall (kTarget, function, args));
    if (decodesImages)
        sendLocked (buildSetSetting (setting::kDisableVipTimeout, 0));
    if (redraw)
        sendLocked (buildDraw (kTarget, {}));
}

void Ctrl49Session::setPadRgb (int pad, int red, int green, int blue)
{
    if (! ready_.load())
        throw std::logic_error ("CTRL49 session is not ready");

    std::lock_guard<std::mutex> lock (midiMutex_);
    sendLocked (buildPadRgb (static_cast<std::uint8_t> (pad),
                             static_cast<std::uint8_t> (red),
                             static_cast<std::uint8_t> (green),
                             static_cast<std::uint8_t> (blue)));
}

void Ctrl49Session::setLedLevel (int id, int level)
{
    if (id < 1 || id > 58)
        throw std::invalid_argument ("LED id out of range 1..58");
    if (! ready_.load())
        throw std::logic_error ("CTRL49 session is not ready");

    std::lock_guard<std::mutex> lock (midiMutex_);
    sendLocked (buildLedLevel (static_cast<std::uint8_t> (id), static_cast<std::uint8_t> (std::clamp (level, 0, 127))));
}

void Ctrl49Session::setAllPadsRgb (int red, int green, int blue)
{
    if (! ready_.load())
        throw std::logic_error ("CTRL49 session is not ready");

    std::lock_guard<std::mutex> lock (midiMutex_);
    for (std::uint8_t pad = 1; pad <= 8; ++pad)
        sendLocked (buildPadRgb (pad,
                                 static_cast<std::uint8_t> (red),
                                 static_cast<std::uint8_t> (green),
                                 static_cast<std::uint8_t> (blue)));
}

void Ctrl49Session::showNavigationGroup (int group)
{
    std::lock_guard<std::mutex> lock (midiMutex_);
    for (int index = 0; index < 4; ++index)
    {
        const auto id = static_cast<std::uint8_t> (kLedPadBankA + index);
        // Level zero leaves these lamps dim. The 04/06 frame was measured fully dark.
        sendLocked (index == group ? buildLedLevel (id, kLedOn)
                                   : buildFrame (0x04, 0x06, { id, 0, 0, 0, 0, 1, 127, 0, 0 }));
    }
}

void Ctrl49Session::setActivePadBank (int bank)
{
    if (bank < 0 || bank > 3)
        throw std::invalid_argument ("pad bank out of range 0..3");
    if (! ready_.load())
        throw std::logic_error ("CTRL49 session is not ready");

    std::lock_guard<std::mutex> lock (midiMutex_);
    for (int index = 0; index < 4; ++index)
        sendLocked (buildLedLevel (static_cast<std::uint8_t> (kLedPadBankA + index),
                                   index == bank ? kLedOn : kLedOff));
}

} // namespace conspire::ctrl49
