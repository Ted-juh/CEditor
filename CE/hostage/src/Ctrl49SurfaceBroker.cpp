#include "HostCount.h"
#include "Ctrl49SurfaceBroker.h"
#include "Ctrl49EffectPage.h"
#include "Ctrl49LuaStrip.h"
#include "Ctrl49RackDisplay.h"
#include "Ctrl49ScreenLayout.h"
#include "Ctrl49PerformanceDisplay.h"
#include "Ctrl49StagePages.h"
#include "DeskBanks.h"

#include <cb/Text.h>
#include <cb/Time.h>
#include <cb/Values.h>
#include <cm/MidiMessage.h>
#include <cp/PracticeSession.h>   // the practice page reads practice::Session (the performance library's)

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace conspire::ctrl49
{
using namespace conspire::values;   // ported: prop, textOf, intOf, clampTo, roundToInt...
using host::isPositiveAndBelow;
using host::ScopeGuard;

namespace
{
    // ported: the old framework's Array::indexOf and contains, for any list.
    template <typename List, typename Item>
    int indexIn (const List& list, const Item& item)
    {
        const auto found = std::find (list.begin(), list.end(), item);
        return found == list.end() ? -1 : (int) (found - list.begin());
    }
    template <typename List, typename Item>
    bool containsIn (const List& list, const Item& item) { return indexIn (list, item) >= 0; }

    // ported: the old framework's String::substring (0, n), which counted characters, not bytes.
    std::string firstCharacters (const std::string& text, int n)
    {
        return txt::fromCodePoints (txt::codePoints (text), 0, (size_t) std::max (0, n));
    }

    // ported: the old framework's String::retainCharacters.
    std::string retainCharacters (const std::string& text, std::string_view allowed)
    {
        std::string kept;
        for (const char c : text)
            if (allowed.find (c) != std::string_view::npos) kept += c;
        return kept;
    }

    // ported: the old framework's Decibels::gainToDecibels, with its floor.
    float gainToDecibels (float gain, float minusInfinityDb)
    {
        return gain > 0.0f ? std::max (minusInfinityDb, 20.0f * std::log10 (gain)) : minusInfinityDb;
    }
}


Ctrl49SurfaceBroker::Ctrl49SurfaceBroker (host::InstrumentHostService& serviceToDrive,
                                          Options optionsToUse)
    : service (serviceToDrive), options (std::move (optionsToUse))
{
    service.onCtrl49Bank = [this](int delta)
    {
        if (currentState == State::connected && reducer.page() == pages().meters)
        {
            if (chooserGroup < 0 && finderTarget.empty()) stepDeskBank (delta);
            return true;
        }
        const auto& eq=service.getRackHost().getPerformance().masterEq;
        if(currentState!=State::connected || !eq.graphic || reducer.page()!=pages().eq) return false;
        if(chooserGroup<0 && graphicPresetCursor<0)
        {
            sendEqField("eqBank",clampTo(0,(eq.bandCount-1)/8,eq.bank+delta));
            graphicPickup={};
        }
        return true;
    };
    service.onCtrl49Fader = [this](int band,float position,float minimum,float maximum)
    {
        const auto& performance = service.getRackHost().getPerformance();
        if (currentState == State::connected && reducer.page() == pages().meters && isPositiveAndBelow (band, 9))
        {
            if (chooserGroup >= 0) return true;
            const auto banks = host::deskBanks (performance,deskMix);
            const auto& bank = banks[(size_t) clampTo (0, (int) banks.size() - 1, visibleDeskBank())];
            if (band != 8 && band >= (int) bank.strips.size()) return true;
            const auto* row = band == 8 ? nullptr : &bank.strips[(size_t) band];
            const auto* mix = performance.findReturn (deskMix);
            if (! deskMix.empty() && (!mix || mix->outputPair <= 0)) return true;
            const auto volume = row ? row->volume : mix ? mix->level : performance.masterLevel;
            const auto identity = performance.performanceId + "/" + deskMix + "/" + (row ? row->id : std::string ("@master"));
            auto& pickup = deskPickup[(size_t) band];
            if (identity != deskTargets[(size_t) band])
            {
                deskTargets[(size_t) band] = identity;
                pickup = {};
            }
            if (pickup.accept (position, volume * 0.5f, minimum, maximum))
            {
                cv::Value message (cv::Object {});
                auto* command = &message.asObject();
                command->set ("level", position * 2);
                if (mix)
                {
                    command->set ("returnId",mix->returnId);
                    command->set ("cmd",row ? "setSendLevel" : "setReturnLevel");
                    if (row)
                    {
                        command->set ("partId",row->id);
                        command->set ("monitorMix",true);
                    }
                }
                else if (!row) command->set ("cmd", "setMasterLevel");
                else if (row->kind == host::DeskStrip::Kind::part)
                {
                    command->set ("cmd", "setPartMixer");
                    command->set ("partId", row->id);
                    command->set ("volume", position * 2);
                }
                else if (row->kind == host::DeskStrip::Kind::bus)
                {
                    command->set ("cmd", "setBusLevel");
                    command->set ("busId", row->id);
                }
                else
                {
                    command->set ("cmd", "setReturnLevel");
                    command->set ("returnId", row->id);
                }
                service.handleCommand (message);
                pickup.written (position);
                metersTouched = band;
            }
            return true;
        }
        const auto& eq = performance.masterEq;
        if (currentState != State::connected || !eq.graphic || reducer.page()!=pages().eq
            || !isPositiveAndBelow(band,8)) return false;
        if (chooserGroup>=0 || graphicPresetCursor>=0) return true;
        if(band>=eq.bandCount) return true;
        graphicBand = band;
        const int index=eq.bank*8+band;
        auto& pickup = graphicPickup[band];
        if (pickup.accept(position,(eq.graphicGain[index]+12)/24,minimum,maximum))
        {
            setGraphicGain(index,24*position-12);
            pickup.written((performance.masterEq.graphicGain[index]+12)/24);
        }
        return true;
    };
    enum class DeskSwitch { mute, solo, enabled };
    const auto toggleDeskStrip = [this](int strip, DeskSwitch action)
    {
        const auto banks = host::deskBanks(service.getRackHost().getPerformance());
        const auto& rows = banks[(size_t)clampTo(0,(int)banks.size()-1,visibleDeskBank())].strips;
        if (!isPositiveAndBelow(strip,(int)rows.size())) return;
        const auto& row = rows[(size_t)strip];
        cv::Value message (cv::Object {});
        auto* command = &message.asObject();
        const bool enabled = action==DeskSwitch::enabled;
        if (enabled && row.kind!=host::DeskStrip::Kind::part) return;
        const bool solo = action==DeskSwitch::solo;
        const auto field = enabled ? "enabled" : solo ? "solo" : "mute";
        const bool next = !(enabled ? row.enabled : solo ? row.solo : row.mute);
        if (row.kind == host::DeskStrip::Kind::part)
        {
            command->set("cmd","setPartMixer");
            command->set("partId",row.id);
            command->set(field,next);
        }
        else
        {
            command->set("cmd","setGroupSwitch");
            command->set("strip",row.id);
            command->set("field",field);
            command->set("on",next);
        }
        service.handleCommand(message);
        metersTouched = strip;
    };
    service.onCtrl49RedButton = [this,toggleDeskStrip](int strip,bool down)
    {
        if (currentState != State::connected || !endpoints || !onMainDesk()) return false;
        // A local press can also extinguish a sibling's LED.
        redLights.fill(-1);
        if (down) toggleDeskStrip(strip,DeskSwitch::enabled);
        return true;
    };
    service.onCtrl49GreenButton = [this](int strip,bool down)
    {
        if (currentState != State::connected || !endpoints || !onMainDesk()) return false;
        greenLights.fill(-1);
        if (!down) return true;
        const auto banks = host::deskBanks(service.getRackHost().getPerformance());
        const auto& rows = banks[(size_t)clampTo(0,(int)banks.size()-1,visibleDeskBank())].strips;
        if (!isPositiveAndBelow(strip,(int)rows.size())) return true;
        cv::Value message (cv::Object {});
        message.asObject().set("cmd","listenStrip");
        message.asObject().set("strip",rows[(size_t)strip].id);
        service.handleCommand(message);
        metersTouched = strip;
        return true;
    };
    service.onCtrl49YellowButton = [this,toggleDeskStrip](int strip, bool down)
    {
        if (currentState != State::connected || !endpoints || !onMainDesk())
            return false;
        // The keyboard can extinguish every sibling on a local press or release.
        yellowLights.fill(-1);
        if (down) toggleDeskStrip(strip,DeskSwitch::solo);
        return true;
    };
    service.onCtrl49BlueButton = [this,toggleDeskStrip] (int strip, bool down)
    {
        if (currentState != State::connected || ! endpoints
            || (!onMainDesk() && reducer.page() != pages().live))
            return false;
        // The keyboard also changes its own light. Reassert even an out-of-lane rest.
        blueLights[(std::size_t) strip] = -1;
        if (down && onMainDesk()) toggleDeskStrip(strip,DeskSwitch::mute);
        else if (down)
            applyLiveTurns ({}, (liveCursor < 8 ? 0 : 8) + strip, 0);
        return true;
    };
    emitStatus();
}

bool Ctrl49SurfaceBroker::handleDeskChannel (const Ctrl49Action& action)
{
    const auto& rack = service.getRackHost();
    const auto* part = rack.getPerformance().findPart (deskChannel);
    if (!part || !part->liveInput) { deskChannel.clear(); return false; }
    const auto& strip = part->channelStrip;
    cv::Value settings (cv::Object {});
    if (action.encoderMoved && isPositiveAndBelow (action.encoderSlot,8))
    {
        channelEncoder = action.encoderSlot;
        const float delta = (float) action.encoderDelta;
        if (channelEncoder == 0) settings.asObject().set ("trimDb", clampTo (-24.f,24.f,part->inputTrimDb + 0.5f*delta));
        else if (channelEncoder == 1) settings.asObject().set ("gateDb", clampTo (-90.f,0.f,strip.gateDb + delta));
        else if (channelEncoder == 6) settings.asObject().set ("thresholdDb", clampTo (-60.f,0.f,strip.thresholdDb + delta));
        else if (channelEncoder == 7) settings.asObject().set ("ratio", clampTo (1.f,20.f,strip.ratio + delta*0.1f));
        else
        {
            const auto band = (size_t) channelEncoder-2;
            auto next = strip;
            if (reducer.shiftHeld())
                next.hz[band] = clampTo (20.f,20000.f,strip.hz[band] * std::exp2 (delta / 24.f));
            else next.gain[band] = clampTo (-18.f,18.f,strip.gain[band] + delta*0.5f);
            settings.asObject().set ("bands",prop (next.toVar(),"bands"));
        }
    }
    else if (action.padChanged && action.velocity > 0)
    {
        switch (action.pad)
        {
            case 1: settings.asObject().set ("highPass",!strip.highPass); break;
            case 2: settings.asObject().set ("gate",!strip.gate); break;
            case 3: settings.asObject().set ("equalizer",!strip.equalizer); break;
            case 4: settings.asObject().set ("compressor",!strip.compressor); break;
            case 5:
            {
                cv::Value command (cv::Object {});
                command.asObject().set ("cmd","listenStrip");
                command.asObject().set ("strip",deskChannel);
                service.handleCommand (command);
                return true;
            }
            case 8: deskChannel.clear(); return true;
            default: return true;
        }
    }
    else return true;
    cv::Value command (cv::Object {});
    command.asObject().set ("cmd","setInputChannelStrip");
    command.asObject().set ("partId",deskChannel);
    command.asObject().set ("settings",settings);
    service.handleCommand (command);
    return true;
}

void Ctrl49SurfaceBroker::finderCommand (const std::string& cmd)
{
    cv::Value message (cv::Object {});
    auto* args = &message.asObject();
    args->set ("cmd",cmd);
    args->set ("target",finderTarget);
    args->set ("hz",service.feedbackCandidateHz());
    service.handleCommand (message);
}

void Ctrl49SurfaceBroker::closeFinder()
{
    if (! finderTarget.empty() && finderTarget==service.feedbackFinderTarget())
        finderCommand ("stopFeedbackFinder");
    finderTarget.clear();
}

void Ctrl49SurfaceBroker::chooseMonitorMix (const std::string& id)
{
    service.holdTalkback ({},"surface",false);
    closeFinder();
    deskMix = id;
    mixBankIndex = 0;
    metersTouched = -1;
    deskTargets = {};
}

void Ctrl49SurfaceBroker::stepDeskBank (int delta)
{
    deskChannel.clear();
    const auto banks = host::deskBanks (service.getRackHost().getPerformance(),deskMix);
    visibleDeskBank() = clampTo (0, (int) banks.size()-1, visibleDeskBank() + delta);
    metersTouched = -1;
    deskTargets = {};
}

Ctrl49SurfaceBroker::~Ctrl49SurfaceBroker()
{
    for(int i=0;i<8;++i) releaseChainPad(i);
    for (int i=1;i<=8;++i) service.releaseBuildPad("ctrl-kit-"+txt::of(i));
    closeFinder();
    service.onCtrl49Fader = {};
    service.onCtrl49Bank = {};
    service.onCtrl49BlueButton = {};
    service.onCtrl49YellowButton = {};
    service.onCtrl49GreenButton = {};
    service.onCtrl49RedButton = {};
    joinWorker();

    if (session != nullptr)
        session->stop();          // never throws; restores the pads
    if (endpoints != nullptr && endpoints->closeInput != nullptr)
        endpoints->closeInput();

    // The claim is the one piece of shared state: hand the surface back so another instance
    // (or this one, relaunched) does not wait out the heartbeat timeout.
    if (currentState == State::connected || currentState == State::connecting)
        service.holdTalkback ({},"surface",false);
    service.releaseHardwareSurface();
}

std::string Ctrl49SurfaceBroker::stateName() const
{
    switch (currentState)
    {
        case State::searching:     return "searching";
        case State::heldElsewhere: return "heldElsewhere";
        case State::connecting:    return "connecting";
        case State::connected:     return "connected";
        case State::failed:        return "failed";
        case State::paused:        return "paused";
    }
    return "searching";
}

void Ctrl49SurfaceBroker::enter (State next, const std::string& withDetail)
{
    if (currentState == next && statusDetail == withDetail)
        return;

    currentState = next;
    statusDetail = withDetail;
    emitStatus();
}

void Ctrl49SurfaceBroker::emitStatus() const
{
    if (options.emit == nullptr)
        return;

    cv::Object objObject; auto* obj = &objObject;
    obj->set ("state", stateName());
    obj->set ("detail", statusDetail);
    obj->set ("device", endpoints != nullptr ? endpoints->description : std::string());
    // The software Stage view mirrors the page the keyboard is actually showing. Connection
    // status alone made it guess page zero, which became wrong the first time Page Right was
    // pressed on the hardware.
    obj->set ("pageIndex", reducer.page());
    obj->set ("activeSlot", reducer.activeSlot());
    obj->set ("padBank", reducer.padBank());
    // Value deltas for plug-in parameters travel on a separate, focused-part stream, so the
    // Stage monitor cannot reliably infer every hardware turn from rack state alone. This
    // counter is transient hardware activity, not document state: every encoder message
    // advances it even when the same encoder remains focused or a parameter value is clamped.
    obj->set ("movementSeq", movementSequence);
    obj->set ("movingSlot", movingSlot);
    // The last thing the keyboard refused, and how many times it has refused anything since
    // this connection started. Empty and zero when all is well.
    obj->set ("deviceError", deviceError);
    obj->set ("deviceRefusals", deviceRefusals);
    obj->set ("searchReason", searchReason);
    options.emit ("instrumentHostSurface", cv::Value (*obj));
}

void Ctrl49SurfaceBroker::joinWorker()
{
    if (worker.joinable())
        worker.join();
}

void Ctrl49SurfaceBroker::dropFinishedDiscovery()
{
    std::unique_ptr<Ctrl49SurfaceEndpoints> found;
    {
        const std::scoped_lock lock (handoffLock);
        if (! workerDone)
            return;
        workerDone = false;
        found = std::move (discovered);
    }
    joinWorker();
    if (found != nullptr && found->closeInput != nullptr)
        found->closeInput();
}

void Ctrl49SurfaceBroker::beginDiscovery()
{
    joinWorker();
    {
        const std::scoped_lock lock (handoffLock);
        workerDone = false;
        discovered.reset();
        workerFailure.clear();
    }

    worker = std::thread ([this]
    {
        std::unique_ptr<Ctrl49SurfaceEndpoints> found;
        std::string failure, reason;
        try
        {
            if (options.discover != nullptr)
                found = options.discover();
            if (found == nullptr)
                reason = "unplugged";
        }
        catch (const Ctrl49DiscoveryProblem& problem)
        {
            failure = problem.what();
            reason = problem.reason;
        }
        catch (const std::exception& e)
        {
            failure = e.what();
            reason = "error";
        }

        const std::scoped_lock lock (handoffLock);
        discovered = std::move (found);
        workerFailure = failure;
        workerReason = reason;
        workerDone = true;
    });
}

void Ctrl49SurfaceBroker::beginSessionStart()
{
    joinWorker();
    {
        const std::scoped_lock lock (handoffLock);
        workerDone = false;
        sessionReady = false;
        workerFailure.clear();
    }

    // The session's startup sequence is a paced protocol — identity, scene select, asset
    // upload, the loading page's dwell — and it belongs on a worker exactly as much as a
    // network handshake would. The session object itself is safe to build here: it does not
    // touch the service, and tick() will not use it before sessionReady.
    worker = std::thread ([this]
    {
        std::string failure;
        bool ready = false;
        try
        {
            Ctrl49SessionOptions sessionOptions;
            sessionOptions.loadingMilliseconds = options.loadingMilliseconds;
            sessionOptions.playIntro = options.playIntro;
            // Keepalives during the upload. The proven sequence sends none, which was fine for
            // one 19 KB filmstrip; HoSTage uploads the logo too, and a keyboard whose watchdog
            // fires mid-upload never shows the splash that follows. Every 16 chunks is ~8 KB.
            sessionOptions.keepaliveEveryUploadFrames = options.keepaliveEveryUploadFrames;
            sessionOptions.sleep = options.sessionSleep;
            sessionOptions.vipModeMissing = [this] { return vipModeMissing.exchange (false); };
            // The page as the keyboard needs it: comments, indentation and empty lines out
            // (Ctrl49LuaStrip.h). The file stays written to be read; the upload is a third smaller.
            session = std::make_unique<Ctrl49Session> (*endpoints->output, stripLuaForUpload (options.pageLua),
                                                       options.pngAssets, sessionOptions);
            session->start();
            ready = true;
        }
        catch (const std::exception& e)
        {
            failure = e.what();
            session.reset();
        }

        const std::scoped_lock lock (handoffLock);
        sessionReady = ready;
        workerFailure = failure;
        workerDone = true;
    });
}

void Ctrl49SurfaceBroker::disconnect (const std::string& why, State next)
{
    for (int i=1;i<=8;++i) service.releaseBuildPad("ctrl-kit-"+txt::of(i));
    for(int i=0;i<8;++i) releaseChainPad(i);
    layersLearnPad = 0;
    closeFinder();
    if (session != nullptr)
    {
        session->stop();
        session.reset();
    }
    if (endpoints != nullptr)
    {
        if (endpoints->closeInput != nullptr)
            endpoints->closeInput();
        endpoints.reset();
    }

    service.holdTalkback ({},"surface",false);
    service.releaseHardwareSurface();
    startupControls.clear();
    lastLabels.clear();
    lastStage.clear();
    lastState.clear();
    triedPageGeneration = false;
    lastAttemptMs = options.now();
    enter (next, why);
}

void Ctrl49SurfaceBroker::tick()
{
    const auto now = options.now();

    // No keyboard driving yet: the app's screen still pages and paints. Everything below
    // touches only the service and the reducer, never a session or an endpoint.
    if (currentState != State::connected)
    {
        pumpInput (false);
        if (now - lastDisplayMs >= options.displayIntervalMs)
        {
            lastDisplayMs = now;
            refreshDisplay (false);
        }
    }

    switch (currentState)
    {
        case State::searching:
        case State::heldElsewhere:
        case State::failed:
        case State::paused:
        {
            // Not wanted: leave the keyboard alone. A discovery already out is collected and
            // what it found is let go, so nothing is held open while paused.
            if (! service.hardwareSurfaceWanted())
            {
                dropFinishedDiscovery();
                enter (State::paused, "HoSTage is closed");
                return;
            }
            if (currentState == State::paused)
            {
                enter (State::searching, {});
                lastAttemptMs = -1.0e12;          // look straight away, not in two seconds
            }

            // Collect a finished discovery, or start one when the poll is due and no worker
            // is out. §17.4: this never blocks — absence costs one cheap check per interval.
            bool done = false;
            std::unique_ptr<Ctrl49SurfaceEndpoints> found;
            std::string failure, reason;
            {
                const std::scoped_lock lock (handoffLock);
                if (workerDone)
                {
                    done = true;
                    workerDone = false;
                    found = std::move (discovered);
                    failure = workerFailure;
                    reason = workerReason;
                }
            }

            if (done)
            {
                joinWorker();

                if (found == nullptr)
                {
                    // The reason is news only when it changes: the poll runs every two
                    // seconds, and an unchanged "unplugged" should not re-announce itself.
                    const auto reasonChanged = reason != searchReason;
                    searchReason = reason;
                    const auto next = currentState == State::heldElsewhere ? State::heldElsewhere
                                                                           : State::searching;
                    const auto detailNow = reason == "unplugged" ? std::string() : failure;
                    if (reasonChanged && currentState == next && statusDetail == detailNow)
                        emitStatus();
                    enter (next, detailNow);
                    return;
                }

                // The device is here. The Stage 7 arbitration decides whether it is OURS:
                // driving a surface another instance holds would splice two racks onto one
                // keyboard, which is worse than doing nothing.
                if (! service.claimHardwareSurface())
                {
                    if (found->closeInput != nullptr)
                        found->closeInput();
                    lastAttemptMs = now;
                    enter (State::heldElsewhere, "another instance is using the keyboard");
                    return;
                }

               #if defined (__linux__)
                service.reopenCtrl49PlayingInputs();
               #endif
                endpoints = std::move (found);
                deviceError.clear();
                deviceRefusals = 0;
                vipModeSeen = false;
                ownModeReplies = 0;
                vipModeMissing.store (false);
                searchReason.clear();
                enter (State::connecting, endpoints->description);
                beginSessionStart();
                return;
            }

            const auto interval = currentState == State::heldElsewhere ? options.heldRetryMs
                                                                       : options.searchIntervalMs;
            if (now - lastAttemptMs >= interval && ! worker.joinable())
            {
                lastAttemptMs = now;
                beginDiscovery();
            }
            return;
        }

        case State::connecting:
        {
            // The device acknowledges every upload frame. Drain input while the worker
            // sends artwork; waiting for ready can overflow ALSA before the first page.
            for (auto message = endpoints->dequeueInput(); message; message = endpoints->dequeueInput())
            {
                if (! message->empty() && message->front() == 0xf0)
                    checkDisplayReply (*message);
                else if (startupControls.size() < 1024)
                    startupControls.push_back (std::move (*message));
            }
            bool done = false;
            bool ready = false;
            std::string failure;
            {
                const std::scoped_lock lock (handoffLock);
                if (workerDone)
                {
                    done = true;
                    workerDone = false;
                    ready = sessionReady;
                    failure = workerFailure;
                }
            }

            if (! done)
                return;

            joinWorker();

            if (ready && ! service.hardwareSurfaceWanted())
            {
                disconnect ("HoSTage is closed", State::paused);
                return;
            }

            if (! ready)
            {
                disconnect (! failure.empty() ? failure : "the startup sequence failed",
                            State::failed);
                return;
            }

            // The keyboard starts where the app's screen was, rather than on page one: the
            // reducer is kept, only what was last SENT is forgotten, so the first refresh
            // paints the device in full.
            lastLabels.clear();
            lastState.clear();
            lastStage.clear();
            paintedGroup = -1;
            lastSkin = 0; // freshly uploaded Lua starts in Classic
            forgetPadState();
            enter (State::connected, endpoints->description);
            lastDisplayMs = 0.0;   // paint immediately
            return;
        }

        case State::connected:
        {
            if (! service.hardwareSurfaceWanted())
            {
                // Stop sending and hand the keyboard back: its watchdog restores its own
                // screen once the keepalive stops.
                disconnect ("HoSTage is closed", State::paused);
                return;
            }

            if (! service.ownsHardwareSurface())
            {
                disconnect ("hardware ownership was lost", State::heldElsewhere);
                return;
            }

            // Transport health first: a dead input or a failed keepalive means the device is
            // gone, and §17.4 says stop sending IMMEDIATELY and mark offline — not "try one
            // more frame".
            if ((endpoints->inputRunning != nullptr && ! endpoints->inputRunning())
                || (session != nullptr && ! session->failure().empty()))
            {
                auto why = session != nullptr && ! session->failure().empty()
                             ? std::string (session->failure())
                             : std::string (endpoints->inputFailure != nullptr
                                                 ? endpoints->inputFailure() : std::string());
                disconnect (! why.empty() ? why : "the keyboard went away", State::searching);
                return;
            }

            // The demo's convenience, kept: a rack with an instrument but no pages yet gets
            // its automatic first pass, once per connection, through the same command the UI
            // uses — so the state emit reaches the editor too.
            const auto& performance = service.getRackHost().getPerformance();
            // Not in a player: a show's pages are its editor's, and a show made without any
            // has none to grow (docs/design/hostage-creator-editor-player.md).
            if (! triedPageGeneration && ! service.isStageLocked() && ! service.isPlayer()
                && performance.pages.empty()
                && ! performance.focusedPartId.empty()
                && service.getRackHost().partHasInstrument (performance.focusedPartId))
            {
                triedPageGeneration = true;
                cv::Object payloadObject; auto* payload = &payloadObject;
                payload->set ("cmd", "generateControlPages");
                payload->set ("partId", performance.focusedPartId);
                service.handleCommand (cv::Value (*payload));
            }

            pumpInput (true);
            paintPads();
            paintSwitches();

            if (now - lastDisplayMs >= options.displayIntervalMs)
            {
                lastDisplayMs = now;
                refreshDisplay (true);
            }
            return;
        }
    }
}

const perf::MidiSlot* Ctrl49SurfaceBroker::chainModule() const
{
    if (const auto* part=service.getRackHost().getPerformance().findPart(chainEditor.partId))
        for (const auto& slot : part->midiChain)
            if(slot.slotId==chainEditor.slotId && slot.hasControllerEditor()) return &slot;
    return nullptr;
}

void Ctrl49SurfaceBroker::openChainBlock (const std::string& part, const std::string& block)
{
    chainEditor.open (part, block);
    if (const auto* fx = service.getRackHost().getPerformance().findEffect (block))
        if (host::builtin::findEffect (fx->pluginCeId) != nullptr) chainEditor.page = 1;
}

int Ctrl49SurfaceBroker::lastChainEffectPage() const
{
    const auto* fx = service.getRackHost().getPerformance().findEffect (chainEditor.slotId);
    if (fx == nullptr) return 0;
    const auto pages = effectPages (fx->pluginCeId, [&] (const std::string& id) { return service.builtInSetting (fx->effectId, id); });
    return pages ? (int) pages->knobs.size() : 1;
}

std::vector<uint8_t> Ctrl49SurfaceBroker::chainEffectPage (int encoder, int delta, int pad)
{
    auto& edit = chainEditor;
    const auto& rig = service.getRackHost().getPerformance();
    std::string owner;
    const auto* fx = rig.findEffect (edit.slotId, &owner);
    if (fx == nullptr || owner != edit.partId || edit.page < 1) return {};
    const auto id = fx->effectId;
    const EffectSettings setting = [&] (const std::string& key) { return service.builtInSetting (id, key); };
    const auto pages = effectPages (fx->pluginCeId, setting);
    if (! pages || ! setting (pages->knobs[0][1].id)) return {};      // the second knob: a setting on every one of them

    const bool following = edit.following && service.chainFollowsSelection();
    // A control page someone made for this effect is what the knobs then follow, as with a plug-in.
    if (following && ! service.chainParameters (id, edit.parameterGroup, false, true).authoredPage.empty()) return {};
    const auto page = clampTo (0, (int) pages->knobs.size() - 1, edit.page - 1);

    const auto send = [&] (const char* cmd, const std::vector<std::pair<const char*, cv::Value>>& values)
    {
        cv::Object command;
        command.set ("cmd", cmd);
        for (const auto& [key, value] : values) command.set (key, value);
        service.handleCommand (cv::Value (command));
    };
    const auto put = [&] (const std::string& key, float position)
    { send ("setParameter", { { "partId", id }, { "id", key }, { "value", clampTo (0.0f, 1.0f, position) } }); };

    if (delta != 0 && isPositiveAndBelow (encoder, 8))
    {
        const auto& knob = pages->knobs[(size_t) page][(size_t) encoder];
        if (knob.id == "@mix")
            send ("setEffectMix", { { "partId", edit.partId }, { "effectId", id }, { "mix", clampTo (0.0f, 1.0f, fx->mix + 0.01f * (float) delta) } });
        else if (const auto now = setting (knob.id))    // one step is the next choice, or a 127th of the way
            put (knob.id, now->position + (float) delta / (now->choices > 1 ? (float) (now->choices - 1) : 127.0f));
    }
    if (pad == 0)
        send ("setEffectBypassed", { { "partId", edit.partId }, { "effectId", id }, { "bypassed", ! fx->bypassed } });
    else if (pad == 6 && following)
    {
        edit.following = false;
        send ("setKnobsFollow", { { "enabled", false } });
    }
    else if (pad > 0 && pad <= (int) pages->pads.size())
    {
        const auto& key = pages->pads[(size_t) pad - 1].id;
        if (const auto now = setting (key)) put (key, now->position > 0.5f ? 0.0f : 1.0f);
    }
    if (delta != 0 || pad >= 0) return {};      // the next redraw shows what came of it

    std::vector<std::string> inserts;
    for (const auto& block : service.chainBlocks (owner)) if (rig.findEffect (block)) inserts.push_back (block);
    EffectPageState state;
    state.page = page;
    state.mix = fx->mix;
    state.on = ! fx->bypassed;
    state.tempo = service.surfaceTransport().tempo;
    state.following = following;
    state.right = (pages->knobs.size() > 1 ? "Page " + txt::of (page + 1) + " of " + txt::of ((int) pages->knobs.size()) + "    " : std::string())
                + (following ? "Following    " : "") + "Effect " + txt::of (indexIn (inserts, id) + 1) + " of " + txt::of ((int) inserts.size());
    return buildEffectPayload (fx->pluginCeId, *pages, state, setting);
}

std::vector<uint8_t> Ctrl49SurfaceBroker::chainAudioPage (int encoder, int delta, int pad)
{
    auto& edit = chainEditor;
    if (!service.chainFollowsSelection()) edit.following=false;
    const auto& rack = service.getRackHost();
    const auto& rig = rack.getPerformance();
    const auto* part = rig.findPart (edit.partId);
    std::string owner;
    const auto* fx = rig.findEffect (edit.slotId, &owner);
    if (owner != edit.partId) fx = nullptr;
    RackSlotViews cells {};
    std::vector<std::string> buttons;
    int lights = 0;
    std::string title;
    cv::Value command (cv::Object {});
    auto* fields = &command.asObject();
    fields->set ("partId", edit.partId);
    const auto put = [&](int slot, std::string label, std::string value)
    {
        auto& c = cells[(size_t)slot];
        c.assigned = c.resolved = true;
        c.label = (label+"|"+value);
    };
    const auto write = [&](const char* cmd, const char* key, cv::Value value)
    {
        fields->set ("cmd",cmd);
        fields->set (key,value);
    };
    const auto percent = [](float v) { return txt::of(roundToInt(v*100))+"%"; };
    if (fx || (part && edit.slotId=="@instrument" && (!part->hardware || edit.following)))
    {
        const auto target = fx ? fx->effectId : part->partId;
        const auto parameters = service.chainParameters (target,edit.parameterGroup,edit.pinned,edit.following);
        edit.parameterGroup = clampTo(0,std::max(0,parameters.count-1),edit.parameterGroup);
        if (fx) fields->set ("effectId",fx->effectId);
        if (edit.page == 0 && fx)
        {
            title = "EFFECTS / "+fx->pluginName;
            if (const auto reading=rack.effectMeasurement(target);reading.isObject())
                title += " / "+textOf (prop (reading,"label"));
            std::vector<std::string> inserts;
            for (const auto& id : service.chainBlocks(owner)) if (rig.findEffect(id)) inserts.push_back(id);
            const int index = indexIn (inserts, target);
            put (0,"Insert",txt::of(index+1)+"/"+txt::of(inserts.size()));
            put (7,"Mix",percent(fx->mix));
            if (encoder==0 && delta) edit.open(owner,safeAt(inserts,clampTo(0,(int) inserts.size()-1,index+delta)));
            if (encoder==7 && delta) write("setEffectMix","mix",clampTo(0.f,1.f,fx->mix+.01f*delta));
            for (int i=(index/8)*8; i<std::min((int) inserts.size(),(index/8+1)*8); ++i)
            {
                const auto* row=rig.findEffect(inserts[i]);
                buttons.push_back(row->pluginName);
                if (!row->bypassed) lights |= 1<<(i%8);
                if (pad==i%8)
                {
                    fields->set("effectId",row->effectId);
                    write("setEffectBypassed","bypassed",!row->bypassed);
                }
            }
        }
        else
        {
            title = std::string(fx ? "EFFECT" : part->hardware ? "PARAMS" : "INSTRUMENT")+" / "+parameters.name;
            buttons.push_back(fx ? "On" : "Presets");
            buttons.push_back("Prev"); buttons.push_back("Next"); buttons.push_back("Pinned");
            if (fx && !fx->bypassed) lights |= 1;
            if (edit.pinned) lights |= 8;
            if (pad==0 && fx) write("setEffectBypassed","bypassed",!fx->bypassed);
            if (pad==0 && !fx)
            {
                if (rig.focusedPartId!=part->partId)
                {
                    fields->set("cmd","focusPart");
                    service.handleCommand(command);
                    fields->remove("cmd");
                }
                openPartPresets();
                reducer.setPage(pages().browse);
            }
            if (pad==1 || pad==2) edit.parameterGroup=clampTo(0,std::max(0,parameters.count-1),edit.parameterGroup+(pad==1?-1:1));
            if (pad==3) {edit.pinned=!edit.pinned;edit.parameterGroup=0;}
        }
        for (int i=0;i<8;++i)
        {
            const bool overview = fx && edit.page==0;
            if (overview && (i==0 || i==7)) continue;
            const auto& cell=parameters.controls[(size_t)(overview?i-1:i)];
            if (!cell.resolved) continue;
            put(i,cell.displayName,cell.valueText);
            if (encoder==i && delta)
            {
                if (! parameters.authoredPage.empty())
                {
                    service.nudgeControlSlot(parameters.authoredPage,cell.slotId,delta);
                    continue;
                }
                fields->set("partId",target);
                fields->set("id",cell.slotId);
                write("setParameter","value",clampTo(0.f,1.f,cell.position+delta/127.f));
            }
        }
    }
    else if (part && edit.slotId=="@out")
    {
        title="STRIP / "+part->pluginName;
        put(0,"Level",percent(part->volume)); put(1,"Pan",percent(part->pan));
        put(7,"Output",part->outputPair ? txt::of(1+2*part->outputPair)+"/"+txt::of(2+2*part->outputPair) : std::string("Main"));
        if (encoder==0) write("setPartMixer","volume",clampTo(0.f,2.f,part->volume+delta*.01f));
        if (encoder==1) write("setPartMixer","pan",clampTo(-1.f,1.f,part->pan+delta*.01f));
        if (encoder==7) write("setPartOutputPair","pair",clampTo(0,std::max(0,rig.outputPairs-1),part->outputPair+delta));
        for (int i=0;i<std::min(5,(int) rig.returns.size());++i)
        {
            const auto& ret=rig.returns[i];
            float level=0;
            bool pre=false;
            for(const auto& send:part->sends) if(send.returnId==ret.returnId){level=send.level;pre=send.preFader;break;}
            put(i+2,ret.name,percent(level)+(pre?" pre":" post"));
            if (encoder==i+2)
            {
                fields->set("returnId",ret.returnId);
                write("setSendLevel","level",clampTo(0.f,2.f,level+delta*.01f));
            }
        }
        buttons={"On","Mute","Solo","Listen","Meters"};
        lights=(part->enabled?1:0)|(part->mute?2:0)|(part->solo?4:0)|(containsIn(rack.listenedStrips(),part->partId)?8:0);
        if(pad==0) write("setPartMixer","enabled",!part->enabled);
        if(pad==1) write("setPartMixer","mute",!part->mute);
        if(pad==2) write("setPartMixer","solo",!part->solo);
        if(pad==3) write("listenStrip","strip",part->partId);
        if(pad==4) reducer.setPage(pages().meters);
    }
    else if(part && edit.slotId=="@input")
    {
        title="INPUT / "+part->inputConnection;
        put(0,"Trim",txt::fromDouble(part->inputTrimDb,1)+" dB");
        put(1,"Input",txt::of(part->audioReturnChannel+1));
        put(2,"Channels",part->audioReturnStereo?"Stereo":"Mono");
        if(encoder==0) write("configureLiveInput","trimDb",clampTo(-60.f,24.f,part->inputTrimDb+delta*.5f));
        buttons={"Mute","Listen","Channel"};
        lights=(part->mute?1:0)|(containsIn(rack.listenedStrips(),part->partId)?2:0);
        if(pad==0) write("setPartMixer","mute",!part->mute);
        if(pad==1) write("listenStrip","strip",part->partId);
        if(pad==2){deskChannel=part->partId;reducer.setPage(pages().meters);}
    }
    else if(part && part->hardware && edit.slotId=="@instrument")
    {
        title="PATCH / "+part->hardwarePatchName;
        put(0,"Bank",txt::of(part->programBank));put(1,"Program",txt::of(part->programNumber));
        put(2,"Channel",txt::of(part->midiOutChannel));put(3,"Return",percent(part->volume));
        put(4,"On open",part->hardwareRestore);
        if(encoder==0) write("setHardwareConfig","programBank",clampTo(-1,16383,part->programBank+delta));
        if(encoder==1) write("setHardwareConfig","programNumber",clampTo(-1,127,part->programNumber+delta));
        if(encoder==2) write("setHardwareConfig","midiOutChannel",clampTo(1,16,part->midiOutChannel+delta));
        if(encoder==3) write("setPartMixer","volume",clampTo(0.f,2.f,part->volume+delta*.01f));
        if(encoder==4)
        {
            const std::vector<std::string> policies{"ask","always","never"};
            write("setHardwareRestorePolicy","policy",policies[clampTo(0,2,indexIn (policies, part->hardwareRestore)+delta)]);
        }
        buttons={"Program","Patch","Capture","Read"};
        if(pad>=0 && pad<4)
        {
            const char* commands[]{"sendHardwareProgram","sendHardwarePatch","captureHardwarePatch","readHardwareControls"};
            fields->set("cmd",commands[pad]);
        }
    }
    else title="Select a Chain block";
    if (edit.following && service.chainFollowsSelection())
    {
        title = "FOLLOWING / " + title;
        while (buttons.size()<7) buttons.push_back("");
        buttons[6] = "Unfollow";
        if (pad==6) { edit.following=false; write("setKnobsFollow","enabled",false); }
    }
    if(fields->contains("cmd")) service.handleCommand(command);
    auto data=buildRackLabelPayload(title,cells);
    for(int i=0;i<(int) buttons.size();++i)
    {
        auto label=txt::substring(retainCharacters(buttons[i]," ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-/"),0,8);
        data.push_back((uint8_t)label.size());
        data.insert(data.end(),label.begin(),label.end());
        data.push_back((uint8_t)((lights>>i)&1));
    }
    return data;
}

void Ctrl49SurfaceBroker::releaseChainPad(int pad)
{
    auto held=std::exchange(chainPadHolds[(size_t)pad],{});
    if(held.part.empty()) return;
    cv::Object messageObject; auto* message = &messageObject;
    message->set("cmd","chordPad");
    message->set("partId",held.part);
    message->set("slotId",held.slot);
    message->set("pad",held.pad);
    message->set("velocity",0);
    service.handleCommand(cv::Value (*message));
}

void Ctrl49SurfaceBroker::editChain (int encoder,int delta,int pad)
{
    const auto* slot=chainModule();
    if (!slot)
    {
        if (! chainEffectPage().empty()) chainEffectPage (encoder, delta, pad);
        else chainAudioPage (delta ? encoder : -1, delta, pad);
        return;
    }
    cv::Value command (cv::Object {}); auto* fields = &command.asObject();
    if (slot->type == "articulation")
    {
        if (pad >= 0)
        {
            const auto index = 8 * (chainEditor.step / 8) + pad;
            if (!isPositiveAndBelow (index, slot->mod.articulations.size())) return;
            chainEditor.step = index;
            fields->set ("cmd", "selectArticulation");
            fields->set ("partId", chainEditor.partId);
            fields->set ("slotId", slot->slotId);
            fields->set ("entryId", slot->mod.articulations[index].articulationId);
            service.handleCommand (command);
            return;
        }
        chainEditor.articulationControl (*slot, encoder, delta, *fields);
    }
    else if(slot->type=="chord")
    {
        if(pad>=0) return;
        chainEditor.chords.control(slot->fx,chainEditor.page,encoder,delta,*fields);
    }
    else if (const auto* module=midiModulePage(slot->type,chainEditor.page))
    {
        const auto values=moduleFields(*slot);
        if (pad>=0)
        {
            if(pad >= (int)module->pads.size()) return;
            const std::string key(module->pads[(size_t)pad].key);
            if(key.empty()) return;
            if(key=="@next"){chainEditor.page=1-chainEditor.page;return;}
            if(key=="humanizeSeed") fields->set(key,1+intOf(propOr(values,key,0))%9999);
            else fields->set(key,!boolOf(propOr(values,key,false)));
        }
        else if (slot->type == "drumMap") chainEditor.drumMapControl (*slot, encoder, delta, *fields);
        else if (isPositiveAndBelow(encoder,(int)module->knobs.size()))
            readModuleControl(module->knobs[(size_t)encoder],values,delta,
                              service.getRackHost().getPerformance().transport.tempo,*fields);
    }
    else if (pad>=0)
    {
        const int at=8*(chainEditor.step/8)+pad;
        chainEditor.step=at;
        std::vector<cv::Value> values;
        const auto& row=slot->arp.velocityPattern;
        for (int i=0;i<std::max(at+1,(int) row.size());++i)
        {
            const auto v=row.empty()?100:row[(size_t)i%row.size()];
            values.push_back(i==at ? (v?0:100) : v);
        }
        fields->set("velocityPattern",values);
    }
    else
        chainEditor.control(*slot,encoder,delta,service.getRackHost().getPerformance().transport.tempo,*fields);
    if (fields->empty()) return;
    if(!fields->contains("cmd")) fields->set("cmd", fields->contains("tempo") ? "setTempo" : "setMidiSlotOptions");
    fields->set("partId",chainEditor.partId);
    fields->set("slotId",chainEditor.slotId);
    service.handleCommand(command);
}

Ctrl49SurfaceBroker::Pages Ctrl49SurfaceBroker::pages() const
{
    Pages layout;
    // Every control page reaches the keyboard. This used to stop at two — the reducer's four
    // mode-button pages less the performance and browser pages — so a third page existed on the
    // computer and Page Right simply never arrived at it.
    layout.control = hostCount (service.getRackHost().getPerformance().pages.size());
    layout.performance = layout.control;
    auto next = layout.performance + 1;
    layout.cue = next++;
    layout.live = next++;
    layout.layers = next++;
    layout.meters = next++;
    layout.soundcheck = next++;
    layout.discover = next++;
    layout.changes = next++;
    layout.browse = service.browsingOnSurface() ? next++ : -1;
    layout.rack = next++;
    layout.eq = next++;
    layout.help = next++;
    layout.practice = next++;
    layout.lineCheck = next++;
    layout.chain = next++;
    layout.drums = next++; layout.kit = next++; layout.pattern = next++;layout.line=next++;
    layout.groove=next++; layout.beatbox=next++; layout.steps=next++; layout.duck=next++; layout.samples=next++; layout.keys=next++; layout.energy=next++;
    layout.count = next;
    return layout;
}

std::vector<Ctrl49SurfaceBroker::Destination> Ctrl49SurfaceBroker::destinations (const Pages& l) const
{
    const auto& rack = service.getRackHost().getPerformance();
    std::vector<Destination> rows;
    const auto slots=rack.controlShortcuts();
    for (int i = 0; i < (int) rack.pages.size(); ++i)
    {
        const auto& page = rack.pages[i];
        rows.push_back ({ page.pageId, page.name, i, 0, slots[i], true });
    }
    const bool setlists = service.entitlements().allows (cl::Feature::scenesAndSetlists);
    const Destination fixed[] = {
        { "rack", "Rack", l.rack, 1, 0, true }, { "presets", "Browse", l.rack, 1, 1, false },
        { "meters", "Mixer", l.meters, 1, 2, service.metersOnSurface() }, { "eq", "Master EQ", l.eq, 1, 3, true },
        { "chain", "Chain", l.chain, 1, 4, false },
        { "live", "Live / Arp", l.live, 2, 0, service.liveOnSurface() },
        { "performance", "Clips & Scenes", l.performance, 2, 1, true },
        { "cue", "Cue", l.cue, 2, 2, service.cueOnSurface() }, { "layers", "Layers", l.layers, 2, 3, service.layersOnSurface() },
        { "practice", "Practice", l.practice, 2, 4, false },
        { "soundcheck", "Soundcheck", l.soundcheck, 3, 0, service.soundcheckOnSurface() },
        { "discover", "Discover", l.discover, 3, 1, service.discoverOnSurface() },
        { "changes", "Changes", l.changes, 3, 2, service.changesOnSurface() },
        { "lineCheck", "Line check", l.lineCheck, 3, 3, false },
        { "browse", "Sound browser", l.browse, 3, 4, true }
    };
    for (const auto& d : fixed)
        if (d.page >= 0 && (setlists || (d.id != "cue" && d.id != "soundcheck"))) rows.push_back (d);
    std::vector<Destination> ordered;
    if (const auto* saved = arrayOf (rack.controllerNavigation))
        for (const auto& row : *saved)
        {
            const auto it = std::find_if (rows.begin(), rows.end(), [&] (const auto& d) { return d.id == textOf (prop (row, "id")); });
            if (it == rows.end()) continue;
            auto d = *it;
            d.shortcut = clampTo (-1, 999, intOf (propOr (row, "shortcut", d.shortcut)));
            d.sequential = boolOf (propOr (row, "sequential", d.sequential));
            ordered.push_back (d);
            rows.erase (it);
        }
    for (auto d : rows)
    {
        while (d.group!=0 && std::any_of (ordered.begin(), ordered.end(), [&] (const auto& item) { return item.group == d.group && item.shortcut == d.shortcut; })) ++d.shortcut;
        ordered.push_back (d);
    }
    std::stable_sort (ordered.begin(), ordered.end(), [] (const auto& a, const auto& b) { return a.group < b.group; });
    return ordered;
}

int Ctrl49SurfaceBroker::pageGroup (const Pages& l) const
{
    const auto page = reducer.page();
    if (page < l.control) return 0;
    if (page == l.rack || page == l.meters || page == l.eq) return 1;
    if (page == l.live || page == l.performance || page == l.cue || page == l.layers || page == l.practice) return 2;
    return 3;
}

void Ctrl49SurfaceBroker::openDestination (const Destination& d, const Pages& l)
{
    chooserGroup = -1;
    if (d.id == "help" && reducer.page() != l.help) helpReturnPage = reducer.page();
    browsingPartPresets = false;
    if (d.id == "chain")
    {
        const auto& performance=service.getRackHost().getPerformance();
        const auto blocks=service.chainBlocks(performance.focusedPartId);
        openChainBlock(performance.focusedPartId,blocks[0]);
    }
    if (d.id == "presets") openPartPresets();
    if (d.id == "rack") rackCursorPart = service.getRackHost().getPerformance().focusedPartId;
    reducer.setPage (d.page);
    if (d.group == 0) lastControlPage = d.id;
    discoverStale = changesStale = true;
    switchDownAt.fill (-1.0);
}

void Ctrl49SurfaceBroker::openPartPresets()
{
    browsingPartPresets = true;
    const auto& performance = service.getRackHost().getPerformance();
    presetPartId = performance.focusedPartId;
    const auto* part = performance.findPart (presetPartId);
    presetBrowser.open (service.surfacePartPresets (presetPartId),
                       part ? part->lastPresetRecordId : std::string(), presetRoutes[presetPartId]);
}

int Ctrl49SurfaceBroker::rackCursorIndex() const
{
    const auto& rack = service.getRackHost().getPerformance();
    for (int i = 0; i < (int) rack.parts.size(); ++i)
        if (rack.parts[i].partId == rackCursorPart)
            return i;
    return livePart();
}

std::string Ctrl49SurfaceBroker::rackPadPage() const
{
    const auto& rack = service.getRackHost().getPerformance();
    if (rack.findPage (lastControlPage) != nullptr) return lastControlPage;
    return rack.pages.empty() ? std::string() : rack.pages[0].pageId;
}

void Ctrl49SurfaceBroker::checkDisplayReply (const Bytes& message)
{
    // Every keepalive's answer names the keyboard's mode. The first comes before the request for
    // VIP mode, so two in a row mean the request was lost. Only until VIP mode has been seen once:
    // after that, a player who leaves HoSTage's page on the keyboard is not pulled back to it.
    if (const auto mode = parseKeepaliveMode (message); mode && ! vipModeSeen)
    {
        if (*mode == kVipMode)
            vipModeSeen = true;
        else if (++ownModeReplies >= 2)
        {
            ownModeReplies = 0;
            vipModeMissing.store (true);
        }
    }

    if (const auto ack = parseAck (message); ack && ! ack->ok())
    {
        ++deviceRefusals;
        deviceError = "The keyboard refused " + std::string (displayCommandName (ack->command))
                      + ": " + std::string (ackStatusName (ack->status));
        emitStatus();
    }
}

void Ctrl49SurfaceBroker::sendEqField (const std::string& field, cv::Value value)
{
    cv::Object commandObject; auto* command = &commandObject;
    command->set("cmd","setMasterEq");
    command->set(field, value);
    service.handleCommand(cv::Value (*command));
}

void Ctrl49SurfaceBroker::setGraphicGain (int band, float gain)
{
    const auto& eq=service.getRackHost().getPerformance().masterEq;
    const float db=clampTo(-12.0f,12.0f,std::round(gain*2)/2);
    if(eq.graphicGain[band]==db) return;
    cv::Object commandObject; auto* command = &commandObject;
    command->set("cmd","setMasterEq");
    command->set("graphicBand",band);
    command->set("gainDb",db);
    service.handleCommand(cv::Value (*command));
}

void Ctrl49SurfaceBroker::pumpInput (bool fromHardware)
{
    const auto& performance = service.getRackHost().getPerformance();
    const auto layout = pages();
    const auto controlPages = layout.control;
    const auto performancePage = layout.performance;
    const auto pageBeforeCountChange = reducer.page();
    reducer.setPageCount (layout.count);
    if (previousPages && (previousPages->control != controlPages || previousPages->browse != layout.browse))
    {
        const auto& old = *previousPages;
        const auto remap = [&] (int page)
        {
            if (page < old.control) return clampTo (0, std::max (0, controlPages - 1), page);
            if (page == old.browse) return layout.browse >= 0 ? layout.browse : layout.rack;
            if (page >= old.rack) return layout.rack + (page - old.rack);
            return layout.performance + (page - old.performance);
        };
        // Without control pages the first page is Performance, and that is where a keyboard starts
        // while the rack still loads: nobody chose it. When the knobs arrive, show them; Performance
        // without clips is an empty screen.
        const auto startedWithoutPages = old.control == 0 && controlPages > 0 && pageBeforeCountChange == 0;
        int nextPage = startedWithoutPages ? 0 : remap (pageBeforeCountChange);
        if (pageBeforeCountChange < old.control)
            for (int i = 0; i < controlPages; ++i)
                if (performance.pages[i].pageId == lastControlPage) { nextPage = i; break; }
        reducer.setPage (nextPage);
        helpReturnPage = remap (helpReturnPage);
        practiceReturnPage = remap (practiceReturnPage);
        lineCheckReturnPage = remap (lineCheckReturnPage);
    }
    previousPages = layout;
    if (reducer.page() < controlPages)
        lastControlPage = performance.pages[(size_t) (reducer.page())].pageId;
    if (pageBeforeCountChange != reducer.page())
        emitStatus();
    // Scene/setlist page recall is intentionally consumed once. It moves the hardware to
    // the requested layout, then gets out of the way so the player's next Page press wins.
    // A song gone to while CUE is up leaves CUE up: whoever is there is reading the set, and the
    // song's page put the keyboard six presses of Page Right away from it at every song (the
    // owner, 2026-10-08). The request is consumed all the same, so it does not fire later.
    const auto forSong = service.surfacePageRequestIsForSong();
    if (const auto requested = service.consumeSurfacePageRequest();
        ! requested.empty() && ! (forSong && reducer.page() == layout.cue))
        for (int i = 0; i < controlPages; ++i)
            if (performance.pages[i].pageId == requested)
            {
                browsingPartPresets = false;
                chooserGroup = -1;
                lastControlPage = requested;
                if (reducer.setPage (i))
                {
                    lastLabels.clear();
                    lastState.clear();
                    lastStage.clear();
                    emitStatus();
                }
                break;
            }

    // A stage page switched on in the app is shown at once: the switch is how it is asked for.
    if (const auto shown = service.consumeSurfaceStagePageRequest(); ! shown.empty())
    {

        chooserGroup = -1;
        if (shown == "cue" || shown == "soundcheck")
            if (! service.entitlements().allows (cl::Feature::scenesAndSetlists)) return;
        if (shown=="chain")
        {
            const auto [part,slot]=service.requestedChainModule();
            openChainBlock(part,slot);
            chainEditor.following = service.chainFollowsSelection();
        }
        const auto target = shown=="groove" ? layout.groove : shown=="beatbox" ? layout.beatbox : shown=="steps" ? layout.steps : shown=="duck" ? layout.duck : shown=="samples" ? layout.samples : shown=="keys" ? layout.keys : shown=="energy" ? layout.energy : shown=="line" ? layout.line : shown=="drums" ? layout.drums : shown=="kit" ? layout.kit : shown=="pattern" ? layout.pattern : shown=="chain" ? layout.chain : shown == "lineCheck" ? layout.lineCheck : shown == "practice" ? layout.practice : shown == "eq" ? layout.eq : shown == "rack" ? layout.rack : shown == "cue" ? layout.cue : shown == "live" ? layout.live
                          : shown == "layers" ? layout.layers : shown == "meters" ? layout.meters
                          : shown == "soundcheck" ? layout.soundcheck : shown == "discover" ? layout.discover
                          : shown == "changes" ? layout.changes : shown == "performance" ? layout.performance
                          : shown == "browse" ? layout.browse : -1;
        if (target >= 0 && reducer.setPage (target))
        {
            browsingPartPresets = false;
            lastLabels.clear();
            lastState.clear();
            lastStage.clear();
            switchDownAt.fill (-1.0);
            discoverStale = true;
            changesStale = true;
            emitStatus();
        }
    }

    // Listening on CHANGES is only while the page is up: off it, the part plays as it is.
    if (changesListen < 1.0f && reducer.page() != layout.changes)
    {
        service.surfaceChangesListen (changesBack, 1.0f);
        changesListen = 1.0f;
    }

    service.noteSurfacePage (reducer.page() < controlPages
        ? performance.pages[(size_t) (reducer.page())].pageId : std::string());

    // LAYERS edits a part's zone by turning; the turns of one pump are summed and sent as one
    // edit, so a fast turn is one save of the rack rather than one a detent.
    std::array<int, 8> zoneTurns {};
    if (reducer.page() != layout.layers) layersLearnPad = 0;
    const auto captureLayerBoundary = [&]
    {
        if (layersLearnPad == 0) return;
        const auto attack = service.getRackHost().lastLayerNote();
        if (attack.key < 0 || attack.serial == layersLearnSerial) return;
        const auto* part = performance.findPart (layersLearnPart);
        const int pad = std::exchange (layersLearnPad, 0);
        if (!part) return;
        const auto& rules = part->midi;
        const char* fields[] = { "keyLow", "keyHigh", "velocityLow", "velocityHigh" };
        const int values[] = { std::min (attack.key, rules.keyHigh), std::max (attack.key, rules.keyLow),
                               std::min (attack.velocity, rules.velocityHigh), std::max (attack.velocity, rules.velocityLow) };
        cv::Object commandObject; auto* command = &commandObject;
        command->set ("cmd", "setPartMidiRules");
        command->set ("partId", layersLearnPart);
        command->set (fields[pad-1], values[pad-1]);
        service.handleCommand (cv::Value (*command));
    };
    captureLayerBoundary();
    // Each desk encoder pans its visible input or instrument.
    std::array<int, 8> meterTurns {};
    // LIVE likewise: E2-E8 edit the arp, a pad turns a step on or off (-1 none), and Shift + pad
    // makes a step the lane's last (counted from 1; 0 none).
    std::array<int, 8> liveTurns {};
    int livePad = -1, liveEnd = 0;

    const auto handle = [&] (const std::uint8_t* data, std::size_t size, bool physical)
    {
        if (size > 0 && data[0] == 0xf0)
        {
            checkDisplayReply (Bytes (data, data + size));
            return;
        }

        const auto previousPage = reducer.page();
        const auto previousSlot = reducer.activeSlot();
        const auto previousBank = reducer.padBank();
        const ScopeGuard pageTransition { [&]
        {
            if (previousPage == reducer.page()) return;
            layersLearnPad = 0;
            if (reducer.page() != layout.rack) browsingPartPresets = false;
            if (reducer.page() == layout.rack)
                rackCursorPart = performance.focusedPartId;
            if (reducer.page() < controlPages)
                lastControlPage = performance.pages[(size_t) (reducer.page())].pageId;
            service.noteSurfacePage (reducer.page() < controlPages
                ? performance.pages[(size_t) (reducer.page())].pageId : std::string());
            switchDownAt.fill (-1.0);   // a hold does not carry over to another page's pads
            discoverStale = true;       // DISCOVER opens on what the library holds now
            changesStale = true;
            if (changesListen < 1.0f)   // and CHANGES stops listening when it is left
            {
                service.surfaceChangesListen (changesBack, 1.0f);
                changesListen = 1.0f;
            }
            emitStatus();
        } };
        std::optional<Ctrl49Action> action;
        if (size == 3 && (data[0] & 0xf0) == 0xb0)
        {
            const int cc = data[1], value = data[2];
            const bool inRack = previousPage == layout.rack;
            if (physical && cc == 7 && value == 0)
                service.holdTalkback ({},"surface",false);
            if (previousPage==layout.meters && chooserGroup<0 && deskChannel.empty()
                && cc==33 && value==127 && reducer.shiftHeld())
            {
                if (! finderTarget.empty()) closeFinder();
                else
                {
                    service.holdTalkback ({},"surface",false);
                    finderTarget=deskMix.empty() ? std::string("@master") : deskMix;
                    finderCommand ("startFeedbackFinder");
                }
                return;
            }
            if (! finderTarget.empty() && previousPage==layout.meters && chooserGroup<0)
            {
                if (cc>=1 && cc<=8)
                {
                    if (value>0 && cc==1 && service.feedbackCandidateHz()>0) finderCommand ("applyFeedbackNotch");
                    if (value>0 && cc==2) finderCommand ("clearFeedbackNotch");
                    if (value>0 && cc==8) closeFinder();
                    return;
                }
                if (cc==34) return;
            }
            if (physical && previousPage == layout.meters && ! deskMix.empty()
                && chooserGroup < 0 && cc == 7 && value > 0)
            {
                service.holdTalkback (deskMix,"surface",true);
                return;
            }
            if (value == 127 && reducer.shiftHeld() && cc >= 42 && cc <= 45)
            {
                service.holdTalkback ({},"surface",false);
                chooserGroup = cc - 42;
                chooserBank = 0;
                return;
            }
            if (chooserGroup >= 0 && (cc == 34 || (value == 127 && (cc == 29 || cc == 31 || (cc >= 71 && cc <= 75)))))
            {
                const auto rows = destinations (layout);
                int maxBank = 0;
                if(chooserGroup==0)
                    for(const auto& bank:performance.shortcutBanks) maxBank=std::max(maxBank,bank.index);
                for (const auto& d : rows)
                    if (d.group == chooserGroup) maxBank = std::max (maxBank, d.shortcut / 5);
                if (cc == 29 || cc == 31 || cc == 34)
                {
                    const int delta = cc == 34 ? (value < 64 ? value : value - 128) : (cc == 31 ? 1 : -1);
                    chooserBank = clampTo (0, maxBank, chooserBank + delta);
                }
                else
                    for (const auto& d : rows)
                        if (d.group == chooserGroup && d.shortcut == chooserBank * 5 + cc - 71)
                        { openDestination (d, layout); break; }
                return;
            }
            if (chooserGroup >= 0 && (cc == 35 || cc == 36 || cc == 37 || cc == 65)) chooserGroup = -1;
            if (chooserGroup >= 0 && cc != 58) return;
            if (previousPage==layout.chain && !reducer.shiftHeld() && cc==34)
            {
                const auto modules=service.chainBlocks(chainEditor.partId);
                if(!modules.empty())
                {
                    const int index=clampTo(0,(int) modules.size()-1,indexIn (modules, chainEditor.slotId)+(value<64?value:value-128));
                    if(modules[index]!=chainEditor.slotId) openChainBlock(std::string(chainEditor.partId),modules[index]);
                }
                return;
            }
            if (previousPage==layout.chain && !reducer.shiftHeld() && value==127 && (cc==29 || cc==31 || cc==30 || cc==32))
            {
                if (const auto* slot=chainModule())
                {
                    if(cc==29 || cc==31)
                        chainEditor.page=clampTo(0,(int) chainEditor.pages(*slot).size()-1,chainEditor.page+(cc==31?1:-1));
                    else
                        chainEditor.step=clampTo(0,31,chainEditor.step+(cc==32?8:-8));
                }
                else if (performance.findEffect(chainEditor.slotId) && (cc==29 || cc==31))
                    chainEditor.page=clampTo(0,lastChainEffectPage(),chainEditor.page+(cc==29?-1:1));
                return;
            }
            if (previousPage == layout.meters && ! deskMix.empty() && cc == 34)
            {
                std::vector<std::string> mixes;
                for (const auto& ret : performance.returns) if (ret.outputPair>0) mixes.push_back (ret.returnId);
                if (!mixes.empty())
                    chooseMonitorMix (mixes[clampTo (0,(int) mixes.size()-1,indexIn (mixes, deskMix)+(value<64?value:value-128))]);
                return;
            }
            if (previousPage == layout.meters && !reducer.shiftHeld() && value == 127)
            {
                if (cc == 29 || cc == 31) { stepDeskBank (cc == 29 ? -1 : 1); return; }

            }
            if (onMainDesk() && !reducer.shiftHeld() && ((cc == 33 && value == 127) || cc == 34))
            {
                const auto banks = host::deskBanks (performance, {});
                const auto& strips = banks[(size_t) clampTo (0, (int) banks.size()-1, visibleDeskBank())].strips;
                if (strips.empty()) return;
                const int last = (int) strips.size()-1;
                const int delta = cc == 34 ? (value < 64 ? value : value-128) : 0;
                metersTouched = clampTo (0, last, clampTo (0, last, metersTouched) + delta);
                if (cc == 34) return;
                const auto& row = strips[(size_t) metersTouched];
                if (const auto* part = performance.findPart (row.id))
                {
                    cv::Object messageObject; auto* message = &messageObject;
                    message->set ("cmd", "focusPart");
                    message->set ("partId", row.id);
                    service.handleCommand (cv::Value (*message));
                    if (part->liveInput) { deskChannel = row.id; channelEncoder = 0; }
                }
                else if (const auto* ret = performance.findReturn (row.id); ret && ret->outputPair > 0)
                    chooseMonitorMix (row.id);
                return;
            }
            if (! reducer.shiftHeld() && value == 127 && (cc == 39 || cc == 40))
            {
                const auto rows = destinations (layout);
                const auto current = std::find_if (rows.begin(), rows.end(), [&] (const auto& d) {
                    return d.page == previousPage && (d.page != layout.rack || (d.id == "presets") == browsingPartPresets);
                });
                int index = (int) std::distance (rows.begin(), current);
                for (int n = 0; n < (int) rows.size(); ++n)
                {
                    index = (index + (cc == 40 ? 1 : -1) + (int) rows.size()) % (int) rows.size();
                    if (rows[index].sequential) { openDestination (rows[index], layout); break; }
                }
                return;
            }
            // Shift + Setup toggles contextual help. Main always opens the rack.
            if (cc == 65 && value == 127 && reducer.shiftHeld())
            {
                if (previousPage == layout.help) reducer.setPage (clampTo (0, layout.count - 1, helpReturnPage));
                else { helpReturnPage = previousPage; reducer.setPage (layout.help); }
                return;
            }
            if (previousPage == layout.help && cc != 58 && cc != 35) return;
            if (previousPage == layout.eq && performance.masterEq.graphic)
            {
                if (cc == 33 && value == 127)
                {
                    if (graphicPresetCursor < 0) graphicPresetCursor = std::max(0,performance.masterEq.preset);
                    else { if(graphicPresetCursor<5) sendEqField("loadGraphicPreset",graphicPresetCursor);
                           else sendEqField("bandCount",4<<(graphicPresetCursor-5));
                           graphicPresetCursor=-1; graphicPickup={}; }
                    return;
                }
                if (graphicPresetCursor >= 0 && (cc == 34 || ((cc == 32 || cc == 30 || cc == 29) && value == 127)))
                {
                    if (cc == 29) graphicPresetCursor = -1;
                    else graphicPresetCursor = clampTo(0,8,graphicPresetCursor +
                        (cc==34 ? (value<64 ? value : value-128) : (cc==30 ? 1 : -1)));
                    return;
                }
                if (cc >= 29 && cc <= 32 && value==127)
                {
                    graphicBand=clampTo(0,std::min(8,performance.masterEq.bandCount)-1,graphicBand+((cc==30 || cc==31)?1:-1));
                    return;
                }
            }
            if (previousPage == layout.eq && value == 127 && cc >= 29 && cc <= 32)
            {
                eqBand = clampTo (0, 3, eqBand + ((cc == 30 || cc == 31) ? 1 : -1));
                return;
            }
            if (previousPage < layout.control && value == 127 && cc >= 29 && cc <= 32)
            {
                const auto slot = reducer.activeSlot();
                const auto column = slot % 4;
                const auto row = slot / 4;
                const auto next = cc == 30 ? 4 + column : cc == 32 ? column
                                : cc == 31 ? row * 4 + std::min (3, column + 1)
                                           : row * 4 + std::max (0, column - 1);
                reducer.selectSlot (next);
                return;
            }
            if (cc == 37 && value == 127 && reducer.shiftHeld())
            {
                cv::Object commandObject; auto* command = &commandObject;
                command->set ("cmd", "addControlPage");
                command->set ("name", "ADSR");
                command->set ("envelopeLayout", true);
                service.handleCommand (cv::Value (*command));
                return;
            }
            if (cc == 36 && value == 127)
            {
                if (inRack && browsingPartPresets && presetPartId == performance.focusedPartId)
                    presetBrowser.show ({});
                else
                    openPartPresets();
                reducer.setPage (layout.rack);
                action.emplace();
            }
            else if (inRack && browsingPartPresets && cc == 33 && value == 127)
            {
                const auto id = presetBrowser.select();
                if (! id.empty())
                {
                    presetRoutes[presetPartId] = presetBrowser.path;
                    service.loadSurfacePartPreset (presetPartId, id);
                }
                return;
            }
            else if (inRack && browsingPartPresets && cc == 29 && value == 127)
            {
                if (presetBrowser.back()) return;
                browsingPartPresets = false;
                rackCursorPart = presetPartId;
                return;
            }
            const bool choose = inRack && ! browsingPartPresets && cc == 33 && value == 127;
            if ((cc == 35 || cc == 37 || choose) && value == 127)
            {
                browsingPartPresets = false;
                int target = layout.rack;
                if (cc == 35)
                    rackCursorPart = performance.focusedPartId;
                else
                {
                    if (choose && rackCursorIndex() >= 0)
                    {
                        cv::Object cmdObject; auto* cmd = &cmdObject;
                        cmd->set ("cmd", "focusPart");
                        cmd->set ("partId", performance.parts[(size_t) (rackCursorIndex())].partId);
                        service.handleCommand (cv::Value (*cmd));
                    }
                    target = controlPages ? 0 : layout.performance;
                    for (int i = 0; i < controlPages; ++i)
                        if (performance.pages[i].pageId == lastControlPage)
                            target = i;
                }
                reducer.setPage (target);
                action.emplace();
            }
            else if (inRack && (cc == 34 || ((cc == 30 || cc == 32) && value == 127)))
            {
                const int delta = cc == 32 ? -1 : cc == 30 ? 1 : value < 64 ? value : value - 128;
                if (browsingPartPresets)
                {
                    if (presetBrowser.size() > 0)
                        presetBrowser.cursor = clampTo (0, presetBrowser.size() - 1, presetBrowser.cursor + delta);
                }
                else if (! performance.parts.empty())
                    rackCursorPart = performance.parts[(size_t) (clampTo (0, (int) performance.parts.size() - 1, rackCursorIndex() + delta))].partId;
                return;
            }
        }
        if(reducer.page()==layout.kit && physical && size==3 && (data[0]&0xf0)==0xa0 && data[1]>=1 && data[1]<=8)
        {service.buildPressure(data[1],data[2]);return;}
        if (! action) action = reducer.process (data, size);
        if (! action)
            return;

        // Shift + Page Left / Right steps the setlist from any page: the song is the one thing
        // a player needs to change without looking for it. Through the command surface, so the
        // stage lock and the screen see it like a click.
        if (action->setlistStep != 0)
        {
            cv::Object payloadObject; auto* payload = &payloadObject;
            payload->set ("cmd", action->setlistStep < 0 ? "setlistPrev" : "setlistNext");
            service.handleCommand (cv::Value (*payload));
            return;
        }

        const auto encoderMoved = action->encoderMoved && action->encoderSlot >= 0;
        if (encoderMoved)
        {
            movingSlot = clampTo (0, 7, action->encoderSlot);
            ++movementSequence;
        }

        if (previousPage == reducer.page() && (previousSlot != reducer.activeSlot()
            || previousBank != reducer.padBank() || encoderMoved))
            emitStatus();

        if (action->switchChanged && action->switchSlot >= 0 && action->switchSlot < 8)
        {
            const auto slot = (std::size_t) action->switchSlot;
            // Let go before the long press stepped the pad's layer: a short press, which does
            // what the page gave this switch (a page to go to, a sequence, a parameter). It fires
            // on the release because until then nobody knows it is not a long press.
            const bool shortPress = ! action->switchDown && switchDownAt[slot] >= 0.0 && ! switchFired[slot];
            switchDownAt[slot] = action->switchDown ? options.now() : -1.0;
            switchFired[slot] = false;
            if (shortPress && reducer.page() < controlPages)
            {
                const auto pageId = performance.pages[(size_t) (reducer.page())].pageId;
                const int index = (int) slot + 1;      // switch N sits above pad N, 1..8
                if (service.pressSurfaceControl (pageId, "switch", index, true))
                    service.pressSurfaceControl (pageId, "switch", index, false);
            }
        }

        if(action->padChanged && isPositiveAndBelow(action->pad-1,8))
        {
            const int index=action->pad-1;
            if(action->velocity==0 && ! chainPadHolds[(size_t)index].part.empty())
            {
                releaseChainPad(index);
                return;
            }
            if(reducer.page()==layout.chain && action->velocity>0)
                if(const auto* slot=chainModule(); slot && slot->type=="chord")
                {
                    releaseChainPad(index);
                    const int pad=8*chainEditor.chords.bank+index;
                    chainPadHolds[(size_t)index]={chainEditor.partId,slot->slotId,pad};
                    cv::Object messageObject; auto* message = &messageObject;
                    message->set("cmd","chordPad");
                    message->set("partId",chainEditor.partId);
                    message->set("slotId",slot->slotId);
                    message->set("pad",pad);
                    message->set("velocity",action->velocity);
                    service.handleCommand(cv::Value (*message));
                    return;
                }
        }
        // Physical LIVE pads play the last rack control page, including its layers and chord bank.
        // Remember the press target so leaving that page while a pad is held releases the same slot.
        if (physical && action->padChanged && isPositiveAndBelow (action->pad - 1, 8))
        {
            auto& held = heldRackPadPages[(std::size_t) (action->pad - 1)];
            if (action->velocity == 0 && ! held.empty())
            {
                service.pressSurfacePad (std::exchange (held, std::string()), action->pad, false, 0, reducer.padBank());
                return;
            }
            if (reducer.page() < controlPages || reducer.page() == layout.live || onMainDesk())
            {
                const auto pageId = reducer.page() < controlPages
                    ? performance.pages[(size_t) (reducer.page())].pageId : rackPadPage();
                if (action->velocity > 0) held = pageId;
                service.pressSurfacePad (pageId, action->pad, action->velocity > 0, action->velocity, reducer.padBank());
                return;
            }
        }

        if(action->padChanged && action->velocity==0 && action->pad==5 && ! heldBuildFill.empty())
        {
            cv::Value update (cv::Object {});auto& edit = update.asObject();
            edit.set("cmd","setPerformanceFill");edit.set("clipId",heldBuildFill);edit.set("active",false);
            service.handleCommand(update);heldBuildFill.clear();
        }
        if(action->padChanged && action->velocity==0)service.releaseSampleAudition(action->pad-1);
        if (action->padChanged && action->velocity == 0) service.releaseBuildPad("ctrl-kit-"+txt::of(action->pad));
        if (reducer.page() == performancePage)
        {
            // The demo's mapping, verbatim: pads launch clips (bank A) or scenes (bank B);
            // the encoders are the performance set in groove-box order.
            if (action->padChanged && action->pad >= 1 && action->velocity > 0)
            {
                const auto index = action->pad - 1;
                if (reducer.padBank() == 1)
                    service.surfaceScenePad (index);
                else
                    service.surfaceClipPad (index);
            }

            if (action->encoderMoved && action->encoderSlot >= 0)
            {
                using SurfaceEncoder = host::InstrumentHostService::SurfaceEncoder;
                static constexpr SurfaceEncoder encoders[] =
                {
                    SurfaceEncoder::tempo,  SurfaceEncoder::swing,
                    SurfaceEncoder::rate,   SurfaceEncoder::length,
                    SurfaceEncoder::gate,   SurfaceEncoder::velocity,
                    SurfaceEncoder::probability, SurfaceEncoder::masterLevel,
                };
                service.nudgePerformanceEncoder (
                    encoders[(std::size_t) clampTo (0, 7, action->encoderSlot)],
                    action->encoderDelta);
            }
        }
        else if (reducer.page() == layout.browse)
        {
            // Straight through the command surface rather than through a second API of its
            // own: the browser the hardware drives has to be the SAME browser the workspace
            // draws, down to the cursor, or the mirror beside the encoder map is a picture of
            // something else. These commands emit as they go, so the screen on the computer
            // follows the hands on the keyboard for free.
            if (action->encoderMoved)
            {
                cv::Object payloadObject; auto* payload = &payloadObject;
                payload->set ("cmd", "browseTurn");
                payload->set ("encoder", action->encoderSlot);
                payload->set ("delta", action->encoderDelta);
                service.handleCommand (cv::Value (*payload));
            }
            else if (action->padChanged && action->pad >= 1 && action->velocity > 0)
            {
                cv::Object payloadObject; auto* payload = &payloadObject;
                payload->set ("cmd", "browsePad");
                payload->set ("pad", action->pad - 1);
                service.handleCommand (cv::Value (*payload));
            }
        }
        else if(reducer.page()>=layout.groove && reducer.page()<=layout.energy)
        {
            const auto kind=std::vector<std::string>{"groove","beatbox","steps","duck","samples","keys","energy"}[reducer.page()-layout.groove];
            if(encoderMoved)service.buildToolPage(kind,action->encoderSlot,action->encoderDelta);
            else if(action->padChanged && action->velocity>0)service.buildToolPage(kind,-1,0,action->pad-1);
        }
        else if(reducer.page()==layout.line)
        {
            const auto* pattern=performance.findPattern(service.buildPatternId);
            if(!pattern)return;
            auto lane=std::find_if(pattern->lanes.begin(),pattern->lanes.end(),[](const auto& l){return l.type==perf::LaneType::note;});
            if(lane==pattern->lanes.end())return;
            lineStep=clampTo(0,lane->stepCount-1,lineStep);
            int index=lineStep;
            cv::Value command (cv::Object {});auto& fields = command.asObject();
            if(encoderMoved)
            {
                const auto step=safeAt(lane->steps,lineStep);
                const auto d=action->encoderDelta;
                switch(action->encoderSlot)
                {
                    case 0:lineStep=clampTo(0,lane->stepCount-1,lineStep+d);return;
                    case 1:fields.set("note",clampTo(0,127,step.note+d));break;
                    case 2:fields.set("accent",d>0);break;
                    case 3:fields.set("slide",d>0);break;
                    case 4:fields.set("gate",clampTo(.05,4.,step.gate+d*.05));break;
                    case 5:fields.set("note",clampTo(0,127,step.note+12*d));break;
                    case 6:fields.set("probability",clampTo(0,100,step.probability+d));break;
                    case 7:reducer.setPage(layout.pattern);return;
                    default:return;
                }
            }
            else if(action->padChanged && action->velocity>0 && isPositiveAndBelow(action->pad-1,8))
            {
                index=(lineStep/8)*8+action->pad-1;if(index>=lane->stepCount)return;
                const auto step=safeAt(lane->steps,index);lineStep=index;
                if(reducer.padBank()==0)fields.set("active",!step.active);
                else if(reducer.padBank()==1)fields.set("accent",!step.accent);
                else if(reducer.padBank()==2)fields.set("slide",!step.slide);
                else return;
            }
            else return;
            fields.set("cmd","setStep");fields.set("patternId",pattern->patternId);fields.set("laneId",lane->laneId);fields.set("index",index);
            service.handleCommand(command);
        }
        else if (reducer.page() >= layout.drums && reducer.page() <= layout.pattern)
        {
            if (encoderMoved && action->encoderSlot == 7)
            {
                reducer.setPage (clampTo (layout.drums,layout.pattern,reducer.page() + (action->encoderDelta > 0 ? 1 : -1)));
                return;
            }
            const auto* pattern = performance.findPattern (service.buildPatternId);
            if (!pattern) return;
            std::vector<const perf::Lane*> drums;
            for (const auto& lane : pattern->lanes)
                if (lane.type == perf::LaneType::drum) drums.push_back (&lane);
            cv::Value command (cv::Object {});
            auto& fields = command.asObject();
            fields.set ("patternId",pattern->patternId);
            if (reducer.page() == layout.pattern && encoderMoved && action->encoderSlot == 0)
            {
                for (int i=0;i<(int) performance.patterns.size();++i)
                    if (performance.patterns[i].patternId == pattern->patternId)
                    {
                        service.buildPatternId = performance.patterns[(size_t) (clampTo(0,(int) performance.patterns.size()-1,i + action->encoderDelta))].patternId;
                        drumBank = drumIndex = 0;
                        break;
                    }
                return;
            }
            if(reducer.page()==layout.drums && encoderMoved && action->encoderSlot>=2 && action->encoderSlot<=6 && !drums.empty())
            {
                const auto* lane=drums[std::min(drumIndex,(int) drums.size()-1)];
                drumStep=clampTo(0,lane->stepCount-1,drumStep);
                const auto step=safeAt(lane->steps,drumStep);const int d=action->encoderDelta;
                fields.set("cmd","setStep");fields.set("index",drumStep);fields.set("laneId",lane->laneId);
                if(action->encoderSlot==2)fields.set("velocity",step.velocity+d);
                if(action->encoderSlot==3)fields.set("probability",step.probability+d);
                if(action->encoderSlot==4)fields.set("ratchets",step.ratchets+d);
                if(action->encoderSlot==5)fields.set("microtiming",step.microtiming+d*.01);
                if(action->encoderSlot==6)fields.set("every",step.conditionEvery+d);
            }
            else if(reducer.page()==layout.pattern && encoderMoved && action->encoderSlot==3)
            {fields.set("cmd","setPatternOptions");fields.set("swing",pattern->swing+action->encoderDelta*.01);}
            else if(reducer.page()==layout.pattern && action->padChanged && action->velocity>0 && action->pad>=1 && action->pad<=7)
            {
                const perf::Clip* clip=nullptr;
                for(const auto& row:performance.clips)if(row.patternId==pattern->patternId){clip=&row;break;}
                if(action->pad<=4)
                {
                    const auto label=txt::charToString((std::uint32_t)('A'+action->pad-1));
                    for(const auto& row:performance.patterns)if(! row.variationGroupId.empty() && row.variationGroupId==pattern->variationGroupId && row.variationLabel==label)
                    {service.buildPatternId=row.patternId;break;}
                    return;
                }
                if(action->pad==6 && !drums.empty())
                {
                    auto* l=drums[std::min(drumIndex,(int) drums.size()-1)];
                    fields.set("cmd","euclidFill");fields.set("laneId",l->laneId);
                    fields.set("pulses",std::max(1,l->euclidPulses));fields.set("rotation",l->euclidRotation);
                }
                else if(clip)
                {
                    fields.set("clipId",clip->clipId);
                    if(action->pad==5){fields.set("cmd","setPerformanceFill");fields.set("active",true);heldBuildFill=clip->clipId;}
                    else fields.set("cmd","launchClip");
                }
            }
            else if(reducer.page()==layout.kit && encoderMoved && action->encoderSlot>=3 && action->encoderSlot<=6)
            {
                fields.set("cmd","setPatternOptions");
                const int d=action->encoderDelta;
                if(action->encoderSlot==3){const std::vector<std::string> modes{"play","repeat","strength","pitch","mute","erase","liveMute"};fields.set("kitMode",modes[clampTo(0,(int) modes.size()-1,indexIn (modes, pattern->kitMode)+d)]);}
                if(action->encoderSlot==4){const std::vector<int> rates{2,3,4,6,8,12};fields.set("kitRate",rates[clampTo(0,5,indexIn (rates, pattern->kitRate)+d)]);}
                if(action->encoderSlot==5)fields.set("kitFull",d>0);
                if(action->encoderSlot==6)fields.set("kitDrum",clampTo(0,std::max(0,(int) drums.size()-1),pattern->kitDrum+d));
            }
            else if (encoderMoved && action->encoderSlot == 2)
            {
                fields.set ("cmd","setPatternEnergy");
                fields.set ("energy",pattern->energy + action->encoderDelta);
            }
            else if(reducer.page()==layout.pattern && action->padChanged && action->pad==8 && action->velocity>0)
                fields.set("cmd","doubleBuildPattern");
            else if (drums.empty()) return;
            else if (encoderMoved && action->encoderSlot == 0)
            {
                drumIndex = clampTo(0,(int) drums.size()-1,drumIndex + action->encoderDelta);
                drumBank = 0; return;
            }
            else if (encoderMoved && action->encoderSlot == 1)
            {
                auto* lane = drums[std::min(drumIndex,(int) drums.size()-1)];
                const int bankSize = reducer.page()==layout.kit ? hostCount (drums.size()) : lane->stepCount;
                drumBank = clampTo(0,(bankSize-1)/8,drumBank + action->encoderDelta); return;
            }
            else if (action->padChanged && action->velocity>0 && isPositiveAndBelow(action->pad-1,8))
            {
                const int index = drumBank*8 + action->pad-1;
                if (reducer.page() == layout.kit)
                {
                    fields.set ("cmd","kitPad"); fields.set ("key","ctrl-kit-"+txt::of(action->pad)); fields.set ("pad",index); fields.set ("velocity",action->velocity);
                }
                else if (reducer.page() == layout.drums)
                {
                    auto* lane = drums[std::min(drumIndex,(int) drums.size()-1)];
                    if (index >= lane->stepCount) return;
                    drumStep=index;
                    fields.set ("cmd","toggleStep"); fields.set ("laneId",lane->laneId); fields.set ("index",index);
                }
                else return;
            }
            else return;
            service.handleCommand (command);
        }
        else if (reducer.page()==layout.chain)
        {
            if (encoderMoved) editChain(action->encoderSlot,action->encoderDelta);
            else if(action->padChanged && action->velocity>0 && isPositiveAndBelow(action->pad-1,8))
                editChain(0,0,action->pad-1);
        }
        else if (reducer.page() == layout.lineCheck)
        {
            cv::Value payload (cv::Object {}); auto* request = &payload.asObject();
            request->set("cmd","lineCheckAction");
            if (action->encoderMoved && action->encoderSlot==0)
            {
                request->set("action","select");
                request->set("index",service.getLineCheck().index+action->encoderDelta);
            }
            else if (action->padChanged && action->velocity>0)
            {
                static const char* actions[]{"ok","ident","skip","retry","close"};
                if (action->pad<1 || action->pad>5) return;
                request->set("action",actions[action->pad-1]);
                if (action->pad==5) reducer.setPage(clampTo(0,layout.count-1,lineCheckReturnPage));
            }
            else return;
            service.handleCommand(payload);
        }
        else if (reducer.page() == layout.practice)
        {
            const auto& practice = service.getPracticeSession();
            const auto opts = practice.preferences();
            cv::Object request;
            request.set ("cmd", "setPracticeOptions");
            if (action->encoderMoved && isPositiveAndBelow (action->encoderSlot, 5))
            {
                constexpr const char* keys[] {"tempo","first","last","countIn","rigLevel"};
                const auto key = keys[action->encoderSlot];
                request.set (key, intOf (prop (opts, key)) + action->encoderDelta);
            }
            else if (action->padChanged && action->velocity > 0)
            {
                switch (action->pad)
                {
                    case 1: request.set ("cmd", practice.isPlaying() ? "practiceStop" : "practicePlay"); break;
                    case 2: request.set ("cmd", "practicePlay"); request.set ("bar", boolOf (prop (opts, "loop")) ? intOf (prop (opts, "first")) : 0); break;
                    case 3: request.set ("wait", ! boolOf (prop (opts, "wait"))); break;
                    case 4: request.set ("loop", ! boolOf (prop (opts, "loop"))); break;
                    case 5: request.set ("hands", "left"); break;
                    case 6: request.set ("hands", "right"); break;
                    case 7: request.set ("hands", "both"); break;
                    case 8: reducer.setPage (clampTo (0,layout.count-1,practiceReturnPage)); return;
                    default: return;
                }
            }
            else return;
            service.handleCommand (cv::Value (std::move (request)));
        }
        else if (reducer.page() == layout.soundcheck)
        {
            // E1 walks the setlist. E8 checks it again, through the command surface so the
            // edition and the stage lock see it as they see the app's Check button; a turn is
            // many detents, so it checks once a second at most.
            if (action->encoderMoved && action->encoderSlot == 0)
                soundcheckSong = clampTo (0, std::max (0, (int) performance.setlist.items.size() - 1),
                                               soundcheckSong + action->encoderDelta);
            else if (action->encoderMoved && action->encoderSlot == 7 && options.now() - lastCheckMs >= 1000.0)
            {
                lastCheckMs = options.now();
                cv::Object payloadObject; auto* payload = &payloadObject;
                payload->set ("cmd", "checkSetlistSoundcheck");
                service.handleCommand (cv::Value (*payload));
            }
        }
        else if (reducer.page() == layout.changes)
        {
            // E1 listens between the save and now, E2 picks a change, E3 puts it back (one at a
            // time, a turn being many detents) or the other way takes the last one back, E4 walks
            // back through the saves. Putting back is setParameter, as the app's own knob is.
            const auto& rows = changesRead.changed;
            if (action->encoderMoved && action->encoderSlot == 0 && changesRead.problem.empty())
            {
                changesListen = clampTo (0.0f, 1.0f, changesListen + 0.1f * (float) action->encoderDelta);
                if (changesListen > 0.95f)
                    changesListen = 1.0f;
                service.surfaceChangesListen (changesBack, changesListen);
                changesStale = true;
            }
            else if (action->encoderMoved && action->encoderSlot == 1)
                changesSelected = clampTo (0, std::max (0, (int) rows.size() - 1), changesSelected + action->encoderDelta);
            else if (action->encoderMoved && action->encoderSlot == 2 && options.now() - changesPutBackMs >= 400.0)
            {
                const auto setParameter = [this] (const std::string& id, float value)
                {
                    cv::Object payloadObject; auto* payload = &payloadObject;
                    payload->set ("cmd", "setParameter");
                    payload->set ("partId", changesRead.partId);
                    payload->set ("id", id);
                    payload->set ("value", value);
                    service.handleCommand (cv::Value (*payload));
                };
                changesPutBackMs = options.now();
                changesListen = 1.0f;   // setParameter puts back what listening changed first
                if (action->encoderDelta > 0 && isPositiveAndBelow (changesSelected, rows.size()))
                {
                    const auto& row = rows[changesSelected];
                    changesPutBack.emplace_back (row.id, row.now);
                    setParameter (row.id, row.saved);
                }
                else if (action->encoderDelta < 0 && ! changesPutBack.empty())
                {
                    const auto [id, value] = changesPutBack.back();
                    changesPutBack.pop_back();
                    setParameter (id, value);
                }
                changesStale = true;
            }
            else if (action->encoderMoved && action->encoderSlot == 3)
            {
                const auto back = clampTo (0, std::max (0, changesRead.saves - 1), changesBack + action->encoderDelta);
                if (back != changesBack)
                {
                    service.surfaceChangesListen (changesBack, 1.0f);
                    changesListen = 1.0f;
                    changesBack = back;
                    changesSelected = 0;
                    changesStale = true;
                }
            }
        }
        else if (reducer.page() == layout.cue)
        {
            // E1 picks a song to go to; pad 1 goes there, through setlistGo as the app's Go does,
            // so the edition sees it. Shift + Page still steps the set from any page.
            const auto& setlist = performance.setlist;
            if (action->encoderMoved && action->encoderSlot == 0 && ! setlist.items.empty())
            {
                // From the song on stage, or from before the first when the set has not started,
                // so the first detent picks song 1.
                const auto from = cuePicked >= 0 ? cuePicked : setlist.currentIndex;
                cuePicked = clampTo (0, (int) setlist.items.size() - 1, from + action->encoderDelta);
                if (cuePicked == setlist.currentIndex)
                    cuePicked = -1;
            }
            else if (action->padChanged && action->pad == 1 && action->velocity > 0 && cuePicked >= 0)
            {
                cv::Object payloadObject; auto* payload = &payloadObject;
                payload->set ("cmd", "setlistGo");
                payload->set ("index", cuePicked);
                cuePicked = cueSection = -1;
                service.handleCommand (cv::Value (*payload));
            }
            // E2 picks a section and pad 2 goes there when this one ends, or at the next bar when
            // pressed again. Pad 3 stays in this one. Pads 4-8 take a track by hand, or give it back.
            else if (action->encoderMoved && action->encoderSlot == 1)
            {
                const auto read = service.surfaceCue();
                if (! read.sections.empty())
                    cueSection = clampTo (0, (int) read.sections.size() - 1,
                                          (cueSection >= 0 ? cueSection : read.playingSection) + action->encoderDelta);
            }
            else if (action->padChanged && action->velocity > 0 && action->pad >= 2)
            {
                const auto read = service.surfaceCue();
                cv::Object payload;
                if (action->pad == 2 && cueSection >= 0)
                {
                    payload.set ("cmd", "goToSection");
                    payload.set ("index", cueSection);
                }
                else if (action->pad == 3 && read.playingSection >= 0)
                    payload.set ("cmd", "stayInSection");
                else if (const auto at = action->pad - 4; at >= 0 && at < (int) read.tracks.size())
                {
                    payload.set ("cmd", "setTrackByHand");
                    payload.set ("trackId", read.tracks[(size_t) at].trackId);
                    payload.set ("on", ! read.tracks[(size_t) at].byHand);
                }
                if (hasProp (&payload, "cmd")) service.handleCommand (cv::Value (std::move (payload)));
            }
        }
        else if (reducer.page() == layout.discover)
        {
            // E1 picks, E2 reaches further down the list (eight at a time: further from what you
            // load), E3 keeps it to one kind, E4 keeps the sound as a favourite (clockwise) or
            // lets it go. A pad auditions the row under it. Through the command surface, as the
            // Sounds page sends them.
            const auto& sounds = discoverRead.sounds;
            const auto last = std::max (0, (int) sounds.size() - 1);
            if (action->encoderMoved && action->encoderSlot == 0)
                discoverSelected = clampTo (0, last, discoverSelected + action->encoderDelta);
            else if (action->encoderMoved && action->encoderSlot == 1)
                discoverSelected = clampTo (0, last, discoverSelected + kDiscoverRows * action->encoderDelta);
            else if (action->encoderMoved && action->encoderSlot == 2)
            {
                const auto& kinds = discoverRead.kinds;
                const auto at = clampTo (0, (int) kinds.size(), indexIn (kinds, discoverKind) + 1 + action->encoderDelta);
                const auto kind = at == 0 ? std::string() : kinds[at - 1];
                if (kind != discoverKind)
                {
                    discoverKind = kind;
                    discoverSelected = 0;
                    discoverStale = true;
                }
            }
            else if (action->encoderMoved && action->encoderSlot == 3 && discoverSelected < (int) sounds.size())
            {
                const auto keep = action->encoderDelta > 0;
                if (sounds[discoverSelected].kept != keep)
                {
                    cv::Object payloadObject; auto* payload = &payloadObject;
                    payload->set ("cmd", "setLibraryUserMetadata");
                    payload->set ("recordId", sounds[discoverSelected].recordId);
                    payload->set ("favourite", keep);
                    service.handleCommand (cv::Value (*payload));
                    discoverRead.sounds[discoverSelected].kept = keep;   // until the next read
                    discoverStale = true;
                }
            }
            else if (action->padChanged && action->pad >= 1 && action->velocity > 0)
            {
                const auto row = discoverFirstRow (hostCount (sounds.size()), discoverSelected) + action->pad - 1;
                if (row < (int) sounds.size())
                {
                    cv::Object payloadObject; auto* payload = &payloadObject;
                    payload->set ("cmd", "auditionRecord");
                    payload->set ("recordId", sounds[row].recordId);
                    service.handleCommand (cv::Value (*payload));
                }
            }
        }
        else if (reducer.page() == layout.eq)
        {
            if (action->encoderMoved)
            {
                const int slot = action->encoderSlot, delta = action->encoderDelta;
                auto settings = service.getRackHost().getPerformance().masterEq;
                if (settings.graphic)
                {
                    if (graphicPresetCursor<0 && isPositiveAndBelow(slot,std::min(8,settings.bandCount)))
                    {
                        graphicBand=slot;
                        const int index=settings.bank*8+slot;
                        setGraphicGain(index,settings.graphicGain[index]+delta*0.5f);
                    }
                }
                else if (slot == 0) eqBand = clampTo (0, 3, eqBand + delta);
                else
                {
                    if (slot == 1) settings.frequency[eqBand] = clampTo (20.0f, 20000.0f, settings.frequency[eqBand] * std::pow (2.0f, delta / 24.0f));
                    if (slot == 2) settings.gain[eqBand] = clampTo (-18.0f, 18.0f, settings.gain[eqBand] + delta * 0.5f);
                    if (slot == 3) settings.q[eqBand] = clampTo (0.2f, 10.0f, settings.q[eqBand] + delta * 0.05f);
                    if (slot == 4) settings.output = clampTo (-24.0f, 12.0f, settings.output + delta * 0.5f);
                    if (slot == 5) settings.enabled = delta > 0;
                    if (slot >= 1 && slot <= 5)
                    {
                        auto command = settings.toVar();
                        command.asObject().set ("cmd", "setMasterEq");
                        service.handleCommand (command);
                    }
                }
            }
        }
        else if (reducer.page() == layout.live)
        {
            // E1 picks the step, E2-E5 turn its velocity, octave, ratchets and chance, E6-E8 the
            // arp's gate, rate and mode; screen button N turns step N of the half the cursor is in on or off.
            // Shift-click on screen button N ends the lane at that step instead, so it loops over fewer than sixteen:
            // a pad alone can only rest a step, which is not a shorter pattern (the owner at the
            // keyboard, 2026-10-08, wanting four steps round and round).
            if (action->encoderMoved && action->encoderSlot == 0)
            {
                liveCursor = clampTo (0, kLiveSteps - 1, liveCursor + action->encoderDelta);
                octaveDetents = 0;
            }
            else if (action->encoderMoved && action->encoderSlot >= 1 && action->encoderSlot <= 7)
                liveTurns[(std::size_t) action->encoderSlot] += action->encoderDelta;
            else if (action->padChanged && action->pad >= 1 && action->pad <= 8 && action->velocity > 0)
            {
                const auto step = (liveCursor < 8 ? 0 : 8) + action->pad;   // counted from 1
                if (action->shiftHeld) liveEnd = step;
                else                   livePad = step - 1;
            }
        }
        else if (reducer.page() == layout.meters)
        {
            if (! finderTarget.empty()) return;
            if (! deskChannel.empty() && handleDeskChannel (*action)) return;
            if (action->encoderMoved && isPositiveAndBelow (action->encoderSlot, 8))
            {
                meterTurns[(size_t) action->encoderSlot] += action->encoderDelta;
                metersTouched = action->encoderSlot;
            }
            else if (action->padChanged && action->velocity > 0 && isPositiveAndBelow (action->pad - 1,8))
            {
                if (! deskMix.empty())
                {
                    if (action->pad == 8) chooseMonitorMix ({});
                    else if (action->pad <= 6)
                    {
                        int index=0, current=0;
                        for (const auto& ret : performance.returns)
                            if (ret.outputPair>0) { if (ret.returnId==deskMix) current=index; ++index; }
                        index=0;
                        for (const auto& ret : performance.returns)
                            if (ret.outputPair>0 && index++ == (current/6)*6+action->pad-1)
                            { chooseMonitorMix (ret.returnId); break; }
                    }
                    return;
                }

            }
        }
        else if (reducer.page() == layout.layers)
        {
            if (action->encoderMoved && action->encoderSlot == 0)
            {
                layersLearnPad = 0;
                layersPart = clampTo (0, std::max (0, (int) performance.parts.size() - 1), layersPart + action->encoderDelta);
            }
            else if (action->encoderMoved && action->encoderSlot >= 1 && action->encoderSlot < 8)
                zoneTurns[(std::size_t) action->encoderSlot] += action->encoderDelta;
            else if (action->padChanged && layersPart >= 0 && layersPart < (int) performance.parts.size())
            {
                const auto& part = performance.parts[layersPart];
                if (action->pad >= 1 && action->pad <= 4)
                {
                    if (action->velocity > 0)
                    {
                        layersLearnPad = action->pad;
                        layersLearnSerial = service.getRackHost().lastLayerNote().serial;
                        layersLearnPart = part.partId;
                    }
                    else if (action->pad == layersLearnPad)
                    {
                        captureLayerBoundary();
                        layersLearnPad = 0;
                    }
                }
                else if (action->pad == 5 && action->velocity > 0)
                {
                    cv::Object commandObject; auto* command = &commandObject;
                    command->set ("cmd", "setPartMixer");
                    command->set ("partId", part.partId);
                    command->set ("mute", !part.mute);
                    service.handleCommand (cv::Value (*command));
                }
                else if (action->pad == 8 && action->velocity > 0)
                {
                    int target = 0;
                    for (int i = 0; i < controlPages; ++i)
                        if (performance.pages[i].pageId == lastControlPage) target = i;
                    reducer.setPage (target);
                }
            }
        }
        else if (controlPages > 0 && reducer.page() < controlPages && action->encoderMoved)
        {
            const auto& page = performance.pages[(size_t) (reducer.page())];
            service.nudgeControlSlot (page.pageId,
                                      "s" + txt::of (action->encoderSlot + 1),
                                      action->encoderDelta);
        }
        else if (controlPages > 0 && reducer.page() < controlPages
                 && action->padChanged && action->pad >= 1)
        {
            // Pad N drives whatever pad N is playing on its active layer — by number, the way
            // the encoders drive their slots, so a pad needs no learning to work.
            // A pad with nothing on it plays the Chords pads, in the keyboard's own bank.
            service.pressSurfacePad (performance.pages[(size_t) (reducer.page())].pageId,
                                     action->pad, action->velocity > 0, action->velocity,
                                     reducer.padBank());
        }
    };

    for (const auto& message : service.consumeVirtualSurfaceInput())
        handle (message.data(), message.size(), false);

    if (fromHardware)
    {
        for (const auto& message : startupControls)
            handle (message.data(), message.size(), true);
        startupControls.clear();
        for (auto message = endpoints->dequeueInput(); message; message = endpoints->dequeueInput())
            handle (message->data(), message->size(), true);
    }

    if (reducer.page() == layout.layers && layersPart >= 0 && layersPart < (int) performance.parts.size()
        && (zoneTurns[6] || zoneTurns[7]))
    {
        const auto id = performance.parts[layersPart].partId;
        int membership = 0;
        float fade = 0;
        for (int i = 0; i < (int) performance.layerGroups.size(); ++i)
            for (const auto& member : performance.layerGroups[i].members)
                if (member.partId == id) { membership = i + 1; fade = member.crossfade; }
        const int next = clampTo (0, (int) performance.layerGroups.size(), membership + zoneTurns[7]);
        cv::Object commandObject; auto* command = &commandObject;
        const cv::Value message (command);
        command->set ("partId", id);
        command->set ("layerGroupId", next ? performance.layerGroups[next-1].layerGroupId : std::string());
        if (next != membership)
        {
            command->set ("cmd", "movePartLayerGroup");
            service.handleCommand (message);
        }
        else if (membership && zoneTurns[6])
        {
            command->set ("cmd", "setLayerMember");
            command->set ("crossfade", clampTo (0.0f, .5f, fade + zoneTurns[6] / 127.0f));
            service.handleCommand (message);
        }
    }
    if (reducer.page() == layout.layers && layersPart >= 0 && layersPart < (int) performance.parts.size()
        && std::any_of (zoneTurns.begin()+1, zoneTurns.begin()+6, [] (int turn) { return turn != 0; }))
    {
        // Through the command surface, as the app's zone editor sends it: the stage lock refuses
        // it there, and the rack is saved there.
        const auto& part = performance.parts[layersPart];
        auto rules = part.midi;
        rules.keyLow = clampTo (0, rules.keyHigh, rules.keyLow + zoneTurns[1]);
        rules.keyHigh = clampTo (rules.keyLow, 127, rules.keyHigh + zoneTurns[2]);
        rules.transpose = clampTo (-48, 48, rules.transpose + zoneTurns[3]);
        rules.velocityLow = clampTo (1, rules.velocityHigh, rules.velocityLow + zoneTurns[4]);
        rules.velocityHigh = clampTo (rules.velocityLow, 127, rules.velocityHigh + zoneTurns[5]);
        cv::Object payloadObject; auto* payload = &payloadObject;
        payload->set ("cmd", "setPartMidiRules");
        payload->set ("partId", part.partId);
        payload->set ("keyLow", rules.keyLow);
        payload->set ("keyHigh", rules.keyHigh);
        payload->set ("transpose", rules.transpose);
        payload->set ("velocityLow", rules.velocityLow);
        payload->set ("velocityHigh", rules.velocityHigh);
        service.handleCommand (cv::Value (*payload));
    }

    if (reducer.page() == layout.live
        && (livePad >= 0 || liveEnd > 0 || std::any_of (liveTurns.begin(), liveTurns.end(), [] (int turn) { return turn != 0; })))
        applyLiveTurns (liveTurns, livePad, liveEnd);

    if (reducer.page() == layout.meters && std::any_of (meterTurns.begin(), meterTurns.end(), [] (int d){ return d != 0; }))
    {
        const auto banks = host::deskBanks (performance,deskMix);
        const auto& bank = banks[(size_t) clampTo (0, (int) banks.size()-1, visibleDeskBank())];
        for (size_t slot = 0; slot < bank.strips.size(); ++slot)
        {
            const auto& row = bank.strips[slot];
            if (!meterTurns[slot] || row.kind != host::DeskStrip::Kind::part) continue;
            cv::Object commandObject; auto* command = &commandObject;
            command->set ("cmd", deskMix.empty() ? "setPartMixer" : "setMonitorPan");
            if (! deskMix.empty()) command->set ("returnId", deskMix);
            command->set ("partId", row.id);
            command->set ("pan", clampTo (-1.0f, 1.0f, row.pan + 0.02f * meterTurns[slot]));
            service.handleCommand (cv::Value (*command));
        }
    }

    // A held button steps its pad to the next layer once it has been held long enough. The
    // buttons sit one above each pad and are numbered as the pads are, 1..8.
    if (controlPages > 0 && reducer.page() < controlPages)
    {
        const auto pageId = performance.pages[(size_t) (reducer.page())].pageId;
        const auto now = options.now();
        for (std::size_t slot = 0; slot < switchDownAt.size(); ++slot)
            if (switchDownAt[slot] >= 0.0 && ! switchFired[slot]
                && now - switchDownAt[slot] >= longPressMs)
            {
                switchFired[slot] = true;
                service.cyclePadLayer (pageId, (int) slot + 1);
            }
    }
}

int Ctrl49SurfaceBroker::livePart() const
{
    const auto& performance = service.getRackHost().getPerformance();
    for (int i = 0; i < (int) performance.parts.size(); ++i)
        if (performance.parts[i].partId == performance.focusedPartId)
            return i;
    return performance.parts.empty() ? -1 : 0;
}

namespace
{
    // The arp's step lane as LIVE edits it: every row the length of the longest (the engine
    // cycles each on its own length, so a shorter row is read cyclically), or sixteen plain
    // steps when nothing is drawn yet.
    std::vector<LiveStep> liveLaneOf (const perf::ArpSettings& arp)
    {
        const auto length = std::max ({(int) arp.velocityPattern.size(), (int) arp.octavePattern.size(), (int) arp.ratchetPattern.size(),
                                        (int) std::max (arp.chancePattern.size(), arp.tiePattern.size())});
        const auto at = [] (const std::vector<int>& row, int i, int fallback)
        {
            return row.empty() ? fallback : row[i % row.size()];
        };
        std::vector<LiveStep> steps;
        for (int i = 0; i < (length > 0 ? length : kLiveSteps); ++i)
            steps.push_back ({ at (arp.velocityPattern, i, 100), at (arp.octavePattern, i, 0),
                               at (arp.ratchetPattern, i, 1), at (arp.chancePattern, i, 100),
                               at (arp.tiePattern, i, 0) != 0 });
        return steps;
    }
} // namespace

void Ctrl49SurfaceBroker::applyLiveTurns (const std::array<int, 8>& turns, int padToggled, int endAtStep)
{
    const auto index = livePart();
    if (index < 0)
        return;
    const auto& part = service.getRackHost().getPerformance().parts[index];
    const auto& arp = part.arp;
    cv::Object payloadObject; auto* payload = &payloadObject;
    payload->set ("cmd", "setPartArp");
    payload->set ("partId", part.partId);

    // The step edits: the whole lane, so a lane drawn here is one the app's editor shows as it is.
    const bool stepEdit = padToggled >= 0 || endAtStep > 0 || turns[1] != 0 || turns[2] != 0 || turns[3] != 0 || turns[4] != 0;
    if (stepEdit)
    {
        auto steps = liveLaneOf (arp);
        // The lane ends where it was told to. A longer one goes on as it was already sounding:
        // the engine reads a lane round and round, so the steps added are the ones it was playing
        // there anyway.
        if (endAtStep > 0)
        {
            const auto was = steps;
            steps.resize ((std::size_t) clampTo (1, kLiveSteps, endAtStep));
            for (auto i = was.size(); i < steps.size(); ++i)
                steps[i] = was[i % was.size()];
        }
        if (padToggled >= 0 && padToggled < (int) steps.size())
        {
            auto& step = steps[(std::size_t) padToggled];
            step.velocity = step.velocity > 0 ? 0 : 100;
        }
        if (isPositiveAndBelow (liveCursor, (int) steps.size()))
        {
            auto& step = steps[(std::size_t) liveCursor];
            step.velocity = clampTo (0, 127, step.velocity + 4 * turns[1]);
            if (octavePart != part.partId || octaveStep != liveCursor)
            {
                octaveDetents = 0;
                octavePart = part.partId;
                octaveStep = liveCursor;
            }
            if (turns[2] * octaveDetents < 0) octaveDetents = 0;
            octaveDetents += turns[2];
            const auto octaves = octaveDetents / 4;
            octaveDetents %= 4;
            step.octave = clampTo (-10, 10, step.octave + octaves);
            step.ratchet = clampTo (1, 4, step.ratchet + turns[3]);
            step.chance = clampTo (0, 100, step.chance + 5 * turns[4]);
        }
        std::vector<cv::Value> velocity, octave, ratchet, chance, tie;
        for (const auto& step : steps)
        {
            velocity.push_back (step.velocity);
            octave.push_back (step.octave);
            ratchet.push_back (step.ratchet);
            chance.push_back (step.chance);
            tie.push_back (step.tie ? 1 : 0);
        }
        payload->set ("velocityPattern", velocity);
        payload->set ("octavePattern", octave);
        payload->set ("ratchetPattern", ratchet);
        payload->set ("chancePattern", chance);
        payload->set ("tiePattern", tie);
    }
    if (turns[5] != 0)
        payload->set ("gate", clampTo (0.05, 1.0, (double) arp.gate + 0.05 * turns[5]));
    if (turns[6] != 0)
        payload->set ("stepsPerBeat", liveNextRate (arp.stepsPerBeat, turns[6]));
    if (turns[7] != 0)
    {
        const auto mode = liveNextMode (arp.enabled ? (int) arp.mode : -1, turns[7]);
        payload->set ("enabled", mode >= 0);
        if (mode >= 0)
            payload->set ("mode", std::string (perf::ArpSettings::modeName ((perf::ArpSettings::Mode) mode)));
    }
    service.handleCommand (cv::Value (*payload));
}

void Ctrl49SurfaceBroker::forgetPadState()
{
    switchDownAt.fill (-1.0);
    switchFired.fill (false);
    paintedPads.fill (-1);
    redLights.fill(-1);
    greenLights.fill(-1);
    yellowLights.fill(-1);
    blueLights.fill (-1);
    switchLights.fill (-1);
}

bool Ctrl49SurfaceBroker::onMainDesk() const
{
    return reducer.page() == pages().meters && chooserGroup < 0 && deskMix.empty()
        && deskChannel.empty() && finderTarget.empty();
}

void Ctrl49SurfaceBroker::paintSwitches()
{
    if (session == nullptr)
        return;
    // While Time Division is held the keyboard lights the division on these; what was sent is
    // no longer what shows, so everything is sent again once it is let go.
    if (reducer.timeDivisionHeld())
    {
        switchesHeldByDivision = true;
        return;
    }
    if (std::exchange (switchesHeldByDivision, false))
        switchLights.fill (-1);

    const auto& performance = service.getRackHost().getPerformance();
    const auto page = reducer.page();
    const bool onControlPage = page < pages().control && page < (int) performance.pages.size();
    const auto pageId = onControlPage ? performance.pages[page].pageId : std::string();
    for (int index = 1; index <= 8; ++index)
    {
        // Off every other page, a switch the control page lit is put out; one never lit is
        // left to the keyboard.
        auto& sent = switchLights[(std::size_t) (index - 1)];
        const int level = onControlPage ? service.switchLight (pageId, index) : (sent > 0 ? (int) kSwitchLightNone : sent);
        if (level < 0 || level == sent)
            continue;
        try
        {
            session->setLedLevel (kLedSwitchFirst + index - 1, level);
            sent = level;
        }
        catch (const std::exception&)
        {
            return;   // not ready yet: tried again on the next tick
        }
    }
}

int Ctrl49SurfaceBroker::cuePadLight (int pad) const
{
    constexpr int go = 0xFFA500, plays = 0x10A040, rests = 0x06200E;
    if (pad == 1) return cuePicked >= 0 ? go : 0;
    if (pad == 2) return cueSection >= 0 ? go : 0;
    if (pad == 3) return cueRead.staying ? go : 0;
    if (const auto at = (size_t) pad - 4; at < cueRead.tracks.size())
        return cueRead.tracks[at].byHand ? go : cueRead.tracks[at].plays ? plays : rests;
    return 0;
}

void Ctrl49SurfaceBroker::paintPads()
{
    if (session == nullptr)
        return;

    // On a control page each pad shows its active layer and its state (padLight). The performance
    // and browse pages keep the stock orange they have always had here, because they give the
    // pads meanings of their own. On LAYERS and SOUNDCHECK the pads do nothing, so they are dark;
    // on DISCOVER a pad is lit while there is a row beside it to audition, and on CUE pad 1 is lit
    // while E1 has picked a song for it to go to.
    const auto& performance = service.getRackHost().getPerformance();
    const auto page = reducer.page();
    const auto layout = pages();
    if (page == layout.cue) cueRead = service.surfaceCue();
    const auto onControlPage = page < layout.control;
    const auto discoverRows = std::min (kDiscoverRows, (int) discoverRead.sounds.size()
                                                         - discoverFirstRow (hostCount (discoverRead.sounds.size()), discoverSelected));
    // Only the blue strip buttons mirror the selected half of the LIVE lane.
    std::vector<LiveStep> liveSteps;
    if (page == layout.live && livePart() >= 0)
        liveSteps = liveLaneOf (performance.parts[(size_t) (livePart())].arp);
    const auto padPage = onControlPage ? performance.pages[page].pageId : rackPadPage();
    const bool mainDesk = onMainDesk();
    const bool paintBlue = (mainDesk || page == layout.live) && service.mackieSectionEnabled() && endpoints->setBlueButtonLight;
    if (! paintBlue) blueLights.fill (-1);
    const bool paintYellow = mainDesk && service.mackieSectionEnabled() && endpoints->setYellowButtonLight;
    if (!paintYellow) yellowLights.fill(-1);
    const bool paintRed = mainDesk && service.mackieSectionEnabled() && endpoints->setRedButtonLight;
    if (!paintRed) redLights.fill(-1);
    const bool paintGreen = mainDesk && service.mackieSectionEnabled() && endpoints->setGreenButtonLight;
    if (!paintGreen) greenLights.fill(-1);
    std::vector<host::DeskStrip> deskRows;
    if (page == layout.meters)
    {
        const auto banks = host::deskBanks (performance,deskMix);
        deskRows = banks[(size_t) clampTo (0,(int) banks.size()-1,visibleDeskBank())].strips;
    }
    std::vector<std::string> mixIds;
    if (page == layout.meters && ! deskMix.empty())
        for (const auto& ret : performance.returns) if (ret.outputPair>0) mixIds.push_back(ret.returnId);
    const auto deskLight = [&] (size_t slot)
    {
        if (! finderTarget.empty())
        {
            if (slot==7) return 0x404040;
            if (slot==0 && service.feedbackCandidateHz()>0) return 0x38ea70;
            if (slot==1 && service.getRackHost().feedbackNotch(finderTarget)>0) return 0xd08020;
            return 0;
        }
        if (!mixIds.empty())
        {
            const int selection=indexIn (mixIds, deskMix);
            if (slot==7) return 0x404040;
            if (slot==6) return service.getRackHost().talkbackMix()==deskMix ? 0xff3820 : 0x270807;
            if (slot>=6 || (selection/6)*6+(int)slot>=(int) mixIds.size()) return 0;
            return (int)slot==selection%6 ? 0x38ea70 : 0x07200e;
        }
        if (const auto* p = performance.findPart (deskChannel); p && page == layout.meters)
        {
            const auto& s = p->channelStrip;
            const bool on[] {s.highPass,s.gate,s.equalizer,s.compressor,containsIn(service.getRackHost().listenedStrips(),deskChannel)};
            return slot < 5 ? (on[slot] ? 0x36c9ed : 0x092431) : slot == 7 ? 0x404040 : 0;
        }
        return 0;
    };
    for (int pad = 1; pad <= 8; ++pad)
    {
        const auto liveStep = (liveCursor < 8 ? 0 : 8) + pad - 1;
        const bool stepOn = liveStep < (int) liveSteps.size() && liveSteps[(std::size_t) liveStep].velocity > 0;
        int buildLight=0;
        if(page==layout.drums || page==layout.kit)
            if(const auto* pattern=performance.findPattern(service.buildPatternId))
            {
                std::vector<const perf::Lane*> drums;
                for(const auto& lane:pattern->lanes)if(lane.type==perf::LaneType::drum)drums.push_back(&lane);
                const int index=drumBank*8+pad-1;
                const bool spread=pattern->kitMode=="strength" || pattern->kitMode=="pitch";
                if(page==layout.kit)
                {
                    if(const auto* lane=safeAt(drums,spread?pattern->kitDrum:index))buildLight=(lane->muted || service.buildLaneMuted(pattern->patternId,lane->laneId))?0x660f10:0x26a5cb;
                }
                else if(const auto* lane=safeAt(drums,drumIndex))
                    if(const auto* step=lane->findStep(index))buildLight=step->active?0x35bceb:0x08151b;
            }
        const auto rgb = (page==layout.drums || page==layout.kit) ? buildLight : (onControlPage || page == layout.live || mainDesk) ? service.padLight (padPage, pad, reducer.padBank())
                       : page == layout.meters ? deskLight ((size_t) pad-1)
                       : page == layout.layers || page == layout.soundcheck
                         || page == layout.changes ? 0
                       : page == layout.cue ? cuePadLight (pad)
                       : page == layout.discover ? (pad <= discoverRows ? 0xFFA500 : 0)
                                                 : 0xFFA500;
        auto& blue = blueLights[(std::size_t) (pad - 1)];
        const auto slot = (size_t)(pad-1);
        const bool blueOn = mainDesk ? slot < deskRows.size() && deskRows[slot].mute : stepOn;
        if (paintBlue && blue != int(blueOn) && endpoints->setBlueButtonLight(pad-1,blueOn))
            blue = int(blueOn);
        if (paintRed)
        {
            const bool enabled = slot < deskRows.size() && deskRows[slot].kind==host::DeskStrip::Kind::part && deskRows[slot].enabled;
            if (redLights[slot] != int(enabled) && endpoints->setRedButtonLight(pad-1,enabled))
                redLights[slot] = int(enabled);
        }
        if (paintGreen)
        {
            const bool listened = slot < deskRows.size() && containsIn(service.getRackHost().listenedStrips(),deskRows[slot].id);
            if (greenLights[slot] != int(listened) && endpoints->setGreenButtonLight(pad-1,listened))
                greenLights[slot] = int(listened);
        }
        if (paintYellow)
        {
            const bool solo = slot < deskRows.size() && deskRows[slot].solo;
            if (yellowLights[slot] != int(solo) && endpoints->setYellowButtonLight(pad-1,solo))
                yellowLights[slot] = int(solo);
        }
        auto& painted = paintedPads[(std::size_t) (pad - 1)];
        if (painted == rgb)
            continue;
        try
        {
            session->setPadRgb (pad, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
            painted = rgb;
        }
        catch (const std::exception&)
        {
            return;   // not ready yet: the next tick tries again, the cache still says unknown
        }
    }
}

void Ctrl49SurfaceBroker::emitScreen (const Bytes& labels, const Bytes& state,
                                      const std::string& stageCall, const Bytes& stage) const
{
    if (options.emit == nullptr)
        return;

    const auto toArray = [] (const Bytes& bytes)
    {
        std::vector<cv::Value> out;
        for (const auto b : bytes)
            out.push_back ((int) b);
        return cv::Value (out);
    };

    const auto layout = pages();
    cv::Object objObject; auto* obj = &objObject;
    obj->set ("labels", toArray (labels));
    obj->set ("values", toArray (state));
    // A stage page is one call with one payload (set_layers, set_check) instead of the two.
    obj->set ("call", std::string (stageCall));
    obj->set ("payload", toArray (stage));
    obj->set ("pageIndex", reducer.page());
    obj->set ("pageCount", layout.count);
    obj->set ("chooserGroup", chooserGroup);
    obj->set ("activeGroup", chooserGroup >= 0 ? chooserGroup : pageGroup (layout));
    obj->set ("pageKind", chooserGroup >= 0 ? "chooser" : reducer.page() == layout.eq ? "eq" : reducer.page() == layout.help ? "help" : reducer.page() == layout.rack          ? (browsingPartPresets ? "presets" : "rack")
                                : reducer.page() == layout.browse        ? "browse"
                                : reducer.page() == layout.performance   ? "performance"
                                : reducer.page() == layout.layers        ? "layers"
                                : reducer.page() == layout.meters        ? "meters"
                                : reducer.page() == layout.live          ? "live"
                                : reducer.page() == layout.chain         ? "chain"
                                : reducer.page() == layout.lineCheck     ? "lineCheck"
                                : reducer.page()==layout.groove ? "groove" : reducer.page()==layout.beatbox ? "beatbox" : reducer.page()==layout.steps ? "steps" : reducer.page()==layout.duck ? "duck" : reducer.page()==layout.samples ? "samples" : reducer.page()==layout.keys ? "keys" : reducer.page()==layout.energy ? "energy" : reducer.page() == layout.line ? "line" : reducer.page() == layout.drums ? "drums" : reducer.page() == layout.kit ? "kit" : reducer.page() == layout.pattern ? "pattern"
                                : reducer.page() == layout.practice      ? "practice"
                                : reducer.page() == layout.soundcheck    ? "soundcheck"
                                : reducer.page() == layout.discover      ? "discover"
                                : reducer.page() == layout.cue           ? "cue"
                                : reducer.page() == layout.changes       ? "changes"
                                                                         : "control");
    // Which control page it is, so the app can set a slot by typing its value.
    const auto& performance = service.getRackHost().getPerformance();
    obj->set ("pageId", reducer.page() < layout.control
                                  ? performance.pages[(size_t) (reducer.page())].pageId
                                  : std::string());
    // Whether the keyboard is showing this too, or only the app is.
    obj->set ("onKeyboard", currentState == State::connected);
    options.emit ("instrumentHostSurfaceScreen", cv::Value (*obj));
}

void Ctrl49SurfaceBroker::refreshDisplay (bool toHardware)
{
    const auto& performance = service.getRackHost().getPerformance();
    const auto layout = pages();
    const auto controlPages = layout.control;
    const auto performancePage = layout.performance;

    Bytes labels, state, stage;
    bool layoutMeters = false;      // a control page with meters on its screen is showing
    std::string stageCall;
    if (reducer.page()!=layout.lineCheck)
    {
        if (lineCheckPageOpen && lineCheckStartedOnScreen && service.getLineCheck().active)
        {
            cv::Object cmdObject; auto* cmd = &cmdObject;
            cmd->set("cmd","lineCheckAction");
            cmd->set("action","close");
            service.handleCommand(cv::Value (*cmd));
        }
        lineCheckStartedOnScreen=false;
        lineCheckPageOpen=false;
        lineCheckReturnPage=reducer.page();
    }
    else if (!lineCheckPageOpen)
    {
        lineCheckPageOpen=true;
        if (!service.getLineCheck().active)
        {
            lineCheckStartedOnScreen=true;
            cv::Object commandObject; auto* command = &commandObject;
            command->set("cmd","startLineCheck");
            service.handleCommand(cv::Value (*command));
        }
    }
    if (reducer.page() != layout.practice) practiceReturnPage = reducer.page();

    if (! finderTarget.empty() && (reducer.page()!=layout.meters || finderTarget!=service.feedbackFinderTarget()))
        closeFinder();
    if (! deskMix.empty())
    {
        const auto* mix = performance.findReturn (deskMix);
        if (reducer.page() != layout.meters || !mix || mix->outputPair <= 0) chooseMonitorMix ({});
    }
    if (reducer.page() != layout.meters || !performance.findPart (deskChannel)) deskChannel.clear();
    if (reducer.page() != layout.meters || chooserGroup >= 0 || !toHardware) deskTargets = {};
    const auto pickupRack = reducer.page()==layout.eq && performance.masterEq.graphic && chooserGroup<0 && toHardware
        ? performance.performanceId + "/" + txt::of(performance.masterEq.bandCount) + "/" + txt::of(performance.masterEq.bank) : std::string();
    if (pickupRack != graphicPickupRack)
    {
        graphicPickupRack=pickupRack;
        graphicPickup={};
        graphicPresetCursor=-1;
    }
    if (chooserGroup >= 0)
    {
        const auto rows = destinations (layout);
        RackSlotViews views {};
        const char* groups[] = { "A Controls", "B Rack", "C Play", "D Tools" };
        for (int i = 0; i < 5; ++i)
        {
            views[i].assigned = views[i].resolved = true;
            views[i].label = std::to_string (i) + "   -";
            for (const auto& d : rows)
                if (d.group == chooserGroup && d.shortcut == chooserBank * 5 + i)
                    views[i].label = std::to_string (i) + "   " + d.name;
        }
        views[6].assigned = views[6].resolved = true;
        views[6].label = "Left / Right: bank";
        auto title=std::string(groups[chooserGroup])+"   Bank "+std::to_string(chooserBank+1);
        if(chooserGroup==0)
            for(const auto& bank:performance.shortcutBanks)
                if(bank.index==chooserBank)
                    title="A"+std::to_string(bank.index+1)+"  "+performance.bankName(bank);
        stage = buildRackLabelPayload(title,views);
        stageCall = "set_help";
    }
    else if (reducer.page() == layout.rack && browsingPartPresets)
    {
        const auto* part = performance.findPart (presetPartId);
        const int total = part ? presetBrowser.size() : 0;
        const int presetCursor = presetBrowser.cursor;
        int number = 0;
        for (const auto& candidate : performance.parts)
        {
            ++number;
            if (candidate.partId == presetPartId) break;
        }
        const auto& path = presetBrowser.path;
        std::vector<std::string> breadcrumb;
        for (const auto& element : path)
            if (! element.empty()) breadcrumb.push_back (element);
        const auto title = part ? txt::paddedLeft (txt::of (number), '0', 2) + " "
                                  + (part->hardware ? part->midiOutputName : part->pluginName) : "No part";
        const int first = clampTo (0, std::max (0, total - 5), presetCursor - 2);
        std::vector<std::pair<std::string, std::string>> rows;
        for (int i = first; i < std::min (first + 5, total); ++i)
        {
            const auto& row = presetBrowser.rows[i];
            const auto detail = row.id.empty() ? txt::of (row.count) : std::string (row.id == part->lastPresetRecordId ? "Loaded" : "");
            rows.emplace_back (row.label, detail);
        }
        stage = buildRackListPayload (title, total ? presetCursor : -1, total, first, rows, true,
                                      path.empty() ? "Browse menu" : txt::join (breadcrumb, " > "));
        stageCall = "set_presets";
    }
    else if (reducer.page() == layout.rack)
    {
        const auto& parts = performance.parts;
        const int cursor = rackCursorIndex();
        const int first = clampTo (0, std::max (0, (int) parts.size() - 5), cursor - 2);
        std::vector<std::pair<std::string, std::string>> rows;
        for (int i = first; i < std::min (first + 5, (int) parts.size()); ++i)
        {
            const auto& part = parts[i];
            const auto instrument = ! part.pluginName.empty() ? part.pluginName
                                  : part.hardware ? part.midiOutputName : std::string ("Empty");
            const auto label = txt::paddedLeft (txt::of (i + 1), '0', 2) + "  " + instrument;
            const auto preset = part.hardware ? part.hardwarePatchName : part.lastPresetName;
            rows.emplace_back (label, preset);
        }
        stage = buildRackListPayload (performance.name, cursor, hostCount (parts.size()), first, rows);
        stageCall = "set_rack";
    }
    else if (reducer.page()==layout.eq && performance.masterEq.graphic)
    {
        const auto& eq=performance.masterEq;
        graphicBand=std::min(graphicBand,eq.bandCount-1);
        const auto direction=graphicPickup[graphicBand].direction((eq.graphicGain[8*eq.bank+graphicBand]+12)/24);
        stage = { (uint8_t)graphicBand,(uint8_t)eq.enabled,(uint8_t)(direction+1),
                  (uint8_t)(eq.preset+1),(uint8_t)(graphicPresetCursor+1) };
        const auto level=[&](int i){return (uint8_t)roundToInt(2*(eq.graphicGain[i]+12));};
        for(int i=0;i<8;++i) stage.push_back(level(8*eq.bank+i));
        stage.push_back((uint8_t)eq.bandCount);
        stage.push_back((uint8_t)eq.bank);
        for(int i=0;i<eq.bandCount;++i) stage.push_back(level(i));
        stageCall = "set_graphic_eq";
    }
    else if (reducer.page() == layout.eq)
    {
        const auto& eq = performance.masterEq;
        const char* bands[] = { "Low shelf", "Bell 1", "Bell 2", "High shelf" };
        RackSlotViews views {};
        const std::string text[] = { "Band|" + std::string (bands[eqBand]),
            "Frequency|" + txt::fromDouble (eq.frequency[eqBand]) + " Hz",
            "Gain|" + txt::fromDouble (eq.gain[eqBand], 1) + " dB",
            "Width Q|" + txt::fromDouble (eq.q[eqBand], 2),
            "Output|" + txt::fromDouble (eq.output, 1) + " dB",
            std::string ("EQ|") + (eq.enabled ? "On" : "Bypassed"), "", "" };
        for (int i = 0; i < 8; ++i) { views[i].label = text[i]; views[i].assigned = views[i].resolved = true; }
        stage = buildRackLabelPayload ("MASTER EQ", views);
        stageCall = "set_eq";
    }
    else if (reducer.page()==layout.chain)
    {
        RackSlotViews views {};
        std::string title="No playable module";
        const auto* slot=chainModule();
        const auto* module=slot ? midiModulePage(slot->type,chainEditor.page) : nullptr;
        const bool chording=slot && slot->type=="chord";
        if(chording)
        {
            title=safeAt(ChordPage::names(),chainEditor.page);
            // ported: the rack gives the live chord reading as a value now (cr::RackHost::chordsLive),
            // with the old MidiInsertRack::ChordsLive's names.
            const auto live=service.getRackHost().chordsLive(chainEditor.partId,slot->slotId);
            const int lastChord=intOf(propOr(live,"lastChord",-1));
            if(lastChord>=0 && lastChord<(int)slot->fx.chordSet.size())
                title+=" / "+slot->fx.setChordName(lastChord);
            cv::Object edit;
            for(int i=0;i<8;++i)
            {
                const auto [label,value]=chainEditor.chords.control(slot->fx,chainEditor.page,i,0,edit);
                views[i].assigned=views[i].resolved=! label.empty();
                views[i].label=(label+"|"+value);
            }
        }
        else if(module)
        {
            title=module->name;
            const auto values=moduleFields(*slot);
            cv::Object edit;
            for(size_t i=0;i<module->knobs.size();++i)
            {
                const auto& field=module->knobs[i];
                const auto value = slot->type == "articulation" ? chainEditor.articulationControl (*slot, (int)i, 0, edit)
                    : slot->type == "drumMap" ? chainEditor.drumMapControl (*slot, (int)i, 0, edit)
                    : readModuleControl (field, values, 0, performance.transport.tempo, edit);
                views[i].label = (std::string(field.label) + "|" + value);
                views[i].assigned=views[i].resolved=true;
            }
        }
        else if(slot)
        {
            title=(slot->type=="sequencer" ? "SEQ " : "ARP ")+safeAt(chainEditor.pages(*slot),chainEditor.page);
            cv::Object fields;
            for(int i=0;i<8;++i)
            {
                const auto control=chainEditor.control(*slot,i,0,performance.transport.tempo,fields);
                views[i].label=(control.label+"|"+control.value);
                views[i].assigned=views[i].resolved=true;
            }
        }
        stage=buildRackLabelPayload(title,views);
        if(chording)
        {
            const auto live=service.getRackHost().chordsLive(chainEditor.partId,slot->slotId);
            const auto* part=performance.findPart(chainEditor.partId);
            const auto root=slot->fx.followSongKey && part ? part->keyRoot : slot->fx.scaleRoot;
            const auto scale=slot->fx.followSongKey && part ? part->keyScale : slot->fx.scaleType;
            const int lastChord=intOf(propOr(live,"lastChord",-1)), likelyNext=intOf(propOr(live,"likelyNext",-1));
            const auto livePads=(std::uint32_t)int64Of(propOr(live,"pads",0));
            const int degree=ChordPage::degree(slot->fx,lastChord,root,scale);
            const int goal=degree==1?4:degree==4 || degree==2?5:degree==6?7:1;
            bool suggested=false;
            for(int i=0;i<8;++i)
            {
                const int pad=8*chainEditor.chords.bank+i;
                const int chord=pad<(int)slot->fx.padMap.size()?slot->fx.padMap[(size_t)pad]:-1;
                const auto label=retainCharacters(firstCharacters(chord<0 ? std::string("-") : slot->fx.setChordName(chord),8)," ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789#b-/+");
                stage.push_back((uint8_t)label.size());
                stage.insert(stage.end(),label.begin(),label.end());
                const bool hint=!suggested && degree>0 && chord>=0 && (likelyNext>=0 ? chord==likelyNext : ChordPage::degree(slot->fx,chord,root,scale)==goal);
                suggested|=hint;
                stage.push_back((uint8_t)(((livePads>>pad)&1) | (hint?2:0)));
            }
        }
        else if (slot && slot->type == "articulation")
        {
            const auto& entries = slot->mod.articulations;
            const int first = (chainEditor.step / 8) * 8;
            for (int i = first; i < std::min (first + 8, (int) entries.size()); ++i)
            {
                const auto& entry = entries[i];
                auto label = firstCharacters (txt::trim (retainCharacters (entry.name, " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789#b-/+")), 8);
                if (label.empty()) label = txt::of (i+1);
                const auto bytes = label;
                stage.push_back (static_cast<uint8_t> (bytes.size()));
                stage.insert (stage.end(), bytes.begin(), bytes.end());
                stage.push_back (slot->mod.articulationEnabled && !slot->bypassed
                    && service.getRackHost().isArticulationSelected (chainEditor.partId, slot->slotId, entry.articulationId));
            }
        }
        else if(module)
        {
            const auto values=moduleFields(*slot);
            for(const auto& pad:module->pads)
            {
                const std::string key(pad.key);
                const std::string label(pad.label);
                stage.push_back((uint8_t)label.size());
                stage.insert(stage.end(),label.begin(),label.end());
                stage.push_back((uint8_t)(! key.empty() && boolOf(propOr(values,key,false))));
            }
            if (slot->type == "velocity")
            {
                // Both response pages have eight pad records. Firmware reads the plot after them.
                const bool expression = chainEditor.page == 1;
                const auto plot = moduleResponse::responsePlot (slot->fx, expression);
                stage.insert (stage.end(), plot.begin(), plot.end());
                const auto last = expression && !slot->fx.expressionEnabled ? -1
                    : service.getRackHost().lastModuleResponse (chainEditor.partId, slot->slotId, expression);
                stage.push_back (last >= 0);
                stage.push_back (last >= 0 ? (last >> 8) & 127 : 0);
                stage.push_back (last >= 0 ? last & 127 : 0);
            }
            else if (slot->type != "drumMap")
            {
                for (size_t i = module->pads.size(); i < 8; ++i)
                    stage.insert (stage.end(), {0, 0});
                // ported: the rack gives the module trace as a value now (cr::RackHost::moduleTrace),
                // with the old MidiModuleTrace::Snapshot's names: two `lanes` of marks, their
                // `counts`, and `held` (128 flags). Missing parts read as the empty snapshot.
                const auto trace = service.getRackHost().moduleTrace (chainEditor.partId, slot->slotId);
                const auto& traceLanes = prop (trace, "lanes");
                const auto& traceCounts = prop (trace, "counts");
                stage.push_back (84); // two lanes of recent events after the eight pad records
                for (int lane = 0; lane < 2; ++lane)
                {
                    const auto count = (unsigned) clampTo (0, 16, intOf (itemOf (traceCounts, lane)));
                    stage.push_back (static_cast<uint8_t> (count));
                    for (unsigned i = 0; i < count; ++i)
                    {
                        const auto& e = itemOf (itemOf (traceLanes, lane), (long long) i);
                        stage.insert (stage.end(), {(uint8_t) intOf (prop (e, "start")), (uint8_t) intOf (prop (e, "end")),
                                                    (uint8_t) intOf (prop (e, "pitch")), (uint8_t) intOf (prop (e, "strength")),
                                                    (uint8_t) intOf (prop (e, "channel"))});
                    }
                }
                if (slot->type == "key")
                {
                    const auto* part = performance.findPart (chainEditor.partId);
                    const bool follows = part && slot->fx.followSongKey;
                    const auto mask = perf::scaleMask (follows ? part->keyScale : slot->fx.scaleType,
                                                       follows ? part->keyRoot : slot->fx.scaleRoot);
                    for (int pc = 0; pc < 12; ++pc) stage.push_back ((mask >> pc) & 1);
                }
                if (slot->type == "latch")
                    for (int n = 0; n < 128; ++n)
                        if (boolOf (itemOf (prop (trace, "held"), n))) stage.push_back (static_cast<uint8_t> (n));
            }
        }
        else if(slot)
        {
            const auto playhead=service.getRackHost().arpLiveStep(chainEditor.partId,slot->slotId);
            const auto sounding=service.getRackHost().arpLiveNotes(chainEditor.partId,slot->slotId);
            stage.push_back((uint8_t)chainEditor.step);
            stage.push_back((uint8_t)chainEditor.scroll);
            stage.push_back((uint8_t)(playhead+1));
            const auto& a=slot->arp;
            const auto read=[](const auto& row,int i,int fallback){return row.empty()?fallback:row[i%row.size()];};
            const int first=chainEditor.step/16*16;
            for(int i=first;i<first+16;++i)
            {
                int pitch=read(a.notePattern,i,-1);
                if(a.notePattern.empty() && !a.degreePattern.empty())
                {
                    int degree=read(a.degreePattern,i,-1);
                    if(degree>=0) pitch=clampTo(0,127,a.rootNote+degree-(a.patternSemitones?12:0));
                }
                stage.push_back((uint8_t)(pitch<0?128:pitch));
                stage.push_back((uint8_t)read(a.velocityPattern,i,100));
                stage.push_back((uint8_t)read(a.chancePattern,i,100));
                stage.push_back((uint8_t)(read(a.octavePattern,i,0)+10));
                stage.push_back((uint8_t)read(a.ratchetPattern,i,1));
                stage.push_back((uint8_t)read(a.kindPattern,i,0));
            }
            for(int i=chainEditor.scroll;i<chainEditor.scroll+24;++i)
                stage.push_back((uint8_t)((sounding[(size_t)i/64]>>(i%64))&1));
            // ported: the rack gives the arp's walk as a value now (cr::RackHost::arpWalk), with the
            // old ArpEngine::WalkSnapshot's names. The forecast was ArpEngine::forecast over that
            // snapshot, run here; the arp engine belongs to the performance port, so its walk
            // brings the forecast with it (`forecast`, 32 pitches, -1 a rest). Without one, the
            // 32 bytes are rests, as the old forecast was with nothing held, so the page's bytes
            // keep their layout.
            const auto snapshot = service.getRackHost().arpWalk (chainEditor.partId, slot->slotId);
            const int heldCount = clampTo (0, 255, intOf (prop (snapshot, "count")));
            stage.push_back ((uint8_t) roundToInt (100 * a.gate));
            stage.push_back ((uint8_t) a.accent);
            stage.push_back ((uint8_t) (intOf (prop (snapshot, "nextStep")) % 32));
            stage.push_back ((uint8_t) heldCount);
            for (int i = 0; i < heldCount; ++i)
                stage.push_back ((uint8_t) intOf (itemOf (prop (snapshot, "notes"), i)));
            for (int i = 0; i < 16; ++i)
                stage.push_back ((uint8_t) (sounding[(size_t)i/8] >> (8 * (i%8))));
            if (chainEditor.page < 2 && slot->type == "arp")
                for (int i = 0; i < 32; ++i)
                {
                    const auto& forecast = itemOf (prop (snapshot, "forecast"), i);
                    const int pitch = forecast.isNull() ? -1 : intOf (forecast);
                    stage.push_back ((uint8_t) (pitch < 0 ? 128 : pitch));
                }
        }
        stageCall=(!slot || module || chording) ? "set_module" : "set_chain";
        if (!slot)
        {
            stage = chainEffectPage();
            if (! stage.empty()) stageCall = "set_effect";
            else stage = chainAudioPage();
        }
    }
    else if (reducer.page()==layout.lineCheck)
    {
        const auto& check=service.getLineCheck();
        RackSlotViews views {};
        std::vector<std::string> fields;
        if (!check.rows.empty())
        {
            const auto& row=check.rows[(size_t)check.index];
            fields.push_back(txt::of(check.index+1)+"/"+txt::of((int)check.rows.size()));
            fields.push_back(row.kind);
            fields.push_back(row.name);
            fields.push_back(row.result);
            fields.push_back(row.kind=="Input"?txt::of(roundToInt(gainToDecibels(row.peak,-90.0f)))+" dBFS":"");
            fields.push_back(row.result=="Clip"?"CLIPPED":"");
            fields.push_back(check.confirmMain?"Press IDENT again for MAIN":row.kind=="Output"?"Identify, then press OK":"Play into the connection");
            fields.push_back(txt::of((int)std::count_if(check.rows.begin(),check.rows.end(),[](const auto& r){return r.result=="OK";}))+" passed");
        }
        for (int i=0;i<(int) fields.size();++i) {views[(size_t)i].assigned=views[(size_t)i].resolved=true;views[(size_t)i].label=fields[i];}
        stage=buildRackLabelPayload("LINE CHECK",views);
        stageCall="set_linecheck";
    }
    else if(reducer.page()>=layout.groove && reducer.page()<=layout.energy)
    {
        const auto kind=std::vector<std::string>{"groove","beatbox","steps","duck","samples","keys","energy"}[reducer.page()-layout.groove];
        auto toolLabels=service.buildToolPage(kind);
        RackSlotViews views{};
        for(int i=0;i<std::min(8,(int) toolLabels.size());++i)
        {
            views[(size_t)i].assigned=views[(size_t)i].resolved=! toolLabels[(size_t)i].empty();
            views[(size_t)i].label=toolLabels[i];
        }
        const auto heading=txt::toUpperCase(kind)+(toolLabels.size()>8?"~"+toolLabels[8]:std::string());
        stage=buildRackLabelPayload(heading,views);stageCall="set_build_kit";
    }
    else if(reducer.page()==layout.line)
    {
        RackSlotViews views{};std::string title="LINE";
        if(const auto* pattern=performance.findPattern(service.buildPatternId))
            for(const auto& lane:pattern->lanes)if(lane.type==perf::LaneType::note)
            {
                int index=clampTo(0,lane.stepCount-1,lineStep);auto& step=lane.steps[index];
                title+=" / "+pattern->name;
                const std::vector<std::string> lines{"Step|"+txt::of(index+1),"Note|"+cm::MidiMessage::getMidiNoteName(step.note,true,true,3),
                    std::string("Accent|")+(step.accent?"On":"Off"),std::string("Slide|")+(step.slide?"On":"Off"),
                    "Length|"+txt::fromDouble(step.gate,2),"Octave|"+txt::of(step.note/12-1),"Chance|"+txt::of(step.probability)+"%","Page|Pattern"};
                for(int i=0;i<8;++i){views[(size_t)i].assigned=views[(size_t)i].resolved=true;views[(size_t)i].label=lines[i];}
                break;
            }
        stage=buildRackLabelPayload(title,views);stageCall="set_build_kit";
    }
    else if (reducer.page() >= layout.drums && reducer.page() <= layout.pattern)
    {
        RackSlotViews views {};
        const auto* pattern = performance.findPattern (service.buildPatternId);
        std::string title = reducer.page()==layout.drums ? "DRUMS" : reducer.page()==layout.kit ? "KIT" : "PATTERN";
        if (pattern)
        {
            title += " / " + pattern->name;
            std::vector<const perf::Lane*> drums;
            for (const auto& lane : pattern->lanes) if(lane.type==perf::LaneType::drum) drums.push_back(&lane);
            const auto* selected = safeAt(drums,clampTo(0,std::max(0,(int) drums.size()-1),drumIndex));
            for (int i=0;i<8;++i)
            {
                std::string label;
                const int index = drumBank*8+i;
                if (reducer.page()==layout.pattern)
                {
                    if (i==0) label = "Pattern|" + pattern->name;
                    if (i==1) label = "Variation|" + pattern->variationLabel;
                    if (i==2) label = "Energy|" + txt::of(pattern->energy);
                    if (i==3) label = "Swing|" + txt::of(roundToInt(pattern->swing*100))+"%";
                    if (i==4) label = "Pad 5|Hold fill";
                    if (i==5) label = "Pad 6|Euclid";
                    if (i==6) label = "Pad 7|Launch";
                    if (i==7) label = "Pad 8|Double";
                }
                else if(reducer.page()==layout.kit && (pattern->kitMode=="pitch" || pattern->kitMode=="strength") && safeAt(drums,pattern->kitDrum))
                    label=safeAt(drums,pattern->kitDrum)->name+"|"+(pattern->kitMode=="pitch"?cm::MidiMessage::getMidiNoteName(std::min(127,safeAt(drums,pattern->kitDrum)->drumNote+i),true,true,3):txt::of((i+1)*16-1));
                else if (reducer.page()==layout.kit && safeAt(drums,index))
                    label = txt::of(index+1)+"|"+safeAt(drums,index)->name;
                else if (reducer.page()==layout.drums && selected && index<(int) selected->steps.size())
                    label = txt::of(index+1)+"|"+(selected->steps[index].active ? "Hit" : "-");
                views[(size_t)i].assigned = views[(size_t)i].resolved = ! label.empty();
                views[(size_t)i].label = label;
            }
            if(reducer.page()==layout.kit)title+=" / "+txt::toUpperCase(pattern->kitMode);
            if (reducer.page()==layout.drums && selected) title += " / " + selected->name;
        }
        stage = buildRackLabelPayload (title,views);
        stageCall = "set_build_kit";
    }
    else if (reducer.page() == layout.practice)
    {
        RackSlotViews views {};
        const auto& practiceSession = service.getPracticeSession();
        const auto& song = practiceSession.song();
        const auto opts = practiceSession.preferences();
        const auto status = practiceSession.state (false);
        const auto barName = [&] (int bar) { return isPositiveAndBelow (bar, (int)song.bars.size())
            ? song.bars[(size_t)bar].label : std::string ("-"); };
        std::vector<std::string> lines;
        lines.push_back (txt::of (intOf (prop (opts, "tempo"))) + "%");
        lines.push_back (barName (intOf (prop (opts, "first")))); lines.push_back (barName (intOf (prop (opts, "last"))));
        lines.push_back (txt::of (intOf (prop (opts, "countIn")))); lines.push_back (txt::of (intOf (prop (opts, "rigLevel"))) + "%");
        lines.push_back (song.title.empty() ? "Open a song on the computer" : "Bar " + barName (intOf (prop (status, "bar"))) + "   " + song.title);
        std::vector<std::string> next;
        if (auto* notes = arrayOf (prop (status, "nextNames"))) for (const auto& note : *notes)
            next.push_back (textOf (note));
        lines.push_back (txt::join (next, " "));
        const auto& runs = prop (opts, "runs");
        lines.push_back (sizeOf (runs) ? txt::of (intOf (prop (itemOf (runs, sizeOf (runs)-1), "accuracy"))) + "% right" : "No run yet");
        for (int i=0; i<(int) lines.size(); ++i) { views[(size_t)i].assigned = views[(size_t)i].resolved = true; views[(size_t)i].label = lines[(size_t)i]; }
        stage = buildRackLabelPayload (boolOf (prop (status, "waiting")) ? "PRACTICE / WAIT" : "PRACTICE",views);
        stageCall = "set_practice";
    }
    else if (reducer.page() == layout.help)
    {
        RackSlotViews views {};
        std::string title = "HELP / CONTROLS";
        std::vector<std::string> lines;
        if (helpReturnPage == layout.live)
        {
            title = "HELP / LIVE";
            lines = { "E1 Step  E2 Velocity", "E3 Octave (4 detents)", "E4 Ratchet  E5 Chance", "E6 Gate  E7 Rate  E8 Mode",
                      "Blue B1-B8: steps of this half", "Drum pads: rack assignments" };
        }
        else if (helpReturnPage == layout.eq && performance.masterEq.graphic)
            lines = {"F1-F8: gain for each band","Match saved gain for pickup","E1-E8: adjust in half dB","Bank Left/Right: frequencies","Press dial: presets / band count"};
        else if (helpReturnPage == layout.eq)
        {
            title = "HELP / MASTER EQ";
            lines = { "Cursors / E1: choose band", "E2 Frequency  E3 Gain", "E4 Width Q  E5 Output", "E6 Right on / left bypass",
                      "Shapes the whole master mix" };
        }
        else if (helpReturnPage == layout.rack)
            lines = { "Dial / up/down: highlight", "Press dial: select/load", "Left: back in Browse", "Browse: presets / menu", "Control: return to controls" };
        else if (helpReturnPage == layout.meters)
            lines = { "E1-E5: part faders", "E6: master fader", "E7: show more parts", "Drag faders in app preview" };
        else if (helpReturnPage == layout.layers)
            lines = { "E1 Part  E2 Lowest key", "E3 Highest key  E4 Transpose", "E5 Lowest velocity", "E6 Highest velocity" };
        else if (helpReturnPage == layout.performance)
            lines = { "E1 Tempo  E2 Swing", "E3 Rate  E4 Length", "E5 Gate  E6 Velocity", "E7 Chance  E8 Master level" };
        else if (helpReturnPage == layout.cue)
            lines = { "E1: pick a song", "Pad 1: load picked song" };
        else if (helpReturnPage == layout.soundcheck)
            lines = { "E1: pick a song", "E8: run checks again" };
        else if (helpReturnPage == layout.changes)
            lines = { "E1 Listen: saved / current", "E2: select change", "E3: put change back", "E4: walk through saves" };
        else if (helpReturnPage == layout.discover)
            lines = { "E1 Pick  E2 Reach", "E3 Kind  E4 Keep", "Pads: try suggested sounds" };
        else
            lines = { "Cursors: select encoder", "Turn: adjust selected control", "Page Left/Right: change page", "Main: rack  Browse: presets",
                      "Shift+Control: add ADSR" };
        lines.push_back ("Shift+Setup: return  Main: rack");
        for (int i = 0; i < std::min (8, (int) lines.size()); ++i) { views[i].label = lines[i]; views[i].assigned = views[i].resolved = true; }
        stage = buildRackLabelPayload (title, views);
        stageCall = "set_help";
    }
    else if (reducer.page() == layout.live)
    {
        // The keys as they are played, and the focused part's arp lane with its playhead.
        const auto& parts = performance.parts;
        const auto index = livePart();
        LiveView view;
        for (int i = 0; i < (int) parts.size(); ++i)
        {
            const auto& part = parts[i];
            const auto name = ! part.lastPresetName.empty() ? part.lastPresetName
                            : ! part.pluginName.empty()     ? part.pluginName
                            : ! part.midiOutputName.empty() ? part.midiOutputName
                                                               : "Part " + txt::of (i + 1);
            view.zones.push_back ({ name, part.midi.keyLow, part.midi.keyHigh,
                                    part.enabled && ! part.mute && part.midiSourcePartId.empty() });
            if (i == index)
                view.part = name;
        }
        view.focused = index;
        for (const auto& [note, velocity] : service.surfaceHeldNotes())
            view.held.push_back (note);
        if (index >= 0)
        {
            const auto& part = parts[index];
            const auto& arp = part.arp;
            view.arpOn = arp.enabled;
            view.mode = (int) arp.mode;
            view.stepsPerBeat = arp.stepsPerBeat;
            view.gate = roundToInt (arp.gate * 100.0f);
            view.steps = liveLaneOf (arp);
            if (arp.mode == perf::ArpSettings::Mode::pattern)
            {
                view.semitoneRows = arp.patternSemitones;
                for (int i = 0; i < std::min ((int) arp.degreePattern.size(), kLiveSteps); ++i)
                    view.melody.push_back (arp.degreePattern[i]);
            }
            view.lane = ! arp.velocityPattern.empty() || ! arp.octavePattern.empty() || ! arp.ratchetPattern.empty()
                     || ! arp.chancePattern.empty() || ! arp.tiePattern.empty();
            if ((int) view.steps.size() > kLiveSteps)
                view.steps.resize ((std::size_t) kLiveSteps);
            view.playing = service.getRackHost().arpLiveStep (part.partId);
            const auto notes = service.getRackHost().arpLiveNotes (part.partId);
            for (int n = 0; n < 128; ++n)
                if (((notes[(std::size_t) (n >> 6)] >> (n & 63)) & 1) != 0)
                    view.arpNotes.push_back (n);
        }
        // The cursor walks all sixteen places, past the end of a shorter lane too: it is what says
        // which eight the pads are, and Shift + pad there is how the lane is made longer again.
        liveCursor = clampTo (0, kLiveSteps - 1, liveCursor);
        view.cursor = liveCursor;
        view.tempo = service.surfaceTransport().tempo;
        stage = buildLivePayload (view);
        stageCall = "set_live";
    }
    else if (reducer.page()==layout.meters && ! finderTarget.empty())
    {
        const auto* mix=performance.findReturn (finderTarget);
        stage=buildFeedbackPayload (mix ? mix->name : "Main",service.feedbackCandidateHz(),
                                    service.getRackHost().feedbackNotch(finderTarget));
        stageCall="set_feedback";
    }
    else if (reducer.page() == layout.meters && ! deskChannel.empty())
    {
        const auto& part = *performance.findPart (deskChannel);
        const auto& strip = part.channelStrip;
        ChannelView view;
        view.name = (! part.inputConnection.empty() ? part.inputConnection : "Input " + txt::of (part.audioReturnChannel+1));
        std::vector<std::string> inserts;
        for (const auto& fx : part.effects) inserts.push_back (fx.pluginName + (fx.bypassed ? " (bypass)" : ""));
        view.inserts = txt::join (inserts, " > ");
        view.enabled = (strip.highPass ? 1 : 0) | (strip.gate ? 2 : 0) | (strip.equalizer ? 4 : 0)
                     | (strip.compressor ? 8 : 0) | (containsIn(service.getRackHost().listenedStrips(),deskChannel) ? 16 : 0);
        view.selected = channelEncoder;
        const auto field = [&] (size_t i,float value,float lo,float hi,const char* unit)
        {
            view.values[i] = (txt::fromDouble(value,1) + unit);
            view.positions[i] = roundToInt ((value-lo)*100/(hi-lo));
        };
        field (0,part.inputTrimDb,-24,24," dB");
        field (1,strip.gateDb,-90,0," dB");
        for (size_t b=0;b<4;++b)
        {
            field (2+b,strip.gain[b],-18,18," dB");
            view.frequencies[b] = roundToInt (strip.hz[b]);
        }
        field (6,strip.thresholdDb,-60,0," dB");
        field (7,strip.ratio,1,20,":1");
        stage = buildChannelPayload (view);
        stageCall = "set_channel";
    }
    else if (reducer.page() == layout.meters)
    {
        // The rack's own meters, the loudest peak since the last redraw, and the faders.
        const auto banks = host::deskBanks (performance,deskMix);
        visibleDeskBank() = clampTo (0, (int) banks.size()-1, visibleDeskBank());
        const auto& bank = banks[(size_t) visibleDeskBank()];
        const auto meters = service.takeSurfaceMeters();
        MetersView view;
        view.bank = bank.name;
        view.padMode = 0; // Reserved in the display protocol.
        view.bankFirst = bank.first;
        view.bankTotal = bank.total;
        for (const auto& strip : bank.strips)
        {
            MetersPartView row;
            row.name = strip.name;
            row.volume = strip.volume;
            row.muted = strip.mute;
            row.enabled = strip.enabled;
            row.id = strip.id;
            row.pan = strip.pan;
            row.kind = (int) strip.kind;
            row.solo = strip.solo;
            row.listen = containsIn(service.getRackHost().listenedStrips(),strip.id);
            for (const auto& reading : meters.parts)
                if (reading.id == (deskMix.empty() ? strip.id : "@send:"+strip.id+"/"+deskMix))
                {
                    row.left = reading.left;
                    row.right = reading.right;
                    row.reduction = reading.reduction;
                    break;
                }
            view.parts.push_back (std::move (row));
        }
        view.touched = metersTouched;
        view.masterLeft = meters.masterLeft;
        view.masterRight = meters.masterRight;
        view.masterVolume = meters.masterVolume;
        if (const auto* mix = performance.findReturn (deskMix))
        {
            view.mixId = mix->returnId;
            view.masterLeft = view.masterRight = 0;
            view.masterVolume = mix->level;
            for (const auto& reading : meters.parts) if (reading.id == deskMix)
            { view.masterLeft=reading.left; view.masterRight=reading.right; break; }
            std::vector<std::string> names;
            size_t selected = 0;
            for (const auto& r : performance.returns)
                if (r.outputPair > 0)
                {
                    if (r.returnId == deskMix) selected = names.size();
                    names.push_back (r.name);
                }
            view.mixSlot = (int) selected%6;
            const auto start = selected/6*6;
            view.mixNames.assign(names.begin()+start,names.begin()+std::min(start+6,names.size()));
        }
        stage = buildMetersPayload (view);
        stageCall = "set_meters";
    }
    else if (reducer.page() == layout.soundcheck)
    {
        // What the app's soundcheck holds, song by song: checked or not, what the check found,
        // the measured level. E1 moves through the set; it starts on the song on stage.
        const auto songs = service.surfaceSoundcheck();
        const auto current = performance.setlist.currentIndex;
        if (soundcheckSong < 0)
            soundcheckSong = std::max (0, current);
        soundcheckSong = clampTo (0, std::max (0, (int) songs.size() - 1), soundcheckSong);

        SoundcheckView view;
        for (const auto& song : songs)
            view.songs.push_back ({ song.name, song.checked, (int) song.problems.size(),
                                    song.measured, song.rmsDb, song.peakDb,
                                    song.loadSeconds, song.loadTimedOut, song.loadPreloaded });
        view.preloadOff = ! service.setlistPreloadsAhead();
        view.selected = soundcheckSong;
        view.current = current;
        if (! songs.empty())
        {
            const auto& song = songs[soundcheckSong];
            view.basis = song.basis;
            for (const auto& problem : song.problems)
                view.problems.push_back (problem);
            view.seconds = song.seconds;
        }
        stage = buildSoundcheckPayload (view);
        stageCall = "set_check";
    }
    else if (reducer.page() == layout.changes)
    {
        // Read twice a second, or when a turn changed it: reading now walks every parameter.
        if (changesStale || options.now() - changesReadMs >= 500.0)
        {
            changesRead = service.surfaceChanges (changesBack);
            changesReadMs = options.now();
            changesStale = false;
            changesBack = changesRead.back;
        }
        const auto& read = changesRead;
        changesSelected = clampTo (0, std::max (0, (int) read.changed.size() - 1), changesSelected);
        const auto percent = [] (float v) { return roundToInt (clampTo (0.0f, 1.0f, v) * 100.0f); };
        ChangesView view;
        view.state = ! read.problem.empty() ? ChangesView::problem
                   : read.changed.empty() ? ChangesView::unchanged : ChangesView::changed;
        for (const auto& row : read.changed)
            view.rows.push_back ({ row.name, row.savedText, row.nowText,
                                   percent (row.saved), percent (row.now) });
        view.selected = changesSelected;
        view.total = read.total;
        view.listen = percent (read.listen);
        view.back = read.back;
        view.saves = read.saves;
        view.putBack = (int) changesPutBack.size();
        view.sound = read.sound;
        view.against = read.against;
        view.when = read.savedAtMs > 0 ? cb::formatted (read.savedAtMs, "%d %b %H:%M") : std::string();
        view.problemText = read.problem;
        stage = buildChangesPayload (view);
        stageCall = "set_changes";
    }
    else if (reducer.page() == layout.cue)
    {
        const auto read = service.surfaceCue();
        if (cuePicked >= read.songs)
            cuePicked = -1;
        CueView view;
        view.songs = read.songs;
        view.current = read.current;
        view.picked = cuePicked >= 0 ? cuePicked : read.current;
        view.loading = read.loading;
        view.song = read.song;
        view.tempo = read.tempo;
        view.songSeconds = read.songSeconds;
        view.setSeconds = read.setSeconds;
        view.plannedSeconds = read.plannedSeconds;
        for (const auto& line : read.notes)
            view.notes.push_back (line);
        view.section = read.section;
        view.sectionBar = read.sectionBar;
        view.sectionBars = read.sectionBars;
        view.nextSection = read.nextSection;
        view.nextSong = read.nextSong;
        view.nextReady = read.nextReady;
        if (cuePicked >= 0)
            view.pickedSong = safeAt (read.names, cuePicked);
        // Picked until the song gets there.
        if (cueSection >= (int) read.sections.size() || cueSection == read.playingSection)
            cueSection = -1;
        if (cueSection >= 0)
            view.pickedSection = read.sections[(size_t) cueSection];
        view.staying = read.staying;
        view.chord = read.chord;
        view.nextChord = read.nextChord;
        for (const auto& track : read.tracks)
            view.tracks.push_back ({ track.name, track.byHand ? 2 : track.plays ? 1 : 0 });
        stage = buildCuePayload (view);
        stageCall = "set_cue";
    }
    else if (reducer.page() == layout.discover)
    {
        // Read again when a turn changed what it should hold, else every two seconds: loads and
        // measurements elsewhere change it, but not from one redraw to the next.
        if (discoverStale || options.now() - discoverReadMs >= 2000.0)
        {
            discoverRead = service.surfaceDiscover (discoverKind, 48);
            discoverReadMs = options.now();
            discoverStale = false;
            if (! discoverKind.empty() && ! containsIn (discoverRead.kinds, discoverKind))
            {
                discoverKind = {};                 // that kind has nothing left: back to all
                discoverRead = service.surfaceDiscover (discoverKind, 48);
            }
        }
        const auto& read = discoverRead;
        discoverSelected = clampTo (0, std::max (0, (int) read.sounds.size() - 1), discoverSelected);

        const auto at = [] (float brightness, float attack)
        {
            return DiscoverPoint { roundToInt (brightness * 100.0f), roundToInt (attack * 100.0f) };
        };
        DiscoverView view;
        view.state = ! read.enough ? DiscoverView::notEnough
                   : read.sounds.empty() ? DiscoverView::nothingNew : DiscoverView::suggestions;
        for (const auto& sound : read.sounds)
            view.sounds.push_back ({ sound.name, sound.instrument,
                                     at (sound.brightness, sound.attack), sound.percent, sound.kept });
        view.selected = discoverSelected;
        view.neverOpened = read.neverOpened;
        view.regularsCounted = read.regularsCounted;
        view.kind = txt::toUpperCase (discoverKind);
        view.centre = at (read.centreBrightness, read.centreAttack);
        for (const auto& [brightness, attack] : read.regulars)
            view.regulars.push_back (at (brightness, attack));
        if (! read.sounds.empty())
        {
            const auto& sound = read.sounds[discoverSelected];
            view.likeName = sound.likeName;
            view.likeLoads = sound.likeLoads;
        }
        stage = buildDiscoverPayload (view);
        stageCall = "set_discover";
    }
    else if (reducer.page() == layout.layers)
    {
        // Every part's zone over the keys, and the notes held now. E1 moves through the parts;
        // it starts on the rack's focused part.
        const auto& parts = performance.parts;
        if (layersPart < 0)
        {
            layersPart = 0;
            for (int i = 0; i < (int) parts.size(); ++i)
                if (parts[i].partId == performance.focusedPartId)
                    layersPart = i;
        }
        layersPart = clampTo (0, std::max (0, (int) parts.size() - 1), layersPart);

        LayersView view;
        const auto attack = service.getRackHost().lastLayerNote();
        view.lastKey = attack.key;
        view.lastVelocity = attack.velocity;
        for (int i = 0; i < (int) parts.size(); ++i)
        {
            const auto& part = parts[i];
            // A part has no name of its own: its sound, else its plug-in, else its port.
            const auto name = ! part.lastPresetName.empty() ? part.lastPresetName
                            : ! part.pluginName.empty()     ? part.pluginName
                            : ! part.midiOutputName.empty() ? part.midiOutputName
                                                               : "Part " + txt::of (i + 1);
            LayersPartView row { name, part.midi.keyLow, part.midi.keyHigh,
                                 part.midi.velocityLow, part.midi.velocityHigh, part.midi.transpose,
                                 part.enabled, part.mute, part.midiSourcePartId.empty() };
            if (i < (int)attack.velocityByPart.size() && row.enabled && !row.muted && row.fromKeyboard
                && (part.midi.channel == 0 || attack.channel == part.midi.channel)
                && attack.key >= row.keyLow && attack.key <= row.keyHigh)
            {
                const auto velocity = attack.velocityByPart[(size_t) i];
                if (velocity >= row.velocityLow && velocity <= row.velocityHigh)
                    row.lastPercent = attack.percentByPart[(size_t) i];
            }
            // Its layer group, if an enabled one holds it: what it reads and its share of it.
            for (int g = 0; g < (int) performance.layerGroups.size() && row.group == 0; ++g)
            {
                const auto& group = performance.layerGroups[g];
                if (! group.enabled)
                    continue;
                for (const auto& member : group.members)
                    if (member.partId == part.partId)
                    {
                        static const std::vector<std::string> sources { "velocity", "key", "cc", "expression", "macro" };
                        static const std::vector<std::string> allocations { "all", "roundRobin", "leastBusy" };
                        row.group = g + 1;
                        row.source = std::max (0, indexIn (sources, group.source));
                        row.allocation = std::max (0, indexIn (allocations, group.allocation));
                        row.layerLow = roundToInt (member.minimum * 127.0f);
                        row.layerHigh = roundToInt (member.maximum * 127.0f);
                        row.layerFade = roundToInt (member.crossfade * 127.0f);
                    }
            }
            view.parts.push_back (row);
        }
        view.focused = layersPart;
        for (const auto& [note, velocity] : service.surfaceHeldNotes())
            view.held.push_back ({ note, velocity });
        stage = buildLayersPayload (view);
        stageCall = "set_layers";
    }
    else if (reducer.page() == layout.browse)
    {
        // No new page on the device: a row of results is eight labels and eight knob positions,
        // which is what this page already draws (see browseSlotViews), and set_values says it is
        // the browser so the rings carry no numbers (buildBrowseStatePayload).
        const auto hardware = service.browseSurface();
        const auto cursor = service.browsePosition();
        const auto results = service.browseResults();
        const auto rows = surface::browseWindow (results, cursor,
                                                 std::max (1, hardware.displayRows));
        const auto views = browseSlotViews (rows, cursor.index - cursor.firstVisible,
                                            hardware.displayColumns);

        labels = buildRackLabelPayload (browseTitleForDisplay (surface::browseTitle (
                                            service.browseFacets(), cursor.index, (int) results.size())),
                                        views);
        const auto row = cursor.index - cursor.firstVisible;
        state = buildBrowseStatePayload (clampTo (0, 7, row), views,
                                         row >= 0 && row < (int) rows.size() ? browseLineForDisplay (rows[(std::size_t) row])
                                                                             : std::string());
    }
    else if (reducer.page() == performancePage)
    {
        const auto t = service.surfaceTransport();
        PerformanceTransportView transport { t.playing, t.tempo, t.bar, t.beat, t.beatsPerBar,
                                             t.externalClock, t.clockLost,
                                             t.song, t.scene };

        PerformanceClipViews clipViews {};
        if (reducer.padBank() == 1)
        {
            const auto scenes = service.surfaceSceneNames();
            for (int i = 0; i < std::min (8, (int) scenes.size()); ++i)
                clipViews[(std::size_t) i] = { scenes[i], false, false, 0.0f };
        }
        else
        {
            const auto clips = service.surfaceClips();
            for (int i = 0; i < std::min (8, (int) clips.size()); ++i)
            {
                const auto& c = clips[i];
                clipViews[(std::size_t) i] = { c.name, c.active, c.pending, c.phase };
            }
        }

        labels = buildPerformanceLabelPayload (transport, clipViews);
        state = buildPerformanceStatePayload (reducer.activeSlot(), clipViews, transport);
    }
    else if (controlPages > 0 && reducer.page() < controlPages)
    {
        const auto& page = performance.pages[(size_t) (reducer.page())];
        const auto slots = service.surfaceSlots (page.pageId);
        RackSlotViews views {};
        for (int i = 0; i < std::min (8, (int) slots.size()); ++i)
        {
            const auto& s = slots[i];
            views[(std::size_t) i] = { s.shortLabel,
                                       (int) std::lround (s.position * 127.0f),
                                       s.assigned, s.resolved, s.valueText };
        }

        labels = buildRackLabelPayload ((page.name + service.surfaceChordTitle (reducer.padBank()))
                                            , views);
        // With each knob's value as the plug-in writes it, and which page of how many: the page
        // shows "2.40 kHz" rather than 88, and the page number in its bottom strip.
        state = buildRackStatePayload (reducer.activeSlot(), views, reducer.page() + 1, controlPages);
        // A laid-out page: where its widgets sit after the labels, what they show after the
        // values (Ctrl49ScreenLayout.h). Without one, the ADSR page says it is one.
        // Meters on it read the rack's peaks since the last redraw, as the METERS page does.
        layoutMeters = service.pageShowsMeters (page.pageId);
        host::InstrumentHostService::SurfaceMeters meters;
        if (layoutMeters)
            meters = service.takeSurfaceMeters();
        const auto widgets = service.surfaceLayoutViews (page.pageId, reducer.activeSlot(),
            [&meters] (const std::string& id) -> std::array<int, 2>
            {
                if (id == "@master")
                    return { metersLevelByte (meters.masterLeft), metersLevelByte (meters.masterRight) };
                for (const auto& reading : meters.parts)
                    if (reading.id == id)
                        return { metersLevelByte (reading.left), metersLevelByte (reading.right) };
                return { 0, 0 };
            });
        if (! widgets.empty())
            appendLayoutValues (state, widgets, appendLayoutLabels (labels, widgets));
        else if (page.envelopeLayout)
            state.push_back (1);
    }

    service.showLayoutMeters (layoutMeters);

    // Only bytes that changed travel — the display link is slow and redraws flicker.
    if (toHardware && session != nullptr)
    {
        // A send to a keyboard that was just unplugged, or that stopped answering, throws. This
        // runs on the interface timer, where nothing catches: the caches below still hold what
        // last arrived, so what failed is sent again, and the tick that sees the session's
        // failure disconnects.
        try
        {
            const auto group = chooserGroup >= 0 ? chooserGroup : pageGroup (layout);
            if (paintedGroup != group) { session->showNavigationGroup (group); paintedGroup = group; }
            const auto skin = service.controlScreenSkin();
            if (skin != lastSkin)
            {
                session->callLua ("set_skin", { static_cast<std::uint8_t> (skin) }, true);
                lastSkin = skin;
            }
            if (! stage.empty())
            {
                if (stage != lastStage || stageCall != lastStageCall)
                {
                    session->callLua (stageCall, stage, true);
                    lastStage = stage;
                    lastStageCall = stageCall;
                    lastLabels.clear();      // the knob page is sent whole when it comes back
                    lastState.clear();
                }
            }
            else
            {
                if (! labels.empty() && labels != lastLabels)
                {
                    session->callLua ("set_labels", labels, false);
                    lastLabels = labels;
                    lastStage.clear();
                    // The labels carry a laid-out page's widgets, and receiving them starts every
                    // widget at nothing: the values follow, changed or not, and with them the redraw.
                    lastState.clear();
                }
                if (! state.empty() && state != lastState)
                {
                    session->callLua ("set_values", state, true);
                    lastState = state;
                    lastStage.clear();
                }
            }
        }
        catch (const std::exception&)
        {
        }
    }

    // The app's screen gets the same bytes on the same rule. Emitting after the keyboard
    // was sent to keeps the device first in line; the order a person sees them in is the
    // order they happened.
    // A keyboard arriving or leaving changes nothing on the page, but it changes what the app
    // says about it — so that alone is a reason to send.
    const auto onKeyboard = currentState == State::connected;
    const auto knobPage = ! labels.empty() && ! state.empty();
    if ((knobPage && (labels != shownLabels || state != shownState || onKeyboard != shownOnKeyboard
                      || ! shownStage.empty()))
        || (! stage.empty() && (stage != shownStage || onKeyboard != shownOnKeyboard)))
    {
        shownOnKeyboard = onKeyboard;
        emitScreen (labels, state, stageCall, stage);
        shownLabels = std::move (labels);
        shownState = std::move (state);
        shownStage = std::move (stage);
    }
}

} // namespace conspire::ctrl49
