// CTRL49 display session service: plays the proven startup sequence (identity, scene
// setup, Lua object upload, bind/init/draw, controller/LED setup), keeps the session
// alive with an independent 900 ms keepalive worker, and serializes all live traffic
// (Lua calls, draws, LEDs, pad RGB) on one output.
//
// The frame order, payloads, and inter-frame pauses reproduce the PowerShell minimal
// loader proven live on hardware (see the external handoff, section 11). Objects are
// device RAM only: on reconnect, build a fresh session and start() again.
//
// Threading: start()/stop() from one controlling thread; the live methods are safe from
// any thread once ready() — they serialize on an internal mutex shared with the
// keepalive worker. Failure of the keepalive worker is reported via failure().

#pragma once

#include "Ctrl49Transport.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace conspire::ctrl49
{

struct Ctrl49SessionOptions
{
    // A keepalive after every this many PNG upload frames (0 = none, the proven sequence).
    // The device's watchdog restores its stock screen when keepalives stop for ~900 ms, and
    // the proven startup sends none while it uploads: fine for one 19 KB filmstrip, not for
    // the hundreds of KB a rich page carries. Opt-in, because interleaving is not what VIP
    // was captured doing; the screen lab turns it on and can turn it off to compare.
    int keepaliveEveryUploadFrames = 0;

    // Time the loading page stays up before the landing/main page is shown.
    int loadingMilliseconds = 900;

    // Play the loading page in. Through the dwell the page gets set_intro with a frame number
    // (two bytes, high first) and a redraw every kIntroFrameMs, instead of the plain redraw every
    // 400 ms; its first draw, straight after init, is frame 0. Only for a page that defines
    // set_intro (HoSTage's does): any other page would answer every frame with a Lua error.
    bool playIntro = false;

    // Injectable for tests; defaults to a real sleep. Receives milliseconds.
    std::function<void (int)> sleep;

    // Optional logger; defaults to discarding.
    std::function<void (const std::string&)> log;
    // Asked between frames: true once when the keyboard has not taken up VIP mode, which is then
    // requested again. Called from the starting thread and the keepalive worker.
    std::function<bool()> vipModeMissing;
};

class Ctrl49Session
{
public:
    struct TimedFrame
    {
        Bytes frame;
        int pauseMs = 0;
    };

    // A PNG asset (e.g. a knob filmstrip) uploaded before init() so the Lua page can
    // decode_image it. `png` is the raw PNG file bytes; the session appends the required
    // NUL terminator. Ids must not collide with the Lua object id (0x0101).
    struct PngAsset
    {
        std::uint16_t id = 0;
        Bytes png;
    };

    // The proven startup sequence for one full-screen Lua page. `rawLua` is the plain
    // UTF-8 source: the session appends the object convention's NUL terminator itself
    // (idempotently — a caller-included NUL is left alone), exactly as it does for the
    // PNGs. Uploads any PNG assets before the bind/init so the page can decode them.
    // Pure; exposed for golden-sequence tests.
    static std::vector<TimedFrame> buildStartupSequence (const Bytes& rawLua,
                                                         const std::vector<PngAsset>& assets = {},
                                                         int keepaliveEveryUploadFrames = 0);

    Ctrl49Session (IControllerOutput& output, Bytes rawLua, Ctrl49SessionOptions options = {});
    Ctrl49Session (IControllerOutput& output, Bytes rawLua, std::vector<PngAsset> assets,
                   Ctrl49SessionOptions options = {});
    ~Ctrl49Session();

    Ctrl49Session (const Ctrl49Session&) = delete;
    Ctrl49Session& operator= (const Ctrl49Session&) = delete;

    // Plays the startup sequence, waits out the loading page, shows the landing page
    // (set_mode(1)), marks the session ready, and starts the keepalive worker.
    // Blocking; throws on transport failure.
    void start();

    // Stops the keepalive worker and restores all pads to the captured VIP orange.
    // Idempotent; never throws.
    void stop();

    bool ready() const                { return ready_.load(); }
    std::string failure() const;

    // A PNG uploaded while the page runs (the frames the startup sequence sends for an asset,
    // with its NUL). Pure; exposed for tests.
    static std::vector<Bytes> buildPngUpload (std::uint16_t id, const Bytes& png);

    // Live traffic — valid once ready().
    void callLua (const std::string& function, const Bytes& args, bool redraw);
    // Uploads a PNG to the running page, which can then decode_image it: the pictures a page
    // makes at run time (a plug-in's section, words drawn in the app's typeface). Sent a frame
    // at a time, the cable released between frames, so the keepalive worker and live calls from
    // other threads get it in between and the watchdog is fed however long the upload is.
    // Blocking for the upload's length; returns the frames sent.
    std::size_t uploadPng (std::uint16_t id, const Bytes& png);
    void setPadRgb (int pad, int red, int green, int blue);
    void setAllPadsRgb (int red, int green, int blue);
    void showNavigationGroup (int group);
    void setActivePadBank (int bank);  // lights exactly one of the four bank LEDs
    // One LED's level, 0..127 (04/05). The small switches above the pads are ids 19..26 (S1..S8),
    // the CCs they send; see kLedSwitchFirst.
    void setLedLevel (int id, int level);

    // The set_intro call for one frame of the loading page's intro (Ctrl49SessionOptions::playIntro).
    // Pure; exposed for tests.
    static Bytes buildIntroFrame (int frame);

    static constexpr std::uint8_t kTarget      = 0x02;
    static constexpr std::uint16_t kLuaObjectId = 0x0101;
    // The intro's clock: 20 frames a second. An empty page stayed smooth at 30 redraws a second
    // on the CTRL49, and a frame of the intro is about a dozen draw calls.
    static constexpr int kIntroFrameMs = 50;

private:
    void keepaliveLoop();
    void sendLocked (const Bytes& frame);  // caller holds midiMutex_
    void requestVipModeAgainLocked();      // caller holds midiMutex_

    IControllerOutput& output_;
    Bytes rawLua_;
    std::vector<PngAsset> assets_;
    Ctrl49SessionOptions options_;

    std::mutex midiMutex_;
    mutable std::mutex failureMutex_;
    std::string failure_;

    std::atomic<bool> ready_ { false };
    std::atomic<bool> stopRequested_ { false };
    std::thread keepaliveThread_;
};

} // namespace conspire::ctrl49
