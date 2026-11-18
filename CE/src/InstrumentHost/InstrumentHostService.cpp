#include "InstrumentHostService.h"

#include "AtomicFileWrite.h"
#include "SharedJsonFile.h"
#include "PatchDiff.h"
#include "PluginSnapshotPath.h"
#include "VendorPresetDiscovery.h"
#include "SonicProbe.h"
#include "SonicAnalysisJob.h"
#include "SonicAnalysisWorker.h"
#include "EditorSnapshot.h"
#include "LiveWorkerDiagnostics.h"
#include "PluginWorkerBoundary.h"
#include "PluginWorkerCrashDumps.h"
#include "Performance/MicrotuningMidi.h"
#include "HostShow.h"
#include "HoSTageStageCommands.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace ceditor::host
{

namespace
{
std::mutex& hardwareClaimMutex()
{
    static std::mutex mutex;
    return mutex;
}

template <typename Callback>
bool withHardwareClaimLock (const juce::File& file, Callback&& callback)
{
    const std::scoped_lock inProcessGuard (hardwareClaimMutex());
    auto path = file.getFullPathName();
   #if JUCE_WINDOWS
    path = path.toLowerCase();
   #endif
    juce::InterProcessLock lock (
        "CEditorHardwareSurface-" + juce::String::toHexString (path.hashCode64()));
    if (! lock.enter (500))
        return false;
    struct Unlock { juce::InterProcessLock& lock; ~Unlock() { lock.exit(); } } unlock { lock };
    callback();
    return true;
}
}

namespace
{
bool prewarmWorkerEditorIfIdle (juce::AudioProcessor* processor, int quietMs)
{
    if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (processor))
        return worker->prewarmEditorIfIdle (quietMs);
    return true;
}
}

InstrumentHostService::InstrumentHostService (Options optionsToUse)
    : options (std::move (optionsToUse))
{
    // First, before anything reads the data folder: a rig the user asked to bring over from
    // where an earlier build kept it comes over now, while nothing here holds it open.
    adoptLegacyDataIfAsked();
    legacyOffered = legacyDataWorthOffering();
    loadShowState();
    playerHasStandalone = options.playerTemplate.hasStandalone();
    playerHasVst3 = options.playerTemplate.hasVst3();
    if (options.creator)
    {
        const auto helpers = player::helperNames (options.playerTemplate);
        creatorHasHelpers = helpers.contains ("CEditorPluginScanner") && helpers.contains ("CEditorPluginWorker");
        creatorHasInstaller = options.installerScript.existsAsFile() && innoCompiler().existsAsFile();
    }

    ctrl49::registerCtrl49Profile();
    loadMackieSection();
    loadSurfacePages();

    activeMarker = std::make_unique<ActiveHostingMarker> (options.dataDirectory);
    safeMode = std::make_unique<SafeMode> (options.dataDirectory);
    recovery = std::make_unique<SessionRecovery> (options.dataDirectory);

    // The pane's half of the editor-before-processor invariant: whatever path destroys an
    // instrument, its editor is torn down first, and its parameter sync stops listening
    // first too. Replacement re-shows and re-attaches afterwards (see the commit callback
    // in requestInstrument).
    rack.onInstrumentWillBeRemoved = [this] (const juce::String& partId, juce::AudioProcessor&)
    {
        if (soundComparison.active && soundComparison.partId == partId)
        {
            soundComparison = {};
            presetAuditionEvents.clear();
            presetAuditionHeldNotes.clear();
            presetAuditionPartId = {};
            presetAuditionPlaying = false;
        }
        editorVisits.erase(partId);
        partParameters.erase (partId);
        // The morph's endpoints were read through THIS plug-in; the next one reads its own.
        morphSamples.erase (partId);
        if (editorTargetIds.contains (partId))
            hideEditor (partId);
        if (floatingEditorIds.contains (partId))
        {
            floatingEditorIds.removeString (partId);
            if (options.editorWindows.close != nullptr)
                options.editorWindows.close (partId);
        }
    };
}

InstrumentHostService::~InstrumentHostService()
{
    if (performanceSavePending.exchange (false))
        savePerformance();
    // Changes going into the show, not yet written: the show is written now, while its
    // plug-ins can still be asked for their state.
    if (showSaveDueMs != 0)
    {
        showSaveDueMs = 1;
        tickShowSave();
    }
    if (playerThread.joinable())
        playerThread.join();   // a player half-copied is removed by the copy itself on failure
    productStop = true;        // Inno Setup is stopped; a copy finishes, or undoes itself
    if (productThread.joinable())
        productThread.join();
    *alive = false;
    // Told now rather than just before the join below: everything in between is time the
    // auditioner would otherwise spend starting on the next plug-in for a service that is going.
    analysisStopRequested = true;
    if (options.editorWindows.closeAll != nullptr)
        options.editorWindows.closeAll();
    // Hand the hardware back on the way out: a claim outliving its owner is what the heartbeat
    // timeout exists to recover from, not the normal path.
    releaseHardwareSurface();
    stopPresetAudition();
    stopAudio();
    if (libraryScanThread.joinable()) libraryScanThread.join();
    stopRequested.store (true);
    if (scanThread.joinable())
        scanThread.join();

    analysisStopRequested = true;
    if (analysisThread.joinable())
        analysisThread.join();
}

namespace
{
    /** Stage Lock is a native boundary, not just a hidden set of WebView buttons. Anything
        omitted here is treated as an edit to the rig and refused while playing. The list is
        deliberately small: performance gestures stay live; construction and configuration
        wait until Build is deliberately unlocked. */
    /** What only the HoSTage editor does (docs/design/hostage-creator-editor-player.md): make or
        change screens and control pages, describe a controller, and build. A player keeps
        everything else — adding instruments and effects, changing the setlist — and Stage Lock
        restricts those as it always has. Unlike Stage Lock's list this one names what is
        refused, because a player is nearly everything; CE/web/test/hostagePlayerRole.test.js
        holds every page, surface and project command in this file to one side or the other, so a
        new one cannot slip past by not being listed. */
    bool isEditorOnlyCommand (const juce::String& command, const juce::var& payload)
    {
        static const juce::StringArray editorOnly {
            "addControlPage", "removeControlPage", "renameControlPage", "generateControlPages",
            "setControlPagePreset", "assignControlSlot", "assignSurfaceControl", "clearControlSlot",
            "learnControlSlotParameter", "quickLearnParameter", "setFaderLayers", "setPadLayers",
            "setUserSurface", "clearUserSurface", "learnUserSurface", "finishUserSurfaceLearn",
            "setHostProject", "buildHostProduct", "createPlayer",
            "installCreatorLicence", "removeCreatorLicence",
        };
        if (editorOnly.contains (command))
            return true;

        // A slot's options are mostly what the page shows and how the knob maps onto the
        // parameter — the editor's. How the physical control sends MIDI is the keyboard's, and a
        // player on a different keyboard from the one the show was made on has to say so.
        if (command == "setControlSlotOptions")
            for (const char* field : { "rangeMin", "rangeMax", "inverted", "bipolar", "toggle",
                                       "steps", "label", "colour" })
                if (payload.hasProperty (field))
                    return true;
        return false;
    }

    juce::String editorOnlyRefusal (const juce::String& command)
    {
        if (command == "setHostProject" || command == "buildHostProduct" || command == "createPlayer"
            || command.endsWith ("CreatorLicence"))
            return "Building belongs to the HoSTage editor; a player cannot build.";
        return "Screens and control pages are made in the HoSTage editor; a player shows them and "
               "cannot change them ('" + command + "').";
    }

    juce::String editLabel (const juce::String& cmd)
    {
        static const juce::StringArray edits {
            "addPart", "removePart", "movePart", "unloadInstrument", "setCanvasPosition",
            "clearCanvasPositions", "editSelectedParts", "setPartMidiRules", "setPartMixer", "addControlPage", "removeControlPage",
            "renameControlPage", "assignControlSlot", "assignSurfaceControl", "generateControlPages", "clearControlSlot",
            "setControlSlotOptions", "clearControlSlotMidi", "transferChainBlock", "removeEffect", "moveEffect", "setEffectBypassed",
            "addLayerGroup", "removeLayerGroup", "setLayerGroup", "addLayerMember", "removeLayerMember",
            "setLayerMember", "addMacro", "removeMacro", "renameMacro", "addMacroTarget",
            "removeMacroTarget", "setMacroTargetOptions", "addModulationRoute", "setModulationRoute", "removeModulationRoute",
            "clearModulationRoutes", "addMidiLfo", "setMidiLfo", "removeMidiLfo", "addMidiLfoOutput",
            "setMidiLfoOutput", "removeMidiLfoOutput", "addEnvelope", "setEnvelope", "removeEnvelope",
            "addMseg", "setMseg", "removeMseg", "addRandomModulator", "setRandomModulator",
            "removeRandomModulator", "addBus", "removeBus", "renameBus", "setBusLevel",
            "setBusDestination", "setPartDestination", "addReturn", "removeReturn", "renameReturn",
            "setReturnLevel", "setSendLevel", "setExtraOut", "removeExtraOut", "setPartMidiSource",
            "addMidiSlot", "removeMidiSlot", "moveMidiSlot", "setMidiSlotBypassed", "setMidiSlotOptions",
            "setPartArp", "setPartMidiFx", "addPattern", "removePattern", "renamePattern",
            "setPatternOptions", "createPatternVariations", "addLane", "removeLane", "setLaneOptions",
            "clearLane", "euclidFill", "setStep", "toggleStep", "setStepParameterLock",
            "setStepCcLock", "removeStepLock", "clearStepLocks", "addClip", "removeClip",
            "setClipOptions", "clearGestureLanes", "removeMidiLoop", "removePerformanceTake", "addScene",
            "removeScene", "renameScene", "captureScene", "setSceneOptions", "setSceneClip",
            "addSetlistItem", "removeSetlistItem", "moveSetlistItem", "setSetlistItem", "setSetlistOptions",
            "addArrangementItem", "removeArrangementItem", "setArrangementItem", "moveArrangementItem", "setArrangementOptions",
            "setPresetAudition", "setPadLayers", "setPadActiveLayer", "setFaderLayers", "setFaderActiveLayer",
            "setPartKey"
        };
        if (! edits.contains (cmd)) return {};
        juce::String label;
        for (auto c : cmd)
        {
            if (c >= 'A' && c <= 'Z') label << ' ' << juce::String::charToString (c + ('a' - 'A'));
            else label << juce::String::charToString (c);
        }
        return label.substring (0, 1).toUpperCase() + label.substring (1);
    }

    void stripHistoryRuntime (juce::var& value)
    {
        if (auto* obj = value.getDynamicObject())
        {
            obj->removeProperty ("stateBlob");
            obj->removeProperty ("stateBlobHash");
            obj->removeProperty ("editorOpen");
            auto& properties = obj->getProperties();
            for (int i = 0; i < properties.size(); ++i) stripHistoryRuntime (*properties.getVarPointerAt (i));
        }
        else if (auto* array = value.getArray())
            for (auto& item : *array) stripHistoryRuntime (item);
    }

    /** Merges the arp fields a payload names into `arp`; absent fields keep their value.
        Shared by the part-level command and the per-slot one so "gate" can never come to
        mean two different things depending on which door it came through. */
    void applyArpFields (perf::ArpSettings& arp, const juce::var& payload,
                         const juce::DynamicObject& fields)
    {
        if (fields.hasProperty ("enabled"))      arp.enabled = (bool) payload["enabled"];
        if (fields.hasProperty ("mode"))         arp.mode = perf::ArpSettings::modeFromName (payload["mode"].toString());
        if (fields.hasProperty ("stepsPerBeat")) arp.stepsPerBeat = juce::jlimit (1, 16, (int) payload["stepsPerBeat"]);
        if (fields.hasProperty ("gate"))         arp.gate = juce::jlimit (0.05f, 1.0f, (float) (double) payload["gate"]);
        if (fields.hasProperty ("swing"))        arp.swing = juce::jlimit (0.0f, 0.75f, (float) (double) payload["swing"]);
        if (fields.hasProperty ("repeat")) arp.repeat = juce::jlimit (1, 4, (int) payload["repeat"]);
        if (fields.hasProperty ("transpose")) arp.transpose = juce::jlimit (-12, 12, (int) payload["transpose"]);
        if (fields.hasProperty ("inversion")) arp.inversion = juce::jlimit (0, 15, (int) payload["inversion"]);
        if (fields.hasProperty ("randomPercent")) arp.randomPercent = juce::jlimit (0, 100, (int) payload["randomPercent"]);
        if (fields.hasProperty ("octaves"))      arp.octaves = juce::jlimit (1, 4, (int) payload["octaves"]);
        if (fields.hasProperty ("latch"))        arp.latch = (bool) payload["latch"];
        if (fields.hasProperty ("constrainToScale")) arp.constrainToScale = (bool) payload["constrainToScale"];
        if (fields.hasProperty ("patternSemitones")) arp.patternSemitones = (bool) payload["patternSemitones"];

        if (fields.hasProperty ("velocityPattern"))
        {
            arp.velocityPattern.clear();
            if (const auto* velocities = payload["velocityPattern"].getArray())
                for (const auto& velocity : *velocities)
                {
                    if (arp.velocityPattern.size() >= perf::ArpEngine::maxPatternSteps)
                        break;
                    // 0 is a rest, drawable from the grid; the engine skips it.
                    arp.velocityPattern.add (juce::jlimit (0, 127, (int) velocity));
                }
        }

        if (fields.hasProperty ("degreePattern"))
        {
            arp.degreePattern.clear();
            if (const auto* degrees = payload["degreePattern"].getArray())
                for (const auto& degree : *degrees)
                {
                    if (arp.degreePattern.size() >= perf::ArpEngine::maxPatternSteps)
                        break;
                    // -1 is a drawn rest; anything else picks a held-pool degree.
                    arp.degreePattern.add (juce::jlimit (-1, 63, (int) degree));
                }
        }

        // The lane's other rows, each clamped to what the engine plays.
        const auto row = [&payload, &fields] (const char* key, int low, int high, juce::Array<int>& into)
        {
            if (! fields.hasProperty (key))
                return;
            into.clear();
            if (const auto* values = payload[key].getArray())
                for (const auto& value : *values)
                    if (into.size() < perf::ArpEngine::maxPatternSteps)
                        into.add (juce::jlimit (low, high, (int) value));
        };
        row ("ratchetPattern", 1, 4, arp.ratchetPattern);
        row ("tiePattern", 0, 1, arp.tiePattern);
        row ("octavePattern", -10, 10, arp.octavePattern);
        row ("chancePattern", 0, 100, arp.chancePattern);
        if (fields.hasProperty ("feel"))
        {
            const auto feel = payload["feel"].toString();
            arp.feel = feel == "triplet" || feel == "dotted" ? feel : "straight";
        }
    }

    /** The note-shaping fields, same contract. */
    void applyMidiFxFields (perf::MidiFxSettings& fx, const juce::var& payload,
                            const juce::DynamicObject& fields)
    {
        if (fields.hasProperty ("transpose"))        fx.transpose = juce::jlimit (-48, 48, (int) payload["transpose"]);
        if (fields.hasProperty ("transposeMode"))    fx.transposeMode = payload["transposeMode"].toString() == "diatonic"
                                                                          ? "diatonic" : "chromatic";
        if (fields.hasProperty ("constrainToScale")) fx.constrainToScale = (bool) payload["constrainToScale"];
        if (fields.hasProperty ("scaleRoot"))        fx.scaleRoot = juce::jlimit (0, 11, (int) payload["scaleRoot"]);
        if (fields.hasProperty ("scaleType"))        fx.scaleType = payload["scaleType"].toString();
        if (fields.hasProperty ("scaleFold"))        fx.scaleFold = payload["scaleFold"].toString() == "drop" ? "drop" : "snap";
        if (fields.hasProperty ("followSongKey"))    fx.followSongKey = (bool) payload["followSongKey"];
        if (fields.hasProperty ("chord"))
        {
            // Alone, "chord" still speaks its old one-field language (off / a shape /
            // custom keys) — the part-level setter, control pages and panels all send it.
            // Beside "chordFollow" it only picks the follow shape.
            const auto type = perf::MidiFxSettings::chordTypeFromName (payload["chord"].toString());
            if (! fields.hasProperty ("chordFollow"))
                fx.applyLegacyChord (type);
            else if (type != perf::MidiFxSettings::ChordType::off
                     && type != perf::MidiFxSettings::ChordType::keyChords)
                fx.chord = type;
        }
        if (fields.hasProperty ("chordFollow"))      fx.chordFollow = (bool) payload["chordFollow"];
        if (fields.hasProperty ("chordFollowLow"))   fx.chordFollowLow = juce::jlimit (0, 127, (int) payload["chordFollowLow"]);
        if (fields.hasProperty ("chordFollowHigh"))  fx.chordFollowHigh = juce::jlimit (0, 127, (int) payload["chordFollowHigh"]);
        if (fx.chordFollowLow > fx.chordFollowHigh)
            std::swap (fx.chordFollowLow, fx.chordFollowHigh);
        if (fields.hasProperty ("chordInversion"))   fx.chordInversion = juce::jlimit (0, 3, (int) payload["chordInversion"]);
        if (fields.hasProperty ("chordVoicing"))     fx.chordVoicing = perf::MidiFxSettings::chordVoicingFromName (payload["chordVoicing"].toString());
        if (fields.hasProperty ("chordVoiceLeading")) fx.chordVoiceLeading = (bool) payload["chordVoiceLeading"];
        if (fields.hasProperty ("chordBass"))        fx.chordBass = (bool) payload["chordBass"];
        if (fields.hasProperty ("chordTopAccent"))   fx.chordTopAccent = juce::jlimit (0, 40, (int) payload["chordTopAccent"]);
        if (fields.hasProperty ("chordKeyMap"))      fx.chordKeyMap = (bool) payload["chordKeyMap"];
        if (fields.hasProperty ("chordPads"))        fx.chordPads = (bool) payload["chordPads"];
        if (fields.hasProperty ("chordProgression")) fx.chordProgression = (bool) payload["chordProgression"];
        if (fields.hasProperty ("progressionAdvance"))
            fx.progressionAdvance = payload["progressionAdvance"].toString() == "pedal" ? "pedal" : "key";
        if (fields.hasProperty ("progressionLow"))   fx.progressionLow = juce::jlimit (0, 127, (int) payload["progressionLow"]);
        if (fields.hasProperty ("progressionHigh"))  fx.progressionHigh = juce::jlimit (0, 127, (int) payload["progressionHigh"]);
        if (fx.progressionLow > fx.progressionHigh)
            std::swap (fx.progressionLow, fx.progressionHigh);
        if (fields.hasProperty ("chordSet") || fields.hasProperty ("keyMap")
            || fields.hasProperty ("padMap") || fields.hasProperty ("progression"))
        {
            // The set and the map arrive whole, and go through the same reader a saved
            // Performance does, so a key pointing past the set is dropped the same way.
            const auto current = perf::midiFxToVar (fx);
            auto* both = new juce::DynamicObject();
            both->setProperty ("chordFollow", fx.chordFollow);
            both->setProperty ("chordSet", fields.hasProperty ("chordSet") ? payload["chordSet"]
                                                                           : current["chordSet"]);
            both->setProperty ("keyMap", fields.hasProperty ("keyMap") ? payload["keyMap"]
                                                                       : current["keyMap"]);
            both->setProperty ("padMap", fields.hasProperty ("padMap") ? payload["padMap"]
                                                                       : current["padMap"]);
            both->setProperty ("progression", fields.hasProperty ("progression") ? payload["progression"]
                                                                                 : current["progression"]);
            perf::MidiFxSettings parsed;
            perf::midiFxFromVar (juce::var (both), parsed);
            fx.chordSet = parsed.chordSet;
            fx.keyMap = parsed.keyMap;
            fx.padMap = parsed.padMap;
            fx.progression = parsed.progression;
        }
        if (fields.hasProperty ("velocityFixed"))    fx.velocityFixed = juce::jlimit (0, 127, (int) payload["velocityFixed"]);
        if (fields.hasProperty ("velocityScale"))    fx.velocityScale = juce::jlimit (0.1f, 2.0f, (float) (double) payload["velocityScale"]);
        if (fields.hasProperty ("responseProfileName"))
            fx.responseProfileName = payload["responseProfileName"].toString().trim().substring (0, 80);
        if (fields.hasProperty ("velocityCurve"))
            fx.velocityCurve = perf::MidiFxSettings::responseCurveFromName (
                                   payload["velocityCurve"].toString());
        if (fields.hasProperty ("velocityInputMin"))  fx.velocityInputMin = juce::jlimit (1, 127, (int) payload["velocityInputMin"]);
        if (fields.hasProperty ("velocityInputMax"))  fx.velocityInputMax = juce::jlimit (1, 127, (int) payload["velocityInputMax"]);
        if (fields.hasProperty ("velocityOutputMin")) fx.velocityOutputMin = juce::jlimit (1, 127, (int) payload["velocityOutputMin"]);
        if (fields.hasProperty ("velocityOutputMax")) fx.velocityOutputMax = juce::jlimit (1, 127, (int) payload["velocityOutputMax"]);
        if (fx.velocityInputMin > fx.velocityInputMax)
            std::swap (fx.velocityInputMin, fx.velocityInputMax);
        if (fx.velocityOutputMin > fx.velocityOutputMax)
            std::swap (fx.velocityOutputMin, fx.velocityOutputMax);
        if (fields.hasProperty ("velocityCurveValues"))
        {
            fx.velocityCurveValues.clearQuick();
            if (const auto* values = payload["velocityCurveValues"].getArray())
                for (const auto& value : *values)
                {
                    if (fx.velocityCurveValues.size() >= perf::MidiFxSettings::responseCurvePoints)
                        break;
                    fx.velocityCurveValues.add (juce::jlimit (0, 127, (int) value));
                }
        }

        if (fields.hasProperty ("expressionEnabled")) fx.expressionEnabled = (bool) payload["expressionEnabled"];
        if (fields.hasProperty ("expressionSource"))
        {
            const auto source = payload["expressionSource"].toString();
            const juce::StringArray sources { "cc", "channel pressure", "poly aftertouch" };
            if (sources.contains (source))
                fx.expressionSource = source;
        }
        if (fields.hasProperty ("expressionCc")) fx.expressionCc = juce::jlimit (0, 127, (int) payload["expressionCc"]);
        if (fields.hasProperty ("expressionCurve"))
            fx.expressionCurve = perf::MidiFxSettings::responseCurveFromName (
                                     payload["expressionCurve"].toString());
        if (fields.hasProperty ("expressionInputMin"))  fx.expressionInputMin = juce::jlimit (0, 127, (int) payload["expressionInputMin"]);
        if (fields.hasProperty ("expressionInputMax"))  fx.expressionInputMax = juce::jlimit (0, 127, (int) payload["expressionInputMax"]);
        if (fields.hasProperty ("expressionOutputMin")) fx.expressionOutputMin = juce::jlimit (0, 127, (int) payload["expressionOutputMin"]);
        if (fields.hasProperty ("expressionOutputMax")) fx.expressionOutputMax = juce::jlimit (0, 127, (int) payload["expressionOutputMax"]);
        if (fx.expressionInputMin > fx.expressionInputMax)
            std::swap (fx.expressionInputMin, fx.expressionInputMax);
        if (fx.expressionOutputMin > fx.expressionOutputMax)
            std::swap (fx.expressionOutputMin, fx.expressionOutputMax);
        if (fields.hasProperty ("expressionCurveValues"))
        {
            fx.expressionCurveValues.clearQuick();
            if (const auto* values = payload["expressionCurveValues"].getArray())
                for (const auto& value : *values)
                {
                    if (fx.expressionCurveValues.size() >= perf::MidiFxSettings::responseCurvePoints)
                        break;
                    fx.expressionCurveValues.add (juce::jlimit (0, 127, (int) value));
                }
        }
    }

    /** What a hardware patch record targets. A plug-in has a class identity; a synth on a
        cable has nothing of the kind, so the best available stand-in is used and the record
        says which: the device profile it was linked to, or failing that the port it was
        reached through. "hw:" keeps it out of the catalogue's namespace — no lookup will
        ever mistake it for a class, and the availability check knows to leave it alone. */
    juce::String hardwarePatchTarget (const RackPart& part)
    {
        const auto identity = part.deviceProfileId.isNotEmpty() ? part.deviceProfileId
                                                                : part.midiOutputName;
        return identity.isEmpty() ? juce::String ("hw:")
                                  : "hw:" + identity.trim().toLowerCase();
    }

    juce::String hardwareInstrumentName (const RackPart& part)
    {
        return part.deviceProfileId.isNotEmpty() ? part.deviceProfileId
             : part.midiOutputName.isNotEmpty()  ? part.midiOutputName
                                                 : juce::String ("External hardware");
    }

    /** The later note modules' fields. Clamped here as well as in the codec because a command
        arrives from a WebView and a codec only sees what was written to disk — an echo asked
        for four hundred repeats has to be refused at the door, not on the next load. */
    void applyNoteModuleFields (perf::NoteModuleSettings& mod, const juce::var& payload,
                                const juce::DynamicObject& fields)
    {
        if (fields.hasProperty ("echoRepeats"))    mod.echoRepeats = juce::jlimit (0, 8, (int) payload["echoRepeats"]);
        if (fields.hasProperty ("echoStepBeats"))  mod.echoStepBeats = juce::jlimit (0.03125, 4.0, (double) payload["echoStepBeats"]);
        if (fields.hasProperty ("echoFeedback"))   mod.echoFeedback = juce::jlimit (0.1f, 1.0f, (float) (double) payload["echoFeedback"]);
        if (fields.hasProperty ("echoTranspose"))  mod.echoTranspose = juce::jlimit (-12, 12, (int) payload["echoTranspose"]);
        if (fields.hasProperty ("strumBeats"))     mod.strumBeats = juce::jlimit (0.0, 1.0, (double) payload["strumBeats"]);
        if (fields.hasProperty ("strumDown"))
        {
            mod.strumDown = (bool) payload["strumDown"];
            mod.strumPattern = mod.strumDown ? perf::NoteModuleSettings::StrumPattern::descending
                                             : perf::NoteModuleSettings::StrumPattern::ascending;
        }
        if (fields.hasProperty ("strumPattern"))
        {
            mod.strumPattern = perf::NoteModuleSettings::strumPatternFromName (payload["strumPattern"].toString());
            mod.strumDown = mod.strumPattern == perf::NoteModuleSettings::StrumPattern::descending;
        }
        if (fields.hasProperty ("strumCurve"))     mod.strumCurve = juce::jlimit (-1.0f, 1.0f, (float) (double) payload["strumCurve"]);
        if (fields.hasProperty ("strumVelocityRamp")) mod.strumVelocityRamp = juce::jlimit (-64, 64, (int) payload["strumVelocityRamp"]);
        if (fields.hasProperty ("strumGuitar"))    mod.strumGuitar = (bool) payload["strumGuitar"];
        if (fields.hasProperty ("strumHarderFaster")) mod.strumHarderFaster = (bool) payload["strumHarderFaster"];
        if (fields.hasProperty ("strumRepeatPerBeat"))
        {
            const auto repeat = juce::jlimit (0, 4, (int) payload["strumRepeatPerBeat"]);
            mod.strumRepeatPerBeat = repeat == 1 ? 0 : repeat;
        }
        if (fields.hasProperty ("humanizeLayBackBeats")) mod.humanizeLayBackBeats = juce::jlimit (0.0, 0.125, (double) payload["humanizeLayBackBeats"]);
        if (fields.hasProperty ("humanizeSwing"))  mod.humanizeSwing = juce::jlimit (0.0f, 0.75f, (float) (double) payload["humanizeSwing"]);
        if (fields.hasProperty ("humanizeSwingGrid")) mod.humanizeSwingGrid = (double) payload["humanizeSwingGrid"] >= 0.375 ? 0.5 : 0.25;
        if (fields.hasProperty ("humanizeAccent")) mod.humanizeAccent = juce::jlimit (0, 40, (int) payload["humanizeAccent"]);
        if (fields.hasProperty ("humanizeFreeze")) mod.humanizeFreeze = (bool) payload["humanizeFreeze"];
        if (fields.hasProperty ("humanizeSeed"))   mod.humanizeSeed = juce::jlimit (1, 9999, (int) payload["humanizeSeed"]);
        if (fields.hasProperty ("humanizeTimingBeats")) mod.humanizeTimingBeats = juce::jlimit (0.0, 0.25, (double) payload["humanizeTimingBeats"]);
        if (fields.hasProperty ("humanizeVelocity"))    mod.humanizeVelocity = juce::jlimit (0, 64, (int) payload["humanizeVelocity"]);
        if (fields.hasProperty ("humanizeGatePercent")) mod.humanizeGatePercent = juce::jlimit (0, 100, (int) payload["humanizeGatePercent"]);
        if (fields.hasProperty ("humanizePreserveChords")) mod.humanizePreserveChords = (bool) payload["humanizePreserveChords"];
        if (fields.hasProperty ("humanizeProtectBeats")) mod.humanizeProtectBeats = (bool) payload["humanizeProtectBeats"];
        if (fields.hasProperty ("chance"))         mod.chance = juce::jlimit (0.0f, 1.0f, (float) (double) payload["chance"]);
        if (fields.hasProperty ("lengthBeats"))    mod.lengthBeats = juce::jlimit (0.0, 8.0, (double) payload["lengthBeats"]);
        if (fields.hasProperty ("legato"))         mod.legato = (bool) payload["legato"];
        if (fields.hasProperty ("latchOn"))        mod.latchOn = (bool) payload["latchOn"];
        if (fields.hasProperty ("echoFeel"))
        {
            const auto feel = payload["echoFeel"].toString();
            mod.echoFeel = feel == "dotted" || feel == "triplet" ? feel : "straight";
        }
        if (fields.hasProperty ("echoScaleClimb")) mod.echoScaleClimb = (bool) payload["echoScaleClimb"];
        if (fields.hasProperty ("echoShorter"))    mod.echoShorter = (bool) payload["echoShorter"];
        if (fields.hasProperty ("echoFloor"))      mod.echoFloor = juce::jlimit (1, 127, (int) payload["echoFloor"]);
        if (fields.hasProperty ("chanceKeepDownbeats")) mod.chanceKeepDownbeats = (bool) payload["chanceKeepDownbeats"];
        if (fields.hasProperty ("chanceSoftFirst")) mod.chanceSoftFirst = (bool) payload["chanceSoftFirst"];
        if (fields.hasProperty ("lengthMode"))
        {
            const auto mode = payload["lengthMode"].toString();
            mod.lengthMode = mode == "at most" || mode == "at least" ? mode : "fixed";
        }
        if (fields.hasProperty ("latchMode"))
        {
            const auto mode = payload["latchMode"].toString();
            mod.latchMode = mode == "add" || mode == "toggle" ? mode : "replace";
        }
        if (fields.hasProperty ("latchPedalRelease")) mod.latchPedalRelease = (bool) payload["latchPedalRelease"];
        const juce::StringArray mpeFormats { "mpe", "poly aftertouch", "channel pressure", "cc" };
        const juce::StringArray mpeAxes { "pressure", "timbre", "pitch bend" };
        const juce::StringArray mpeCollapseModes { "latest", "highest", "average" };
        if (fields.hasProperty ("mpeEnabled")) mod.mpeEnabled = (bool) payload["mpeEnabled"];
        if (fields.hasProperty ("mpeInput") && mpeFormats.contains (payload["mpeInput"].toString()))
            mod.mpeInput = payload["mpeInput"].toString();
        if (fields.hasProperty ("mpeOutput") && mpeFormats.contains (payload["mpeOutput"].toString()))
            mod.mpeOutput = payload["mpeOutput"].toString();
        if (fields.hasProperty ("mpeInputAxis") && mpeAxes.contains (payload["mpeInputAxis"].toString()))
            mod.mpeInputAxis = payload["mpeInputAxis"].toString();
        if (fields.hasProperty ("mpeOutputAxis") && mpeAxes.contains (payload["mpeOutputAxis"].toString()))
            mod.mpeOutputAxis = payload["mpeOutputAxis"].toString();
        if (fields.hasProperty ("mpeInputCc"))       mod.mpeInputCc = juce::jlimit (0, 127, (int) payload["mpeInputCc"]);
        if (fields.hasProperty ("mpeOutputCc"))      mod.mpeOutputCc = juce::jlimit (0, 127, (int) payload["mpeOutputCc"]);
        if (fields.hasProperty ("mpeOutputChannel")) mod.mpeOutputChannel = juce::jlimit (1, 16, (int) payload["mpeOutputChannel"]);
        if (fields.hasProperty ("mpeMemberFirst"))   mod.mpeMemberFirst = juce::jlimit (1, 16, (int) payload["mpeMemberFirst"]);
        if (fields.hasProperty ("mpeMemberLast"))    mod.mpeMemberLast = juce::jlimit (1, 16, (int) payload["mpeMemberLast"]);
        if (mod.mpeMemberFirst > mod.mpeMemberLast)
            std::swap (mod.mpeMemberFirst, mod.mpeMemberLast);
        if (fields.hasProperty ("mpeCollapse") && mpeCollapseModes.contains (payload["mpeCollapse"].toString()))
            mod.mpeCollapse = payload["mpeCollapse"].toString();
        if (fields.hasProperty ("articulationEnabled"))
            mod.articulationEnabled = (bool) payload["articulationEnabled"];
        if (fields.hasProperty ("articulationMapName"))
            mod.articulationMapName = payload["articulationMapName"].toString().trim()
                                          .substring (0, 80);
        if (fields.hasProperty ("articulations"))
        {
            mod.articulations.clearQuick();
            const juce::StringArray articulationTypes { "keyswitch", "program change", "cc" };
            if (const auto* entries = payload["articulations"].getArray())
                for (const auto& entry : *entries)
                {
                    if (mod.articulations.size() >= perf::ArticulationManagerEngine::maxArticulations
                        || ! entry.isObject())
                        break;
                    perf::NoteModuleSettings::Articulation articulation;
                    articulation.articulationId = entry.getProperty ("articulationId", {}).toString();
                    if (articulation.articulationId.isEmpty())
                        articulation.articulationId = juce::Uuid().toDashedString();
                    articulation.name = entry.getProperty ("name", "Articulation").toString().trim()
                                            .substring (0, 80);
                    if (articulation.name.isEmpty())
                        articulation.name = "Articulation";
                    articulation.triggerNote = juce::jlimit (0, 127,
                        (int) entry.getProperty ("triggerNote", 24));
                    articulation.triggerChannel = juce::jlimit (0, 16,
                        (int) entry.getProperty ("triggerChannel", 0));
                    const auto type = entry.getProperty ("type", "keyswitch").toString();
                    articulation.type = articulationTypes.contains (type) ? type : "keyswitch";
                    articulation.outputChannel = juce::jlimit (0, 16,
                        (int) entry.getProperty ("outputChannel", 0));
                    articulation.keyswitchNote = juce::jlimit (0, 127,
                        (int) entry.getProperty ("keyswitchNote", articulation.triggerNote));
                    articulation.keyswitchVelocity = juce::jlimit (1, 127,
                        (int) entry.getProperty ("keyswitchVelocity", 100));
                    articulation.program = juce::jlimit (0, 127,
                        (int) entry.getProperty ("program", 0));
                    articulation.bankMsb = juce::jlimit (-1, 127,
                        (int) entry.getProperty ("bankMsb", -1));
                    articulation.bankLsb = juce::jlimit (-1, 127,
                        (int) entry.getProperty ("bankLsb", -1));
                    articulation.controller = juce::jlimit (0, 127,
                        (int) entry.getProperty ("controller", 0));
                    articulation.controllerValue = juce::jlimit (0, 127,
                        (int) entry.getProperty ("controllerValue", 127));
                    mod.articulations.add (std::move (articulation));
                }
        }
    }
} // namespace

void InstrumentHostService::handleCommand (const juce::var& payload)
{
    const auto cmd = payload.getProperty ("cmd", {}).toString();
    const auto outermostCommand = ! handlingCommand;
    const juce::ScopedValueSetter<bool> handlingScope (handlingCommand, true);
    if (outermostCommand)
        recordPerformanceAction (payload);

    // Listening on the CHANGES page is an audition: anything else done to the rig first puts
    // back what was there, so a save, a parameter set or a load never captures the blend.
    if (changesListen.active && cmd != "surfaceInput" && ! cmd.startsWith ("get"))
        stopChangesListen();

    if (cmd == "getState")
    {
        if (! sessionRestored)
            restoreSession();
        emitState();
        return;
    }

    if (cmd == "setStageLock")
    {
        const auto requested = (bool) payload.getProperty ("enabled", true);
        if (requested)
        {
            stageLocked = true;
            stageUnlockStartedMs = 0.0;
            // The stage screen is the whole window: a docked editor left open in Build would
            // take half of it, and opening one is a Build action. Floating windows stay put.
            hideEditor ({});
            emitState();
            return;
        }

        const auto heldMs = stageUnlockStartedMs > 0.0
                              ? juce::Time::getMillisecondCounterHiRes() - stageUnlockStartedMs
                              : 0.0;
        if (stageLocked && heldMs < stageUnlockHoldMs)
        {
            stageUnlockStartedMs = 0.0;
            emitError ("Hold Build for one second to leave Stage Lock.");
            emitState();
            return;
        }

        stageLocked = false;
        stageUnlockStartedMs = 0.0;
        emitState();
        return;
    }

    if (cmd == "beginStageUnlock")
    {
        if (stageLocked && stageUnlockStartedMs <= 0.0)
            stageUnlockStartedMs = juce::Time::getMillisecondCounterHiRes();
        return;
    }

    if (cmd == "cancelStageUnlock")
    {
        stageUnlockStartedMs = 0.0;
        return;
    }

    if (stageLocked && ! isStageSafeCommand (cmd))
    {
        emitError ("Stage Lock blocked '" + cmd
                   + "'. Hold Build for one second before changing the rig.");
        emitState();
        return;
    }

    if (cmd == "setTryAsPlayer")
    {
        if (options.player)
        {
            emitError ("This is a player: there is no editor to go back to.");
            emitState();
            return;
        }
        tryingPlayer = payload.getDynamicObject() != nullptr
                         && payload.getDynamicObject()->hasProperty ("on")
                       ? (bool) payload["on"] : ! tryingPlayer;
        emitState();
        return;
    }

    if (isPlayer() && isEditorOnlyCommand (cmd, payload))
    {
        emitError (editorOnlyRefusal (cmd));
        emitState();
        return;
    }

    // The rig an earlier build kept in the folder every product shared. Bringing it over waits
    // for the next start: copied now, it would be overwritten by this session's next save.
    if (cmd == "adoptLegacyData" || cmd == "declineLegacyData")
    {
        if (! legacyOffered)
        {
            emitError ("There is no earlier HoSTage data to bring over.");
            return;
        }
        writeLegacyDecision (cmd == "adoptLegacyData" ? "adopt" : "declined", {});
        emitState();
        return;
    }

    if (cmd == "createPlayer")
    {
        createPlayer (payload);
        return;
    }

    if (cmd == "saveShow" || cmd == "openShow" || cmd == "importShow" || cmd == "exportShow"
        || cmd == "revertShow" || cmd == "deleteShow" || cmd == "setShowChanges" || cmd == "refreshShows")
    {
        handleShowCommand (cmd, payload);
        return;
    }

    if (cmd == "undoHostEdit" || cmd == "redoHostEdit")
    {
        restoreEditHistory (cmd == "redoHostEdit", (int) payload.getProperty ("steps", 1));
        return;
    }

    if (cmd == "checkSetlistSoundcheck" || cmd == "startSoundcheck" || cmd == "finishSoundcheck")
    {
        if (! requireFeature (licensing::Feature::scenesAndSetlists)) return;
        if (cmd == "checkSetlistSoundcheck") checkSetlistSoundcheck();
        else if (cmd == "startSoundcheck") startSoundcheck (payload.getProperty ("itemId", {}).toString());
        else finishSoundcheck();
        emitState();
        return;
    }

    // Never snapshot note traffic, meters, transport ticks or live parameter gestures.
    // Only stopped Build edits need document history; other mutations establish a boundary.
    const auto candidateLabel = outermostCommand && ! restoringEditHistory ? editLabel (cmd) : juce::String();
    const auto label = candidateLabel.isNotEmpty() && historyBlockedReason().isEmpty() ? candidateLabel : juce::String();
    static const juce::StringArray historyBoundaries {
        "auditionLibraryRecord",
        "startSoundComparison", "stepSoundComparison", "keepSoundComparison", "cancelSoundComparison",
        "applyVersion", "morphVersions", "setMorph", "clearMorph", "setMacroValue", "setMasterLevel", "setMasterEq",
        "setControlSlotValue", "importScalaTuning", "resetMicrotuning", "setMicrotuning", "setPartMicrotuning",
        "setHardwareConfig", "clearHardware", "clearHardwarePatch", "setHardwareRestorePolicy",
        "learnControlSlotMidi", "learnControlSlotParameter", "learnSurfaceControl", "quickLearnParameter",
        "captureRecentMidi", "freezeMidiClip", "finishMidiLoop", "finishGestureRecording", "finishPerformanceRecording"
    };
    if (outermostCommand && ! restoringEditHistory
        && (historyBoundaries.contains (cmd) || (candidateLabel.isNotEmpty() && label.isEmpty())))
        editHistory.clear();
    const auto beforeModel = label.isNotEmpty() ? historyModel() : juce::String();
    if (label.isNotEmpty() && editHistory.expectedModel.isNotEmpty()
        && editHistory.expectedModel != beforeModel)
        editHistory.clear();
    juce::String group;
    if (label.isNotEmpty() && cmd.startsWith ("set") && ! cmd.startsWith ("setStep") && cmd != "setSceneClip")
    {
        group = cmd;
        if (const auto* object = payload.getDynamicObject())
            for (const auto& property : object->getProperties())
            {
                const auto name = property.name.toString();
                group += ":" + name;
                if (name.endsWith ("Id") || name == "index" || name == "key") group += "=" + property.value.toString();
            }
    }
    const auto editTime = juce::Time::getMillisecondCounterHiRes();
    const bool mergingEdit = ! group.isEmpty() && editHistory.redo.empty() && ! editHistory.undo.empty()
        && editHistory.undo.back().group == group && editTime - editHistory.undo.back().time < 600.0;
    // Only an edit that removes a processor needs its live opaque state for undo.
    // Metadata edits retain the processor; capturing every VST here can stall zone editing.
    const bool removesProcessor = (cmd == "editSelectedParts" && payload["field"].toString() == "remove") || cmd == "removePart" || cmd == "unloadInstrument"
        || cmd == "removeEffect" || cmd == "removeBus" || cmd == "removeReturn";
    const auto beforeEdit = label.isNotEmpty() && ! mergingEdit
        ? historySnapshot (removesProcessor) : juce::String();
    const juce::ScopeGuard finishHistory { [&, this]
    {
        if (label.isEmpty() || restoringEditHistory) return;
        const auto after = historyModel();
        if (after == beforeModel) return; // refused commands and no-ops do not create steps
        if (label.isNotEmpty() && historyPendingLoads == 0)
        {
            editHistory.record ({ beforeEdit, label, group, editTime });
        }
        else editHistory.clear(); // an untracked edit cannot leave a stale checkpoint behind
        editHistory.expectedModel = after;
        emitState();
    } };

    if (cmd == "startPerformanceRecording")
    {
        startPerformanceRecording (payload.getProperty ("name", {}).toString());
        return;
    }
    if (cmd == "finishPerformanceRecording")
    {
        finishPerformanceRecording();
        return;
    }
    if (cmd == "cancelPerformanceRecording")
    {
        cancelPerformanceRecording();
        return;
    }
    if (cmd == "removePerformanceTake")
    {
        const auto takeId = payload.getProperty ("takeId", {}).toString();
        if (performanceReplay.state != PerformanceReplayRuntime::State::idle
            && performanceReplay.take.takeId == takeId)
            stopPerformanceReplay (false);
        auto& takes = const_cast<Performance&> (rack.getPerformance()).performanceTakes;
        for (int i = takes.size(); --i >= 0;)
            if (takes.getReference (i).takeId == takeId)
            {
                takes.remove (i);
                savePerformance();
                emitState();
                return;
            }
        emitError ("That performance take no longer exists.");
        return;
    }
    if (cmd == "replayPerformanceTake")
    {
        startPerformanceReplay (payload.getProperty ("takeId", {}).toString());
        return;
    }
    if (cmd == "stopPerformanceReplay")
    {
        stopPerformanceReplay();
        return;
    }
    if (cmd == "surfacePerformanceEncoder")
    {
        nudgePerformanceEncoder (
            (SurfaceEncoder) juce::jlimit (0, (int) SurfaceEncoder::masterLevel,
                                            (int) payload.getProperty ("encoder", 0)),
            juce::jlimit (-127, 127, (int) payload.getProperty ("delta", 0)));
        return;
    }
    if (cmd == "setControlPagePreset")
    {
        // Ties a page to the preset a part has loaded now ("show this page with Warm Pad"),
        // or unties it when no part is given.
        const auto pageId = payload.getProperty ("pageId", {}).toString();
        if (rack.getPerformance().findPage (pageId) == nullptr)
        {
            emitError ("Unknown control page.");
            return;
        }
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto* part = partId.isNotEmpty() ? rack.getPerformance().findPart (partId) : nullptr;
        if (partId.isNotEmpty() && (part == nullptr || part->lastPresetRecordId.isEmpty()))
        {
            emitError ("That part has no preset loaded to tie this page to.");
            return;
        }
        rack.setPagePreset (pageId, part != nullptr ? part->lastPresetRecordId : juce::String(),
                            part != nullptr ? part->lastPresetName : juce::String());
        savePerformance();
        emitState();
        return;
    }
    if (cmd == "setControllerNavigation")
    {
        const auto rows = payload.getProperty ("rows", {});
        if (!isPlayer() && !stageLocked && payload.hasProperty("bankIndex"))
        {
            if(rack.renameShortcutBank((int)payload["bankIndex"],payload["partId"].toString(),payload["name"].toString()))
            { schedulePerformanceSave(); emitState(); }
            return;
        }
        if (! isPlayer() && ! stageLocked && rows.isArray())
        {
            rack.setControllerNavigation (rows);
            schedulePerformanceSave();
            emitState();
        }
        return;
    }
    if (cmd == "showSurfaceStagePage")
    {
        if(payload["kind"].toString()=="help") return;
        requestedSurfaceStagePage = payload.getProperty ("kind", {}).toString();
        requestedSurfacePageId.clear();
        return;
    }
    if (cmd == "showControlPage")
    {
        // One shown page for everything: the keyboard (or its screen card) moves to it, the
        // drawing follows, and learned knobs shared between pages drive this one.
        const auto pageId = payload.getProperty ("pageId", {}).toString();
        if (rack.getPerformance().findPage (pageId) == nullptr)
            return;
        requestedSurfaceStagePage.clear();
        currentSurfacePageId = pageId;
        requestedSurfacePageId = pageId;
        requestedSurfacePageForSong = false;
        return;
    }
    if (cmd == "setSurfaceActive")
    {
        surfaceWanted = (bool) payload.getProperty ("active", true);
        return;
    }
    if (cmd == "surfaceInput")
    {
        // The screen in the app pressing the keyboard's buttons. Only control changes: the
        // hidden cable carries nothing else the reducer acts on, and a payload that is not one
        // is dropped rather than guessed at.
        const auto* data = payload.getProperty ("data", {}).getArray();
        if (data == nullptr || data->size() != 3)
            return;
        std::vector<std::uint8_t> message;
        for (const auto& byte : *data)
            message.push_back ((std::uint8_t) juce::jlimit (0, 255, (int) byte));
        if ((message[0] & 0xF0) != 0xB0 || message[1] > 127 || message[2] > 127)
            return;
        if (virtualSurfaceInput.size() < 256)
            virtualSurfaceInput.push_back (std::move (message));
        return;
    }
    if (cmd == "surfaceStepPad")
    {
        surfaceStepPad (juce::jlimit (0, 127, (int) payload.getProperty ("padIndex", 0)));
        return;
    }

    // Describe the controller on your desk. Three numbers and a name is the whole of it,
    // because control already works — see SurfaceProfile.h, buildGenericLayout.
    if (cmd == "setUserSurface")
    {
        loadUserSurface();
        const auto name = payload.getProperty ("name", {}).toString().trim();
        if (name.isEmpty())
        {
            emitError ("Give the controller a name.");
            return;
        }

        const auto count = [&payload] (const char* key)
        {
            return juce::jlimit (0, 64, (int) payload.getProperty (key, 0));
        };

        userSurfaceName = name;
        userSurfaceCapabilities = {};
        userSurfaceCapabilities.encoders = count ("encoders");
        userSurfaceCapabilities.faders   = count ("faders");
        userSurfaceCapabilities.pads     = count ("pads");

        if (userSurfaceCapabilities.encoders + userSurfaceCapabilities.faders
              + userSurfaceCapabilities.pads == 0)
        {
            emitError ("A controller with nothing on it has nothing to draw.");
            userSurfaceName = {};
            return;
        }

        userSurfaceLearning = false;
        if (! saveUserSurface())
            emitError ("Could not save the controller description.");
        emitSurfaceLayout();
        return;
    }

    if (cmd == "clearUserSurface")
    {
        loadUserSurface();
        userSurfaceName = {};
        userSurfaceCapabilities = {};
        userSurfaceLearning = false;
        if (! saveUserSurface())
            emitError ("Could not clear the saved controller description.");
        emitSurfaceLayout();
        return;
    }

    // Counting instead of asking: sweep every knob and fader you want to use, and CEditor
    // counts the distinct controllers it hears. It cannot tell a knob from a fader — both are
    // continuous controllers on the wire — so it calls them all encoders and the owner can
    // split them afterwards if the picture matters to them. Saying that plainly beats
    // guessing, and guessing is what would make the drawing a lie.
    if (cmd == "learnUserSurface")
    {
        userSurfaceLearning = true;
        userSurfaceHeard.clear();
        {
            const std::scoped_lock lock (midiActivityLock);
            pendingCcs.clear();     // only what moves from NOW counts
        }
        emitSurfaceLayout();
        return;
    }

    if (cmd == "finishUserSurfaceLearn")
    {
        if (! userSurfaceLearning)
            return;

        userSurfaceLearning = false;
        const auto heard = userSurfaceHeard.size();
        if (heard == 0)
        {
            emitError ("Nothing moved — sweep the knobs and faders you want to use, then finish.");
            emitSurfaceLayout();
            return;
        }

        loadUserSurface();
        if (userSurfaceName.isEmpty())
            userSurfaceName = payload.getProperty ("name", {}).toString().trim();
        if (userSurfaceName.isEmpty())
            userSurfaceName = "My controller";

        userSurfaceCapabilities.encoders = juce::jlimit (0, 64, heard);
        if (! saveUserSurface())
            emitError ("Could not save the learned controller description.");
        emitSurfaceLayout();
        return;
    }

    if (cmd == "getSurfaceLayout")
    {
        emitSurfaceLayout (payload.getProperty ("profileId", {}).toString());
        return;
    }

    if (cmd == "scan")
    {
        if (scanBusy.exchange (true))
        {
            emitError ("A scan is already running.");
            return;
        }

        if (scanThread.joinable())
            scanThread.join();   // a finished previous scan; reclaim it

        auto body = [this] { runScanNow(); };
        if (options.scanExecutor != nullptr)
            options.scanExecutor (body);
        else
            scanThread = std::thread (body);
        return;
    }

    if (cmd == "browseScanPath")
    {
        if (options.pickDirectory == nullptr)
        {
            emitError ("A folder picker is not available in this build — type the path instead.");
            return;
        }

        options.pickDirectory ([this, aliveToken = alive] (const juce::String& directory)
        {
            // The picker is asynchronous; the token guards a choice arriving after teardown,
            // and an empty result is a cancel — nothing changes, nothing is said.
            if (! aliveToken->load() || directory.isEmpty())
                return;

            if (! saveScanPath (directory, true))
                emitError ("Could not save the scan path.");
            emitState();
        });
        return;
    }

    if (cmd == "addScanPath" || cmd == "removeScanPath")
    {
        const auto path = payload.getProperty ("path", {}).toString().trim();
        if (path.isEmpty())
        {
            emitError ("A scan path must not be empty.");
            return;
        }

        if (! saveScanPath (path, cmd == "addScanPath"))
            emitError ("Could not save the scan path.");
        emitState();
        return;
    }

    if (cmd == "clearQuarantine")
    {
        const auto modulePath = payload.getProperty ("modulePath", {}).toString();
        {
            const std::scoped_lock lock (catalogLock);
            catalog.clearQuarantine (modulePath);
            saveCatalog();
        }
        emitState();
        return;
    }

    if (cmd == "addPart")
    {
        rack.addPart();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "removePart")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        if (! rack.removePart (partId))
        {
            emitError ("Unknown rack part.");
            return;
        }
        hardwareMidiErrors.erase (partId);
        microtuningErrors.erase (partId);
        savePerformance();
        emitState();
        return;
    }

    // Where the user put a box on the rack canvas. Refused for an id that is not a node: an
    // unknown id would be a position for something that cannot be drawn, kept in the session
    // for ever, and eventually applied to whatever inherits the id.
    // A picture the user chooses for a plug-in class, beating the vendor's own and any
    // capture. Copied into the host's own folder rather than referenced where it sits: a file
    // in Downloads is one tidy-up away from a plug-in with no picture and no explanation, and
    // the copy is normalised to a thumbnail-sized PNG on the way in so every source format
    // ends up the same shape.
    if (cmd == "setPluginArtwork")
    {
        const auto ceId = payload.getProperty ("ceId", {}).toString();
        PluginClassRecord record;
        {
            const std::scoped_lock lock (catalogLock);
            const auto* found = findClass (ceId);
            if (found == nullptr)
            {
                emitError ("That plug-in is not in the catalogue.");
                return;
            }
            record = *found;
        }

        if (options.dataDirectory == juce::File())
        {
            emitError ("There is nowhere to keep a picture in this build.");
            return;
        }

        // An explicit path is the scriptable route and what the tests use; without one the
        // native picker is asked, and its absence is said out loud rather than ignored.
        const auto chosen = payload.getProperty ("file", {}).toString();
        const auto apply = [this, record] (const juce::String& imagePath)
        {
            if (imagePath.isEmpty())
                return;                                  // cancelled: nothing to say

            const juce::File source (imagePath);
            const auto image = juce::ImageFileFormat::loadFrom (source);
            if (! image.isValid())
            {
                emitError ("That file is not a picture this build can read.");
                return;
            }

            // rejectBlank is off here on purpose: a flat colour is a strange thing to choose
            // and it is still exactly what was chosen. The blank check exists to catch a
            // plug-in that failed to draw itself, and a person is not that.
            if (! editorSnapshot::writePng (editorSnapshot::downscaled (image, editorSnapshot::thumbnailMaxEdge),
                                            snapshotOverrideFile (record), false))
            {
                emitError ("The picture could not be saved.");
                return;
            }

            emitState();
        };

        if (chosen.isNotEmpty())
        {
            apply (chosen);
            return;
        }

        if (options.pickImage == nullptr)
        {
            emitError ("Choosing a picture is not available in this build.");
            return;
        }

        options.pickImage ([this, aliveToken = alive, apply] (const juce::String& imagePath)
        {
            if (aliveToken->load())
                apply (imagePath);
        });
        return;
    }

    // Back to whatever the plug-in itself offers — the vendor's snapshot, the capture taken
    // when its editor was open, or the generated tile. The override is deleted; nothing else
    // is, which is why the capture is kept in a file of its own.
    if (cmd == "clearPluginArtwork")
    {
        const auto ceId = payload.getProperty ("ceId", {}).toString();
        PluginClassRecord record;
        {
            const std::scoped_lock lock (catalogLock);
            const auto* found = findClass (ceId);
            if (found == nullptr)
            {
                emitError ("That plug-in is not in the catalogue.");
                return;
            }
            record = *found;
        }

        if (options.dataDirectory != juce::File())
            snapshotOverrideFile (record).deleteFile();

        emitState();
        return;
    }

    if (cmd == "setCanvasPosition")
    {
        if (! rack.setCanvasPosition (payload.getProperty ("nodeId", {}).toString(),
                                      (int) payload.getProperty ("x", 0),
                                      (int) payload.getProperty ("y", 0)))
        {
            emitError ("Unknown canvas node.");
            return;
        }

        savePerformance();
        emitState();
        return;
    }

    // The complete undo: every box goes back to being laid out for you. One command rather
    // than a position-per-node reset, because "put it back the way it was" is one intention.
    if (cmd == "clearCanvasPositions")
    {
        rack.clearCanvasPositions();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "movePart")
    {
        if (! rack.movePart (payload.getProperty ("partId", {}).toString(),
                             (int) payload.getProperty ("index", 0)))
        {
            emitError ("Unknown rack part.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "focusPart")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto previous=rack.getPerformance().focusedPartId;
        if (! rack.focusPart (partId))
        {
            emitError ("Unknown rack part.");
            return;
        }

        if(previous!=partId)
        {
            if(previous.isNotEmpty()) finishEditorVisit(previous);
            if(editorTargetIds.contains(partId) || floatingEditorIds.contains(partId)) beginEditorVisit(partId);
        }
        // Docked editors are an explicit stack. Merely focusing a different part must not
        // replace, close or silently add a card; the Editor button controls that stack.

        savePerformanceModel();
        emitState();
        return;
    }

    if (cmd == "getAudioDevices")
    {
        emitAudioDevices();
        return;
    }

    if (cmd == "setAudioDevice")
    {
        const auto previousType = deviceManager.getCurrentAudioDeviceType();
        const auto previous = deviceManager.getAudioDeviceSetup();
        const auto requestedType = payload["deviceType"].toString();
        if (requestedType.isNotEmpty())
        {
            const auto& types = deviceManager.getAvailableDeviceTypes();
            if (std::none_of (types.begin(), types.end(), [&] (auto* type) { return type->getTypeName() == requestedType; }))
            { emitError ("Unknown audio device type."); emitAudioDevices(); return; }
            deviceManager.setCurrentAudioDeviceType (requestedType, true);
        }
        auto setup = deviceManager.getAudioDeviceSetup();
        if (payload.hasProperty ("name"))
        {
            setup.outputDeviceName = payload["name"].toString();
            setup.useDefaultOutputChannels = true;
            if (auto* type = deviceManager.getCurrentDeviceTypeObject(); type != nullptr && ! type->hasSeparateInputsAndOutputs())
                setup.inputDeviceName = setup.outputDeviceName;
        }
        if (payload.hasProperty ("inputName")) setup.inputDeviceName = payload["inputName"].toString();
        if (payload.hasProperty ("sampleRate")) setup.sampleRate = (double) payload["sampleRate"];
        if (payload.hasProperty ("bufferSize")) setup.bufferSize = (int) payload["bufferSize"];
        const auto error = deviceManager.setAudioDeviceSetup (setup, true);
        if (error.isNotEmpty() || deviceManager.getCurrentAudioDevice() == nullptr)
        {
            if (deviceManager.getCurrentAudioDeviceType() != previousType)
                deviceManager.setCurrentAudioDeviceType (previousType, false);
            deviceManager.setAudioDeviceSetup (previous, false);
            emitError (error.isNotEmpty() ? "Audio device: " + error : "No audio device could be opened.");
        }
        else saveAudioPreferences();

        emitAudioDevices();
        emitState();
        return;
    }

    if (cmd == "setMidiInputEnabled")
    {
        const auto id = payload.getProperty ("id", {}).toString();
        const bool enabled = payload.getProperty ("enabled", true);
        if (enabled) disabledMidiIds.removeString (id);
        else disabledMidiIds.addIfNotAlreadyThere (id);
        deviceManager.setMidiInputDeviceEnabled (id, enabled);
        for (const auto& device : juce::MidiInput::getAvailableDevices())
            if (device.identifier == id)
            {
               #if JUCE_LINUX
                if (isCtrl49PlayingInput (device.name))
                {
                    if (enabled)
                    {
                        disabledCtrl49Inputs.removeString (device.name);
                        openedCtrl49Inputs.addIfNotAlreadyThere (id);
                    }
                    else
                    {
                        disabledCtrl49Inputs.addIfNotAlreadyThere (device.name);
                        openedCtrl49Inputs.removeString (id);
                    }
                }
               #endif
                if (! enabled)
                {
                    const std::scoped_lock lock (midiActivityLock);
                    if (auto found = midiInputHealth.find (device.name); found != midiInputHealth.end())
                        found->second.heldNotes.clear();
                }
                break;
            }
        saveAudioPreferences();
        emitAudioDevices();
        return;
    }

    if (cmd == "hostNote")
    {
        // The on-screen keyboard. Deliberately the SAME entry hardware MIDI uses — the
        // player's collector, ahead of the graph — so zones, splits, the event chain and the
        // arp all apply, and what you audition is what a keyboard would play. A note with
        // audio off would vanish silently, so it refuses aloud instead.
        if (! audioRunning)
        {
            emitError ("Audio is off, so there is nothing to hear. Open Audio & MIDI and "
                       "pick an output device.");
            return;
        }

        const auto note = juce::jlimit (0, 127, (int) payload.getProperty ("note", 60));
        const auto velocity = juce::jlimit (1, 127, (int) payload.getProperty ("velocity", 100));
        const auto channel = juce::jlimit (1, 16, (int) payload.getProperty ("channel", 1));
        const bool on = (bool) payload.getProperty ("on", true);

        auto message = on ? juce::MidiMessage::noteOn (channel, note, (juce::uint8) velocity)
                          : juce::MidiMessage::noteOff (channel, note);
        message.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001);
        player.getMidiMessageCollector().addMessageToQueue (message);
        recentPlay.add (nowBeats(), message);
        return;
    }

    if (cmd == "openEditor")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        if (rack.getPerformance().findPart (partId) == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }
        if (rack.getInstrument (partId) == nullptr)
        {
            emitError ("That part has no instrument loaded.");
            return;
        }

        showEditorFor (partId);
        emitState();
        return;
    }

    if (cmd == "closeEditor")
    {
        const auto id=payload.getProperty ("partId", {}).toString();
        if(id.isEmpty()){ for(const auto& docked:editorTargetIds) finishEditorVisit(docked); }
        else finishEditorVisit(id);
        hideEditor(id);
        emitState();
        return;
    }

    if (cmd == "floatEditor")
    {
        // Any editor in its own window, beside however many docked or floating editors. The
        // target is a part's instrument OR an insert effect. A processor carries one live
        // editor, so floating a docked target removes only its matching card first.
        const auto targetId = payload.getProperty ("partId", {}).toString();

        juce::AudioProcessor* processor = rack.getInstrument (targetId);
        juce::String title;
        if (processor != nullptr)
        {
            const auto* part = rack.getPerformance().findPart (targetId);
            title = part != nullptr && part->pluginName.isNotEmpty() ? part->pluginName
                                                                     : juce::String ("Instrument");
        }
        else if (auto* effect = rack.getEffect (targetId))
        {
            processor = effect;
            const auto* slot = rack.getPerformance().findEffect (targetId);
            title = slot != nullptr && slot->pluginName.isNotEmpty() ? slot->pluginName
                                                                     : juce::String ("Effect");
        }

        if (processor == nullptr)
        {
            emitError ("Nothing is loaded there to show.");
            return;
        }

        if (editorTargetIds.contains (targetId))
            hideEditor (targetId);

        beginEditorVisit(targetId);
        floatingEditorIds.addIfNotAlreadyThere (targetId);
        if (options.editorWindows.show != nullptr)
            options.editorWindows.show (targetId, *processor, title);
        emitState();
        return;
    }

    if (cmd == "closeEditorWindow")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        if (! floatingEditorIds.contains (partId))
            return;
        finishEditorVisit(partId);
        floatingEditorIds.removeString (partId);
        if (options.editorWindows.close != nullptr)
            options.editorWindows.close (partId);
        emitState();
        return;
    }

    if (cmd == "editSelectedParts")
    {
        const auto* ids = payload["partIds"].getArray();
        if (ids == nullptr || ids->isEmpty()) { emitError ("Select rack parts first."); return; }
        juce::StringArray selected;
        for (const auto& value : *ids)
        {
            const auto id = value.toString();
            if (rack.getPerformance().findPart (id) == nullptr) { emitError ("A selected part has left the rack."); return; }
            selected.addIfNotAlreadyThere (id);
        }
        const auto field = payload["field"].toString();
        const auto value = (int) payload["value"];
        if (field == "effect")
        {
            const auto ceId = payload["value"].toString();
            {
                const std::scoped_lock lock (catalogLock);
                const ModuleRecord* module = nullptr;
                const auto* plugin = findClass (ceId, &module);
                if (plugin == nullptr || plugin->isInstrument || module == nullptr || module->unavailableReason().isNotEmpty())
                { emitError ("Choose an available audio effect."); return; }
            }
            const juce::ScopedValueSetter<bool> restoring (restoringEditHistory, true);
            for (const auto& id : selected)
            {
                const auto insert = rack.addEffectSlot (id);
                if (insert.isNotEmpty()) requestEffect (insert, ceId);
            }
            historyRestorationPending = historyPendingLoads > 0;
            savePerformanceModel();
            emitState();
            return;
        }
        if (field == "duplicate")
        {
            if (historyPendingLoads > 0) { emitError ("Wait for plug-ins to finish loading before duplicating parts."); return; }
            int extra = 0;
            for (const auto& id : selected) if (rack.partHasInstrument (id)) ++extra;
            if (extra + loadedPartCount() > entitlements().maxLoadedParts)
            { emitError ("The copies would exceed this edition's loaded plug-in limit."); return; }

            juce::String error;
            const auto captured = rack.captureState (&error);
            if (error.isNotEmpty()) { emitError ("Could not copy the rack sound: " + error); return; }
            // Each processor loads through the same restoration path as a saved rack. The
            // outer edit owns history for the entire selection, including asynchronous loads.
            const juce::ScopedValueSetter<bool> restoring (restoringEditHistory, true);
            for (const auto& id : selected)
            {
                const auto copiedId = rack.duplicatePart (*captured.findPart (id));
                const auto copy = *rack.getPerformance().findPart (copiedId);
                if (rack.partHasInstrument (id))
                    requestInstrument (copiedId, copy.pluginCeId, {}, {}, false, copy.stateBlobBase64);
                if (copy.hardware) openHardwareMidi (copiedId);
                for (const auto& slot : copy.effects)
                    if (slot.pluginCeId.isNotEmpty()) requestEffect (slot.effectId, slot.pluginCeId);
            }
            historyRestorationPending = historyPendingLoads > 0;
            savePerformanceModel();
            emitState();
            return;
        }
        if (field != "remove" && field != "channel" && field != "transpose" && field != "output")
        { emitError ("Unknown part edit."); return; }
        for (const auto& id : selected)
        {
            if (field == "remove")
            {
                rack.removePart (id);
                hardwareMidiErrors.erase (id);
                microtuningErrors.erase (id);
            }
            else if (field == "output") rack.setPartOutputPair (id, value);
            else
            {
                auto rules = rack.getPerformance().findPart (id)->midi;
                if (field == "channel") rules.channel = value;
                else rules.transpose = value;
                rack.setMidiRules (id, rules);
            }
        }
        savePerformanceModel();
        emitState();
        return;
    }

    if (cmd == "setPartMidiRules")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }

        // Absent fields keep their current value, so the UI can send only what changed.
        PartMidiRules rules = part->midi;
        rules.channel      = (int) payload.getProperty ("channel",      rules.channel);
        rules.keyLow       = (int) payload.getProperty ("keyLow",       rules.keyLow);
        rules.keyHigh      = (int) payload.getProperty ("keyHigh",      rules.keyHigh);
        rules.velocityLow  = (int) payload.getProperty ("velocityLow",  rules.velocityLow);
        rules.velocityHigh = (int) payload.getProperty ("velocityHigh", rules.velocityHigh);
        rules.transpose    = (int) payload.getProperty ("transpose",    rules.transpose);

        rack.setMidiRules (partId, rules);
        // A zone edit changes Hostage metadata, not the sound inside any VST. Asking every
        // plug-in for its opaque state here can block the UI for seconds (Spire included).
        savePerformanceModel();
        emitState();
        return;
    }

    if (cmd == "importScalaTuning")
    {
        const auto text = payload.getProperty ("text", {}).toString();
        if (text.isEmpty() || text.getNumBytesAsUTF8() > 1024 * 1024)
        {
            emitError (text.isEmpty() ? "That Scala file is empty."
                                      : "That Scala file is too large to be a tuning table.");
            return;
        }

        perf::Microtuning parsed;
        juce::String error;
        if (! perf::scalaTuningFromText (text,
                                         payload.getProperty ("sourceName", {}).toString(),
                                         parsed, error))
        {
            emitError (error);
            return;
        }

        auto& tuning = const_cast<Performance&> (rack.getPerformance()).microtuning;
        // Import replaces the scale, not the user's rig addressing and concert-pitch setup.
        parsed.rootMidiNote = tuning.rootMidiNote;
        parsed.referenceMidiNote = tuning.referenceMidiNote;
        parsed.referenceFrequency = tuning.referenceFrequency;
        parsed.mtsDeviceId = tuning.mtsDeviceId;
        parsed.mtsProgram = tuning.mtsProgram;
        tuning = std::move (parsed);
        microtuningErrors.clear();
        sendMicrotuningToEnabledParts();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "resetMicrotuning")
    {
        auto& tuning = const_cast<Performance&> (rack.getPerformance()).microtuning;
        const auto deviceId = tuning.mtsDeviceId;
        const auto program = tuning.mtsProgram;
        tuning = perf::Microtuning::equalTemperament();
        tuning.mtsDeviceId = deviceId;
        tuning.mtsProgram = program;
        microtuningErrors.clear();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setMicrotuning")
    {
        auto& tuning = const_cast<Performance&> (rack.getPerformance()).microtuning;
        if (const auto* fields = payload.getDynamicObject())
        {
            if (fields->hasProperty ("enabled"))
                tuning.enabled = (bool) payload["enabled"];
            if (fields->hasProperty ("name"))
                tuning.name = payload["name"].toString().trim().substring (0, 80);
            if (fields->hasProperty ("rootMidiNote"))
                tuning.rootMidiNote = juce::jlimit (0, 127, (int) payload["rootMidiNote"]);
            if (fields->hasProperty ("referenceMidiNote"))
                tuning.referenceMidiNote = juce::jlimit (0, 127, (int) payload["referenceMidiNote"]);
            if (fields->hasProperty ("referenceFrequency"))
                tuning.referenceFrequency = juce::jlimit (1.0, 40000.0,
                                                          (double) payload["referenceFrequency"]);
            if (fields->hasProperty ("mtsDeviceId"))
                tuning.mtsDeviceId = juce::jlimit (0, 127, (int) payload["mtsDeviceId"]);
            if (fields->hasProperty ("mtsProgram"))
                tuning.mtsProgram = juce::jlimit (0, 127, (int) payload["mtsProgram"]);
        }

        if (tuning.name.isEmpty())
            tuning.name = "Untitled tuning";
        microtuningErrors.clear();
        if (tuning.enabled)
            sendMicrotuningToEnabledParts();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setPartMicrotuning")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        auto* part = const_cast<Performance&> (rack.getPerformance()).findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }

        part->microtuningEnabled = (bool) payload.getProperty ("enabled", false);
        microtuningErrors.erase (partId);
        if (part->microtuningEnabled && rack.getPerformance().microtuning.enabled)
            sendMicrotuningToPart (partId);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "sendMicrotuning")
    {
        if (! rack.getPerformance().microtuning.enabled)
        {
            emitError ("Enable microtuning before sending its MTS table.");
            return;
        }

        const auto partId = payload.getProperty ("partId", {}).toString();
        if (partId.isNotEmpty())
        {
            if (rack.getPerformance().findPart (partId) == nullptr)
            {
                emitError ("Unknown rack part.");
                return;
            }
            sendMicrotuningToPart (partId);
        }
        else
        {
            sendMicrotuningToEnabledParts();
        }
        emitState();
        return;
    }

    if (cmd == "setPartMixer")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        if (rack.getPerformance().findPart (partId) == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }

        const auto* fields = payload.getDynamicObject();
        if (fields != nullptr)
        {
            if (fields->hasProperty ("enabled")) rack.setEnabled (partId, (bool)  payload["enabled"]);
            if (fields->hasProperty ("mute"))    rack.setMute    (partId, (bool)  payload["mute"]);
            if (fields->hasProperty ("solo"))    rack.setSolo    (partId, (bool)  payload["solo"]);
            if (fields->hasProperty ("volume"))
            {
                const auto value = (float) (double) payload["volume"] * 0.5f;
                writeTargetBaseValue (partId, "@gain", value);
                recordGestureValue (partId, "@gain", value);
            }
            if (fields->hasProperty ("pan"))
            {
                const auto value = ((float) (double) payload["pan"] + 1.0f) * 0.5f;
                writeTargetBaseValue (partId, "@pan", value);
                recordGestureValue (partId, "@pan", value);
            }
        }

        schedulePerformanceSave();
        emitState();
        return;
    }

    if (cmd == "loadInstrument")
    {
        auto partId = payload.getProperty ("partId", {}).toString();
        const auto ceId = payload.getProperty ("ceId", {}).toString();

        // No part named means "into a new part". The first thing anyone does with an empty
        // rack is click Load on an instrument, and the old contract made that click silently
        // do nothing until a part existed — a hidden prerequisite nobody asked for. An
        // explicit-but-unknown id is still an error: that is a stale UI, not an intention.
        const bool newPart=partId.isEmpty();
        const auto placement = payload["placement"];
        if (! placement.isVoid() && (! newPart || ! validRackPlacement (placement)))
        { emitError ("The rack zones changed. Drop the instrument again."); return; }
        if (newPart)
        {
            partId = rack.addPart();
            rack.focusPart (partId);
        }

        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }
        if (part->hardware)
        {
            emitError ("That part is a hardware instrument — clear that first.");
            return;
        }

        // A plain instrument load starts from the plug-in's own default, so the preset
        // cursor clears — the walk starts at the top, and no stale name is displayed.
        const bool resetMorph=part->pluginCeId!=ceId;
        requestInstrument (partId, ceId, [this,partId,resetMorph,placement](juce::AudioProcessor&)
        {
            rack.setPartLastPreset(partId,{},{});
            if(resetMorph) rack.setPartMorph(partId,{},{},{},{});
            applyRackPlacement (partId, placement);
        },{},false,std::nullopt,{"Load instrument",newPart});
        return;
    }

    if (cmd == "loadPartFile")
    {
        const auto partId = payload["partId"].toString();
        const auto name = juce::File::createLegalFileName (payload["name"].toString());
        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr) { emitError ("The target part has left the rack."); return; }
        const auto isPatch = name.endsWithIgnoreCase (".syx");
        if (isPatch ? ! part->hardware : ! name.endsWithIgnoreCase (".vstpreset") || ! rack.partHasInstrument (partId))
        { emitError ("Drop a .syx file on a hardware part or a .vstpreset on its loaded instrument."); return; }
        const auto encoded = payload["bytes"].toString();
        juce::MemoryOutputStream decoded;
        if (encoded.isEmpty() || (isPatch && encoded.length() > maxCapturedPatchBytes * 4 / 3 + 4)
            || ! juce::Base64::convertFromBase64 (decoded, encoded))
        { emitError ("Could not read the preset data."); return; }
        if (isPatch)
        {
            const auto blob = decoded.getMemoryBlock();
            const auto messages = splitSysexBlob (blob);
            size_t size = 0;
            for (const auto& message : messages) size += (size_t) message.getRawDataSize();
            if (messages.empty() || messages.size() > maxCapturedPatchMessages
                || size != blob.getSize() || size > maxCapturedPatchBytes)
            { emitError ("The file must contain complete SysEx messages."); return; }
            rack.setHardwarePatch (partId, blob.toBase64Encoding(), name);
            rack.setPartLastPreset (partId, {}, name);
            queueHardwarePatchSend (partId);
        }
        else
        {
            auto* instrument = rack.getInstrument (partId);
            juce::TemporaryFile preset (".vstpreset");
            if (options.applyVstPreset == nullptr || ! preset.getFile().replaceWithData (decoded.getData(), decoded.getDataSize()))
            { emitError ("Could not open the preset for the instrument."); return; }
            const auto before = partHistorySnapshot (partId, false);
            if (! options.applyVstPreset (*instrument, preset.getFile()))
            { emitError ("The instrument refused this VST3 preset."); return; }
            rack.setPartLastPreset (partId, {}, name.upToLastOccurrenceOf (".", false, false));
            recordPartHistory (before, "Load preset file · " + name);
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "unloadInstrument")
    {
        if (! rack.unloadInstrument (payload.getProperty ("partId", {}).toString()))
        {
            emitError ("That part has no instrument to unload.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "panic")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        if (partId.isEmpty())
            rack.panicAll();
        else if (rack.getPerformance().findPart (partId) != nullptr)
            rack.panicPart (partId);
        else
        {
            emitError ("Unknown rack part.");
            return;
        }
        // The keyboard still believes those keys are down; the part no longer sounds them. A
        // stuck-note row that outlives the panic would be reporting a fault just fixed.
        forgetHeldNotesFor (partId);
        evaluateMidiHealth (juce::Time::getMillisecondCounterHiRes(), lastPresentInputs);
        return;
    }

    if (cmd == "dismissMidiIssue")
    {
        const auto key = payload.getProperty ("key", {}).toString();
        if (key.isEmpty())
        {
            emitError ("Which issue?");
            return;
        }
        dismissedMidiIssues.addIfNotAlreadyThere (key);
        evaluateMidiHealth (juce::Time::getMillisecondCounterHiRes(), lastPresentInputs);
        return;
    }

    if (cmd == "getParameters")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto it = partParameters.find (partId);
        const auto* part = rack.getPerformance().findPart (partId);
        if (it == partParameters.end() && part == nullptr)
        {
            emitError ("That part has no instrument loaded.");
            return;
        }

        juce::Array<juce::var> parameters;
        if (it != partParameters.end())
        {
            const auto& processorParams = targetProcessor (partId)->getParameters();
            for (const auto& d : it->second.inventory.descriptors)
            {
                auto* parameter = processorParams[d.index];
                auto* obj = new juce::DynamicObject();
                obj->setProperty ("id",           d.definitionId);
                obj->setProperty ("index",        d.index);
                obj->setProperty ("name",         d.name);
                obj->setProperty ("label",        d.label);
                obj->setProperty ("group",        d.group);
                obj->setProperty ("value",        parameter->getValue());
                obj->setProperty ("text",         parameter->getCurrentValueAsText());
                obj->setProperty ("defaultValue", d.defaultValue);
                obj->setProperty ("numSteps",     d.numSteps);
                obj->setProperty ("discrete",     d.discrete);
                // For a small discrete set, the label of every position — what turns 0/1/2
                // into Saw/Square/Sine on a segmented control. Larger sets keep the payload
                // lean and step through texts live instead.
                if (d.discrete && d.numSteps > 1 && d.numSteps <= 16)
                {
                    juce::Array<juce::var> texts;
                    for (int stepIndex = 0; stepIndex < d.numSteps; ++stepIndex)
                        texts.add (parameter->getText (
                            (float) stepIndex / (float) (d.numSteps - 1), 64));
                    obj->setProperty ("valueTexts", texts);
                }
                obj->setProperty ("boolean",      d.boolean);
                obj->setProperty ("automatable",  d.automatable);
                obj->setProperty ("meta",         d.metaParameter);
                parameters.add (juce::var (obj));
            }
        }

        // A rack part also answers with its mixer addresses — level, pan, one send per
        // return — so pages, macros and hardware reach the mixer through the same registry
        // the plug-in rows use. An empty or hardware part has exactly these.
        if (part != nullptr)
        {
            juce::StringArray ids { "@gain", "@pan" };
            for (const auto& chain : rack.getPerformance().returns)
                ids.add ("@send:" + chain.returnId);
            // And its morph, when it has one: the whole point of the pair is that a macro
            // or a knob can ride it, and this list is where both go shopping.
            if (part->hasMorph())
                ids.add ("@morph");
            // And each MIDI module's Amount, so a knob can ride "how much strum" live.
            for (const auto& slot : part->midiChain)
                if (perf::MidiSlot::hasAmount (slot.type))
                    ids.add ("@amount:" + slot.slotId);

            for (const auto& id : ids)
            {
                auto* obj = new juce::DynamicObject();
                obj->setProperty ("id",           id);
                obj->setProperty ("index",        -1);
                obj->setProperty ("name",         virtualParameterName (partId, id));
                obj->setProperty ("label",        juce::String());
                obj->setProperty ("group",        id == "@morph" ? "Morph"
                                                  : id.startsWith ("@amount:") ? "MIDI modules" : "Mixer");
                obj->setProperty ("value",        virtualParameterValue (partId, id));
                obj->setProperty ("text",         virtualParameterText (partId, id));
                obj->setProperty ("defaultValue", virtualParameterDefault (id));
                obj->setProperty ("numSteps",     0);
                obj->setProperty ("discrete",     false);
                obj->setProperty ("boolean",      false);
                obj->setProperty ("automatable",  true);
                obj->setProperty ("meta",         false);
                parameters.add (juce::var (obj));
            }
        }

        juce::Array<juce::var> warnings;
        if (it != partParameters.end())
            for (const auto& w : it->second.inventory.warnings)
                warnings.add (w);

        loadParameterFavourites();
        juce::Array<juce::var> favourites;
        if (const auto found = parameterFavourites.find (targetClassCeId (partId));
            found != parameterFavourites.end())
            for (const auto& id : found->second)
                favourites.add (id);

        auto* root = new juce::DynamicObject();
        root->setProperty ("partId", partId);
        root->setProperty ("parameters", parameters);
        root->setProperty ("warnings", warnings);
        root->setProperty ("favourites", favourites);
        // What was last reached for in the plug-in's own window, so the list can offer it
        // before anybody types. Carried here as well as on the change events, because opening
        // the list is exactly when you want yesterday's shortlist.
        juce::Array<juce::var> touchedVars;
        if (const auto found = touchedParametersByTarget.find (partId);
            found != touchedParametersByTarget.end())
            for (const auto& id : found->second)
                touchedVars.add (id);
        root->setProperty ("touched", touchedVars);
        if (options.emit != nullptr)
            options.emit ("instrumentHostParameters", juce::var (root));
        return;
    }

    if (cmd == "setParameter" || cmd == "resetParameter"
        || cmd == "beginParameterGesture" || cmd == "endParameterGesture")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto id = payload.getProperty ("id", {}).toString();

        // Remembered so the drain can tell OUR write from the user's hand on the plug-in's own
        // knob. Both arrive as the same change event; only one of them answers "which
        // parameter did you just reach for", and a list full of whatever you last dragged in
        // CEditor is a list nobody needs.
        if (cmd == "setParameter" || cmd == "resetParameter")
            parametersWrittenByUs.addIfNotAlreadyThere (id);

        if (isVirtualParameterId (id))
        {
            if (! virtualParameterExists (partId, id))
            {
                emitError ("Unknown parameter " + id + " on that part.");
                return;
            }

            // A mixer value has no plug-in host to notify, but begin still samples the value
            // for the gesture recorder so the curve starts where the hand picked it up.
            if (cmd == "setParameter")
            {
                writeTargetBaseValue (partId, id, juce::jlimit (0.0f, 1.0f,
                                      (float) (double) payload.getProperty ("value", 0.0)));
                recordGestureValue (partId, id, virtualParameterValue (partId, id));
            }
            else if (cmd == "resetParameter")
            {
                writeTargetBaseValue (partId, id, virtualParameterDefault (id));
                recordGestureValue (partId, id, virtualParameterValue (partId, id));
            }
            else if (cmd == "beginParameterGesture")
            {
                recordGestureValue (partId, id, virtualParameterValue (partId, id));
                return;
            }
            else
                return;

            savePerformance();
            emitState();
            return;
        }

        auto* parameter = resolveParameter (partId, id);
        if (parameter == nullptr)
        {
            // A stale binding or a wrong-instance command is refused, never routed to some
            // other parameter index (baseline §18.4.5).
            emitError ("Unknown parameter " + id + " on that part.");
            return;
        }

        if (cmd == "setParameter")
        {
            writeTargetBaseValue (partId, id,
                                  juce::jlimit (0.0f, 1.0f,
                                                (float) (double) payload.getProperty ("value", 0.0)));
            recordGestureValue (partId, id, parameter->getValue());
        }
        else if (cmd == "resetParameter")
        {
            writeTargetBaseValue (partId, id, parameter->getDefaultValue());
            recordGestureValue (partId, id, parameter->getValue());
        }
        else if (cmd == "beginParameterGesture")
        {
            parameter->beginChangeGesture();
            recordGestureValue (partId, id, parameter->getValue());
        }
        else
        {
            parameter->endChangeGesture();
            for (const auto& route : rack.getPerformance().modulationRoutes)
                if (route.targetId == partId && route.parameterId == id)
                {
                    savePerformance();
                    emitState();
                    break;
                }
        }
        return;
    }

    if (cmd == "setParameterText")
    {
        // Typed entry: "440", "-12 dB", "Sine" — the PLUG-IN parses its own text, because
        // only it knows what its numbers mean. getValueForText is part of the parameter
        // contract; a parameter that cannot parse simply lands where it lands, exactly as
        // it would in any DAW's typed-entry field.
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto id = payload.getProperty ("id", {}).toString();
        const auto text = payload.getProperty ("text", {}).toString().trim();

        if (isVirtualParameterId (id))
        {
            // Virtual addresses are plain 0..1 numbers; parse locally and refuse nonsense.
            if (! virtualParameterExists (partId, id))
            {
                emitError ("Unknown parameter " + id + " on that part.");
                return;
            }
            if (! text.containsAnyOf ("0123456789"))
            {
                emitError ("Not a number: " + text);
                return;
            }
            writeTargetBaseValue (partId, id, juce::jlimit (0.0f, 1.0f, text.getFloatValue()));
            recordGestureValue (partId, id, virtualParameterValue (partId, id));
            savePerformance();
            emitState();
            return;
        }

        auto* parameter = resolveParameter (partId, id);
        if (parameter == nullptr)
        {
            emitError ("Unknown parameter " + id + " on that part.");
            return;
        }

        parameter->beginChangeGesture();
        parametersWrittenByUs.addIfNotAlreadyThere (id);
        writeTargetBaseValue (partId, id,
                              juce::jlimit (0.0f, 1.0f, parameter->getValueForText (text)));
        recordGestureValue (partId, id, parameter->getValue());
        parameter->endChangeGesture();
        for (const auto& route : rack.getPerformance().modulationRoutes)
            if (route.targetId == partId && route.parameterId == id)
            {
                savePerformance();
                emitState();
                break;
            }
        return;
    }

    if (cmd == "addControlPage")
    {
        const auto name = payload.getProperty ("name", {}).toString().trim();
        const auto addedPage = rack.addControlPage (name.isNotEmpty() ? name
                                               : "Surface - " + juce::String (rack.getPerformance().pages.size() + 1),
                             (bool) payload.getProperty ("envelopeLayout", false));
        if ((bool) payload.getProperty ("envelopeLayout", false))
        {
            auto* show = new juce::DynamicObject();
            show->setProperty ("cmd", "showControlPage");
            show->setProperty ("pageId", addedPage);
            handleCommand (juce::var (show));
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "removeControlPage" || cmd == "renameControlPage")
    {
        const auto pageId = payload.getProperty ("pageId", {}).toString();
        const bool removingActive=cmd=="removeControlPage" && (currentSurfacePageId==pageId || requestedSurfacePageId==pageId);
        const auto ok = cmd == "removeControlPage"
                          ? rack.removeControlPage (pageId)
                          : rack.renameControlPage (pageId, payload.getProperty ("name", {}).toString().trim());
        if (! ok)
        {
            emitError ("Unknown control page.");
            return;
        }
        if(removingActive)
        {
            const auto& pages=rack.getPerformance().pages;
            currentSurfacePageId=pages.isEmpty() ? juce::String{} : pages[0].pageId;
            requestedSurfacePageId=currentSurfacePageId;
            requestedSurfaceStagePage=pages.isEmpty() ? "rack" : "";
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "assignControlSlot")
    {
        const auto pageId = payload.getProperty ("pageId", {}).toString();
        const auto slotId = payload.getProperty ("slotId", {}).toString();
        const auto partId = payload.getProperty ("partId", {}).toString();   // any target id
        const auto parameterId = payload.getProperty ("parameterId", {}).toString();

        if (! targetParameterExists (partId, parameterId))
        {
            // Assignment needs the live address: for a plug-in parameter the registry proves
            // the id and whose class the binding captures; for a virtual one the rack itself
            // does. Parts, effects, mixer values and macros alike.
            emitError ("Unknown parameter " + parameterId + " on that target.");
            return;
        }

        ControlBinding binding;
        binding.partId = partId;
        binding.pluginCeId = targetClassCeId (partId);
        binding.parameterId = parameterId;

        if (! rack.setSlotBinding (pageId, slotId, std::move (binding)))
        {
            emitError ("Unknown control slot.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "assignSurfaceControl" || cmd == "learnSurfaceControl")
    {
        // The drawing's own commands: name the control, not the slot. A fader or a pad gets
        // its slot minted here the first time; from then on it is an ordinary slot and
        // everything that works on one — options, clear, learn, value — works on it.
        auto pageId = payload.getProperty ("pageId", {}).toString();
        const auto kind = payload.getProperty ("kind", {}).toString();
        const auto index = (int) payload.getProperty ("index", -1);

        // No page yet is not a reason to refuse a drop on the drawing: the first thing put
        // on the surface mints the page it lands on, as quickLearnParameter mints one when
        // every slot is taken. Named for where it came from, so it reads as what it is.
        if (pageId.isEmpty() && rack.getPerformance().pages.isEmpty())
        {
            auto* mint = new juce::DynamicObject();
            mint->setProperty ("cmd", "addControlPage");
            handleCommand (juce::var (mint));
        }
        if (pageId.isEmpty() && ! rack.getPerformance().pages.isEmpty())
            pageId = rack.getPerformance().pages.getReference (0).pageId;

        // A pad lands on the layer the drawing names, or else on the one it is playing: what
        // you see on the pad is what you assign to.
        // Anything but a pad naming a layer above the first is refused by ensureSurfaceSlot.
        int layer = 0;
        if (payload.hasProperty ("layer"))
            layer = (int) payload.getProperty ("layer", 0);
        else if (const auto* page = rack.getPerformance().findPage (pageId))
            layer = kind == "pad"   ? page->activePadLayer (index)
                  : kind == "fader" ? page->faderLayers.active : 0;

        const auto slotId = rack.ensureSurfaceSlot (pageId, kind, index, layer);
        if (slotId.isEmpty())
        {
            emitError (rack.getPerformance().findPage (pageId) == nullptr
                         ? "Unknown control page."
                         : "CEditor does not address that control (" + kind + " "
                             + juce::String (index) + ").");
            return;
        }

        auto* forwarded = new juce::DynamicObject();
        forwarded->setProperty ("cmd", cmd == "assignSurfaceControl" ? "assignControlSlot"
                                                                      : "learnControlSlotMidi");
        forwarded->setProperty ("pageId", pageId);
        forwarded->setProperty ("slotId", slotId);
        forwarded->setProperty ("partId", payload.getProperty ("partId", {}));
        forwarded->setProperty ("parameterId", payload.getProperty ("parameterId", {}));
        handleCommand (juce::var (forwarded));
        refreshSlotNoteListening();
        return;
    }

    if (cmd == "quickLearnParameter")
    {
        // The two-click knob: find this parameter a slot (first empty anywhere, or a fresh
        // "MIDI" page when every slot is taken), bind it, and arm MIDI learn on that slot —
        // one gesture from "I found the parameter" to "wiggle the knob you want". Atomic
        // here because the web cannot chain create-assign-arm across async state pushes.
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto parameterId = payload.getProperty ("parameterId", {}).toString();

        if (! targetParameterExists (partId, parameterId))
        {
            emitError ("Unknown parameter " + parameterId + " on that target.");
            return;
        }

        juce::String pageId, slotId;
        for (const auto& page : rack.getPerformance().pages)
        {
            for (const auto& slot : page.slots)
                if (slot.binding.isEmpty())
                {
                    pageId = page.pageId;
                    slotId = slot.slotId;
                    break;
                }
            if (slotId.isNotEmpty())
                break;
        }
        if (slotId.isEmpty())
        {
            pageId = rack.addControlPage ("MIDI");
            slotId = "s1";
        }

        ControlBinding binding;
        binding.partId = partId;
        binding.pluginCeId = targetClassCeId (partId);
        binding.parameterId = parameterId;
        rack.setSlotBinding (pageId, slotId, std::move (binding));

        midiLearnPageId = pageId;
        midiLearnSlotId = slotId;
        {   // Armed means the NEXT movement binds, same as the slot row's own learn.
            const std::scoped_lock lock (midiActivityLock);
            pendingCcs.clear();
        }
        savePerformance();
        emitState();
        emitMidiLearn (true, pageId, slotId, -1, 0);
        return;
    }

    if (cmd == "generateControlPages")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto it = partParameters.find (partId);
        const auto* part = rack.getPerformance().findPart (partId);
        if (it == partParameters.end() || part == nullptr)
        {
            emitError ("That part has no instrument loaded.");
            return;
        }

        // Regeneration replaces exactly this part's generated pages; user-authored pages
        // and other parts' generated pages are never touched (baseline §18.5.7).
        for (int i = rack.getPerformance().pages.size(); --i >= 0;)
        {
            const auto& page = rack.getPerformance().pages.getReference (i);
            if (page.generated && page.generatedForPartId == partId)
                rack.removeControlPage (page.pageId);
        }

        auto generated = generateControlPages (partId, part->pluginCeId,
                                               part->pluginName, it->second.inventory);
        if (generated.isEmpty())
        {
            emitError ("This instrument exposes nothing suitable for automatic pages.");
            emitState();
            return;
        }

        for (auto& page : generated)
            rack.adoptControlPage (std::move (page));

        savePerformance();
        emitState();
        return;
    }

    if (cmd == "clearControlSlot")
    {
        if (! rack.setSlotBinding (payload.getProperty ("pageId", {}).toString(),
                                   payload.getProperty ("slotId", {}).toString(), {}))
        {
            emitError ("Unknown control slot.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setControlSlotOptions")
    {
        const auto pageId = payload.getProperty ("pageId", {}).toString();
        const auto slotId = payload.getProperty ("slotId", {}).toString();
        const auto* page = rack.getPerformance().findPage (pageId);
        const auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
        if (slot == nullptr)
        {
            emitError ("Unknown control slot.");
            return;
        }

        auto binding = slot->binding;   // absent fields keep their value, like setPartMixer
        const auto* fields = payload.getDynamicObject();
        if (fields != nullptr)
        {
            if (fields->hasProperty ("rangeMin")) binding.rangeMin = juce::jlimit (0.0f, 1.0f, (float) (double) payload["rangeMin"]);
            if (fields->hasProperty ("rangeMax")) binding.rangeMax = juce::jlimit (0.0f, 1.0f, (float) (double) payload["rangeMax"]);
            if (fields->hasProperty ("inverted")) binding.inverted = (bool) payload["inverted"];
            if (fields->hasProperty ("bipolar"))  binding.bipolar  = (bool) payload["bipolar"];
            if (fields->hasProperty ("toggle"))   binding.toggle   = (bool) payload["toggle"];
            if (fields->hasProperty ("steps"))    binding.steps    = juce::jlimit (0, 128, (int) payload["steps"]);
            if (fields->hasProperty ("label"))    binding.label    = payload["label"].toString().trim();
        }

        const bool pickup = (bool) payload.getProperty ("midiPickup", slot->midiPickup);
        const bool relative = (bool) payload.getProperty ("midiRelative", slot->midiRelative);
        const int relativeFormat = juce::jlimit (0, 2, (int) payload.getProperty ("midiRelativeFormat",
                                                                                 slot->midiRelativeFormat));
        const int colour = (int) payload.getProperty ("colour", slot->colour);
        rack.setSlotBinding (pageId, slotId, std::move (binding));
        rack.setSlotMidiOptions (pageId, slotId, pickup, relative, relativeFormat);
        rack.setSlotColour (pageId, slotId, colour);
        midiPickups.erase ({ pageId, slotId });
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setFaderLayers" || cmd == "setFaderActiveLayer")
    {
        const auto pageId = payload.getProperty ("pageId", {}).toString();
        const auto ok = cmd == "setFaderLayers"
                          ? rack.setFaderLayerCount (pageId, (int) payload.getProperty ("count", 1))
                          : rack.setActiveFaderLayer (pageId, (int) payload.getProperty ("layer", 0));
        if (! ok)
        {
            emitError (rack.getPerformance().findPage (pageId) == nullptr
                         ? "Unknown control page." : "The faders have no such layer.");
            return;
        }
        surfaceLayerChanged (pageId);
        return;
    }

    if (cmd == "setMackieSection")
    {
        mackieSection.store ((bool) payload.getProperty ("enabled", true));
        {
            // Whatever was decoded under the old setting is not what anybody meant now.
            const std::scoped_lock lock (midiActivityLock);
            pendingMackie.clear();
        }
        if (! saveMackieSection())
            emitError ("Could not save the Mackie section setting.");
        emitAudioDevices();
        return;
    }

    if (cmd == "setPadLayers" || cmd == "setPadActiveLayer")
    {
        // A pad's layers (ControlPage::padLayers): how many it cycles through, and which one it
        // plays. The hardware steps the same state with a long press on the pad's button.
        const auto pageId = payload.getProperty ("pageId", {}).toString();
        const auto index = (int) payload.getProperty ("index", -1);
        const auto ok = cmd == "setPadLayers"
                          ? rack.setPadLayerCount (pageId, index, (int) payload.getProperty ("count", 1))
                          : rack.setActivePadLayer (pageId, index, (int) payload.getProperty ("layer", 0));
        if (! ok)
        {
            emitError (rack.getPerformance().findPage (pageId) == nullptr
                         ? "Unknown control page." : "That pad has no such layer.");
            return;
        }
        surfaceLayerChanged (pageId);
        return;
    }

    if (cmd == "setControlSlotValue")
    {
        const auto* page = rack.getPerformance().findPage (payload.getProperty ("pageId", {}).toString());
        const auto* slot = page != nullptr
                             ? page->findSlot (payload.getProperty ("slotId", {}).toString())
                             : nullptr;
        if (slot == nullptr || slot->binding.isEmpty())
        {
            emitError ("That control slot is not assigned.");
            return;
        }
        if (! bindingResolves (slot->binding))
        {
            // The unresolved case, refused rather than retargeted (baseline §18.4.7): the
            // part no longer carries what this slot was assigned against.
            emitError ("That control slot's binding is unresolved.");
            return;
        }

        writeMappedBinding (slot->binding,
                            juce::jlimit (0.0f, 1.0f,
                                          (float) (double) payload.getProperty ("value", 0.0)));
        const auto sourceValue = juce::jlimit (0.0f, 1.0f,
                                               (float) (double) payload.getProperty ("value", 0.0));
        const auto positioned = slot->binding.inverted ? 1.0f - sourceValue : sourceValue;
        recordGestureValue (slot->binding.partId, slot->binding.parameterId,
                            slot->binding.rangeMin
                              + positioned * (slot->binding.rangeMax - slot->binding.rangeMin));

        // A virtual write changed the manifest itself (a fader, a send, a macro), so it
        // persists and re-announces; a plug-in write is captured by the next save as ever.
        if (isVirtualParameterId (slot->binding.parameterId))
        {
            savePerformance();
            emitState();
        }
        return;
    }

    // Learn a PARAMETER rather than a controller: arm a slot, then move the control in the
    // plug-in's own window. Deliberately the same shape as learnControlSlotMidi below, because
    // it is the same idea pointed at the other side of the binding — and a user who has met
    // one should not have to learn the other.
    // The dozen you reach for on this synth every time, marked once and remembered per CLASS.
    // Not per part and not per session: it is a fact about the plug-in, not about today's rack.
    if (cmd == "toggleParameterFavourite")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto parameterId = payload.getProperty ("parameterId", {}).toString();
        const auto ceId = targetClassCeId (partId);

        if (ceId.isEmpty() || ! targetParameterExists (partId, parameterId))
        {
            emitError ("Unknown parameter " + parameterId + " on that target.");
            return;
        }

        loadParameterFavourites();
        auto& ids = parameterFavourites[ceId];
        if (ids.contains (parameterId))
            ids.removeString (parameterId);
        else
            ids.add (parameterId);

        if (! saveParameterFavouriteClass (ceId))
            emitError ("Could not save parameter favourites. The existing file was left untouched.");

        // Re-answer with the registry rather than emitting a favourites-only event: the list
        // is rendered from one payload, and a second source for one field is a second thing
        // to keep in step.
        auto* again = new juce::DynamicObject();
        again->setProperty ("cmd", "getParameters");
        again->setProperty ("partId", partId);
        handleCommand (juce::var (again));
        return;
    }

    if (cmd == "learnControlSlotParameter")
    {
        const auto pageId = payload.getProperty ("pageId", {}).toString();
        const auto slotId = payload.getProperty ("slotId", {}).toString();
        const auto* page = rack.getPerformance().findPage (pageId);
        if (page == nullptr || page->findSlot (slotId) == nullptr)
        {
            emitError ("Unknown control slot.");
            return;
        }

        parameterLearnPageId = pageId;
        parameterLearnSlotId = slotId;
        // Armed means the NEXT movement binds. Anything already queued was moved before the
        // click and is not what was meant by it.
        for (auto& [targetId, sync] : partParameters)
        {
            juce::SortedSet<int> stale;
            juce::Array<PartParameterSync::Gesture> staleGestures;
            if (sync.sync != nullptr)
                sync.sync->drain (stale, staleGestures);
        }
        emitParameterLearn (true, pageId, slotId, {});
        return;
    }

    if (cmd == "cancelLearnControlSlotParameter")
    {
        const auto pageId = std::exchange (parameterLearnPageId, {});
        const auto slotId = std::exchange (parameterLearnSlotId, {});
        emitParameterLearn (false, pageId, slotId, {});
        return;
    }

    if (cmd == "learnControlSlotMidi")
    {
        const auto pageId = payload.getProperty ("pageId", {}).toString();
        const auto slotId = payload.getProperty ("slotId", {}).toString();
        const auto* page = rack.getPerformance().findPage (pageId);
        if (page == nullptr || page->findSlot (slotId) == nullptr)
        {
            emitError ("Unknown control slot.");
            return;
        }

        midiLearnPageId = pageId;
        midiLearnSlotId = slotId;
        {   // Armed means the NEXT movement binds — not one still queued from before the click.
            const std::scoped_lock lock (midiActivityLock);
            pendingCcs.clear();
        }
        // A pad may arrive before the next drain; arm its input queue immediately.
        refreshSlotNoteListening();
        emitMidiLearn (true, pageId, slotId, -1, 0);
        return;
    }

    if (cmd == "cancelMidiLearn")
    {
        midiLearnPageId.clear();
        midiLearnSlotId.clear();
        refreshSlotNoteListening();
        emitMidiLearn (false, {}, {}, -1, 0);
        return;
    }

    if (cmd == "clearControlSlotMidi")
    {
        if (! rack.setSlotMidi (payload.getProperty ("pageId", {}).toString(),
                                payload.getProperty ("slotId", {}).toString(), -1, 0))
        {
            emitError ("Unknown control slot.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "getHostProject")
    {
        ensureHostProject();
        emitHostProject();
        // Looked at again whenever the Project utility opens: Inno Setup may have been
        // installed since, and the page says whether a build will make an installer.
        const auto hadInstaller = creatorHasInstaller;
        creatorHasInstaller = options.installerScript.existsAsFile() && innoCompiler().existsAsFile();
        if (hadInstaller != creatorHasInstaller)
            emitState();
        return;
    }

    if (cmd == "setHostProject")
    {
        ensureHostProject();

        // Only the authored fields merge; the appId never does. Installer identity is minted
        // once and survives every rename — Inno treats a changed AppId as a different product,
        // which is exactly the upgrade-breaks-into-two-installs bug this rule prevents.
        auto* project = hostProject.getDynamicObject();
        const auto* fields = payload.getDynamicObject();
        if (project != nullptr && fields != nullptr)
        {
            for (const auto* key : { "productName", "version", "publisher" })
                if (fields->hasProperty (key))
                    project->setProperty (key, payload.getProperty (key, {}).toString().trim());
            for (const auto* key : { "includeStandalone", "includeVst3" })
                if (fields->hasProperty (key))
                    project->setProperty (key, (bool) payload.getProperty (key, true));
            // Its default is the opposite of the two above, so it is read with a false fallback.
            if (fields->hasProperty ("includeStageNotes"))
                project->setProperty ("includeStageNotes",
                                      (bool) payload.getProperty ("includeStageNotes", false));
        }

        const auto appId = hostProject.getProperty ("appId", {}).toString();
        const auto saved = updateSharedJsonObject (hostProjectFile(), [&] (juce::DynamicObject& latest)
        {
            if (! latest.hasProperty ("appId") || latest.getProperty ("appId").toString().isEmpty())
                latest.setProperty ("appId", appId);
            if (fields != nullptr)
            {
                for (const auto* key : { "productName", "version", "publisher" })
                    if (fields->hasProperty (key))
                        latest.setProperty (key, payload.getProperty (key, {}).toString().trim());
                for (const auto* key : { "includeStandalone", "includeVst3" })
                    if (fields->hasProperty (key))
                        latest.setProperty (key, (bool) payload.getProperty (key, true));
                if (fields->hasProperty ("includeStageNotes"))
                    latest.setProperty ("includeStageNotes",
                                        (bool) payload.getProperty ("includeStageNotes", false));
            }
        });
        if (saved)
            hostProject = juce::JSON::parse (hostProjectFile().loadFileAsString());
        else
            emitError ("Could not save the Host Project. The existing manifest was left untouched.");
        emitHostProject();
        return;
    }

    if (cmd == "buildHostProduct")
    {
        buildHostProduct (payload);
        return;
    }

    if (cmd == "installCreatorLicence")
    {
        // As installLicence: the text of the file, or a path to it.
        auto text = payload.getProperty ("text", {}).toString();
        if (text.isEmpty())
            if (const auto path = payload.getProperty ("path", {}).toString(); path.isNotEmpty())
                text = juce::File (path).loadFileAsString();
        if (! options.creator)
            emitError ("Products are built in CEditor, the HoSTage creator; this program has no use for a Creator licence.");
        else if (! creatorLicenceRequired())
            emitError ("This CEditor does not ask for a Creator licence; Build product is open.");
        else if (const auto failure = ensureCreatorLicence().install (text); failure.isNotEmpty())
            emitError (failure);
        emitState();
        return;
    }

    if (cmd == "removeCreatorLicence")
    {
        if (options.creator && creatorLicenceRequired())
            ensureCreatorLicence().remove();
        emitState();
        return;
    }

    if (cmd == "addEffect")
    {
        const auto chainId = payload.getProperty ("chainId", {}).toString();
        const auto ceId = payload.getProperty ("ceId", {}).toString();

        const auto effectId = rack.addEffectSlot (chainId);
        if (effectId.isEmpty())
        {
            emitError ("Unknown effect chain.");
            return;
        }

        if (payload.hasProperty ("index"))
            rack.moveEffectSlot (effectId, (int) payload["index"]);
        requestEffect (effectId, ceId, {}, false, "Add insert", true);
        return;
    }

    if (cmd == "transferChainBlock")
    {
        const auto id = payload["id"].toString();
        const auto destination = payload["destination"].toString();
        const bool copy = (bool) payload["copy"];
        if (payload["kind"].toString() == "insert")
        {
            const auto newId = rack.transferEffectSlot (id, destination, copy);
            if (newId.isEmpty()) { emitError ("The insert could not be transferred."); return; }
            if (copy)
                if (const auto* slot = rack.getPerformance().findEffect (newId); slot && slot->pluginCeId.isNotEmpty())
                {
                    const juce::ScopedValueSetter<bool> restoring (restoringEditHistory, true);
                    requestEffect (newId, slot->pluginCeId);
                    historyRestorationPending = historyPendingLoads > 0;
                }
        }
        else if (payload["kind"].toString() == "module")
        {
            const auto source = payload["source"].toString();
            const auto* from = rack.getPerformance().findPart (source);
            const auto* to = rack.getPerformance().findPart (destination);
            if (! from || ! to || source == destination || to->midiChain.size() >= 8)
            { emitError ("Choose a different part with space in its MIDI chain."); return; }
            auto sourceChain = from->midiChain;
            auto targetChain = to->midiChain;
            const auto found = std::find_if (sourceChain.begin(), sourceChain.end(),
                                      [&] (const auto& slot) { return slot.slotId == id; });
            if (found == sourceChain.end()) { emitError ("The MIDI module has left its chain."); return; }
            auto transferred = *found;
            if (copy) transferred.slotId = juce::Uuid().toDashedString();
            targetChain.add (transferred);
            if (! copy)
            {
                sourceChain.removeIf ([&] (const auto& slot) { return slot.slotId == id; });
                rack.setPartMidiChain (source, std::move (sourceChain));
            }
            rack.setPartMidiChain (destination, std::move (targetChain));
        }
        else { emitError ("Unknown chain block."); return; }
        savePerformanceModel();
        emitState();
        return;
    }

    if (cmd == "removeEffect")
    {
        if (! rack.removeEffectSlot (payload.getProperty ("effectId", {}).toString()))
        {
            emitError ("Unknown effect.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "moveEffect")
    {
        if (! rack.moveEffectSlot (payload.getProperty ("effectId", {}).toString(),
                                   (int) payload.getProperty ("index", 0)))
        {
            emitError ("Unknown effect.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setEffectBypassed")
    {
        if (! rack.setEffectBypassed (payload.getProperty ("effectId", {}).toString(),
                                      (bool) payload.getProperty ("bypassed", false)))
        {
            emitError ("Unknown effect.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "openEffectEditor")
    {
        const auto effectId = payload.getProperty ("effectId", {}).toString();
        if (rack.getEffect (effectId) == nullptr)
        {
            emitError ("That effect is not loaded.");
            return;
        }

        showEditorForEffect (effectId);
        emitState();
        return;
    }

    if (cmd == "addLayerGroup" || cmd == "removeLayerGroup" || cmd == "setLayerGroup"
        || cmd == "addLayerMember" || cmd == "removeLayerMember" || cmd == "setLayerMember")
    {
        auto& performance = const_cast<Performance&> (rack.getPerformance());
        const auto groupId = payload.getProperty ("layerGroupId", {}).toString();
        const auto findGroup = [&performance] (const juce::String& id) -> LayerGroup*
        {
            for (auto& group : performance.layerGroups)
                if (group.layerGroupId == id)
                    return &group;
            return nullptr;
        };
        const auto partClaimed = [&performance] (const juce::String& partId,
                                                  const juce::String& exceptGroupId)
        {
            for (const auto& group : performance.layerGroups)
                if (group.layerGroupId != exceptGroupId)
                    for (const auto& member : group.members)
                        if (member.partId == partId)
                            return true;
            return false;
        };
        const auto canAddPart = [&performance, &partClaimed] (const juce::String& partId,
                                                              const juce::String& exceptGroupId)
        {
            const auto* part = performance.findPart (partId);
            return part != nullptr && part->midiSourcePartId.isEmpty()
                   && ! partClaimed (partId, exceptGroupId);
        };

        if (cmd == "addLayerGroup")
        {
            if (performance.layerGroups.size() >= LayerRouter::maxGroups)
            {
                emitError ("The layer-group limit has been reached.");
                return;
            }

            juce::StringArray requested;
            if (const auto* ids = payload.getProperty ("partIds", {}).getArray())
                for (const auto& id : *ids)
                    if (! requested.contains (id.toString()))
                        requested.add (id.toString());
            if (requested.isEmpty())
                for (const auto& part : performance.parts)
                    if (canAddPart (part.partId, {}) && requested.size() < 2)
                        requested.add (part.partId);

            LayerGroup group;
            group.layerGroupId = juce::Uuid().toDashedString();
            group.name = payload.getProperty (
                "name", "Layer " + juce::String (performance.layerGroups.size() + 1))
                             .toString().trim().substring (0, 80);
            for (const auto& partId : requested)
                if (canAddPart (partId, {}) && group.members.size() < LayerRouter::maxMembers)
                    group.members.add ({ partId, 0.0f, 1.0f, 0.0f });

            if (group.members.size() < 2)
            {
                emitError ("A layer group needs two available keyboard parts.");
                return;
            }
            performance.layerGroups.add (std::move (group));
        }
        else
        {
            auto* group = findGroup (groupId);
            if (group == nullptr)
            {
                emitError ("Unknown layer group.");
                return;
            }

            if (cmd == "removeLayerGroup")
            {
                for (int i = performance.layerGroups.size(); --i >= 0;)
                    if (performance.layerGroups.getReference (i).layerGroupId == groupId)
                        performance.layerGroups.remove (i);
            }
            else if (cmd == "setLayerGroup")
            {
                auto updated = *group;
                const auto* fields = payload.getDynamicObject();
                if (fields != nullptr)
                {
                    if (fields->hasProperty ("name"))
                        updated.name = payload["name"].toString().trim().substring (0, 80);
                    if (fields->hasProperty ("enabled"))
                        updated.enabled = (bool) payload["enabled"];
                    if (fields->hasProperty ("allocation"))
                    {
                        const auto allocation = payload["allocation"].toString();
                        static const juce::StringArray valid { "all", "roundRobin", "leastBusy" };
                        if (! valid.contains (allocation))
                        {
                            emitError ("Unknown layer allocation mode.");
                            return;
                        }
                        updated.allocation = allocation;
                    }
                    if (fields->hasProperty ("source"))
                    {
                        const auto source = payload["source"].toString();
                        static const juce::StringArray valid {
                            "velocity", "key", "cc", "expression", "macro"
                        };
                        if (! valid.contains (source))
                        {
                            emitError ("Unknown layer source.");
                            return;
                        }
                        updated.source = source;
                    }
                    if (fields->hasProperty ("controller"))
                        updated.controller = juce::jlimit (0, 127, (int) payload["controller"]);
                    if (fields->hasProperty ("macroId"))
                        updated.macroId = payload["macroId"].toString();
                }
                if (updated.source == "macro"
                    && performance.findMacro (updated.macroId) == nullptr)
                {
                    emitError ("Choose an existing macro for this layer.");
                    return;
                }
                if (updated.source != "macro")
                    updated.macroId.clear();
                *group = std::move (updated);
            }
            else
            {
                const auto partId = payload.getProperty ("partId", {}).toString();
                if (cmd == "addLayerMember")
                {
                    if (group->members.size() >= LayerRouter::maxMembers)
                    {
                        emitError ("A layer group can contain at most eight parts.");
                        return;
                    }
                    if (! canAddPart (partId, groupId))
                    {
                        emitError ("That part is unavailable or already belongs to a layer.");
                        return;
                    }
                    for (const auto& member : group->members)
                        if (member.partId == partId)
                        {
                            emitError ("That part is already in this layer.");
                            return;
                        }
                    group->members.add ({ partId, 0.0f, 1.0f, 0.0f });
                }
                else
                {
                    int memberIndex = -1;
                    for (int i = 0; i < group->members.size(); ++i)
                        if (group->members.getReference (i).partId == partId)
                            memberIndex = i;
                    if (memberIndex < 0)
                    {
                        emitError ("That part is not in this layer.");
                        return;
                    }

                    if (cmd == "removeLayerMember")
                    {
                        group->members.remove (memberIndex);
                        if (group->members.size() < 2)
                            for (int i = performance.layerGroups.size(); --i >= 0;)
                                if (performance.layerGroups.getReference (i).layerGroupId == groupId)
                                    performance.layerGroups.remove (i);
                    }
                    else
                    {
                        auto& member = group->members.getReference (memberIndex);
                        const auto* fields = payload.getDynamicObject();
                        if (fields != nullptr && fields->hasProperty ("minimum"))
                            member.minimum = juce::jlimit (
                                0.0f, 1.0f, (float) (double) payload["minimum"]);
                        if (fields != nullptr && fields->hasProperty ("maximum"))
                            member.maximum = juce::jlimit (
                                0.0f, 1.0f, (float) (double) payload["maximum"]);
                        if (member.minimum > member.maximum)
                            std::swap (member.minimum, member.maximum);
                        if (fields != nullptr && fields->hasProperty ("crossfade"))
                            member.crossfade = juce::jlimit (
                                0.0f, 0.5f, (float) (double) payload["crossfade"]);
                    }
                }
            }
        }

        rack.refreshLayerRouting();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addMacro")
    {
        const auto name = payload.getProperty ("name", {}).toString().trim();
        rack.addMacro (name.isNotEmpty() ? name
                                         : "Macro " + juce::String (rack.getPerformance().macros.size() + 1));
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "removeMacro")
    {
        const auto macroId = payload.getProperty ("macroId", {}).toString();
        if (! rack.removeMacro (macroId))
        {
            emitError ("Unknown macro.");
            return;
        }
        for (auto& group : const_cast<Performance&> (rack.getPerformance()).layerGroups)
            if (group.source == "macro" && group.macroId == macroId)
            {
                group.source = "velocity";
                group.macroId.clear();
            }
        rack.refreshLayerRouting();
        juce::StringArray targets;
        for (const auto& route : rack.getPerformance().modulationRoutes)
            if (route.sourceType == "macro" && route.sourceId == macroId)
            {
                const auto key = route.targetId + "\n" + route.parameterId;
                if (! targets.contains (key))
                    targets.add (key);
            }
        for (const auto& key : targets)
            applyModulationTarget (key.upToFirstOccurrenceOf ("\n", false, false),
                                   key.fromFirstOccurrenceOf ("\n", false, false));
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "renameMacro")
    {
        auto* macro = rack.findMutableMacro (payload.getProperty ("macroId", {}).toString());
        if (macro == nullptr)
        {
            emitError ("Unknown macro.");
            return;
        }
        macro->name = payload.getProperty ("name", {}).toString().trim();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setMacroValue")
    {
        auto* macro = rack.findMutableMacro (payload.getProperty ("macroId", {}).toString());
        if (macro == nullptr)
        {
            emitError ("Unknown macro.");
            return;
        }

        writeTargetBaseValue (macro->macroId, "@macro",
                              juce::jlimit (0.0f, 1.0f,
                                            (float) (double) payload.getProperty ("value", 0.0)));
        recordGestureValue (macro->macroId, "@macro", macro->value);

        // Drags stay cheap: targets move now, persistence and the state re-announcement ride
        // the change-end (`final:true`) — or whatever mutation saves next.
        if ((bool) payload.getProperty ("final", false))
        {
            savePerformance();
            emitState();
        }
        return;
    }

    if (cmd == "addMacroTarget" || cmd == "removeMacroTarget" || cmd == "setMacroTargetOptions")
    {
        auto* macro = rack.findMutableMacro (payload.getProperty ("macroId", {}).toString());
        if (macro == nullptr)
        {
            emitError ("Unknown macro.");
            return;
        }

        const auto targetId = payload.getProperty ("targetId", {}).toString();
        const auto parameterId = payload.getProperty ("parameterId", {}).toString();

        if (cmd == "addMacroTarget")
        {
            // A macro driving a macro would be a loop dressed as a feature; page slots may
            // target macros, macros may not.
            if (parameterId == "@macro")
            {
                emitError ("A macro cannot target another macro.");
                return;
            }
            if (! targetParameterExists (targetId, parameterId))
            {
                emitError ("Unknown parameter " + parameterId + " on that target.");
                return;
            }

            ControlBinding target;
            target.partId = targetId;
            target.pluginCeId = targetClassCeId (targetId);
            target.parameterId = parameterId;
            bool exists = false;
            for (const auto& t : macro->targets)
                exists = exists || (t.partId == targetId && t.parameterId == parameterId);
            if (! exists)
                macro->targets.add (std::move (target));
        }
        else
        {
            for (int i = macro->targets.size(); --i >= 0;)
            {
                auto& target = macro->targets.getReference (i);
                if (target.partId != targetId || target.parameterId != parameterId)
                    continue;

                if (cmd == "removeMacroTarget")
                {
                    macro->targets.remove (i);
                }
                else
                {
                    const auto* fields = payload.getDynamicObject();
                    if (fields != nullptr)
                    {
                        if (fields->hasProperty ("rangeMin")) target.rangeMin = juce::jlimit (0.0f, 1.0f, (float) (double) payload["rangeMin"]);
                        if (fields->hasProperty ("rangeMax")) target.rangeMax = juce::jlimit (0.0f, 1.0f, (float) (double) payload["rangeMax"]);
                        if (fields->hasProperty ("inverted")) target.inverted = (bool) payload["inverted"];
                        if (target.rangeMin > target.rangeMax)
                            std::swap (target.rangeMin, target.rangeMax);
                    }
                }
                break;
            }
        }

        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addModulationRoute")
    {
        auto& routes = const_cast<Performance&> (rack.getPerformance()).modulationRoutes;
        if (routes.size() >= 128)
        {
            emitError ("The modulation matrix is full.");
            return;
        }

        ModulationRoute route;
        route.routeId = juce::Uuid().toDashedString();
        route.sourceType = payload.getProperty ("sourceType", {}).toString();
        route.sourceId = (route.sourceType == "macro" || route.sourceType == "lfo"
                          || route.sourceType == "envelope" || route.sourceType == "mseg"
                          || route.sourceType == "random")
                           ? payload.getProperty ("sourceId", {}).toString() : juce::String();
        route.sourceChannel = (route.sourceType == "macro" || route.sourceType == "lfo"
                               || route.sourceType == "envelope" || route.sourceType == "mseg"
                               || route.sourceType == "random") ? 0
          : juce::jlimit (0, 16, (int) payload.getProperty ("sourceChannel", 0));
        route.sourceNumber = (route.sourceType == "macro" || route.sourceType == "lfo"
                              || route.sourceType == "envelope" || route.sourceType == "mseg"
                              || route.sourceType == "random")
          ? 0 : juce::jlimit (0, 127, (int) payload.getProperty ("sourceNumber", 0));
        route.targetId = payload.getProperty ("targetId", {}).toString();
        route.parameterId = payload.getProperty ("parameterId", {}).toString();
        route.targetCeId = targetClassCeId (route.targetId);
        route.amount = juce::jlimit (-1.0f, 1.0f,
                                     (float) (double) payload.getProperty ("amount", 0.25));

        if (! validModulationSourceType (route.sourceType))
        {
            emitError ("Unknown modulation source.");
            return;
        }
        if (route.sourceType == "macro" && rack.getPerformance().findMacro (route.sourceId) == nullptr)
        {
            emitError ("Unknown macro source.");
            return;
        }
        if (route.sourceType == "lfo" && rack.getPerformance().findMidiLfo (route.sourceId) == nullptr)
        {
            emitError ("Unknown LFO source.");
            return;
        }
        if (route.sourceType == "envelope"
            && rack.getPerformance().findEnvelope (route.sourceId) == nullptr)
        {
            emitError ("Unknown envelope source.");
            return;
        }
        if (route.sourceType == "mseg" && rack.getPerformance().findMseg (route.sourceId) == nullptr)
        {
            emitError ("Unknown MSEG source.");
            return;
        }
        if (route.sourceType == "random"
            && rack.getPerformance().findRandomModulator (route.sourceId) == nullptr)
        {
            emitError ("Unknown random modulator source.");
            return;
        }
        if (route.parameterId == "@macro"
            && route.sourceType != "lfo" && route.sourceType != "envelope"
            && route.sourceType != "mseg" && route.sourceType != "random")
        {
            emitError ("Only a generator can target a macro.");
            return;
        }
        if (! targetParameterExists (route.targetId, route.parameterId))
        {
            emitError ("Unknown modulation destination.");
            return;
        }

        bool copiedBase = false;
        for (const auto& existing : routes)
            if (existing.targetId == route.targetId && existing.parameterId == route.parameterId)
            {
                route.baseValue = existing.baseValue;
                copiedBase = true;
                break;
            }
        if (! copiedBase)
            route.baseValue = isVirtualParameterId (route.parameterId)
                                ? virtualParameterValue (route.targetId, route.parameterId)
                                : resolveParameter (route.targetId, route.parameterId)->getValue();

        routes.add (route);
        applyModulationTarget (route.targetId, route.parameterId);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setModulationRoute")
    {
        auto& routes = const_cast<Performance&> (rack.getPerformance()).modulationRoutes;
        ModulationRoute* route = nullptr;
        const auto routeId = payload.getProperty ("routeId", {}).toString();
        for (auto& candidate : routes)
            if (candidate.routeId == routeId)
            {
                route = &candidate;
                break;
            }
        if (route == nullptr)
        {
            emitError ("Unknown modulation route.");
            return;
        }

        auto updated = *route;
        const auto* fields = payload.getDynamicObject();
        if (fields != nullptr)
        {
            if (fields->hasProperty ("amount"))
                updated.amount = juce::jlimit (-1.0f, 1.0f, (float) (double) payload["amount"]);
            if (fields->hasProperty ("enabled"))
                updated.enabled = (bool) payload["enabled"];
            if (fields->hasProperty ("sourceChannel"))
                updated.sourceChannel = juce::jlimit (0, 16, (int) payload["sourceChannel"]);
            if (fields->hasProperty ("sourceNumber"))
                updated.sourceNumber = juce::jlimit (0, 127, (int) payload["sourceNumber"]);
            if (fields->hasProperty ("sourceType"))
            {
                const auto sourceType = payload["sourceType"].toString();
                if (! validModulationSourceType (sourceType))
                {
                    emitError ("Unknown modulation source.");
                    return;
                }
                updated.sourceType = sourceType;
                if (sourceType == "macro" || sourceType == "lfo" || sourceType == "envelope"
                    || sourceType == "mseg" || sourceType == "random")
                    updated.sourceChannel = 0;
                else
                    updated.sourceId.clear();
            }
            if (fields->hasProperty ("sourceId"))
                updated.sourceId = payload["sourceId"].toString();
        }
        if (updated.sourceType == "macro"
            && rack.getPerformance().findMacro (updated.sourceId) == nullptr)
        {
            emitError ("Unknown macro source.");
            return;
        }
        if (updated.sourceType == "lfo"
            && rack.getPerformance().findMidiLfo (updated.sourceId) == nullptr)
        {
            emitError ("Unknown LFO source.");
            return;
        }
        if (updated.sourceType == "envelope"
            && rack.getPerformance().findEnvelope (updated.sourceId) == nullptr)
        {
            emitError ("Unknown envelope source.");
            return;
        }
        if (updated.sourceType == "mseg"
            && rack.getPerformance().findMseg (updated.sourceId) == nullptr)
        {
            emitError ("Unknown MSEG source.");
            return;
        }
        if (updated.sourceType == "random"
            && rack.getPerformance().findRandomModulator (updated.sourceId) == nullptr)
        {
            emitError ("Unknown random modulator source.");
            return;
        }
        if (updated.parameterId == "@macro"
            && updated.sourceType != "lfo" && updated.sourceType != "envelope"
            && updated.sourceType != "mseg" && updated.sourceType != "random")
        {
            emitError ("Only a generator can target a macro.");
            return;
        }
        if (updated.sourceType == "macro" || updated.sourceType == "lfo"
            || updated.sourceType == "envelope" || updated.sourceType == "mseg"
            || updated.sourceType == "random")
        {
            updated.sourceChannel = 0;
            updated.sourceNumber = 0;
        }

        *route = updated;
        applyModulationTarget (route->targetId, route->parameterId);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "removeModulationRoute")
    {
        auto& routes = const_cast<Performance&> (rack.getPerformance()).modulationRoutes;
        const auto routeId = payload.getProperty ("routeId", {}).toString();
        ModulationRoute removed;
        bool found = false;
        for (int i = routes.size(); --i >= 0;)
            if (routes.getReference (i).routeId == routeId)
            {
                removed = routes.getReference (i);
                routes.remove (i);
                found = true;
                break;
            }
        if (! found)
        {
            emitError ("Unknown modulation route.");
            return;
        }

        bool stillTargeted = false;
        for (const auto& route : routes)
            stillTargeted = stillTargeted
                         || (route.targetId == removed.targetId
                             && route.parameterId == removed.parameterId);
        if (stillTargeted)
            applyModulationTarget (removed.targetId, removed.parameterId);
        else if (targetParameterExists (removed.targetId, removed.parameterId)
                 && (isVirtualParameterId (removed.parameterId)
                     || removed.targetCeId == targetClassCeId (removed.targetId)))
            writeTargetValueRaw (removed.targetId, removed.parameterId, removed.baseValue);

        savePerformance();
        emitState();
        return;
    }

    if (cmd == "clearModulationRoutes")
    {
        auto& routes = const_cast<Performance&> (rack.getPerformance()).modulationRoutes;
        const auto removed = routes;
        routes.clear();
        juce::StringArray restored;
        for (const auto& route : removed)
        {
            const auto key = route.targetId + "\n" + route.parameterId;
            if (restored.contains (key))
                continue;
            restored.add (key);
            if (targetParameterExists (route.targetId, route.parameterId)
                && (isVirtualParameterId (route.parameterId)
                    || route.targetCeId == targetClassCeId (route.targetId)))
                writeTargetValueRaw (route.targetId, route.parameterId, route.baseValue);
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addMidiLfo")
    {
        auto& lfos = const_cast<Performance&> (rack.getPerformance()).midiLfos;
        if (lfos.size() >= 32)
        {
            emitError ("The MIDI LFO rack is full.");
            return;
        }

        MidiLfo lfo;
        lfo.lfoId = juce::Uuid().toDashedString();
        lfo.name = payload.getProperty ("name", {}).toString().trim();
        if (lfo.name.isEmpty())
            lfo.name = "LFO " + juce::String (lfos.size() + 1);
        lfos.add (lfo);
        midiLfoRuntimes.erase (lfo.lfoId);
        tickMidiLfos();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setMidiLfo")
    {
        auto* lfo = const_cast<Performance&> (rack.getPerformance()).findMidiLfo (
            payload.getProperty ("lfoId", {}).toString());
        if (lfo == nullptr)
        {
            emitError ("Unknown MIDI LFO.");
            return;
        }

        auto updated = *lfo;
        if (const auto* fields = payload.getDynamicObject(); fields != nullptr)
        {
            if (fields->hasProperty ("name"))
            {
                const auto name = payload["name"].toString().trim();
                if (name.isNotEmpty()) updated.name = name;
            }
            if (fields->hasProperty ("shape"))
            {
                const auto shape = payload["shape"].toString();
                if (! validMidiLfoShape (shape))
                {
                    emitError ("Unknown LFO shape.");
                    return;
                }
                updated.shape = shape;
            }
            if (fields->hasProperty ("enabled"))     updated.enabled = (bool) payload["enabled"];
            if (fields->hasProperty ("sync"))        updated.sync = (bool) payload["sync"];
            if (fields->hasProperty ("rateHz"))
                updated.rateHz = juce::jlimit (0.01, 40.0, (double) payload["rateHz"]);
            if (fields->hasProperty ("syncBeats"))
                updated.syncBeats = juce::jlimit (0.03125, 64.0, (double) payload["syncBeats"]);
            if (fields->hasProperty ("phaseOffset"))
                updated.phaseOffset = juce::jlimit (0.0f, 1.0f,
                                                     (float) (double) payload["phaseOffset"]);
            if (fields->hasProperty ("minimum"))
                updated.minimum = juce::jlimit (0.0f, 1.0f, (float) (double) payload["minimum"]);
            if (fields->hasProperty ("maximum"))
                updated.maximum = juce::jlimit (0.0f, 1.0f, (float) (double) payload["maximum"]);
        }
        if (updated.minimum > updated.maximum)
            std::swap (updated.minimum, updated.maximum);
        *lfo = updated;
        tickMidiLfos();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "resetMidiLfo")
    {
        const auto lfoId = payload.getProperty ("lfoId", {}).toString();
        if (rack.getPerformance().findMidiLfo (lfoId) == nullptr)
        {
            emitError ("Unknown MIDI LFO.");
            return;
        }
        auto& runtime = midiLfoRuntimes[lfoId];
        runtime = {};
        runtime.syncOriginPpq = rack.getEngine().getTransport().getPositionPpq();
        runtime.retriggered = true;
        tickMidiLfos();
        emitState();
        return;
    }

    if (cmd == "removeMidiLfo")
    {
        auto& performance = const_cast<Performance&> (rack.getPerformance());
        const auto lfoId = payload.getProperty ("lfoId", {}).toString();
        int found = -1;
        for (int i = 0; i < performance.midiLfos.size(); ++i)
            if (performance.midiLfos.getReference (i).lfoId == lfoId)
            {
                found = i;
                break;
            }
        if (found < 0)
        {
            emitError ("Unknown MIDI LFO.");
            return;
        }

        setModulationSourceValue ("lfo", lfoId, 0, 0, 0.0f);
        for (const auto& output : performance.midiLfos.getReference (found).outputs)
        {
            midiLfoLastSentValue.erase (output.outputId);
            midiLfoLastSentSeconds.erase (output.outputId);
        }
        performance.midiLfos.remove (found);
        midiLfoRuntimes.erase (lfoId);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addMidiLfoOutput")
    {
        auto* lfo = const_cast<Performance&> (rack.getPerformance()).findMidiLfo (
            payload.getProperty ("lfoId", {}).toString());
        if (lfo == nullptr)
        {
            emitError ("Unknown MIDI LFO.");
            return;
        }
        if (lfo->outputs.size() >= 32)
        {
            emitError ("That LFO has too many MIDI outputs.");
            return;
        }

        MidiLfoOutput output;
        output.outputId = juce::Uuid().toDashedString();
        output.type = payload.getProperty ("type", "cc").toString();
        output.targetPartId = payload.getProperty ("targetPartId", {}).toString();
        output.channel = juce::jlimit (1, 16, (int) payload.getProperty ("channel", 1));
        output.number = juce::jlimit (0, output.type == "nrpn" ? 16383 : 127,
                                      (int) payload.getProperty ("number", 1));
        output.sysexTemplate = payload.getProperty ("sysexTemplate",
                                                     "F0 7D {value7} F7").toString().trim();
        if (! validMidiLfoOutputType (output.type))
        {
            emitError ("Unknown MIDI LFO output type.");
            return;
        }
        const auto* part = rack.getPerformance().findPart (output.targetPartId);
        if (part == nullptr || ! part->hardware)
        {
            emitError ("Choose a hardware part for the MIDI LFO output.");
            return;
        }
        if (output.type == "sysex")
        {
            juce::MidiMessage test;
            if (! buildMidiLfoSysEx (output.sysexTemplate, 0, 0, test))
            {
                emitError ("SysEx must start with F0, end with F7, and contain valid hex bytes or value placeholders.");
                return;
            }
        }
        // Deliberately stays disabled until the player reviews and enables it.
        lfo->outputs.add (output);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setMidiLfoOutput" || cmd == "removeMidiLfoOutput")
    {
        auto* lfo = const_cast<Performance&> (rack.getPerformance()).findMidiLfo (
            payload.getProperty ("lfoId", {}).toString());
        if (lfo == nullptr)
        {
            emitError ("Unknown MIDI LFO.");
            return;
        }
        const auto outputId = payload.getProperty ("outputId", {}).toString();
        int index = -1;
        for (int i = 0; i < lfo->outputs.size(); ++i)
            if (lfo->outputs.getReference (i).outputId == outputId)
            {
                index = i;
                break;
            }
        if (index < 0)
        {
            emitError ("Unknown MIDI LFO output.");
            return;
        }

        if (cmd == "removeMidiLfoOutput")
        {
            lfo->outputs.remove (index);
            midiLfoLastSentValue.erase (outputId);
            midiLfoLastSentSeconds.erase (outputId);
            savePerformance();
            emitState();
            return;
        }

        auto updated = lfo->outputs.getReference (index);
        if (const auto* fields = payload.getDynamicObject(); fields != nullptr)
        {
            if (fields->hasProperty ("type"))          updated.type = payload["type"].toString();
            if (fields->hasProperty ("targetPartId"))  updated.targetPartId = payload["targetPartId"].toString();
            if (fields->hasProperty ("channel"))
                updated.channel = juce::jlimit (1, 16, (int) payload["channel"]);
            if (fields->hasProperty ("number"))        updated.number = (int) payload["number"];
            if (fields->hasProperty ("sysexTemplate")) updated.sysexTemplate = payload["sysexTemplate"].toString().trim();
            if (fields->hasProperty ("enabled"))       updated.enabled = (bool) payload["enabled"];
        }
        if (! validMidiLfoOutputType (updated.type))
        {
            emitError ("Unknown MIDI LFO output type.");
            return;
        }
        updated.number = juce::jlimit (0, updated.type == "nrpn" ? 16383 : 127,
                                       updated.number);
        const auto* target = rack.getPerformance().findPart (updated.targetPartId);
        if (target == nullptr || ! target->hardware)
        {
            emitError ("Choose a hardware part for the MIDI LFO output.");
            return;
        }
        if (updated.type == "sysex")
        {
            juce::MidiMessage test;
            if (! buildMidiLfoSysEx (updated.sysexTemplate, 0, 0, test))
            {
                emitError ("SysEx must start with F0, end with F7, and contain valid hex bytes or value placeholders.");
                return;
            }
        }
        lfo->outputs.set (index, updated);
        midiLfoLastSentValue.erase (outputId);
        midiLfoLastSentSeconds.erase (outputId);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addEnvelope")
    {
        auto& envelopes = const_cast<Performance&> (rack.getPerformance()).envelopes;
        if (envelopes.size() >= 32)
        {
            emitError ("The envelope rack is full.");
            return;
        }
        EnvelopeGenerator envelope;
        envelope.envelopeId = juce::Uuid().toDashedString();
        envelope.name = payload.getProperty ("name", {}).toString().trim();
        if (envelope.name.isEmpty())
            envelope.name = "Envelope " + juce::String (envelopes.size() + 1);
        envelopes.add (envelope);
        envelopeRuntimes.erase (envelope.envelopeId);
        tickEnvelopeGenerators();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setEnvelope")
    {
        auto* envelope = const_cast<Performance&> (rack.getPerformance()).findEnvelope (
            payload.getProperty ("envelopeId", {}).toString());
        if (envelope == nullptr)
        {
            emitError ("Unknown envelope.");
            return;
        }
        auto updated = *envelope;
        if (const auto* fields = payload.getDynamicObject(); fields != nullptr)
        {
            if (fields->hasProperty ("name"))
            {
                const auto name = payload["name"].toString().trim();
                if (name.isNotEmpty()) updated.name = name;
            }
            if (fields->hasProperty ("enabled")) updated.enabled = (bool) payload["enabled"];
            if (fields->hasProperty ("channel"))
                updated.channel = juce::jlimit (0, 16, (int) payload["channel"]);
            if (fields->hasProperty ("noteLow"))
                updated.noteLow = juce::jlimit (0, 127, (int) payload["noteLow"]);
            if (fields->hasProperty ("noteHigh"))
                updated.noteHigh = juce::jlimit (0, 127, (int) payload["noteHigh"]);
            if (fields->hasProperty ("retrigger")) updated.retrigger = (bool) payload["retrigger"];
            if (fields->hasProperty ("attackMs"))
                updated.attackMs = juce::jlimit (0.0, 60000.0, (double) payload["attackMs"]);
            if (fields->hasProperty ("decayMs"))
                updated.decayMs = juce::jlimit (0.0, 60000.0, (double) payload["decayMs"]);
            if (fields->hasProperty ("sustain"))
                updated.sustain = juce::jlimit (0.0f, 1.0f, (float) (double) payload["sustain"]);
            if (fields->hasProperty ("releaseMs"))
                updated.releaseMs = juce::jlimit (0.0, 60000.0, (double) payload["releaseMs"]);
            if (fields->hasProperty ("curve"))
                updated.curve = juce::jlimit (-1.0f, 1.0f, (float) (double) payload["curve"]);
            if (fields->hasProperty ("velocityAmount"))
                updated.velocityAmount = juce::jlimit (0.0f, 1.0f,
                                                        (float) (double) payload["velocityAmount"]);
        }
        if (updated.noteLow > updated.noteHigh)
            std::swap (updated.noteLow, updated.noteHigh);
        const auto filterChanged = updated.channel != envelope->channel
                                || updated.noteLow != envelope->noteLow
                                || updated.noteHigh != envelope->noteHigh;
        *envelope = updated;
        auto& runtime = envelopeRuntimes[envelope->envelopeId];
        if (filterChanged)
        {
            runtime.heldNotes.clear();
            triggerEnvelopeRelease (runtime);
        }
        if (! envelope->enabled)
        {
            runtime = {};
            setModulationSourceValue ("envelope", envelope->envelopeId, 0, 0, 0.0f);
        }
        tickEnvelopeGenerators();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "triggerEnvelope")
    {
        const auto* envelope = rack.getPerformance().findEnvelope (
            payload.getProperty ("envelopeId", {}).toString());
        if (envelope == nullptr)
        {
            emitError ("Unknown envelope.");
            return;
        }
        auto& runtime = envelopeRuntimes[envelope->envelopeId];
        const auto gate = (bool) payload.getProperty ("gate", true);
        if (gate)
        {
            const auto wasEmpty = runtime.heldNotes.empty();
            runtime.heldNotes.insert (-1); // the editor's audition gate
            if (envelope->enabled && (envelope->retrigger || wasEmpty))
                triggerEnvelopeAttack (*envelope, runtime,
                    juce::jlimit (0.0f, 1.0f,
                                  (float) (double) payload.getProperty ("velocity", 1.0)));
        }
        else
        {
            runtime.heldNotes.erase (-1);
            if (runtime.heldNotes.empty())
                triggerEnvelopeRelease (runtime);
        }
        tickEnvelopeGenerators();
        emitState();
        return;
    }

    if (cmd == "resetEnvelope")
    {
        const auto envelopeId = payload.getProperty ("envelopeId", {}).toString();
        if (rack.getPerformance().findEnvelope (envelopeId) == nullptr)
        {
            emitError ("Unknown envelope.");
            return;
        }
        envelopeRuntimes[envelopeId] = {};
        setModulationSourceValue ("envelope", envelopeId, 0, 0, 0.0f);
        tickEnvelopeGenerators();
        emitState();
        return;
    }

    if (cmd == "removeEnvelope")
    {
        auto& envelopes = const_cast<Performance&> (rack.getPerformance()).envelopes;
        const auto envelopeId = payload.getProperty ("envelopeId", {}).toString();
        int found = -1;
        for (int i = 0; i < envelopes.size(); ++i)
            if (envelopes.getReference (i).envelopeId == envelopeId)
            {
                found = i;
                break;
            }
        if (found < 0)
        {
            emitError ("Unknown envelope.");
            return;
        }
        setModulationSourceValue ("envelope", envelopeId, 0, 0, 0.0f);
        envelopes.remove (found);
        envelopeRuntimes.erase (envelopeId);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addMseg")
    {
        auto& msegs = const_cast<Performance&> (rack.getPerformance()).msegs;
        if (msegs.size() >= 32)
        {
            emitError ("The MSEG rack is full.");
            return;
        }
        MsegGenerator mseg;
        mseg.msegId = juce::Uuid().toDashedString();
        mseg.name = payload.getProperty ("name", {}).toString().trim();
        if (mseg.name.isEmpty())
            mseg.name = "MSEG " + juce::String (msegs.size() + 1);
        const auto addPoint = [&mseg] (float position, float value)
        {
            MsegPoint point;
            point.pointId = juce::Uuid().toDashedString();
            point.position = position;
            point.value = value;
            mseg.points.add (std::move (point));
        };
        addPoint (0.0f, 0.0f);
        addPoint (0.25f, 1.0f);
        addPoint (0.5f, 0.2f);
        addPoint (0.75f, 0.8f);
        addPoint (1.0f, 0.0f);
        msegs.add (std::move (mseg));
        tickMsegs();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setMseg")
    {
        auto* mseg = const_cast<Performance&> (rack.getPerformance()).findMseg (
            payload.getProperty ("msegId", {}).toString());
        if (mseg == nullptr)
        {
            emitError ("Unknown MSEG.");
            return;
        }
        auto updated = *mseg;
        if (const auto* fields = payload.getDynamicObject(); fields != nullptr)
        {
            if (fields->hasProperty ("name"))
            {
                const auto name = payload["name"].toString().trim();
                if (name.isNotEmpty()) updated.name = name;
            }
            if (fields->hasProperty ("enabled")) updated.enabled = (bool) payload["enabled"];
            if (fields->hasProperty ("sync")) updated.sync = (bool) payload["sync"];
            if (fields->hasProperty ("rateHz"))
                updated.rateHz = juce::jlimit (0.01, 40.0, (double) payload["rateHz"]);
            if (fields->hasProperty ("syncBeats"))
                updated.syncBeats = juce::jlimit (0.03125, 64.0, (double) payload["syncBeats"]);
            if (fields->hasProperty ("phaseOffset"))
                updated.phaseOffset = juce::jlimit (0.0f, 1.0f,
                    (float) (double) payload["phaseOffset"]);
            if (fields->hasProperty ("points"))
            {
                const auto* pointArray = payload["points"].getArray();
                if (pointArray == nullptr || pointArray->size() < 2 || pointArray->size() > 64)
                {
                    emitError ("An MSEG needs 2 to 64 points.");
                    return;
                }
                juce::Array<MsegPoint> parsed;
                juce::StringArray seenIds;
                for (const auto& p : *pointArray)
                {
                    MsegPoint point;
                    point.pointId = p.getProperty ("pointId", {}).toString();
                    if (point.pointId.isEmpty())
                        point.pointId = juce::Uuid().toDashedString();
                    if (seenIds.contains (point.pointId))
                    {
                        emitError ("MSEG point identities must be unique.");
                        return;
                    }
                    seenIds.add (point.pointId);
                    point.position = juce::jlimit (0.0f, 1.0f,
                        (float) (double) p.getProperty ("position", 0.0));
                    point.value = juce::jlimit (0.0f, 1.0f,
                        (float) (double) p.getProperty ("value", 0.0));
                    point.curve = juce::jlimit (-1.0f, 1.0f,
                        (float) (double) p.getProperty ("curve", 0.0));
                    parsed.add (std::move (point));
                }
                std::sort (parsed.begin(), parsed.end(),
                           [] (const MsegPoint& a, const MsegPoint& b)
                           { return a.position < b.position; });
                parsed.getReference (0).position = 0.0f;
                parsed.getReference (parsed.size() - 1).position = 1.0f;
                updated.points = std::move (parsed);
            }
        }
        *mseg = std::move (updated);
        if (! mseg->enabled)
        {
            msegRuntimes[mseg->msegId] = {};
            setModulationSourceValue ("mseg", mseg->msegId, 0, 0, 0.0f);
        }
        tickMsegs();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "resetMseg")
    {
        const auto msegId = payload.getProperty ("msegId", {}).toString();
        if (rack.getPerformance().findMseg (msegId) == nullptr)
        {
            emitError ("Unknown MSEG.");
            return;
        }
        msegRuntimes[msegId] = {};
        tickMsegs();
        emitState();
        return;
    }

    if (cmd == "removeMseg")
    {
        auto& msegs = const_cast<Performance&> (rack.getPerformance()).msegs;
        const auto msegId = payload.getProperty ("msegId", {}).toString();
        int found = -1;
        for (int i = 0; i < msegs.size(); ++i)
            if (msegs.getReference (i).msegId == msegId)
            {
                found = i;
                break;
            }
        if (found < 0)
        {
            emitError ("Unknown MSEG.");
            return;
        }
        setModulationSourceValue ("mseg", msegId, 0, 0, 0.0f);
        msegs.remove (found);
        msegRuntimes.erase (msegId);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addRandomModulator")
    {
        auto& randoms = const_cast<Performance&> (rack.getPerformance()).randomModulators;
        if (randoms.size() >= 32)
        {
            emitError ("The random modulator rack is full.");
            return;
        }
        RandomModulator random;
        random.randomId = juce::Uuid().toDashedString();
        random.name = payload.getProperty ("name", {}).toString().trim();
        if (random.name.isEmpty())
            random.name = "Random " + juce::String (randoms.size() + 1);
        const auto requestedMode = payload.getProperty ("mode", "sampleHold").toString();
        if (validRandomModulatorMode (requestedMode))
            random.mode = requestedMode;
        random.seed = juce::Random::getSystemRandom().nextInt (0x7ffffffe) + 1;
        randoms.add (std::move (random));
        tickRandomModulators();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setRandomModulator")
    {
        auto* random = const_cast<Performance&> (rack.getPerformance()).findRandomModulator (
            payload.getProperty ("randomId", {}).toString());
        if (random == nullptr)
        {
            emitError ("Unknown random modulator.");
            return;
        }
        auto updated = *random;
        if (const auto* fields = payload.getDynamicObject(); fields != nullptr)
        {
            if (fields->hasProperty ("name"))
            {
                const auto name = payload["name"].toString().trim();
                if (name.isNotEmpty()) updated.name = name;
            }
            if (fields->hasProperty ("mode"))
            {
                const auto mode = payload["mode"].toString();
                if (! validRandomModulatorMode (mode))
                {
                    emitError ("Unknown random modulator mode.");
                    return;
                }
                updated.mode = mode;
            }
            if (fields->hasProperty ("enabled")) updated.enabled = (bool) payload["enabled"];
            if (fields->hasProperty ("sync")) updated.sync = (bool) payload["sync"];
            if (fields->hasProperty ("rateHz"))
                updated.rateHz = juce::jlimit (0.01, 40.0, (double) payload["rateHz"]);
            if (fields->hasProperty ("syncBeats"))
                updated.syncBeats = juce::jlimit (0.03125, 64.0,
                                                  (double) payload["syncBeats"]);
            if (fields->hasProperty ("seed"))
                updated.seed = juce::jlimit (1, 0x7fffffff, (int) payload["seed"]);
            if (fields->hasProperty ("probability"))
                updated.probability = juce::jlimit (0.0f, 1.0f,
                    (float) (double) payload["probability"]);
            if (fields->hasProperty ("smoothing"))
                updated.smoothing = juce::jlimit (0.0f, 1.0f,
                    (float) (double) payload["smoothing"]);
            if (fields->hasProperty ("stepSize"))
                updated.stepSize = juce::jlimit (0.0f, 1.0f,
                    (float) (double) payload["stepSize"]);
            if (fields->hasProperty ("chaos"))
                updated.chaos = juce::jlimit (0.0f, 1.0f,
                    (float) (double) payload["chaos"]);
            if (fields->hasProperty ("minimum"))
                updated.minimum = juce::jlimit (0.0f, 1.0f,
                    (float) (double) payload["minimum"]);
            if (fields->hasProperty ("maximum"))
                updated.maximum = juce::jlimit (0.0f, 1.0f,
                    (float) (double) payload["maximum"]);
        }
        if (updated.minimum > updated.maximum)
            std::swap (updated.minimum, updated.maximum);
        *random = std::move (updated);
        randomModulatorRuntimes[random->randomId] = {};
        if (! random->enabled)
            setModulationSourceValue ("random", random->randomId, 0, 0, 0.0f);
        tickRandomModulators();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "resetRandomModulator")
    {
        const auto randomId = payload.getProperty ("randomId", {}).toString();
        if (rack.getPerformance().findRandomModulator (randomId) == nullptr)
        {
            emitError ("Unknown random modulator.");
            return;
        }
        randomModulatorRuntimes[randomId] = {};
        tickRandomModulators();
        emitState();
        return;
    }

    if (cmd == "removeRandomModulator")
    {
        auto& randoms = const_cast<Performance&> (rack.getPerformance()).randomModulators;
        const auto randomId = payload.getProperty ("randomId", {}).toString();
        int found = -1;
        for (int i = 0; i < randoms.size(); ++i)
            if (randoms.getReference (i).randomId == randomId)
            {
                found = i;
                break;
            }
        if (found < 0)
        {
            emitError ("Unknown random modulator.");
            return;
        }
        setModulationSourceValue ("random", randomId, 0, 0, 0.0f);
        randoms.remove (found);
        randomModulatorRuntimes.erase (randomId);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addBus")
    {
        // Buses are routing, and routing is the advanced tier — the same gate the returns
        // and the multi-output pairs already sit behind.
        if (! requireFeature (licensing::Feature::advancedRouting))
            return;

        const auto name = payload.getProperty ("name", {}).toString().trim();
        rack.addBus (name.isNotEmpty() ? name
                                       : "Bus " + juce::String (rack.getPerformance().buses.size() + 1));
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "removeBus")
    {
        if (! rack.removeBus (payload.getProperty ("busId", {}).toString()))
        {
            emitError ("Unknown bus.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "renameBus")
    {
        if (! rack.renameBus (payload.getProperty ("busId", {}).toString(),
                              payload.getProperty ("name", {}).toString().trim()))
        {
            emitError ("Unknown bus.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setBusLevel")
    {
        if (! rack.setBusLevel (payload.getProperty ("busId", {}).toString(),
                                (float) (double) payload.getProperty ("level", 1.0)))
        {
            emitError ("Unknown bus.");
            return;
        }
        schedulePerformanceSave();
        emitState();
        return;
    }

    if (cmd == "setBusDestination")
    {
        const auto busId = payload.getProperty ("busId", {}).toString();
        const auto destination = payload.getProperty ("destinationBusId", {}).toString();
        if (! rack.setBusDestination (busId, destination))
        {
            // The refusal a person can act on: a loop is the interesting failure here, and
            // saying "unknown bus" for it would send them looking for the wrong thing.
            emitError (rack.getPerformance().findBus (busId) == nullptr
                         ? juce::String ("Unknown bus.")
                         : "That would feed a bus back into itself.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setPartDestination")
    {
        if (! rack.setPartDestination (payload.getProperty ("partId", {}).toString(),
                                       payload.getProperty ("busId", {}).toString()))
        {
            emitError ("Unknown rack part or bus.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addReturn")
    {
        if (! requireFeature (licensing::Feature::advancedRouting))
            return;

        const auto name = payload.getProperty ("name", {}).toString().trim();
        rack.addReturn (name.isNotEmpty() ? name
                                          : "Return " + juce::String (rack.getPerformance().returns.size() + 1));
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "removeReturn")
    {
        if (! rack.removeReturn (payload.getProperty ("returnId", {}).toString()))
        {
            emitError ("Unknown return.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "renameReturn")
    {
        if (! rack.renameReturn (payload.getProperty ("returnId", {}).toString(),
                                 payload.getProperty ("name", {}).toString().trim()))
        {
            emitError ("Unknown return.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setReturnLevel")
    {
        if (! rack.setReturnLevel (payload.getProperty ("returnId", {}).toString(),
                                   (float) (double) payload.getProperty ("level", 1.0)))
        {
            emitError ("Unknown return.");
            return;
        }
        schedulePerformanceSave();
        emitState();
        return;
    }

    if (cmd == "setSendLevel")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto returnId = payload.getProperty ("returnId", {}).toString();
        const auto level = (float) (double) payload.getProperty ("level", 0.0);
        if (rack.getPerformance().findPart (partId) == nullptr
            || rack.getPerformance().findReturn (returnId) == nullptr)
        {
            emitError ("Unknown part or return.");
            return;
        }
        writeTargetBaseValue (partId, "@send:" + returnId, level * 0.5f);
        recordGestureValue (partId, "@send:" + returnId, level * 0.5f);
        schedulePerformanceSave();
        emitState();
        return;
    }

    if (cmd == "setExtraOut")
    {
        if (! requireFeature (licensing::Feature::advancedRouting))
            return;

        if (! rack.setExtraOut (payload.getProperty ("partId", {}).toString(),
                                (int) payload.getProperty ("pairIndex", 0),
                                (float) (double) payload.getProperty ("gain", 1.0)))
        {
            emitError ("Unknown part, or that is not an extra output pair.");
            return;
        }
        schedulePerformanceSave();
        emitState();
        return;
    }

    if (cmd == "removeExtraOut")
    {
        if (! rack.removeExtraOut (payload.getProperty ("partId", {}).toString(),
                                   (int) payload.getProperty ("pairIndex", 0)))
        {
            emitError ("That part has no such output route.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setHardwareConfig")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }

        // Absent fields keep their value, like setPartMixer — the command is also how a
        // software part BECOMES hardware, so the current values are the defaults.
        InstrumentRackHost::HardwareConfig config;
        config.midiOutputId       = part->midiOutputId;
        config.midiOutputName     = part->midiOutputName;
        config.midiOutChannel     = part->midiOutChannel;
        config.audioReturnChannel = part->audioReturnChannel;
        config.audioReturnStereo  = part->audioReturnStereo;
        config.programBank        = part->programBank;
        config.programNumber      = part->programNumber;
        config.deviceProfileId    = part->deviceProfileId;

        if (const auto* fields = payload.getDynamicObject())
        {
            if (fields->hasProperty ("midiOutputId"))       config.midiOutputId       = payload["midiOutputId"].toString();
            if (fields->hasProperty ("midiOutputName"))     config.midiOutputName     = payload["midiOutputName"].toString();
            if (fields->hasProperty ("midiOutChannel"))     config.midiOutChannel     = (int) payload["midiOutChannel"];
            if (fields->hasProperty ("audioReturnChannel")) config.audioReturnChannel = (int) payload["audioReturnChannel"];
            if (fields->hasProperty ("audioReturnStereo"))  config.audioReturnStereo  = (bool) payload["audioReturnStereo"];
            if (fields->hasProperty ("programBank"))        config.programBank        = (int) payload["programBank"];
            if (fields->hasProperty ("programNumber"))      config.programNumber      = (int) payload["programNumber"];
            if (fields->hasProperty ("deviceProfileId"))    config.deviceProfileId    = payload["deviceProfileId"].toString();
        }

        rack.setHardwareConfig (partId, config);
        openHardwareMidi (partId);
        restartAudioIfNeeded();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "clearHardware")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        if (! rack.clearHardware (partId))
        {
            emitError ("That part is not a hardware instrument.");
            return;
        }
        hardwareMidiErrors.erase (partId);
        microtuningErrors.erase (partId);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setPartMidiSource")
    {
        // One part driving another: the destination takes the source's chain output instead
        // of the keyboard. Refusals are the model's — a loop, or a part that is not there.
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto sourcePartId = payload.getProperty ("sourcePartId", {}).toString();
        const auto& performance = rack.getPerformance();
        if (performance.findPart (partId) == nullptr
            || (sourcePartId.isNotEmpty() && performance.findPart (sourcePartId) == nullptr))
        {
            emitError ("Unknown rack part.");
            return;
        }
        if (performance.midiRoutingWouldLoop (partId, sourcePartId))
        {
            emitError (sourcePartId == partId
                         ? "A part cannot take its MIDI from itself."
                         : "That would loop — the source already takes its MIDI from this part.");
            return;
        }
        if (! rack.setPartMidiSource (partId, sourcePartId))
        {
            emitError ("Remove that part from its layer before giving it another MIDI source.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "sendHardwareProgram")
    {
        if (! rack.sendHardwareProgram (payload.getProperty ("partId", {}).toString()))
        {
            emitError ("That part has no program to send — configure a bank or program first.");
            return;
        }
        return;
    }

    // -- hardware total recall -------------------------------------------------------------

    if (cmd == "captureHardwarePatch")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr || ! part->hardware)
        {
            emitError ("That part is not a hardware instrument.");
            return;
        }

        {
            const std::scoped_lock lock (midiActivityLock);
            pendingPatchSysex.clear();
        }
        patchCapture = {};
        patchCapture.armed = true;
        patchCapture.partId = partId;
        patchCaptureListening.store (true);
        emitHardwarePatchCapture (true, partId, 0, 0);
        return;
    }

    if (cmd == "cancelHardwarePatchCapture")
    {
        patchCaptureListening.store (false);
        {
            const std::scoped_lock lock (midiActivityLock);
            pendingPatchSysex.clear();
        }
        patchCapture = {};
        emitHardwarePatchCapture (false, {}, 0, 0);
        return;
    }

    if (cmd == "finishHardwarePatchCapture")
    {
        // Whatever arrived in the window is the patch, so drain first: the last message may
        // still be sitting in the observer's queue when the player presses Done.
        drainHardwarePatchCapture();

        if (! patchCapture.armed)
        {
            emitError ("No patch capture is running.");
            return;
        }

        const auto partId = patchCapture.partId;
        auto messages = std::move (patchCapture.messages);
        patchCaptureListening.store (false);
        patchCapture = {};

        if (messages.empty())
        {
            emitHardwarePatchCapture (false, {}, 0, 0);
            emitError ("Nothing arrived. Send a patch dump from the synth while capture is armed.");
            return;
        }

        juce::MemoryBlock blob;
        for (const auto& message : messages)
            blob.append (message.getRawData(), (size_t) message.getRawDataSize());

        auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitHardwarePatchCapture (false, {}, 0, 0);
            emitError ("Unknown rack part.");
            return;
        }

        auto name = payload.getProperty ("name", {}).toString().trim();
        if (name.isEmpty())
            name = "Captured patch";

        if (! rack.setHardwarePatch (partId, blob.toBase64Encoding(), name))
        {
            emitHardwarePatchCapture (false, {}, 0, 0);
            emitError ("Unknown rack part.");
            return;
        }

        emitHardwarePatchCapture (false, partId, (int) messages.size(), (int) blob.getSize());
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "clearHardwarePatch")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        if (! rack.setHardwarePatch (partId, {}, {}))
        {
            emitError ("Unknown rack part.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setHardwareRestorePolicy")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto policy = payload.getProperty ("policy", {}).toString();
        if (policy != "ask" && policy != "always" && policy != "never")
        {
            emitError ("Restore policy must be ask, always or never.");
            return;
        }
        if (! rack.setHardwareRestorePolicy (partId, policy))
        {
            emitError ("Unknown rack part.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "compareHardwarePatches")
    {
        // What changed between the patch on a part and one in the library — or between two
        // library patches. Offsets, not meanings: the bytes stay unread here as everywhere.
        ensureLibrary();
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto recordIdA = payload.getProperty ("recordIdA", {}).toString();
        const auto recordId = payload.getProperty ("recordId", payload.getProperty ("recordIdB", {})).toString();

        juce::String nameA, nameB, blobA, blobB;
        if (partId.isNotEmpty())
        {
            const auto* part = rack.getPerformance().findPart (partId);
            if (part == nullptr || ! part->hardware)
            {
                emitError ("That part is not a hardware instrument.");
                return;
            }
            if (part->hardwarePatchBase64.isEmpty())
            {
                emitError ("That part has no captured patch to compare.");
                return;
            }
            nameA = part->hardwarePatchName.isNotEmpty() ? part->hardwarePatchName
                                                         : juce::String ("The part's patch");
            blobA = part->hardwarePatchBase64;
        }
        else if (const auto* a = library.find (recordIdA); a != nullptr && a->sourceType == "hardwarePatch")
        {
            nameA = a->name;
            blobA = a->stateBlobBase64;
        }
        else
        {
            emitError ("Name a hardware part or a hardware patch record to compare from.");
            return;
        }

        const auto* b = library.find (recordId);
        if (b == nullptr || b->sourceType != "hardwarePatch")
        {
            emitError ("That library record is not a hardware patch.");
            return;
        }
        nameB = b->name;
        blobB = b->stateBlobBase64;

        juce::MemoryBlock bytesA, bytesB;
        if (! bytesA.fromBase64Encoding (blobA) || ! bytesB.fromBase64Encoding (blobB))
        {
            emitError ("One of the patches could not be read back.");
            return;
        }

        auto result = patchDiff::toVar (patchDiff::compare (bytesA, bytesB));
        if (auto* obj = result.getDynamicObject())
        {
            obj->setProperty ("partId",   partId);
            obj->setProperty ("recordId", recordId);
            obj->setProperty ("nameA",    nameA);
            obj->setProperty ("nameB",    nameB);
        }
        if (options.emit != nullptr)
            options.emit ("instrumentHostPatchCompare", result);
        return;
    }

    if (cmd == "sendHardwarePatch")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr || ! part->hardware)
        {
            emitError ("That part is not a hardware instrument.");
            return;
        }
        if (part->hardwarePatchBase64.isEmpty())
        {
            emitError ("That part has no captured patch to send.");
            return;
        }

        const auto before = patchSends.size();
        queueHardwarePatchSend (partId);
        if (patchSends.size() == before && before == 0)
        {
            emitError ("That part's captured patch could not be read back.");
            return;
        }
        return;
    }

    // -- Stage 6: transport ----------------------------------------------------------------

    if (cmd == "transportPlay" || cmd == "transportStop" || cmd == "transportContinue")
    {
        auto& transport = rack.getEngine().getTransport();
        if (cmd == "transportPlay")          transport.start();
        else if (cmd == "transportStop")     transport.stop();
        else                                 transport.continuePlayback();
        emitState();
        return;
    }

    if (cmd == "setTempo")
    {
        auto& performance = rack.getPerformance();
        const auto tempo = juce::jlimit (20.0, 300.0, (double) payload.getProperty ("tempo", 120.0));
        rack.getEngine().getTransport().setTempo (tempo);
        const_cast<Performance&> (performance).transport.tempo = tempo;
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setTimeSignature")
    {
        const auto numerator = juce::jlimit (1, 32, (int) payload.getProperty ("numerator", 4));
        const auto denominator = juce::jlimit (2, 16, (int) payload.getProperty ("denominator", 4));
        rack.getEngine().getTransport().setTimeSignature (numerator, denominator);
        auto& settings = const_cast<Performance&> (rack.getPerformance()).transport;
        settings.timeSignatureNumerator = numerator;
        settings.timeSignatureDenominator = denominator;
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setTransportPosition")
    {
        rack.getEngine().getTransport().setPosition ((double) payload.getProperty ("ppq", 0.0));
        emitState();
        return;
    }

    if (cmd == "setExternalClock")
    {
        const auto enabled = (bool) payload.getProperty ("enabled", false);
        rack.getEngine().getTransport().setExternalClockEnabled (enabled);
        const_cast<Performance&> (rack.getPerformance()).transport.externalClock = enabled;
        savePerformance();
        emitState();
        return;
    }

    // -- Stage 6: patterns, lanes and steps -------------------------------------------------

    if (cmd == "extractGrooveTemplate")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        if (performance.grooves.size() >= 32)
        {
            emitError ("Remove a groove before keeping another one.");
            return;
        }

        const auto* pattern = performance.findPattern (
            payload.getProperty ("patternId", {}).toString());
        if (pattern == nullptr)
        {
            emitError ("Unknown pattern.");
            return;
        }

        auto groove = perf::grooveFromLane (*pattern,
                                            payload.getProperty ("laneId", {}).toString(),
                                            payload.getProperty ("name", {}).toString());
        // Same floor as an imported groove: two offsets is the least that can describe a feel,
        // and grooveFromLane answers with none when there was nothing to read.
        if (groove.timingOffsets.size() < 2)
        {
            emitError ("That lane has no feel to read — it needs at least two steps.");
            return;
        }

        groove.grooveId = juce::Uuid().toDashedString();
        performance.grooves.add (std::move (groove));
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "importGrooveTemplate" || cmd == "removeGrooveTemplate"
        || cmd == "applyGrooveTemplate")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        if (cmd == "importGrooveTemplate")
        {
            if (performance.grooves.size() >= 32)
            {
                emitError ("Remove a groove before importing another one.");
                return;
            }

            perf::GrooveTemplate groove;
            groove.grooveId = juce::Uuid().toDashedString();
            groove.name = payload.getProperty ("name", "Imported groove").toString()
                              .trim().substring (0, 80);
            if (groove.name.isEmpty())
                groove.name = "Imported groove";
            groove.source = "imported";
            groove.stepsPerBeat = juce::jlimit (1, 16,
                (int) payload.getProperty ("stepsPerBeat", 4));
            if (const auto* values = payload.getProperty ("timingOffsets", {}).getArray())
                for (const auto& value : *values)
                {
                    if (groove.timingOffsets.size() >= 64)
                        break;
                    groove.timingOffsets.add (juce::jlimit (-0.5f, 0.5f,
                                                             (float) (double) value));
                }
            if (groove.timingOffsets.size() < 2)
            {
                emitError ("A groove needs at least two timing offsets.");
                return;
            }
            if (const auto* values = payload.getProperty ("velocityMultipliers", {}).getArray())
                for (const auto& value : *values)
                {
                    if (groove.velocityMultipliers.size() >= 64)
                        break;
                    groove.velocityMultipliers.add (juce::jlimit (0.25f, 2.0f,
                                                                    (float) (double) value));
                }
            performance.grooves.add (std::move (groove));
        }
        else
        {
            const auto grooveId = payload.getProperty ("grooveId", {}).toString();
            int grooveIndex = -1;
            for (int i = 0; i < performance.grooves.size(); ++i)
                if (performance.grooves.getReference (i).grooveId == grooveId)
                {
                    grooveIndex = i;
                    break;
                }
            if (grooveIndex < 0)
            {
                emitError ("Unknown groove template.");
                return;
            }

            if (cmd == "removeGrooveTemplate")
            {
                if (performance.grooves.getReference (grooveIndex).source == "factory")
                {
                    emitError ("Factory grooves cannot be removed.");
                    return;
                }
                performance.grooves.remove (grooveIndex);
            }
            else
            {
                auto* pattern = performance.findPattern (
                    payload.getProperty ("patternId", {}).toString());
                if (pattern == nullptr)
                {
                    emitError ("Unknown pattern.");
                    return;
                }
                perf::applyGrooveTemplate (*pattern, performance.grooves.getReference (grooveIndex),
                    juce::jlimit (0.0f, 1.0f,
                        (float) (double) payload.getProperty ("amount", 1.0)),
                    (bool) payload.getProperty ("applyVelocity", true));
                recompilePerformance();
            }
        }

        savePerformance();
        emitState();
        return;
    }

    if (cmd == "extractGestureShape")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        if (performance.gestureShapes.size() >= 32)
        {
            emitError ("Remove a gesture before keeping another one.");
            return;
        }

        const auto* pattern = performance.findPattern (
            payload.getProperty ("patternId", {}).toString());
        if (pattern == nullptr)
        {
            emitError ("Unknown pattern.");
            return;
        }

        auto shape = perf::gestureFromLane (*pattern,
                                            payload.getProperty ("laneId", {}).toString(),
                                            payload.getProperty ("name", {}).toString());
        // gestureFromLane answers with nothing when there was nothing to read: a lane that is
        // not a parameter or cc lane, or one with fewer than two moves in it.
        if (shape.points.size() < 2)
        {
            emitError ("That lane has no movement to read — it needs at least two steps that "
                       "moved something.");
            return;
        }

        shape.gestureId = juce::Uuid().toDashedString();
        performance.gestureShapes.add (std::move (shape));
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "importGestureShape" || cmd == "removeGestureShape"
        || cmd == "applyGestureShape")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        if (cmd == "importGestureShape")
        {
            if (performance.gestureShapes.size() >= 32)
            {
                emitError ("Remove a gesture before importing another one.");
                return;
            }

            perf::GestureShape shape;
            shape.gestureId = juce::Uuid().toDashedString();
            shape.name = payload.getProperty ("name", "Imported gesture").toString()
                             .trim().substring (0, 80);
            if (shape.name.isEmpty())
                shape.name = "Imported gesture";
            shape.source = "imported";
            if (const auto* values = payload.getProperty ("points", {}).getArray())
                for (const auto& value : *values)
                {
                    if (shape.points.size() >= perf::gestureShapePoints)
                        break;
                    shape.points.add (juce::jlimit (0.0f, 1.0f, (float) (double) value));
                }
            if (shape.points.size() < 2)
            {
                emitError ("A gesture needs at least two points — one value is a position, "
                           "not a movement.");
                return;
            }
            performance.gestureShapes.add (std::move (shape));
        }
        else
        {
            const auto gestureId = payload.getProperty ("gestureId", {}).toString();
            int gestureIndex = -1;
            for (int i = 0; i < performance.gestureShapes.size(); ++i)
                if (performance.gestureShapes.getReference (i).gestureId == gestureId)
                {
                    gestureIndex = i;
                    break;
                }
            if (gestureIndex < 0)
            {
                emitError ("Unknown gesture shape.");
                return;
            }

            if (cmd == "removeGestureShape")
            {
                if (performance.gestureShapes.getReference (gestureIndex).source == "factory")
                {
                    emitError ("Factory gestures cannot be removed.");
                    return;
                }
                performance.gestureShapes.remove (gestureIndex);
            }
            else
            {
                auto* pattern = performance.findPattern (
                    payload.getProperty ("patternId", {}).toString());
                if (pattern == nullptr)
                {
                    emitError ("Unknown pattern.");
                    return;
                }
                // A gesture goes on ONE named lane, unlike a groove, which is the timing of a
                // whole pattern. A filter sweep is a movement of one thing.
                if (! perf::applyGestureShape (*pattern,
                                               performance.gestureShapes.getReference (gestureIndex),
                                               payload.getProperty ("laneId", {}).toString(),
                                               juce::jlimit (0.0f, 1.0f,
                                                   (float) (double) payload.getProperty ("amount", 1.0))))
                {
                    emitError ("A gesture goes on a parameter or CC lane — pick one of those.");
                    return;
                }
                recompilePerformance();
            }
        }

        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addPattern")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        const auto name = payload.getProperty ("name", {}).toString().trim();
        auto pattern = perf::Pattern::create (name.isNotEmpty()
                                                ? name
                                                : "Pattern " + juce::String (performance.patterns.size() + 1));

        // A pattern with no lane cannot be edited into anything, so it arrives with one
        // aimed at the focused part — the shortest path from "new pattern" to a sound.
        perf::Lane lane;
        lane.laneId = juce::Uuid().toDashedString();
        lane.name = "Notes";
        lane.targetPartId = performance.focusedPartId;
        lane.resizeSteps();
        pattern.lanes.add (std::move (lane));

        performance.patterns.add (std::move (pattern));
        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "createPatternVariations")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        auto* selected = performance.findPattern (payload.getProperty ("patternId", {}).toString());
        if (selected == nullptr)
        {
            emitError ("Unknown pattern.");
            return;
        }

        // The command may be invoked while B, C or D is selected. Always regenerate from A
        // when that source still exists; a removed A promotes the selected pattern instead
        // of leaving the variation group permanently unusable.
        auto* source = selected;
        if (selected->variationSourcePatternId.isNotEmpty()
            && selected->variationSourcePatternId != selected->patternId)
            if (auto* authored = performance.findPattern (selected->variationSourcePatternId))
                source = authored;

        const auto amount = juce::jlimit (0.0f, 1.0f,
                                          (float) (double) payload.getProperty ("amount", 0.55));
        const auto sourceId = source->patternId;
        const auto groupId = source->variationGroupId.isNotEmpty()
                               ? source->variationGroupId : juce::Uuid().toDashedString();
        source->variationGroupId = groupId;
        source->variationLabel = "A";
        source->variationSourcePatternId = sourceId;
        source->variationAmount = amount;
        const auto authored = *source;
        juce::String defaultFillPatternId;

        for (const auto label : { 'B', 'C', 'D' })
        {
            const auto labelText = juce::String::charToString ((juce::juce_wchar) label);
            int existingIndex = -1;
            for (int i = 0; i < performance.patterns.size(); ++i)
            {
                const auto& candidate = performance.patterns.getReference (i);
                if (candidate.variationGroupId == groupId && candidate.variationLabel == labelText)
                {
                    existingIndex = i;
                    break;
                }
            }

            auto variation = perf::makePatternVariation (authored, label, amount);
            variation.variationGroupId = groupId;
            variation.variationSourcePatternId = sourceId;
            if (existingIndex >= 0)
            {
                // A clip names the pattern id, not its lane ids. Keeping this id makes
                // regeneration safe for live sets which already launch this variation.
                variation.patternId = performance.patterns.getReference (existingIndex).patternId;
                if (label == 'D')
                    defaultFillPatternId = variation.patternId;
                performance.patterns.getReference (existingIndex) = std::move (variation);
            }
            else
            {
                if (label == 'D')
                    defaultFillPatternId = variation.patternId;
                performance.patterns.add (std::move (variation));
            }
        }

        for (auto& clip : performance.clips)
            if (clip.patternId == sourceId && clip.fillPatternId.isEmpty())
                clip.fillPatternId = defaultFillPatternId;

        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "removePattern" || cmd == "renamePattern" || cmd == "setPatternOptions")
    {
        auto& performance = const_cast<Performance&> (rack.getPerformance());
        const auto patternId = payload.getProperty ("patternId", {}).toString();
        auto* pattern = performance.findPattern (patternId);
        if (pattern == nullptr)
        {
            emitError ("Unknown pattern.");
            return;
        }

        if (cmd == "removePattern")
        {
            if (midiLoopRecording && midiLoopTargetClipId.isNotEmpty())
                if (const auto* recordingClip = performance.findClip (midiLoopTargetClipId))
                    if (recordingClip->patternId == patternId)
                    {
                        emitError ("Finish or cancel the overdub before removing its pattern.");
                        return;
                    }

            // Clips that named it go with it: a clip pointing at nothing is a launch button
            // that does nothing, which is worse than an absent button.
            for (int i = 0; i < performance.clips.size(); ++i)
                if (performance.clips.getReference (i).fillPatternId == patternId)
                {
                    rack.getEngine().setClipFill (i, -1, perf::Quantize::immediate);
                    performance.clips.getReference (i).fillPatternId.clear();
                    fillPedalStates[performance.clips.getReference (i).clipId] = false;
                }
            for (int i = performance.clips.size(); --i >= 0;)
                if (performance.clips.getReference (i).patternId == patternId)
                    performance.clips.remove (i);

            for (int i = 0; i < performance.patterns.size(); ++i)
                if (performance.patterns.getReference (i).patternId == patternId)
                {
                    performance.patterns.remove (i);
                    break;
                }
        }
        else if (cmd == "renamePattern")
        {
            pattern->name = payload.getProperty ("name", {}).toString().trim();
        }
        else
        {
            const auto* fields = payload.getDynamicObject();
            if (fields != nullptr)
            {
                if (fields->hasProperty ("swing"))
                    pattern->swing = juce::jlimit (0.0f, 0.75f, (float) (double) payload["swing"]);
                if (fields->hasProperty ("seed"))
                    pattern->seed = (juce::uint32) juce::jmax (1, (int) payload["seed"]);
            }
        }

        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addLane" || cmd == "removeLane" || cmd == "setLaneOptions"
        || cmd == "euclidFill" || cmd == "clearLane")
    {
        auto& performance = const_cast<Performance&> (rack.getPerformance());
        auto* pattern = performance.findPattern (payload.getProperty ("patternId", {}).toString());
        if (pattern == nullptr)
        {
            emitError ("Unknown pattern.");
            return;
        }

        if (cmd == "addLane")
        {
            perf::Lane lane;
            lane.laneId = juce::Uuid().toDashedString();
            lane.type = perf::laneTypeFromName (payload.getProperty ("type", "note").toString());
            lane.name = payload.getProperty ("name", {}).toString().trim();
            if (lane.name.isEmpty())
                lane.name = juce::String (perf::laneTypeName (lane.type)).substring (0, 1).toUpperCase()
                              + juce::String (perf::laneTypeName (lane.type)).substring (1);
            lane.targetPartId = payload.getProperty ("targetPartId", performance.focusedPartId).toString();
            lane.resizeSteps();
            pattern->lanes.add (std::move (lane));
        }
        else
        {
            const auto laneId = payload.getProperty ("laneId", {}).toString();
            auto* lane = pattern->findLane (laneId);
            if (lane == nullptr)
            {
                emitError ("Unknown lane.");
                return;
            }

            if (cmd == "removeLane")
            {
                // Lock lanes have no independent meaning; removing their visible source
                // removes them in the same document transaction.
                for (int i = pattern->lanes.size(); --i >= 0;)
                    if (pattern->lanes.getReference (i).laneId == laneId
                        || pattern->lanes.getReference (i).lockSourceLaneId == laneId)
                        pattern->lanes.remove (i);
            }
            else if (cmd == "clearLane")
            {
                for (auto& step : lane->steps)
                    step = perf::PatternStep();
                lane->euclidPulses = 0;
                for (int i = pattern->lanes.size(); --i >= 0;)
                    if (pattern->lanes.getReference (i).lockSourceLaneId == laneId)
                        pattern->lanes.remove (i);
            }
            else if (cmd == "euclidFill")
            {
                // A generated fill writes real steps: the user edits them afterwards and
                // nothing downstream has to know a lane was ever generated.
                lane->euclidPulses = juce::jlimit (0, lane->stepCount,
                                                   (int) payload.getProperty ("pulses", 0));
                lane->euclidRotation = (int) payload.getProperty ("rotation", 0);
                const auto hits = perf::euclideanPattern (lane->stepCount, lane->euclidPulses,
                                                          lane->euclidRotation);
                for (int i = 0; i < lane->steps.size() && i < hits.size(); ++i)
                {
                    auto& step = lane->steps.getReference (i);
                    step.active = hits[i];
                    if (step.active && lane->type == perf::LaneType::note && step.note == 0)
                        step.note = 60;
                }
            }
            else
            {
                const auto* fields = payload.getDynamicObject();
                if (fields != nullptr)
                {
                    if (fields->hasProperty ("name"))         lane->name = payload["name"].toString();
                    if (fields->hasProperty ("targetPartId")) lane->targetPartId = payload["targetPartId"].toString();
                    if (fields->hasProperty ("channel"))      lane->channel = juce::jlimit (1, 16, (int) payload["channel"]);
                    if (fields->hasProperty ("ccNumber"))     lane->ccNumber = juce::jlimit (0, 127, (int) payload["ccNumber"]);
                    if (fields->hasProperty ("drumNote"))     lane->drumNote = juce::jlimit (0, 127, (int) payload["drumNote"]);
                    if (fields->hasProperty ("stepsPerBeat")) lane->stepsPerBeat = juce::jlimit (1, 16, (int) payload["stepsPerBeat"]);
                    if (fields->hasProperty ("muted"))        lane->muted = (bool) payload["muted"];
                    if (fields->hasProperty ("glide"))        lane->glide = (bool) payload["glide"];
                    if (fields->hasProperty ("stepCount"))
                    {
                        lane->stepCount = juce::jlimit (1, 128, (int) payload["stepCount"]);
                        lane->resizeSteps();
                    }

                    // An automation lane's address is captured with the class it was authored
                    // against, exactly like a page slot or a macro target.
                    if (fields->hasProperty ("targetId") || fields->hasProperty ("parameterId"))
                    {
                        const auto targetId = fields->hasProperty ("targetId")
                                                ? payload["targetId"].toString() : lane->targetId;
                        const auto parameterId = fields->hasProperty ("parameterId")
                                                   ? payload["parameterId"].toString() : lane->parameterId;
                        if (! targetParameterExists (targetId, parameterId))
                        {
                            emitError ("Unknown parameter " + parameterId + " on that target.");
                            return;
                        }
                        lane->targetId = targetId;
                        lane->parameterId = parameterId;
                        lane->targetCeId = targetClassCeId (targetId);
                    }

                    // Linked lock lanes are an implementation detail of this visible grid.
                    // Resizing or muting the source keeps every lock on the same step and
                    // prevents a hidden lane from continuing after its notes were muted.
                    for (auto& lockLane : pattern->lanes)
                        if (lockLane.lockSourceLaneId == laneId)
                        {
                            lockLane.stepCount = lane->stepCount;
                            lockLane.stepsPerBeat = lane->stepsPerBeat;
                            lockLane.muted = lane->muted;
                            lockLane.resizeSteps();
                            for (int stepIndex = 0; stepIndex < lockLane.steps.size(); ++stepIndex)
                                if (lockLane.steps.getReference (stepIndex).active)
                                {
                                    const auto& sourceStep = lane->steps.getReference (stepIndex);
                                    auto& lockStep = lockLane.steps.getReference (stepIndex);
                                    lockStep.microtiming = sourceStep.microtiming;
                                    lockStep.probability = sourceStep.probability;
                                    lockStep.conditionEvery = sourceStep.conditionEvery;
                                    lockStep.conditionOffset = sourceStep.conditionOffset;
                                }
                        }

                    // A shrink may have discarded the only locked step in a linked lane.
                    // Do not keep empty implementation lanes in the saved Performance.
                    for (int laneIndex = pattern->lanes.size(); --laneIndex >= 0;)
                    {
                        const auto& lockLane = pattern->lanes.getReference (laneIndex);
                        if (lockLane.lockSourceLaneId != laneId)
                            continue;
                        const auto hasLocks = std::any_of (lockLane.steps.begin(), lockLane.steps.end(),
                                                           [] (const auto& step) { return step.active; });
                        if (! hasLocks)
                            pattern->lanes.remove (laneIndex);
                    }
                }
            }
        }

        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setStep" || cmd == "toggleStep")
    {
        auto& performance = const_cast<Performance&> (rack.getPerformance());
        auto* pattern = performance.findPattern (payload.getProperty ("patternId", {}).toString());
        auto* lane = pattern != nullptr
                       ? pattern->findLane (payload.getProperty ("laneId", {}).toString())
                       : nullptr;
        auto* step = lane != nullptr ? lane->findStep ((int) payload.getProperty ("index", -1))
                                     : nullptr;
        if (step == nullptr)
        {
            emitError ("Unknown step.");
            return;
        }

        if (cmd == "toggleStep")
        {
            step->active = ! step->active;
            if (step->active && lane->type == perf::LaneType::note && step->note == 0)
                step->note = 60;
        }
        else if (const auto* fields = payload.getDynamicObject())
        {
            if (fields->hasProperty ("active"))      step->active = (bool) payload["active"];
            if (fields->hasProperty ("note"))        step->note = juce::jlimit (0, 127, (int) payload["note"]);
            if (fields->hasProperty ("velocity"))    step->velocity = juce::jlimit (1, 127, (int) payload["velocity"]);
            if (fields->hasProperty ("value"))       step->value = juce::jlimit (0.0f, 1.0f, (float) (double) payload["value"]);
            if (fields->hasProperty ("gate"))        step->gate = juce::jlimit (0.05f, 4.0f, (float) (double) payload["gate"]);
            if (fields->hasProperty ("microtiming")) step->microtiming = juce::jlimit (-0.5f, 0.5f, (float) (double) payload["microtiming"]);
            if (fields->hasProperty ("probability")) step->probability = juce::jlimit (0, 100, (int) payload["probability"]);
            if (fields->hasProperty ("ratchets"))    step->ratchets = juce::jlimit (1, 8, (int) payload["ratchets"]);
            if (fields->hasProperty ("tie"))         step->tie = (bool) payload["tie"];
            if (fields->hasProperty ("every"))       step->conditionEvery = juce::jlimit (1, 16, (int) payload["every"]);
            if (fields->hasProperty ("offset"))      step->conditionOffset = juce::jlimit (0, 15, (int) payload["offset"]);
            if (fields->hasProperty ("chord"))
            {
                step->chordNotes.clear();
                if (const auto* notes = payload["chord"].getArray())
                    for (const auto& note : *notes)
                        step->chordNotes.add (juce::jlimit (0, 127, (int) note));
            }
        }

        // Probability, conditions and timing belong to the trig. A lock on that trig must
        // make the same decision at the same instant, not fire when its note did not.
        for (auto& lockLane : pattern->lanes)
            if (lockLane.lockSourceLaneId == lane->laneId)
                if (auto* lockStep = lockLane.findStep ((int) payload.getProperty ("index", -1));
                    lockStep != nullptr && lockStep->active)
                {
                    lockStep->microtiming = step->microtiming;
                    lockStep->probability = step->probability;
                    lockStep->conditionEvery = step->conditionEvery;
                    lockStep->conditionOffset = step->conditionOffset;
                }

        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setStepParameterLock" || cmd == "setStepCcLock"
        || cmd == "removeStepLock" || cmd == "clearStepLocks")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        auto* pattern = performance.findPattern (payload.getProperty ("patternId", {}).toString());
        auto* sourceLane = pattern != nullptr
                             ? pattern->findLane (payload.getProperty ("laneId", {}).toString())
                             : nullptr;
        const auto stepIndex = (int) payload.getProperty ("index", -1);
        auto* sourceStep = sourceLane != nullptr ? sourceLane->findStep (stepIndex) : nullptr;
        if (pattern == nullptr || sourceLane == nullptr || ! sourceLane->lockSourceLaneId.isEmpty())
        {
            emitError ("Unknown parameter-lock source lane.");
            return;
        }
        const auto sourceLaneId = sourceLane->laneId;
        const auto sourceTargetPartId = sourceLane->targetPartId;
        const auto sourceChannel = sourceLane->channel;
        const auto sourceStepCount = sourceLane->stepCount;
        const auto sourceStepsPerBeat = sourceLane->stepsPerBeat;
        const auto sourceMuted = sourceLane->muted;
        const auto sourceMicrotiming = sourceStep != nullptr ? sourceStep->microtiming : 0.0f;
        const auto sourceProbability = sourceStep != nullptr ? sourceStep->probability : 100;
        const auto sourceEvery = sourceStep != nullptr ? sourceStep->conditionEvery : 1;
        const auto sourceOffset = sourceStep != nullptr ? sourceStep->conditionOffset : 0;

        const auto removeEmptyLockLane = [pattern] (int laneIndex)
        {
            const auto& candidate = pattern->lanes.getReference (laneIndex);
            const auto hasLocks = std::any_of (candidate.steps.begin(), candidate.steps.end(),
                                               [] (const auto& step) { return step.active; });
            if (! hasLocks)
                pattern->lanes.remove (laneIndex);
        };

        if (cmd == "clearStepLocks")
        {
            const auto* fields = payload.getDynamicObject();
            const auto oneStep = fields != nullptr && fields->hasProperty ("index");
            if (oneStep && sourceStep == nullptr)
            {
                emitError ("Unknown step.");
                return;
            }

            for (int laneIndex = pattern->lanes.size(); --laneIndex >= 0;)
            {
                auto& lockLane = pattern->lanes.getReference (laneIndex);
                if (lockLane.lockSourceLaneId != sourceLaneId)
                    continue;
                if (! oneStep)
                    pattern->lanes.remove (laneIndex);
                else
                {
                    lockLane.steps.getReference (stepIndex) = {};
                    removeEmptyLockLane (laneIndex);
                }
            }
        }
        else if (cmd == "removeStepLock")
        {
            if (sourceStep == nullptr)
            {
                emitError ("Unknown step.");
                return;
            }
            const auto lockLaneId = payload.getProperty ("lockLaneId", {}).toString();
            bool removed = false;
            for (int laneIndex = pattern->lanes.size(); --laneIndex >= 0;)
            {
                auto& lockLane = pattern->lanes.getReference (laneIndex);
                if (lockLane.laneId != lockLaneId
                    || lockLane.lockSourceLaneId != sourceLaneId)
                    continue;
                lockLane.steps.getReference (stepIndex) = {};
                removeEmptyLockLane (laneIndex);
                removed = true;
                break;
            }
            if (! removed)
            {
                emitError ("Unknown parameter lock on that step.");
                return;
            }
        }
        else
        {
            if (sourceStep == nullptr)
            {
                emitError ("Unknown step.");
                return;
            }

            perf::Lane* lockLane = nullptr;
            if (cmd == "setStepParameterLock")
            {
                const auto targetId = payload.getProperty ("targetId", {}).toString();
                const auto parameterId = payload.getProperty ("parameterId", {}).toString();
                if (! targetParameterExists (targetId, parameterId))
                {
                    emitError ("Unknown parameter " + parameterId + " on that target.");
                    return;
                }

                for (auto& candidate : pattern->lanes)
                    if (candidate.lockSourceLaneId == sourceLaneId
                        && candidate.type == perf::LaneType::parameter
                        && candidate.targetId == targetId && candidate.parameterId == parameterId)
                    {
                        lockLane = &candidate;
                        break;
                    }

                if (lockLane == nullptr)
                {
                    perf::Lane added;
                    added.laneId = juce::Uuid().toDashedString();
                    added.type = perf::LaneType::parameter;
                    added.name = "Lock " + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94 ")) + (isVirtualParameterId (parameterId)
                                                  ? virtualParameterName (targetId, parameterId)
                                                  : parameterId);
                    if (const auto found = partParameters.find (targetId);
                        ! isVirtualParameterId (parameterId) && found != partParameters.end())
                        if (const auto* descriptor = found->second.inventory.find (parameterId))
                            added.name = "Lock " + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94 ")) + descriptor->name;
                    added.targetId = targetId;
                    added.parameterId = parameterId;
                    added.targetCeId = targetClassCeId (targetId);
                    added.lockSourceLaneId = sourceLaneId;
                    added.stepCount = sourceStepCount;
                    added.stepsPerBeat = sourceStepsPerBeat;
                    added.muted = sourceMuted;
                    added.glide = false;
                    added.resizeSteps();
                    pattern->lanes.add (std::move (added));
                    lockLane = &pattern->lanes.getReference (pattern->lanes.size() - 1);
                }
            }
            else
            {
                const auto targetPartId = payload.getProperty ("targetPartId",
                                                                sourceTargetPartId).toString();
                if (performance.findPart (targetPartId) == nullptr)
                {
                    emitError ("Unknown hardware or rack part for that MIDI lock.");
                    return;
                }
                const auto channel = juce::jlimit (1, 16,
                    (int) payload.getProperty ("channel", sourceChannel));
                const auto ccNumber = juce::jlimit (0, 127,
                    (int) payload.getProperty ("ccNumber", 74));

                for (auto& candidate : pattern->lanes)
                    if (candidate.lockSourceLaneId == sourceLaneId
                        && candidate.type == perf::LaneType::cc
                        && candidate.targetPartId == targetPartId
                        && candidate.channel == channel && candidate.ccNumber == ccNumber)
                    {
                        lockLane = &candidate;
                        break;
                    }

                if (lockLane == nullptr)
                {
                    perf::Lane added;
                    added.laneId = juce::Uuid().toDashedString();
                    added.type = perf::LaneType::cc;
                    added.name = "Lock — CC" + juce::String (ccNumber);
                    added.targetPartId = targetPartId;
                    added.channel = channel;
                    added.ccNumber = ccNumber;
                    added.lockSourceLaneId = sourceLaneId;
                    added.stepCount = sourceStepCount;
                    added.stepsPerBeat = sourceStepsPerBeat;
                    added.muted = sourceMuted;
                    added.glide = false;
                    added.resizeSteps();
                    pattern->lanes.add (std::move (added));
                    lockLane = &pattern->lanes.getReference (pattern->lanes.size() - 1);
                }
            }

            auto& lockStep = lockLane->steps.getReference (stepIndex);
            lockStep.active = true;
            lockStep.value = juce::jlimit (0.0f, 1.0f,
                (float) (double) payload.getProperty ("value", 0.0));
            lockStep.microtiming = sourceMicrotiming;
            lockStep.probability = sourceProbability;
            lockStep.conditionEvery = sourceEvery;
            lockStep.conditionOffset = sourceOffset;
        }

        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    // -- Stage 6: clips ----------------------------------------------------------------------

    if (cmd == "addClip")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        const auto patternId = payload.getProperty ("patternId", {}).toString();
        const auto* pattern = performance.findPattern (patternId);
        if (pattern == nullptr)
        {
            emitError ("Unknown pattern.");
            return;
        }

        perf::Clip clip;
        clip.clipId = juce::Uuid().toDashedString();
        clip.patternId = patternId;
        clip.name = payload.getProperty ("name", {}).toString().trim();
        if (clip.name.isEmpty())
            clip.name = pattern->name;
        clip.launchQuantize = performance.transport.defaultQuantize;

        // A clip made from an A/B/C/D family is immediately fill-capable. D is the natural
        // ending gesture; the clip editor can point it at B or C instead.
        if (pattern->variationGroupId.isNotEmpty())
            for (const auto& candidate : performance.patterns)
                if (candidate.variationGroupId == pattern->variationGroupId
                    && candidate.variationLabel == "D" && candidate.patternId != patternId)
                {
                    clip.fillPatternId = candidate.patternId;
                    break;
                }
        performance.clips.add (std::move (clip));

        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "removeClip" || cmd == "setClipOptions")
    {
        auto& performance = const_cast<Performance&> (rack.getPerformance());
        const auto clipId = payload.getProperty ("clipId", {}).toString();
        auto* clip = performance.findClip (clipId);
        if (clip == nullptr)
        {
            emitError ("Unknown clip.");
            return;
        }

        if (cmd == "removeClip")
        {
            if (gestureRecording && gestureTargetClipId == clipId)
            {
                emitError ("Finish or cancel the gesture take before removing its clip.");
                return;
            }
            if (clip->looperLayer)
            {
                removeMidiLoop (clipId);
                return;
            }

            const auto removePrivatePattern = clip->gestureClip || clip->frozenMidi;
            const auto privatePatternId = clip->patternId;
            const auto index = performance.indexOfClip (clipId);
            if (index >= 0)
                rack.getEngine().stopClip (index, perf::Quantize::immediate);

            for (auto& scene : performance.scenes)
                scene.clipIds.removeString (clipId);
            fillPedalStates.erase (clipId);
            performance.clips.remove (index);
            for (auto& remaining : performance.clips)
                if (remaining.followClipId == clipId)
                {
                    remaining.followClipId.clear();
                    if (remaining.followAction == "clip")
                    {
                        remaining.followAction = "none";
                        remaining.followAfterLoops = 0;
                    }
                }

            if (removePrivatePattern)
            {
                bool stillUsed = false;
                for (const auto& remaining : performance.clips)
                    stillUsed = stillUsed || remaining.patternId == privatePatternId;
                if (! stillUsed)
                    for (int patternIndex = performance.patterns.size(); --patternIndex >= 0;)
                        if (performance.patterns.getReference (patternIndex).patternId == privatePatternId)
                        {
                            performance.patterns.remove (patternIndex);
                            break;
                        }
            }
        }
        else if (const auto* fields = payload.getDynamicObject())
        {
            if (fields->hasProperty ("name"))   clip->name = payload["name"].toString().trim();
            if (fields->hasProperty ("loop"))   clip->loop = (bool) payload["loop"];
            if (fields->hasProperty ("launchQuantize"))
                clip->launchQuantize = perf::quantizeFromName (payload["launchQuantize"].toString());
            if (fields->hasProperty ("followClipId"))
            {
                const auto target = payload["followClipId"].toString();
                if (target.isNotEmpty()
                    && (target == clipId || performance.findClip (target) == nullptr))
                {
                    emitError ("Choose a different existing clip as the follow target.");
                    return;
                }
                clip->followClipId = target;
                if (! fields->hasProperty ("followAction"))
                    clip->followAction = target.isNotEmpty() ? "clip" : "none";
            }
            if (fields->hasProperty ("followAfterLoops"))
                clip->followAfterLoops = juce::jlimit (0, 64, (int) payload["followAfterLoops"]);
            if (fields->hasProperty ("followAction"))
            {
                const auto action = payload["followAction"].toString();
                if (! juce::StringArray { "none", "clip", "next", "random", "stop" }
                       .contains (action))
                {
                    emitError ("Unknown follow action.");
                    return;
                }
                clip->followAction = action;
            }
            if (fields->hasProperty ("fillPatternId"))
            {
                const auto fillPatternId = payload["fillPatternId"].toString();
                if (fillPatternId.isNotEmpty()
                    && (fillPatternId == clip->patternId
                        || performance.findPattern (fillPatternId) == nullptr))
                {
                    emitError ("Choose a different existing pattern for the fill.");
                    return;
                }
                clip->fillPatternId = fillPatternId;
            }
            if (fields->hasProperty ("fillQuantize"))
                clip->fillQuantize = perf::quantizeFromName (payload["fillQuantize"].toString());
            if (fields->hasProperty ("fillCc"))
                clip->fillCc = juce::jlimit (-1, 127, (int) payload["fillCc"]);
            if (fields->hasProperty ("fillChannel"))
                clip->fillChannel = juce::jlimit (0, 16, (int) payload["fillChannel"]);
        }

        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "launchClip" || cmd == "stopClip")
    {
        const auto clipId = payload.getProperty ("clipId", {}).toString();
        const auto index = rack.getPerformance().indexOfClip (clipId);
        const auto* clip = rack.getPerformance().findClip (clipId);
        if (index < 0 || clip == nullptr)
        {
            emitError ("Unknown clip.");
            return;
        }

        // A clip's own quantization governs BOTH its start and its stop. Mixing a clip-level
        // launch setting with a performance-level stop setting is the kind of surprise that
        // only shows up on stage: a clip set to launch immediately would stop at the bar.
        if (cmd == "launchClip")
            rack.getEngine().launchClip (index);
        else
            rack.getEngine().stopClip (index, clip->launchQuantize);

        emitState();
        return;
    }

    if (cmd == "setPerformanceFill")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        setClipFillState (payload.getProperty ("clipId", {}).toString(),
                          (bool) payload.getProperty ("active", false));
        emitState();
        return;
    }

    if (cmd == "stopAllClips")
    {
        stopArrangementPlayback (false);
        rack.getEngine().stopAllClips (rack.getPerformance().transport.defaultQuantize);
        emitState();
        return;
    }

    if (cmd == "captureRecentMidi")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        createRetrospectiveClip ((double) payload.getProperty ("seconds", 30.0));
        return;
    }

    if (cmd == "freezeMidiClip")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;
        freezeMidiClip (payload.getProperty ("clipId", {}).toString(),
                        (int) payload.getProperty ("cycles", 1));
        return;
    }

    if (cmd == "startMidiLoop" || cmd == "finishMidiLoop" || cmd == "cancelMidiLoop"
        || cmd == "removeMidiLoop")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        if (cmd == "startMidiLoop")
            startMidiLoop (payload.getProperty ("clipId", {}).toString());
        else if (cmd == "finishMidiLoop")
            finishMidiLoop();
        else if (cmd == "cancelMidiLoop")
            cancelMidiLoop();
        else
            removeMidiLoop (payload.getProperty ("clipId", {}).toString());
        return;
    }

    if (cmd == "startGestureRecording" || cmd == "finishGestureRecording"
        || cmd == "cancelGestureRecording" || cmd == "clearGestureLanes")
    {
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        if (cmd == "startGestureRecording")
            startGestureRecording (payload.getProperty ("clipId", {}).toString(),
                                   payload.getProperty ("mode", "overdub").toString() == "replace");
        else if (cmd == "finishGestureRecording")
            finishGestureRecording();
        else if (cmd == "cancelGestureRecording")
            cancelGestureRecording();
        else
            clearGestureLanes (payload.getProperty ("clipId", {}).toString());
        return;
    }

    if (cmd == "armCapture" || cmd == "disarmCapture")
    {
        if (cmd == "disarmCapture")
        {
            rack.getEngine().armCapture (-1, -1);
            captureClipId = captureLaneId = {};
            emitState();
            return;
        }

        const auto clipId = payload.getProperty ("clipId", {}).toString();
        const auto laneId = payload.getProperty ("laneId", {}).toString();
        const auto clipIndex = rack.getPerformance().indexOfClip (clipId);
        const auto* clip = rack.getPerformance().findClip (clipId);
        const auto* pattern = clip != nullptr ? rack.getPerformance().findPattern (clip->patternId)
                                              : nullptr;
        int laneIndex = -1;
        if (pattern != nullptr)
            for (int i = 0; i < pattern->lanes.size(); ++i)
                if (pattern->lanes.getReference (i).laneId == laneId)
                    laneIndex = i;

        if (clipIndex < 0 || laneIndex < 0)
        {
            emitError ("Unknown clip or lane.");
            return;
        }

        rack.getEngine().armCapture (clipIndex, laneIndex);
        captureClipId = clipId;
        captureLaneId = laneId;
        emitState();
        return;
    }

    // -- Stage 6: scenes ---------------------------------------------------------------------

    if (cmd == "createSceneVariations")
    {
        if (! requireFeature (licensing::Feature::scenesAndSetlists))
            return;
        if (! requireFeature (licensing::Feature::patternEngine))
            return;

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        const auto sceneId = payload.getProperty ("sceneId", {}).toString();
        perf::Scene* source = nullptr;
        for (auto& candidate : performance.scenes)
            if (candidate.sceneId == sceneId)
            {
                source = &candidate;
                break;
            }

        if (source == nullptr)
        {
            emitError ("Unknown scene.");
            return;
        }

        const auto amount = juce::jlimit (0.0f, 1.0f, (float) (double) payload.getProperty ("amount", 0.55));
        const auto groupId = source->variationGroupId.isNotEmpty() ? source->variationGroupId
                                                                   : source->sceneId;
        source->variationGroupId = groupId;
        source->variationLabel = "A";
        source->variationSourceSceneId = groupId;
        source->variationAmount = amount;
        const auto authored = *source;

        // Whether a plug-in parameter has a midpoint at all, answered from the inventory the
        // service already holds for each loaded target. Everything it cannot classify — an
        // effect that is not loaded, an address that is not a plug-in parameter — is held, and
        // holding is always safe: a parameter left where it was is never wrong.
        const perf::SceneParameterIsContinuous isContinuous =
            [this] (const juce::String& targetId, const juce::String& parameterId)
            {
                const auto found = partParameters.find (targetId);
                if (found == partParameters.end())
                    return false;
                const auto* descriptor = found->second.inventory.find (parameterId);
                return descriptor != nullptr && ! descriptor->discrete && ! descriptor->boolean;
            };

        juce::StringArray made;
        for (const auto label : { 'B', 'C', 'D' })
        {
            const auto labelText = juce::String::charToString ((juce::juce_wchar) label);

            // Regenerating replaces the scene that already carries this label rather than
            // adding a second B — the same rule createPatternVariations follows, and for the
            // same reason: a set that already launches B must keep launching the same thing.
            int existingIndex = -1;
            for (int i = 0; i < performance.scenes.size(); ++i)
                if (performance.scenes.getReference (i).variationGroupId == groupId
                    && performance.scenes.getReference (i).variationLabel == labelText)
                {
                    existingIndex = i;
                    break;
                }

            perf::Scene variation;
            perf::makeSceneVariation (authored, label, amount,
                                      performance.patterns, performance.clips, variation,
                                      isContinuous);
            variation.variationGroupId = groupId;
            variation.variationSourceSceneId = groupId;

            if (existingIndex >= 0)
            {
                // Keep the id so anything naming this scene — a setlist item, the arranger —
                // still names it after a regeneration.
                const auto keptId = performance.scenes.getReference (existingIndex).sceneId;
                variation.sceneId = keptId;
                performance.scenes.getReference (existingIndex) = std::move (variation);
            }
            else
            {
                made.add (variation.sceneId);
                performance.scenes.add (std::move (variation));
            }
        }

        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addScene")
    {
        if (! requireFeature (licensing::Feature::scenesAndSetlists))
            return;

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        perf::Scene scene;
        scene.sceneId = juce::Uuid().toDashedString();
        scene.name = payload.getProperty ("name", {}).toString().trim();
        if (scene.name.isEmpty())
            scene.name = "Scene " + juce::String (performance.scenes.size() + 1);
        scene.launchQuantize = performance.transport.defaultQuantize;
        // A new scene captures the rig as it stands: the fastest honest way to make one.
        captureSceneFromRack (scene);
        performance.scenes.add (std::move (scene));
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "removeScene" || cmd == "renameScene" || cmd == "captureScene"
        || cmd == "setSceneOptions" || cmd == "setSceneClip")
    {
        auto& performance = const_cast<Performance&> (rack.getPerformance());
        const auto sceneId = payload.getProperty ("sceneId", {}).toString();
        auto* scene = performance.findScene (sceneId);
        if (scene == nullptr)
        {
            emitError ("Unknown scene.");
            return;
        }

        if (cmd == "removeScene")
        {
            bool sceneIsArranged = false;
            for (const auto& item : playingArrangement().items)
                sceneIsArranged = sceneIsArranged || item.sceneId == sceneId;
            if (sceneIsArranged && arrangementPlaying)
                stopArrangementPlayback (true);

            if (sceneMorph.active && sceneMorph.sceneId == sceneId)
                sceneMorph = {};

            for (int i = performance.setlist.items.size(); --i >= 0;)
                if (performance.setlist.items.getReference (i).sceneId == sceneId)
                    performance.setlist.items.remove (i);

            const auto dropScene = [&sceneId] (perf::Arrangement& arrangement)
            {
                for (int i = arrangement.items.size(); --i >= 0;)
                    if (arrangement.items.getReference (i).sceneId == sceneId)
                        arrangement.items.remove (i);
            };
            dropScene (performance.arrangement);
            for (auto& song : performance.setlist.items)
                dropScene (song.sections);

            for (int i = 0; i < performance.scenes.size(); ++i)
                if (performance.scenes.getReference (i).sceneId == sceneId)
                {
                    performance.scenes.remove (i);
                    break;
                }
        }
        else if (cmd == "renameScene")
        {
            scene->name = payload.getProperty ("name", {}).toString().trim();
        }
        else if (cmd == "captureScene")
        {
            captureSceneFromRack (*scene);
        }
        else if (cmd == "setSceneClip")
        {
            const auto clipId = payload.getProperty ("clipId", {}).toString();
            if ((bool) payload.getProperty ("included", true))
                scene->clipIds.addIfNotAlreadyThere (clipId);
            else
                scene->clipIds.removeString (clipId);
        }
        else if (const auto* fields = payload.getDynamicObject())
        {
            if (fields->hasProperty ("launchQuantize"))
                scene->launchQuantize = perf::quantizeFromName (payload["launchQuantize"].toString());
            if (fields->hasProperty ("stopOtherClips"))
                scene->stopOtherClips = (bool) payload["stopOtherClips"];
            if (fields->hasProperty ("tempo"))
                scene->tempo = juce::jlimit (0.0, 300.0, (double) payload["tempo"]);
            if (fields->hasProperty ("pageId"))
                scene->pageId = payload["pageId"].toString();
            if (fields->hasProperty ("morphBeats"))
                scene->morphBeats = juce::jlimit (0.0, 32.0,
                                                  (double) payload["morphBeats"]);
        }

        savePerformance();
        emitState();
        return;
    }

    if (cmd == "launchScene")
    {
        if (! launchScene (payload.getProperty ("sceneId", {}).toString()))
        {
            emitError ("Unknown scene.");
            return;
        }
        emitState();
        return;
    }

    // -- Stage 6: the setlist ----------------------------------------------------------------

    if (cmd == "addSetlistItem")
    {
        if (! requireFeature (licensing::Feature::scenesAndSetlists))
            return;

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        perf::SetlistItem item;
        item.itemId = juce::Uuid().toDashedString();
        item.sceneId = payload.getProperty ("sceneId", {}).toString();
        item.rackRecordId = payload.getProperty ("rackRecordId", {}).toString();
        item.pageId = payload.getProperty ("pageId", {}).toString();
        if (item.pageId.isEmpty())
            if (const auto* scene = performance.findScene (item.sceneId))
                item.pageId = scene->pageId;
        item.name = payload.getProperty ("name", {}).toString().trim();
        if (item.name.isEmpty())
        {
            const auto* scene = performance.findScene (item.sceneId);
            item.name = scene != nullptr ? scene->name
                                         : "Item " + juce::String (performance.setlist.items.size() + 1);
        }
        performance.setlist.items.add (std::move (item));
        savePerformance();
        refreshSetlistPreloads();
        emitState();
        return;
    }

    if (cmd == "setSetlistOptions")
    {
        if (! requireFeature (licensing::Feature::scenesAndSetlists))
            return;
        auto& setlist = const_cast<Performance&> (rack.getPerformance()).setlist;
        if (const auto* fields = payload.getDynamicObject();
            fields != nullptr && fields->hasProperty ("preloadAhead"))
            setlist.preloadAhead = juce::jlimit (0, 2, (int) payload["preloadAhead"]);
        savePerformance();
        refreshSetlistPreloads();
        emitState();
        return;
    }

    if (cmd == "removeSetlistItem" || cmd == "setSetlistItem" || cmd == "moveSetlistItem")
    {
        if (! requireFeature (licensing::Feature::scenesAndSetlists))
            return;
        auto& setlist = const_cast<Performance&> (rack.getPerformance()).setlist;
        const auto itemId = payload.getProperty ("itemId", {}).toString();
        int index = -1;
        for (int i = 0; i < setlist.items.size(); ++i)
            if (setlist.items.getReference (i).itemId == itemId)
                index = i;

        if (index < 0)
        {
            emitError ("Unknown setlist item.");
            return;
        }

        // The current song stays the current song when others move around it; removing it
        // leaves no song current, and its sections stop with it.
        const auto currentId = juce::isPositiveAndBelow (setlist.currentIndex, setlist.items.size())
                                 ? setlist.items.getReference (setlist.currentIndex).itemId : juce::String();
        const auto followCurrent = [&setlist, &currentId]
        {
            setlist.currentIndex = -1;
            for (int i = 0; i < setlist.items.size(); ++i)
                if (setlist.items.getReference (i).itemId == currentId) setlist.currentIndex = i;
        };
        if (cmd == "removeSetlistItem")
        {
            if (arrangementPlaying && setlist.items.getReference (index).itemId == currentId)
                stopArrangementPlayback (false);
            setlist.items.remove (index);
            followCurrent();
        }
        else if (cmd == "moveSetlistItem")
        {
            setlist.items.move (index, juce::jlimit (0, setlist.items.size() - 1,
                                                     (int) payload.getProperty ("index", index)));
            followCurrent();
        }
        else if (const auto* fields = payload.getDynamicObject())
        {
            auto& item = setlist.items.getReference (index);
            if (fields->hasProperty ("name"))    item.name = payload["name"].toString();
            if (fields->hasProperty ("notes"))   item.notes = payload["notes"].toString();
            if (fields->hasProperty ("sceneId")) item.sceneId = payload["sceneId"].toString();
            if (fields->hasProperty ("rackRecordId")) item.rackRecordId = payload["rackRecordId"].toString();
            if (fields->hasProperty ("pageId"))       item.pageId = payload["pageId"].toString();
            if (fields->hasProperty ("tempo"))   item.tempo = juce::jlimit (0.0, 300.0, (double) payload["tempo"]);
            if (fields->hasProperty ("plannedSeconds"))
                item.plannedSeconds = juce::jlimit (0, 3600, (int) payload["plannedSeconds"]);
        }

        savePerformance();
        refreshSetlistPreloads();
        emitState();
        return;
    }

    if (cmd == "resetSetlistClock")
    {
        // "Start counting from here": both clocks restart, the song stays where it is.
        if (rack.getPerformance().setlist.currentIndex >= 0)
            setlistStartedAtMs = setlistSongStartedAtMs = juce::Time::currentTimeMillis();
        emitState();
        return;
    }

    if (cmd == "setlistGo" || cmd == "setlistNext" || cmd == "setlistPrev")
    {
        if (! requireFeature (licensing::Feature::scenesAndSetlists))
            return;
        const auto& setlist = rack.getPerformance().setlist;
        const auto target = cmd == "setlistGo"  ? (int) payload.getProperty ("index", 0)
                          : cmd == "setlistNext" ? setlist.currentIndex + 1
                                                 : setlist.currentIndex - 1;
        if (! goToSetlistItem (target))
        {
            emitError ("That setlist item cannot be recalled; staying where we are.");
            emitState();
            return;
        }
        emitState();
        return;
    }

    // -- Song/Scene Arranger ---------------------------------------------------------------

    if (cmd == "addArrangementItem")
    {
        if (! requireFeature (licensing::Feature::scenesAndSetlists))
            return;
        // "songId" names the song whose sections these are; without it, the show-wide one.
        auto* target = arrangementFor (payload.getProperty ("songId", {}).toString());
        if (target == nullptr)
        {
            emitError ("Unknown song.");
            return;
        }
        if (arrangementPlaying && target == &playingArrangement())
        {
            emitError ("Stop the song's sections before editing them.");
            return;
        }

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        const auto sceneId = payload.getProperty ("sceneId", {}).toString();
        const auto* scene = performance.findScene (sceneId);
        if (scene == nullptr)
        {
            emitError ("Choose an existing scene for the arrangement.");
            return;
        }

        perf::ArrangementItem item;
        item.itemId = juce::Uuid().toDashedString();
        item.sceneId = sceneId;
        item.name = payload.getProperty ("name", {}).toString().trim();
        if (item.name.isEmpty())
            item.name = scene->name;
        item.bars = juce::jlimit (1, 128, (int) payload.getProperty ("bars", 4));
        target->items.add (std::move (item));
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "removeArrangementItem" || cmd == "setArrangementItem"
        || cmd == "moveArrangementItem")
    {
        auto* target = arrangementFor (payload.getProperty ("songId", {}).toString());
        if (target == nullptr)
        {
            emitError ("Unknown song.");
            return;
        }
        if (arrangementPlaying && target == &playingArrangement())
        {
            emitError ("Stop the song's sections before editing them.");
            return;
        }

        auto& performance = const_cast<Performance&> (rack.getPerformance());
        auto& arrangement = *target;
        const auto itemId = payload.getProperty ("itemId", {}).toString();
        int index = -1;
        for (int i = 0; i < arrangement.items.size(); ++i)
            if (arrangement.items.getReference (i).itemId == itemId)
                index = i;

        if (index < 0)
        {
            emitError ("Unknown arrangement item.");
            return;
        }

        if (cmd == "removeArrangementItem")
        {
            arrangement.items.remove (index);
        }
        else if (cmd == "moveArrangementItem")
        {
            arrangement.items.move (index, juce::jlimit (0, arrangement.items.size() - 1,
                                      (int) payload.getProperty ("index", index)));
        }
        else if (const auto* fields = payload.getDynamicObject())
        {
            auto& item = arrangement.items.getReference (index);
            if (fields->hasProperty ("name"))
                item.name = payload["name"].toString().trim();
            if (fields->hasProperty ("sceneId"))
            {
                const auto sceneId = payload["sceneId"].toString();
                if (performance.findScene (sceneId) == nullptr)
                {
                    emitError ("Choose an existing scene for the arrangement.");
                    return;
                }
                item.sceneId = sceneId;
            }
            if (fields->hasProperty ("bars"))
                item.bars = juce::jlimit (1, 128, (int) payload["bars"]);
        }

        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setArrangementOptions")
    {
        auto* target = arrangementFor (payload.getProperty ("songId", {}).toString());
        if (target == nullptr)
        {
            emitError ("Unknown song.");
            return;
        }
        auto& arrangement = *target;
        if (const auto* fields = payload.getDynamicObject();
            fields != nullptr && fields->hasProperty ("loop"))
            arrangement.loop = (bool) payload["loop"];
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "startArrangement")
    {
        if (! requireFeature (licensing::Feature::scenesAndSetlists))
            return;
        if (! startArrangementPlayback ((int) payload.getProperty ("index", 0)))
            emitError ("That arrangement item cannot be played.");
        emitState();
        return;
    }

    if (cmd == "stopArrangement")
    {
        stopArrangementPlayback (true);
        emitState();
        return;
    }

    // -- Stage 6: per-part arp and MIDI FX ---------------------------------------------------

    if (cmd == "setPartArp" || cmd == "setPartMidiFx")
    {
        // The part-level doors onto the chain: they write the first slot of their family,
        // minting one when the chain has none. Every existing caller — the control pages,
        // the surface, the panels — keeps addressing "this part's arp" and means it.
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }

        const auto* fields = payload.getDynamicObject();

        if (cmd == "setPartArp")
        {
            auto arp = part->arp;   // absent fields keep their value, like setPartMixer
            if (fields != nullptr)
                applyArpFields (arp, payload, *fields);
            rack.setPartArp (partId, arp);
        }
        else
        {
            auto fx = part->midiFx;
            if (fields != nullptr)
                applyMidiFxFields (fx, payload, *fields);
            rack.setPartMidiFx (partId, fx);
        }

        savePerformance();
        emitState();
        return;
    }

    if (cmd == "addMidiSlot" || cmd == "removeMidiSlot" || cmd == "moveMidiSlot"
        || cmd == "setMidiSlotBypassed" || cmd == "setMidiSlotOptions")
    {
        // The chain's own commands: everything addresses (partId, slotId) except add, which
        // names a module type. The same shape the audio insert chain already uses, because
        // a MIDI insert IS an insert — that was the whole point of unwelding it.
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }

        auto chain = part->midiChain;
        const auto slotId = payload.getProperty ("slotId", {}).toString();
        int index = -1;
        for (int i = 0; i < chain.size(); ++i)
            if (chain.getReference (i).slotId == slotId)
                index = i;

        if (cmd == "addMidiSlot")
        {
            const auto type = perf::MidiSlot::canonicalType (payload.getProperty ("type", {}).toString());
            if (! perf::MidiSlot::types().contains (type))
            {
                emitError ("Unknown MIDI module: " + type);
                return;
            }
            if (chain.size() >= perf::MidiInsertRack::maxSlots)
            {
                emitError ("This part already has " + juce::String (perf::MidiInsertRack::maxSlots)
                           + " MIDI modules — remove one before adding another.");
                return;
            }

            auto minted = perf::MidiSlot::create (type, juce::Uuid().toDashedString());
            // A fresh module reads the part's current scale, exactly as the welded chain's
            // arpeggiator and chorder always did.
            minted.fx.scaleType = part->midiFx.scaleType;
            minted.fx.scaleRoot = part->midiFx.scaleRoot;
            // A fresh Velocity module starts from the calibration of the keyboard that is
            // connected, when one was saved for it.
            if (type == "velocity")
                if (const auto profile = responseProfileForPorts(); profile.isObject())
                {
                    applyMidiFxFields (minted.fx, profile, *profile.getDynamicObject());
                    minted.fx.responseProfileName = profile.getProperty ("name", {}).toString();
                }
            chain.add (std::move (minted));
        }
        else if (index < 0)
        {
            emitError ("Unknown MIDI module.");
            return;
        }
        else if (cmd == "removeMidiSlot")
        {
            chain.remove (index);
        }
        else if (cmd == "moveMidiSlot")
        {
            const auto to = juce::jlimit (0, juce::jmax (0, chain.size() - 1),
                                          (int) payload.getProperty ("index", index));
            chain.move (index, to);
        }
        else if (cmd == "setMidiSlotBypassed")
        {
            chain.getReference (index).bypassed = (bool) payload.getProperty ("bypassed", false);
        }
        else
        {
            auto& slot = chain.getReference (index);
            if (const auto* fields = payload.getDynamicObject())
            {
                if (fields->hasProperty ("amount"))
                    slot.amount = juce::jlimit (0.0f, 1.0f, (float) (double) payload["amount"]);
                if (slot.type == "arp")
                {
                    applyArpFields (slot.arp, payload, *fields);
                    // The arp's scale lives in its fx block (it folds into it), so the key
                    // fields go there: which key it plays in, and whether that is the song key.
                    for (const auto* key : { "followSongKey", "scaleType", "scaleRoot" })
                        if (fields->hasProperty (key))
                        {
                            if (juce::String (key) == "followSongKey") slot.fx.followSongKey = (bool) payload[key];
                            else if (juce::String (key) == "scaleType") slot.fx.scaleType = payload[key].toString();
                            else slot.fx.scaleRoot = juce::jlimit (0, 11, (int) payload[key]);
                        }
                }
                else if (perf::MidiSlot::isNoteModule (slot.type))
                    applyNoteModuleFields (slot.mod, payload, *fields);
                else
                    applyMidiFxFields (slot.fx, payload, *fields);
            }
        }

        rack.setPartMidiChain (partId, std::move (chain));
        savePerformance();
        emitState();
        return;
    }

    // -- Stage 7: the mature generated product ------------------------------------------------

    if (cmd == "setMasterEq")
    {
        rack.setMasterEq (payload);
        schedulePerformanceSave();
        emitState();
        return;
    }
    if (cmd == "setMasterLevel")
    {
        rack.setMasterLevel ((float) (double) payload.getProperty ("level", 1.0));
        schedulePerformanceSave();
        emitState();
        return;
    }

    if (cmd == "setOutputPairs")
    {
        rack.setOutputPairs ((int) payload.getProperty ("pairs", 1));
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "setPartOutputPair")
    {
        if (! rack.setPartOutputPair (payload.getProperty ("partId", {}).toString(),
                                      (int) payload.getProperty ("pair", 0)))
        {
            emitError ("Unknown rack part.");
            return;
        }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "claimHardwareSurface" || cmd == "releaseHardwareSurface")
    {
        if (cmd == "releaseHardwareSurface")
        {
            releaseHardwareSurface();
        }
        else if (! claimHardwareSurface())
        {
            emitError ("Another instance is using the hardware surface.");
            emitState();
            return;
        }
        emitState();
        return;
    }

    if (cmd == "clearActiveHostingIncidents")
    {
        if (activeMarker != nullptr)
            activeMarker->clearIncidents();
        emitState();
        return;
    }

    // -- safe startup (§17.1, §18.3.3) --------------------------------------------------------

    if (cmd == "setSafeMode")
    {
        setSafeModeLevel (SafeMode::levelFromName (payload.getProperty ("level", {}).toString()));
        emitState();
        return;
    }

    if (cmd == "clearSafeModeSuspect")
    {
        clearSafeModeSuspect (payload.getProperty ("modulePath", {}).toString());
        emitState();
        return;
    }

    if (cmd == "clearAllSafeModeSuspects")
    {
        clearAllSafeModeSuspects();
        emitState();
        return;
    }

    // -- session recovery (§17.3) --------------------------------------------------------------

    if (cmd == "acknowledgeRecovery")
    {
        acknowledgeRecoveryReport();
        emitState();
        return;
    }

    if (cmd == "restoreLastKnownGood")
    {
        if (! restoreLastKnownGood())
            emitError ("There is no known-good session to go back to yet.");
        emitState();
        return;
    }

    if (cmd == "setAutomaticFailover")
    {
        auto& settings = const_cast<Performance&> (rack.getPerformance()).automaticFailover;
        if (const auto* fields = payload.getDynamicObject())
        {
            if (fields->hasProperty ("enabled"))
                settings.enabled = (bool) payload["enabled"];
            if (fields->hasProperty ("maxAttempts"))
                settings.maxAttempts = juce::jlimit (1, 5, (int) payload["maxAttempts"]);
            if (fields->hasProperty ("retryDelayMs"))
                settings.retryDelayMs = juce::jlimit (100, 10000, (int) payload["retryDelayMs"]);
        }
        if (settings.enabled)
            for (auto& [id, retry] : failovers)
            {
                juce::ignoreUnused (id);
                if (retry.state == "bypassed" || retry.state == "failed")
                {
                    retry.state = "waiting";
                    retry.attempts = 0;
                    retry.recoveredAtMs = 0.0;
                    retry.nextAttemptMs = juce::Time::getMillisecondCounterHiRes();
                }
            }
        else
            for (auto& [id, retry] : failovers)
            {
                juce::ignoreUnused (id);
                if (retry.state == "waiting")
                {
                    retry.state = "bypassed";
                    retry.nextAttemptMs = 0.0;
                }
            }
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "retryFailedProcessor")
    {
        retryFailedProcessor (payload.getProperty ("targetId", {}).toString());
        return;
    }

    if (cmd == "dismissFailoverEvent")
    {
        failovers.erase (payload.getProperty ("targetId", {}).toString());
        emitState();
        return;
    }

    // -- licensing (§19 "Trust") ---------------------------------------------------------------

    if (cmd == "getLicence")
    {
        emitState();
        return;
    }

    if (cmd == "installLicence")
    {
        // Either the text of the file, or a path to it. A path is what a file picker gives;
        // the text is what a paste box gives, and somebody with a licence in an email should
        // not have to save it first.
        auto text = payload.getProperty ("text", {}).toString();
        if (text.isEmpty())
        {
            const auto path = payload.getProperty ("path", {}).toString();
            if (path.isNotEmpty())
                text = juce::File (path).loadFileAsString();
        }

        if (const auto failure = installLicence (text); failure.isNotEmpty())
            emitError (failure);

        emitState();
        return;
    }

    if (cmd == "removeLicence")
    {
        removeLicence();
        emitState();
        return;
    }

    if (cmd == "activateLicenceHere")
    {
        if (const auto failure = activateLicenceHere(); failure.isNotEmpty())
            emitError (failure);
        emitState();
        return;
    }

    if (cmd == "deactivateLicenceHere")
    {
        // The receipt is spoken rather than merely returned: it is the one thing the customer
        // needs to keep, and a value nobody shows them is a value they do not have.
        if (const auto receipt = deactivateLicenceHere(); receipt.isNotEmpty())
            if (options.emit != nullptr)
                options.emit ("instrumentHostLicenceReceipt",
                              [&receipt] { auto* obj = new juce::DynamicObject();
                                           obj->setProperty ("receipt", receipt);
                                           return juce::var (obj); }());
        emitState();
        return;
    }

    // -- support bundle (§17.7) ----------------------------------------------------------------

    if (cmd == "previewSupportBundle" || cmd == "exportSupportBundle")
    {
        SupportBundleOptions bundleOptions;
        bundleOptions.includeStateBlobs  = (bool) payload.getProperty ("includeStateBlobs", false);
        bundleOptions.includeCrashStates = (bool) payload.getProperty ("includeCrashStates", true);
        bundleOptions.includeLogs        = (bool) payload.getProperty ("includeLogs", true);
        bundleOptions.includeWorkerDumps = (bool) payload.getProperty ("includeWorkerDumps", false);

        juce::Array<juce::var> rows;
        for (const auto& entry : previewSupportBundle (bundleOptions))
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("name",        entry.name);
            obj->setProperty ("description", entry.description);
            obj->setProperty ("sizeBytes",   entry.sizeBytes);
            obj->setProperty ("included",    entry.included);
            obj->setProperty ("note",        entry.note);
            rows.add (juce::var (obj));
        }

        auto* answer = new juce::DynamicObject();
        answer->setProperty ("entries", rows);
        answer->setProperty ("includeStateBlobs", bundleOptions.includeStateBlobs);
        answer->setProperty ("includeWorkerDumps", bundleOptions.includeWorkerDumps);

        if (cmd == "exportSupportBundle")
        {
            // The export is a second, explicit command. Previewing must never write anything —
            // "with user review" only means something if the review happens before the file
            // exists, and a preview that also wrote it would make the review decorative.
            const auto path = payload.getProperty ("path", {}).toString();
            const auto destination = path.isNotEmpty()
                                       ? juce::File (path)
                                       : options.dataDirectory.getChildFile (
                                             "support-bundle-"
                                             + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S")
                                             + ".zip");

            const auto failure = writeSupportBundle (destination, bundleOptions);
            if (failure.isNotEmpty())
                emitError (failure);

            answer->setProperty ("written", failure.isEmpty());
            answer->setProperty ("path",    failure.isEmpty() ? destination.getFullPathName()
                                                              : juce::String());
        }

        if (options.emit != nullptr)
            options.emit ("instrumentHostSupportBundle", juce::var (answer));
        return;
    }

    if (cmd == "getLibrary")
    {
        ensureLibrary();
        const auto query = libraryQueryFromVar (payload);
        const auto consumer = payload["consumer"].toString();
        const auto offset = juce::jmax (0, (int) payload.getProperty ("offset", 0));
        const auto limit = juce::jmax (0, (int) payload.getProperty ("limit", 0));
        // Background consumers (for example Setlist's rack picker) must not replace the
        // Sounds browser's remembered view. They receive the same payload, tagged so the web
        // store can route it to a separate cache.
        if (consumer.isEmpty())
        {
            // A first page starts the view over; a later one extends how far it reaches.
            if (offset == 0)
                libraryViewLimit = limit;
            else if (libraryViewLimit > 0)
                libraryViewLimit = limit > 0 ? juce::jmax (libraryViewLimit, offset + limit) : 0;
            libraryView = query;
        }
        emitLibrary (query, consumer, offset, limit);
        return;
    }

    if (cmd == "browseOnSurface")
    {
        ensureLibrary();
        // Off until asked for: a surface that becomes a browser under somebody's hands is a
        // surface that stopped doing what they had it doing.
        surfaceBrowsing = payload.getDynamicObject() != nullptr
                            && payload.getDynamicObject()->hasProperty ("on")
                              ? (bool) payload["on"] : ! surfaceBrowsing;
        browseCursor = {};
        emitSurfaceBrowse();
        return;
    }

    if (cmd == "setControlScreenSkin")
    {
        const auto id = payload.getProperty ("skin", -1);
        if ((! id.isInt() && ! id.isInt64() && ! id.isDouble())
            || ! juce::isPositiveAndBelow ((double) id, (double) numControlSkins)
            || (double) id != (int) id) return;
        surfaceSkin = (int) id;
        if (! saveSurfacePages()) emitError ("Could not save the CTRL49 control page skin.");
        emitState();
        return;
    }

    if (cmd == "soundcheckOnSurface" || cmd == "layersOnSurface" || cmd == "discoverOnSurface"
        || cmd == "cueOnSurface" || cmd == "changesOnSurface" || cmd == "metersOnSurface"
        || cmd == "liveOnSurface")
    {
        // Off until asked for, like the browser page: a keyboard that grows a page under somebody's
        // hands is one that stopped doing what they had it doing. Asking for one is asking to see
        // it, so switching a page on also sends the surface there, once (the owner, 2026-10-08:
        // a page that was switched on and did not appear looked like a switch that did nothing).
        const bool soundcheck = cmd == "soundcheckOnSurface";
        auto& flag = soundcheck ? surfaceSoundcheckPage
                   : cmd == "layersOnSurface" ? surfaceLayersPage
                   : cmd == "cueOnSurface" ? surfaceCuePage
                   : cmd == "changesOnSurface" ? surfaceChangesPage
                   : cmd == "metersOnSurface" ? surfaceMetersPage
                   : cmd == "liveOnSurface" ? surfaceLivePage : surfaceDiscoverPage;
        const bool wanted = payload.getDynamicObject() != nullptr
                              && payload.getDynamicObject()->hasProperty ("on")
                            ? (bool) payload["on"] : ! flag;
        if ((soundcheck || cmd == "cueOnSurface") && wanted
            && ! requireFeature (licensing::Feature::scenesAndSetlists))
            return;
        const auto kind = cmd.upToFirstOccurrenceOf ("OnSurface", false, false);
        if (wanted && ! flag)
            requestedSurfaceStagePage = kind;
        else if (! wanted && requestedSurfaceStagePage == kind)
            requestedSurfaceStagePage.clear();
        flag = wanted;
        if (! saveSurfacePages())
            emitError ("Could not save which pages the keyboard shows.");
        if (soundcheck && wanted)
            checkSetlistSoundcheck();   // the page opens on fresh results
        emitState();
        return;
    }

    if (cmd == "browseTurn")
    {
        ensureLibrary();
        const auto hardware = browseSurface();
        const auto encoder = juce::jmax (0, (int) payload.getProperty ("encoder", 0));
        const auto delta = juce::jlimit (-64, 64, (int) payload.getProperty ("delta", 1));

        const auto facets = browseFacets();
        const auto assignments = surface::assignBrowseEncoders (hardware, facets,
                                                                 (int) browseResults().size(),
                                                                 browseCursor.index);
        if (encoder >= (int) assignments.size())
        {
            emitError ("That encoder is not part of the browser.");
            return;
        }

        const auto& assignment = assignments[(size_t) encoder];
        if (assignment.role == "scroll")
        {
            browseCursor = surface::browseScroll (browseCursor, delta,
                                                  (int) browseResults().size(),
                                                  juce::jmax (1, hardware.displayRows));
        }
        else if (assignment.role == "facet"
                 && assignment.facetIndex < (int) facets.size())
        {
            // Turning a filter walks its values and then off the end into "no opinion", which is
            // the detent people expect and the only way to clear one without a mouse.
            const auto& facet = facets[(size_t) assignment.facetIndex];
            const auto count = (int) facet.values.size();
            const auto next = juce::jlimit (-1, count - 1, facet.selected + delta);

            const auto label = juce::String (facet.label);
            auto* selection = label == "TYPE"       ? &libraryView.categories
                            : label == "CHARACTER"  ? &libraryView.tags
                            : label == "INSTRUMENT" ? &libraryView.instruments
                            : label == "MAKER"      ? &libraryView.manufacturers
                                                    : &libraryView.sources;
            selection->include.clear();
            if (next >= 0)
                selection->include.add (juce::String (facet.values[(size_t) next]));

            browseCursor = {};
            emitLibrary (libraryView);
        }

        emitSurfaceBrowse();
        return;
    }

    if (cmd == "browsePad")
    {
        ensureLibrary();
        const auto hardware = browseSurface();
        const auto results = browseResults();
        const auto pads = surface::assignBrowsePads (hardware, results);
        const auto pad = (int) payload.getProperty ("pad", 0);

        if (pad < 0 || pad >= (int) pads.size())
        {
            emitError (hardware.pads <= 0
                         ? juce::String ("This surface has no pads.")
                         : "Pad " + juce::String (pad + 1) + " holds nothing.");
            return;
        }

        // The pads hold the top of the list, so pad N is result N — the same order the screen
        // shows, which is what makes a pad press predictable without looking.
        const auto found = searchLibrary (library, libraryView, libraryAvailability());
        if (pad >= found.size())
            return;

        handleCommand ([&]
        {
            auto* p = new juce::DynamicObject();
            p->setProperty ("cmd", "auditionRecord");
            p->setProperty ("recordId", found[pad]->recordId);
            return juce::var (p);
        }());
        emitSurfaceBrowse();
        return;
    }

    if (cmd == "similarSounds")
    {
        ensureLibrary();
        const auto* record = library.find (payload.getProperty ("recordId", {}).toString());
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return;
        }

        const auto count = juce::jlimit (1, 24, (int) payload.getProperty ("count", 5));
        auto* answer = new juce::DynamicObject();
        answer->setProperty ("recordId", record->recordId);
        answer->setProperty ("measured", record->sonic.measured);
        answer->setProperty ("matches",
                             matchesToVar (nearestSounds (library, record->sonic, count,
                                                          libraryAvailability(), record->recordId),
                                           record->sonic));
        if (options.emit != nullptr)
            options.emit ("instrumentHostSimilar", juce::var (answer));
        return;
    }

    if (cmd == "unplayedLikeHabits")
    {
        ensureLibrary();
        const auto count = juce::jlimit (1, 200, (int) payload.getProperty ("count", 20));

        // The centre is answered too, and not only as a curiosity: "here are twenty you have
        // never opened" is a recommendation somebody has to be able to disagree with, and the
        // only way to disagree is to be told what it thinks you like.
        const auto centre = habitualProfile (library);
        const auto matches = unplayedLikeHabits (library, count, libraryAvailability());

        auto* answer = new juce::DynamicObject();
        answer->setProperty ("enough",  centre.measured);
        answer->setProperty ("matches", matchesToVar (matches, centre));
        answer->setProperty ("from",    [this] { int n = 0;
                                                 for (const auto& r : library.allRecords())
                                                     if (! r.hidden && r.loadCount > 0
                                                         && r.sonic.measured && ! r.sonic.silent)
                                                         ++n;
                                                 return n; }());
        if (options.emit != nullptr)
            options.emit ("instrumentHostUnplayed", juce::var (answer));
        return;
    }

    if (cmd == "recordFamily")
    {
        ensureLibrary();
        const auto* record = library.find (payload.getProperty ("recordId", {}).toString());
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return;
        }

        // Answered on demand for the ONE record somebody is looking at, the way similarSounds
        // is, rather than carried on every row of a browse: a family is read when a family is
        // asked about, and most rows are never asked.
        const auto family = ceditor::host::recordFamily (library, record->recordId);
        juce::Array<juce::var> nodeVars;
        for (const auto& node : family.nodes)
        {
            auto* n = new juce::DynamicObject();
            n->setProperty ("recordId", node.recordId);
            n->setProperty ("name",     node.name);
            n->setProperty ("parentRecordId", node.parentRecordId);
            n->setProperty ("depth",    node.depth);
            nodeVars.add (juce::var (n));
        }

        auto* answer = new juce::DynamicObject();
        answer->setProperty ("recordId",      record->recordId);
        answer->setProperty ("rootRecordId",  family.rootRecordId);
        answer->setProperty ("truncated",     family.truncated);
        answer->setProperty ("nodes",         nodeVars);
        if (options.emit != nullptr)
            options.emit ("instrumentHostRecordFamily", juce::var (answer));
        return;
    }

    if (cmd == "rackSubstitutes")
    {
        ensureLibrary();
        const auto* record = library.find (payload.getProperty ("recordId", {}).toString());
        if (record == nullptr || record->type != "rack")
        {
            emitError ("That library record is not a rack.");
            return;
        }

        const auto isAvailable = libraryAvailability();
        juce::Array<juce::var> partVars;
        int needing = 0;

        for (const auto& part : record->parts)
        {
            bool installed = false;
            {
                const std::scoped_lock lock (catalogLock);
                const ModuleRecord* module = nullptr;
                const auto* classRecord = findClass (part.pluginCeId, &module);
                installed = classRecord != nullptr && module != nullptr
                              && module->unavailableReason().isEmpty();
            }

            auto* pv = new juce::DynamicObject();
            pv->setProperty ("partId",     part.partId);
            pv->setProperty ("pluginCeId", part.pluginCeId);
            pv->setProperty ("pluginName", part.pluginName);
            pv->setProperty ("presetName", part.presetName);
            pv->setProperty ("installed",  installed);
            pv->setProperty ("measured",   part.sonic.measured);

            if (! installed)
            {
                ++needing;
                // Only what the library actually heard can be ranked. A part played from
                // nowhere has no profile, and offering a guess dressed as a percentage would be
                // worse than saying there is nothing to go on.
                auto candidates = nearestSounds (library, part.sonic, 3, isAvailable);

                // What you chose last time comes first, whether or not the distance function
                // would have put it there — you have already answered this question, and a rig
                // with five gaps should be five confirmations rather than five decisions. It is
                // still only OFFERED: the record goes on naming the plug-in it wants, so the
                // day that comes back the rig plays properly again.
                const auto remembered = substitutions.getValue (
                    substitutionKey (part.pluginCeId, part.presetName), {});

                if (remembered.isNotEmpty())
                {
                    int at = -1;
                    for (int c = 0; c < candidates.size(); ++c)
                        if (candidates.getReference (c).record != nullptr
                            && candidates.getReference (c).record->recordId == remembered)
                            at = c;

                    if (at >= 0)
                    {
                        candidates.move (at, 0);
                    }
                    else if (const auto* chosen = library.find (remembered);
                             chosen != nullptr && isAvailable (*chosen))
                    {
                        // Outside the nearest three, and still the answer: a choice you made
                        // deliberately outranks a ranking. Its distance is the real one, so the
                        // report can be argued with rather than just obeyed.
                        candidates.insert (0, { chosen, sonicDistance (part.sonic, chosen->sonic) });
                    }
                }

                pv->setProperty ("candidates", matchesToVar (candidates, part.sonic));
                pv->setProperty ("remembered", remembered);
            }

            partVars.add (juce::var (pv));
        }

        auto* answer = new juce::DynamicObject();
        answer->setProperty ("recordId", record->recordId);
        answer->setProperty ("name",     record->name);
        answer->setProperty ("parts",    partVars);
        answer->setProperty ("needing",  needing);
        if (options.emit != nullptr)
            options.emit ("instrumentHostSubstitutes", juce::var (answer));
        return;
    }

    // Remembering a substitute (Stage E). Machine-local by design — see substitutionsFile().
    if (cmd == "rememberSubstitute")
    {
        ensureLibrary();

        const auto pluginCeId = payload.getProperty ("pluginCeId", {}).toString();
        const auto presetName = payload.getProperty ("presetName", {}).toString();
        const auto recordId   = payload.getProperty ("recordId", {}).toString();

        if (pluginCeId.isEmpty())
        {
            emitError ("There is no plug-in named to substitute for.");
            return;
        }

        const auto key = substitutionKey (pluginCeId, presetName);

        // An empty recordId forgets, which is the only way back out of a choice you regret and
        // is why it is the same command rather than a second one.
        if (recordId.isEmpty())
        {
            substitutions.remove (substitutions.getAllKeys().indexOf (key));
        }
        else if (library.find (recordId) == nullptr)
        {
            emitError ("That sound is not in the library.");
            return;
        }
        else
        {
            substitutions.set (key, recordId);
        }

        if (! saveSubstitution (key))
            emitError ("Could not save the plug-in substitution. The existing file was left untouched.");

        // Answer with the rack's report again where the caller said which rack it was asking
        // about, so the list redraws with the choice in it rather than needing a second round
        // trip to look right.
        if (const auto rackId = payload.getProperty ("rackRecordId", {}).toString();
            rackId.isNotEmpty())
        {
            auto* again = new juce::DynamicObject();
            again->setProperty ("cmd", "rackSubstitutes");
            again->setProperty ("recordId", rackId);
            handleCommand (juce::var (again));
        }
        return;
    }

    if (cmd == "commitVersion")
    {
        ensureLibrary();

        const auto partId = versionTargetPart (payload);
        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Focus a rack part first.");
            return;
        }

        // What to capture: a hardware part's patch bytes, or a software part's plug-in state.
        juce::String blob;
        if (part->hardware)
        {
            if (part->hardwarePatchBase64.isEmpty())
            {
                emitError ("Capture a patch from the synth first — there is nothing to save yet.");
                return;
            }
            blob = part->hardwarePatchBase64;
        }
        else
        {
            auto* instrument = rack.getInstrument (partId);
            if (instrument == nullptr)
            {
                emitError ("That part has no instrument loaded.");
                return;
            }
            juce::MemoryBlock state;
            instrument->getStateInformation (state);
            blob = juce::Base64::toBase64 (state.getData(), state.getSize());
        }

        auto requestedId = payload.getProperty ("recordId", {}).toString();
        if (requestedId.isEmpty())
            requestedId = part->lastPresetRecordId;

        const auto* target = library.find (requestedId);
        if (target == nullptr)
        {
            emitError ("Load a sound from the library first, or save this as a new one.");
            return;
        }

        const auto label = payload.getProperty ("label", {}).toString().trim();

        // A vendor record's versions would be YOURS, not the vendor's, and a rescan is entitled
        // to refresh everything on a vendor record. So the first save of a factory preset
        // branches: a record of your own that remembers where it came from, which is what the
        // diff's "against factory" side is then measured against.
        if (target->factory)
        {
            LibraryRecord branch;
            branch.type = target->type;
            branch.sourceType = "userState";
            branch.name = label.isNotEmpty() ? label : target->name;
            branch.manufacturer = target->manufacturer;
            branch.instrument = target->instrument;
            branch.targetCeId = target->targetCeId;
            branch.category = target->category;
            branch.stateBlobBase64 = blob;
            branch.branchedFromRecordId = target->recordId;
            branch.user = target->user;

            LibraryVersion first;
            first.versionId = juce::Uuid().toDashedString();
            first.label = label;
            first.savedAtMs = juce::Time::currentTimeMillis();
            first.stateBlobBase64 = blob;
            branch.versions.add (std::move (first));

            const auto newId = library.addCapturedRecord (std::move (branch));
            rack.setPartLastPreset (partId, newId, library.find (newId)->name);
            saveLibrary();
            savePerformance();
            emitState();
            emitLibrary (libraryView);
            return;
        }

        LibraryVersion version;
        version.versionId = juce::Uuid().toDashedString();
        version.label = label;
        version.savedAtMs = juce::Time::currentTimeMillis();
        version.stateBlobBase64 = blob;
        auto* saving = library.edit (target->recordId, LibraryChanges::state);
        saving->versions.add (std::move (version));
        saving->versions = pruneLibraryVersions (std::move (saving->versions),
                                                 juce::Time::currentTimeMillis());
        // The record's own state is the newest version — one current state, so nothing that
        // already reads a record has to learn about versions.
        saving->stateBlobBase64 = saving->versions.getLast().stateBlobBase64;

        saveLibrary();
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "applyVersion")
    {
        ensureLibrary();
        const auto* record = library.find (payload.getProperty ("recordId", {}).toString());
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return;
        }

        const auto versionId = payload.getProperty ("versionId", {}).toString();
        const LibraryVersion* version = nullptr;
        for (const auto& v : record->versions)
            if (v.versionId == versionId)
                version = &v;

        if (version == nullptr)
        {
            emitError ("That version is not on this record.");
            return;
        }

        // Earlier versions' states stay on disk until one is used (LibraryVersion::stateLoaded).
        const auto versionState = libraryStore.versionState (*record, *version);
        if (versionState.isEmpty())
        {
            emitError ("That version's saved state could not be read from the library.");
            return;
        }

        const auto partId = versionTargetPart (payload);
        if (const auto* part = rack.getPerformance().findPart (partId); part != nullptr && part->hardware)
        {
            rack.setHardwarePatch (partId, versionState, record->name);
            queueHardwarePatchSend (partId);
            savePerformance();
            emitState();
            return;
        }

        auto* instrument = rack.getInstrument (partId);
        if (instrument == nullptr)
        {
            emitError ("That part has no instrument loaded.");
            return;
        }

        if (const auto refusal = applyStateBlob (*instrument, versionState);
            refusal.isNotEmpty())
        {
            emitError (refusal);
            return;
        }

        rack.setPartLastPreset (partId, record->recordId,
                                version->label.isNotEmpty() ? record->name + " — " + version->label
                                                            : record->name);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "diffVersions" || cmd == "morphVersions")
    {
        ensureLibrary();
        const auto* record = library.find (payload.getProperty ("recordId", {}).toString());
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return;
        }

        // Either side may be a version of this record, or — with no id — the thing it was
        // branched from, which is the comparison people actually want: "what did I change?"
        juce::String blobA, nameA, blobB, nameB;
        const auto findVersion = [record] (const juce::String& id) -> const LibraryVersion*
        {
            for (const auto& v : record->versions)
                if (v.versionId == id)
                    return &v;
            return nullptr;
        };

        const auto idA = payload.getProperty ("versionIdA", {}).toString();
        const auto idB = payload.getProperty ("versionIdB", {}).toString();

        if (const auto* v = findVersion (idA); v != nullptr)
        {
            blobA = libraryStore.versionState (*record, *v);
            nameA = v->label.isNotEmpty() ? v->label : "an earlier save";
        }
        else if (const auto* origin = library.find (record->branchedFromRecordId); origin != nullptr)
        {
            blobA = origin->stateBlobBase64;
            nameA = origin->name + " (factory)";
        }

        if (const auto* v = findVersion (idB); v != nullptr)
        {
            blobB = libraryStore.versionState (*record, *v);
            nameB = v->label.isNotEmpty() ? v->label : "a later save";
        }
        else if (! record->versions.isEmpty())
        {
            blobB = libraryStore.versionState (*record, record->versions.getLast());
            nameB = "now";
        }
        else
        {
            blobB = record->stateBlobBase64;
            nameB = "now";
        }

        if (blobA.isEmpty() || blobB.isEmpty())
        {
            emitError ("There is nothing to compare this against yet.");
            return;
        }

        // A hardware patch has no parameters to name, and PatchDiff already says the one true
        // thing about the bytes: WHERE they differ. Route there rather than pretending.
        if (record->sourceType == "hardwarePatch")
        {
            juce::MemoryBlock bytesA, bytesB;
            if (! bytesA.fromBase64Encoding (blobA) || ! bytesB.fromBase64Encoding (blobB))
            {
                emitError ("One of the saves could not be read back.");
                return;
            }

            auto result = patchDiff::toVar (patchDiff::compare (bytesA, bytesB));
            if (auto* obj = result.getDynamicObject())
            {
                obj->setProperty ("recordId", record->recordId);
                obj->setProperty ("nameA", nameA);
                obj->setProperty ("nameB", nameB);
            }
            if (options.emit != nullptr)
                options.emit ("instrumentHostPatchCompare", result);
            return;
        }

        // A parameter diff needs the plug-in: two opaque blobs cannot be compared by parameter
        // without something that understands them. So the live instrument reads both, and what
        // was on it is put back — a comparison must not be a change.
        const auto partId = versionTargetPart (payload);
        auto* instrument = rack.getInstrument (partId);
        if (instrument == nullptr)
        {
            emitError ("Load this sound onto a part first — comparing needs the plug-in that "
                       "understands these states.");
            return;
        }

        juce::MemoryBlock before;
        instrument->getStateInformation (before);

        auto refusal = applyStateBlob (*instrument, blobA);
        const auto valuesA = refusal.isEmpty() ? readParameters (*instrument)
                                               : juce::Array<ParameterReading>();
        if (refusal.isEmpty())
            refusal = applyStateBlob (*instrument, blobB);
        const auto valuesB = refusal.isEmpty() ? readParameters (*instrument)
                                               : juce::Array<ParameterReading>();

        if (cmd == "morphVersions")
        {
            // Between the two, on the parameters the plug-in exposes. Anything it keeps out of
            // its parameter list does not move — the diff says which those are by omission, and
            // the morph is honest about being a parameter blend rather than a state blend.
            const auto amount = juce::jlimit (0.0f, 1.0f,
                                              (float) (double) payload.getProperty ("amount", 1.0));
            instrument->setStateInformation (before.getData(), (int) before.getSize());
            const auto& parameters = instrument->getParameters();
            for (int i = 0; i < valuesA.size() && i < valuesB.size(); ++i)
            {
                const auto& a = valuesA.getReference (i);
                const auto& b = valuesB.getReference (i);
                const auto inventory = describeParameters (*instrument);
                if (const auto* descriptor = inventory.find (a.definitionId);
                    descriptor != nullptr
                    && juce::isPositiveAndBelow (descriptor->index, parameters.size()))
                    parameters[descriptor->index]
                        ->setValueNotifyingHost (a.value + amount * (b.value - a.value));
            }
            savePerformance();
            emitState();
            return;
        }

        instrument->setStateInformation (before.getData(), (int) before.getSize());

        if (refusal.isNotEmpty())
        {
            emitError (refusal);
            return;
        }

        juce::Array<juce::var> rows;
        int differing = 0;
        for (int i = 0; i < valuesA.size() && i < valuesB.size(); ++i)
        {
            const auto& a = valuesA.getReference (i);
            const auto& b = valuesB.getReference (i);
            const auto changed = ! juce::approximatelyEqual (a.value, b.value);
            if (changed)
                ++differing;

            auto* row = new juce::DynamicObject();
            row->setProperty ("definitionId", a.definitionId);
            row->setProperty ("name",   a.name);
            row->setProperty ("a",      a.value);
            row->setProperty ("b",      b.value);
            row->setProperty ("aText",  a.text);
            row->setProperty ("bText",  b.text);
            row->setProperty ("changed", changed);
            rows.add (juce::var (row));
        }

        auto* answer = new juce::DynamicObject();
        answer->setProperty ("recordId",   record->recordId);
        answer->setProperty ("nameA",      nameA);
        answer->setProperty ("nameB",      nameB);
        answer->setProperty ("parameters", rows);
        answer->setProperty ("differing",  differing);
        answer->setProperty ("total",      rows.size());
        answer->setProperty ("identical",  differing == 0);
        if (options.emit != nullptr)
            options.emit ("instrumentHostVersionDiff", juce::var (answer));
        return;
    }

    if (cmd == "setMorph" || cmd == "clearMorph")
    {
        const auto partId = versionTargetPart (payload);
        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }

        if (cmd == "clearMorph")
        {
            // The sound stays where the ride left it: clearing the pair is not a recall.
            rack.setPartMorph (partId, {}, {}, {}, {});
            morphSamples.erase (partId);
            morphRefusals.erase (partId);
            savePerformance();
            emitState();
            return;
        }

        ensureLibrary();
        // A is the sound the part is on unless you say otherwise; B is the one you picked —
        // the neighbour on the map, the pad next to this pad.
        const auto idA = payload.hasProperty ("recordIdA")
                           ? payload.getProperty ("recordIdA", {}).toString()
                           : part->lastPresetRecordId;
        const auto idB = payload.getProperty ("recordIdB", {}).toString();
        const auto* a = library.find (idA);
        const auto* b = library.find (idB);
        if (a == nullptr || b == nullptr)
        {
            emitError (idA.isEmpty() ? "Load a sound onto the part first, or name both ends "
                                       "of the morph."
                                     : "Unknown library record.");
            return;
        }
        if (a->recordId == b->recordId)
        {
            emitError ("A morph needs two different sounds.");
            return;
        }
        // Both ends must be sounds THIS plug-in understands: a parameter vector read through
        // one class means nothing to another, and a rack or a hardware patch has no parameters
        // to read at all.
        for (const auto* end : { a, b })
        {
            if (end->type != "preset" || end->sourceType == "hardwarePatch")
            {
                emitError (end->name + " is not a sound a plug-in can be moved between.");
                return;
            }
            if (part->pluginCeId.isEmpty() || end->targetCeId != part->pluginCeId)
            {
                emitError (end->name + " is a sound for " + end->instrument + ", and this part "
                           + (part->pluginName.isNotEmpty() ? "plays " + part->pluginName
                                                             : juce::String ("plays nothing yet"))
                           + ". Both ends of a morph belong to the part's plug-in.");
                return;
            }
        }

        rack.setPartMorph (partId, a->recordId, a->name, b->recordId, b->name);
        morphSamples.erase (partId);
        morphRefusals.erase (partId);

        // Read the ends now rather than on the first ride, so the first turn of the macro is
        // a turn and not a wait — and so a pair that cannot be read (the preset file gone, the
        // plug-in refusing it) is refused HERE, aloud, instead of quietly never moving.
        if (rack.getInstrument (partId) != nullptr)
        {
            if (const auto refusal = sampleMorph (partId); refusal.isNotEmpty())
            {
                rack.setPartMorph (partId, {}, {}, {}, {});
                emitError (refusal);
                return;
            }
            // Rest at A. The part is usually on A already, in which case this changes
            // nothing audible; when A was named explicitly the ride starts from its end.
            applyMorphAmount (partId, 0.0f);
        }

        savePerformance();
        emitState();
        return;
    }

    if (cmd == "auditionRecord")
    {
        ensureLibrary();
        const auto* record = library.find (payload.getProperty ("recordId", {}).toString());
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return;
        }

        if (const auto reason = recordUnavailableReason (*record); reason.isNotEmpty())
        {
            emitError (reason);
            return;
        }

        // A rack is many sounds at once and a hardware patch is bytes going down a cable; both
        // are loaded rather than previewed, and saying so beats a silent no-op.
        if (record->type == "rack" || record->sourceType == "hardwarePatch")
        {
            emitAudition (record->recordId, "silent", "This one loads rather than previews.");
            return;
        }

        const auto partId = rack.getPerformance().focusedPartId;
        const auto stage = beginAudition (*record, partId);
        emitAudition (record->recordId, stage,
                      stage == "loading" ? "No snapshot yet — loading the plug-in." : juce::String());

        // The load starts on the same command, behind the preview. When it lands,
        // handOffAudition() fades the snapshot out and plays the phrase through the real thing.
        if (payload.getProperty ("load", true))
        {
            loadPresetRecord (*record, partId.isNotEmpty() ? partId : rack.addPart());
            // Same class already live: the preset applied in place, so there is no commit to
            // wait for and the handoff is now.
            if (partId.isNotEmpty() && rack.getInstrument (partId) != nullptr)
                handOffAudition (partId);
        }
        return;
    }

    if (cmd == "stopAudition")
    {
        rack.getAuditionPlayer().stop();
        if (auditioningRecordId.isNotEmpty())
            emitAudition (auditioningRecordId, "stopped");
        auditioningRecordId.clear();
        return;
    }

    if (cmd == "setAuditionPhrase")
    {
        const auto mode = payload.getProperty ("phrase", {}).toString();
        if (mode == "phrase" || mode == "recent")
            auditionPhraseMode = mode;
        auditionBars = juce::jlimit (1, 16, (int) payload.getProperty ("bars", auditionBars));
        emitAudition (auditioningRecordId, "phrase");
        return;
    }

    if (cmd == "analyseLibrary")
    {
        ensureLibrary();

        if (analysisBusy.load())
        {
            emitError ("The auditioner is already running.");
            return;
        }

        auto tasks = analysisBacklog ((bool) payload.getProperty ("all", false));
        if (tasks.isEmpty())
        {
            // Not an error: the usual reason is that everything with a plug-in behind it has
            // already been measured, and the browser should say so rather than spin.
            emitAnalysisProgress (0, 0, "Nothing left to measure.", false);
            return;
        }

        analysisBusy = true;
        analysisStopRequested = false;
        if (analysisThread.joinable())
            analysisThread.join();   // a finished previous run; reclaim it

        auto body = [this, tasks = std::move (tasks)]() mutable { runAnalysisNow (std::move (tasks)); };
        if (options.analysisExecutor != nullptr)
            options.analysisExecutor (std::move (body));
        else
            analysisThread = std::thread (std::move (body));
        return;
    }

    if (cmd == "cancelAnalysis")
    {
        analysisStopRequested = true;
        return;
    }

    if (cmd == "saveSmartCollection")
    {
        ensureLibrary();
        SmartCollection collection;
        collection.collectionId = payload.getProperty ("collectionId", {}).toString();
        collection.name = payload.getProperty ("name", {}).toString().trim();
        if (collection.name.isEmpty())
        {
            emitError ("A collection needs a name.");
            return;
        }

        // No query in the payload means "save what I am looking at", which is the gesture the
        // browser actually offers — you filter until the results are right, then name them.
        collection.query = payload.getDynamicObject() != nullptr
                             && payload.getDynamicObject()->hasProperty ("query")
                               ? libraryQueryFromVar (payload["query"])
                               : libraryView;

        library.putSmartCollection (std::move (collection));
        saveLibrary();
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "removeSmartCollection")
    {
        ensureLibrary();
        if (! library.removeSmartCollection (payload.getProperty ("collectionId", {}).toString()))
        {
            emitError ("Unknown collection.");
            return;
        }

        saveLibrary();
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "scanLibrary")
    {
        ensureLibrary();
        scanVstPresets();
        return;
    }

    if (cmd == "addLibraryPath" || cmd == "removeLibraryPath")
    {
        ensureLibrary();
        const auto path = payload.getProperty ("path", {}).toString().trim();
        if (path.isEmpty())
        {
            emitError ("A preset folder must not be empty.");
            return;
        }

        juce::StringArray mergedPaths;
        const auto saved = updateSharedJsonObject (libraryPathsFile(), [&] (juce::DynamicObject& root)
        {
            if (const auto* stored = root.getProperty ("paths").getArray())
                for (const auto& item : *stored)
                    mergedPaths.addIfNotAlreadyThere (item.toString());
            if (cmd == "addLibraryPath") mergedPaths.addIfNotAlreadyThere (path);
            else                          mergedPaths.removeString (path);
            juce::Array<juce::var> values;
            for (const auto& item : mergedPaths) values.add (item);
            root.setProperty ("paths", values);
        });
        if (saved) libraryPaths = mergedPaths;
        else       emitError ("Could not save the preset folder list.");
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "browseLibraryPath")
    {
        if (options.pickDirectory == nullptr)
        {
            emitError ("A folder picker is not available in this build — type the path instead.");
            return;
        }

        options.pickDirectory ([this, aliveToken = alive] (const juce::String& directory)
        {
            if (! aliveToken->load() || directory.isEmpty())
                return;
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("cmd", "addLibraryPath");
            obj->setProperty ("path", directory);
            handleCommand (juce::var (obj));
        });
        return;
    }

    if (cmd == "browseStateFolder")
    {
        if (options.pickDirectory == nullptr)
        {
            emitError ("A folder picker is not available in this build.");
            return;
        }
        const auto ceId = payload.getProperty ("ceId", {}).toString();
        options.pickDirectory ([this, aliveToken = alive, ceId] (const juce::String& directory)
        {
            if (! aliveToken->load() || directory.isEmpty())
                return;
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("cmd", "addStateFolder");
            obj->setProperty ("path", directory);
            obj->setProperty ("ceId", ceId);
            handleCommand (juce::var (obj));
        });
        return;
    }

    if (cmd == "addStateFolder")
    {
        ensureLibrary();
        const auto path = payload.getProperty ("path", {}).toString().trim();
        const auto ceId = payload.getProperty ("ceId", {}).toString();
        if (! juce::File::isAbsolutePath (path) || ! juce::File (path).isDirectory())
        {
            emitError ("That preset folder does not exist.");
            return;
        }
        const juce::File folder (path);
        PluginClassRecord plugin;
        {
            const std::scoped_lock lock (catalogLock);
            if (const auto* found = findClass (ceId)) plugin = *found;
        }
        if (plugin.ceId.isEmpty())
        {
            emitError ("Choose which plug-in these presets are for.");
            return;
        }
        const auto extension = dominantPresetExtension (folder);
        if (extension.isEmpty())
        {
            emitError ("There are no preset files in " + folder.getFileName() + ".");
            return;
        }
        // Formats read by name need no test: the folder joins the ordinary preset folders.
        if (isNamedVendorPresetFile (juce::File ("preset." + extension)))
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("cmd", "addLibraryPath");
            obj->setProperty ("path", folder.getFullPathName());
            handleCommand (juce::var (obj));
            scanVstPresets();
            return;
        }
        if (const auto existing = findStateFolder (folder.getFullPathName()); existing >= 0)
            stateFolders.remove (existing);
        StateFolder entry;
        entry.path = folder.getFullPathName();
        entry.ceId = plugin.ceId;
        entry.pluginName = plugin.name;
        entry.extension = extension;
        entry.status = "checking";
        entry.detail = "Test-loading two presets into " + plugin.name + "…";
        stateFolders.add (entry);
        saveStateFolders();
        emitLibrary (libraryView);
        verifyStateFolder (entry.path);
        return;
    }

    if (cmd == "removeStateFolder")
    {
        ensureLibrary();
        const auto index = findStateFolder (payload.getProperty ("path", {}).toString());
        if (index < 0)
        {
            emitError ("That preset folder is not in the list.");
            return;
        }
        // Its presets go with it: they were only ever this folder's files.
        const auto scope = juce::File (stateFolders.getReference (index).path).getFullPathName()
                         + juce::File::getSeparatorString();
        juce::StringArray ids;
        for (const auto& record : library.allRecords())
            if (record.sourceType == "stateFile" && record.sourceLocator.startsWith (scope))
                ids.add (record.recordId);
        for (const auto& id : ids) library.removeRecord (id);
        stateFolders.remove (index);
        saveStateFolders();
        saveLibrary();
        refreshScanReportCounts();
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "saveUserPreset")
    {
        ensureLibrary();
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }

        LibraryRecord record;
        record.type = "preset";
        record.name = payload.getProperty ("name", {}).toString().trim();
        record.category = payload.getProperty ("category", {}).toString().trim();

        if (part->hardware)
        {
            // A hardware part's sound is the patch it captured, and the library is where a
            // sound belongs whichever box makes it: "warm pad" should find the Serum preset
            // and the Juno patch in one list. The bytes stay opaque here exactly as they are
            // on the part — the record carries them, never reads them.
            if (part->hardwarePatchBase64.isEmpty())
            {
                emitError ("Capture a patch from the synth first — there is nothing to save yet.");
                return;
            }
            record.sourceType = "hardwarePatch";
            record.targetCeId = hardwarePatchTarget (*part);
            record.instrument = hardwareInstrumentName (*part);
            if (record.name.isEmpty())
                record.name = part->hardwarePatchName.isNotEmpty() ? part->hardwarePatchName
                                                                   : record.instrument + " patch";
            record.stateBlobBase64 = part->hardwarePatchBase64;
        }
        else
        {
            auto* instrument = rack.getInstrument (partId);
            if (instrument == nullptr)
            {
                emitError ("That part has no instrument to capture.");
                return;
            }

            juce::MemoryBlock state;
            instrument->getStateInformation (state);

            record.sourceType = "userState";
            record.targetCeId = part->pluginCeId;
            record.instrument = part->pluginName;
            record.manufacturer = part->pluginVendor;
            if (record.name.isEmpty())
                record.name = part->pluginName + " preset";
            record.stateBlobBase64 = juce::Base64::toBase64 (state.getData(), state.getSize());
        }
        record.fingerprint = juce::String::toHexString (record.stateBlobBase64.hashCode64());

        const auto recordId = saveCapturedLibraryRecord (std::move (record));
        if (recordId.isEmpty())
            return;

        // Saving is also arriving: the part's preset cursor lands on what it just saved, so
        // prev/next walks on from here rather than from the top.
        if (const auto* saved = library.find (recordId))
        {
            rack.setPartLastPreset (partId, saved->recordId, saved->name);
            savePerformance();
            emitState();
        }
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "saveChainToLibrary")
    {
        // The whole voice, not just the sound: the instrument and its state, the MIDI
        // modules ahead of it, and the insert chain after it — one record you drop onto any
        // part. The manifest is a Performance carrying exactly one part, so it reuses the
        // proven serialization instead of inventing a second document format.
        ensureLibrary();
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto captured = rack.captureState();
        const auto* part = captured.findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }
        if (part->pluginCeId.isEmpty())
        {
            emitError ("That part has no instrument to capture.");
            return;
        }

        Performance one = Performance::create();
        one.parts.add (*part);
        one.focusedPartId = part->partId;

        LibraryRecord record;
        record.type = "chain";
        record.sourceType = "chainCapture";
        record.targetCeId = part->pluginCeId;
        record.instrument = part->pluginName;
        record.manufacturer = part->pluginVendor;
        record.name = payload.getProperty ("name", {}).toString().trim();
        if (record.name.isEmpty())
            record.name = (part->pluginName.isNotEmpty() ? part->pluginName
                                                         : juce::String ("Chain")) + " chain";
        record.rackManifestJson = juce::JSON::toString (one.toVar());
        record.fingerprint = juce::String::toHexString (record.rackManifestJson.hashCode64());

        if (saveCapturedLibraryRecord (std::move (record)).isEmpty())
            return;
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "renameSavedRack" || cmd == "duplicateSavedRack")
    {
        ensureLibrary();
        const auto id = payload.getProperty ("recordId", {}).toString();
        const auto* source = library.find (id);
        const auto name = payload.getProperty ("name", {}).toString().trim();
        if (source == nullptr || source->type != "rack" || source->factory)
        {
            emitError ("Select a saved rack in the sound library.");
            return;
        }
        if (name.isEmpty())
        {
            emitError ("Enter a rack name.");
            return;
        }

        if (cmd == "renameSavedRack")
        {
            library.edit (id, LibraryChanges::identity)->name = name;
            saveLibrary();
        }
        else
        {
            LibraryRecord copy;
            copy.type = "rack";
            copy.sourceType = "rackCapture";
            copy.name = name;
            copy.rackManifestJson = source->rackManifestJson;
            copy.fingerprint = source->fingerprint;
            copy.parts = source->parts;
            copy.user = source->user;
            if (saveCapturedLibraryRecord (std::move (copy)).isEmpty())
                return;
        }
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "saveRackToLibrary")
    {
        ensureLibrary();
        LibraryRecord record;
        record.type = "rack";
        record.sourceType = "rackCapture";
        record.name = payload.getProperty ("name", {}).toString().trim();
        if (record.name.isEmpty())
            record.name = rack.getPerformance().name.isNotEmpty() ? rack.getPerformance().name
                                                                  : juce::String ("Rack capture");
        juce::String captureError;
        const auto captured = rack.captureState (&captureError);
        if (captureError.isNotEmpty())
        {
            emitError ("Rack was not saved: " + captureError);
            return;
        }
        record.rackManifestJson = juce::JSON::toString (captured.toVar());
        record.fingerprint = juce::String::toHexString (record.rackManifestJson.hashCode64());

        // What each part sounded like, harvested from the library record it was playing. This
        // is the whole of what makes a substitute possible later: a rack that knows only which
        // plug-in it wanted can do nothing when that plug-in is gone.
        for (const auto& part : rack.getPerformance().parts)
        {
            if (part.pluginCeId.isEmpty())
                continue;

            CapturedPart captured;
            captured.partId = part.partId;
            captured.pluginCeId = part.pluginCeId;
            captured.pluginName = part.pluginName;
            if (const auto* source = library.find (part.lastPresetRecordId); source != nullptr)
            {
                captured.presetName = source->name;
                captured.sonic = source->sonic;
            }
            record.parts.add (std::move (captured));
        }

        if (saveCapturedLibraryRecord (std::move (record)).isEmpty())
            return;
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "setLibraryUserMetadata")
    {
        ensureLibrary();
        auto* record = library.find (payload.getProperty ("recordId", {}).toString());
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return;
        }

        // Partial merge, like setPartMixer: only named fields move.
        auto user = record->user;
        const auto* fields = payload.getDynamicObject();
        if (fields != nullptr)
        {
            if (fields->hasProperty ("favourite")) user.favourite = (bool) payload["favourite"];
            if (fields->hasProperty ("rating"))    user.rating = juce::jlimit (0, 5, (int) payload["rating"]);
            if (fields->hasProperty ("notes"))     user.notes = payload["notes"].toString();
            if (fields->hasProperty ("tags"))
            {
                user.tags.clear();
                if (const auto* tags = payload["tags"].getArray())
                    for (const auto& t : *tags)
                        user.tags.add (t.toString().trim());
            }
            if (fields->hasProperty ("collections"))
            {
                user.collections.clear();
                if (const auto* collections = payload["collections"].getArray())
                    for (const auto& c : *collections)
                        user.collections.add (c.toString().trim());
            }
        }

        library.setUserMetadata (record->recordId, user);
        saveLibrary();
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "mergeDuplicateSet")
    {
        ensureLibrary();
        const auto keyRecordId = payload.getProperty ("keyRecordId", {}).toString();

        // The set is re-derived here rather than trusted from the payload. The browser's copy is
        // as old as its last answer, and by now a measurement or a rescan may have dissolved the
        // set — folding on a stale list would hide sounds that are no longer duplicates of
        // anything, and that is unrecoverable by anyone who does not know to look for hidden rows.
        LibraryDuplicateSet set;
        bool found = false;
        for (const auto& candidate : libraryDuplicates (library))
            if (candidate.keyRecordId == keyRecordId)
            {
                set = candidate;
                found = true;
                break;
            }

        if (! found)
        {
            emitError ("Those sounds are no longer a duplicate set.");
            return;
        }

        // Only the same bytes. A near match is the measurement's opinion, and the measurement is
        // a tolerance away from being wrong — two patches that merely sound alike are two patches,
        // and folding them would be the program quietly deciding somebody's edit did not count.
        if (! set.identical)
        {
            emitError ("Only sounds that are byte-for-byte identical can be folded.");
            return;
        }

        library.setUserMetadata (set.keyRecordId, mergedDuplicateMetadata (library, set));

        int folded = 0;
        for (const auto& id : set.recordIds)
            if (id != set.keyRecordId && library.setRecordHidden (id, true))
                ++folded;

        saveLibrary();
        emitLibrary (libraryView);

        auto* answer = new juce::DynamicObject();
        answer->setProperty ("keyRecordId", set.keyRecordId);
        answer->setProperty ("folded",      folded);
        if (options.emit != nullptr)
            options.emit ("instrumentHostDuplicatesMerged", juce::var (answer));
        return;
    }

    if (cmd == "setLibraryRecordHidden")
    {
        ensureLibrary();
        const auto* record = library.find (payload.getProperty ("recordId", {}).toString());
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return;
        }

        // Both directions on one command, because a fold nobody can undo is a delete with better
        // manners. The browse query's `includeHidden` is how somebody finds the row again.
        library.setRecordHidden (record->recordId, (bool) payload.getProperty ("hidden", true));
        saveLibrary();
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "removeLibraryRecord")
    {
        ensureLibrary();
        const auto* record = library.find (payload.getProperty ("recordId", {}).toString());
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return;
        }
        if (record->factory)
        {
            // A vendor record's source is the file on disk; deleting the row would only last
            // until the next rescan resurrected it. Say so instead of pretending.
            emitError ("Vendor records come back on rescan — remove the source file instead.");
            return;
        }

        library.removeRecord (record->recordId);
        saveLibrary();
        emitLibrary (libraryView);
        return;
    }

    if (cmd == "setPresetAudition")
    {
        auto& settings = const_cast<Performance&> (rack.getPerformance()).presetAudition;
        const auto* fields = payload.getDynamicObject();
        if (fields != nullptr)
        {
            if (fields->hasProperty ("enabled"))
                settings.enabled = (bool) payload["enabled"];
            if (fields->hasProperty ("phrase"))
            {
                static const juce::StringArray phrases { "single", "chord", "scale", "riff" };
                const auto phrase = payload["phrase"].toString();
                if (phrases.contains (phrase))
                    settings.phrase = phrase;
            }
            if (fields->hasProperty ("rootNote"))
                settings.rootNote = juce::jlimit (0, 127, (int) payload["rootNote"]);
            if (fields->hasProperty ("velocity"))
                settings.velocity = juce::jlimit (1, 127, (int) payload["velocity"]);
            if (fields->hasProperty ("noteLengthMs"))
                settings.noteLengthMs = juce::jlimit (40, 4000,
                                                       (int) payload["noteLengthMs"]);
            if (fields->hasProperty ("gapMs"))
                settings.gapMs = juce::jlimit (0, 2000, (int) payload["gapMs"]);
        }
        if (! settings.enabled)
            stopPresetAudition();
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "startSoundComparison")
    {
        ensureLibrary();
        auto partId = payload.getProperty ("partId", {}).toString();
        if (partId.isEmpty())
            partId = rack.getPerformance().focusedPartId;
        juce::StringArray requested;
        if (const auto* ids = payload.getProperty ("recordIds", {}).getArray())
            for (const auto& id : *ids)
                requested.addIfNotAlreadyThere (id.toString());
        startSoundComparison (partId, requested);
        return;
    }

    if (cmd == "stepSoundComparison")
    {
        if (! soundComparison.active || soundComparison.recordIds.isEmpty())
        {
            emitError ("Sound Comparison Mode is not active.");
            return;
        }
        const auto delta = (int) payload.getProperty ("delta", 1) < 0 ? -1 : 1;
        const auto count = soundComparison.recordIds.size();
        applySoundComparisonIndex ((soundComparison.index + delta + count) % count);
        return;
    }

    if (cmd == "keepSoundComparison" || cmd == "cancelSoundComparison")
    {
        if (! soundComparison.active)
        {
            emitError ("Sound Comparison Mode is not active.");
            return;
        }
        finishSoundComparison (cmd == "keepSoundComparison");
        return;
    }

    if (cmd == "loadLibraryRecord" || cmd == "auditionLibraryRecord")
    {
        const auto shouldAudition = cmd == "auditionLibraryRecord";
        ensureLibrary();
        const auto* record = library.find (payload.getProperty ("recordId", {}).toString());
        if (record == nullptr)
        {
            emitError ("Unknown library record.");
            return;
        }

        if (const auto reason = recordUnavailableReason (*record); reason.isNotEmpty()
            && record->type != "rack"     // a rack loads degraded-but-loud; presets refuse
            && record->type != "chain")   // a chain reports its missing effects and loads
        {
            emitError (reason);
            return;
        }

        // Counted here, where the load is ACCEPTED, rather than when the plug-in finishes
        // instantiating. Reaching for a sound is the signal this records; a plug-in that then
        // fails to start does not mean it was not wanted, and counting on success would make a
        // flaky plug-in's presets look unloved.
        const auto noteUsed = [this, recordId = record->recordId, shouldAudition]
        {
            library.noteRecordUsed (recordId, shouldAudition, juce::Time::currentTimeMillis());
            saveLibrary();
        };

        if (record->type == "rack")
        {
            if (shouldAudition)
            {
                emitError ("Preset audition plays presets, not whole racks.");
                return;
            }
            noteUsed();
            loadRackRecord (*record);
            return;
        }

        // A chain lands on a part like a preset does — same target resolution below — but it
        // brings the MIDI modules and the inserts with it, which is the whole point.

        // Resolve the target part per §18.6.7: focused, replace a named part, or add new.
        const auto action = payload.getProperty ("action", "focused").toString();
        bool effectPreset = false;
        {
            const std::scoped_lock lock (catalogLock);
            if (const auto* plugin = findClass (record->targetCeId))
                effectPreset = record->type == "preset" && ! plugin->isInstrument;
        }
        const auto placement = payload["placement"];
        if (! placement.isVoid() && (action != "add" || effectPreset || record->type != "preset" || ! validRackPlacement (placement)))
        { emitError ("The rack zones changed. Drop the sound again."); return; }
        if (effectPreset)
        {
            const auto target = payload.getProperty ("partId", rack.getPerformance().focusedPartId).toString();
            loadEffectPresetRecord (*record, target, action == "add",
                shouldAudition ? std::function<void()> ([this, target] { startPresetAudition (target); })
                               : std::function<void()>());
            return;
        }
        juce::String partId;
        if (action == "add")
            partId = rack.addPart();
        else if (action == "replace")
            partId = payload.getProperty ("partId", {}).toString();
        else
            partId = rack.getPerformance().focusedPartId;

        if (rack.getPerformance().findPart (partId) == nullptr)
        {
            emitError (action == "focused" ? "No rack part is focused."
                                           : "Unknown rack part.");
            return;
        }

        if (record->type == "chain")
        {
            if (shouldAudition)
            {
                emitError ("Preset audition plays presets; load a chain normally.");
                return;
            }
            noteUsed();
            loadChainRecord (*record, partId);
        }
        else
        {
            std::function<void()> afterLoaded;
            if (shouldAudition)
                afterLoaded = [this, partId] { startPresetAudition (partId); };
            if (! placement.isVoid())
                afterLoaded = [this, partId, placement] { applyRackPlacement (partId, placement); };
            noteUsed();
            loadPresetRecord (*record, partId, std::move (afterLoaded), action=="add");
        }
        return;
    }

    if (cmd == "learnKeyChord")
    {
        // The chorder's capture, one arm per chord: tap the key that should carry it,
        // play the chord, done — grouped by "pressed together until released together",
        // heard through the same observer the other learns use. The chord joins the
        // module's set and the key is mapped to it.
        const auto partId = payload.getProperty ("partId", {}).toString();
        if (rack.getPerformance().findPart (partId) == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }
        chordLearn = {};
        chordLearn.armed = true;
        chordLearn.partId = partId;
        chordLearn.slotId = payload.getProperty ("slotId", {}).toString();
        {
            const std::scoped_lock lock (midiActivityLock);
            pendingChordNotes.clear();
        }
        chordLearnListening.store (true);
        emitChordLearn (true, "key", -1, 0);
        return;
    }

    if (cmd == "cancelKeyChordLearn")
    {
        chordLearn = {};
        chordLearnListening.store (false);
        emitChordLearn (false, "cancelled", -1, 0);
        return;
    }

    if (cmd == "saveModulePreset" || cmd == "removeModulePreset")
    {
        // A module's settings saved by name, per module type, beside the catalogue: a strum
        // you like is a strum you like in every rack.
        const auto type = perf::MidiSlot::canonicalType (payload.getProperty ("type", {}).toString());
        const auto name = payload.getProperty ("name", {}).toString().trim().substring (0, 80);
        if (! perf::MidiSlot::types().contains (type) || name.isEmpty())
        {
            emitError ("A module preset needs a module type and a name.");
            return;
        }
        if (options.dataDirectory == juce::File())
        {
            emitError ("Module presets need a data folder, and this host has none.");
            return;
        }
        const auto saved = updateSharedJsonObject (modulePresetsFile(), [&] (juce::DynamicObject& root)
        {
            juce::Array<juce::var> kept;
            if (const auto* list = root.getProperty ("presets").getArray())
                for (const auto& preset : *list)
                    if (preset.getProperty ("type", {}).toString() != type
                        || preset.getProperty ("name", {}).toString() != name)
                        kept.add (preset);
            if (cmd == "saveModulePreset")
            {
                auto* preset = new juce::DynamicObject();
                preset->setProperty ("type", type);
                preset->setProperty ("name", name);
                preset->setProperty ("settings", payload.getProperty ("settings", {}));
                kept.add (juce::var (preset));
            }
            root.setProperty ("presets", kept);
        });
        modulePresetsLoaded = false;
        if (! saved)
        {
            emitError ("Could not write the module presets file.");
            return;
        }
        emitState();
        return;
    }

    if (cmd == "setPartKey")
    {
        // The part's song key. Every module that follows it hears the change at once; the
        // ones with a key of their own keep theirs.
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }
        const auto scale = payload.getProperty ("scale", part->keyScale).toString();
        if (! perf::scaleNames().contains (scale))
        {
            emitError ("Unknown scale: " + scale);
            return;
        }
        rack.setPartKey (partId, (int) payload.getProperty ("root", part->keyRoot), scale);
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "saveResponseProfile" || cmd == "removeResponseProfile")
    {
        // A keyboard's velocity/expression calibration, kept by name beside the catalogue.
        // Saving replaces a profile of the same name; the port hint is what makes a new
        // Velocity module start from it when that keyboard is connected.
        const auto name = payload.getProperty ("name", {}).toString().trim().substring (0, 80);
        if (name.isEmpty())
        {
            emitError ("A response profile needs a name.");
            return;
        }
        if (options.dataDirectory == juce::File())
        {
            emitError ("Response profiles need a data folder, and this host has none.");
            return;
        }
        const auto saved = updateSharedJsonObject (responseProfilesFile(), [&] (juce::DynamicObject& root)
        {
            juce::Array<juce::var> kept;
            if (const auto* list = root.getProperty ("profiles").getArray())
                for (const auto& profile : *list)
                    if (profile.getProperty ("name", {}).toString() != name)
                        kept.add (profile);
            if (cmd == "saveResponseProfile")
            {
                auto* profile = new juce::DynamicObject();
                profile->setProperty ("name", name);
                profile->setProperty ("portHint", payload.getProperty ("portHint", {}).toString().trim().substring (0, 80));
                // Only the calibration travels: which keyboard it is, not what this part does
                // with it (fixed velocity and the final scale stay per part).
                for (const auto* key : { "velocityCurve", "velocityCurveValues", "velocityInputMin",
                                         "velocityInputMax", "velocityOutputMin", "velocityOutputMax",
                                         "expressionSource", "expressionCc", "expressionCurve",
                                         "expressionCurveValues", "expressionInputMin", "expressionInputMax",
                                         "expressionOutputMin", "expressionOutputMax" })
                    if (payload.getDynamicObject() != nullptr && payload.getDynamicObject()->hasProperty (key))
                        profile->setProperty (key, payload[key]);
                kept.add (juce::var (profile));
            }
            root.setProperty ("profiles", kept);
        });
        responseProfilesLoaded = false;
        responseProfilePortsAt = 0;
        if (! saved)
        {
            emitError ("Could not write the response profiles file.");
            return;
        }
        emitState();
        return;
    }

    if (cmd == "chordPad" || cmd == "chordStep")
    {
        // Playing, not editing: a pad of a Chords module struck (velocity 0 lets it go), or
        // its progression moved. Nothing is saved; the readout follows on the next drain.
        const auto partId = payload.getProperty ("partId", {}).toString();
        const auto slotId = payload.getProperty ("slotId", {}).toString();
        if (rack.getPerformance().findPart (partId) == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }
        const auto* fields = payload.getDynamicObject();
        if (cmd == "chordPad")
            rack.triggerChordPad (partId, slotId, (int) payload.getProperty ("pad", 0),
                                  (int) payload.getProperty ("velocity", 100));
        else if (fields != nullptr && fields->hasProperty ("step"))
            rack.moveChordProgression (partId, slotId, (int) payload.getProperty ("step", 0), true);
        else
            rack.moveChordProgression (partId, slotId, (int) payload.getProperty ("delta", 1), false);
        return;
    }

    if (cmd == "clearKeyChord")
    {
        const auto partId = payload.getProperty ("partId", {}).toString();
        auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }
        const auto key = (int) payload.getProperty ("key", -1);
        // The key forgets its chord; the chord stays in the set for other keys and pads.
        editChordModule (partId, payload.getProperty ("slotId", {}).toString(),
                         [key] (perf::MidiFxSettings& fx) { fx.mapKey (key, -1); return true; });
        savePerformance();
        emitState();
        return;
    }

    if (cmd == "walkPartPreset")
    {
        // Prev/next preset on a part, VIP's front-panel walk: every library preset for the
        // part's plug-in class, in one predictable order — the factory program list by its
        // own indexes, then vendor .vstpreset files by name, then captured user state by
        // name — wrapping at the ends. The cursor is wherever the last preset load landed,
        // whichever source it came from.
        ensureLibrary();
        auto partId = payload.getProperty ("partId", {}).toString();
        if (partId.isEmpty())
            partId = rack.getPerformance().focusedPartId;

        const auto* part = rack.getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return;
        }
        if (part->pluginCeId.isEmpty() && ! part->hardware)
        {
            emitError ("Load an instrument on this part first — presets walk what is loaded.");
            return;
        }

        // A hardware part walks the patches captured from the same synth — the front-panel
        // prev/next VIP had for plug-ins, on a box that never had a preset browser at all.
        const auto candidates = orderedPartPresets (*part);

        if (candidates.isEmpty())
        {
            emitError (part->hardware
                         ? "No patches in the library for " + hardwareInstrumentName (*part)
                             + " — capture one from the synth and save it."
                         : "No presets in the library for " + part->pluginName
                             + " — its factory sounds may only live in its own browser.");
            return;
        }

        const auto delta = (int) payload.getProperty ("delta", 1) < 0 ? -1 : 1;
        int position = -1;
        for (int i = 0; i < candidates.size(); ++i)
            if (candidates[i]->recordId == part->lastPresetRecordId)
                { position = i; break; }

        // No cursor yet (or its record is gone): next starts at the top, prev at the end.
        const auto next = position < 0
                            ? (delta > 0 ? 0 : candidates.size() - 1)
                            : (position + delta + candidates.size()) % candidates.size();

        std::function<void()> afterLoaded;
        if (rack.getPerformance().presetAudition.enabled)
            afterLoaded = [this, partId] { startPresetAudition (partId); };
        loadPresetRecord (*candidates[next], partId, std::move (afterLoaded));
        return;
    }

    emitError ("Unknown instrument-host command: " + cmd);
}

juce::Array<const LibraryRecord*> InstrumentHostService::orderedPartPresets (const RackPart& part)
{
    const auto target = part.hardware ? hardwarePatchTarget (part) : part.pluginCeId;
    juce::Array<const LibraryRecord*> candidates;
    for (const auto& record : library.allRecords())
        if (record.type == "preset" && ! record.missing
            && record.targetCeId == target
            && (record.sourceType == "hardwarePatch") == part.hardware)
            candidates.add (&record);

    const auto rankOf = [] (const LibraryRecord& r)
    { return r.sourceType == "programList" ? 0 : isVendorPresetSource (r.sourceType) ? 1 : 2; };
    const auto indexOf = [] (const LibraryRecord& r)
    { return r.sourceLocator.fromLastOccurrenceOf ("/", false, false).getIntValue(); };
    std::sort (candidates.begin(), candidates.end(),
               [&] (const LibraryRecord* a, const LibraryRecord* b)
               {
                   if (rankOf (*a) != rankOf (*b)) return rankOf (*a) < rankOf (*b);
                   if (rankOf (*a) == 0 && indexOf (*a) != indexOf (*b))
                       return indexOf (*a) < indexOf (*b);
                   const auto byName = a->name.compareIgnoreCase (b->name);
                   if (byName != 0) return byName < 0;
                   return a->recordId < b->recordId;
               });
    return candidates;
}

std::vector<InstrumentHostService::SurfacePreset> InstrumentHostService::surfacePartPresets (const juce::String& partId)
{
    ensureLibrary();
    std::vector<SurfacePreset> result;
    if (const auto* part = rack.getPerformance().findPart (partId))
        for (const auto* record : orderedPartPresets (*part))
            if (! record->hidden)
            {
                SurfacePreset sound { record->recordId, record->name, {}, {}, {} };
                if (juce::File::isAbsolutePath (record->sourceLocator))
                    sound.folder = juce::File (record->sourceLocator).getParentDirectory().getFileName();
                if (record->sourceType == "h2p")
                {
                    auto& groups = surfaceH2pGroups[record->recordId];
                    if (groups.fingerprint != record->fingerprint || groups.fingerprint.isEmpty())
                    {
                        groups = {};
                        juce::FileInputStream input { juce::File (record->sourceLocator) };
                        juce::MemoryBlock header;
                        if (input.openedOk()) input.readIntoMemoryBlock (header, 16384);
                        const auto text = header.toString();
                        if (text.trimStart().startsWith ("/*@Meta") && text.contains ("*/"))
                        {
                            const auto lines = juce::StringArray::fromLines (text.upToFirstOccurrenceOf ("*/", false, false));
                            for (int i = 1; i < lines.size(); ++i)
                            {
                                const auto value = lines[i].trim().unquoted().trim();
                                if (lines[i - 1].trim() == "Bank:") groups.bank = value;
                                if (lines[i - 1].trim() != "Categories:") continue;
                                for (const auto& tag : juce::StringArray::fromTokens (value, ",", ""))
                                {
                                    auto levels = juce::StringArray::fromTokens (tag, ":", "");
                                    levels.trim();
                                    levels.removeEmptyStrings();
                                    if (! levels.isEmpty()) groups.categories.push_back (levels);
                                }
                            }
                        }
                        if (input.openedOk()) groups.fingerprint = record->fingerprint;
                    }
                    sound.bank = groups.bank;
                    sound.categories = groups.categories;
                }
                else if (record->category.isNotEmpty() && record->category != sound.folder)
                    sound.categories.push_back ({ record->category });
                result.push_back (std::move (sound));
            }
    return result;
}

void InstrumentHostService::loadSurfacePartPreset (const juce::String& partId, const juce::String& recordId)
{
    const auto* part = rack.getPerformance().findPart (partId);
    const auto* record = library.find (recordId);
    if (! part || ! record || record->type != "preset" || record->hidden || record->missing
        || record->targetCeId != (part->hardware ? hardwarePatchTarget (*part) : part->pluginCeId)
        || (record->sourceType == "hardwarePatch") != part->hardware)
        return;
    auto* cmd = new juce::DynamicObject();
    cmd->setProperty ("cmd", "loadLibraryRecord");
    cmd->setProperty ("action", "replace");
    cmd->setProperty ("partId", partId);
    cmd->setProperty ("recordId", recordId);
    handleCommand (juce::var (cmd));
}

void InstrumentHostService::restoreSession()
{
    restoreSessionImpl (true);
}

void InstrumentHostService::restoreSessionImpl (bool includePerformance)
{
    if (sessionRestored)
        return;
    sessionRestored = true;

    options.dataDirectory.createDirectory();

    // §17.3, before anything else touches disk: consume the risky-operation marker and, when
    // one was there, preserve the session that was live. The first save of this run would
    // otherwise overwrite the only copy of the state that produced the crash.
    if (recovery != nullptr)
        recovery->consumeAtStartup (performanceFile());

    {
        const std::scoped_lock lock (catalogLock);
        if (! catalog.loadFrom (catalogFile()))
            emitError ("The plug-in catalogue could not be read and was left untouched. "
                       "Scan results will not be saved until that file is repaired.");

        // Safe startup, active side (§17.1, §18.3.3): a leftover ACTIVE marker names the plug-in
        // that was live when the process died. Stage 7 recorded it as evidence for the
        // isolation decision §18.9.8 gates. Recording is not enough on its own — a module
        // counted and then loaded again on the very next start is a crash loop with a log
        // file attached — so the incident also makes the module a SUSPECT, and a suspect does
        // not load until somebody vouches for it. The evidence log is untouched by this: the
        // count is what a decision about isolation rests on, the suspect list is what keeps
        // the product startable in the meantime.
        if (activeMarker != nullptr)
        {
            const auto incident = activeMarker->consumePendingIncident();
            if (incident.modulePath.isNotEmpty())
            {
                pendingActiveIncident = incident;

                if (safeMode != nullptr)
                    safeMode->addSuspect (incident.modulePath, incident.name,
                                          "live when the last run ended abnormally",
                                          incident.count);
            }
        }

        // Safe startup: a leftover dead-man marker names the module that was on the scanner's
        // plate when something died abnormally. Quarantine it before anything loads.
        const auto suspect = PluginScannerCoordinator::pendingMarkerModule (options.dataDirectory);
        if (suspect.isNotEmpty())
        {
            catalog.recordFailure (suspect, PluginCatalog::fingerprintFor (juce::File (suspect)),
                                   "active during an abnormal termination", true);
            PluginScannerCoordinator::markerFile (options.dataDirectory).deleteFile();
            saveCatalog();
        }
    }

    if (scanPathsFile().existsAsFile())
    {
        const auto parsed = juce::JSON::parse (scanPathsFile().loadFileAsString());
        if (const auto* arr = parsed.getProperty ("paths", {}).getArray())
            for (const auto& p : *arr)
                userScanPaths.addIfNotAlreadyThere (p.toString());
    }

    rack.prepare (options.sampleRate, options.blockSize);

    // Which Performance boots the rack, in order of who knows best: the user's own saved
    // session (only where persistence is on — the outer VST3's session arrives through
    // restoreFromVar from the DAW's chunk, and a file read would race it); otherwise the
    // product's shipped factory rack, so a generated product opens as the rack its author
    // built rather than empty. restoreFromVar suppresses both — the chunk it carries is
    // about to replace whatever this would load.
    const auto performanceSource = [this]() -> juce::File
    {
        if (options.persistSession && performanceFile().existsAsFile())
            return performanceFile();
        if (options.factoryPerformanceFile.existsAsFile())
            return options.factoryPerformanceFile;
        return {};
    }();

    // The standalone's session file is shared by every running instance. Remember its exact
    // bytes (or its absence) before loading so a later save can detect another instance's
    // complete write rather than silently replacing it with stale state.
    if (options.persistSession)
    {
        performanceBaselineKnown = true;
        performanceBaselineExisted = performanceFile().existsAsFile();
        performanceBaselineText = performanceBaselineExisted
                                    ? performanceFile().loadFileAsString() : juce::String();
    }

    if (includePerformance && performanceSource != juce::File())
    {
        // Named, so a crash inside a vendor's setStateInformation says "restoring the session"
        // rather than leaving the next start to guess (§17.3 step 3).
        const SessionRecovery::ScopedOperation operation (recovery.get(), "restoreSession",
                                                          performanceSource.getFileName());

        const auto sourceText = performanceSource == performanceFile()
                                  ? performanceBaselineText : performanceSource.loadFileAsString();
        Performance restored;
        const auto document = juce::JSON::parse (sourceText);
        if (Performance::fromVar (document, restored))
        {
            if (options.confirmRackChangesOnClose)
                openingRackDocument = document;
            applyPerformance (std::move (restored));
        }
        else
        {
            if (performanceSource == performanceFile())
                performanceSavesBlocked = true;
            emitError (performanceSource == performanceFile()
                         ? "The saved rack session could not be read. It was left untouched, "
                           "and session saves are blocked so an empty rack cannot overwrite it."
                         : "The factory rack session could not be read; starting empty.");
        }
    }

    // A product's very first start, with no session yet: the show it was built with.
    if (includePerformance && performanceSource == juce::File())
        openFirstBuiltInShow();

    if (options.confirmRackChangesOnClose)
    {
        if (! openingRackDocument.isObject())
            openingRackDocument = rack.getPerformance().toVar().clone();
        openingRackComparison = juce::JSON::toString (rack.captureState().toVar());
    }

    checkStateDigests();

    // The rig has proved itself: it restored, everything it named resolved, nothing was
    // refused and no stored state was damaged. THAT is a state worth being returned to — the
    // last saved session is the one that was live at the crash, which is exactly the state
    // under suspicion, so it cannot serve as the thing recovery goes back to.
    //
    // The run that FOLLOWS an interruption is excluded, and that is the point: it is restoring
    // the very state that was live when the last one died, and promoting it here would quietly
    // replace the offer the user is about to be shown with the thing they are being offered an
    // escape from. A later run that starts cleanly promotes it — two clean boots is evidence,
    // one is the state under suspicion loading once.
    if (recovery != nullptr && options.persistSession && performanceSource == performanceFile()
        && ! recovery->lastReport().interrupted
        && ! lastRestoreReport().degraded() && safeModeRefusals.empty()
        && stateDigestMismatches.isEmpty())
        recovery->markKnownGood (performanceFile());

    // From here on a save is somebody changing the rig, and the show hears about it.
    showTracking = true;

    if (options.enableAudio)
        startAudio();
}

void InstrumentHostService::checkStateDigests()
{
    stateDigestMismatches.clear();

    const auto checkOne = [this] (const juce::String& label, const juce::String& blob,
                                  const juce::String& storedHash)
    {
        // An empty hash is a state written before hashes existed. Unchecked, not damaged —
        // calling every pre-existing session corrupt would be a false alarm at scale.
        if (blob.isEmpty() || storedHash.isEmpty())
            return;

        if (SessionRecovery::hashState (blob) != storedHash)
            stateDigestMismatches.add (label + "'s saved state does not match the digest stored "
                                               "with it; it was kept and loaded anyway.");
    };

    const auto& performance = rack.getPerformance();

    const auto checkChain = [&checkOne] (const juce::Array<EffectSlot>& chain)
    {
        for (const auto& slot : chain)
            checkOne (slot.pluginName.isNotEmpty() ? slot.pluginName : slot.effectId,
                      slot.stateBlobBase64, slot.stateBlobHash);
    };

    for (const auto& part : performance.parts)
    {
        checkOne (part.pluginName.isNotEmpty() ? part.pluginName : part.partId,
                  part.stateBlobBase64, part.stateBlobHash);
        checkChain (part.effects);
    }

    checkChain (performance.masterEffects);
    for (const auto& chain : performance.returns)
        checkChain (chain.effects);
}

SessionRecovery::Report InstrumentHostService::recoveryReport() const
{
    return recovery != nullptr ? recovery->lastReport() : SessionRecovery::Report();
}

void InstrumentHostService::acknowledgeRecoveryReport()
{
    if (recovery != nullptr)
        recovery->acknowledgeReport();
}

bool InstrumentHostService::restoreLastKnownGood()
{
    if (recovery == nullptr)
        return false;

    const auto good = recovery->lastKnownGoodFile();
    if (! good.existsAsFile())
        return false;

    Performance restored;
    if (! Performance::fromVar (juce::JSON::parse (good.loadFileAsString()), restored))
    {
        emitError ("The last known good session could not be read.");
        return false;
    }

    {
        const SessionRecovery::ScopedOperation operation (recovery.get(), "restoreLastKnownGood",
                                                          good.getFileName());
        applyPerformance (std::move (restored));
    }

    // The rig on screen is now the recovered one, so the live session file must agree — a
    // recovery the next start silently undoes is not a recovery.
    savePerformance();
    checkStateDigests();
    return true;
}

void InstrumentHostService::applyPerformance (Performance&& performance)
{
    editorVisits.clear();
    finishSoundcheck();
    midiPickups.clear();
    if (! restoringEditHistory)
    {
        editHistory.clear();
        historyRestorationPending = false;
        historyUnloadedParts.clear();
    }
    // A document restore replaces the complete live environment. Runtime-only capture and
    // replay state must not survive it, otherwise a newly loaded rig could receive events
    // that were recorded against the previous one.
    performanceRecording = false;
    performanceRecordingTake = {};
    performanceRecordingStartSample = 0;
    performanceRecordingMidiCursor = 0;
    performanceRecordingMidi.clear();
    rack.getEngine().clearReplayMidi();
    performanceReplay = {};
    pendingSetlistRecall = {};
    failovers.clear();
    currentSurfacePageId.clear();
    requestedSurfacePageId.clear();
    requestedSurfacePageForSong = false;

    pendingScenes.clear();
    sceneMorph = {};
    pendingArrangementLaunches.clear();
    arrangementPlaying = false;
    arrangementCurrentIndex = -1;
    arrangementQueuedIndex = -1;
    arrangementItemStartPpq = 0.0;
    arrangementStopAtPpq = -1.0;
    modulationSourceValues.clear();
    midiLfoRuntimes.clear();
    midiLfoLastSentValue.clear();
    midiLfoLastSentSeconds.clear();
    lastMidiLfoActivitySeconds = 0.0;
    envelopeRuntimes.clear();
    lastEnvelopeActivitySeconds = 0.0;
    msegRuntimes.clear();
    lastMsegActivitySeconds = 0.0;
    randomModulatorRuntimes.clear();
    lastRandomModulatorActivitySeconds = 0.0;
    applyingModulation = false;
    midiLoopRecording = false;
    midiLoopOverdub = false;
    midiLoopTargetClipId = {};
    midiLoopStartSample = 0;
    midiLoopStartPhasePpq = 0.0;
    fillPedalStates.clear();
    gestureRecording = false;
    gestureReplace = false;
    gestureTruncated = false;
    gestureTargetClipId = {};
    lastGestureClipId = {};
    gestureStartSample = 0;
    gestureStartPhasePpq = 0.0;
    gesturePoints.clear();

    for (const auto& unresolved : rack.loadModel (std::move (performance)))
        if (! restoringEditHistory || ! historyUnloadedParts.contains (unresolved.partId))
            requestInstrument (unresolved.partId, unresolved.ceId);

    // The Stage 5 halves of the manifest load through their own transaction; a class that
    // fails to resolve leaves its slot unresolved-and-repairable, same as an instrument.
    const auto& model = rack.getPerformance();
    juce::Array<std::pair<juce::String, juce::String>> effectLoads;
    for (const auto& part : model.parts)
        for (const auto& slot : part.effects)
            if (slot.pluginCeId.isNotEmpty())
                effectLoads.add ({ slot.effectId, slot.pluginCeId });
    for (const auto& slot : model.masterEffects)
        if (slot.pluginCeId.isNotEmpty())
            effectLoads.add ({ slot.effectId, slot.pluginCeId });
    for (const auto& chain : model.returns)
        for (const auto& slot : chain.effects)
            if (slot.pluginCeId.isNotEmpty())
                effectLoads.add ({ slot.effectId, slot.pluginCeId });
    for (const auto& chain : model.buses)
        for (const auto& slot : chain.effects)
            if (slot.pluginCeId.isNotEmpty())
                effectLoads.add ({ slot.effectId, slot.pluginCeId });

    for (const auto& [effectId, ceId] : effectLoads)
        requestEffect (effectId, ceId);

    // The Stage 6 half: transport defaults become live, and the patterns compile so the
    // engine has something to play the moment a clip is launched.
    auto& transport = rack.getEngine().getTransport();
    transport.setTempo (model.transport.tempo);
    transport.setTimeSignature (model.transport.timeSignatureNumerator,
                                model.transport.timeSignatureDenominator);
    transport.setExternalClockEnabled (model.transport.externalClock);
    recompilePerformance();

    // Hardware parts reconnect their ports and recall their program; a port that is gone
    // shows up as the part's diagnostic, never as a silent no-op.
    juce::StringArray hardwarePartIds;
    for (const auto& part : model.parts)
        if (part.hardware)
            hardwarePartIds.add (part.partId);
    for (const auto& partId : hardwarePartIds)
    {
        openHardwareMidi (partId);
        if (! restoringEditHistory) rack.sendHardwareProgram (partId); // edit undo never transmits a hardware patch
    }

    // Total recall: a captured patch goes home, but never silently and never by default.
    // "always" is a decision the owner of that synth already made for that part; "ask" puts
    // the question to them, because the thing on the other end of that cable may not be the
    // thing that was there when the patch was captured, and transmitting a dump at it
    // uninvited can overwrite an edit buffer somebody is standing in front of.
    juce::StringArray askParts, askNames;
    for (const auto& partId : hardwarePartIds)
    {
        const auto* part = model.findPart (partId);
        if (restoringEditHistory || part == nullptr || part->hardwarePatchBase64.isEmpty())
            continue;

        if (part->hardwareRestore == "always")
            queueHardwarePatchSend (partId);
        else if (part->hardwareRestore != "never")
        {
            askParts.add (partId);
            askNames.add (part->hardwarePatchName.isNotEmpty() ? part->hardwarePatchName
                                                               : part->pluginName);
        }
    }

    if (! askParts.isEmpty() && options.emit != nullptr)
    {
        juce::Array<juce::var> asks;
        for (int i = 0; i < askParts.size(); ++i)
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("partId", askParts[i]);
            obj->setProperty ("patchName", askNames[i]);
            asks.add (juce::var (obj));
        }
        auto* payload = new juce::DynamicObject();
        payload->setProperty ("parts", asks);
        options.emit ("instrumentHostHardwarePatchPrompt", juce::var (payload));
    }

    // Virtual mixer destinations can be recalled immediately; plug-in destinations are
    // applied from attachParameters as each asynchronous instance becomes available.
    applyAllModulationRoutes();
    restartAudioIfNeeded();
    refreshSetlistPreloads();
}

void InstrumentHostService::requestInstrument (const juce::String& partId, const juce::String& ceId,
                                               std::function<void (juce::AudioProcessor&)> afterCommit,
                                               std::function<void (bool, const juce::String&)> completion,
                                               bool failoverAttempt,
                                               std::optional<juce::String> primedState, PartHistoryEdit edit)
{
    juce::String descriptionXml, refusal;
    ClassInfoForCommit info;

    // Emitting under catalogLock would deadlock — buildStatePayload takes the same lock —
    // so refusals are carried out of the block and spoken after it.
    {
        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        const auto* record = findClass (ceId, &module);

        if (record == nullptr || module == nullptr)
        {
            refusal = "Instrument not in the catalogue: " + ceId;
        }
        else if (const auto why = module->unavailableReason(); why.isNotEmpty())
        {
            // One sentence for every reason a module cannot be offered — quarantine, absence
            // and now the wrong architecture (§17.2). Three separate checks here would drift.
            refusal = "Module is " + why + ": " + module->path;
        }
        else if (const auto blocked = safeModeRefusal (module->path); blocked.isNotEmpty())
        {
            // Safe startup (§17.1, §18.3.3). Recorded per module as well as spoken, so the
            // restore report can say the part was REFUSED rather than merely missing — the
            // difference matters: one is repaired by installing something, the other by
            // clicking "load it anyway".
            refusal = record->name + " was " + blocked;
            safeModeRefusals[module->path] = blocked;
        }
        else if (const auto allowed = entitlements();
                 ! rack.partHasInstrument (partId) && loadedPartCount() >= allowed.maxLoadedParts)
        {
            // §26.2's free tier loads "one plug-in". Replacing the one already loaded is not
            // an extra plug-in and is deliberately allowed — the free edition is a product
            // somebody uses, not a demonstration they get one shot at.
            refusal = allowed.maxLoadedParts == 1
                        ? "The " + allowed.label() + " edition loads one plug-in at a time. "
                          "Replace the one already loaded, or unload it first — the keyboard, "
                          "the pages and the mappings all keep working."
                        : "The " + allowed.label() + " edition loads "
                            + juce::String (allowed.maxLoadedParts) + " plug-ins at a time.";
        }
        else
        {
            descriptionXml = record->descriptionXml;
            info = { record->ceId, module->path, record->name, record->vendor };
        }
    }

    if (refusal.isNotEmpty())
    {
        if (completion != nullptr)
            completion (false, refusal);
        emitError (refusal);
        emitState();
        return;
    }

    // A deliberate selection owns this slot from now on. Cancelling its old recovery before the
    // generation ticket is minted prevents a scheduled automatic retry from superseding what the
    // user just chose, even when both asynchronous constructors finish in the opposite order.
    if (! failoverAttempt)
        failovers.erase (partId);

    const auto generation = rack.beginLoad (partId);
    if (generation == 0)
    {
        if (completion != nullptr)
            completion (false, "Unknown rack part.");
        emitError ("Unknown rack part.");
        return;
    }

    auto preloaded = takePreloadedProcessor (partId, ceId, false);
    if (preloaded == nullptr && options.instantiate == nullptr)
    {
        if (completion != nullptr)
            completion (false, "No instrument instantiator is configured.");
        emitError ("No instrument instantiator is configured.");
        return;
    }

    if (!restoringEditHistory && edit.label.isEmpty()) editHistory.clear();
    ++historyPendingLoads;
    instrumentLoadsInFlight[partId] = generation;
    emitState();
    auto finishLoad =
        [this, aliveToken = alive, partId, generation, info, primedState = std::move (primedState),
         afterCommit = std::move (afterCommit), completion = std::move (completion), edit=std::move(edit)]
        (std::unique_ptr<juce::AudioProcessor> instrument, const juce::String& error,
         bool completedInstantiation)
        {
            if (! aliveToken->load())
                return;
            --historyPendingLoads;
            if (const auto inFlight = instrumentLoadsInFlight.find (partId);
                inFlight != instrumentLoadsInFlight.end() && inFlight->second == generation)
                instrumentLoadsInFlight.erase (inFlight);
            const auto historyLoad = restoringEditHistory || historyRestorationPending;
            const juce::ScopeGuard finishHistoryLoad { [this, historyLoad]
            {
                if (! historyLoad) return;
                editHistory.expectedModel = historyModel();
                if (historyPendingLoads == 0) historyRestorationPending = false;
                emitState();
            } };

            // Survived construction: whatever happens next is not attributable to this load.
            if (completedInstantiation && activeMarker != nullptr)
                activeMarker->clear();
            if (completedInstantiation && recovery != nullptr)
                recovery->endOperation();

            if (instrument == nullptr)
            {
                const auto message = "Could not load " + info.name
                                   + (error.isNotEmpty() ? ": " + error : juce::String());
                if (completion != nullptr)
                    completion (false, message);
                emitError (message);
                emitState();
                return;
            }

            // The replacement tears down this part's card through the rack hook; remember it
            // so the card can come straight back without disturbing the rest of the stack.
            const bool editorWasHere = editorTargetIds.contains (partId);

            const auto before=edit.label.isNotEmpty() && !historyLoad ? partHistorySnapshot(partId,edit.newPart) : juce::String();
            if (! rack.commitLoad (partId, generation, std::move (instrument),
                                   { info.ceId, info.modulePath, info.name, info.vendor },
                                   primedState))
            {
                // Superseded by a newer selection, or the part left in the meantime — the
                // rack host's ticket refused it, which is the designed outcome, not a fault.
                if (completion != nullptr)
                    completion (false, "The load was superseded before it could commit.");
                emitState();
                return;
            }

            if (afterCommit != nullptr)
                if (auto* committed = rack.getInstrument (partId))
                    afterCommit (*committed);

            // The live instrument is here, so anything standing in for it steps aside. One
            // place, because every route that loads an instrument comes through this commit.
            handOffAudition (partId);

            attachParameters (partId);
            // A plug-in that brought a program list just put sounds into the library; the
            // browser only knows if it is told, and emitState does not carry the library.
            if (ingestProgramList (partId))
                emitLibrary (libraryView);
            if (info.name.equalsIgnoreCase ("TyrellN6") && info.vendor.equalsIgnoreCase ("u-he"))
            {
                syncTyrellPresetName (partId);
                if (! checkedTyrellPresetLibrary && options.includeDefaultScanRoots)
                {
                    checkedTyrellPresetLibrary = true;
                    bool hasFiles = false;
                    for (const auto& record : library.allRecords())
                        if (record.targetCeId == info.ceId && record.sourceType == "h2p" && ! record.missing)
                        { hasFiles = true; break; }
                    if (! hasFiles) scanVstPresets();
                }
            }
            if (const auto* loadedPart = rack.getPerformance().findPart (partId);
                loadedPart != nullptr && loadedPart->microtuningEnabled
                    && rack.getPerformance().microtuning.enabled)
                sendMicrotuningToPart (partId, false);

            if (editorWasHere)
                showEditorFor (partId);

            recordPartHistory(before,edit.label+" · "+info.name);
            if (completion != nullptr)
                completion (true, {});
            savePerformance();
            emitState();
            scheduleEditorPrewarm (partId);
        };

    if (preloaded != nullptr)
    {
        finishLoad (std::move (preloaded), {}, false);
        return;
    }

    // The callback can arrive after this service is gone (an async load racing shutdown);
    // the alive token is the same pattern ValueTreeBridge documents for its update check.
    if (activeMarker != nullptr)
        activeMarker->markActive (info.modulePath, info.name);
    if (recovery != nullptr)
        recovery->beginOperation ("loadInstrument", info.name);

    options.instantiate (descriptionXml, options.sampleRate, options.blockSize,
        [finishLoad = std::move (finishLoad)]
        (std::unique_ptr<juce::AudioProcessor> instrument, const juce::String& error) mutable
        {
            finishLoad (std::move (instrument), error, true);
        });
}

void InstrumentHostService::requestEffect (
    const juce::String& effectId, const juce::String& ceId,
    std::function<void (bool, const juce::String&)> completion,
    bool failoverAttempt, juce::String historyLabel, bool newSlot)
{
    juce::String descriptionXml, refusal;
    ClassInfoForCommit info;

    {
        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        const auto* record = findClass (ceId, &module);

        if (record == nullptr || module == nullptr)
            refusal = "Effect not in the catalogue: " + ceId;
        else if (const auto why = module->unavailableReason(); why.isNotEmpty())
            refusal = "Module is " + why + ": " + module->path;
        else if (const auto blocked = safeModeRefusal (module->path); blocked.isNotEmpty())
        {
            refusal = record->name + " was " + blocked;
            safeModeRefusals[module->path] = blocked;
        }
        else
        {
            descriptionXml = record->descriptionXml;
            info = { record->ceId, module->path, record->name, record->vendor };
        }
    }

    if (refusal.isNotEmpty())
    {
        if (completion != nullptr)
            completion (false, refusal);
        emitError (refusal);
        emitState();
        return;
    }

    auto* effectSlot = rack.getPerformance().findEffect (effectId);
    if (effectSlot == nullptr)
    {
        if (completion != nullptr)
            completion (false, "Unknown effect.");
        emitError ("Unknown effect.");
        return;
    }

    if (! failoverAttempt)
        failovers.erase (effectId);

    rack.primeEffectSlot (effectId, { info.ceId, info.modulePath, info.name, info.vendor },
                          effectSlot->stateBlobBase64);

    const auto generation = rack.beginEffectLoad (effectId);
    auto preloaded = generation != 0 ? takePreloadedProcessor (effectId, ceId, true)
                                     : std::unique_ptr<juce::AudioProcessor>();
    if (generation == 0 || (preloaded == nullptr && options.instantiate == nullptr))
    {
        const auto message = generation == 0 ? juce::String ("Unknown effect.")
                                              : juce::String ("No instrument instantiator is configured.");
        if (completion != nullptr)
            completion (false, message);
        emitError (message);
        return;
    }

    if (! restoringEditHistory && historyLabel.isEmpty()) editHistory.clear();
    ++historyPendingLoads;
    emitState();
    auto finishLoad = [this, aliveToken = alive, effectId, generation, info, historyLabel, newSlot,
                       completion = std::move (completion)]
        (std::unique_ptr<juce::AudioProcessor> effect, const juce::String& error,
         bool completedInstantiation)
        {
            if (! aliveToken->load())
                return;
            --historyPendingLoads;
            const auto historyLoad = restoringEditHistory || historyRestorationPending;
            const juce::ScopeGuard finishHistoryLoad { [this, historyLoad]
            {
                if (! historyLoad) return;
                editHistory.expectedModel = historyModel();
                if (historyPendingLoads == 0) historyRestorationPending = false;
                emitState();
            } };

            if (completedInstantiation && activeMarker != nullptr)
                activeMarker->clear();
            if (completedInstantiation && recovery != nullptr)
                recovery->endOperation();

            if (effect == nullptr)
            {
                const auto message = "Could not load " + info.name
                                   + (error.isNotEmpty() ? ": " + error : juce::String());
                if (completion != nullptr)
                    completion (false, message);
                emitError (message);
                emitState();
                return;
            }

            const bool editorWasHere = editorTargetIds.contains (effectId);

            const auto before = historyLabel.isNotEmpty() && ! historyLoad
                              ? effectHistorySnapshot (effectId, newSlot) : juce::String();

            if (! rack.commitEffectLoad (effectId, generation, std::move (effect),
                                         { info.ceId, info.modulePath, info.name, info.vendor }))
            {
                if (completion != nullptr)
                    completion (false, "The load was superseded before it could commit.");
                emitState();   // superseded or the slot left — the ticket's designed refusal
                return;
            }

            attachParameters (effectId);
            if (ingestProgramList (effectId)) emitLibrary (libraryView);

            if (editorWasHere)
                showEditorForEffect (effectId);

            if (completion != nullptr)
                completion (true, {});
            recordPartHistory (before, historyLabel + " · " + info.name);
            savePerformance();
            emitState();
            scheduleEditorPrewarm (effectId);
        };

    if (preloaded != nullptr)
    {
        finishLoad (std::move (preloaded), {}, false);
        return;
    }

    if (activeMarker != nullptr)
        activeMarker->markActive (info.modulePath, info.name);
    if (recovery != nullptr)
        recovery->beginOperation ("loadEffect", info.name);

    options.instantiate (descriptionXml, options.sampleRate, options.blockSize,
        [finishLoad = std::move (finishLoad)]
        (std::unique_ptr<juce::AudioProcessor> effect, const juce::String& error) mutable
        {
            finishLoad (std::move (effect), error, true);
        });
}

juce::AudioProcessor* InstrumentHostService::targetProcessor (const juce::String& targetId) const
{
    if (auto* instrument = rack.getInstrument (targetId))
        return instrument;
    return rack.getEffect (targetId);
}

void InstrumentHostService::scheduleEditorPrewarm (const juce::String& targetId)
{
    // attachParameters and emitState can leave delayed parameter snapshots and label requests
    // behind the load callback. Give that tail time to arrive, then require the control pipe to
    // have been quiet too. A retry is cheap and avoids making ordinary setup calls report busy
    // while a vendor GUI spends roughly half a second constructing on its message thread.
    auto attempt = std::make_shared<std::function<void()>>();
    const std::weak_ptr<std::function<void()>> weakAttempt = attempt;
    *attempt = [this, aliveToken = alive, targetId, weakAttempt]
    {
        if (! aliveToken->load())
            return;
        if (prewarmWorkerEditorIfIdle (targetProcessor (targetId), 500))
            return;
        if (auto next = weakAttempt.lock())
            juce::Timer::callAfterDelay (500, [next] { (*next)(); });
    };
    juce::Timer::callAfterDelay (2500, [attempt] { (*attempt)(); });
}

juce::String InstrumentHostService::targetClassCeId (const juce::String& targetId) const
{
    if (const auto* part = rack.getPerformance().findPart (targetId))
        return part->pluginCeId;
    if (const auto* slot = rack.getPerformance().findEffect (targetId))
        return slot->pluginCeId;
    return {};
}

juce::String InstrumentHostService::targetDisplayName (const juce::String& targetId) const
{
    if (const auto* part = rack.getPerformance().findPart (targetId))
        return part->hardware ? (part->midiOutputName.isNotEmpty() ? part->midiOutputName
                                                                   : juce::String ("Hardware"))
                              : part->pluginName;
    if (const auto* slot = rack.getPerformance().findEffect (targetId))
        return slot->pluginName;
    if (rack.getPerformance().findMacro (targetId) != nullptr)
        return "Macro";
    return {};
}

void InstrumentHostService::beginEditorVisit(const juce::String& id)
{
    if(editorVisits.contains(id) || restoringEditHistory || historyRestorationPending || historyBlockedReason().isNotEmpty()) return;
    auto* processor=rack.getInstrument(id);
    if(!processor) processor=rack.getEffect(id);
    if(!processor) return;
    auto blob=rack.captureTargetBlob(id);
    if(!blob || blob->getNumBytesAsUTF8()>HostEditHistory::maxBytes) return;
    EditorVisit visit;
    visit.classId=targetClassCeId(id);
    visit.blob=std::move(*blob);
    if(const auto* part=rack.getPerformance().findPart(id))
    { visit.presetId=part->lastPresetRecordId; visit.presetName=part->lastPresetName; }
    for(auto* param:processor->getParameters()) visit.values.push_back(param->getValue());
    editorVisits.emplace(id,std::move(visit));
}

void InstrumentHostService::finishEditorVisit(const juce::String& id)
{
    if(id.isEmpty())
    {
        while(!editorVisits.empty()) finishEditorVisit(juce::String(editorVisits.begin()->first));
        return;
    }
    auto it=editorVisits.find(id);
    if(it==editorVisits.end()) return;
    auto visit=std::move(it->second);
    editorVisits.erase(it);
    if(restoringEditHistory || historyBlockedReason().isNotEmpty() || visit.classId!=targetClassCeId(id)) return;
    auto blob=rack.captureTargetBlob(id);
    if(!blob || *blob==visit.blob) return;
    auto model=rack.getPerformance();
    auto* processor=rack.getInstrument(id);
    if(auto* part=model.findPart(id))
    {
        part->stateBlobBase64=visit.blob;
        part->stateBlobHash=SessionRecovery::hashState(visit.blob);
        part->lastPresetRecordId=visit.presetId;
        part->lastPresetName=visit.presetName;
    }
    else if(auto* fx=model.findEffect(id))
    {
        fx->stateBlobBase64=visit.blob;
        fx->stateBlobHash=SessionRecovery::hashState(visit.blob);
        processor=rack.getEffect(id);
    }
    if(!processor) return;
    juce::StringArray changed;
    const auto& params=processor->getParameters();
    for(int i=0;i<juce::jmin(params.size(),(int)visit.values.size());++i)
        if(std::abs(params[i]->getValue()-visit.values[i])>1.0e-6f)
            changed.add(params[i]->getName(48));
    auto label=processor->getName()+" editor";
    if(!changed.isEmpty()) label+=" · "+changed.joinIntoString(", ",0,2);
    if(changed.size()>2) label+=" and "+juce::String(changed.size()-2)+" more";
    auto state=model.toVar();
    juce::Array<juce::var> unloaded;
    for(const auto& part:model.parts)
        if(part.pluginCeId.isNotEmpty() && !rack.partHasInstrument(part.partId)) unloaded.add(part.partId);
    state.getDynamicObject()->setProperty("historyUnloadedParts",unloaded);
    state.getDynamicObject()->setProperty("historyRestoreTarget",id);
    recordPartHistory(juce::JSON::toString(state),label);
}

void InstrumentHostService::showEditorForEffect (const juce::String& effectId)
{
    auto* effect = rack.getEffect (effectId);
    const auto* slot = rack.getPerformance().findEffect (effectId);
    if (effect == nullptr || slot == nullptr)
    {
        hideEditor (effectId);
        return;
    }

    if (floatingEditorIds.contains (effectId))
    {
        floatingEditorIds.removeString (effectId);
        if (options.editorWindows.close != nullptr)
            options.editorWindows.close (effectId);
    }

    beginEditorVisit(effectId);
    editorTargetIds.addIfNotAlreadyThere (effectId);
    if (options.editorPane.show != nullptr)
        options.editorPane.show (effectId, *effect,
                                 slot->pluginName.isNotEmpty() ? slot->pluginName
                                                               : juce::String ("Effect"));
}

void InstrumentHostService::applyMacroValue (const Macro& macro)
{
    // Macro-driven layer crossfades are audio gains in the rack, not parameter bindings.
    // Publish the value even when this macro has no ordinary fan-out targets.
    rack.setLayerMacroValue (macro.macroId, macro.value);

    // The same mapped write the page slots use — every fan-out target through the central
    // parameter path, unresolved ones skipped (and shown as such in state). Mixer and send
    // addresses ride the same fan-out; "@macro" is refused at assignment, so no loops.
    for (const auto& target : macro.targets)
        if (bindingResolves (target))
            writeMappedBinding (target, macro.value);
}

void InstrumentHostService::showEditorFor (const juce::String& partId)
{
    const auto* part = rack.getPerformance().findPart (partId);
    auto* instrument = rack.getInstrument (partId);

    if (part == nullptr || instrument == nullptr)
    {
        hideEditor (partId);
        return;
    }

    // Docking a floating part moves its one editor back into the stack; its window closes first.
    if (floatingEditorIds.contains (partId))
    {
        floatingEditorIds.removeString (partId);
        if (options.editorWindows.close != nullptr)
            options.editorWindows.close (partId);
    }

    beginEditorVisit(partId);
    editorTargetIds.addIfNotAlreadyThere (partId);
    if (options.editorPane.show != nullptr)
        options.editorPane.show (partId, *instrument,
                                 part->pluginName.isNotEmpty() ? part->pluginName
                                                               : juce::String ("Instrument"));
}

void InstrumentHostService::hideEditor (const juce::String& targetId)
{
    if (targetId.isNotEmpty())
    {
        if (! editorTargetIds.contains (targetId))
            return;

        editorTargetIds.removeString (targetId);
        if (options.editorPane.close != nullptr)
            options.editorPane.close (targetId);
        return;
    }

    if (editorTargetIds.isEmpty())
        return;

    editorTargetIds.clear();
    if (options.editorPane.closeAll != nullptr)
        options.editorPane.closeAll();
}

int InstrumentHostService::neededInputChannels() const
{
    // Only a hardware part's configured audio return asks for device inputs — an editor
    // session with no hardware parts opens no input device (and trips no OS microphone
    // permission it has no use for).
    int needed = 0;
    for (const auto& part : rack.getPerformance().parts)
        if (part.hardware && part.audioReturnChannel >= 0)
            needed = juce::jmax (needed, part.audioReturnChannel
                                           + (part.audioReturnStereo ? 2 : 1));
    return needed;
}

#if JUCE_LINUX
bool InstrumentHostService::isCtrl49PlayingInput (const juce::String& name)
{
    return name == "CTRL49 MIDI 1" || name == "CTRL49 MIDI 2" || name == "CTRL49 MIDI 4";
}

void InstrumentHostService::reopenCtrl49PlayingInputs()
{
    if (! audioRunning) return;

    // ALSA tears down subscriptions on unplug. JUCE can still report the old
    // input enabled, even when the returning device gets the very same address.
    for (const auto& id : openedCtrl49Inputs)
        deviceManager.setMidiInputDeviceEnabled (id, false);
    openedCtrl49Inputs.clear();
    for (const auto& device : juce::MidiInput::getAvailableDevices())
        if (isCtrl49PlayingInput (device.name) && ! disabledCtrl49Inputs.contains (device.name))
        {
            deviceManager.setMidiInputDeviceEnabled (device.identifier, true);
            openedCtrl49Inputs.add (device.identifier);
        }
}
#endif

void InstrumentHostService::saveAudioPreferences()
{
    if (options.dataDirectory == juce::File()) return;
    auto state = deviceManager.createStateXml();
    if (! state) return;
    auto* midi = state->createNewChildElement ("HoSTageMidiPreferences");
    for (const auto& id : disabledMidiIds)
        midi->createNewChildElement ("Disabled")->setAttribute ("id", id);
   #if JUCE_LINUX
    for (const auto& name : disabledCtrl49Inputs)
        midi->createNewChildElement ("Controller")->setAttribute ("name", name);
   #endif
    options.dataDirectory.createDirectory();
    if (! writeTextAtomically (options.dataDirectory.getChildFile ("audio-devices.xml"), state->toString()))
        emitError ("Could not save Audio & MIDI settings.");
}

void InstrumentHostService::startAudio()
{
    const auto file = options.dataDirectory.getChildFile ("audio-devices.xml");
    auto settings = options.dataDirectory != juce::File() && file.existsAsFile()
                  ? juce::parseXML (file) : nullptr;
    if (settings)
        if (auto* midi = settings->getChildByName ("HoSTageMidiPreferences"))
        {
            disabledMidiIds.clear();
            for (const auto* item : midi->getChildWithTagNameIterator ("Disabled"))
                disabledMidiIds.addIfNotAlreadyThere (item->getStringAttribute ("id"));
           #if JUCE_LINUX
            disabledCtrl49Inputs.clear();
            for (const auto* item : midi->getChildWithTagNameIterator ("Controller"))
                disabledCtrl49Inputs.addIfNotAlreadyThere (item->getStringAttribute ("name"));
           #endif
            settings->removeChildElement (midi, true);
        }
    const auto error = deviceManager.initialise (neededInputChannels(), 2, settings.get(), true);

    // The graph must know the real device shape before the wiring against the input node is
    // rebuilt — prepare runs the rewire.
    if (auto* device = deviceManager.getCurrentAudioDevice())
        rack.prepare (device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples(),
                      device->getActiveInputChannels().countNumberOfSetBits());

    player.setProcessor (&rack.getGraph());
    deviceManager.addAudioCallback (&player);
    deviceManager.addMidiInputDeviceCallback ({}, &playerGate);
    deviceManager.addMidiInputDeviceCallback ({}, &midiObserver);
    for (const auto& input : juce::MidiInput::getAvailableDevices())
    {
       #if JUCE_LINUX
        // The surface broker reads the VIP controls and screen replies on USB cable 2.
        if (input.name == "CTRL49 MIDI 3" || disabledCtrl49Inputs.contains (input.name))
            continue;
        if (isCtrl49PlayingInput (input.name)) openedCtrl49Inputs.addIfNotAlreadyThere (input.identifier);
       #endif
        deviceManager.setMidiInputDeviceEnabled (input.identifier, ! disabledMidiIds.contains (input.identifier));
    }

    audioRunning = true;

    if (error.isNotEmpty())
        emitError ("Audio device: " + error);
}

void InstrumentHostService::restartAudioIfNeeded()
{
    if (! audioRunning)
        return;

    auto* device = deviceManager.getCurrentAudioDevice();
    const auto have = device != nullptr ? device->getActiveInputChannels().countNumberOfSetBits() : 0;
    if (neededInputChannels() > have)
    {
        stopAudio();
        startAudio();
    }
}

void InstrumentHostService::emitAudioDevices()
{
    juce::Array<juce::var> outputs, inputs, types, rates, buffers;
    for (auto* type : deviceManager.getAvailableDeviceTypes()) types.add (type->getTypeName());
    if (auto* type = deviceManager.getCurrentDeviceTypeObject())
    {
        type->scanForDevices();
        if (type->hasSeparateInputsAndOutputs())
            for (const auto& name : type->getDeviceNames (true)) inputs.add (name);
        for (const auto& name : type->getDeviceNames (false))
            outputs.add (name);
    }

    juce::Array<juce::var> midiInputs;
    for (const auto& input : juce::MidiInput::getAvailableDevices())
    {
        auto* device = new juce::DynamicObject();
        device->setProperty ("id", input.identifier);
        device->setProperty ("name", input.name);
        device->setProperty ("enabled", deviceManager.isMidiInputDeviceEnabled (input.identifier));
        midiInputs.add (juce::var (device));
    }

    // MIDI outputs ride the same on-demand answer: hardware parts pick their port here.
    juce::Array<juce::var> midiOutputs;
    const auto outputsNow = listMidiOutputsNow();
    for (const auto& id : outputsNow.getAllKeys())
    {
        auto* device = new juce::DynamicObject();
        device->setProperty ("id", id);
        device->setProperty ("name", outputsNow[id]);
        midiOutputs.add (juce::var (device));
    }

    auto* current = deviceManager.getCurrentAudioDevice();
    auto* obj = new juce::DynamicObject();
    if (current != nullptr)
    {
        for (auto rate : current->getAvailableSampleRates()) rates.add (rate);
        for (auto size : current->getAvailableBufferSizes()) buffers.add (size);
        obj->setProperty ("sampleRate", current->getCurrentSampleRate());
        obj->setProperty ("bufferSize", current->getCurrentBufferSizeSamples());
    }
    obj->setProperty ("deviceTypes", types);
    obj->setProperty ("deviceType", deviceManager.getCurrentAudioDeviceType());
    obj->setProperty ("sampleRates", rates);
    obj->setProperty ("bufferSizes", buffers);
    obj->setProperty ("inputs", inputs);
    obj->setProperty ("inputName", deviceManager.getAudioDeviceSetup().inputDeviceName);
    obj->setProperty ("outputs", outputs);
    obj->setProperty ("current", current != nullptr ? current->getName() : juce::String());
    obj->setProperty ("midiInputs", midiInputs);
    obj->setProperty ("midiOutputs", midiOutputs);
    // The Mackie section: whether HoSTage reads it, and which inputs it would read — so the
    // setting can say what it is about, or that nothing connected has one.
    obj->setProperty ("mackieSection", mackieSection.load());
    juce::Array<juce::var> mackiePorts;
    for (const auto& input : juce::MidiInput::getAvailableDevices())
        if (mackie::isMackiePort (input.name))
            mackiePorts.add (input.name);
    obj->setProperty ("mackiePorts", mackiePorts);
    obj->setProperty ("inputChannels", current != nullptr
                                         ? current->getActiveInputChannels().countNumberOfSetBits() : 0);

    if (options.emit != nullptr)
        options.emit ("instrumentHostAudioDevices", juce::var (obj));
}

juce::StringPairArray InstrumentHostService::listMidiOutputsNow() const
{
    if (options.listMidiOutputs != nullptr)
        return options.listMidiOutputs();

    juce::StringPairArray out;
    for (const auto& device : juce::MidiOutput::getAvailableDevices())
        out.set (device.identifier, device.name);
    return out;
}

MidiSendProcessor::Sink InstrumentHostService::openMidiOutputNow (const juce::String& deviceId,
                                                                  juce::String& errorOut) const
{
    if (options.openMidiOutput != nullptr)
        return options.openMidiOutput (deviceId, errorOut);

    auto device = juce::MidiOutput::openDevice (deviceId);
    if (device == nullptr)
    {
        errorOut = "Cannot open MIDI output.";
        return {};
    }

    // sendMessageNow from the audio thread is the pragmatic choice for a live rig's note
    // traffic — MIDI ports drain far faster than a block lasts; the shared_ptr keeps the
    // device alive as long as any sender still holds the sink.
    std::shared_ptr<juce::MidiOutput> shared (std::move (device));
    return [shared] (const juce::MidiBuffer& messages)
    {
        for (const auto metadata : messages)
            shared->sendMessageNow (metadata.getMessage());
    };
}

void InstrumentHostService::openHardwareMidi (const juce::String& partId)
{
    const auto* part = rack.getPerformance().findPart (partId);
    if (part == nullptr || ! part->hardware)
        return;

    hardwareMidiErrors.erase (partId);
    if (part->midiOutputId.isEmpty())
    {
        rack.setHardwareMidiSink (partId, {});
        return;   // not configured yet — nothing to fail
    }

    juce::String error;
    auto sink = openMidiOutputNow (part->midiOutputId, error);
    if (sink == nullptr)
    {
        rack.setHardwareMidiSink (partId, {});
        hardwareMidiErrors[partId] = (error.isNotEmpty() ? error : juce::String ("Cannot open MIDI output."))
                                       + (part->midiOutputName.isNotEmpty()
                                            ? " (" + part->midiOutputName + ")" : juce::String());
        return;
    }

    rack.setHardwareMidiSink (partId, std::move (sink));
    if (part->microtuningEnabled && rack.getPerformance().microtuning.enabled)
        sendMicrotuningToPart (partId, false);
}

bool InstrumentHostService::sendMicrotuningToPart (const juce::String& partId, bool reportError)
{
    const auto& performance = rack.getPerformance();
    const auto* part = performance.findPart (partId);
    juce::String refusal;

    if (part == nullptr)
        refusal = "Unknown rack part.";
    else if (! performance.microtuning.enabled || ! performance.microtuning.hasUsableScale())
        refusal = "No usable microtuning is enabled.";
    else if (! part->microtuningEnabled)
        refusal = "Microtuning is not enabled for that part.";
    else if (part->hardware && part->midiOutputId.isEmpty())
        refusal = "Choose a MIDI output before sending this tuning.";
    else if (part->hardware && hardwareMidiErrors.find (partId) != hardwareMidiErrors.end())
        refusal = "The part's MIDI output is not available.";
    else if (! part->hardware && ! rack.partHasInstrument (partId))
        refusal = "Load an instrument before sending this tuning.";

    if (refusal.isEmpty())
    {
        juce::MidiBuffer buffer;
        int sampleOffset = 0;
        for (const auto& message : perf::mtsSingleNoteTuningMessages (performance.microtuning))
            buffer.addEvent (message, sampleOffset++);

        if (! rack.sendPartMidi (partId, buffer))
            refusal = "The tuning could not be delivered to that part.";
    }

    if (refusal.isEmpty())
    {
        microtuningErrors.erase (partId);
        return true;
    }

    microtuningErrors[partId] = refusal;
    if (reportError)
        emitError (refusal);
    return false;
}

void InstrumentHostService::sendMicrotuningToEnabledParts()
{
    for (const auto& part : rack.getPerformance().parts)
        if (part.microtuningEnabled)
            sendMicrotuningToPart (part.partId, false);
}

void InstrumentHostService::stopAudio()
{
    stopPresetAudition();
    if (! audioRunning)
        return;

    deviceManager.removeMidiInputDeviceCallback ({}, &midiObserver);
    deviceManager.removeMidiInputDeviceCallback ({}, &playerGate);
    deviceManager.removeAudioCallback (&player);
    player.setProcessor (nullptr);
    audioRunning = false;
}

void InstrumentHostService::ensureHostProject()
{
    if (hostProjectLoaded)
        return;
    hostProjectLoaded = true;

    options.dataDirectory.createDirectory();
    hostProject = juce::JSON::parse (hostProjectFile().loadFileAsString());

    auto* project = hostProject.getDynamicObject();
    if (project == nullptr)
    {
        hostProject = juce::var (new juce::DynamicObject());
        project = hostProject.getDynamicObject();
    }

    // Fill only what is absent, so a manifest from a newer build keeps its extra fields. The
    // appId is the one field minted rather than defaulted — a fresh GUID per project, then
    // pinned in the file forever (see setHostProject for why it is not writable).
    bool changed = false;
    const auto fillString = [&] (const char* key, const juce::String& fallback)
    {
        if (! project->hasProperty (key) || project->getProperty (key).toString().isEmpty())
        {
            project->setProperty (key, fallback);
            changed = true;
        }
    };
    fillString ("productName", "My Instrument Rack");
    fillString ("version", "1.0.0");
    if (! project->hasProperty ("publisher"))     { project->setProperty ("publisher", "");           changed = true; }
    if (! project->hasProperty ("appId"))
    {
        project->setProperty ("appId", juce::Uuid().toDashedString().toUpperCase());
        changed = true;
    }
    for (const auto* key : { "includeStandalone", "includeVst3" })
        if (! project->hasProperty (key))         { project->setProperty (key, true);                 changed = true; }

    // A setlist item's notes are "what the player needs to read on stage" — somebody's own
    // words, and the only personal free text anywhere in a Performance. The authored rack ships
    // inside every built product, so without this they would go to whoever gets the installer.
    // Defaulted OFF, because a surprise is worse than a missing option: a build that quietly
    // published your notes cannot be taken back, and one that left them out can be rebuilt.
    if (! project->hasProperty ("includeStageNotes")) { project->setProperty ("includeStageNotes", false); changed = true; }

    if (changed)
    {
        const auto defaults = hostProject;
        const auto saved = updateSharedJsonObject (hostProjectFile(), [&] (juce::DynamicObject& latest)
        {
            const auto* source = defaults.getDynamicObject();
            if (source == nullptr) return;
            for (const auto& property : source->getProperties())
                if (! latest.hasProperty (property.name)
                     || (property.value.isString()
                          && latest.getProperty (property.name).toString().isEmpty()))
                    latest.setProperty (property.name, property.value);
        });
        if (saved)
            hostProject = juce::JSON::parse (hostProjectFile().loadFileAsString());
        else
            emitError ("Could not initialise the Host Project manifest. The existing file was "
                       "left untouched.");
    }
}

void InstrumentHostService::emitHostProject()
{
    if (options.emit != nullptr)
        options.emit ("instrumentHostProject", hostProject);
}

void InstrumentHostService::prepareRuntime (double sampleRate, int blockSize, int numInputChannels)
{
    options.sampleRate = sampleRate;
    options.blockSize = blockSize;
    rack.prepare (sampleRate, blockSize, numInputChannels);
}

void InstrumentHostService::releaseRuntime()
{
    rack.release();
}

juce::var InstrumentHostService::captureStateVar()
{
    // The SAME Runtime State the standalone's session file holds — §18.9.4 forbids a DAW-only
    // Performance format — with the package identity added as extra root properties that an
    // older parser simply ignores.
    auto state = rack.captureState().toVar();

    const_cast<InstrumentHostService*> (this)->ensureHostProject();
    if (auto* root = state.getDynamicObject())
    {
        const auto identity = packageIdentity();
        for (const auto* key : { "packageId", "packageName", "packageVersion" })
            root->setProperty (key, identity.getProperty (key, {}));
    }

    return state;
}

juce::String InstrumentHostService::historyModel() const
{
    auto model = rack.getPerformance().toVar();
    model.getDynamicObject()->removeProperty ("focusedPartId");
    stripHistoryRuntime (model);
    juce::Array<juce::var> unloaded;
    for (const auto& part : rack.getPerformance().parts)
        if (part.pluginCeId.isNotEmpty() && ! rack.partHasInstrument (part.partId)) unloaded.add (part.partId);
    model.getDynamicObject()->setProperty ("historyUnloadedParts", unloaded);
    return juce::JSON::toString (model);
}

juce::String InstrumentHostService::historySnapshot (bool capturePluginState)
{
    auto snapshot = (capturePluginState ? rack.captureState() : rack.getPerformance()).toVar();
    juce::Array<juce::var> unloaded;
    for (const auto& part : rack.getPerformance().parts)
        if (part.pluginCeId.isNotEmpty() && ! rack.partHasInstrument (part.partId)) unloaded.add (part.partId);
    snapshot.getDynamicObject()->setProperty ("historyUnloadedParts", unloaded);
    return juce::JSON::toString (snapshot);
}

bool InstrumentHostService::validRackPlacement (const juce::var& plan, const juce::String& targetId) const
{
    if (plan.isVoid()) return true;
    if (plan.hasProperty ("beforePartId"))
        return rack.getPerformance().findPart (plan["beforePartId"].toString()) != nullptr;
    const auto validRange = [] (const juce::var& value)
    {
        return value["low"].isInt() && value["high"].isInt()
            && (int) value["low"] >= 0 && (int) value["high"] <= 127 && (int) value["low"] <= (int) value["high"];
    };
    if (! validRange (plan) || ! plan["changes"].isArray()) return false;
    const auto& model = rack.getPerformance();
    const auto layerId = plan["layerId"].toString();
    if (layerId.isNotEmpty())
    {
        const auto* layer = model.findPart (layerId);
        return layer != nullptr && layer->midi.keyLow == (int) plan["low"]
            && layer->midi.keyHigh == (int) plan["high"] && plan["changes"].size() == 0;
    }
    juce::StringArray changed;
    for (const auto& row : *plan["changes"].getArray())
    {
        const auto id = row["id"].toString();
        const auto* part = model.findPart (id);
        if (part == nullptr || id == targetId || changed.contains (id) || ! validRange (row)
            || part->midi.keyLow != (int) row["beforeLow"] || part->midi.keyHigh != (int) row["beforeHigh"])
            return false;
        const bool lower = (int) plan["low"] == 0 && (int) row["low"] == (int) plan["high"] + 1
            && (int) row["high"] == part->midi.keyHigh;
        const bool upper = (int) plan["high"] == 127 && (int) row["high"] == (int) plan["low"] - 1
            && (int) row["low"] == part->midi.keyLow;
        if (! lower && ! upper) return false;
        changed.add (id);
    }
    for (const auto& part : model.parts)
        if (part.partId != targetId && part.midi.keyHigh >= (int) plan["low"]
            && part.midi.keyLow <= (int) plan["high"] && ! changed.contains (part.partId))
            return false;
    return true;
}

void InstrumentHostService::applyRackPlacement (const juce::String& targetId, const juce::var& plan)
{
    if (plan.isVoid()) return;
    if (plan.hasProperty ("beforePartId"))
    {
        const auto index = rack.getPerformance().indexOfPart (plan["beforePartId"].toString());
        if (index >= 0) rack.movePart (targetId, index);
        return;
    }
    if (! validRackPlacement (plan, targetId))
    {
        rack.setEnabled (targetId, false);
        emitError ("The zones changed during loading. The new part is inactive. Set its range before enabling it.");
        return;
    }
    const auto setRange = [this] (const juce::String& id, const juce::var& range)
    {
        auto rules = rack.getPerformance().findPart (id)->midi;
        rules.keyLow = (int) range["low"];
        rules.keyHigh = (int) range["high"];
        rack.setMidiRules (id, rules);
    };
    for (const auto& change : *plan["changes"].getArray()) setRange (change["id"].toString(), change);
    setRange (targetId, plan);
}

juce::String InstrumentHostService::partHistorySnapshot(const juce::String& partId, bool newPart)
{
    if(restoringEditHistory || historyRestorationPending || historyBlockedReason(false).isNotEmpty()) return {};
    auto captured=rack.getPerformance();
    juce::Array<juce::var> unloaded;
    for(const auto& part:captured.parts)
        if(part.pluginCeId.isNotEmpty() && !rack.partHasInstrument(part.partId)) unloaded.add(part.partId);
    if(newPart) captured.removePart(partId);
    else if(auto* part=captured.findPart(partId); part && rack.partHasInstrument(partId))
    {
        auto blob=rack.captureTargetBlob(partId);
        if(!blob) return {};
        part->stateBlobBase64=std::move(*blob);
    }
    auto state=captured.toVar();
    state.getDynamicObject()->setProperty("historyUnloadedParts",unloaded);
    state.getDynamicObject()->setProperty("historyRestoreTarget",partId);
    return juce::JSON::toString(state);
}

juce::String InstrumentHostService::effectHistorySnapshot (const juce::String& effectId, bool newSlot)
{
    if (restoringEditHistory || historyRestorationPending || historyBlockedReason (false).isNotEmpty())
        return {};
    auto captured = rack.getPerformance();
    if (newSlot)
    {
        const auto removeSlot = [&] (juce::Array<EffectSlot>& chain)
        {
            chain.removeIf ([&] (const EffectSlot& slot) { return slot.effectId == effectId; });
        };
        removeSlot (captured.masterEffects);
        for (auto& part : captured.parts) removeSlot (part.effects);
        for (auto& bus : captured.buses) removeSlot (bus.effects);
        for (auto& chain : captured.returns) removeSlot (chain.effects);
    }
    else if (auto* slot = captured.findEffect (effectId); slot != nullptr && rack.getEffect (effectId) != nullptr)
    {
        auto blob = rack.captureTargetBlob (effectId);
        if (! blob) return {};
        slot->stateBlobBase64 = std::move (*blob);
    }

    auto state = captured.toVar();
    juce::Array<juce::var> unloaded;
    for (const auto& part : captured.parts)
        if (part.pluginCeId.isNotEmpty() && ! rack.partHasInstrument (part.partId))
            unloaded.add (part.partId);
    state.getDynamicObject()->setProperty ("historyUnloadedParts", unloaded);
    state.getDynamicObject()->setProperty ("historyRestoreTarget", effectId);
    return juce::JSON::toString (state);
}

void InstrumentHostService::recordPartHistory(juce::String snapshot,const juce::String& label)
{
    if(snapshot.isEmpty()) return;
    editHistory.record({std::move(snapshot),label,{},juce::Time::getMillisecondCounterHiRes()});
    editHistory.expectedModel=historyModel();
    emitState();
}

juce::String InstrumentHostService::historyBlockedReason(bool includePendingLoads)
{
    if (stageLocked) return "Leave Stage Lock to undo Build edits.";
    if (includePendingLoads && historyPendingLoads > 0) return "Wait for plug-in loading to finish.";
    if (rack.getEngine().getTransport().isPlaying() || rack.getEngine().getTransport().isPlayingOrPending()
        || performanceRecording || midiLoopRecording || gestureRecording
        || arrangementPlaying || performanceReplay.state != PerformanceReplayRuntime::State::idle)
        return "Stop playback and recording to undo Build edits.";
    return {};
}

void InstrumentHostService::restoreEditHistory (bool redo, int steps)
{
    if (const auto reason = historyBlockedReason(); reason.isNotEmpty()) { emitError (reason); emitState(); return; }
    if (editHistory.expectedModel.isNotEmpty() && editHistory.expectedModel != historyModel())
        editHistory.clear();
    auto& source = redo ? editHistory.redo : editHistory.undo;
    auto& destination = redo ? editHistory.undo : editHistory.redo;
    if (steps < 1 || steps > (int)source.size()) { emitState(); return; }

    // Walk the stored documents in memory and rebuild the live graph once, even for a
    // long jump. Only move the history cursor once every required snapshot has parsed.
    juce::String captureError;
    Performance current = rack.captureState(&captureError);
    if(captureError.isNotEmpty()) { emitError("Unable to capture the current rack for redo: "+captureError); return; }
    juce::StringArray unloaded;
    for (const auto& part : current.parts)
        if (part.pluginCeId.isNotEmpty() && !rack.partHasInstrument(part.partId)) unloaded.add(part.partId);
    std::vector<HostEditHistory::Entry> reverse;
    for (int i=0; i<steps; ++i)
    {
        const auto& entry=source[source.size()-1-i];
        const auto checkpoint=juce::JSON::parse(entry.state);
        Performance restored;
        if (!Performance::fromVar(checkpoint,restored))
        { emitError ("The edit checkpoint could not be read; keeping the current rack."); return; }
        auto inverse=current.toVar();
        inverse.getDynamicObject()->setProperty("historyUnloadedParts",unloaded);
        const auto target=checkpoint["historyRestoreTarget"].toString();
        if(target.isNotEmpty()) inverse.getDynamicObject()->setProperty("historyRestoreTarget",target);
        reverse.push_back({juce::JSON::toString(inverse),entry.label,{},0});
        // Keep surviving processors at their current sound, except the processor this
        // checkpoint explicitly restores after a load or vendor-editor visit.
        for (auto& part : restored.parts)
            if (const auto* live = current.findPart (part.partId); live != nullptr)
            {
                part.editorOpen = live->editorOpen;
                if (part.partId!=target && live->pluginCeId == part.pluginCeId && ! unloaded.contains (part.partId))
                {
                    part.stateBlobBase64 = live->stateBlobBase64;
                    part.stateBlobHash = SessionRecovery::hashState (part.stateBlobBase64);
                }
            }
        auto preserveEffects = [&current,&target] (juce::Array<EffectSlot>& slots)
        {
            for (auto& slot : slots)
                if (const auto* live = current.findEffect (slot.effectId); live != nullptr && slot.effectId!=target && live->pluginCeId == slot.pluginCeId)
                {
                    slot.stateBlobBase64 = live->stateBlobBase64;
                    slot.stateBlobHash = SessionRecovery::hashState (slot.stateBlobBase64);
                }
        };
        for (auto& part : restored.parts) preserveEffects (part.effects);
        preserveEffects (restored.masterEffects);
        for (auto& chain : restored.returns) preserveEffects (chain.effects);
        for (auto& bus : restored.buses) preserveEffects (bus.effects);
        unloaded.clear();
        if (const auto* ids=checkpoint["historyUnloadedParts"].getArray())
            for (const auto& id:*ids) unloaded.add(id.toString());
        current=std::move(restored);
    }
    source.resize(source.size()-steps);
    for(auto& entry:reverse) destination.push_back(std::move(entry));
    editHistory.trim();
    const juce::ScopedValueSetter<bool> restoring (restoringEditHistory, true);
    historyUnloadedParts=std::move(unloaded);
    applyPerformance (std::move (current));
    historyRestorationPending = historyPendingLoads > 0;
    editHistory.expectedModel = historyModel();
    savePerformance();
    emitState();
}

void InstrumentHostService::restoreFromVar (const juce::var& state)
{
    // The catalogue must be live before part ceIds can resolve to real instruments —
    // setStateInformation can arrive before any UI has asked getState. The performance half
    // is skipped: the chunk in hand is about to replace it, and booting the factory rack
    // first would fire instantiations whose commits the replacement then refuses.
    if (! sessionRestored)
        restoreSessionImpl (false);

    Performance restored;
    if (! Performance::fromVar (state, restored))
    {
        emitError ("The saved host state could not be read; keeping the current rack.");
        return;
    }

    // A state written by a newer schema than this build understands still loads — every field
    // it does not know is simply absent — but the fact is said out loud rather than hidden.
    if ((int) state.getProperty ("schemaVersion", 1) > Performance::currentSchemaVersion)
        emitError ("This project was saved by a newer version of "
                   + state.getProperty ("packageName", "the product").toString()
                   + "; anything it added is not in this build.");

    applyPerformance (std::move (restored));
    savePerformance();
    emitState();
}

void InstrumentHostService::attachParameters (const juce::String& partId)
{
    auto* processor = targetProcessor (partId);   // a part's instrument or an effect
    if (processor == nullptr)
        return;

    PartParameters entry;
    entry.inventory = describeParameters (*processor);
    const auto& processorParameters = processor->getParameters();
    for (const auto& descriptor : entry.inventory.descriptors)
        if (juce::isPositiveAndBelow (descriptor.index, processorParameters.size()))
            if (const auto* parameter = processorParameters[descriptor.index])
                entry.lastKnownValues[descriptor.definitionId] = parameter->getValue();
    entry.sync = std::make_unique<PartParameterSync> (partId, *processor);
    partParameters[partId] = std::move (entry);

    juce::StringArray parameterIds;
    for (const auto& route : rack.getPerformance().modulationRoutes)
        if (route.targetId == partId && ! parameterIds.contains (route.parameterId))
            parameterIds.add (route.parameterId);
    for (const auto& parameterId : parameterIds)
        applyModulationTarget (partId, parameterId);
}

juce::AudioProcessorParameter* InstrumentHostService::resolveParameter (const juce::String& partId,
                                                                        const juce::String& definitionId,
                                                                        const ParameterDescriptor** descriptorOut)
{
    const auto it = partParameters.find (partId);
    if (it == partParameters.end())
        return nullptr;

    const auto* descriptor = it->second.inventory.find (definitionId);
    if (descriptor == nullptr)
        return nullptr;

    if (descriptorOut != nullptr)
        *descriptorOut = descriptor;

    auto* processor = targetProcessor (partId);
    return processor != nullptr ? processor->getParameters()[descriptor->index] : nullptr;
}

bool InstrumentHostService::virtualParameterExists (const juce::String& targetId,
                                                    const juce::String& parameterId) const
{
    const auto& performance = rack.getPerformance();
    if (parameterId == "@macro")
        return performance.findMacro (targetId) != nullptr;

    if (performance.findPart (targetId) == nullptr)
        return false;
    if (parameterId == "@gain" || parameterId == "@pan")
        return true;
    if (parameterId == "@morph")
        return performance.findPart (targetId)->hasMorph();
    if (parameterId.startsWith ("@send:"))
        return performance.findReturn (parameterId.substring (6)) != nullptr;
    if (parameterId.startsWith ("@amount:"))
        for (const auto& slot : performance.findPart (targetId)->midiChain)
            if (slot.slotId == parameterId.substring (8))
                return perf::MidiSlot::hasAmount (slot.type);
    return false;
}

float InstrumentHostService::virtualParameterValue (const juce::String& targetId,
                                                    const juce::String& parameterId) const
{
    const auto& performance = rack.getPerformance();
    if (parameterId == "@macro")
    {
        const auto* macro = performance.findMacro (targetId);
        return macro != nullptr ? macro->value : 0.0f;
    }

    const auto* part = performance.findPart (targetId);
    if (part == nullptr)
        return 0.0f;
    if (parameterId == "@gain")
        return part->volume * 0.5f;                     // 0..2 linear → 0..1
    if (parameterId == "@pan")
        return (part->pan + 1.0f) * 0.5f;               // -1..+1 → 0..1
    if (parameterId == "@morph")
        return part->morphAmount;
    if (parameterId.startsWith ("@amount:"))
    {
        for (const auto& slot : part->midiChain)
            if (slot.slotId == parameterId.substring (8))
                return slot.amount;
        return 1.0f;
    }
    if (parameterId.startsWith ("@send:"))
    {
        const auto returnId = parameterId.substring (6);
        for (const auto& send : part->sends)
            if (send.returnId == returnId)
                return send.level * 0.5f;
    }
    return 0.0f;
}

juce::String InstrumentHostService::virtualParameterText (const juce::String& targetId,
                                                          const juce::String& parameterId) const
{
    const auto value = virtualParameterValue (targetId, parameterId);
    if (parameterId == "@macro" || parameterId.startsWith ("@amount:"))
        return juce::String (juce::roundToInt (value * 100.0f)) + "%";
    if (parameterId == "@morph")
    {
        // Read as "how far toward B": 0% is A whole, 100% is B whole.
        const auto* part = rack.getPerformance().findPart (targetId);
        const auto pct = juce::roundToInt (value * 100.0f);
        if (part == nullptr || ! part->hasMorph())
            return juce::String (pct) + "%";
        if (pct <= 0)
            return part->morphNameA;
        if (pct >= 100)
            return part->morphNameB;
        return juce::String (pct) + "% " + part->morphNameB;
    }
    if (parameterId == "@pan")
    {
        const auto pan = value * 2.0f - 1.0f;
        if (std::abs (pan) < 0.005f)
            return "C";
        return (pan < 0 ? "L" : "R") + juce::String (std::abs (pan), 2);
    }
    return juce::String (value * 2.0f, 2);              // gains and sends read linear
}

juce::String InstrumentHostService::virtualParameterName (const juce::String& targetId,
                                                          const juce::String& parameterId) const
{
    if (parameterId == "@macro")
    {
        const auto* macro = rack.getPerformance().findMacro (targetId);
        return macro != nullptr && macro->name.isNotEmpty() ? macro->name : juce::String ("Macro");
    }
    if (parameterId == "@gain")
        return "Level";
    if (parameterId == "@pan")
        return "Pan";
    if (parameterId == "@morph")
    {
        const auto* part = rack.getPerformance().findPart (targetId);
        if (part == nullptr || ! part->hasMorph())
            return "Morph";
        return "Morph " + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94 ")) + part->morphNameA + juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x94 ")) + part->morphNameB;
    }
    if (parameterId.startsWith ("@amount:"))
    {
        if (const auto* part = rack.getPerformance().findPart (targetId))
            for (const auto& slot : part->midiChain)
                if (slot.slotId == parameterId.substring (8))
                    return "Amount " + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94 ")) + slot.type.substring (0, 1).toUpperCase() + slot.type.substring (1);
        return "Amount";
    }
    if (parameterId.startsWith ("@send:"))
    {
        const auto* chain = rack.getPerformance().findReturn (parameterId.substring (6));
        return "Send " + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94 ")) + (chain != nullptr && chain->name.isNotEmpty() ? chain->name
                                                                          : juce::String ("gone"));
    }
    return parameterId;
}

float InstrumentHostService::virtualParameterDefault (const juce::String& parameterId)
{
    if (parameterId == "@gain")
        return 0.5f;    // unity
    if (parameterId == "@pan")
        return 0.5f;    // centre
    if (parameterId.startsWith ("@amount:"))
        return 1.0f;    // the module as set
    return 0.0f;        // sends, macros and morphs rest at zero (a morph at zero is A)
}

void InstrumentHostService::setVirtualParameter (const juce::String& targetId,
                                                 const juce::String& parameterId, float normalized)
{
    const auto value = juce::jlimit (0.0f, 1.0f, normalized);

    if (parameterId == "@macro")
    {
        if (auto* macro = rack.findMutableMacro (targetId))
        {
            macro->value = value;
            applyMacroValue (*macro);
            setModulationSourceValue ("macro", macro->macroId, 0, 0, value);
        }
        return;
    }

    if (parameterId == "@gain")
        rack.setVolume (targetId, value * 2.0f);
    else if (parameterId == "@pan")
        rack.setPan (targetId, value * 2.0f - 1.0f);
    else if (parameterId == "@morph")
        applyMorphAmount (targetId, value);
    else if (parameterId.startsWith ("@send:"))
        rack.setSendLevel (targetId, parameterId.substring (6), value * 2.0f);
    else if (parameterId.startsWith ("@amount:"))
        rack.setSlotAmount (targetId, parameterId.substring (8), value);
}

bool InstrumentHostService::validModulationSourceType (const juce::String& sourceType)
{
    static const juce::StringArray sourceTypes {
        "velocity", "modWheel", "expression", "channelPressure",
        "polyAftertouch", "pitchBend", "midiCc", "macro", "lfo", "envelope", "mseg",
        "random"
    };
    return sourceTypes.contains (sourceType);
}

juce::String InstrumentHostService::modulationSourceKey (const juce::String& sourceType,
                                                         const juce::String& sourceId,
                                                         int channel, int number)
{
    return sourceType + "|" + sourceId + "|" + juce::String (channel)
                      + "|" + juce::String (number);
}

bool InstrumentHostService::modulationRouteResolves (const ModulationRoute& route)
{
    if (! validModulationSourceType (route.sourceType))
        return false;

    if (route.sourceType == "macro"
        && rack.getPerformance().findMacro (route.sourceId) == nullptr)
        return false;
    if (route.sourceType == "lfo"
        && rack.getPerformance().findMidiLfo (route.sourceId) == nullptr)
        return false;
    if (route.sourceType == "envelope"
        && rack.getPerformance().findEnvelope (route.sourceId) == nullptr)
        return false;
    if (route.sourceType == "mseg"
        && rack.getPerformance().findMseg (route.sourceId) == nullptr)
        return false;
    if (route.sourceType == "random"
        && rack.getPerformance().findRandomModulator (route.sourceId) == nullptr)
        return false;
    if (route.parameterId == "@macro"
        && route.sourceType != "lfo" && route.sourceType != "envelope"
        && route.sourceType != "mseg" && route.sourceType != "random")
        return false;

    if (! isVirtualParameterId (route.parameterId)
        && route.targetCeId != targetClassCeId (route.targetId))
        return false;

    return targetParameterExists (route.targetId, route.parameterId);
}

float InstrumentHostService::modulationSourceValue (const ModulationRoute& route) const
{
    if (route.sourceType == "macro")
    {
        const auto* macro = rack.getPerformance().findMacro (route.sourceId);
        return macro != nullptr ? macro->value : 0.0f;
    }

    if (route.sourceType == "lfo")
    {
        const auto key = modulationSourceKey ("lfo", route.sourceId, 0, 0);
        if (const auto found = modulationSourceValues.find (key); found != modulationSourceValues.end())
            return found->second;
        return 0.0f;
    }

    if (route.sourceType == "envelope")
    {
        const auto key = modulationSourceKey ("envelope", route.sourceId, 0, 0);
        if (const auto found = modulationSourceValues.find (key); found != modulationSourceValues.end())
            return found->second;
        return 0.0f;
    }

    if (route.sourceType == "mseg")
    {
        const auto key = modulationSourceKey ("mseg", route.sourceId, 0, 0);
        if (const auto found = modulationSourceValues.find (key); found != modulationSourceValues.end())
            return found->second;
        return 0.0f;
    }

    if (route.sourceType == "random")
    {
        const auto key = modulationSourceKey ("random", route.sourceId, 0, 0);
        if (const auto found = modulationSourceValues.find (key); found != modulationSourceValues.end())
            return found->second;
        return 0.0f;
    }

    const auto key = modulationSourceKey (route.sourceType, {}, route.sourceChannel,
                                          route.sourceType == "midiCc" ? route.sourceNumber : 0);
    if (const auto found = modulationSourceValues.find (key); found != modulationSourceValues.end())
        return found->second;
    return route.sourceType == "pitchBend" ? 0.5f : 0.0f;
}

void InstrumentHostService::writeTargetValueRaw (const juce::String& targetId,
                                                  const juce::String& parameterId,
                                                  float value, bool wrapGesture)
{
    const auto normalized = juce::jlimit (0.0f, 1.0f, value);
    if (isVirtualParameterId (parameterId))
    {
        setVirtualParameter (targetId, parameterId, normalized);
        return;
    }

    if (auto* parameter = resolveParameter (targetId, parameterId))
    {
        parametersWrittenByUs.addIfNotAlreadyThere (parameterId);
        if (wrapGesture)
            parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (normalized);
        if (const auto found = partParameters.find (targetId); found != partParameters.end())
            found->second.lastKnownValues[parameterId] = parameter->getValue();
        if (wrapGesture)
            parameter->endChangeGesture();
    }
}

bool InstrumentHostService::updateModulationBase (const juce::String& targetId,
                                                   const juce::String& parameterId, float value)
{
    bool found = false;
    auto& routes = const_cast<Performance&> (rack.getPerformance()).modulationRoutes;
    for (auto& route : routes)
        if (route.targetId == targetId && route.parameterId == parameterId)
        {
            if (! isVirtualParameterId (parameterId)
                && route.targetCeId != targetClassCeId (targetId))
                continue;
            route.baseValue = juce::jlimit (0.0f, 1.0f, value);
            found = true;
        }
    return found;
}

void InstrumentHostService::writeTargetBaseValue (const juce::String& targetId,
                                                   const juce::String& parameterId,
                                                   float value, bool wrapGesture)
{
    if (! applyingModulation && updateModulationBase (targetId, parameterId, value))
    {
        auto* parameter = wrapGesture && ! isVirtualParameterId (parameterId)
                            ? resolveParameter (targetId, parameterId) : nullptr;
        if (parameter != nullptr)
            parameter->beginChangeGesture();
        applyModulationTarget (targetId, parameterId);
        if (parameter != nullptr)
            parameter->endChangeGesture();
        return;
    }
    writeTargetValueRaw (targetId, parameterId, value, wrapGesture);
}

void InstrumentHostService::applyModulationTarget (const juce::String& targetId,
                                                    const juce::String& parameterId)
{
    const auto& routes = rack.getPerformance().modulationRoutes;
    const ModulationRoute* baseRoute = nullptr;
    float contribution = 0.0f;
    for (const auto& route : routes)
    {
        if (route.targetId != targetId || route.parameterId != parameterId)
            continue;
        const auto destinationResolves = (isVirtualParameterId (route.parameterId)
              || route.targetCeId == targetClassCeId (route.targetId))
          && targetParameterExists (route.targetId, route.parameterId);
        if (! destinationResolves)
            continue;
        if (baseRoute == nullptr)
            baseRoute = &route;
        if (! route.enabled || ! modulationRouteResolves (route))
            continue;

        auto source = modulationSourceValue (route);
        if (route.sourceType == "pitchBend")
            source = source * 2.0f - 1.0f;
        contribution += route.amount * source;
    }

    if (baseRoute == nullptr)
        return;

    const juce::ScopedValueSetter<bool> guard (applyingModulation, true);
    writeTargetValueRaw (targetId, parameterId,
                         juce::jlimit (0.0f, 1.0f, baseRoute->baseValue + contribution));
}

void InstrumentHostService::applyAllModulationRoutes()
{
    juce::StringArray targets;
    for (const auto& route : rack.getPerformance().modulationRoutes)
    {
        const auto key = route.targetId + "\n" + route.parameterId;
        if (! targets.contains (key))
            targets.add (key);
    }
    for (const auto& key : targets)
        applyModulationTarget (key.upToFirstOccurrenceOf ("\n", false, false),
                               key.fromFirstOccurrenceOf ("\n", false, false));
}

void InstrumentHostService::setModulationSourceValue (const juce::String& sourceType,
                                                       const juce::String& sourceId,
                                                       int channel, int number, float value)
{
    const auto normalized = juce::jlimit (0.0f, 1.0f, value);
    const auto sourceNumber = sourceType == "midiCc" ? juce::jlimit (0, 127, number) : 0;
    modulationSourceValues[modulationSourceKey (sourceType, sourceId, channel, sourceNumber)] = normalized;
    if (channel != 0)
        modulationSourceValues[modulationSourceKey (sourceType, sourceId, 0, sourceNumber)] = normalized;

    juce::StringArray targets;
    for (const auto& route : rack.getPerformance().modulationRoutes)
    {
        if (route.sourceType != sourceType || route.sourceId != sourceId
            || (route.sourceChannel != 0 && route.sourceChannel != channel)
            || (sourceType == "midiCc" && route.sourceNumber != sourceNumber))
            continue;
        const auto key = route.targetId + "\n" + route.parameterId;
        if (! targets.contains (key))
            targets.add (key);
    }
    for (const auto& key : targets)
        applyModulationTarget (key.upToFirstOccurrenceOf ("\n", false, false),
                               key.fromFirstOccurrenceOf ("\n", false, false));
}

bool InstrumentHostService::validMidiLfoShape (const juce::String& shape)
{
    static const juce::StringArray shapes {
        "sine", "triangle", "sawUp", "sawDown", "square", "sampleHold"
    };
    return shapes.contains (shape);
}

bool InstrumentHostService::validMidiLfoOutputType (const juce::String& type)
{
    static const juce::StringArray types { "cc", "nrpn", "sysex" };
    return types.contains (type);
}

float InstrumentHostService::evaluateMidiLfo (const MidiLfo& lfo, MidiLfoRuntime& runtime,
                                               double nowSeconds)
{
    const auto& transport = rack.getEngine().getTransport();
    if (! runtime.initialized)
    {
        runtime.initialized = true;
        runtime.lastSeconds = nowSeconds;
    }

    const auto elapsed = juce::jlimit (0.0, 1.0, nowSeconds - runtime.lastSeconds);
    runtime.lastSeconds = nowSeconds;
    if (lfo.sync && transport.isPlaying())
    {
        const auto origin = runtime.retriggered ? runtime.syncOriginPpq : 0.0;
        runtime.cycles = (transport.getPositionPpq() - origin)
                           / juce::jmax (0.03125, lfo.syncBeats);
    }
    else
    {
        const auto cyclesPerSecond = lfo.sync
          ? transport.getTempo() / (60.0 * juce::jmax (0.03125, lfo.syncBeats))
          : juce::jmax (0.01, lfo.rateHz);
        runtime.cycles += elapsed * cyclesPerSecond;
    }

    const auto cycleWithOffset = runtime.cycles + (double) lfo.phaseOffset;
    auto phase = cycleWithOffset - std::floor (cycleWithOffset);
    if (phase < 0.0)
        phase += 1.0;
    runtime.phase = (float) phase;

    float shape = 0.0f;
    if (lfo.shape == "triangle")
        shape = (float) (1.0 - std::abs (phase * 2.0 - 1.0));
    else if (lfo.shape == "sawUp")
        shape = (float) phase;
    else if (lfo.shape == "sawDown")
        shape = (float) (1.0 - phase);
    else if (lfo.shape == "square")
        shape = phase < 0.5 ? 0.0f : 1.0f;
    else if (lfo.shape == "sampleHold")
    {
        // A stable hash of oscillator identity and cycle: seeking the DAW playhead produces
        // the same held value again instead of consuming an unrelated random stream.
        auto bits = (std::uint64_t) lfo.lfoId.hashCode64()
                  ^ ((std::uint64_t) (std::int64_t) std::floor (cycleWithOffset)
                     * UINT64_C (0x9e3779b97f4a7c15));
        bits ^= bits >> 30;
        bits *= UINT64_C (0xbf58476d1ce4e5b9);
        bits ^= bits >> 27;
        bits *= UINT64_C (0x94d049bb133111eb);
        bits ^= bits >> 31;
        shape = (float) (bits & UINT64_C (0x00ffffff)) / 16777215.0f;
    }
    else
        shape = (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * phase));

    runtime.value = juce::jlimit (0.0f, 1.0f,
                                  lfo.minimum + shape * (lfo.maximum - lfo.minimum));
    return runtime.value;
}

bool InstrumentHostService::buildMidiLfoSysEx (const juce::String& text, int value7,
                                               int value14, juce::MidiMessage& message)
{
    juce::StringArray tokens;
    tokens.addTokens (text.trim(), " ,;\t\r\n", "");
    tokens.removeEmptyStrings();
    if (tokens.size() < 3 || tokens.size() > 258)
        return false;

    std::vector<juce::uint8> bytes;
    bytes.reserve ((size_t) tokens.size());
    for (auto token : tokens)
    {
        int byte = -1;
        if (token.equalsIgnoreCase ("{value7}"))
            byte = juce::jlimit (0, 127, value7);
        else if (token.equalsIgnoreCase ("{valueMSB}"))
            byte = (juce::jlimit (0, 16383, value14) >> 7) & 0x7f;
        else if (token.equalsIgnoreCase ("{valueLSB}"))
            byte = juce::jlimit (0, 16383, value14) & 0x7f;
        else
        {
            if (token.startsWithIgnoreCase ("0x"))
                token = token.substring (2);
            if (token.isEmpty() || token.length() > 2
                || ! token.containsOnly ("0123456789abcdefABCDEF"))
                return false;
            byte = token.getHexValue32();
        }
        if (! juce::isPositiveAndBelow (byte, 256))
            return false;
        bytes.push_back ((juce::uint8) byte);
    }

    if (bytes.front() != 0xf0 || bytes.back() != 0xf7)
        return false;
    for (size_t i = 1; i + 1 < bytes.size(); ++i)
        if (bytes[i] >= 0x80)
            return false;

    message = juce::MidiMessage::createSysExMessage (bytes.data() + 1,
                                                      (int) bytes.size() - 2);
    return true;
}

void InstrumentHostService::sendMidiLfoOutputs (const MidiLfo& lfo, float value,
                                                 double nowSeconds)
{
    const auto value7 = juce::jlimit (0, 127, juce::roundToInt (value * 127.0f));
    const auto value14 = juce::jlimit (0, 16383, juce::roundToInt (value * 16383.0f));
    for (const auto& output : lfo.outputs)
    {
        if (! output.enabled)
            continue;
        const auto* part = rack.getPerformance().findPart (output.targetPartId);
        if (part == nullptr || ! part->hardware)
            continue;

        const auto sentValue = output.type == "cc" ? value7 : value14;
        const auto previous = midiLfoLastSentValue.find (output.outputId);
        if (previous != midiLfoLastSentValue.end() && previous->second == sentValue)
            continue;
        const auto minimumInterval = output.type == "sysex" ? 0.1 : 0.025;
        const auto previousTime = midiLfoLastSentSeconds.find (output.outputId);
        if (previousTime != midiLfoLastSentSeconds.end()
            && nowSeconds - previousTime->second < minimumInterval)
            continue;

        juce::MidiBuffer messages;
        if (output.type == "cc")
        {
            messages.addEvent (juce::MidiMessage::controllerEvent (
                output.channel, juce::jlimit (0, 127, output.number), value7), 0);
        }
        else if (output.type == "nrpn")
        {
            const auto number = juce::jlimit (0, 16383, output.number);
            messages.addEvent (juce::MidiMessage::controllerEvent (output.channel, 99,
                                                                    (number >> 7) & 0x7f), 0);
            messages.addEvent (juce::MidiMessage::controllerEvent (output.channel, 98,
                                                                    number & 0x7f), 0);
            messages.addEvent (juce::MidiMessage::controllerEvent (output.channel, 6,
                                                                    (value14 >> 7) & 0x7f), 0);
            messages.addEvent (juce::MidiMessage::controllerEvent (output.channel, 38,
                                                                    value14 & 0x7f), 0);
        }
        else
        {
            juce::MidiMessage sysex;
            if (! buildMidiLfoSysEx (output.sysexTemplate, value7, value14, sysex))
                continue;
            messages.addEvent (sysex, 0);
        }

        if (rack.sendHardwareMidi (output.targetPartId, messages))
        {
            midiLfoLastSentValue[output.outputId] = sentValue;
            midiLfoLastSentSeconds[output.outputId] = nowSeconds;
        }
    }
}

void InstrumentHostService::emitMidiLfoActivity()
{
    if (options.emit == nullptr)
        return;
    juce::Array<juce::var> values;
    for (const auto& lfo : rack.getPerformance().midiLfos)
    {
        const auto found = midiLfoRuntimes.find (lfo.lfoId);
        auto* item = new juce::DynamicObject();
        item->setProperty ("lfoId", lfo.lfoId);
        item->setProperty ("phase", found != midiLfoRuntimes.end() ? found->second.phase : 0.0f);
        item->setProperty ("value", found != midiLfoRuntimes.end() ? found->second.value : 0.0f);
        values.add (juce::var (item));
    }
    juce::Array<juce::var> macros;
    for (const auto& macro : rack.getPerformance().macros)
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("macroId", macro.macroId);
        item->setProperty ("value", macro.value);
        macros.add (juce::var (item));
    }
    auto* payload = new juce::DynamicObject();
    payload->setProperty ("lfos", values);
    payload->setProperty ("macros", macros);
    options.emit ("instrumentHostLfoActivity", juce::var (payload));
}

void InstrumentHostService::tickMidiLfos()
{
    const auto nowSeconds = juce::Time::getMillisecondCounterHiRes() * 0.001;
    juce::StringArray liveIds;
    for (const auto& lfo : rack.getPerformance().midiLfos)
    {
        liveIds.add (lfo.lfoId);
        auto& runtime = midiLfoRuntimes[lfo.lfoId];
        const auto value = lfo.enabled ? evaluateMidiLfo (lfo, runtime, nowSeconds) : 0.0f;
        if (! lfo.enabled)
        {
            runtime.value = 0.0f;
            runtime.lastSeconds = nowSeconds;
        }

        const auto key = modulationSourceKey ("lfo", lfo.lfoId, 0, 0);
        const auto previous = modulationSourceValues.find (key);
        if (previous == modulationSourceValues.end() || std::abs (previous->second - value) > 0.0001f)
            setModulationSourceValue ("lfo", lfo.lfoId, 0, 0, value);
        if (lfo.enabled)
            sendMidiLfoOutputs (lfo, value, nowSeconds);
    }

    for (auto it = midiLfoRuntimes.begin(); it != midiLfoRuntimes.end();)
        it = liveIds.contains (it->first) ? std::next (it) : midiLfoRuntimes.erase (it);

    if (! liveIds.isEmpty() && nowSeconds - lastMidiLfoActivitySeconds >= 0.05)
    {
        lastMidiLfoActivitySeconds = nowSeconds;
        emitMidiLfoActivity();
    }
}

float InstrumentHostService::shapeEnvelopeProgress (float progress, float curve, bool falling)
{
    const auto p = juce::jlimit (0.0f, 1.0f, progress);
    const auto exponent = std::pow (4.0f, juce::jlimit (-1.0f, 1.0f, curve));
    return falling ? 1.0f - std::pow (1.0f - p, exponent)
                   : std::pow (p, exponent);
}

const char* InstrumentHostService::envelopeStageName (EnvelopeRuntime::Stage stage)
{
    switch (stage)
    {
        case EnvelopeRuntime::Stage::attack:  return "attack";
        case EnvelopeRuntime::Stage::decay:   return "decay";
        case EnvelopeRuntime::Stage::sustain: return "sustain";
        case EnvelopeRuntime::Stage::release: return "release";
        case EnvelopeRuntime::Stage::idle:    break;
    }
    return "idle";
}

void InstrumentHostService::triggerEnvelopeAttack (const EnvelopeGenerator& envelope,
                                                    EnvelopeRuntime& runtime, float velocity)
{
    runtime.stage = EnvelopeRuntime::Stage::attack;
    runtime.stageElapsed = 0.0;
    runtime.stageStartValue = runtime.value;
    runtime.peak = juce::jlimit (0.0f, 1.0f,
        1.0f - envelope.velocityAmount
          + envelope.velocityAmount * juce::jlimit (0.0f, 1.0f, velocity));
    runtime.progress = 0.0f;
}

void InstrumentHostService::triggerEnvelopeRelease (EnvelopeRuntime& runtime)
{
    if (runtime.stage == EnvelopeRuntime::Stage::idle
        || runtime.stage == EnvelopeRuntime::Stage::release)
        return;
    runtime.stage = EnvelopeRuntime::Stage::release;
    runtime.stageElapsed = 0.0;
    runtime.stageStartValue = runtime.value;
    runtime.progress = 0.0f;
}

void InstrumentHostService::noteEnvelopeGate (int channel, int note, bool on, float velocity)
{
    const auto key = juce::jlimit (1, 16, channel) * 128 + juce::jlimit (0, 127, note);
    for (const auto& envelope : rack.getPerformance().envelopes)
    {
        if (! envelope.enabled
            || (envelope.channel != 0 && envelope.channel != channel)
            || note < envelope.noteLow || note > envelope.noteHigh)
            continue;

        auto& runtime = envelopeRuntimes[envelope.envelopeId];
        if (on)
        {
            const auto wasEmpty = runtime.heldNotes.empty();
            runtime.heldNotes.insert (key);
            if (envelope.retrigger || wasEmpty)
                triggerEnvelopeAttack (envelope, runtime, velocity);
        }
        else
        {
            runtime.heldNotes.erase (key);
            if (runtime.heldNotes.empty())
                triggerEnvelopeRelease (runtime);
        }
    }
}

float InstrumentHostService::advanceEnvelope (const EnvelopeGenerator& envelope,
                                              EnvelopeRuntime& runtime, double nowSeconds)
{
    if (! runtime.initialized)
    {
        runtime.initialized = true;
        runtime.lastSeconds = nowSeconds;
    }
    auto remaining = juce::jlimit (0.0, 1.0, nowSeconds - runtime.lastSeconds);
    runtime.lastSeconds = nowSeconds;

    // Consume the whole elapsed slice, even when a very short attack and decay both finish
    // inside one 30 Hz control tick. The loop is bounded by the four possible transitions.
    for (int transitions = 0; transitions < 5; ++transitions)
    {
        if (runtime.stage == EnvelopeRuntime::Stage::idle)
        {
            runtime.value = 0.0f;
            runtime.progress = 0.0f;
            break;
        }
        if (runtime.stage == EnvelopeRuntime::Stage::sustain)
        {
            runtime.value = runtime.peak * envelope.sustain;
            runtime.progress = 1.0f;
            break;
        }

        const auto duration = 0.001 * (runtime.stage == EnvelopeRuntime::Stage::attack
                                         ? envelope.attackMs
                                         : runtime.stage == EnvelopeRuntime::Stage::decay
                                             ? envelope.decayMs : envelope.releaseMs);
        if (duration <= 0.0)
        {
            runtime.progress = 1.0f;
        }
        else
        {
            const auto available = juce::jmax (0.0, duration - runtime.stageElapsed);
            const auto consumed = juce::jmin (remaining, available);
            runtime.stageElapsed += consumed;
            remaining -= consumed;
            runtime.progress = (float) juce::jlimit (0.0, 1.0, runtime.stageElapsed / duration);
        }

        if (runtime.stage == EnvelopeRuntime::Stage::attack)
        {
            const auto shaped = shapeEnvelopeProgress (runtime.progress, envelope.curve, false);
            runtime.value = runtime.stageStartValue
                          + (runtime.peak - runtime.stageStartValue) * shaped;
            if (runtime.progress >= 1.0f)
            {
                runtime.value = runtime.peak;
                runtime.stage = EnvelopeRuntime::Stage::decay;
                runtime.stageElapsed = 0.0;
                runtime.stageStartValue = runtime.peak;
                runtime.progress = 0.0f;
                continue;
            }
        }
        else if (runtime.stage == EnvelopeRuntime::Stage::decay)
        {
            const auto target = runtime.peak * envelope.sustain;
            const auto shaped = shapeEnvelopeProgress (runtime.progress, envelope.curve, true);
            runtime.value = runtime.stageStartValue + (target - runtime.stageStartValue) * shaped;
            if (runtime.progress >= 1.0f)
            {
                runtime.value = target;
                runtime.stage = runtime.heldNotes.empty() ? EnvelopeRuntime::Stage::release
                                                           : EnvelopeRuntime::Stage::sustain;
                runtime.stageElapsed = 0.0;
                runtime.stageStartValue = runtime.value;
                runtime.progress = 0.0f;
                continue;
            }
        }
        else
        {
            const auto shaped = shapeEnvelopeProgress (runtime.progress, envelope.curve, true);
            runtime.value = runtime.stageStartValue * (1.0f - shaped);
            if (runtime.progress >= 1.0f)
            {
                runtime.value = 0.0f;
                runtime.stage = EnvelopeRuntime::Stage::idle;
                runtime.stageElapsed = 0.0;
                runtime.progress = 0.0f;
                continue;
            }
        }
        break;
    }

    runtime.value = juce::jlimit (0.0f, 1.0f, runtime.value);
    return runtime.value;
}

void InstrumentHostService::emitEnvelopeActivity()
{
    if (options.emit == nullptr)
        return;
    juce::Array<juce::var> values;
    for (const auto& envelope : rack.getPerformance().envelopes)
    {
        const auto found = envelopeRuntimes.find (envelope.envelopeId);
        auto* item = new juce::DynamicObject();
        item->setProperty ("envelopeId", envelope.envelopeId);
        item->setProperty ("stage", found != envelopeRuntimes.end()
                                      ? envelopeStageName (found->second.stage) : "idle");
        item->setProperty ("progress", found != envelopeRuntimes.end()
                                         ? found->second.progress : 0.0f);
        item->setProperty ("value", found != envelopeRuntimes.end()
                                      ? found->second.value : 0.0f);
        item->setProperty ("gate", found != envelopeRuntimes.end()
                                     && ! found->second.heldNotes.empty());
        values.add (juce::var (item));
    }
    juce::Array<juce::var> macros;
    for (const auto& macro : rack.getPerformance().macros)
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("macroId", macro.macroId);
        item->setProperty ("value", macro.value);
        macros.add (juce::var (item));
    }
    auto* payload = new juce::DynamicObject();
    payload->setProperty ("envelopes", values);
    payload->setProperty ("macros", macros);
    options.emit ("instrumentHostEnvelopeActivity", juce::var (payload));
}

void InstrumentHostService::tickEnvelopeGenerators()
{
    const auto nowSeconds = juce::Time::getMillisecondCounterHiRes() * 0.001;
    juce::StringArray liveIds;
    for (const auto& envelope : rack.getPerformance().envelopes)
    {
        liveIds.add (envelope.envelopeId);
        auto& runtime = envelopeRuntimes[envelope.envelopeId];
        const auto value = envelope.enabled ? advanceEnvelope (envelope, runtime, nowSeconds) : 0.0f;
        if (! envelope.enabled)
        {
            runtime = {};
            runtime.lastSeconds = nowSeconds;
        }
        const auto key = modulationSourceKey ("envelope", envelope.envelopeId, 0, 0);
        const auto previous = modulationSourceValues.find (key);
        if (previous == modulationSourceValues.end() || std::abs (previous->second - value) > 0.0001f)
            setModulationSourceValue ("envelope", envelope.envelopeId, 0, 0, value);
    }

    for (auto it = envelopeRuntimes.begin(); it != envelopeRuntimes.end();)
        it = liveIds.contains (it->first) ? std::next (it) : envelopeRuntimes.erase (it);

    if (! liveIds.isEmpty() && nowSeconds - lastEnvelopeActivitySeconds >= 0.05)
    {
        lastEnvelopeActivitySeconds = nowSeconds;
        emitEnvelopeActivity();
    }
}

float InstrumentHostService::evaluateMseg (const MsegGenerator& mseg, MsegRuntime& runtime,
                                            double nowSeconds)
{
    const auto& transport = rack.getEngine().getTransport();
    if (! runtime.initialized)
    {
        runtime.initialized = true;
        runtime.lastSeconds = nowSeconds;
    }

    const auto elapsed = juce::jlimit (0.0, 1.0, nowSeconds - runtime.lastSeconds);
    runtime.lastSeconds = nowSeconds;
    if (mseg.sync && transport.isPlaying())
        runtime.cycles = transport.getPositionPpq() / juce::jmax (0.03125, mseg.syncBeats);
    else
    {
        const auto cyclesPerSecond = mseg.sync
          ? transport.getTempo() / (60.0 * juce::jmax (0.03125, mseg.syncBeats))
          : juce::jmax (0.01, mseg.rateHz);
        runtime.cycles += elapsed * cyclesPerSecond;
    }

    const auto withOffset = runtime.cycles + (double) mseg.phaseOffset;
    auto phase = withOffset - std::floor (withOffset);
    if (phase < 0.0)
        phase += 1.0;
    runtime.phase = (float) phase;

    if (mseg.points.isEmpty())
    {
        runtime.value = 0.0f;
        return runtime.value;
    }

    auto value = mseg.points.getFirst().value;
    for (int i = 1; i < mseg.points.size(); ++i)
    {
        const auto& left = mseg.points.getReference (i - 1);
        const auto& right = mseg.points.getReference (i);
        if (phase > right.position)
        {
            value = right.value;
            continue;
        }
        const auto span = right.position - left.position;
        if (span <= 0.000001f)
            value = right.value;
        else
        {
            const auto progress = juce::jlimit (0.0f, 1.0f,
                ((float) phase - left.position) / span);
            const auto exponent = std::pow (4.0f, juce::jlimit (-1.0f, 1.0f, right.curve));
            const auto shaped = std::pow (progress, exponent);
            value = left.value + (right.value - left.value) * shaped;
        }
        break;
    }
    runtime.value = juce::jlimit (0.0f, 1.0f, value);
    return runtime.value;
}

void InstrumentHostService::emitMsegActivity()
{
    if (options.emit == nullptr)
        return;
    juce::Array<juce::var> values;
    for (const auto& mseg : rack.getPerformance().msegs)
    {
        const auto found = msegRuntimes.find (mseg.msegId);
        auto* item = new juce::DynamicObject();
        item->setProperty ("msegId", mseg.msegId);
        item->setProperty ("phase", found != msegRuntimes.end() ? found->second.phase : 0.0f);
        item->setProperty ("value", found != msegRuntimes.end() ? found->second.value : 0.0f);
        values.add (juce::var (item));
    }
    juce::Array<juce::var> macros;
    for (const auto& macro : rack.getPerformance().macros)
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("macroId", macro.macroId);
        item->setProperty ("value", macro.value);
        macros.add (juce::var (item));
    }
    auto* payload = new juce::DynamicObject();
    payload->setProperty ("msegs", values);
    payload->setProperty ("macros", macros);
    options.emit ("instrumentHostMsegActivity", juce::var (payload));
}

void InstrumentHostService::tickMsegs()
{
    const auto nowSeconds = juce::Time::getMillisecondCounterHiRes() * 0.001;
    juce::StringArray liveIds;
    for (const auto& mseg : rack.getPerformance().msegs)
    {
        liveIds.add (mseg.msegId);
        auto& runtime = msegRuntimes[mseg.msegId];
        const auto value = mseg.enabled ? evaluateMseg (mseg, runtime, nowSeconds) : 0.0f;
        if (! mseg.enabled)
        {
            runtime.value = 0.0f;
            runtime.lastSeconds = nowSeconds;
        }
        const auto key = modulationSourceKey ("mseg", mseg.msegId, 0, 0);
        const auto previous = modulationSourceValues.find (key);
        if (previous == modulationSourceValues.end() || std::abs (previous->second - value) > 0.0001f)
            setModulationSourceValue ("mseg", mseg.msegId, 0, 0, value);
    }

    for (auto it = msegRuntimes.begin(); it != msegRuntimes.end();)
        it = liveIds.contains (it->first) ? std::next (it) : msegRuntimes.erase (it);

    if (! liveIds.isEmpty() && nowSeconds - lastMsegActivitySeconds >= 0.05)
    {
        lastMsegActivitySeconds = nowSeconds;
        emitMsegActivity();
    }
}

bool InstrumentHostService::validRandomModulatorMode (const juce::String& mode)
{
    static const juce::StringArray modes {
        "sampleHold", "smoothRandom", "chaos", "randomWalk"
    };
    return modes.contains (mode);
}

float InstrumentHostService::deterministicRandomUnit (int seed, std::int64_t step,
                                                       std::uint32_t salt)
{
    auto x = static_cast<std::uint32_t> (seed) ^ salt;
    x ^= static_cast<std::uint32_t> (step) * 0x9e3779b9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return static_cast<float> (x & 0x00ffffffu) / 16777215.0f;
}

float InstrumentHostService::evaluateRandomModulator (const RandomModulator& random,
                                                        RandomModulatorRuntime& runtime,
                                                        double nowSeconds)
{
    const auto& transport = rack.getEngine().getTransport();
    if (! runtime.initialized)
    {
        runtime.initialized = true;
        runtime.lastSeconds = nowSeconds;
        runtime.chaosValue = 0.05f + 0.9f * deterministicRandomUnit (
            random.seed, 0, 0x68bc21ebu);
    }

    const auto elapsed = juce::jlimit (0.0, 1.0, nowSeconds - runtime.lastSeconds);
    runtime.lastSeconds = nowSeconds;
    if (random.sync && transport.isPlaying())
        runtime.cycles = transport.getPositionPpq() / juce::jmax (0.03125, random.syncBeats);
    else
    {
        const auto decisionsPerSecond = random.sync
          ? transport.getTempo() / (60.0 * juce::jmax (0.03125, random.syncBeats))
          : juce::jmax (0.01, random.rateHz);
        runtime.cycles += elapsed * decisionsPerSecond;
    }

    const auto boundedCycles = juce::jmax (0.0, runtime.cycles);
    const auto stepIndex = static_cast<std::int64_t> (std::floor (boundedCycles));
    runtime.phase = static_cast<float> (boundedCycles - std::floor (boundedCycles));

    // A transport seek must give the same result every time. Stateful modes replay at most
    // 4096 deterministic decisions; very large seeks start from a documented neutral value
    // near the destination rather than spending an unbounded amount of the control tick.
    if (stepIndex < runtime.step || runtime.step < stepIndex - 4096)
    {
        runtime.step = juce::jmax<std::int64_t> (-1, stepIndex - 4096);
        runtime.previous = runtime.target = 0.5f;
        runtime.walkValue = 0.5f;
        runtime.chaosValue = 0.05f + 0.9f * deterministicRandomUnit (
            random.seed, runtime.step + 1, 0x68bc21ebu);
    }

    while (runtime.step < stepIndex)
    {
        const auto nextStep = runtime.step + 1;
        const auto decision = deterministicRandomUnit (random.seed, nextStep, 0xa341316cu);
        const auto changes = random.probability >= 1.0f || decision < random.probability;

        if (random.mode == "smoothRandom")
        {
            runtime.previous = runtime.target;
            if (changes)
                runtime.target = deterministicRandomUnit (random.seed, nextStep, 0xc8013ea4u);
        }
        else if (random.mode == "chaos")
        {
            if (changes)
            {
                const auto intensity = 3.57f + 0.43f * random.chaos;
                runtime.chaosValue = juce::jlimit (0.0001f, 0.9999f,
                    intensity * runtime.chaosValue * (1.0f - runtime.chaosValue));
                runtime.target = runtime.chaosValue;
            }
            runtime.previous = runtime.target;
        }
        else if (random.mode == "randomWalk")
        {
            if (changes)
            {
                const auto direction = deterministicRandomUnit (
                    random.seed, nextStep, 0xad90777du) * 2.0f - 1.0f;
                auto walked = runtime.walkValue + direction * random.stepSize;
                if (walked < 0.0f) walked = -walked;
                if (walked > 1.0f) walked = 2.0f - walked;
                runtime.walkValue = juce::jlimit (0.0f, 1.0f, walked);
                runtime.target = runtime.walkValue;
            }
            runtime.previous = runtime.target;
        }
        else
        {
            if (changes)
                runtime.target = deterministicRandomUnit (random.seed, nextStep, 0xc8013ea4u);
            runtime.previous = runtime.target;
        }
        runtime.step = nextStep;
    }

    auto normalized = runtime.target;
    if (random.mode == "smoothRandom")
    {
        const auto duration = juce::jmax (0.0001f, random.smoothing);
        auto progress = random.smoothing <= 0.0f ? 1.0f
                                                  : juce::jlimit (0.0f, 1.0f,
                                                      runtime.phase / duration);
        progress = progress * progress * (3.0f - 2.0f * progress);
        normalized = runtime.previous + (runtime.target - runtime.previous) * progress;
    }
    runtime.value = random.minimum
                  + juce::jlimit (0.0f, 1.0f, normalized) * (random.maximum - random.minimum);
    return runtime.value;
}

void InstrumentHostService::emitRandomModulatorActivity()
{
    if (options.emit == nullptr)
        return;
    juce::Array<juce::var> values;
    for (const auto& random : rack.getPerformance().randomModulators)
    {
        const auto found = randomModulatorRuntimes.find (random.randomId);
        auto* item = new juce::DynamicObject();
        item->setProperty ("randomId", random.randomId);
        item->setProperty ("phase", found != randomModulatorRuntimes.end()
                                      ? found->second.phase : 0.0f);
        item->setProperty ("value", found != randomModulatorRuntimes.end()
                                      ? found->second.value : 0.0f);
        item->setProperty ("step", found != randomModulatorRuntimes.end()
                                     ? static_cast<juce::int64> (found->second.step) : -1);
        values.add (juce::var (item));
    }
    juce::Array<juce::var> macros;
    for (const auto& macro : rack.getPerformance().macros)
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("macroId", macro.macroId);
        item->setProperty ("value", macro.value);
        macros.add (juce::var (item));
    }
    auto* payload = new juce::DynamicObject();
    payload->setProperty ("randomModulators", values);
    payload->setProperty ("macros", macros);
    options.emit ("instrumentHostRandomModulatorActivity", juce::var (payload));
}

void InstrumentHostService::tickRandomModulators()
{
    const auto nowSeconds = juce::Time::getMillisecondCounterHiRes() * 0.001;
    juce::StringArray liveIds;
    for (const auto& random : rack.getPerformance().randomModulators)
    {
        liveIds.add (random.randomId);
        auto& runtime = randomModulatorRuntimes[random.randomId];
        const auto value = random.enabled
          ? evaluateRandomModulator (random, runtime, nowSeconds) : 0.0f;
        if (! random.enabled)
        {
            runtime = {};
            runtime.lastSeconds = nowSeconds;
        }
        const auto key = modulationSourceKey ("random", random.randomId, 0, 0);
        const auto previous = modulationSourceValues.find (key);
        if (previous == modulationSourceValues.end()
            || std::abs (previous->second - value) > 0.0001f)
            setModulationSourceValue ("random", random.randomId, 0, 0, value);
    }

    for (auto it = randomModulatorRuntimes.begin(); it != randomModulatorRuntimes.end();)
        it = liveIds.contains (it->first) ? std::next (it)
                                         : randomModulatorRuntimes.erase (it);

    if (! liveIds.isEmpty() && nowSeconds - lastRandomModulatorActivitySeconds >= 0.05)
    {
        lastRandomModulatorActivitySeconds = nowSeconds;
        emitRandomModulatorActivity();
    }
}

bool InstrumentHostService::targetParameterExists (const juce::String& targetId,
                                                   const juce::String& parameterId)
{
    return isVirtualParameterId (parameterId)
             ? virtualParameterExists (targetId, parameterId)
             : resolveParameter (targetId, parameterId) != nullptr;
}

void InstrumentHostService::writeMappedBinding (const ControlBinding& binding, float value01)
{
    // Stepped controls land only on their steps, whoever writes them: a knob, a slider on
    // screen, a scene recall.
    value01 = binding.snap (value01);
    const auto positioned = binding.inverted ? 1.0f - value01 : value01;
    const auto mapped = binding.rangeMin + positioned * (binding.rangeMax - binding.rangeMin);

    if (isVirtualParameterId (binding.parameterId))
    {
        writeTargetBaseValue (binding.partId, binding.parameterId, mapped);
        return;
    }

    if (auto* parameter = resolveParameter (binding.partId, binding.parameterId))
    {
        juce::ignoreUnused (parameter);
        writeTargetBaseValue (binding.partId, binding.parameterId, mapped, true);
    }
}

void InstrumentHostService::ensureLibrary()
{
    if (libraryLoaded)
        return;
    libraryLoaded = true;

    options.dataDirectory.createDirectory();

    // A library we could not read is NOT an empty library. Left alone, the first favourite or
    // captured preset after a failed read would write that emptiness over the real one, so the
    // store moves the original aside first and only then starts a new one. If it cannot even be
    // moved, nothing is opened and nothing is written: refusing to save is recoverable, and
    // overwriting somebody's entire curation is not. (LibraryStore.h has the rest of the rules,
    // and the one-time import of an older library.json.)
    const auto opened = libraryStore.open (libraryFile(), legacyLibraryFile(), library);
    switch (opened.result)
    {
        case LibraryStore::OpenResult::opened:
        case LibraryStore::OpenResult::created:
        case LibraryStore::OpenResult::imported:
            break;

        case LibraryStore::OpenResult::unreadable:
            if (opened.quarantined != juce::File())
                emitError ("The sound library could not be read. It has been set aside as \""
                           + opened.quarantined.getFileName() + "\" and a new one started, so "
                           "nothing in it was overwritten.");
            else
                emitError ("The sound library could not be read, and could not be set aside "
                           "either. Library changes will not be saved until \""
                           + (libraryFile().existsAsFile() ? libraryFile() : legacyLibraryFile()).getFullPathName()
                           + "\" is repaired or moved.");
            break;

        case LibraryStore::OpenResult::newerFormat:
            emitError ("The sound library at \"" + libraryFile().getFullPathName() + "\" was written "
                       "by a newer version of CEditor. It has been left exactly as it is, and changes "
                       "made here will not be saved to it.");
            break;

        case LibraryStore::OpenResult::failed:
            emitError ("The sound library at \"" + libraryFile().getFullPathName() + "\" could not "
                       "be opened (" + opened.error + "). It has been left as it is, and changes made "
                       "here will not be saved until CEditor is started again.");
            break;
    }

    snapshots = std::make_unique<SnapshotStore> (snapshotDirectory());

    loadSubstitutions();

    if (libraryPathsFile().existsAsFile())
    {
        const auto parsed = juce::JSON::parse (libraryPathsFile().loadFileAsString());
        if (const auto* arr = parsed.getProperty ("paths", {}).getArray())
            for (const auto& p : *arr)
                libraryPaths.addIfNotAlreadyThere (p.toString());
        if (const auto* folders = parsed.getProperty ("stateFolders", {}).getArray())
            for (const auto& f : *folders)
            {
                StateFolder folder;
                folder.path = f.getProperty ("path", {}).toString();
                folder.ceId = f.getProperty ("ceId", {}).toString();
                folder.pluginName = f.getProperty ("plugin", {}).toString();
                folder.extension = f.getProperty ("extension", {}).toString();
                folder.status = f.getProperty ("status", "refused").toString();
                folder.detail = f.getProperty ("detail", {}).toString();
                folder.count = (int) f.getProperty ("count", 0);
                // A check interrupted by quitting never finished; it did not pass.
                if (folder.status == "checking")
                {
                    folder.status = "refused";
                    folder.detail = "The test load did not finish. Remove the folder and add it again.";
                }
                if (folder.path.isNotEmpty() && folder.ceId.isNotEmpty() && findStateFolder (folder.path) < 0)
                    stateFolders.add (folder);
            }
    }

    // The last update's per-plug-in report, so the Library page is not blank after a restart.
    if (const auto stored = juce::JSON::parse (libraryScanReportFile().loadFileAsString()); stored.isArray())
        for (const auto& row : *stored.getArray())
            if (row.isObject())
            {
                libraryScanReport.add (row);
                if (const auto candidate = row.getProperty ("candidate", {}); candidate.isObject())
                    presetCandidates[row.getProperty ("ceId", {}).toString()] = candidate;
            }
}

void InstrumentHostService::refreshScanReportCounts()
{
    // The report's counts follow the library, so a folder added or removed shows at once.
    for (auto& row : libraryScanReport)
        if (auto* object = row.getDynamicObject())
        {
            const auto ceId = object->getProperty ("ceId").toString();
            int count = 0, files = 0, programs = 0, unavailable = 0;
            for (const auto& record : library.allRecords())
                if (record.targetCeId == ceId
                    && (isVendorPresetSource (record.sourceType) || record.sourceType == "programList"))
                {
                    if (record.missing) { ++unavailable; continue; }
                    ++count;
                    if (record.sourceType == "programList") ++programs; else ++files;
                }
            object->setProperty ("count", count);
            object->setProperty ("files", files);
            object->setProperty ("programs", programs);
            object->setProperty ("unavailable", unavailable);
            const auto candidate = presetCandidates.find (ceId);
            object->setProperty ("candidate", count == 0 && candidate != presetCandidates.end()
                                                ? candidate->second : juce::var());
        }
    juce::Array<juce::var> rows (libraryScanReport);
    libraryScanReportFile().replaceWithText (juce::JSON::toString (juce::var (rows)));
}

int InstrumentHostService::findStateFolder (const juce::String& path) const
{
    for (int i = 0; i < stateFolders.size(); ++i)
        if (juce::File (stateFolders.getReference (i).path) == juce::File (path))
            return i;
    return -1;
}

void InstrumentHostService::saveStateFolders()
{
    const auto saved = updateSharedJsonObject (libraryPathsFile(), [this] (juce::DynamicObject& root)
    {
        juce::Array<juce::var> values;
        for (const auto& folder : stateFolders)
        {
            auto* f = new juce::DynamicObject();
            f->setProperty ("path", folder.path);
            f->setProperty ("ceId", folder.ceId);
            f->setProperty ("plugin", folder.pluginName);
            f->setProperty ("extension", folder.extension);
            f->setProperty ("status", folder.status);
            f->setProperty ("detail", folder.detail);
            f->setProperty ("count", folder.count);
            values.add (juce::var (f));
        }
        root.setProperty ("stateFolders", values);
    });
    if (! saved) emitError ("Could not save the preset folder list.");
}

void InstrumentHostService::indexStateFolder (int index, juce::Array<LibraryRecord> records)
{
    if (! juce::isPositiveAndBelow (index, stateFolders.size())) return;
    auto& folder = stateFolders.getReference (index);
    folder.count = records.size();
    // Scoped to the folder, with its separator, so "Sugar" never claims "Sugar Bytes".
    const auto scope = juce::File (folder.path).getFullPathName() + juce::File::getSeparatorString();
    library.mergeVendorScan ("stateFile", std::move (records), scope);
}

void InstrumentHostService::verifyStateFolder (const juce::String& path)
{
    const auto index = findStateFolder (path);
    if (index < 0) return;
    const auto folder = stateFolders[index];
    const auto conclude = [this, path] (const juce::String& status, const juce::String& detail)
    {
        const auto at = findStateFolder (path);
        if (at < 0) return;
        stateFolders.getReference (at).status = status;
        stateFolders.getReference (at).detail = detail;
        saveStateFolders();
        saveLibrary();
        refreshScanReportCounts();
        emitLibrary (libraryView);
    };

    PluginClassRecord plugin;
    juce::String refusal;
    {
        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        if (const auto* found = findClass (folder.ceId, &module); found != nullptr && module != nullptr)
        {
            plugin = *found;
            if (const auto reason = module->unavailableReason(); reason.isNotEmpty()) refusal = reason;
            else refusal = safeModeRefusal (module->path);
        }
        else refusal = "The plug-in is no longer in the catalogue.";
    }
    if (refusal.isNotEmpty()) { conclude ("refused", refusal); return; }
    if (options.instantiate == nullptr || options.applyVstPreset == nullptr)
    {
        conclude ("refused", "Plug-ins cannot be test-loaded in this build.");
        return;
    }

    // Two files that differ, so "two presets, two sounds" can be asked of them.
    auto files = juce::File (folder.path).findChildFiles (juce::File::findFiles, true, "*." + folder.extension);
    files.sort();
    if (files.isEmpty()) { conclude ("refused", "There are no ." + folder.extension + " files in it."); return; }
    const auto first = files.getFirst();
    juce::File second;
    const auto firstPrint = juce::SHA256 (first).toHexString();
    for (int i = 1; i < juce::jmin (files.size(), 40) && second == juce::File(); ++i)
        if (juce::SHA256 (files[i]).toHexString() != firstPrint) second = files[i];

    options.instantiate (plugin.descriptionXml, options.sampleRate, options.blockSize,
        [this, token = alive, path, plugin, first, second, conclude]
        (std::unique_ptr<juce::AudioProcessor> processor, const juce::String& error)
        {
            if (! token->load()) return;
            if (processor == nullptr)
            {
                conclude ("refused", plugin.name + " could not be opened to test the files"
                                     + (error.isNotEmpty() ? ": " + error : juce::String (".")));
                return;
            }
            try
            {
                // Prepared as a part would be: some plug-ins settle their parameter list only
                // once they are ready to play, and a snapshot taken before that disagrees with
                // the worker about how many parameters there are.
                processor->prepareToPlay (options.sampleRate, options.blockSize);
                const auto state = [&processor]
                {
                    juce::MemoryBlock block;
                    processor->getStateInformation (block);
                    return block;
                };
                const auto values = [&processor]
                {
                    juce::Array<float> out;
                    for (auto* parameter : processor->getParameters()) out.add (parameter->getValue());
                    return out;
                };
                const auto sameValues = [] (const juce::Array<float>& a, const juce::Array<float>& b)
                {
                    if (a.size() != b.size()) return false;
                    for (int i = 0; i < a.size(); ++i)
                        if (std::abs (a[i] - b[i]) > 1.0e-4f) return false;
                    return true;
                };
                const auto initialState = state();
                const auto initialValues = values();
                if (! options.applyVstPreset (*processor, first))
                {
                    conclude ("refused", plugin.name + " refused " + first.getFileName() + ".");
                    return;
                }
                const auto firstState = state();
                const auto firstValues = values();
                if (firstState == initialState && sameValues (firstValues, initialValues))
                {
                    conclude ("refused", "Loading " + first.getFileName() + " left " + plugin.name
                                         + " as it was, so these are not its presets.");
                    return;
                }
                if (second != juce::File())
                {
                    if (! options.applyVstPreset (*processor, second))
                    {
                        conclude ("refused", plugin.name + " refused " + second.getFileName() + ".");
                        return;
                    }
                    const auto secondState = state();
                    const auto secondValues = values();
                    if (secondState == firstState && sameValues (secondValues, firstValues))
                    {
                        conclude ("refused", first.getFileName() + " and " + second.getFileName()
                                             + " made the same sound, so " + plugin.name + " is not reading them.");
                        return;
                    }
                    if (! options.applyVstPreset (*processor, first)
                        || ! (state() == firstState || sameValues (values(), firstValues)))
                    {
                        conclude ("refused", "Loading " + first.getFileName() + " twice gave two different sounds.");
                        return;
                    }
                }
            }
            catch (const std::exception& failure)
            {
                conclude ("refused", plugin.name + " failed while the files were being tested: "
                                     + juce::String::fromUTF8 (failure.what()));
                return;
            }
            catch (...)
            {
                conclude ("refused", plugin.name + " failed while the files were being tested.");
                return;
            }
            processor->releaseResources();
            processor.reset();

            const auto at = findStateFolder (path);
            if (at < 0) return;
            const auto& current = stateFolders.getReference (at);
            indexStateFolder (at, discoverStateFiles (juce::File (current.path), current.extension, plugin));
            conclude ("ok", {});
        });
}

juce::String InstrumentHostService::recordUnavailableReason (const LibraryRecord& record) const
{
    if (record.type == "rack")
    {
        Performance manifest;
        if (! Performance::fromVar (juce::JSON::parse (record.rackManifestJson), manifest))
            return "The captured rack manifest is damaged.";

        juce::StringArray missing;
        {
            const std::scoped_lock lock (catalogLock);
            for (const auto& part : manifest.parts)
                if (part.pluginCeId.isNotEmpty() && findClass (part.pluginCeId) == nullptr)
                    missing.addIfNotAlreadyThere (part.pluginName.isNotEmpty() ? part.pluginName
                                                                               : part.pluginCeId);
        }
        return missing.isEmpty() ? juce::String()
                                 : "Missing instruments: " + missing.joinIntoString (", ");
    }

    if (record.type == "chain")
    {
        // What makes a chain unloadable is its instrument, not its effects: a missing insert
        // is named at load time and the rest still plays, so flagging the whole record
        // unavailable for one absent reverb would be a lie the library tells before you ask.
        Performance manifest;
        if (! Performance::fromVar (juce::JSON::parse (record.rackManifestJson), manifest)
            || manifest.parts.isEmpty())
            return "The captured chain is damaged.";

        const auto& source = manifest.parts.getReference (0);
        if (source.pluginCeId.isEmpty())
            return "This chain has no instrument.";

        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        if (findClass (source.pluginCeId, &module) == nullptr)
            return "Requires " + (source.pluginName.isNotEmpty() ? source.pluginName
                                                                 : source.pluginCeId)
                 + ", which is not in the catalogue.";
        if (module != nullptr)
            if (const auto why = module->unavailableReason(); why.isNotEmpty())
                return "Requires " + source.pluginName + ", whose module is " + why + ".";

        return {};
    }

    // A hardware patch has no class to be missing. What it needs is a synth on a cable, which
    // the library cannot see and must not pretend to: the record is always loadable, and
    // whether the bytes reach anything is reported by the send, not guessed at here.
    if (record.sourceType == "hardwarePatch")
        return record.stateBlobBase64.isEmpty() ? juce::String ("The captured patch is empty.")
                                                : juce::String();

    if (record.targetCeId.isEmpty())
        return "No installed instrument matches this preset — scan for instruments, then "
               "rescan the library.";

    const ModuleRecord* module = nullptr;
    const std::scoped_lock lock (catalogLock);
    if (findClass (record.targetCeId, &module) == nullptr)
        return "Requires " + (record.instrument.isNotEmpty() ? record.instrument : record.targetCeId)
             + ", which is not in the catalogue.";
    if (module != nullptr)
        if (const auto why = module->unavailableReason(); why.isNotEmpty())
            return "Requires " + record.instrument + ", whose module is " + why + ".";

    if (isVendorPresetSource (record.sourceType) && ! juce::File (record.sourceLocator).existsAsFile())
        return "The preset file is gone: " + record.sourceLocator;

    return {};
}

juce::String InstrumentHostService::applyRecordState (juce::AudioProcessor& instrument,
                                                      const LibraryRecord& record) const try
{
    if (isVendorPresetSource (record.sourceType))
    {
        if (options.applyVstPreset == nullptr)
            return "Vendor preset loading is not available in this build.";
        if (! options.applyVstPreset (instrument, juce::File (record.sourceLocator)))
            return "The plug-in refused this preset: " + record.name;
        return {};
    }

    if (record.sourceType == "programList")
    {
        const auto index = record.sourceLocator.fromLastOccurrenceOf ("/", false, false).getIntValue();
        if (index < 0 || index >= instrument.getNumPrograms())
            // The plug-in changed its list since ingestion; a stale index must refuse, not
            // select whatever now sits at that position.
            return "The plug-in no longer has this program: " + record.name;
        instrument.setCurrentProgram (index);
        return {};
    }

    juce::MemoryOutputStream decoded;
    if (! juce::Base64::convertFromBase64 (decoded, record.stateBlobBase64))
        return "The captured state for " + record.name + " is damaged.";
    instrument.setStateInformation (decoded.getData(), (int) decoded.getDataSize());
    return {};
}
catch (const std::exception& error)
{
    return "Could not load " + record.name + ": " + juce::String::fromUTF8 (error.what());
}
catch (...)
{
    return "The plug-in failed while loading " + record.name + ".";
}

juce::String InstrumentHostService::substitutionKey (const juce::String& pluginCeId,
                                                     const juce::String& presetName)
{
    // A newline, because neither a class identifier nor a preset name contains one, and a
    // separator that can appear in either half is a key that collides quietly.
    return pluginCeId + "\n" + presetName;
}

void InstrumentHostService::loadSubstitutions()
{
    substitutions.clear();

    if (! substitutionsFile().existsAsFile())
        return;

    const auto parsed = juce::JSON::parse (substitutionsFile().loadFileAsString());
    if (const auto* entries = parsed.getProperty ("substitutions", {}).getArray())
        for (const auto& entry : *entries)
        {
            const auto ceId = entry.getProperty ("pluginCeId", {}).toString();
            const auto preset = entry.getProperty ("presetName", {}).toString();
            const auto chosen = entry.getProperty ("recordId", {}).toString();
            if (ceId.isNotEmpty() && chosen.isNotEmpty())
                substitutions.set (substitutionKey (ceId, preset), chosen);
        }
}

bool InstrumentHostService::saveSubstitution (const juce::String& changedKey)
{
    const auto replacement = substitutions[changedKey];
    return updateSharedJsonObject (substitutionsFile(), [&] (juce::DynamicObject& root)
    {
        juce::Array<juce::var> entries;
        if (const auto* stored = root.getProperty ("substitutions").getArray())
            entries = *stored;

        for (int i = entries.size(); --i >= 0;)
            if (substitutionKey (entries[i].getProperty ("pluginCeId", {}).toString(),
                                 entries[i].getProperty ("presetName", {}).toString()) == changedKey)
                entries.remove (i);

        if (replacement.isNotEmpty())
        {
            auto* entry = new juce::DynamicObject();
            entry->setProperty ("pluginCeId", changedKey.upToFirstOccurrenceOf ("\n", false, false));
            entry->setProperty ("presetName", changedKey.fromFirstOccurrenceOf ("\n", false, false));
            entry->setProperty ("recordId", replacement);
            entries.add (juce::var (entry));
        }
        root.setProperty ("substitutions", entries);
    });
}

juce::Array<InstrumentHostService::AnalysisTask>
InstrumentHostService::analysisBacklog (bool remeasureEverything) const
{
    juce::Array<AnalysisTask> tasks;

    for (const auto& record : library.allRecords())
    {
        // Only things a plug-in can be asked to play. A rack is many sounds at once, a hardware
        // patch is bytes going down a cable to a box this process cannot hear, and a chain is
        // its instrument plus effects — measuring the instrument alone would describe something
        // the chain does not sound like, so chains wait for a stage that renders the chain.
        if (record.type != "preset" || record.sourceType == "hardwarePatch")
            continue;
        if (record.missing || record.targetCeId.isEmpty())
            continue;

        // Measured against the bytes it was measured from: a rescan that finds the same content
        // never re-renders it, which is what makes the second run of a 12,000-preset library
        // take no time at all.
        // Tried these exact bytes already — either it measured, or it refused and said why.
        // Both are answers; only "never tried" is a reason to try. Asking for everything to be
        // measured again is how you get another go at a preset that refused.
        if (! remeasureEverything && record.sonicFingerprint == record.fingerprint
            && (record.sonic.measured || record.sonicRefusal.isNotEmpty()))
            continue;

        AnalysisTask task;
        task.recordId = record.recordId;
        task.name = record.name;
        task.targetCeId = record.targetCeId;
        task.sourceType = record.sourceType;
        task.sourceLocator = record.sourceLocator;
        task.stateBlobBase64 = record.stateBlobBase64;
        task.fingerprint = record.fingerprint;

        {
            const std::scoped_lock lock (catalogLock);
            const ModuleRecord* module = nullptr;
            const auto* classRecord = findClass (record.targetCeId, &module);
            if (classRecord == nullptr || module == nullptr
                || module->unavailableReason().isNotEmpty() || ! classRecord->isInstrument)
                continue;   // nothing installed to play it with; not a failure, just not now
            task.descriptionXml = classRecord->descriptionXml;
        }

        tasks.add (std::move (task));
    }

    // Grouped by plug-in, because instantiating one is the expensive part and playing its
    // presets afterwards is not: one instance, then every preset it holds, then the next.
    std::stable_sort (tasks.begin(), tasks.end(),
                      [] (const AnalysisTask& a, const AnalysisTask& b)
                      { return a.targetCeId.compare (b.targetCeId) < 0; });
    return tasks;
}

void InstrumentHostService::emitAnalysisProgress (int done, int total, const juce::String& what,
                                                  bool running)
{
    if (options.emit == nullptr)
        return;

    auto* payload = new juce::DynamicObject();
    payload->setProperty ("done", done);
    payload->setProperty ("total", total);
    payload->setProperty ("what", what);
    payload->setProperty ("running", running);
    options.emit ("instrumentHostAnalysisProgress", juce::var (payload));
}

void InstrumentHostService::runAnalysisNow (juce::Array<AnalysisTask> tasks)
{
    // Everything below runs off the controlling thread. It touches no member the command
    // surface touches: the work list was copied before it started, the findings go back through
    // onControlThread, and the only shared things are the two atomics and the emit hook.
    std::vector<AnalysisFinding> findings;

    // The service can be destroyed while this runs — the plug-in removed from the DAW, the
    // project closed in the middle of Listen. The destructor joins this thread, but what this
    // thread has POSTED is not joined: in the plug-in, onControlThread is a bare callAsync, and
    // the DAW's message loop runs the closure after the service is freed. So nothing posted
    // from here touches `this` without asking the token first, which is what the library
    // scan's `finish` has always done.
    const auto token = alive;

    const auto marshal = [this] (std::function<void()> work)
    {
        if (options.onControlThread != nullptr)
            options.onControlThread (std::move (work));
        else
            work();
    };

    // Waiting on the control thread from here has the mirror-image problem. The destructor
    // runs ON the control thread and blocks in the join, so whatever this thread is waiting
    // for there cannot be delivered until it gives up: closing the plug-in mid-Listen hung
    // before it could crash. A wait therefore gives up when the token goes, and only then —
    // a late answer finds `abandoned` set under the same lock and touches nothing it was given.
    struct ControlThreadWait
    {
        std::mutex mutex;
        std::condition_variable ready;
        bool done = false;        // the control thread answered
        bool abandoned = false;   // this thread stopped waiting; a late answer must do nothing
    };

    const auto waitForControlThread = [token] (ControlThreadWait& wait)
    {
        std::unique_lock lock (wait.mutex);
        while (! wait.done)
        {
            if (! token->load())
            {
                wait.abandoned = true;
                return false;
            }
            wait.ready.wait_for (lock, std::chrono::milliseconds (20));
        }
        return true;
    };

    // The same as marshal, but the caller waits. Applying a preset to a VST3 is a CONTROLLER
    // operation, and JUCE marshals it to the message thread — so calling it from here and
    // rendering immediately renders the state that was there BEFORE. That is not a
    // hypothetical: against a real plug-in every preset was measured with the previous
    // preset's sound, one whole render behind, and every number was plausible. The stub could
    // never show it, because a plain AudioProcessor applies its state where it is asked.
    // False when the service went away first and `work` never ran.
    const auto marshalAndWait = [&marshal, &waitForControlThread, token] (std::function<void()> work)
    {
        auto wait = std::make_shared<ControlThreadWait>();

        marshal ([wait, token, work = std::move (work)]
        {
            {
                // `work` holds references into the waiting thread's stack and calls into the
                // service, so it runs only while that thread is provably still waiting.
                const std::scoped_lock lock (wait->mutex);
                if (! wait->abandoned && token->load())
                    work();
                wait->done = true;
            }
            wait->ready.notify_all();
        });

        return waitForControlThread (*wait);
    };

    ProbeSpec spec;

    // Stage B2: the listening happens in a child process where there is a worker to do it in.
    // §17's argument for the out-of-process SCAN applies here with more force, because
    // auditioning does not merely instantiate a plug-in — it drives it through every preset it
    // holds and renders each one. Without a worker this measures in process exactly as before,
    // which is what a test does and what a build shipping no helper falls back to.
    int done = 0;
    const auto total = tasks.size();

    std::unique_ptr<SonicAnalysisWorker> worker;
    if (options.auditionOutOfProcess && options.workerExecutable.existsAsFile())
    {
        SonicAnalysisWorker::Options workerOptions;
        workerOptions.workerExecutable = options.workerExecutable;
        workerOptions.jobDirectory = options.dataDirectory.getChildFile ("audition-jobs");
        // A crash or a hang is the one thing somebody browsing needs told about, so the
        // worker's own account of it goes to the same progress line the names go to.
        workerOptions.log = [this, &done, total] (const juce::String& line)
                            { emitAnalysisProgress (done, total, line, true); };
        worker = std::make_unique<SonicAnalysisWorker> (std::move (workerOptions));
    }

    emitAnalysisProgress (0, total, "Listening…", true);

    for (int i = 0; i < tasks.size();)
    {
        if (analysisStopRequested.load())
            break;

        const auto ceId = tasks.getReference (i).targetCeId;

        // One plug-in and every preset it holds is the unit of work: instantiating is the
        // expensive part and playing is not, so an instance is made once and everything it can
        // play is played before the next one exists. That is also exactly one worker process.
        AnalysisJob job;
        job.targetCeId = ceId;
        job.descriptionXml = tasks.getReference (i).descriptionXml;
        job.spec = spec;
        if (snapshots != nullptr)
            job.snapshotDirectory = snapshots->getDirectory();

        for (; i < tasks.size() && tasks.getReference (i).targetCeId == ceId; ++i)
        {
            const auto& task = tasks.getReference (i);
            AnalysisPreset preset;
            preset.recordId = task.recordId;
            preset.fingerprint = task.fingerprint;
            preset.name = task.name;
            preset.sourceType = task.sourceType;
            preset.sourceLocator = task.sourceLocator;
            preset.stateBlobBase64 = task.stateBlobBase64;
            job.presets.push_back (std::move (preset));
        }

        const auto moduleEnd = i;
        const auto nameOf = [&job] (const juce::String& recordId)
        {
            for (const auto& preset : job.presets)
                if (preset.recordId == recordId)
                    return preset.name;
            return juce::String();
        };

        const auto keep = [&] (const AnalysisFinding& finding)
        {
            findings.push_back (finding);
            ++done;
            if (done % 8 == 0 || done == total)
                emitAnalysisProgress (done, total, nameOf (finding.recordId), true);
        };

        const auto keepGoing = [this] { return ! analysisStopRequested.load(); };

        if (worker != nullptr)
        {
            const auto outcome = worker->run (job, keep, keepGoing);

            if (outcome.moduleFailed)
                emitAnalysisProgress (done, total, "Skipped " + ceId + " — " + outcome.detail, true);

            // Whatever the worker could not reach — a plug-in that never loaded, or the tail of
            // a job it gave up on — is counted as gone through so the bar reaches its end. The
            // records themselves are untouched, which is what lets a later run try them again.
            if (keepGoing())
                done = moduleEnd;
            continue;
        }

        // No worker: measure here, which is what a test does. The instance still comes through
        // the same hook everything else uses, so it lands wherever the host puts it — the
        // message thread in the app — and this thread waits for it rather than making one.
        std::unique_ptr<juce::AudioProcessor> instrument;
        juce::String instantiationError;

        if (options.instantiate == nullptr)
        {
            instantiationError = "no instantiator";
        }
        else
        {
            // The live worker's handshake answers on the message thread, so this is the same
            // wait as marshalAndWait's and gives up the same way. An instance that arrives
            // after this thread stopped waiting stays in `answer` and goes with the callback,
            // on the thread that delivered it.
            struct Instantiation : ControlThreadWait
            {
                std::unique_ptr<juce::AudioProcessor> made;
                juce::String error;
            };
            auto answer = std::make_shared<Instantiation>();

            options.instantiate (job.descriptionXml, spec.sampleRate, spec.blockSize,
                [answer] (std::unique_ptr<juce::AudioProcessor> made, const juce::String& error)
                {
                    {
                        const std::scoped_lock lock (answer->mutex);
                        answer->made = std::move (made);
                        answer->error = error;
                        answer->done = true;
                    }
                    answer->ready.notify_all();
                });

            if (waitForControlThread (*answer))
            {
                instrument = std::move (answer->made);
                instantiationError = answer->error;
            }
            else
            {
                instantiationError = "stopped";
            }
        }

        if (instrument == nullptr)
        {
            // A plug-in that will not load is not a reason to stop, and it is not a reason to
            // mark its presets unmeasurable either: every other plug-in's presets are still
            // measurable, and these can be tried again the day it loads.
            done = moduleEnd;
            emitAnalysisProgress (done, total,
                                  "Skipped " + ceId + (instantiationError.isEmpty()
                                                         ? juce::String() : " — " + instantiationError),
                                  true);
            continue;
        }

        // Applying a preset to a VST3 is a CONTROLLER operation, and JUCE marshals it to the
        // message thread — so calling it from here and rendering immediately renders the state
        // that was there BEFORE. That is not a hypothetical: against a real plug-in every preset
        // was measured with the previous preset's sound, one whole render behind, and every
        // number was plausible. The stub could never show it, because a plain AudioProcessor
        // applies its state where it is asked. The worker above has no such problem — over
        // there, everything is already on the one thread.
        const auto applyState = [this, &marshalAndWait] (juce::AudioProcessor& processor,
                                                         const AnalysisPreset& preset)
        {
            LibraryRecord asRecord;
            asRecord.name = preset.name;
            asRecord.sourceType = preset.sourceType;
            asRecord.sourceLocator = preset.sourceLocator;
            asRecord.stateBlobBase64 = preset.stateBlobBase64;

            juce::String refusal;
            if (! marshalAndWait ([&] { refusal = applyRecordState (processor, asRecord); }))
                return juce::String ("stopped");
            return refusal;
        };

        measurePresets (job, *instrument, applyState,
            [&keep] (const AnalysisEvent& event)
            {
                if (event.kind == AnalysisEvent::Kind::finding)
                    keep (event.finding);
            },
            keepGoing);

        // Handing the instance back is the other thing that must not happen here: a plug-in
        // expects to be destroyed where it was made. Shared rather than unique only because a
        // std::function has to be copyable — nothing else ever holds a second reference.
        marshal ([held = std::shared_ptr<juce::AudioProcessor> (std::move (instrument))]
                 { (void) held; });
    }

    const auto cancelled = analysisStopRequested.load();

    marshal ([this, token, findings = std::move (findings), done, total, cancelled]
    {
        // Run whenever the control thread gets to it, which in the plug-in can be after the
        // service that posted it is gone. The findings go with it: a record without its stamp
        // is simply measured again by the next run.
        if (! token->load())
            return;

        int measured = 0;
        for (const auto& finding : findings)
        {
            if (finding.problem.isEmpty())
                ++measured;

            if (auto* record = library.edit (finding.recordId, LibraryChanges::sonic))
            {
                record->sonic = finding.profile;
                // The bytes that were ATTEMPTED, whether or not they yielded anything. A preset
                // that crashed the plug-in is stamped exactly like one that measured, because
                // the point of the stamp is that the next run does not walk into it again.
                record->sonicFingerprint = finding.fingerprint;
                record->sonicRefusal = finding.problem;
            }
        }

        if (! findings.empty())
            saveLibrary();

        // A cache, and it behaves like one. Least recently heard goes first, and a snapshot
        // that goes takes nothing with it: the record, its measurements and its rating stay,
        // and browsing it falls back to loading the plug-in the slow way.
        if (snapshots != nullptr)
            snapshots->sweep (snapshotBudgetBytes);

        analysisBusy = false;
        emitAnalysisProgress (done, total,
                              cancelled ? "Stopped." : "Done — " + juce::String (measured)
                                                         + " measured.",
                              false);
        emitLibrary (libraryView);
    });
}

void InstrumentHostService::emitAudition (const juce::String& recordId, const juce::String& stage,
                                          const juce::String& detail)
{
    if (options.emit == nullptr)
        return;

    auto* payload = new juce::DynamicObject();
    payload->setProperty ("recordId", recordId);
    payload->setProperty ("stage",    stage);      // "snapshot" | "loading" | "live" | "silent" | "stopped"
    payload->setProperty ("detail",   detail);
    payload->setProperty ("phrase",   auditionPhraseMode);
    payload->setProperty ("bars",     auditionBars);
    options.emit ("instrumentHostAudition", juce::var (payload));
}

/** The audition phrase as (interval above the root, start in ms) pairs. One list for the load
    audition and the browser's preview, so they cannot drift into two different tests. */
static std::vector<std::pair<int, double>> auditionPhraseNotes (const PresetAuditionSettings& settings)
{
    std::vector<std::pair<int, double>> notes;
    const auto stepMs = (double) settings.noteLengthMs + (double) settings.gapMs;

    if (settings.phrase == "single")
    {
        notes.push_back ({ 0, 0.0 });
    }
    else if (settings.phrase == "chord")
    {
        for (const auto interval : { 0, 4, 7 })
            notes.push_back ({ interval, 0.0 });
    }
    else if (settings.phrase == "scale")
    {
        static constexpr int intervals[] { 0, 2, 4, 5, 7, 9, 11, 12 };
        for (int i = 0; i < (int) std::size (intervals); ++i)
            notes.push_back ({ intervals[i], (double) i * stepMs });
    }
    else
    {
        // A short register-spanning phrase reveals attack, sustain and release without
        // making somebody listen to a whole demo every time they press Down.
        static constexpr int intervals[] { 0, 7, 12, 7, 4, 5, 0 };
        for (int i = 0; i < (int) std::size (intervals); ++i)
            notes.push_back ({ intervals[i], (double) i * stepMs });
    }
    return notes;
}

juce::Array<RecentNote> InstrumentHostService::auditionPhrase() const
{
    juce::Array<RecentNote> out;

    if (auditionPhraseMode == "recent")
    {
        const auto& transport = rack.getEngine().getTransport();
        out = recentPlay.phrase (nowBeats(), auditionBars, transport.barLengthPpq());
        if (! out.isEmpty())
            return out;
        // Nothing played yet is not a reason to make no sound: fall through to the single note,
        // which is what a browser with nothing to go on should do.
    }

    // Otherwise the audition settings: the same phrase, root, velocity and note lengths the
    // load audition plays, so a preview and a load sound like the same test.
    const auto& settings = rack.getPerformance().presetAudition;
    const auto beatsPerMs = rack.getEngine().getTransport().getTempo() / 60000.0;
    for (const auto& [interval, atMs] : auditionPhraseNotes (settings))
    {
        const auto note = juce::jlimit (0, 127, settings.rootNote + interval);
        out.add ({ atMs * beatsPerMs,
                   juce::MidiMessage::noteOn (1, note, (juce::uint8) juce::jlimit (1, 127, settings.velocity)) });
        out.add ({ (atMs + settings.noteLengthMs) * beatsPerMs, juce::MidiMessage::noteOff (1, note) });
    }
    return out;
}

double InstrumentHostService::nowBeats() const
{
    const auto& transport = rack.getEngine().getTransport();
    if (transport.isPlaying())
        return transport.getPositionPpq();

    // Parked, so free-count from the same tempo — the convention the arpeggiator and the
    // pattern lanes already share, so a phrase captured with the transport stopped still lines
    // up with one captured while it rolls.
    return (juce::Time::getMillisecondCounterHiRes() * 0.001 - freeRunEpoch)
             * transport.getTempo() / 60.0;
}

void InstrumentHostService::playPhrase (const juce::String& partId)
{
    if (! audioRunning)
        return;

    const auto phrase = auditionPhrase();
    if (phrase.isEmpty())
        return;

    // Beats to seconds against the current tempo, stamped forward from now. Anything already
    // sounding on this part is released first: an audition that stacks on top of the last one
    // is a mess by the third preset.
    const auto secondsPerBeat = 60.0 / juce::jmax (20.0, rack.getEngine().getTransport().getTempo());
    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    auto& collector = player.getMidiMessageCollector();

    auto panic = juce::MidiMessage::allNotesOff (1);
    panic.setTimeStamp (now);
    collector.addMessageToQueue (panic);

    for (const auto& note : phrase)
    {
        auto message = note.message;
        message.setTimeStamp (now + 0.02 + note.beat * secondsPerBeat);
        collector.addMessageToQueue (message);
    }

    (void) partId;   // the phrase enters where the keyboard does, so zones and the chain apply
}

juce::String InstrumentHostService::beginAudition (const LibraryRecord& record,
                                                   const juce::String& partId)
{
    rack.setAuditionTarget (partId);
    auditioningRecordId = record.recordId;

    if (snapshots == nullptr)
        return "loading";

    auto snapshot = snapshots->get (snapshotKeyFor (record.fingerprint, record.recordId));
    if (snapshot.getNumSamples() == 0)
        // Not a failure. This is the ordinary case for anything the auditioner has not reached
        // or whose snapshot was swept, and it degrades to exactly the old behaviour: load the
        // plug-in and wait. "loading" rather than "live", because nothing is sounding yet and
        // an indicator that says otherwise is lying for as long as the plug-in takes.
        return "loading";

    rack.getAuditionPlayer().start (std::move (snapshot),
                                    (double) SnapshotStore::snapshotSampleRate);
    return "snapshot";
}

void InstrumentHostService::handOffAudition (const juce::String& partId)
{
    if (auditioningRecordId.isEmpty() || rack.getAuditionTarget() != partId)
        return;

    // The real thing has arrived. The snapshot fades rather than cuts, and the phrase goes in
    // behind it — which is the whole point of the rolling capture: you hear the new sound
    // playing the line you were just playing, not a middle C.
    rack.getAuditionPlayer().stop();
    playPhrase (partId);
    emitAudition (auditioningRecordId, "live",
                  auditionPhraseMode == "recent" ? "Playing your last " + juce::String (auditionBars)
                                                     + " bars."
                                                 : juce::String ("Playing the audition phrase."));
    auditioningRecordId.clear();
}

juce::String InstrumentHostService::applyStateBlob (juce::AudioProcessor& instrument,
                                                    const juce::String& base64)
{
    juce::MemoryOutputStream decoded;
    if (! juce::Base64::convertFromBase64 (decoded, base64))
        return "That saved state could not be read back.";
    instrument.setStateInformation (decoded.getData(), (int) decoded.getDataSize());
    return {};
}

juce::Array<InstrumentHostService::ParameterReading>
InstrumentHostService::readParameters (juce::AudioProcessor& instrument)
{
    juce::Array<ParameterReading> out;
    const auto inventory = describeParameters (instrument);
    const auto& parameters = instrument.getParameters();

    for (const auto& descriptor : inventory.descriptors)
    {
        if (! juce::isPositiveAndBelow (descriptor.index, parameters.size()))
            continue;
        auto* parameter = parameters[descriptor.index];
        out.add ({ descriptor.definitionId, descriptor.name,
                   parameter->getCurrentValueAsText(), parameter->getValue() });
    }

    return out;
}

juce::String InstrumentHostService::versionTargetPart (const juce::var& payload) const
{
    const auto named = payload.getProperty ("partId", {}).toString();
    return named.isNotEmpty() ? named : rack.getPerformance().focusedPartId;
}

juce::String InstrumentHostService::sampleMorph (const juce::String& partId)
{
    const auto* part = rack.getPerformance().findPart (partId);
    if (part == nullptr || ! part->hasMorph())
        return "That part has no morph.";

    auto* instrument = rack.getInstrument (partId);
    if (instrument == nullptr)
        return "Load the instrument first — a morph is read through the plug-in that "
               "understands both sounds.";

    ensureLibrary();
    const auto* a = library.find (part->morphRecordIdA);
    const auto* b = library.find (part->morphRecordIdB);
    if (a == nullptr || b == nullptr)
        return "One end of the morph is no longer in the library: "
               + (a == nullptr ? part->morphNameA : part->morphNameB);
    if (a->targetCeId != part->pluginCeId || b->targetCeId != part->pluginCeId)
        return "The morph was made for another plug-in.";

    // Same shape as diffVersions: apply, read, apply, read, put back. What was on the part
    // when you asked is what is on it afterwards — reading the ends is not a change.
    juce::MemoryBlock before;
    instrument->getStateInformation (before);

    MorphSample sampled;
    auto refusal = applyRecordState (*instrument, *a);
    if (refusal.isEmpty())
    {
        sampled.a = readParameters (*instrument);
        refusal = applyRecordState (*instrument, *b);
    }
    if (refusal.isEmpty())
        sampled.b = readParameters (*instrument);

    instrument->setStateInformation (before.getData(), (int) before.getSize());

    if (refusal.isNotEmpty())
        return refusal;

    morphSamples[partId] = std::move (sampled);
    return {};
}

void InstrumentHostService::applyMorphAmount (const juce::String& partId, float amount)
{
    if (! rack.setPartMorphAmount (partId, amount))
        return;

    // The amount is remembered whether or not it can be heard yet: a macro turned while the
    // instrument is still loading is a position, and the part takes it up on the next turn
    // once the plug-in is there. The refusal is state, not a burst of errors per tick.
    if (morphSamples.find (partId) == morphSamples.end())
    {
        if (const auto refusal = sampleMorph (partId); refusal.isNotEmpty())
        {
            morphRefusals[partId] = refusal;
            return;
        }
    }
    morphRefusals.erase (partId);

    const auto clamped = juce::jlimit (0.0f, 1.0f, amount);
    const auto& sample = morphSamples[partId];
    for (int i = 0; i < sample.a.size() && i < sample.b.size(); ++i)
    {
        const auto& a = sample.a.getReference (i);
        const auto& b = sample.b.getReference (i);
        // A parameter the two ends agree on is not part of the morph. Leaving it alone is
        // what lets you nudge the filter by hand while a macro rides the pair underneath.
        if (a.definitionId != b.definitionId || juce::approximatelyEqual (a.value, b.value))
            continue;
        writeTargetValueRaw (partId, a.definitionId, a.value + clamped * (b.value - a.value));
    }
}

juce::var InstrumentHostService::morphProjection (const RackPart& part, float amount) const
{
    if (! part.hasMorph())
        return {};

    auto* obj = new juce::DynamicObject();
    obj->setProperty ("recordIdA", part.morphRecordIdA);
    obj->setProperty ("nameA",     part.morphNameA);
    obj->setProperty ("recordIdB", part.morphRecordIdB);
    obj->setProperty ("nameB",     part.morphNameB);
    obj->setProperty ("amount",    amount);
    // "Live" is the honest word: the pair exists either way, but it only moves the sound
    // when the plug-in is here to move. The refusal names why not, when there is a why.
    obj->setProperty ("live",      rack.partHasInstrument (part.partId));
    if (const auto found = morphRefusals.find (part.partId); found != morphRefusals.end())
        obj->setProperty ("refusal", found->second);
    return juce::var (obj);
}

juce::Array<juce::var> InstrumentHostService::matchesToVar (const juce::Array<SoundMatch>& matches,
                                                            const SonicProfile& to) const
{
    juce::Array<juce::var> out;
    for (const auto& match : matches)
    {
        auto* m = new juce::DynamicObject();
        m->setProperty ("recordId",   match.record->recordId);
        m->setProperty ("name",       match.record->name);
        m->setProperty ("instrument", match.record->instrument);
        m->setProperty ("sourceType", match.record->sourceType);
        m->setProperty ("distance",   match.distance);
        // A percentage is what a person reads; the distance is what it was computed from, and
        // both are here so the number can be argued with.
        m->setProperty ("percent",    juce::roundToInt (100.0f * (1.0f - match.distance)));

        juce::Array<juce::var> axes;
        for (const auto& [axis, delta] : sonicDifferences (to, match.record->sonic))
        {
            auto* a = new juce::DynamicObject();
            a->setProperty ("axis",  axis);
            a->setProperty ("delta", delta);
            axes.add (juce::var (a));
        }
        m->setProperty ("axes", axes);
        out.add (juce::var (m));
    }
    return out;
}

surface::BrowseSurface InstrumentHostService::browseSurface() const
{
    surface::BrowseSurface out;

    // The owner's own described controller wins over an authored profile, exactly as the
    // drawing does — describing one is something you only do when the authored profile is not
    // your device.
    ctrl49::SurfaceCapabilities capabilities;
    if (userSurfaceName.isNotEmpty())
    {
        capabilities = userSurfaceCapabilities;
    }
    else
    {
        const auto& registry = ctrl49::SurfaceProfileRegistry::instance();
        for (const auto& id : registry.profileIds())
            if (const auto* profile = registry.find (id); profile != nullptr)
            {
                capabilities = profile->capabilities;
                break;
            }
    }

    out.encoders = capabilities.encoders;
    out.pads = capabilities.pads;
    out.hasDisplay = capabilities.hasDisplay;
    out.displayColumns = capabilities.displayColumns;
    // Eight, because that is what the transport turned out to be: the browser rides the knob
    // page's eight labelled slots (Ctrl49RackDisplay's browseSlotViews), so eight rows is what
    // a screen with a display can actually show rather than a conservative guess at it. A
    // profile with no display still gets none, and every function in SurfaceBrowse.h handles
    // that by refusing rather than by inventing.
    out.displayRows = capabilities.hasDisplay ? 8 : 0;
    return out;
}

std::vector<surface::BrowseFacet> InstrumentHostService::browseFacets() const
{
    // The library's own facet values, in the order the browser already ranks them, never a
    // vocabulary invented for the hardware. An encoder turning through "Pad, Bass, Lead" is
    // turning through what this library actually holds.
    const auto facets = libraryFacets (library, libraryView, libraryAvailability());
    const std::pair<const char*, const juce::Array<LibraryFacetValue>*> wanted[] {
        { "TYPE",       &facets.categories },
        { "CHARACTER",  &facets.tags },
        { "INSTRUMENT", &facets.instruments },
        { "MAKER",      &facets.manufacturers },
        { "SOURCE",     &facets.sources },
    };

    std::vector<surface::BrowseFacet> out;
    for (const auto& [label, values] : wanted)
    {
        if (values->isEmpty())
            continue;

        surface::BrowseFacet facet;
        facet.label = label;
        for (const auto& value : *values)
        {
            if (facet.selected < 0 && value.selected)
                facet.selected = (int) facet.values.size();
            facet.values.push_back (value.value.toStdString());
        }
        out.push_back (std::move (facet));
    }
    return out;
}

std::vector<surface::BrowseEntry> InstrumentHostService::browseResults() const
{
    std::vector<surface::BrowseEntry> out;
    for (const auto* record : searchLibrary (library, libraryView, libraryAvailability()))
    {
        surface::BrowseEntry entry;
        entry.name = record->name.toStdString();
        entry.detail = (record->type == "rack" ? juce::String ("RACK")
                        : record->type == "chain" ? juce::String ("CHAIN")
                        : record->sourceType == "hardwarePatch"
                            ? "HW · " + record->instrument
                            : record->instrument).toUpperCase().toStdString();
        entry.available = recordUnavailableReason (*record).isEmpty();
        entry.instant = snapshots != nullptr
                          && snapshots->has (snapshotKeyFor (record->fingerprint, record->recordId));
        out.push_back (std::move (entry));
    }
    return out;
}

void InstrumentHostService::emitSurfaceBrowse()
{
    if (options.emit == nullptr)
        return;

    const auto hardware = browseSurface();
    const auto facets = browseFacets();
    const auto results = browseResults();
    const auto total = (int) results.size();

    browseCursor = surface::browseScroll (browseCursor, 0, total,
                                          juce::jmax (1, hardware.displayRows));

    auto strings = [] (const std::vector<std::string>& values)
    {
        juce::Array<juce::var> out;
        for (const auto& value : values) out.add (juce::String (value));
        return out;
    };

    juce::Array<juce::var> rows;
    const auto window = surface::browseWindow (results, browseCursor, hardware.displayRows);
    for (int i = 0; i < (int) window.size(); ++i)
    {
        auto* row = new juce::DynamicObject();
        row->setProperty ("name",    juce::String (surface::fitToColumns (window[(size_t) i].name,
                                                                          hardware.displayColumns)));
        row->setProperty ("detail",  juce::String (window[(size_t) i].detail));
        row->setProperty ("current", browseCursor.firstVisible + i == browseCursor.index);
        row->setProperty ("available", window[(size_t) i].available);
        row->setProperty ("instant", window[(size_t) i].instant);
        rows.add (juce::var (row));
    }

    juce::Array<juce::var> knobs;
    for (const auto& knob : surface::assignBrowseEncoders (hardware, facets, total,
                                                            browseCursor.index))
    {
        auto* k = new juce::DynamicObject();
        k->setProperty ("role",  juce::String (knob.role));
        k->setProperty ("label", juce::String (knob.label));
        k->setProperty ("value", juce::String (knob.value));
        knobs.add (juce::var (k));
    }

    juce::Array<juce::var> pads;
    for (const auto& pad : surface::assignBrowsePads (hardware, results))
    {
        auto* p = new juce::DynamicObject();
        p->setProperty ("name",      juce::String (surface::fitToColumns (pad.name, 12)));
        p->setProperty ("available", pad.available);
        pads.add (juce::var (p));
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("browsing", surfaceBrowsing);
    root->setProperty ("title",    juce::String (surface::browseTitle (facets, browseCursor.index,
                                                                       total)));
    root->setProperty ("rows",     rows);
    root->setProperty ("encoders", knobs);
    root->setProperty ("pads",     pads);
    root->setProperty ("index",    browseCursor.index);
    root->setProperty ("total",    total);
    root->setProperty ("limitations",
                       juce::String (surface::browseLimitations (hardware, (int) facets.size())));

    auto* caps = new juce::DynamicObject();
    caps->setProperty ("encoders",       hardware.encoders);
    caps->setProperty ("pads",           hardware.pads);
    caps->setProperty ("hasDisplay",     hardware.hasDisplay);
    caps->setProperty ("displayRows",    hardware.displayRows);
    caps->setProperty ("displayColumns", hardware.displayColumns);
    root->setProperty ("surface", juce::var (caps));

    (void) strings;
    options.emit ("instrumentHostSurfaceBrowse", juce::var (root));
}

LibraryAvailability InstrumentHostService::libraryAvailability() const
{
    return [this] (const LibraryRecord& record) { return recordUnavailableReason (record).isEmpty(); };
}

LibraryStore::SyncReport InstrumentHostService::syncLibrary (bool readOthers)
{
    const auto report = readOthers ? libraryStore.sync (library) : libraryStore.write (library);
    if (report.ok())
    {
        libraryWriteErrorReported = false;
        return report;
    }

    // Said once, not once per favourite: see libraryWriteErrorReported.
    if (libraryWriteErrorReported)
        return report;

    libraryWriteErrorReported = true;
    switch (report.result)
    {
        case LibraryStore::SyncResult::busy:
            emitError ("The sound library is busy in another CEditor. Changes made here are kept, "
                       "and will be saved as soon as it is free.");
            break;
        case LibraryStore::SyncResult::closed:
            emitError ("Library changes are not being saved: the library at \""
                       + libraryFile().getFullPathName() + "\" could not be opened when CEditor "
                       "started, and has been left untouched.");
            break;
        case LibraryStore::SyncResult::failed:
        case LibraryStore::SyncResult::synced:
            emitError ("Could not save to the sound library at \"" + libraryFile().getFullPathName()
                       + "\" (" + report.error + "). Changes made here are kept, and saving them "
                       "will be tried again.");
            break;
    }
    return report;
}

void InstrumentHostService::tickLibrarySync()
{
    if (! libraryLoaded || ! libraryStore.isOpen())
        return;

    const auto now = juce::Time::getMillisecondCounter();
    if (now - lastLibrarySyncCheckMs < 1000)
        return;
    lastLibrarySyncCheckMs = now;

    if (! library.hasPendingChanges() && ! libraryStore.othersHaveWritten())
        return;

    if (const auto report = syncLibrary (true); report.ok() && report.changedByOthers > 0)
        emitLibrary (libraryView);
}

bool InstrumentHostService::saveCatalog()
{
    if (catalog.saveTo (catalogFile()))
    {
        catalogWriteErrorReported = false;
        return true;
    }

    if (catalogWriteErrorReported)
        return false;
    catalogWriteErrorReported = true;

    const auto failure = catalog.lastSaveFailure();
    emitError (failure == PluginCatalog::SaveFailure::unreadableSource
                 ? "Plug-in catalogue changes are not being saved because the existing file "
                   "could not be read. It was left untouched."
               : failure == PluginCatalog::SaveFailure::newerSchema
                 ? "This CEditor build cannot save the plug-in catalogue because it was written "
                   "by a newer version. The newer file was left untouched."
                 : failure == PluginCatalog::SaveFailure::lockUnavailable
                 ? "The plug-in catalogue is busy in another CEditor instance. Its changes were "
                   "left pending in this instance."
                 : "Could not save the plug-in catalogue to \""
                     + catalogFile().getFullPathName() + "\".");
    return false;
}

juce::String InstrumentHostService::saveCapturedLibraryRecord (LibraryRecord record)
{
    const auto name = record.name;
    const auto recordId = library.addCapturedRecord (std::move (record));
    if (const auto report = libraryStore.write (library); ! report.ok())
    {
        // A capture is confirmed only once it is on disk. It is not left pending like a
        // favourite: "saved" would then be a claim that a crash before the next sync makes
        // false. Taken back instead (the journal forgets it too), and said so.
        library.removeRecord (recordId);
        emitError ("Could not save \"" + name + "\" to the sound library at \""
                   + libraryFile().getFullPathName() + "\": "
                   + (report.result == LibraryStore::SyncResult::busy
                        ? juce::String ("it is busy in another CEditor. Try again in a moment.")
                        : report.result == LibraryStore::SyncResult::closed
                            ? juce::String ("it could not be opened when CEditor started.")
                            : report.error + "."));
        return {};
    }
    if (options.emit != nullptr)
    {
        auto* result = new juce::DynamicObject();
        result->setProperty ("name", name);
        options.emit ("instrumentHostLibrarySaved", juce::var (result));
    }
    return recordId;
}

void InstrumentHostService::emitLibrary (const LibraryQuery& query, const juce::String& consumer,
                                         int offset, int limit)
{
    if (options.emit == nullptr)
        return;

    const auto isAvailable = libraryAvailability();
    juce::Array<juce::var> recordVars;
    int presets = 0, racks = 0, chains = 0, missing = 0;

    // The view the host re-sends on its own reaches as far as the page had asked.
    if (consumer.isEmpty() && offset == 0 && limit == 0 && &query == &libraryView)
        limit = libraryViewLimit;

    const auto matches = searchLibrary (library, query, isAvailable);
    const auto first = juce::jlimit (0, matches.size(), offset);
    const auto last = limit > 0 ? juce::jmin (matches.size(), first + limit) : matches.size();

    for (int index = first; index < last; ++index)
    {
        const auto* record = matches.getUnchecked (index);
        const auto reason = recordUnavailableReason (*record);

        auto* r = new juce::DynamicObject();
        r->setProperty ("recordId",     record->recordId);
        r->setProperty ("type",         record->type);
        r->setProperty ("sourceType",   record->sourceType);
        r->setProperty ("targetCeId",   record->targetCeId);
        {
            const std::scoped_lock lock (catalogLock);
            const auto* plugin = findClass (record->targetCeId);
            r->setProperty ("isEffect", plugin != nullptr && ! plugin->isInstrument && record->type == "preset");
        }
        r->setProperty ("name",         record->name);
        r->setProperty ("manufacturer", record->manufacturer);
        r->setProperty ("instrument",   record->instrument);
        r->setProperty ("category",     record->category);
        r->setProperty ("factory",      record->factory);
        r->setProperty ("missing",      record->missing);
        // Only ever true when the query asked for hidden rows, so the page can mark the folded
        // ones and offer to unfold them rather than showing them as ordinary sounds.
        r->setProperty ("hidden",       record->hidden);
        r->setProperty ("addedAtMs",    (double) record->addedAtMs);
        r->setProperty ("loadCount",    record->loadCount);
        r->setProperty ("lastLoadedAtMs", (double) record->lastLoadedAtMs);
        r->setProperty ("auditionCount", record->auditionCount);
        r->setProperty ("available",    reason.isEmpty());
        r->setProperty ("reason",       reason);
        r->setProperty ("favourite",    record->user.favourite);
        r->setProperty ("rating",       record->user.rating);
        r->setProperty ("notes",        record->user.notes);
        r->setProperty ("tags",         [record] { juce::Array<juce::var> a;
                                                   for (const auto& t : record->user.tags) a.add (t);
                                                   return a; }());
        r->setProperty ("collections",  [record] { juce::Array<juce::var> a;
                                                   for (const auto& c : record->user.collections) a.add (c);
                                                   return a; }());

        // The saves, without their blobs: the rail needs when and what they were called, and a
        // payload carrying eighteen kilobytes per version per record would be unusable.
        if (! record->versions.isEmpty())
        {
            juce::Array<juce::var> versionVars;
            for (const auto& version : record->versions)
            {
                auto* v = new juce::DynamicObject();
                v->setProperty ("versionId", version.versionId);
                v->setProperty ("label",     version.label);
                v->setProperty ("savedAtMs", (double) version.savedAtMs);
                v->setProperty ("origin",    version.origin);
                v->setProperty ("bytes",     version.stateLoaded ? (int) version.stateBlobBase64.length()
                                                                 : version.stateLength);
                versionVars.add (juce::var (v));
            }
            r->setProperty ("versions", versionVars);
        }
        if (record->branchedFromRecordId.isNotEmpty())
        {
            r->setProperty ("branchedFrom", record->branchedFromRecordId);
            if (const auto* origin = library.find (record->branchedFromRecordId))
                r->setProperty ("branchedFromName", origin->name);
        }

        // Which ones are instant. A snapshot is a cache, so this changes between answers and is
        // reported per answer rather than stored on the record.
        r->setProperty ("instant", snapshots != nullptr
                                     && snapshots->has (snapshotKeyFor (record->fingerprint,
                                                                        record->recordId)));

        // The measured half, only when there is one. An absent `sonic` is how the browser tells
        // "not measured yet" from "measured and dark", which are not the same thing.
        if (record->sonic.measured)
        {
            const auto& sonic = record->sonic;
            auto* m = new juce::DynamicObject();
            m->setProperty ("silent",        sonic.silent);
            m->setProperty ("brightness",    sonic.brightness);
            m->setProperty ("centroidHz",    sonic.centroidHz);
            m->setProperty ("attack",        sonic.attack);
            m->setProperty ("attackSeconds", sonic.attackSeconds);
            m->setProperty ("tail",          sonic.tail);
            m->setProperty ("tailSeconds",   sonic.tailSeconds);
            m->setProperty ("width",         sonic.width);
            m->setProperty ("noisiness",     sonic.noisiness);
            m->setProperty ("dynamics",      sonic.dynamics);
            m->setProperty ("cost",          sonic.cost);
            m->setProperty ("costPercent",   sonic.costPercent);
            m->setProperty ("latencySamples", sonic.latencySamples);
            m->setProperty ("envelope", [&sonic] { juce::Array<juce::var> a;
                                                   for (auto v : sonic.envelope) a.add (v);
                                                   return a; }());
            r->setProperty ("sonic", juce::var (m));
        }

        // Why it has no measurement, when the auditioner tried and got none. The browser draws
        // this instead of an empty thumbprint: "not heard yet" and "the plug-in crashed while
        // playing it" are different things to be told.
        if (record->sonicRefusal.isNotEmpty())
            r->setProperty ("sonicRefusal", record->sonicRefusal);

        recordVars.add (juce::var (r));
    }

    for (const auto& record : library.allRecords())
    {
        if (record.type == "preset")     ++presets;
        else if (record.type == "chain") ++chains;
        else                             ++racks;
        if (record.missing) ++missing;
    }

    auto* counts = new juce::DynamicObject();
    counts->setProperty ("total",   library.allRecords().size());
    counts->setProperty ("presets", presets);
    counts->setProperty ("racks",   racks);
    counts->setProperty ("chains",  chains);
    counts->setProperty ("missing", missing);
    counts->setProperty ("matched", matches.size());
    counts->setProperty ("measured", [this] { int n = 0;
                                              for (const auto& r : library.allRecords())
                                                  if (r.sonic.measured) ++n;
                                              return n; }());
    counts->setProperty ("measurable", analysisBacklog (false).size());
    // Tried and it would not. These are not in `measurable` — that is the point of remembering
    // a refusal — so without their own count they would simply vanish from the arithmetic and
    // "12 measured, nothing left to do" would be quietly hiding three sounds nobody can hear.
    counts->setProperty ("refused", [this] { int n = 0;
                                             for (const auto& r : library.allRecords())
                                                 if (! r.sonic.measured && r.sonicRefusal.isNotEmpty())
                                                     ++n;
                                             return n; }());
    // The same refusals split by what could be done about them (see RefusalCause in Library.h).
    // Counted over every record rather than over the query's matches, because this sits beside
    // `refused` above and has to add up to it — a breakdown of whatever happens to be filtered
    // would be a different number under the same heading.
    counts->setProperty ("refusedByCause", [this]
    {
        auto* byCause = new juce::DynamicObject();
        for (const auto& r : library.allRecords())
            if (! r.sonic.measured && r.sonicRefusal.isNotEmpty())
            {
                const auto id = refusalCauseId (refusalCause (r.sonicRefusal));
                byCause->setProperty (id, (int) byCause->getProperty (id) + 1);
            }
        return juce::var (byCause);
    }());
    // What arrived in the same fortnight the rail's own row offers, so the number on the row is
    // the number of records that row would show.
    counts->setProperty ("addedRecently", [this] { int n = 0;
                                                   const auto now = juce::Time::currentTimeMillis();
                                                   for (const auto& r : library.allRecords())
                                                       if (recordAddedWithin (r, 14, now))
                                                           ++n;
                                                   return n; }());
    // Folded away. Counted separately from `total` — which stays the whole library, because
    // that is what it has always meant — so the page can say how many rows the default browse
    // is not showing. A fold nobody can count is a fold nobody can undo.
    counts->setProperty ("hidden", [this] { int n = 0;
                                            for (const auto& r : library.allRecords())
                                                if (r.hidden) ++n;
                                            return n; }());
    // WHAT YOU OWN VERSUS WHAT YOU PLAY. Two numbers rather than one, because "you own 12,000
    // and have played 40" is the whole sentence, and either half alone is not worth saying.
    counts->setProperty ("everLoaded", [this] { int n = 0;
                                                for (const auto& r : library.allRecords())
                                                    if (! r.hidden && r.loadCount > 0) ++n;
                                                return n; }());
    counts->setProperty ("neverLoaded", [this] { int n = 0;
                                                 for (const auto& r : library.allRecords())
                                                     if (! r.hidden && r.loadCount <= 0) ++n;
                                                 return n; }());
    counts->setProperty ("snapshots", snapshots != nullptr ? snapshots->count() : 0);
    counts->setProperty ("snapshotBytes", (double) (snapshots != nullptr ? snapshots->bytes() : 0));

    // Every facet, with its own selection lifted while counting — see Library.h. The browser
    // draws these as chips and never invents a value the library does not hold.
    const auto facets = libraryFacets (library, query, isAvailable);
    auto facetArray = [] (const juce::Array<LibraryFacetValue>& values)
    {
        juce::Array<juce::var> out;
        for (const auto& value : values)
        {
            auto* v = new juce::DynamicObject();
            v->setProperty ("value",    value.value);
            v->setProperty ("count",    value.count);
            v->setProperty ("selected", value.selected);
            v->setProperty ("excluded", value.excluded);
            out.add (juce::var (v));
        }
        return out;
    };

    auto* facetVar = new juce::DynamicObject();
    facetVar->setProperty ("types",         facetArray (facets.types));
    facetVar->setProperty ("categories",    facetArray (facets.categories));
    facetVar->setProperty ("tags",          facetArray (facets.tags));
    facetVar->setProperty ("instruments",   facetArray (facets.instruments));
    facetVar->setProperty ("manufacturers", facetArray (facets.manufacturers));
    facetVar->setProperty ("sources",       facetArray (facets.sources));

    // A saved query carries its own count, because a rail entry that cannot say how many is a
    // rail entry nobody clicks. It is the same search, run again — the point of a smart
    // collection is that it is never stale.
    juce::Array<juce::var> collectionVars;
    for (const auto& collection : library.allSmartCollections())
    {
        auto* c = new juce::DynamicObject();
        c->setProperty ("collectionId", collection.collectionId);
        c->setProperty ("name",         collection.name);
        c->setProperty ("query",        libraryQueryToVar (collection.query));
        c->setProperty ("count",        searchLibrary (library, collection.query, isAvailable).size());
        collectionVars.add (juce::var (c));
    }

    // The static collections a record can name are the other half of the rail, and they are
    // gathered from the records rather than declared anywhere.
    std::map<juce::String, int> statics;
    for (const auto& record : library.allRecords())
        for (const auto& name : record.user.collections)
            if (name.isNotEmpty())
                ++statics[name];

    juce::Array<juce::var> staticVars;
    for (const auto& [name, count] : statics)
    {
        auto* c = new juce::DynamicObject();
        c->setProperty ("name",  name);
        c->setProperty ("count", count);
        staticVars.add (juce::var (c));
    }

    // The same sound, filed twice. Computed on every answer rather than cached, because the
    // set changes the moment anything is measured or removed, and a stale fold is worse than
    // none: it hides records that are no longer duplicates of anything.
    juce::Array<juce::var> duplicateVars;
    for (const auto& set : libraryDuplicates (library))
    {
        auto* d = new juce::DynamicObject();
        d->setProperty ("keyRecordId", set.keyRecordId);
        d->setProperty ("identical",   set.identical);
        d->setProperty ("recordIds",   [&set] { juce::Array<juce::var> a;
                                                for (const auto& id : set.recordIds) a.add (id);
                                                return a; }());
        juce::String name;
        if (const auto* key = library.find (set.keyRecordId))
            name = key->name;
        d->setProperty ("name", name);
        duplicateVars.add (juce::var (d));
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("records", recordVars);
    root->setProperty ("offset",  first);
    root->setProperty ("duplicates", duplicateVars);
    // `query` and `type` stay the flat strings the command surface has always echoed; `request`
    // is the whole query, so a page can restore its chips from the answer alone.
    root->setProperty ("query",   query.text);
    root->setProperty ("type",    query.type);
    root->setProperty ("request", libraryQueryToVar (query));
    if (consumer.isNotEmpty())
        root->setProperty ("consumer", consumer);
    root->setProperty ("counts",  juce::var (counts));
    root->setProperty ("facets",  juce::var (facetVar));
    root->setProperty ("scanning", libraryScanBusy);
    root->setProperty ("scanReport", libraryScanReport);
    root->setProperty ("updateFinished", libraryScanFinished);
    root->setProperty ("smartCollections", collectionVars);
    root->setProperty ("collections", staticVars);
    root->setProperty ("paths",   [this] { juce::Array<juce::var> a;
                                           for (const auto& p : libraryPaths) a.add (p);
                                           return a; }());
    root->setProperty ("stateFolders", [this] { juce::Array<juce::var> a;
        for (const auto& folder : stateFolders)
        {
            auto* f = new juce::DynamicObject();
            f->setProperty ("path", folder.path);
            f->setProperty ("ceId", folder.ceId);
            f->setProperty ("plugin", folder.pluginName);
            f->setProperty ("extension", folder.extension);
            f->setProperty ("status", folder.status);
            f->setProperty ("detail", folder.detail);
            f->setProperty ("count", folder.count);
            a.add (juce::var (f));
        }
        return a; }());
    options.emit ("instrumentHostLibrary", juce::var (root));
}

void InstrumentHostService::scanVstPresets()
{
    if (libraryScanBusy) return;
    libraryScanBusy = true;
    libraryScanFinished = false;
    libraryScanReport.clear();
    if (libraryScanThread.joinable()) libraryScanThread.join();
    emitLibrary (libraryView);
    PluginCatalog snapshot;
    {
        const std::scoped_lock lock (catalogLock);
        snapshot = catalog;
    }
    juce::Array<StateFolder> checkedFolders;
    for (const auto& folder : stateFolders)
        if (folder.status == "ok") checkedFolders.add (folder);
    auto body = [this, token = alive, snapshot, paths = libraryPaths, checkedFolders]() mutable
    {
        const auto cancelled = [token] { return ! token->load(); };
        juce::Array<juce::File> vstRoots {
            juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("VST3 Presets"),
            juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory).getChildFile ("VST3 Presets"),
            juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("VST3 Presets"),
            juce::File::getSpecialLocation (juce::File::commonDocumentsDirectory).getChildFile ("VST3 Presets"),
        };
        for (const auto& path : paths)
            if (juce::File::isAbsolutePath (path)) vstRoots.add (juce::File (path));
        auto records = discoverVstPresetFiles (snapshot, vstRoots, cancelled);
        records.addArray (discoverVendorPresets (snapshot, vendorPresetRoots (snapshot, paths), cancelled));
        // Checked preset folders are re-read, not re-tested: a file added since is the same
        // format the test already accepted.
        std::vector<std::pair<juce::String, juce::Array<LibraryRecord>>> folderRecords;
        for (const auto& folder : checkedFolders)
            for (const auto& plugin : presetCatalogueClasses (snapshot))
                if (plugin.ceId == folder.ceId)
                {
                    folderRecords.emplace_back (folder.path, discoverStateFiles (juce::File (folder.path),
                                                                                 folder.extension, plugin, cancelled));
                    break;
                }
        // Plug-ins whose presets sit in a folder of their own, in a format read only by them.
        juce::Array<juce::File> dataRoots {
            juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
            juce::File::getSpecialLocation (juce::File::commonDocumentsDirectory),
            juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory),
            juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory),
           #if JUCE_WINDOWS
            juce::File::getSpecialLocation (juce::File::windowsLocalAppData),
           #endif
        };
        std::map<juce::String, juce::var> candidates;
        if (options.includeDefaultScanRoots)
            for (const auto& plugin : presetCatalogueClasses (snapshot))
                if (const auto found = findPresetCandidate (plugin, dataRoots); found.isObject())
                    candidates[plugin.ceId] = found;
        if (cancelled()) return;
        auto finish = [this, token, snapshot, records = std::move (records),
                       folderRecords = std::move (folderRecords), candidates = std::move (candidates)]() mutable
        {
            if (! token->load()) return;
            presetCandidates = std::move (candidates);
            for (auto& [path, found] : folderRecords)
                indexStateFolder (findStateFolder (path), std::move (found));
            saveStateFolders();
            for (const auto& source : { "vstpreset", "nksf", "fxp", "spire", "h2p" })
            {
                juce::Array<LibraryRecord> matches;
                for (const auto& record : records)
                    if (record.sourceType == source) matches.add (record);
                library.mergeVendorScan (source, std::move (matches));
            }
            // Old versions indexed Zebra3's generic MIDI slots as named presets. Retire
            // those even if program discovery cannot launch a worker on this scan.
            juce::StringArray slots;
            for (const auto& record : library.allRecords())
                if (record.sourceType == "programList"
                    && isUheProgramSlot (record.instrument, record.manufacturer, record.name))
                    slots.add (record.recordId);
            for (const auto& id : slots) library.removeRecord (id);
            saveLibrary();
            scanCataloguePrograms (std::make_shared<juce::Array<PluginClassRecord>> (
                presetCatalogueClasses (snapshot)), 0);
        };
        if (options.onControlThread != nullptr) options.onControlThread (std::move (finish));
        else juce::MessageManager::callAsync (std::move (finish));
    };
    if (options.scanExecutor != nullptr) options.scanExecutor (std::move (body));
    else libraryScanThread = std::thread (std::move (body));
}

void InstrumentHostService::scanCataloguePrograms (
    std::shared_ptr<juce::Array<PluginClassRecord>> classes, int index)
{
    if (index >= classes->size())
    {
        saveLibrary();
        refreshScanReportCounts();
        libraryScanBusy = false;
        libraryScanFinished = true;
        for (const auto& part : rack.getPerformance().parts)
            if (syncTyrellPresetName (part.partId)) emitState();
        emitLibrary (libraryView);
        return;
    }
    const auto plugin = classes->getReference (index);
    juce::String refusal;
    {
        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        if (findClass (plugin.ceId, &module) == nullptr || module == nullptr)
            refusal = "No longer in the catalogue";
        else if (const auto reason = module->unavailableReason(); reason.isNotEmpty())
            refusal = reason;
        else refusal = safeModeRefusal (module->path);
    }
    auto finish = [this, token = alive, classes, index, plugin]
        (std::unique_ptr<juce::AudioProcessor> processor, const juce::String& error)
    {
        if (! token->load()) return;
        const bool instantiated = processor != nullptr;
        int unnamedPrograms = 0;
        if (processor != nullptr)
            for (int i = 0; i < processor->getNumPrograms(); ++i)
                if (isUheProgramSlot (plugin.name, plugin.vendor, processor->getProgramName (i))) ++unnamedPrograms;
        if (processor != nullptr) ingestProcessorPrograms (*processor, plugin);
        processor.reset(); // Release this isolated instance before starting the next one.
        int count = 0, files = 0, programs = 0, unavailable = 0;
        for (const auto& record : library.allRecords())
            if (record.targetCeId == plugin.ceId
                && (isVendorPresetSource (record.sourceType) || record.sourceType == "programList"))
            {
                if (record.missing || recordUnavailableReason (record).isNotEmpty()) { ++unavailable; continue; }
                ++count;
                if (record.sourceType == "programList") ++programs; else ++files;
            }
        auto* row = new juce::DynamicObject();
        row->setProperty ("name", plugin.name);
        row->setProperty ("kind", plugin.isInstrument ? "Instrument" : "Effect");
        row->setProperty ("count", count);
        row->setProperty ("files", files);
        row->setProperty ("programs", programs);
        row->setProperty ("unavailable", unavailable);
        row->setProperty ("unnamedPrograms", unnamedPrograms);
        row->setProperty ("ceId", plugin.ceId);
        // Only a failure is a reason; a plug-in whose presets are in a format of its own is not
        // broken, and the report says what can be done about it instead of flagging it.
        row->setProperty ("reason", error.isNotEmpty() ? error : ! instantiated
            ? juce::String ("Plug-in could not be opened for program discovery") : juce::String());
        const auto candidate = presetCandidates.find (plugin.ceId);
        row->setProperty ("candidate", count == 0 && candidate != presetCandidates.end()
                                         ? candidate->second : juce::var());
        libraryScanReport.add (juce::var (row));
        emitLibrary (libraryView);
        scanCataloguePrograms (classes, index + 1);
    };
    if (refusal.isNotEmpty() || options.instantiate == nullptr)
        finish (nullptr, refusal.isNotEmpty() ? refusal : "Program discovery is unavailable in this build");
    else
        options.instantiate (plugin.descriptionXml, options.sampleRate, options.blockSize, std::move (finish));
}

bool InstrumentHostService::syncTyrellPresetName (const juce::String& partId)
{
    const auto* part = rack.getPerformance().findPart (partId);
    if (part == nullptr || ! part->pluginName.equalsIgnoreCase ("TyrellN6")
        || ! part->pluginVendor.equalsIgnoreCase ("u-he")) return false;
    // Preserve user-named HoSTage snapshots. Native preset selections are identified
    // by the filename in the live component state, never by a MIDI slot number.
    const auto* previous = library.find (part->lastPresetRecordId);
    if (previous != nullptr && previous->sourceType != "programList" && previous->sourceType != "h2p")
        return false;
    auto* processor = rack.getInstrument (partId);
    if (processor == nullptr) return false;
    juce::MemoryBlock state;
    if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (processor))
    {
        juce::String error;
        if (! worker->readFreshState (state, error)) return false;
    }
    else processor->getStateInformation (state);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    auto* component = xml != nullptr ? xml->getChildByName ("IComponent") : nullptr;
    juce::MemoryBlock native;
    if (! component || ! native.fromBase64Encoding (component->getAllSubText())) return false;
    const auto header = native.toString().upToFirstOccurrenceOf ("\n", false, false).trim();
    if (! header.startsWith ("#pgm=") || ! header.endsWithIgnoreCase (".h2p")) return false;
    const auto name = header.substring (5).dropLastCharacters (4);
    if (name.isEmpty()) return false;
    if (previous != nullptr && previous->sourceType == "h2p" && previous->name == name) return false;
    juce::String id;
    for (const auto& record : library.allRecords())
        if (record.targetCeId == part->pluginCeId && record.sourceType == "h2p"
            && ! record.missing && record.name == name)
        {
            if (id.isNotEmpty()) { id.clear(); break; } // duplicate filenames in different banks
            id = record.recordId;
        }
    return (part->lastPresetName != name || part->lastPresetRecordId != id)
        && rack.setPartLastPreset (partId, id, name);
}

bool InstrumentHostService::ingestProgramList (const juce::String& partId)
{
    // Layer B of the layered preset engine (baseline §6.2): a plug-in that exposes its
    // factory programs through the program-list interface gets them into the ONE library,
    // beside .vstpreset files and captured state, the moment it is live — no separate scan.
    // JUCE surfaces IUnitInfo program lists through the standard program API, and the API's
    // mandatory single program is not a list, so below two programs there is nothing to say.
    auto* instrument = targetProcessor (partId);
    if (instrument == nullptr) return false;
    PluginClassRecord plugin;
    if (const auto* part = rack.getPerformance().findPart (partId))
    { plugin.ceId = part->pluginCeId; plugin.name = part->pluginName; plugin.vendor = part->pluginVendor; }
    else if (const auto* slot = rack.getPerformance().findEffect (partId))
    { plugin.ceId = slot->pluginCeId; plugin.name = slot->pluginName; plugin.vendor = slot->pluginVendor; }
    if (plugin.ceId.isEmpty()) return false;
    return ingestProcessorPrograms (*instrument, plugin);
}

bool InstrumentHostService::ingestProcessorPrograms (juce::AudioProcessor& processor,
                                                     const PluginClassRecord& plugin)
{
    auto* instrument = &processor;

    if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (instrument))
        if (! worker->refreshProgramList()) return false;

    const auto count = instrument->getNumPrograms();
    if (count <= 1)
        return false;

    // A slot with nothing in it is not a sound. Plug-ins with a bank of user slots report
    // the unused ones as "Empty" (or as no name at all), and a library with two hundred
    // records called Empty is a library nobody browses. Such slots are left out; a list
    // that is nothing but such slots — the bank not loaded yet, or never filled — says
    // nothing, and a list that is one name repeated says no more.
    const auto placeholder = [&plugin] (const juce::String& name)
    {
        const auto lower = name.trim().toLowerCase();
        return lower.isEmpty() || lower == "empty" || lower == "(empty)" || lower == "<empty>"
            || lower == "[empty]" || lower.containsOnly ("-_.…")
            || isUheProgramSlot (plugin.name, plugin.vendor, name);
    };

    ensureLibrary();
    const auto scope = "program://" + plugin.ceId + "/";
    juce::Array<LibraryRecord> scanned;
    juce::StringArray distinctNames;
    for (int i = 0; i < count; ++i)
    {
        const auto reported = instrument->getProgramName (i);
        if (placeholder (reported))
            continue;
        distinctNames.addIfNotAlreadyThere (reported.trim().toLowerCase());

        LibraryRecord record;
        record.type = "preset";
        record.sourceType = "programList";
        record.factory = true;
        record.sourceLocator = scope + juce::String (i);
        record.name = reported;
        record.instrument = plugin.name;
        record.manufacturer = plugin.vendor;
        record.targetCeId = plugin.ceId;
        // Index and name together: a reordered or renamed factory list reads as changed
        // content, and the scoped merge then keeps ids where the identity really held.
        record.fingerprint = juce::String::toHexString (
            (record.sourceLocator + "|" + record.name).hashCode64());
        scanned.add (std::move (record));
    }

    // Records an earlier build made out of placeholder slots go, whatever the list says now:
    // they never named a sound, so there is nothing for "missing" to be repaired back to.
    juce::StringArray stale;
    for (const auto& record : library.allRecords())
        if (record.sourceType == "programList" && record.sourceLocator.startsWith (scope)
            && placeholder (record.name))
            stale.add (record.recordId);
    for (const auto& id : stale)
        library.removeRecord (id);

    if (scanned.size() < 2 || distinctNames.size() < 2)
    {
        if (! stale.isEmpty())
            saveLibrary();
        return ! stale.isEmpty();
    }

    // Scoped to this class so refreshing one plug-in's list never marks another's missing.
    library.mergeVendorScan ("programList", std::move (scanned), scope);
    saveLibrary();
    return true;
}

void InstrumentHostService::stopPresetAudition()
{
    if (! presetAuditionHeldNotes.empty() && presetAuditionPartId.isNotEmpty())
    {
        juce::MidiBuffer noteOffs;
        for (const auto note : presetAuditionHeldNotes)
            noteOffs.addEvent (juce::MidiMessage::noteOff (1, note), 0);
        rack.sendPartMidi (presetAuditionPartId, noteOffs);
    }

    presetAuditionEvents.clear();
    presetAuditionHeldNotes.clear();
    presetAuditionPartId = {};
    presetAuditionStartedMs = 0.0;
    presetAuditionPlaying = false;
}

void InstrumentHostService::startPresetAudition (const juce::String& partId, bool force)
{
    stopPresetAudition();

    const auto& settings = rack.getPerformance().presetAudition;
    if (! settings.enabled && ! force)
        return;

    const auto* part = rack.getPerformance().findPart (partId);
    if (part == nullptr || (! part->hardware && rack.getInstrument (partId) == nullptr))
    {
        emitError ("The audition target has no instrument to play.");
        return;
    }
    if (! part->hardware && options.enableAudio && ! audioRunning)
    {
        emitError ("Audio is off, so the audition phrase cannot be heard. Open Audio & MIDI "
                   "and pick an output device.");
        return;
    }

    std::vector<PresetAuditionEvent> plan;
    const auto addNote = [&] (int interval, double atMs)
    {
        const auto note = juce::jlimit (0, 127, settings.rootNote + interval);
        plan.push_back ({ atMs, note, settings.velocity, true });
        plan.push_back ({ atMs + (double) settings.noteLengthMs, note, 0, false });
    };
    for (const auto& [interval, atMs] : auditionPhraseNotes (settings))
        addNote (interval, atMs);

    std::sort (plan.begin(), plan.end(), [] (const PresetAuditionEvent& a,
                                             const PresetAuditionEvent& b)
    {
        if (! juce::approximatelyEqual (a.dueMs, b.dueMs))
            return a.dueMs < b.dueMs;
        // Repeated notes retrigger cleanly when an off and the next on share a boundary.
        return (int) a.noteOn < (int) b.noteOn;
    });

    presetAuditionPartId = partId;
    presetAuditionStartedMs = juce::Time::getMillisecondCounterHiRes();
    presetAuditionPlaying = ! plan.empty();
    for (auto& event : plan)
        presetAuditionEvents.push_back (std::move (event));
    tickPresetAudition(); // The first note is immediate; later ones ride the normal UI pump.
}

void InstrumentHostService::tickPresetAudition()
{
    if (! presetAuditionPlaying)
        return;

    const auto elapsed = juce::Time::getMillisecondCounterHiRes() - presetAuditionStartedMs;
    juce::MidiBuffer due;
    std::vector<PresetAuditionEvent> delivered;
    while (! presetAuditionEvents.empty() && presetAuditionEvents.front().dueMs <= elapsed)
    {
        auto event = presetAuditionEvents.front();
        presetAuditionEvents.pop_front();
        due.addEvent (event.noteOn
                        ? juce::MidiMessage::noteOn (1, event.note,
                                                      (juce::uint8) event.velocity)
                        : juce::MidiMessage::noteOff (1, event.note), 0);
        delivered.push_back (event);
    }

    if (! due.isEmpty())
    {
        if (! rack.sendPartMidi (presetAuditionPartId, due))
        {
            presetAuditionEvents.clear();
            presetAuditionHeldNotes.clear();
            presetAuditionPlaying = false;
            emitError ("The audition phrase could not reach its target part.");
            emitState();
            return;
        }
        for (const auto& event : delivered)
            if (event.noteOn)
                presetAuditionHeldNotes.insert (event.note);
            else
                presetAuditionHeldNotes.erase (event.note);
    }

    if (presetAuditionEvents.empty() && presetAuditionHeldNotes.empty())
    {
        presetAuditionPlaying = false;
        presetAuditionPartId = {};
        emitState();
    }
}

bool InstrumentHostService::startSoundComparison (
    const juce::String& partId, const juce::StringArray& requestedRecordIds)
{
    if (soundComparison.active)
        finishSoundComparison (false);

    const auto* part = rack.getPerformance().findPart (partId);
    auto* instrument = rack.getInstrument (partId);
    if (part == nullptr || instrument == nullptr || part->hardware)
    {
        emitError ("Focus a software instrument before starting Sound Comparison Mode.");
        return false;
    }

    juce::StringArray candidates;
    const auto consider = [&] (const LibraryRecord& record)
    {
        if (candidates.size() >= 20 || record.type != "preset"
            || record.sourceType == "hardwarePatch" || record.targetCeId != part->pluginCeId
            || record.missing || recordUnavailableReason (record).isNotEmpty())
            return;
        candidates.addIfNotAlreadyThere (record.recordId);
    };

    if (requestedRecordIds.isEmpty())
    {
        for (const auto& record : library.allRecords())
            consider (record);
    }
    else
    {
        for (const auto& recordId : requestedRecordIds)
            if (const auto* record = library.find (recordId))
                consider (*record);
    }

    if (candidates.size() < 2)
    {
        emitError ("Sound Comparison Mode needs at least two available presets for "
                   + part->pluginName + ".");
        return false;
    }

    soundComparison = {};
    soundComparison.active = true;
    soundComparison.partId = partId;
    soundComparison.recordIds = std::move (candidates);
    soundComparison.originalPresetRecordId = part->lastPresetRecordId;
    soundComparison.originalPresetName = part->lastPresetName;
    instrument->getStateInformation (soundComparison.originalState);

    auto first = soundComparison.recordIds.indexOf (part->lastPresetRecordId);
    if (first < 0)
        first = 0;
    if (! applySoundComparisonIndex (first))
    {
        finishSoundComparison (false);
        return false;
    }
    return true;
}

bool InstrumentHostService::applySoundComparisonIndex (int index)
{
    if (! soundComparison.active
        || ! juce::isPositiveAndBelow (index, soundComparison.recordIds.size()))
        return false;

    const auto* record = library.find (soundComparison.recordIds[index]);
    auto* part = const_cast<Performance&> (rack.getPerformance())
                   .findPart (soundComparison.partId);
    auto* instrument = rack.getInstrument (soundComparison.partId);
    if (record == nullptr || part == nullptr || instrument == nullptr
        || record->targetCeId != part->pluginCeId)
    {
        emitError ("A compared preset or its target instrument is no longer available.");
        return false;
    }

    if (isVendorPresetSource (record->sourceType))
    {
        if (options.applyVstPreset == nullptr
            || ! options.applyVstPreset (*instrument, juce::File (record->sourceLocator)))
        {
            emitError ("The plug-in refused this preset: " + record->name);
            return false;
        }
    }
    else if (record->sourceType == "programList")
    {
        const auto program = record->sourceLocator.fromLastOccurrenceOf ("/", false, false)
                                 .getIntValue();
        if (program < 0 || program >= instrument->getNumPrograms())
        {
            emitError ("The plug-in no longer has this program: " + record->name);
            return false;
        }
        instrument->setCurrentProgram (program);
    }
    else if (record->sourceType == "userState")
    {
        juce::MemoryOutputStream decoded;
        if (! juce::Base64::convertFromBase64 (decoded, record->stateBlobBase64))
        {
            emitError ("The captured state for " + record->name + " is damaged.");
            return false;
        }
        instrument->setStateInformation (decoded.getData(), (int) decoded.getDataSize());
    }
    else
    {
        emitError ("That library record cannot be compared as a software preset.");
        return false;
    }

    soundComparison.index = index;
    rack.setPartLastPreset (soundComparison.partId, record->recordId, record->name);
    startPresetAudition (soundComparison.partId, true);
    emitState();
    return true;
}

void InstrumentHostService::finishSoundComparison (bool keepSelection)
{
    if (! soundComparison.active)
        return;

    const auto closing = soundComparison;
    soundComparison = {};
    stopPresetAudition();

    if (! keepSelection)
    {
        if (auto* instrument = rack.getInstrument (closing.partId))
            if (closing.originalState.getSize() > 0)
                instrument->setStateInformation (closing.originalState.getData(),
                                                 (int) closing.originalState.getSize());
        rack.setPartLastPreset (closing.partId, closing.originalPresetRecordId,
                               closing.originalPresetName);
    }

    // Only Keep or Cancel persists. Stepping between candidates never overwrites the rig,
    // so a comparison remains a reversible listening session rather than twenty edits.
    savePerformance();
    emitState();
}

std::function<void (const juce::String&)> InstrumentHostService::beginLibraryLoad (
    const LibraryRecord& record, const juce::String& partId)
{
    const auto serial = ++libraryLoadSerial;
    auto report = [this, token = alive, serial, id = record.recordId, name = record.name, partId]
        (const juce::String& phase, const juce::String& message)
    {
        if (! token->load() || serial != libraryLoadSerial || options.emit == nullptr) return;
        auto* value = new juce::DynamicObject();
        value->setProperty ("recordId", id);
        value->setProperty ("name", name);
        value->setProperty ("partId", partId);
        value->setProperty ("phase", phase);
        value->setProperty ("message", message);
        options.emit ("instrumentHostLibraryLoad", juce::var (value));
    };
    report ("loading", "Loading " + record.name + "…");
    return [report, name = record.name] (const juce::String& error)
    { report (error.isEmpty() ? "loaded" : "failed", error.isEmpty() ? "Loaded " + name : error); };
}

void InstrumentHostService::loadEffectPresetRecord (const LibraryRecord& record,
    const juce::String& partId, bool addNew, std::function<void()> afterLoaded)
{
    const auto report = beginLibraryLoad (record, partId);
    const auto* part = rack.getPerformance().findPart (partId);
    if (part == nullptr)
    {
        const juce::String error = "Focus a rack part to load this effect preset into its insert chain.";
        report (error); emitError (error);
        return;
    }
    if (soundComparison.active) finishSoundComparison (false);
    stopPresetAudition();
    juce::String effectId;
    if (! addNew)
        for (const auto& slot : part->effects)
            if (slot.pluginCeId == record.targetCeId)
            { effectId = slot.effectId; break; }
    const bool newSlot = effectId.isEmpty();
    if (newSlot) effectId = rack.addEffectSlot (partId);
    auto apply = [this, record, effectId, report, afterLoaded = std::move (afterLoaded)]
    {
        auto* processor = rack.getEffect (effectId);
        if (processor == nullptr) { report ("The target insert is no longer available."); return false; }
        if (const auto error = applyRecordState (*processor, record); error.isNotEmpty())
        { report (error); emitError (error); return false; }
        report ({});
        if (afterLoaded != nullptr) afterLoaded();
        savePerformance();
        emitState();
        return true;
    };
    if (rack.getEffect (effectId) != nullptr)
    {
        const auto before = effectHistorySnapshot (effectId, false);
        if (apply()) recordPartHistory (before, "Load effect preset · " + record.name);
    }
    else requestEffect (effectId, record.targetCeId,
        [apply = std::move (apply), report] (bool loaded, const juce::String& error)
        { if (loaded) apply(); else report (error.isNotEmpty() ? error : "The effect could not be loaded."); },
        false, "Load effect preset · " + record.name, newSlot);
}

void InstrumentHostService::loadPresetRecord (const LibraryRecord& record,
                                               const juce::String& partId,
                                               std::function<void()> afterLoaded, bool newPart)
{
    bool effectPreset = false;
    {
        const std::scoped_lock lock (catalogLock);
        if (const auto* plugin = findClass (record.targetCeId)) effectPreset = ! plugin->isInstrument;
    }
    if (effectPreset)
    {
        loadEffectPresetRecord (record, partId, false, std::move (afterLoaded));
        return;
    }
    const auto report = beginLibraryLoad (record, partId);
    afterLoaded = [report, callback = std::move (afterLoaded)]
    { report ({}); if (callback != nullptr) callback(); };
    const auto failed = [this, report] (const juce::String& error)
    { report (error); emitError (error); };
    const auto completion = [report] (bool loaded, const juce::String& error)
    { if (! loaded) report (error.isNotEmpty() ? error : "The instrument could not be loaded."); };
    if (soundComparison.active)
        finishSoundComparison (false);
    // Any explicit preset change cancels the old phrase immediately. Its future notes live
    // in this scheduler rather than in the global collector precisely so there is nothing
    // left to arrive while a slower replacement plug-in is being constructed.
    stopPresetAudition();
    const auto* part = rack.getPerformance().findPart (partId);

    if (record.sourceType == "hardwarePatch")
    {
        if (part == nullptr)
        {
            failed ("Unknown rack part.");
            return;
        }

        // A part with a plug-in on it is not silently turned into a hardware part: that would
        // unload somebody's instrument to make room for bytes it could never play. An EMPTY
        // part, though, is exactly what "add as new part" hands over, and becoming a
        // hardware part with no port yet is the honest shape for it — the patch is on it,
        // the port picker is one click away, and the send reports that nothing was there
        // to deliver to.
        if (! part->hardware)
        {
            if (rack.getInstrument (partId) != nullptr || part->pluginCeId.isNotEmpty())
            {
                failed (record.name + " is a hardware patch — load it onto a hardware part.");
                return;
            }
            rack.setHardwareConfig (partId, {});
            openHardwareMidi (partId);
            restartAudioIfNeeded();
        }

        rack.setHardwarePatch (partId, record.stateBlobBase64, record.name);
        rack.setPartLastPreset (partId, record.recordId, record.name);
        queueHardwarePatchSend (partId);
        if (afterLoaded != nullptr)
            afterLoaded();
        savePerformance();
        emitState();
        return;
    }

    // Not while another load is on its way to this part: the live instrument is the one about
    // to be replaced, and applying a preset to it would be undone by that commit.
    const auto sameClassLoaded = part != nullptr
                              && rack.getInstrument (partId) != nullptr
                              && part->pluginCeId == record.targetCeId
                              && ! instrumentLoadsInFlight.contains (partId);

    const auto applyVendorPreset = [this, record, failed] (juce::AudioProcessor& instrument) -> bool
    {
        if (const auto error = applyRecordState (instrument, record); error.isNotEmpty())
        {
            failed (error);
            return false;
        }
        return true;
    };

    if (sameClassLoaded)
    {
        // §18.6.7's cheap path: the right processor is already live, so the state applies
        // in place and nothing is torn down.
        auto* instrument = rack.getInstrument (partId);
        const bool wasVisited=editorVisits.contains(partId);
        finishEditorVisit(partId);
        const juce::ScopeGuard resumeVisit{[&,this]{if(wasVisited) beginEditorVisit(partId);}};
        const auto before=partHistorySnapshot(partId,newPart);
        if (const auto refusal = applyRecordState (*instrument, record); refusal.isNotEmpty())
        {
            failed (refusal);
            return;
        }

        // The part's place in the walk moves only once the preset actually applied.
        rack.setPartLastPreset (partId, record.recordId, record.name);
        recordPartHistory(before,"Load preset · "+record.name);
        if (afterLoaded != nullptr)
            afterLoaded();
        savePerformance();
        emitState();
        return;
    }

    // The full path: the one load transaction, carrying the preset's state (for captured
    // presets; none for the rest, which start from the plug-in's defaults) to the commit, and a
    // vendor preset or program applied right after it through afterCommit.
    //
    // Nothing is written into the part before that commit. The part's document says what is
    // playing, and until the commit that is still the old instrument: a load that fails — a
    // worker that dies in construction, a handshake timeout, safe mode — must leave the part
    // named, and saved, as the plug-in that is actually there.
    {
        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        if (findClass (record.targetCeId, &module) == nullptr || module == nullptr)
        {
            failed ("Instrument not in the catalogue: " + record.targetCeId);
            return;
        }
    }

    const auto primedState = record.sourceType == "userState" ? record.stateBlobBase64
                                                              : juce::String();

    if (isVendorPresetSource (record.sourceType) || record.sourceType == "programList")
        requestInstrument (partId, record.targetCeId,
                           [this, partId, record, applyVendorPreset, afterLoaded = std::move (afterLoaded)]
                           (juce::AudioProcessor& instrument)
                           {
                               // The part's place in the walk moves only once the preset
                               // actually applied; a refused one leaves the new plug-in on its
                               // defaults, which is no preset at all.
                               if (applyVendorPreset (instrument))
                               {
                                   rack.setPartLastPreset (partId, record.recordId, record.name);
                                   if (afterLoaded != nullptr) afterLoaded();
                               }
                               else
                               {
                                   rack.setPartLastPreset (partId, {}, {});
                               }
                           }, completion, false, primedState, {"Load preset · "+record.name,newPart});
    else
        requestInstrument (partId, record.targetCeId,
                           [this, partId, record, afterLoaded = std::move (afterLoaded)] (juce::AudioProcessor&)
                           {
                               rack.setPartLastPreset (partId, record.recordId, record.name);
                               if (afterLoaded != nullptr)
                                   afterLoaded();
                           }, completion, false, primedState, {"Load preset · "+record.name,newPart});
}

void InstrumentHostService::loadChainRecord (const LibraryRecord& record, const juce::String& partId)
{
    Performance captured;
    if (! Performance::fromVar (juce::JSON::parse (record.rackManifestJson), captured)
        || captured.parts.isEmpty())
    {
        emitError ("The captured chain for " + record.name + " is damaged.");
        return;
    }

    const auto& source = captured.parts.getReference (0);

    if (rack.getPerformance().findPart (partId) == nullptr)
    {
        emitError ("Unknown rack part.");
        return;
    }

    // The instrument is resolved BEFORE anything is torn down. A chain whose instrument is
    // gone must leave the part exactly as it was — half a chain over the previous sound is
    // worse than a refusal, because it looks like it worked.
    if (source.pluginCeId.isNotEmpty())
    {
        const std::scoped_lock lock (catalogLock);
        const ModuleRecord* module = nullptr;
        if (findClass (source.pluginCeId, &module) == nullptr || module == nullptr)
        {
            emitError ("Requires " + (source.pluginName.isNotEmpty() ? source.pluginName
                                                                     : source.pluginCeId)
                       + ", which is not in the catalogue.");
            return;
        }
    }

    // The part's own identity, place and mix stay: dropping a chain onto part 3 must not
    // move it, rename it, or take its fader with it. Everything that describes the VOICE
    // travels — the zone rules included, because where a sound sits on the keyboard is part
    // of how the chain plays.
    //
    // Old inserts go first, through the same removal every other path uses (their editors
    // and nodes die with them); then the captured ones are minted and loaded.
    if (const auto* target = rack.getPerformance().findPart (partId))
        for (const auto& slot : juce::Array<EffectSlot> (target->effects))
            rack.removeEffectSlot (slot.effectId);

    rack.setPartMidiChain (partId, source.midiChain);
    rack.setMidiRules (partId, source.midi);

    for (const auto& slot : source.effects)
    {
        ClassInfoForCommit info;
        {
            const std::scoped_lock lock (catalogLock);
            const ModuleRecord* module = nullptr;
            const auto* classRecord = findClass (slot.pluginCeId, &module);
            if (classRecord == nullptr || module == nullptr)
            {
                // Degraded, not silent: an effect the machine does not have is named, and the
                // rest of the chain still loads — the same honesty a restored session has.
                emitError ("Missing effect in " + record.name + ": "
                           + (slot.pluginName.isNotEmpty() ? slot.pluginName : slot.pluginCeId));
                continue;
            }
            info = { classRecord->ceId, module->path, classRecord->name, classRecord->vendor };
        }

        const auto effectId = rack.addEffectSlot (partId);
        if (effectId.isEmpty())
        {
            // Only reachable if the part went away underneath us, which the check above makes
            // very unlikely — but "loaded without its effects" must never pass silently.
            emitError ("The rack part went away while " + record.name + " was loading.");
            break;
        }

        rack.primeEffectSlot (effectId, { info.ceId, info.modulePath, info.name, info.vendor },
                              slot.stateBlobBase64);
        requestEffect (effectId, slot.pluginCeId);
    }

    // The instrument last, through the one load transaction: its commit restores the captured
    // blob, so the captured sound arrives with the captured chain already around it. The blob
    // rides with the load rather than being written into the part first, so an instrument
    // that never arrives leaves the part named as the one still playing.
    if (source.pluginCeId.isNotEmpty())
        requestInstrument (partId, source.pluginCeId, {}, {}, false, source.stateBlobBase64);

    savePerformance();
    emitState();
}

void InstrumentHostService::loadRackRecord (const LibraryRecord& record)
{
    Performance restored;
    if (! Performance::fromVar (juce::JSON::parse (record.rackManifestJson), restored))
    {
        emitError ("The captured rack manifest for " + record.name + " is damaged.");
        return;
    }

    // Degraded-but-loud (baseline §18.6.7): missing classes are named, the parts still load
    // as unresolved-and-repairable — the same honesty the session restore already has.
    if (const auto reason = recordUnavailableReason (record); reason.isNotEmpty())
        emitError ("Degraded restore of " + record.name + " — " + reason);


    applyPerformance (std::move (restored));
    savePerformance();
    emitState();
}

juce::String InstrumentHostService::soundcheckCurrentItem() const
{
    const auto& setlist = rack.getPerformance().setlist;
    return juce::isPositiveAndBelow (setlist.currentIndex, setlist.items.size())
        ? setlist.items.getReference (setlist.currentIndex).itemId : juce::String();
}

juce::String InstrumentHostService::soundcheckBlockedReason() const
{
    if (stageLocked) return "Return to Build to measure.";
    if (soundcheckCurrentItem().isEmpty()) return "Select a song first.";
    if (pendingSetlistRecall.active || historyPendingLoads > 0 || ! rackProcessorsReady())
        return "Wait for the song's instruments and effects to load.";
    if (! pendingScenes.empty() || sceneMorph.active) return "Wait for the scene change to finish.";
    return {};
}

void InstrumentHostService::checkSetlistSoundcheck()
{
    ensureLibrary();
    juce::StringArray outputs;
    for (const auto& device : juce::MidiOutput::getAvailableDevices()) outputs.add (device.identifier);
    auto rig = rack.getPerformance();
    const auto items = rig.setlist.items; // following Current rig items inherit the preceding capture
    bool basisValid = true;
    juce::String basis = "Current rig at check time";
    const auto now = juce::Time::currentTimeMillis();
    const std::scoped_lock lock (catalogLock);
    const auto pluginIssue = [this] (const juce::String& ceId) -> juce::String {
        const ModuleRecord* module = nullptr;
        if (findClass (ceId, &module) == nullptr || module == nullptr) return "not in the plug-in catalogue";
        if (const auto why = module->unavailableReason(); why.isNotEmpty()) return why;
        if (! juce::File (module->path).exists()) return "plug-in file is missing";
        return safeModeRefusal (module->path);
    };
    for (const auto& item : items)
    {
        auto& result = soundcheckEntries[item.itemId];
        result.issues.clear();
        result.checkedAt = now;
        if (item.rackRecordId.isNotEmpty())
        {
            const auto* record = library.find (item.rackRecordId);
            basisValid = record != nullptr && record->type == "rack";
            if (! basisValid) result.issues.add ("Rack capture is missing from the Library.");
            else
            {
                basis = record->name;
                Performance parsed;
                basisValid = Performance::fromVar (juce::JSON::parse (record->rackManifestJson), parsed);
                if (basisValid) rig = std::move (parsed);
                else result.issues.add ("Rack capture could not be read.");
            }
        }
        else if (! basisValid) result.issues.add ("The preceding rig could not be checked; select a rig for this song.");
        result.basis = basis;
        if (basisValid) result.issues.addArray (soundcheckReferences (rig, item, pluginIssue, outputs));
    }
}

void InstrumentHostService::startSoundcheck (const juce::String& itemId)
{
    if (itemId.isEmpty() || itemId != soundcheckCurrentItem()) { emitError ("Select this song before measuring."); return; }
    if (const auto why = soundcheckBlockedReason(); why.isNotEmpty()) { emitError (why); return; }
    if (soundcheckItemId.isNotEmpty()) { emitError ("Stop the current measurement first."); return; }
    soundcheckItemId = itemId;
    soundcheckReading = {};
    soundcheckStartedMs = juce::Time::getMillisecondCounterHiRes();
    soundcheckEmittedMs = soundcheckStartedMs;
    soundcheckEntries[itemId].measurementError.clear();
    rack.soundcheckMeter.start (++soundcheckToken);
}

void InstrumentHostService::finishSoundcheck()
{
    if (soundcheckItemId.isEmpty()) return;
    rack.soundcheckMeter.stop();
    SoundcheckMeter::Reading latest;
    if (rack.soundcheckMeter.read (latest) && latest.token == soundcheckToken) soundcheckReading = latest;
    auto& result = soundcheckEntries[soundcheckItemId];
    if (soundcheckReading.samples == 0 || soundcheckReading.invalid)
    {
        result.measurementError = soundcheckReading.invalid ? "Invalid audio received; measurement discarded."
            : "No audio buffers received; start the audio device or host playback and measure again.";
        // A failed attempt does not destroy a previous usable measurement.
    }
    else
    {
        result.level = soundcheckReading;
        result.measuredAt = juce::Time::currentTimeMillis();
        result.measurementError.clear();
    }
    soundcheckItemId.clear();
}

void InstrumentHostService::tickSoundcheck()
{
    if (soundcheckItemId.isEmpty()) return;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (soundcheckItemId != soundcheckCurrentItem() || now - soundcheckStartedMs >= 120000.0)
    {
        finishSoundcheck();
        emitState();
        return;
    }
    if (now - soundcheckEmittedMs < 200.0) return;
    soundcheckEmittedMs = now;
    SoundcheckMeter::Reading latest;
    if (rack.soundcheckMeter.read (latest) && latest.token == soundcheckToken) soundcheckReading = latest;
    emitState();
}

juce::Array<InstrumentHostService::ChangesTarget>
InstrumentHostService::changesTargets (const LibraryRecord& record) const
{
    // Newest save first, then the sound it was branched from: the order E4 walks back in.
    juce::Array<ChangesTarget> targets;
    for (int i = record.versions.size() - 1; i >= 0; --i)
    {
        const auto& version = record.versions.getReference (i);
        ChangesTarget target;
        target.key = record.recordId + "/" + version.versionId;
        target.name = version.label.isNotEmpty() ? version.label
                    : version.origin ? juce::String ("the original")
                    : i == record.versions.size() - 1 ? juce::String ("your last save")
                                                      : juce::String ("an earlier save");
        target.savedAtMs = version.savedAtMs;
        target.version = i;
        targets.add (target);
    }
    if (const auto* origin = library.find (record.branchedFromRecordId); origin != nullptr)
        targets.add ({ origin->recordId + "/origin", origin->name + " (factory)", 0, -1, origin->stateBlobBase64 });
    else if (record.versions.isEmpty() && record.stateBlobBase64.isNotEmpty())
        targets.add ({ record.recordId + "/loaded", "the sound as loaded", 0, -1, record.stateBlobBase64 });
    return targets;
}

const juce::Array<InstrumentHostService::ParameterReading>*
InstrumentHostService::changesSaved (const juce::String& partId, juce::AudioProcessor& instrument,
                                     const LibraryRecord& record, const ChangesTarget& target)
{
    // Keyed by the instrument as well: a plug-in loaded again reads its saves afresh.
    const auto key = partId + "|" + juce::String::toHexString ((juce::pointer_sized_int) &instrument) + "|" + target.key;
    if (const auto found = changesSavedReadings.find (key); found != changesSavedReadings.end())
        return &found->second;
    if (changesListen.active)
        return nullptr;

    const auto blob = target.version >= 0 && target.version < record.versions.size()
                        ? libraryStore.versionState (record, record.versions.getReference (target.version))
                        : target.blob;
    if (blob.isEmpty())
        return nullptr;

    // As diffVersions reads a save: put it on the plug-in, read it, put back what was there.
    juce::MemoryBlock before;
    instrument.getStateInformation (before);
    const auto refusal = applyStateBlob (instrument, blob);
    const auto readings = refusal.isEmpty() ? readParameters (instrument) : juce::Array<ParameterReading>();
    instrument.setStateInformation (before.getData(), (int) before.getSize());
    if (refusal.isNotEmpty())
        return nullptr;

    if (changesSavedReadings.size() > 32)
        changesSavedReadings.clear();
    return &(changesSavedReadings[key] = readings);
}

void InstrumentHostService::stopChangesListen()
{
    if (! changesListen.active)
        return;
    if (auto* instrument = rack.getInstrument (changesListen.partId))
        instrument->setStateInformation (changesListen.nowState.getData(), (int) changesListen.nowState.getSize());
    changesListen = {};
}

InstrumentHostService::SurfaceChanges InstrumentHostService::surfaceChanges (int back)
{
    SurfaceChanges out;
    const auto partId = rack.getPerformance().focusedPartId;
    const auto* part = rack.getPerformance().findPart (partId);
    if (part == nullptr)
    {
        out.problem = "Focus a part to see what changed in its sound.";
        return out;
    }
    if (changesListen.active && changesListen.partId != partId)
        stopChangesListen();
    out.partId = partId;
    if (part->hardware)
    {
        out.problem = "A hardware part's patch is compared in the app, byte by byte.";
        return out;
    }
    auto* instrument = rack.getInstrument (partId);
    if (instrument == nullptr)
    {
        out.problem = "This part has no instrument loaded.";
        return out;
    }
    ensureLibrary();
    const auto* record = library.find (part->lastPresetRecordId);
    out.sound = record != nullptr ? record->name
              : part->lastPresetName.isNotEmpty() ? part->lastPresetName : part->pluginName;
    if (record == nullptr)
    {
        out.problem = "Load a sound from the library: its saves are what this compares against.";
        return out;
    }
    const auto targets = changesTargets (*record);
    if (targets.isEmpty())
    {
        out.problem = "This sound has nothing saved to compare against yet.";
        return out;
    }
    out.saves = targets.size();
    out.back = juce::jlimit (0, out.saves - 1, back);
    const auto& target = targets.getReference (out.back);
    out.against = target.name;
    out.savedAtMs = target.savedAtMs;
    const auto* saved = changesSaved (partId, *instrument, *record, target);
    if (saved == nullptr)
    {
        out.problem = changesListen.active ? "Stop listening (E1 to NOW) to read another save."
                                           : "The plug-in could not read that save back.";
        return out;
    }

    // Now, or what was there before listening began: the blend would read as changes otherwise.
    const auto now = changesListen.active ? changesListen.now : readParameters (*instrument);
    std::map<juce::String, const ParameterReading*> byId;
    for (const auto& reading : now)
        byId[reading.definitionId] = &reading;
    for (const auto& was : *saved)
    {
        const auto found = byId.find (was.definitionId);
        if (found == byId.end())
            continue;
        ++out.total;
        if (! juce::approximatelyEqual (was.value, found->second->value))
            out.changed.add ({ was.definitionId, was.name, was.text, found->second->text, was.value, found->second->value });
    }
    out.listen = changesListen.active ? changesListen.amount : 1.0f;
    return out;
}

void InstrumentHostService::surfaceChangesListen (int back, float amount)
{
    amount = juce::jlimit (0.0f, 1.0f, amount);
    if (amount >= 1.0f)
    {
        stopChangesListen();
        return;
    }
    const auto partId = rack.getPerformance().focusedPartId;
    const auto* part = rack.getPerformance().findPart (partId);
    auto* instrument = rack.getInstrument (partId);
    const auto* record = part != nullptr ? library.find (part->lastPresetRecordId) : nullptr;
    if (instrument == nullptr || record == nullptr || (changesListen.active && changesListen.partId != partId))
        return;
    const auto targets = changesTargets (*record);
    if (targets.isEmpty())
        return;
    const auto* saved = changesSaved (partId, *instrument, *record,
                                      targets.getReference (juce::jlimit (0, targets.size() - 1, back)));
    if (saved == nullptr)
        return;

    if (! changesListen.active)
    {
        changesListen.active = true;
        changesListen.partId = partId;
        instrument->getStateInformation (changesListen.nowState);
        changesListen.now = readParameters (*instrument);
    }

    // Between the two, on the parameters the plug-in exposes, as morphVersions blends.
    std::map<juce::String, float> nowById;
    for (const auto& reading : changesListen.now)
        nowById[reading.definitionId] = reading.value;
    const auto inventory = describeParameters (*instrument);
    const auto& parameters = instrument->getParameters();
    for (const auto& was : *saved)
    {
        const auto found = nowById.find (was.definitionId);
        const auto* descriptor = inventory.find (was.definitionId);
        if (found != nowById.end() && descriptor != nullptr && juce::isPositiveAndBelow (descriptor->index, parameters.size()))
            parameters[descriptor->index]->setValueNotifyingHost (was.value + amount * (found->second - was.value));
    }
    changesListen.amount = amount;
}

InstrumentHostService::SurfaceCue InstrumentHostService::surfaceCue()
{
    SurfaceCue out;
    if (! entitlements().allows (licensing::Feature::scenesAndSetlists))
        return out;

    const auto& setlist = rack.getPerformance().setlist;
    const auto nameOf = [&setlist] (int i)
    {
        const auto& item = setlist.items.getReference (i);
        return item.name.isNotEmpty() ? item.name : "Song " + juce::String (i + 1);
    };
    out.songs = setlist.items.size();
    for (int i = 0; i < out.songs; ++i)
        out.names.add (nameOf (i));
    out.current = juce::isPositiveAndBelow (setlist.currentIndex, out.songs) ? setlist.currentIndex : -1;
    out.tempo = surfaceTransport().tempo;
    const auto now = juce::Time::currentTimeMillis();
    if (setlistStartedAtMs > 0)
        out.setSeconds = (int) ((now - setlistStartedAtMs) / 1000);
    if (out.current < 0)
        return out;

    const auto& item = setlist.items.getReference (out.current);
    out.loading = pendingSetlistRecall.active && pendingSetlistRecall.index == out.current;
    out.song = nameOf (out.current);
    out.plannedSeconds = item.plannedSeconds;
    if (setlistSongStartedAtMs > 0)
        out.songSeconds = (int) ((now - setlistSongStartedAtMs) / 1000);
    for (const auto& line : juce::StringArray::fromLines (item.notes))
        if (line.trim().isNotEmpty())
            out.notes.add (line.trim());

    // The section playing, counted as the state counts it (bar 1 of the section's bars).
    const auto& sections = playingArrangement();
    if (arrangementPlaying && juce::isPositiveAndBelow (arrangementCurrentIndex, sections.items.size()))
    {
        const auto& transport = rack.getEngine().getTransport();
        const auto& section = sections.items.getReference (arrangementCurrentIndex);
        out.section = section.name;
        out.sectionBars = section.bars;
        const auto elapsed = juce::jmax (0.0, transport.getPositionPpq() - arrangementItemStartPpq);
        out.sectionBar = juce::jlimit (1, juce::jmax (1, section.bars),
                                       1 + (int) std::floor (elapsed / transport.barLengthPpq()));
        const auto next = arrangementQueuedIndex >= 0 ? arrangementQueuedIndex
                        : arrangementCurrentIndex + 1 < sections.items.size() ? arrangementCurrentIndex + 1
                        : sections.loop ? 0 : -1;
        if (juce::isPositiveAndBelow (next, sections.items.size()))
            out.nextSection = sections.items.getReference (next).name;
    }

    // The next song, and how much of its rig is warm when it has one to warm.
    if (out.current + 1 < out.songs)
    {
        out.nextSong = nameOf (out.current + 1);
        const auto& next = setlist.items.getReference (out.current + 1);
        if (next.rackRecordId.isNotEmpty() && setlist.preloadAhead > 0)
        {
            out.nextReady = 0;
            if (const auto warm = setlistPreloads.find (next.rackRecordId); warm != setlistPreloads.end()
                && warm->second.total > 0)
                out.nextReady = juce::jlimit (0, 100, (warm->second.ready + warm->second.failed) * 100 / warm->second.total);
        }
    }
    return out;
}

void InstrumentHostService::noteSongLoaded (const juce::String& itemId, double seconds, bool preloaded, bool timedOut)
{
    if (itemId.isEmpty())
        return;
    auto& entry = soundcheckEntries[itemId];
    entry.loadSeconds = juce::jmax (0.0, seconds);
    entry.loadPreloaded = preloaded;
    entry.loadTimedOut = timedOut;
    entry.loadedAt = juce::Time::currentTimeMillis();
}

bool InstrumentHostService::setlistPreloadsAhead() const
{
    return rack.getPerformance().setlist.preloadAhead > 0;
}

juce::Array<InstrumentHostService::SurfaceSoundcheckSong> InstrumentHostService::surfaceSoundcheck()
{
    juce::Array<SurfaceSoundcheckSong> songs;
    if (! entitlements().allows (licensing::Feature::scenesAndSetlists))
        return songs;
    const auto decibels = [] (double linear) { return linear > 1.0e-6 ? 20.0 * std::log10 (linear) : -120.0; };
    const auto& items = rack.getPerformance().setlist.items;
    for (int i = 0; i < items.size(); ++i)
    {
        const auto& item = items.getReference (i);
        SurfaceSoundcheckSong song;
        song.name = item.name.isNotEmpty() ? item.name : "Song " + juce::String (i + 1);
        if (const auto found = soundcheckEntries.find (item.itemId); found != soundcheckEntries.end())
        {
            const auto& result = found->second;
            song.loadSeconds = result.loadSeconds;
            song.loadPreloaded = result.loadPreloaded;
            song.loadTimedOut = result.loadTimedOut;
            song.checked = result.checkedAt > 0;
            song.basis = result.basis;
            song.problems = result.issues;
            // The song being measured is read live, as the app's soundcheck reads it.
            const auto& level = item.itemId == soundcheckItemId ? soundcheckReading : result.level;
            song.measured = level.samples > 0 && ! level.invalid;
            if (song.measured)
            {
                song.rmsDb = decibels (std::sqrt (level.energy / (double) level.samples));
                song.peakDb = decibels ((double) level.peak);
                song.seconds = level.seconds;
            }
        }
        songs.add (song);
    }
    return songs;
}

std::vector<std::pair<int, int>> InstrumentHostService::surfaceHeldNotes()
{
    std::map<int, int> notes;
    {
        const std::scoped_lock lock (midiActivityLock);
        for (const auto& [device, health] : midiInputHealth)
        {
            juce::ignoreUnused (device);
            for (const auto& [key, since] : health.heldNotes)
            {
                juce::ignoreUnused (since);
                const auto velocity = health.heldVelocities.find (key);
                auto& held = notes[key & 0xff];
                held = juce::jmax (held, velocity != health.heldVelocities.end() ? velocity->second : 100);
            }
        }
    }
    return { notes.begin(), notes.end() };
}

InstrumentHostService::SurfaceMeters InstrumentHostService::takeSurfaceMeters()
{
    std::map<juce::String, std::pair<float, float>> peaks;
    {
        const std::scoped_lock lock (surfaceMeterLock);
        peaks.swap (surfaceMeterPeaks);
    }
    const auto peakOf = [&peaks] (const juce::String& id)
    {
        const auto at = peaks.find (id);
        return at != peaks.end() ? at->second : std::pair<float, float> { 0.0f, 0.0f };
    };

    SurfaceMeters out;
    const auto& performance = rack.getPerformance();
    for (int i = 0; i < performance.parts.size(); ++i)
    {
        const auto& part = performance.parts.getReference (i);
        SurfaceMeterPart row;
        row.id = part.partId;
        // A part has no name of its own: its sound, else its plug-in, else its port (as LAYERS).
        row.name = part.lastPresetName.isNotEmpty() ? part.lastPresetName
                 : part.pluginName.isNotEmpty()     ? part.pluginName
                 : part.midiOutputName.isNotEmpty() ? part.midiOutputName
                                                    : "Part " + juce::String (i + 1);
        std::tie (row.left, row.right) = peakOf (part.partId);
        row.volume = part.volume;
        row.muted = part.mute;
        row.enabled = part.enabled;
        out.parts.push_back (row);
    }
    std::tie (out.masterLeft, out.masterRight) = peakOf ("@master");
    out.masterVolume = performance.masterLevel;
    return out;
}

InstrumentHostService::SurfaceDiscover InstrumentHostService::surfaceDiscover (const juce::String& kind, int count)
{
    ensureLibrary();
    SurfaceDiscover out;

    // What you load, and how much of the library you never have: the same two counts the Sounds
    // page gives, so the keyboard and the app cannot disagree about either.
    juce::Array<const LibraryRecord*> loaded;
    for (const auto& record : library.allRecords())
    {
        if (record.hidden)
            continue;
        if (record.loadCount <= 0)
            ++out.neverOpened;
        else if (record.sonic.measured && ! record.sonic.silent)
            loaded.add (&record);
    }
    out.regularsCounted = loaded.size();
    std::stable_sort (loaded.begin(), loaded.end(),
                      [] (const LibraryRecord* a, const LibraryRecord* b) { return a->loadCount > b->loadCount; });
    for (int i = 0; i < juce::jmin (loaded.size(), 48); ++i)
        out.regulars.add ({ loaded[i]->sonic.brightness, loaded[i]->sonic.attack });

    const auto centre = habitualProfile (library);
    out.enough = centre.measured;
    if (! out.enough)
        return out;   // not enough to go on is the answer, and the page says so
    out.centreBrightness = centre.brightness;
    out.centreAttack = centre.attack;

    // The kinds come from a longer list than the page shows, so keeping to one still finds some.
    const auto matches = unplayedLikeHabits (library, 200, libraryAvailability());
    std::map<juce::String, int> kindCounts;
    for (const auto& match : matches)
        if (match.record->category.isNotEmpty())
            ++kindCounts[match.record->category];
    std::vector<std::pair<juce::String, int>> kinds (kindCounts.begin(), kindCounts.end());
    std::stable_sort (kinds.begin(), kinds.end(), [] (const auto& a, const auto& b) { return a.second > b.second; });
    for (const auto& [name, n] : kinds)
    {
        juce::ignoreUnused (n);
        if (out.kinds.size() < 12)
            out.kinds.add (name);
    }

    for (const auto& match : matches)
    {
        if (out.sounds.size() >= count)
            break;
        const auto& record = *match.record;
        if (kind.isNotEmpty() && record.category != kind)
            continue;
        SurfaceDiscoverSound sound;
        sound.recordId = record.recordId;
        sound.name = record.name;
        sound.instrument = record.instrument;
        sound.category = record.category;
        sound.brightness = record.sonic.brightness;
        sound.attack = record.sonic.attack;
        sound.percent = juce::roundToInt (100.0f * (1.0f - match.distance));
        sound.kept = record.user.favourite;
        // Which of your regulars it is like: the recommendation says what it is built on, so it
        // can be argued with.
        auto nearest = 2.0f;
        for (const auto* regular : loaded)
            if (const auto d = sonicDistance (regular->sonic, record.sonic); d < nearest)
            {
                nearest = d;
                sound.likeName = regular->name;
                sound.likeLoads = regular->loadCount;
            }
        out.sounds.add (sound);
    }
    return out;
}

juce::var InstrumentHostService::soundcheckPayload()
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("activeItemId", soundcheckItemId);
    root->setProperty ("currentItemId", soundcheckCurrentItem());
    root->setProperty ("blockedReason", soundcheckBlockedReason());
    juce::Array<juce::var> entries;
    juce::StringArray retained;
    for (const auto& item : rack.getPerformance().setlist.items)
    {
        retained.add (item.itemId);
        const auto found = soundcheckEntries.find (item.itemId);
        if (found == soundcheckEntries.end()) continue;
        const auto& result = found->second;
        auto* row = new juce::DynamicObject();
        row->setProperty ("itemId", item.itemId);
        row->setProperty ("checkedAt", (double) result.checkedAt);
        row->setProperty ("basis", result.basis);
        juce::Array<juce::var> issues;
        for (const auto& issue : result.issues) issues.add (issue);
        row->setProperty ("issues", issues);
        const bool measuring = item.itemId == soundcheckItemId;
        const auto& level = measuring ? soundcheckReading : result.level;
        const bool measured = level.samples > 0 && ! level.invalid;
        row->setProperty ("measured", measured);
        row->setProperty ("measuredAt", (double) result.measuredAt);
        row->setProperty ("peak", measured ? (double) level.peak : 0.0);
        row->setProperty ("rms", measured ? std::sqrt (level.energy / (double) level.samples) : 0.0);
        row->setProperty ("seconds", level.seconds);
        row->setProperty ("error", result.measurementError);
        row->setProperty ("loadSeconds", result.loadSeconds);
        row->setProperty ("loadPreloaded", result.loadPreloaded);
        row->setProperty ("loadTimedOut", result.loadTimedOut);
        row->setProperty ("loadedAt", (double) result.loadedAt);
        entries.add (juce::var (row));
    }
    for (auto it = soundcheckEntries.begin(); it != soundcheckEntries.end();)
        if (! retained.contains (it->first)) it = soundcheckEntries.erase (it); else ++it;
    root->setProperty ("entries", entries);
    return juce::var (root);
}

void InstrumentHostService::refreshSetlistPreloads()
{
    // A saved Pro show may be opened later under the working Free edition. Its document is
    // retained, but the hidden warm pool must obey the same entitlement as Setlist itself.
    if (! entitlements().allows (licensing::Feature::scenesAndSetlists))
    {
        setlistPreloads.clear();
        setlistPreloadQueue.clear();
        return;
    }

    const auto& setlist = rack.getPerformance().setlist;
    juce::StringArray wanted;
    const auto first = setlist.currentIndex + 1;
    for (int offset = 0; offset < setlist.preloadAhead; ++offset)
    {
        const auto index = first + offset;
        if (juce::isPositiveAndBelow (index, setlist.items.size()))
        {
            const auto& id = setlist.items.getReference (index).rackRecordId;
            if (id.isNotEmpty())
                wanted.addIfNotAlreadyThere (id);
        }
    }

    for (auto it = setlistPreloads.begin(); it != setlistPreloads.end();)
        if (! wanted.contains (it->first))
            it = setlistPreloads.erase (it);
        else
            ++it;

    for (auto it = setlistPreloadQueue.begin(); it != setlistPreloadQueue.end();)
        if (! wanted.contains (it->recordId))
            it = setlistPreloadQueue.erase (it);
        else
            ++it;

    if (wanted.isEmpty())
        return;

    ensureLibrary();
    for (const auto& recordId : wanted)
    {
        if (setlistPreloads.find (recordId) != setlistPreloads.end())
            continue;

        SetlistPreloadRig warm;
        warm.recordId = recordId;
        const auto* record = library.find (recordId);
        if (record == nullptr || record->type != "rack")
        {
            warm.error = "Rack capture is no longer in the Library.";
            warm.failed = 1;
            setlistPreloads.emplace (recordId, std::move (warm));
            continue;
        }
        warm.name = record->name;

        Performance manifest;
        if (! Performance::fromVar (juce::JSON::parse (record->rackManifestJson), manifest))
        {
            warm.error = "Rack capture manifest is damaged.";
            warm.failed = 1;
            setlistPreloads.emplace (recordId, std::move (warm));
            continue;
        }

        struct Spec { juce::String targetId, ceId, state; bool effect = false; };
        juce::Array<Spec> specs;
        for (const auto& part : manifest.parts)
        {
            if (! part.hardware && part.pluginCeId.isNotEmpty())
                specs.add ({ part.partId, part.pluginCeId, part.stateBlobBase64, false });
            for (const auto& slot : part.effects)
                if (slot.pluginCeId.isNotEmpty())
                    specs.add ({ slot.effectId, slot.pluginCeId, slot.stateBlobBase64, true });
        }
        const auto appendEffects = [&specs] (const auto& chains)
        {
            for (const auto& chain : chains)
                for (const auto& slot : chain.effects)
                    if (slot.pluginCeId.isNotEmpty())
                        specs.add ({ slot.effectId, slot.pluginCeId, slot.stateBlobBase64, true });
        };
        appendEffects (manifest.returns);
        appendEffects (manifest.buses);
        for (const auto& slot : manifest.masterEffects)
            if (slot.pluginCeId.isNotEmpty())
                specs.add ({ slot.effectId, slot.pluginCeId, slot.stateBlobBase64, true });

        warm.total = specs.size();
        setlistPreloads.emplace (recordId, std::move (warm));
        auto& inserted = setlistPreloads.at (recordId);
        for (const auto& spec : specs)
        {
            SetlistPreloadJob job;
            job.recordId = recordId;
            job.targetId = spec.targetId;
            job.ceId = spec.ceId;
            job.stateBlobBase64 = spec.state;
            job.effect = spec.effect;

            juce::String refusal;
            {
                const std::scoped_lock lock (catalogLock);
                const ModuleRecord* module = nullptr;
                const auto* plugin = findClass (spec.ceId, &module);
                if (plugin == nullptr || module == nullptr)
                    refusal = "Plug-in is not in the catalogue: " + spec.ceId;
                else if (const auto why = module->unavailableReason(); why.isNotEmpty())
                    refusal = "Module is " + why + ": " + module->path;
                else if (const auto blocked = safeModeRefusal (module->path); blocked.isNotEmpty())
                    refusal = plugin->name + " was " + blocked;
                else
                {
                    job.descriptionXml = plugin->descriptionXml;
                    job.modulePath = module->path;
                    job.name = plugin->name;
                }
            }

            if (refusal.isNotEmpty() || options.instantiate == nullptr)
            {
                ++inserted.failed;
                if (inserted.error.isEmpty())
                    inserted.error = refusal.isNotEmpty() ? refusal
                                                           : "No plug-in instantiator is configured.";
                continue;
            }
            setlistPreloadQueue.push_back (std::move (job));
        }
    }

    pumpSetlistPreloadQueue();
}

void InstrumentHostService::pumpSetlistPreloadQueue()
{
    // A test instantiator may complete inline. Its callback asks for the next job just like
    // an asynchronous factory does; this guard lets the outer loop advance instead of
    // recursively nesting once per plug-in in a large rack.
    if (setlistPreloadPumpActive)
        return;
    const juce::ScopedValueSetter<bool> pumping (setlistPreloadPumpActive, true);

    while (! setlistPreloadBusy && ! setlistPreloadQueue.empty())
    {
        auto job = std::move (setlistPreloadQueue.front());
        setlistPreloadQueue.pop_front();
        if (setlistPreloads.find (job.recordId) == setlistPreloads.end())
            continue;

        setlistPreloadBusy = true;
        if (activeMarker != nullptr)
            activeMarker->markActive (job.modulePath, job.name);
        if (recovery != nullptr)
            recovery->beginOperation ("preloadPlugin", job.name);

        options.instantiate (job.descriptionXml, options.sampleRate, options.blockSize,
            [this, aliveToken = alive, job]
            (std::unique_ptr<juce::AudioProcessor> processor, const juce::String& instantiateError)
            {
                if (! aliveToken->load())
                    return;

                juce::String error = instantiateError;
                try
                {
                    if (processor != nullptr)
                    {
                        if (job.stateBlobBase64.isNotEmpty())
                        {
                            juce::MemoryOutputStream decoded;
                            if (! juce::Base64::convertFromBase64 (decoded, job.stateBlobBase64))
                                error = "Stored state is damaged.";
                            else
                                processor->setStateInformation (decoded.getData(),
                                                                (int) decoded.getDataSize());
                        }
                        if (error.isEmpty())
                        {
                            // Construction is usually the expensive half, but preparing here
                            // also pays lazy allocation before the song change. The graph may
                            // prepare it again when attached; JUCE processors must support that.
                            processor->setRateAndBufferSizeDetails (options.sampleRate,
                                                                    options.blockSize);
                            processor->prepareToPlay (options.sampleRate, options.blockSize);
                            processor->suspendProcessing (true);
                            prewarmWorkerEditorIfIdle (processor.get(), 0);
                        }
                    }
                }
                catch (const std::exception& e)
                {
                    processor.reset();
                    error = e.what();
                }
                catch (...)
                {
                    processor.reset();
                    error = "Plug-in threw while its preloaded state was prepared.";
                }

                if (activeMarker != nullptr)
                    activeMarker->clear();
                if (recovery != nullptr)
                    recovery->endOperation();

                if (auto it = setlistPreloads.find (job.recordId); it != setlistPreloads.end())
                {
                    if (processor != nullptr && error.isEmpty())
                    {
                        WarmSetlistProcessor warm;
                        warm.ceId = job.ceId;
                        warm.effect = job.effect;
                        warm.processor = std::move (processor);
                        it->second.processors[job.targetId] = std::move (warm);
                        ++it->second.ready;
                    }
                    else
                    {
                        ++it->second.failed;
                        if (it->second.error.isEmpty())
                            it->second.error = error.isNotEmpty() ? error
                                                                 : "Plug-in construction failed.";
                    }
                }

                setlistPreloadBusy = false;
                emitState();
                pumpSetlistPreloadQueue();
            });

        // A production instantiator returns with the callback pending. Test factories may
        // complete inline; in that case the loop immediately advances to the next job.
        if (setlistPreloadBusy)
            return;
    }
}

std::unique_ptr<juce::AudioProcessor> InstrumentHostService::takePreloadedProcessor (
    const juce::String& targetId, const juce::String& ceId, bool effect)
{
    if (consumingSetlistPreloadRecordId.isEmpty())
        return {};
    const auto rig = setlistPreloads.find (consumingSetlistPreloadRecordId);
    if (rig == setlistPreloads.end())
        return {};
    const auto found = rig->second.processors.find (targetId);
    if (found == rig->second.processors.end()
        || found->second.ceId != ceId || found->second.effect != effect)
        return {};
    auto processor = std::move (found->second.processor);
    rig->second.processors.erase (found);
    if (processor != nullptr)
        processor->suspendProcessing (false);
    return processor;
}

bool InstrumentHostService::rackProcessorsReady() const
{
    const auto& model = rack.getPerformance();
    for (const auto& part : model.parts)
    {
        if (! part.hardware && part.pluginCeId.isNotEmpty() && ! rack.partHasInstrument (part.partId))
            return false;
        for (const auto& slot : part.effects)
            if (slot.pluginCeId.isNotEmpty() && rack.getEffect (slot.effectId) == nullptr)
                return false;
    }
    const auto effectsReady = [this] (const auto& chains)
    {
        for (const auto& chain : chains)
            for (const auto& slot : chain.effects)
                if (slot.pluginCeId.isNotEmpty() && rack.getEffect (slot.effectId) == nullptr)
                    return false;
        return true;
    };
    if (! effectsReady (model.returns) || ! effectsReady (model.buses))
        return false;
    for (const auto& slot : model.masterEffects)
        if (slot.pluginCeId.isNotEmpty() && rack.getEffect (slot.effectId) == nullptr)
            return false;
    return true;
}

void InstrumentHostService::tickPendingSetlistRecall()
{
    if (! pendingSetlistRecall.active)
        return;
    const auto timedOut = juce::Time::getMillisecondCounterHiRes()
                        - pendingSetlistRecall.startedMs > 15000.0;
    if (! rackProcessorsReady() && ! timedOut)
        return;

    const auto recall = pendingSetlistRecall;
    pendingSetlistRecall = {};
    noteSongLoaded (recall.itemId, (juce::Time::getMillisecondCounterHiRes() - recall.loadStartedMs) / 1000.0,
                    recall.preloaded, timedOut && ! rackProcessorsReady());
    if (recall.sceneId.isNotEmpty() && ! launchScene (recall.sceneId))
        emitError ("The song loaded, but its requested scene is no longer available.");
    if (recall.pageId.isNotEmpty())
    {
        currentSurfacePageId = recall.pageId;
        requestedSurfacePageId = recall.pageId;
    }
    requestedSurfacePageForSong = requestedSurfacePageId.isNotEmpty();   // its scene's page too
    if (timedOut && ! rackProcessorsReady())
        emitError ("The song opened after the preload timeout; unavailable plug-ins remain visible for repair.");
    emitState();
}

void InstrumentHostService::drainProcessorFailures()
{
    const auto failures = rack.takeProcessorFailures();
    if (failures.isEmpty())
        return;

    const auto& settings = rack.getPerformance().automaticFailover;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    for (const auto& failure : failures)
    {
        // Stop every direct UI path into the failed vendor object before scheduling a new
        // one. The graph guard has already made audio safe, but an open editor or parameter
        // listener could otherwise keep calling the object during the retry delay.
        std::map<juce::String, float> lastKnownValues;
        if (const auto found = partParameters.find (failure.targetId);
            found != partParameters.end())
            lastKnownValues = found->second.lastKnownValues;
        partParameters.erase (failure.targetId);
        touchedParametersByTarget.erase (failure.targetId);
        if (editorTargetIds.contains (failure.targetId))
            hideEditor (failure.targetId);
        if (floatingEditorIds.contains (failure.targetId))
        {
            floatingEditorIds.removeString (failure.targetId);
            if (options.editorWindows.close != nullptr)
                options.editorWindows.close (failure.targetId);
        }

        auto& retry = failovers[failure.targetId];
        const auto failedCeId = targetClassCeId (failure.targetId);
        constexpr double recoveryStabilityWindowMs = 10000.0;
        const auto repeatedImmediateFailure = retry.targetId == failure.targetId
            && retry.ceId == failedCeId && retry.state == "recovered"
            && retry.recoveredAtMs > 0.0
            && now - retry.recoveredAtMs < recoveryStabilityWindowMs;
        const auto precedingAttempts = retry.attempts;
        retry.targetId = failure.targetId;
        retry.ceId = failedCeId;
        retry.name = failure.name.isNotEmpty() ? failure.name : failure.targetId;
        retry.effect = failure.effect;
        retry.error = "The processor failed, disconnected or missed its audio deadline and was taken out of the audio path.";
        retry.attempts = repeatedImmediateFailure ? precedingAttempts : 0;
        retry.recoveredAtMs = 0.0;
        retry.state = ! settings.enabled ? "bypassed"
                    : retry.attempts >= settings.maxAttempts ? "failed"
                                                             : "waiting";
        retry.nextAttemptMs = retry.state == "waiting" ? now + settings.retryDelayMs : 0.0;
        retry.parameterValues = std::move (lastKnownValues);

        auto* event = new juce::DynamicObject();
        event->setProperty ("targetId", retry.targetId);
        event->setProperty ("name", retry.name);
        event->setProperty ("effect", retry.effect);
        event->setProperty ("automatic", settings.enabled);
        emitScriptEvent ("pluginFailover", juce::var (event));
    }
    emitState();
}

void InstrumentHostService::tickAutomaticFailover()
{
    const auto& settings = rack.getPerformance().automaticFailover;
    if (! settings.enabled)
        return;
    const auto now = juce::Time::getMillisecondCounterHiRes();

    juce::StringArray due;
    for (const auto& [targetId, retry] : failovers)
        if (retry.state == "waiting" && retry.nextAttemptMs <= now)
            due.add (targetId);

    for (const auto& targetId : due)
        beginFailoverAttempt (targetId);
}

void InstrumentHostService::beginFailoverAttempt (const juce::String& targetId)
{
    const auto found = failovers.find (targetId);
    if (found == failovers.end() || found->second.state != "waiting")
        return;

    auto& retry = found->second;
    const auto ceId = targetClassCeId (targetId);
    if (retry.ceId.isEmpty() || ceId != retry.ceId)
    {
        // The target was removed or deliberately replaced while its retry was queued. That user
        // action is the resolution; an old incident must never reload over the new choice.
        failovers.erase (found);
        emitState();
        return;
    }

    retry.state = "loading";
    ++retry.attempts;
    emitState();
    const auto completion = [this, targetId] (bool ok, const juce::String& error)
    {
        const auto current = failovers.find (targetId);
        if (current == failovers.end())
            return;
        auto& state = current->second;
        if (targetClassCeId (targetId) != state.ceId)
        {
            failovers.erase (current);
            emitState();
            return;
        }
        if (ok)
        {
            // commitLoad restored the last opaque state and attachParameters rebuilt the stable
            // registry before this callback. Overlay the freshest observed values by ID. Active
            // modulation destinations are excluded because attachParameters has already rebuilt
            // their current value from the persisted base and live source.
            for (const auto& [parameterId, value] : state.parameterValues)
            {
                bool modulated = false;
                for (const auto& route : rack.getPerformance().modulationRoutes)
                    modulated = modulated || (route.targetId == targetId
                                           && route.parameterId == parameterId);
                if (! modulated)
                    writeTargetValueRaw (targetId, parameterId, value);
            }
            state.state = "recovered";
            state.error.clear();
            state.recoveredAtMs = juce::Time::getMillisecondCounterHiRes();
        }
        else
        {
            const auto& policy = rack.getPerformance().automaticFailover;
            state.error = error;
            if (! policy.enabled)
            {
                state.state = "bypassed";
                state.nextAttemptMs = 0.0;
            }
            else if (state.attempts >= policy.maxAttempts)
                state.state = "failed";
            else
            {
                state.state = "waiting";
                const auto multiplier = 1 << juce::jmin (4, state.attempts - 1);
                state.nextAttemptMs = juce::Time::getMillisecondCounterHiRes()
                                    + policy.retryDelayMs * multiplier;
            }
        }
        emitState();
    };

    if (retry.effect)
        requestEffect (targetId, ceId, completion, true);
    else
        requestInstrument (targetId, ceId, {}, completion, true);
}

void InstrumentHostService::retryFailedProcessor (const juce::String& targetId)
{
    const auto found = failovers.find (targetId);
    if (found == failovers.end())
    {
        emitError ("That failed plug-in is no longer in the recovery list.");
        return;
    }
    found->second.state = "waiting";
    found->second.attempts = 0;
    found->second.recoveredAtMs = 0.0;
    found->second.nextAttemptMs = juce::Time::getMillisecondCounterHiRes();
    // A manual retry remains available when automatic attempts are disabled. Turning the
    // policy off means "do not keep trying on your own", not "disable the repair button".
    beginFailoverAttempt (targetId);
}

juce::String InstrumentHostService::slotDisplayName (const ControlBinding& binding, bool resolved) const
{
    if (binding.label.isNotEmpty())
        return binding.label;

    if (isVirtualParameterId (binding.parameterId))
        return virtualParameterName (binding.partId, binding.parameterId);

    if (resolved)
        if (const auto it = partParameters.find (binding.partId); it != partParameters.end())
            if (const auto* d = it->second.inventory.find (binding.parameterId))
                return d->name;

    return binding.parameterId;
}

float InstrumentHostService::slotPositionFor (const ControlBinding& binding, float parameterValue)
{
    const auto span = binding.rangeMax - binding.rangeMin;
    const auto positioned = span != 0.0f
                              ? juce::jlimit (0.0f, 1.0f, (parameterValue - binding.rangeMin) / span)
                              : 0.0f;
    return binding.inverted ? 1.0f - positioned : positioned;
}

juce::Array<InstrumentHostService::SurfaceSlot> InstrumentHostService::surfaceSlots (const juce::String& pageId) const
{
    juce::Array<SurfaceSlot> out;
    const auto* page = rack.getPerformance().findPage (pageId);
    if (page == nullptr)
        return out;

    auto* self = const_cast<InstrumentHostService*> (this);
    for (const auto& slot : page->slots)
    {
        const auto& b = slot.binding;
        SurfaceSlot view;
        view.slotId = slot.slotId;
        view.assigned = ! b.isEmpty();
        view.resolved = bindingResolves (b);
        view.displayName = view.assigned ? slotDisplayName (b, view.resolved) : juce::String();

        if (view.resolved)
        {
            if (isVirtualParameterId (b.parameterId))
            {
                view.valueText = virtualParameterText (b.partId, b.parameterId);
                view.position = slotPositionFor (b, virtualParameterValue (b.partId, b.parameterId));
            }
            else if (auto* parameter = self->resolveParameter (b.partId, b.parameterId))
            {
                view.valueText = parameter->getCurrentValueAsText();
                view.position = slotPositionFor (b, parameter->getValue());
            }
        }

        out.add (std::move (view));
    }

    return out;
}

bool InstrumentHostService::moveSurfaceFader (const juce::String& pageId, int faderIndex, float position,
                                              float minimum, float maximum)
{
    const auto* page = rack.getPerformance().findPage (pageId);
    if (page == nullptr)
        return false;
    const auto* slot = page->findSurfaceSlot ("fader", faderIndex, page->faderLayers.active);
    if (slot == nullptr || slot->binding.isEmpty() || ! bindingResolves (slot->binding))
        return false;

    const auto binding = slot->binding;
    const auto slotId = slot->slotId;
    auto& pickup = faderPickups[std::make_pair (pageId, slotId)];
    if (! pickup.accept (position, controlBindingPosition (binding), minimum, maximum))
        return false;

    writeMappedBinding (binding, position);
    pickup.written (controlBindingPosition (binding));
    auto* action = new juce::DynamicObject();
    action->setProperty ("cmd", "setControlSlotValue");
    action->setProperty ("pageId", pageId);
    action->setProperty ("slotId", slotId);
    action->setProperty ("value", position);
    recordPerformanceAction (juce::var (action));
    const auto positioned = binding.inverted ? 1.0f - position : position;
    recordGestureValue (binding.partId, binding.parameterId,
                        binding.rangeMin + positioned * (binding.rangeMax - binding.rangeMin));
    return true;
}

int InstrumentHostService::stepFaderLayer (const juce::String& pageId, int delta)
{
    const auto layer = rack.stepFaderLayer (pageId, delta);
    if (layer >= 0)
        surfaceLayerChanged (pageId);
    return layer;
}

juce::String InstrumentHostService::hardwarePageId() const
{
    const auto& pages = rack.getPerformance().pages;
    if (currentSurfacePageId.isNotEmpty() && rack.getPerformance().findPage (currentSurfacePageId) != nullptr)
        return currentSurfacePageId;
    return pages.isEmpty() ? juce::String() : pages.getReference (0).pageId;
}

void InstrumentHostService::loadMackieSection()
{
    const auto stored = juce::JSON::parse (mackieSectionFile());
    mackieSection.store (stored.isObject() ? (bool) stored.getProperty ("enabled", true) : true);
}

bool InstrumentHostService::saveMackieSection() const
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("enabled", mackieSection.load());
    return writeTextAtomically (mackieSectionFile(), juce::JSON::toString (juce::var (root)));
}

// The keys are the ones the app's state already uses for the same flags ("surfacePages").
void InstrumentHostService::loadSurfacePages()
{
    const auto stored = juce::JSON::parse (surfacePagesFile());
    if (! stored.isObject())
        return;   // never saved: every page off, as before
    applySurfacePagesVar (stored);
}

void InstrumentHostService::applySurfacePagesVar (const juce::var& stored)
{
    const auto on = [&stored] (const char* key) { return (bool) stored.getProperty (key, false); };
    const int skin = stored.getProperty ("skin", 0);
    surfaceSkin = juce::isPositiveAndBelow (skin, numControlSkins) ? skin : 0;
    surfaceSoundcheckPage = on ("soundcheck");
    surfaceLayersPage     = on ("layers");
    surfaceDiscoverPage   = on ("discover");
    surfaceCuePage        = on ("cue");
    surfaceChangesPage    = on ("changes");
    surfaceMetersPage     = on ("meters");
    surfaceLivePage       = on ("live");
}

bool InstrumentHostService::saveSurfacePages() const
{
    return writeTextAtomically (surfacePagesFile(), juce::JSON::toString (surfacePagesVar()));
}

juce::var InstrumentHostService::surfacePagesVar() const
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("skin", surfaceSkin);
    root->setProperty ("soundcheck", surfaceSoundcheckPage);
    root->setProperty ("layers",     surfaceLayersPage);
    root->setProperty ("discover",   surfaceDiscoverPage);
    root->setProperty ("cue",        surfaceCuePage);
    root->setProperty ("changes",    surfaceChangesPage);
    root->setProperty ("meters",     surfaceMetersPage);
    root->setProperty ("live",       surfaceLivePage);
    return juce::var (root);
}

void InstrumentHostService::drainMackieEvents()
{
    std::vector<PendingMackie> events;
    {
        const std::scoped_lock lock (midiActivityLock);
        events.swap (pendingMackie);
    }
    if (events.empty())
        return;

    const auto pageId = hardwarePageId();
    bool moved = false;
    for (const auto& queued : events)
    {
        const auto& event = queued.event;
        switch (event.kind)
        {
            case mackie::Event::Kind::fader:
                if (event.fromCtrl49 && onCtrl49Fader && onCtrl49Fader(event.index,event.value,queued.minimum,queued.maximum)) break;
                moved = moveSurfaceFader (pageId, event.index, event.value, queued.minimum, queued.maximum) || moved;
                break;
            case mackie::Event::Kind::button:
                if (event.ctrl49Blue && onCtrl49BlueButton && onCtrl49BlueButton (event.index, event.down))
                    break;
                pressSurfaceControl (pageId, "button", event.index, event.down);
                break;
            case mackie::Event::Kind::bank:
                if (event.down && !(event.fromCtrl49 && onCtrl49Bank && onCtrl49Bank(event.step)))
                    stepFaderLayer (pageId, event.step);
                break;
            case mackie::Event::Kind::transport:
            {
                // Play, stop and back to the start: what HoSTage's transport can do. Forward
                // and record have nothing to drive yet and are left alone.
                if (! event.down)
                    break;
                auto* command = new juce::DynamicObject();
                const juce::var owned (command);
                if (event.index == mackie::play)
                    command->setProperty ("cmd", "transportPlay");
                else if (event.index == mackie::stop)
                    command->setProperty ("cmd", "transportStop");
                else if (event.index == mackie::rewind)
                {
                    command->setProperty ("cmd", "setTransportPosition");
                    command->setProperty ("ppq", 0.0);
                }
                else
                    break;
                handleCommand (owned);
                break;
            }
            case mackie::Event::Kind::none:
                break;
        }
    }

    // A fader that wrote a virtual parameter (a part's level, a send) changed the manifest,
    // and every move changes what the drawing shows: one announce per drain, as for knobs.
    if (moved)
    {
        savePerformance();
        emitState();
    }
}

int InstrumentHostService::cyclePadLayer (const juce::String& pageId, int padIndex)
{
    const auto layer = rack.cyclePadLayer (pageId, padIndex);
    if (layer >= 0)
        surfaceLayerChanged (pageId);
    return layer;
}

void InstrumentHostService::surfaceLayerChanged (const juce::String& pageId)
{
    // The pad now answers to another slot's binding, so the listening set and any pickup
    // waiting on the old one are both stale.
    for (auto it = midiPickups.begin(); it != midiPickups.end();)
        it = it->first.first == pageId ? midiPickups.erase (it) : std::next (it);
    for (auto it = faderPickups.begin(); it != faderPickups.end();)
        it = it->first.first == pageId ? faderPickups.erase (it) : std::next (it);
    refreshSlotNoteListening();
    savePerformance();
    emitState();
}

juce::String InstrumentHostService::surfaceChordsPart() const
{
    const auto padsOn = [this] (const juce::String& partId)
    {
        const auto live = rack.chordsLive (partId);
        if (! live.present)
            return false;
        for (const auto chord : live.padChords)
            if (chord >= 0)
                return true;
        return false;
    };
    const auto& performance = rack.getPerformance();
    if (performance.focusedPartId.isNotEmpty() && padsOn (performance.focusedPartId))
        return performance.focusedPartId;
    for (const auto& part : performance.parts)
        if (padsOn (part.partId))
            return part.partId;
    return {};
}

bool InstrumentHostService::padIsFree (const juce::String& pageId, int padIndex) const
{
    const auto* page = rack.getPerformance().findPage (pageId);
    if (page == nullptr)
        return false;
    const auto* slot = page->findSurfaceSlot ("pad", padIndex, page->activePadLayer (padIndex));
    return slot == nullptr || (slot->binding.isEmpty() && slot->midiCc < 0 && slot->midiNote < 0);
}

bool InstrumentHostService::pressSurfacePad (const juce::String& pageId, int padIndex, bool down,
                                             int velocity, int bank)
{
    if (pressSurfaceControl (pageId, "pad", padIndex, down))
        return true;
    if (! padIsFree (pageId, padIndex) || ! juce::isPositiveAndBelow (padIndex - 1, 8))
        return false;
    auto& held = surfaceChordPadsHeld[(size_t) (padIndex - 1)];
    if (! down)
    {
        if (held.first.isEmpty())
            return false;
        const auto released = rack.triggerChordPad (held.first, {}, held.second, 0);
        held = {};
        return released;
    }
    const auto partId = surfaceChordsPart();
    if (partId.isEmpty())
        return false;
    held = { partId, juce::jlimit (0, 3, bank) * 8 + padIndex - 1 };
    return rack.triggerChordPad (partId, {}, held.second, juce::jlimit (1, 127, velocity));
}

int InstrumentHostService::padLight (const juce::String& pageId, int padIndex, int bank) const
{
    if (padIsFree (pageId, padIndex) && juce::isPositiveAndBelow (padIndex - 1, 8))
        if (const auto partId = surfaceChordsPart(); partId.isNotEmpty())
        {
            const auto live = rack.chordsLive (partId);
            const auto pad = juce::jlimit (0, 3, bank) * 8 + padIndex - 1;
            const auto chord = live.padChords[pad];
            if (chord < 0)
                return 0;
            // A chord's colour is its root around the circle of fifths, so neighbouring keys
            // get neighbouring colours and the same chord is the same colour on every pad.
            auto root = 0;
            if (const auto* part = rack.getPerformance().findPart (partId))
                for (const auto& slot : part->midiChain)
                    if (slot.type == "chord" && juce::isPositiveAndBelow (chord, slot.fx.chordSet.size()))
                    {
                        const auto& set = slot.fx.chordSet.getReference (chord);
                        root = set.root >= 0 ? set.root : set.notes.isEmpty() ? 0 : set.notes[0];
                        break;
                    }
            const auto hue = (float) (((root % 12) * 7) % 12) / 12.0f;
            const auto sounding = (live.pads & (1u << pad)) != 0;
            return (int) (juce::Colour::fromHSV (hue, 0.9f, sounding ? 1.0f : 0.3f, 1.0f).getARGB() & 0xFFFFFF);
        }
    return padLight (pageId, padIndex);
}

juce::String InstrumentHostService::surfaceChordTitle (int bank) const
{
    const auto partId = surfaceChordsPart();
    if (partId.isEmpty())
        return {};
    const auto live = rack.chordsLive (partId);
    const auto* part = rack.getPerformance().findPart (partId);
    juce::String name;
    if (part != nullptr && live.lastChord >= 0)
        for (const auto& slot : part->midiChain)
            if (slot.type == "chord")
            {
                name = slot.fx.setChordName (live.lastChord);
                break;
            }
    return juce::String (" | ") + juce::String::charToString ((juce::juce_wchar) ('A' + juce::jlimit (0, 3, bank)))
         + (name.isNotEmpty() ? " " + name : juce::String());
}

int InstrumentHostService::padLight (const juce::String& pageId, int padIndex) const
{
    const auto* page = rack.getPerformance().findPage (pageId);
    if (page == nullptr)
        return 0;

    const auto scaled = [] (int rgb, float amount)
    {
        const auto channel = [&] (int shift) { return juce::roundToInt ((float) ((rgb >> shift) & 0xFF) * amount); };
        return (channel (16) << 16) | (channel (8) << 8) | channel (0);
    };

    const auto layer = page->activePadLayer (padIndex);
    const auto* slot = page->findSurfaceSlot ("pad", padIndex, layer);
    const auto colour = slot != nullptr && slot->colour >= 0 ? slot->colour : padLayerColour (layer);

    if (slot == nullptr || slot->binding.isEmpty())
        return page->padLayerCount (padIndex) > 1 ? scaled (colour, 0.1f) : 0;
    if (! bindingResolves (slot->binding))
        return scaled (0xFF0000, 0.3f);
    if (slot->binding.toggle && ! slot->latched)
        return scaled (colour, 0.3f);
    return colour;
}

bool InstrumentHostService::pressSurfaceControl (const juce::String& pageId, const juce::String& kind,
                                                 int index, bool down)
{
    const auto* page = rack.getPerformance().findPage (pageId);
    if (page == nullptr || (kind != "pad" && kind != "button"))
        return false;
    const auto* slot = page->findSurfaceSlot (kind, index, kind == "pad" ? page->activePadLayer (index) : 0);
    if (slot == nullptr || slot->binding.isEmpty() || ! bindingResolves (slot->binding)
        || slot->midiCc >= 0 || slot->midiNote >= 0)
        return false;

    const auto binding = slot->binding;
    const auto slotId = slot->slotId;
    float normalised = down ? 1.0f : 0.0f;
    if (binding.toggle)
    {
        if (! down)
            return false;
        const auto latched = ! slot->latched;
        rack.setSlotLatched (pageId, slotId, latched);
        normalised = latched ? 1.0f : 0.0f;
    }

    writeMappedBinding (binding, normalised);
    auto* action = new juce::DynamicObject();
    action->setProperty ("cmd", "setControlSlotValue");
    action->setProperty ("pageId", pageId);
    action->setProperty ("slotId", slotId);
    action->setProperty ("value", normalised);
    recordPerformanceAction (juce::var (action));
    const auto positioned = binding.inverted ? 1.0f - normalised : normalised;
    recordGestureValue (binding.partId, binding.parameterId,
                        binding.rangeMin + positioned * (binding.rangeMax - binding.rangeMin));
    if (binding.toggle || isVirtualParameterId (binding.parameterId))
        savePerformance();
    emitState();
    return true;
}

bool InstrumentHostService::nudgeControlSlot (const juce::String& pageId, const juce::String& slotId,
                                              int delta)
{
    const auto* page = rack.getPerformance().findPage (pageId);
    const auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr || slot->binding.isEmpty() || ! bindingResolves (slot->binding))
        return false;

    const auto& b = slot->binding;

    float current = 0.0f;
    if (isVirtualParameterId (b.parameterId))
    {
        current = virtualParameterValue (b.partId, b.parameterId);
    }
    else if (auto* parameter = resolveParameter (b.partId, b.parameterId))
    {
        current = parameter->getValue();
    }
    else
    {
        return false;
    }

    const auto position = b.stepped()
        ? b.stepBy (slotPositionFor (b, current), delta)
        : juce::jlimit (0.0f, 1.0f, slotPositionFor (b, current) + (float) delta / 127.0f);
    writeMappedBinding (b, position);
    if (! handlingCommand)
    {
        auto* action = new juce::DynamicObject();
        action->setProperty ("cmd", "setControlSlotValue");
        action->setProperty ("pageId", pageId);
        action->setProperty ("slotId", slotId);
        action->setProperty ("value", position);
        recordPerformanceAction (juce::var (action));
    }
    const auto positioned = b.inverted ? 1.0f - position : position;
    recordGestureValue (b.partId, b.parameterId,
                        b.rangeMin + positioned * (b.rangeMax - b.rangeMin));

    // A virtual nudge changed the manifest (fader, send, macro): persist it and let the UI
    // follow the hardware — plug-in nudges reach the UI through the drain instead.
    if (isVirtualParameterId (b.parameterId))
    {
        savePerformance();
        emitState();
    }
    return true;
}

bool InstrumentHostService::bindingResolves (const ControlBinding& binding) const
{
    if (binding.isEmpty())
        return false;

    // A virtual address belongs to the rack itself, not a plug-in class: it resolves as
    // long as its part/return/macro still exists, whatever the part now hosts.
    if (isVirtualParameterId (binding.parameterId))
        return virtualParameterExists (binding.partId, binding.parameterId);

    // The target may be a rack part or an effect slot; either way the class it CURRENTLY
    // carries must still be the one the binding was assigned against.
    const auto currentClass = targetClassCeId (binding.partId);
    if (currentClass.isEmpty() || currentClass != binding.pluginCeId)
        return false;

    const auto it = partParameters.find (binding.partId);
    return it != partParameters.end()
        && it->second.inventory.find (binding.parameterId) != nullptr;
}

void InstrumentHostService::recompilePerformance()
{
    const auto& performance = rack.getPerformance();

    perf::CompileContext context;
    context.partIndexFor = [this] (const juce::String& partId)
    {
        return rack.partIndexFor (partId);
    };
    context.parameterResolves = [this] (const juce::String& targetId, const juce::String& parameterId,
                                        const juce::String& expectedCeId)
    {
        // The Stage 2 honesty rule, applied to automation: the address must exist AND the
        // target must still carry the class the lane was authored against. A lane that fails
        // this compiles to silence and shows unresolved — it is never retargeted by name.
        if (! targetParameterExists (targetId, parameterId))
            return false;
        if (isVirtualParameterId (parameterId) || expectedCeId.isEmpty())
            return true;
        return targetClassCeId (targetId) == expectedCeId;
    };

    rack.getEngine().setSong (perf::compileSong (performance.patterns, performance.clips, context),
                              ++songGeneration);
}

namespace
{
    struct CapturedMidiNote
    {
        std::int64_t startSample = 0;
        std::int64_t endSample = 0;
        int note = 60;
        int velocity = 100;
        int channel = 1;
    };

    std::vector<CapturedMidiNote> extractCapturedNotes (
        const perf::MidiCaptureJournal::Snapshot& history,
        std::int64_t firstSample, std::int64_t lastSample)
    {
        struct HeldNote
        {
            bool active = false;
            std::int64_t startSample = 0;
            int velocity = 100;
        };

        std::array<std::array<HeldNote, 128>, 16> held {};
        std::vector<CapturedMidiNote> notes;
        notes.reserve (history.events.size() / 2 + 1);

        const auto finishHeld = [&notes] (HeldNote& active, int note, int channel,
                                          std::int64_t endSample)
        {
            if (! active.active)
                return;
            notes.push_back ({ active.startSample, juce::jmax (active.startSample + 1, endSample),
                               note, active.velocity, channel });
            active = {};
        };

        for (const auto& event : history.events)
        {
            if (event.samplePosition < firstSample || event.samplePosition > lastSample)
                continue;
            const auto message = event.message();
            if (! message.isNoteOnOrOff())
                continue;

            const auto channel = juce::jlimit (1, 16, message.getChannel());
            const auto note = juce::jlimit (0, 127, message.getNoteNumber());
            auto& active = held[(size_t) (channel - 1)][(size_t) note];
            if (message.isNoteOn())
            {
                finishHeld (active, note, channel, event.samplePosition);
                active = { true, event.samplePosition,
                           juce::jlimit (1, 127, (int) message.getVelocity()) };
            }
            else
            {
                finishHeld (active, note, channel, event.samplePosition);
            }
        }

        // A key still held when capture closes ends at the loop/take boundary.
        for (int channel = 1; channel <= 16; ++channel)
            for (int note = 0; note < 128; ++note)
                finishHeld (held[(size_t) (channel - 1)][(size_t) note], note, channel,
                            lastSample);

        std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b)
        {
            return a.startSample < b.startSample;
        });
        return notes;
    }

    struct CaptureGrid { int stepCount = 16; int stepsPerBeat = 4; };

    CaptureGrid captureGridFor (double phrasePpq)
    {
        constexpr int candidateRates[] { 16, 12, 8, 6, 4, 3, 2, 1 };
        for (const auto rate : candidateRates)
        {
            const auto steps = juce::jmax (1, (int) std::ceil (phrasePpq * (double) rate));
            if (steps <= 128)
                return { steps, rate };
        }
        return { 128, 1 };
    }

    CaptureGrid freezeGridFor (double phrasePpq)
    {
        // Pattern lengths are rational because every source lane is steps / stepsPerBeat.
        // Prefer a rate that represents the bounced span exactly so the new loop cannot
        // acquire a rounding seam after repeated playback.
        for (int rate = 16; rate >= 1; --rate)
        {
            const auto exactSteps = phrasePpq * (double) rate;
            const auto rounded = (int) std::llround (exactSteps);
            if (rounded >= 1 && rounded <= 128
                && std::abs (exactSteps - (double) rounded) < 1.0e-7)
                return { rounded, rate };
        }
        return captureGridFor (phrasePpq);
    }

    bool channelIsPresent (const std::vector<CapturedMidiNote>& notes, int channel)
    {
        return std::any_of (notes.begin(), notes.end(), [channel] (const auto& note)
        {
            return note.channel == channel;
        });
    }

    perf::Lane makeCaptureLane (int channel, const CaptureGrid& grid,
                                const juce::String& targetPartId, bool multipleChannels)
    {
        perf::Lane lane;
        lane.laneId = juce::Uuid().toDashedString();
        lane.type = perf::LaneType::chord;
        lane.name = multipleChannels ? "Captured notes — Ch " + juce::String (channel)
                                     : "Captured notes";
        lane.targetPartId = targetPartId;
        lane.channel = channel;
        lane.stepCount = grid.stepCount;
        lane.stepsPerBeat = grid.stepsPerBeat;
        lane.resizeSteps();
        return lane;
    }

    void placeCapturedNote (perf::Lane& lane, const CapturedMidiNote& note,
                            std::int64_t captureOrigin, double ppqPerSample,
                            double phaseOffsetPpq = 0.0, double loopLengthPpq = 0.0)
    {
        auto eventPpq = phaseOffsetPpq
                      + (double) (note.startSample - captureOrigin) * ppqPerSample;
        if (loopLengthPpq > 0.0)
        {
            eventPpq = std::fmod (eventPpq, loopLengthPpq);
            if (eventPpq < 0.0)
                eventPpq += loopLengthPpq;
        }

        const auto exactStep = eventPpq * (double) lane.stepsPerBeat;
        const auto roundedStep = (int) std::llround (exactStep);
        const auto stepIndex = loopLengthPpq > 0.0
            ? ((roundedStep % lane.stepCount) + lane.stepCount) % lane.stepCount
            : juce::jlimit (0, lane.stepCount - 1, roundedStep);
        auto& step = lane.steps.getReference (stepIndex);
        const auto durationSteps = (double) (note.endSample - note.startSample)
                                   * ppqPerSample * (double) lane.stepsPerBeat;

        if (! step.active)
        {
            step.note = note.note;
            step.velocity = note.velocity;
            step.microtiming = juce::jlimit (-0.5f, 0.5f,
                                              (float) (exactStep - roundedStep));
            step.gate = juce::jlimit (0.05f, 4.0f, (float) durationSteps);
        }
        else
        {
            step.chordNotes.addIfNotAlreadyThere (step.note);
            step.chordNotes.addIfNotAlreadyThere (note.note);
            step.velocity = juce::jmax (step.velocity, note.velocity);
            step.gate = juce::jmax (step.gate,
                                    juce::jlimit (0.05f, 4.0f, (float) durationSteps));
        }
        step.active = true;
    }

    void appendCapturedEvent (perf::MidiCaptureJournal::Snapshot& capture,
                              const juce::MidiMessage& message,
                              std::int64_t samplePosition)
    {
        const auto* bytes = message.getRawData();
        const auto size = message.getRawDataSize();
        if (bytes == nullptr || size < 1 || size > 3)
            return;

        const auto statusClass = bytes[0] & 0xf0;
        if (statusClass < 0x80 || statusClass > 0xe0)
            return;

        perf::MidiCaptureJournal::Event event;
        event.samplePosition = samplePosition;
        event.packedMessage = (std::uint32_t) size << 24;
        for (int i = 0; i < size; ++i)
            event.packedMessage |= (std::uint32_t) bytes[i] << (8 * i);
        capture.events.push_back (event);
    }
}

void InstrumentHostService::createRetrospectiveClip (double seconds)
{
    auto& performance = const_cast<Performance&> (rack.getPerformance());
    auto& engine = rack.getEngine();
    const auto history = engine.recentMidi (
        juce::jlimit (1.0, perf::MidiCaptureJournal::maxHistorySeconds, seconds));
    auto notes = extractCapturedNotes (history, history.startSample, history.endSample);

    if (notes.empty())
    {
        emitError ("No notes were played in that part of the MIDI history.");
        return;
    }

    auto captureStart = notes.front().startSample;
    auto captureEnd = captureStart + 1;
    for (const auto& note : notes)
        captureEnd = juce::jmax (captureEnd, note.endSample);

    const auto tempo = juce::jlimit (20.0, 300.0, engine.getTransport().getTempo());
    const auto ppqPerSample = tempo / (60.0 * juce::jmax (1.0, history.sampleRate));
    const auto maxPhraseSamples = (std::int64_t) std::floor (128.0 / ppqPerSample);
    const bool trimmed = captureEnd - captureStart > maxPhraseSamples;
    if (trimmed)
        captureStart = captureEnd - maxPhraseSamples;

    notes.erase (std::remove_if (notes.begin(), notes.end(), [captureStart] (const auto& note)
    {
        return note.endSample <= captureStart;
    }), notes.end());
    for (auto& note : notes)
        note.startSample = juce::jmax (note.startSample, captureStart);

    const auto phrasePpq = juce::jmax (1.0 / 16.0,
                                      (double) (captureEnd - captureStart) * ppqPerSample);
    const auto grid = captureGridFor (phrasePpq);
    int channels = 0;
    for (int channel = 1; channel <= 16; ++channel)
        channels += channelIsPresent (notes, channel) ? 1 : 0;

    const auto capturedName = "Retrospective " + juce::Time::getCurrentTime().formatted ("%H:%M:%S");
    auto pattern = perf::Pattern::create (capturedName);
    for (int channel = 1; channel <= 16; ++channel)
    {
        if (! channelIsPresent (notes, channel))
            continue;
        auto lane = makeCaptureLane (channel, grid, performance.focusedPartId, channels > 1);
        for (const auto& note : notes)
            if (note.channel == channel)
                placeCapturedNote (lane, note, captureStart, ppqPerSample);
        pattern.lanes.add (std::move (lane));
    }

    perf::Clip clip;
    clip.clipId = juce::Uuid().toDashedString();
    clip.patternId = pattern.patternId;
    clip.name = capturedName;
    clip.launchQuantize = performance.transport.defaultQuantize;

    lastRetrospectivePatternId = pattern.patternId;
    lastRetrospectiveClipId = clip.clipId;
    lastRetrospectiveNoteCount = (int) notes.size();
    lastRetrospectiveStepCount = grid.stepCount;
    lastRetrospectiveSeconds = (double) (captureEnd - captureStart) / history.sampleRate;
    lastRetrospectiveTrimmed = trimmed || history.eventCapacityReached;

    performance.patterns.add (std::move (pattern));
    performance.clips.add (std::move (clip));
    recompilePerformance();
    savePerformance();
    emitState();
}

void InstrumentHostService::freezeMidiClip (const juce::String& clipId, int requestedCycles)
{
    auto& performance = const_cast<Performance&> (rack.getPerformance());
    const auto* sourceClip = performance.findClip (clipId);
    const auto* sourcePattern = sourceClip != nullptr
                                  ? performance.findPattern (sourceClip->patternId) : nullptr;
    if (sourceClip == nullptr || sourcePattern == nullptr)
    {
        emitError ("Unknown clip or source pattern.");
        return;
    }
    if (sourceClip->frozenMidi)
    {
        emitError ("That clip is already frozen MIDI.");
        return;
    }

    const auto cycles = juce::jlimit (1, 8, requestedCycles);
    const auto sourceLengthPpq = juce::jmax (0.0625, sourcePattern->lengthPpq());
    const auto resultLengthPpq = sourceLengthPpq * (double) cycles;
    if (resultLengthPpq > 128.0)
    {
        emitError ("That many cycles exceed the editable 128-beat MIDI freeze limit.");
        return;
    }

    std::set<int> targetParts;
    for (const auto& lane : sourcePattern->lanes)
    {
        if (lane.type == perf::LaneType::parameter)
            continue;
        const auto index = performance.indexOfPart (lane.targetPartId);
        if (juce::isPositiveAndBelow (index, perf::PerformanceEngine::maxParts))
            targetParts.insert (index);
    }
    if (targetParts.empty())
    {
        emitError ("This clip has no playable MIDI lanes to freeze.");
        return;
    }

    // Render in isolation: the live graph, transport and plug-ins are untouched. One warm-up
    // cycle establishes arp/echo/chorder state; the following requested cycles become the
    // steady, loopable result. Seeded probability remains deterministic in the source engine.
    constexpr double renderSampleRate = 48000.0;
    constexpr int renderBlockSize = 256;
    const auto tempo = juce::jlimit (20.0, 300.0, rack.getEngine().getTransport().getTempo());
    const auto ppqPerSample = tempo / (60.0 * renderSampleRate);
    const auto captureStartPpq = sourceLengthPpq;
    const auto captureEndPpq = captureStartPpq + resultLengthPpq;
    const auto captureSamples = (std::int64_t) std::ceil (resultLengthPpq / ppqPerSample);

    juce::Array<perf::Pattern> renderPatterns;
    renderPatterns.add (*sourcePattern);
    auto renderClip = *sourceClip;
    renderClip.clipId = "@midi-freeze";
    renderClip.launchQuantize = perf::Quantize::immediate;
    renderClip.loop = true;
    renderClip.followClipId.clear();
    renderClip.followAfterLoops = 0;
    renderClip.followAction = "none";
    renderClip.fillPatternId.clear();
    renderClip.frozenMidi = false;
    juce::Array<perf::Clip> renderClips;
    renderClips.add (renderClip);

    perf::CompileContext context;
    context.partIndexFor = [&performance] (const juce::String& partId)
    {
        return performance.indexOfPart (partId);
    };
    context.parameterResolves = [] (const juce::String&, const juce::String&,
                                    const juce::String&) { return false; };

    perf::PerformanceEngine renderer;
    renderer.prepare (renderSampleRate, renderBlockSize,
                      juce::jmin (performance.parts.size(), perf::PerformanceEngine::maxParts));
    renderer.setSong (perf::compileSong (renderPatterns, renderClips, context), 1);
    renderer.getTransport().setTempo (tempo);
    renderer.getTransport().setTimeSignature (
        rack.getEngine().getTransport().getTimeSignatureNumerator(),
        rack.getEngine().getTransport().getTimeSignatureDenominator());
    renderer.getTransport().start();
    renderer.launchClip (0, perf::Quantize::immediate);

    struct PartRender
    {
        int partIndex = -1;
        std::unique_ptr<perf::MidiInsertRack> inserts;
        perf::MidiCaptureJournal::Snapshot capture;
        juce::MidiBuffer output;
    };
    std::vector<PartRender> partRenders;
    partRenders.reserve (targetParts.size());
    for (const auto partIndex : targetParts)
    {
        PartRender part;
        part.partIndex = partIndex;
        part.inserts = std::make_unique<perf::MidiInsertRack>();
        part.inserts->setSlots (performance.parts.getReference (partIndex).midiChain);
        part.inserts->prepare (renderBlockSize);
        part.capture.sampleRate = renderSampleRate;
        part.capture.startSample = 0;
        part.capture.endSample = captureSamples;
        part.capture.requestedSeconds = (double) captureSamples / renderSampleRate;
        partRenders.push_back (std::move (part));
    }

    juce::MidiBuffer noLiveInput;
    const auto maximumBlocks = 4 + (int) std::ceil (
        captureEndPpq / ppqPerSample / (double) renderBlockSize);
    for (int blockIndex = 0; blockIndex < maximumBlocks
                              && renderer.getTransport().getPositionPpq() < captureEndPpq;
         ++blockIndex)
    {
        renderer.processBlock (renderBlockSize, noLiveInput);
        const auto block = renderer.lastBlockTime();
        for (auto& part : partRenders)
        {
            part.inserts->process (renderer.stagingFor (part.partIndex), part.output,
                                   block, renderBlockSize);
            for (const auto metadata : part.output)
            {
                const auto eventPpq = block.startPpq
                                      + block.ppqPerSample * (double) metadata.samplePosition;
                if (eventPpq + 1.0e-9 < captureStartPpq
                    || eventPpq >= captureEndPpq - 1.0e-9)
                    continue;
                const auto relativeSample = (std::int64_t) std::llround (
                    (eventPpq - captureStartPpq) / ppqPerSample);
                appendCapturedEvent (part.capture, metadata.getMessage(), relativeSample);
            }
        }
    }

    const auto grid = freezeGridFor (resultLengthPpq);
    auto frozenPattern = perf::Pattern::create (sourceClip->name + " (Frozen MIDI)");
    int totalNotes = 0;
    for (const auto& part : partRenders)
    {
        auto notes = extractCapturedNotes (part.capture, 0, captureSamples);
        if (notes.empty())
            continue;
        totalNotes += (int) notes.size();

        int channelCount = 0;
        for (int channel = 1; channel <= 16; ++channel)
            channelCount += channelIsPresent (notes, channel) ? 1 : 0;

        const auto& target = performance.parts.getReference (part.partIndex);
        const auto targetName = target.pluginName.isNotEmpty()
                                  ? target.pluginName : "Part " + juce::String (part.partIndex + 1);
        for (int channel = 1; channel <= 16; ++channel)
        {
            if (! channelIsPresent (notes, channel))
                continue;
            auto lane = makeCaptureLane (channel, grid, target.partId, channelCount > 1);
            lane.name = "Frozen — " + targetName
                        + (channelCount > 1 ? " · Ch " + juce::String (channel) : juce::String());
            for (const auto& note : notes)
                if (note.channel == channel)
                    placeCapturedNote (lane, note, 0, ppqPerSample);
            frozenPattern.lanes.add (std::move (lane));
        }
    }

    if (totalNotes == 0)
    {
        emitError ("The selected clip produced no notes to freeze.");
        return;
    }

    perf::Clip frozenClip;
    frozenClip.clipId = juce::Uuid().toDashedString();
    frozenClip.patternId = frozenPattern.patternId;
    frozenClip.name = sourceClip->name + " (Frozen MIDI)";
    frozenClip.launchQuantize = sourceClip->launchQuantize;
    frozenClip.loop = true;
    frozenClip.frozenMidi = true;
    frozenClip.frozenFromClipId = sourceClip->clipId;
    frozenClip.frozenCycles = cycles;
    frozenClip.frozenNoteCount = totalNotes;

    performance.patterns.add (std::move (frozenPattern));
    performance.clips.add (std::move (frozenClip));
    recompilePerformance();
    savePerformance();
    emitState();
}

void InstrumentHostService::startMidiLoop (const juce::String& clipId)
{
    if (midiLoopRecording)
    {
        emitError ("A MIDI loop pass is already recording.");
        return;
    }

    auto& engine = rack.getEngine();
    midiLoopOverdub = clipId.isNotEmpty();
    midiLoopTargetClipId = clipId;
    midiLoopStartPhasePpq = 0.0;

    if (midiLoopOverdub)
    {
        const auto& performance = rack.getPerformance();
        const auto index = performance.indexOfClip (clipId);
        const auto* clip = performance.findClip (clipId);
        const auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
        if (index < 0 || clip == nullptr || pattern == nullptr || ! clip->looperLayer)
        {
            midiLoopOverdub = false;
            midiLoopTargetClipId = {};
            emitError ("That clip is not a MIDI looper layer.");
            return;
        }

        midiLoopStartPhasePpq = (double) engine.clipPhase (index) * pattern->lengthPpq();
        if (! engine.isClipActive (index))
            engine.launchClip (index, perf::Quantize::immediate);
    }

    midiLoopStartSample = engine.midiHistorySamplePosition();
    midiLoopRecording = true;

    // Closing the first pass must immediately have a clock to play against. Starting here is
    // also what makes a looper useful without first visiting the transport controls.
    if (! engine.getTransport().isPlaying())
        engine.getTransport().start();

    emitState();
}

void InstrumentHostService::finishMidiLoop()
{
    if (! midiLoopRecording)
    {
        emitError ("No MIDI loop pass is recording.");
        return;
    }

    auto& performance = const_cast<Performance&> (rack.getPerformance());
    auto& engine = rack.getEngine();
    const auto wasOverdub = midiLoopOverdub;
    const auto targetClipId = midiLoopTargetClipId;
    const auto startSample = midiLoopStartSample;
    const auto startPhasePpq = midiLoopStartPhasePpq;
    const auto endSample = engine.midiHistorySamplePosition();
    const auto sampleRate = juce::jmax (1.0, engine.midiHistorySampleRate());

    midiLoopRecording = false;
    midiLoopOverdub = false;
    midiLoopTargetClipId = {};
    midiLoopStartSample = 0;
    midiLoopStartPhasePpq = 0.0;

    if (endSample <= startSample)
    {
        emitError ("The loop pass was too short to record.");
        emitState();
        return;
    }

    const auto elapsedSeconds = (double) (endSample - startSample) / sampleRate;
    const auto history = engine.recentMidi (juce::jmin (
        perf::MidiCaptureJournal::maxHistorySeconds, elapsedSeconds + 0.1));
    auto notes = extractCapturedNotes (history,
                                      juce::jmax ((juce::int64) startSample,
                                                  (juce::int64) history.startSample),
                                      endSample);
    if (notes.empty())
    {
        emitError ("No notes were played during that loop pass.");
        emitState();
        return;
    }

    const auto tempo = juce::jlimit (20.0, 300.0, engine.getTransport().getTempo());
    const auto ppqPerSample = tempo / (60.0 * sampleRate);

    if (wasOverdub)
    {
        auto* clip = performance.findClip (targetClipId);
        auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
        if (clip == nullptr || pattern == nullptr || ! clip->looperLayer)
        {
            emitError ("The looper layer disappeared before the overdub finished.");
            emitState();
            return;
        }

        const auto loopPpq = pattern->lengthPpq();
        const auto grid = captureGridFor (loopPpq);
        int channels = 0;
        for (int channel = 1; channel <= 16; ++channel)
            channels += channelIsPresent (notes, channel) ? 1 : 0;

        for (int channel = 1; channel <= 16; ++channel)
        {
            if (! channelIsPresent (notes, channel))
                continue;

            perf::Lane* lane = nullptr;
            for (auto& candidate : pattern->lanes)
                if (candidate.type == perf::LaneType::chord && candidate.channel == channel)
                {
                    lane = &candidate;
                    break;
                }

            if (lane == nullptr)
            {
                auto added = makeCaptureLane (channel, grid, performance.focusedPartId,
                                              channels > 1 || ! pattern->lanes.isEmpty());
                pattern->lanes.add (std::move (added));
                lane = &pattern->lanes.getReference (pattern->lanes.size() - 1);
            }

            for (const auto& note : notes)
                if (note.channel == channel)
                    placeCapturedNote (*lane, note, startSample, ppqPerSample,
                                       startPhasePpq, loopPpq);
        }

        ++clip->overdubPasses;
        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    // The first pass defines the layer. Whole-beat closure absorbs button-release latency and
    // produces a rehearsable loop; sub-step timing inside the pass remains in microtiming.
    const auto rawLoopPpq = (double) (endSample - startSample) * ppqPerSample;
    const auto loopPpq = juce::jlimit (1.0, 128.0, std::round (rawLoopPpq));
    const auto grid = captureGridFor (loopPpq);
    int channels = 0;
    for (int channel = 1; channel <= 16; ++channel)
        channels += channelIsPresent (notes, channel) ? 1 : 0;

    const auto layerNumber = std::count_if (performance.clips.begin(), performance.clips.end(),
                                             [] (const perf::Clip& clip) { return clip.looperLayer; }) + 1;
    const auto layerName = "Loop layer " + juce::String ((int) layerNumber);
    auto pattern = perf::Pattern::create (layerName);
    for (int channel = 1; channel <= 16; ++channel)
    {
        if (! channelIsPresent (notes, channel))
            continue;
        auto lane = makeCaptureLane (channel, grid, performance.focusedPartId, channels > 1);
        for (const auto& note : notes)
            if (note.channel == channel)
                placeCapturedNote (lane, note, startSample, ppqPerSample, 0.0, loopPpq);
        pattern.lanes.add (std::move (lane));
    }

    perf::Clip clip;
    clip.clipId = juce::Uuid().toDashedString();
    clip.patternId = pattern.patternId;
    clip.name = layerName;
    clip.launchQuantize = perf::Quantize::immediate;
    clip.loop = true;
    clip.looperLayer = true;

    const auto newClipIndex = performance.clips.size();
    performance.patterns.add (std::move (pattern));
    performance.clips.add (std::move (clip));
    recompilePerformance();
    engine.launchClip (newClipIndex, perf::Quantize::immediate);
    savePerformance();
    emitState();
}

void InstrumentHostService::cancelMidiLoop()
{
    if (! midiLoopRecording)
        return;

    midiLoopRecording = false;
    midiLoopOverdub = false;
    midiLoopTargetClipId = {};
    midiLoopStartSample = 0;
    midiLoopStartPhasePpq = 0.0;
    emitState();
}

void InstrumentHostService::removeMidiLoop (const juce::String& clipId)
{
    auto& performance = const_cast<Performance&> (rack.getPerformance());
    const auto clipIndex = performance.indexOfClip (clipId);
    const auto* clip = performance.findClip (clipId);
    if (clipIndex < 0 || clip == nullptr || ! clip->looperLayer)
    {
        emitError ("That clip is not a MIDI looper layer.");
        return;
    }
    if (midiLoopRecording && midiLoopTargetClipId == clipId)
    {
        emitError ("Finish or cancel the overdub before removing its layer.");
        return;
    }
    if (gestureRecording && gestureTargetClipId == clipId)
    {
        emitError ("Finish or cancel the gesture take before removing its layer.");
        return;
    }

    const auto patternId = clip->patternId;
    rack.getEngine().stopClip (clipIndex, perf::Quantize::immediate);
    for (auto& scene : performance.scenes)
        scene.clipIds.removeString (clipId);
    performance.clips.remove (clipIndex);

    bool patternStillUsed = false;
    for (const auto& remaining : performance.clips)
        patternStillUsed = patternStillUsed || remaining.patternId == patternId;
    if (! patternStillUsed)
        for (int i = performance.patterns.size(); --i >= 0;)
            if (performance.patterns.getReference (i).patternId == patternId)
            {
                performance.patterns.remove (i);
                break;
            }

    recompilePerformance();
    savePerformance();
    emitState();
}

void InstrumentHostService::recordGestureValue (const juce::String& targetId,
                                                const juce::String& parameterId, float value)
{
    if (! gestureRecording || targetId.isEmpty() || parameterId.isEmpty()
        || ! targetParameterExists (targetId, parameterId))
        return;

    const auto samplePosition = rack.getEngine().midiHistorySamplePosition();
    if (samplePosition < gestureStartSample)
        return;

    const auto normalized = juce::jlimit (0.0f, 1.0f, value);
    for (auto point = gesturePoints.rbegin(); point != gesturePoints.rend(); ++point)
    {
        if (point->targetId != targetId || point->parameterId != parameterId)
            continue;

        // Several UI/controller values can arrive inside one audio block. Only the last one
        // can own that musical instant; replacing it also keeps a stationary noisy encoder
        // from consuming the bounded take buffer.
        if (point->samplePosition == samplePosition)
        {
            point->value = normalized;
            return;
        }
        if (std::abs (point->value - normalized) < 0.001f)
            return;
        break;
    }

    if (gesturePoints.size() >= maxGesturePoints)
    {
        gestureTruncated = true;
        return;
    }

    juce::String name;
    if (isVirtualParameterId (parameterId))
    {
        name = virtualParameterName (targetId, parameterId);
    }
    else if (const auto found = partParameters.find (targetId); found != partParameters.end())
    {
        if (const auto* descriptor = found->second.inventory.find (parameterId))
            name = descriptor->name;
    }
    if (name.isEmpty())
        name = parameterId;

    gesturePoints.push_back ({ samplePosition, targetId, parameterId,
                               targetClassCeId (targetId), name, normalized });
}

void InstrumentHostService::startGestureRecording (const juce::String& clipId, bool replace)
{
    if (gestureRecording)
    {
        emitError ("A gesture take is already recording.");
        return;
    }

    auto& engine = rack.getEngine();
    gestureTargetClipId = clipId;
    gestureReplace = replace && clipId.isNotEmpty();
    gestureStartPhasePpq = 0.0;

    if (clipId.isNotEmpty())
    {
        const auto& performance = rack.getPerformance();
        const auto clipIndex = performance.indexOfClip (clipId);
        const auto* clip = performance.findClip (clipId);
        const auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
        if (clipIndex < 0 || clip == nullptr || pattern == nullptr
            || (! clip->looperLayer && ! clip->gestureClip))
        {
            gestureTargetClipId = {};
            gestureReplace = false;
            emitError ("Gestures can be added to a MIDI loop or an existing gesture clip.");
            return;
        }

        gestureStartPhasePpq = (double) engine.clipPhase (clipIndex) * pattern->lengthPpq();
        if (! engine.isClipActive (clipIndex))
            engine.launchClip (clipIndex, perf::Quantize::immediate);
    }

    gesturePoints.clear();
    if (gesturePoints.capacity() < maxGesturePoints)
        gesturePoints.reserve (maxGesturePoints);
    gestureTruncated = false;
    gestureStartSample = engine.midiHistorySamplePosition();
    gestureRecording = true;

    if (! engine.getTransport().isPlaying())
        engine.getTransport().start();

    emitState();
}

void InstrumentHostService::finishGestureRecording()
{
    if (! gestureRecording)
    {
        emitError ("No gesture take is recording.");
        return;
    }

    auto& performance = const_cast<Performance&> (rack.getPerformance());
    auto& engine = rack.getEngine();
    const auto targetClipId = gestureTargetClipId;
    const auto replace = gestureReplace;
    const auto startSample = gestureStartSample;
    const auto startPhasePpq = gestureStartPhasePpq;
    const auto endSample = engine.midiHistorySamplePosition();
    const auto sampleRate = juce::jmax (1.0, engine.midiHistorySampleRate());
    auto points = std::move (gesturePoints);

    gestureRecording = false;
    gestureReplace = false;
    gestureTargetClipId = {};
    gestureStartSample = 0;
    gestureStartPhasePpq = 0.0;
    gesturePoints.clear();

    if (endSample <= startSample)
    {
        emitError ("The gesture take was too short to record.");
        emitState();
        return;
    }
    if (points.empty())
    {
        emitError ("No knobs, faders or parameters moved during that gesture take.");
        emitState();
        return;
    }

    const auto tempo = juce::jlimit (20.0, 300.0, engine.getTransport().getTempo());
    const auto ppqPerSample = tempo / (60.0 * sampleRate);

    struct GestureTake
    {
        GesturePoint first;
        std::vector<const GesturePoint*> points;
    };
    std::vector<GestureTake> takes;
    for (const auto& point : points)
    {
        auto found = std::find_if (takes.begin(), takes.end(), [&point] (const auto& take)
        {
            return take.first.targetId == point.targetId
                && take.first.parameterId == point.parameterId;
        });
        if (found == takes.end())
        {
            takes.push_back ({ point, {} });
            found = std::prev (takes.end());
        }
        found->points.push_back (&point);
    }

    const auto writeTake = [startSample, startPhasePpq, ppqPerSample, replace]
                           (perf::Pattern& pattern, const CaptureGrid& grid,
                            const GestureTake& take)
    {
        perf::Lane* lane = nullptr;
        for (auto& candidate : pattern.lanes)
            if (candidate.type == perf::LaneType::parameter
                && candidate.lockSourceLaneId.isEmpty()
                && candidate.targetId == take.first.targetId
                && candidate.parameterId == take.first.parameterId)
            {
                lane = &candidate;
                break;
            }

        if (lane == nullptr)
        {
            perf::Lane added;
            added.laneId = juce::Uuid().toDashedString();
            added.type = perf::LaneType::parameter;
            added.name = take.first.name;
            added.targetId = take.first.targetId;
            added.parameterId = take.first.parameterId;
            added.targetCeId = take.first.targetCeId;
            added.stepCount = grid.stepCount;
            added.stepsPerBeat = grid.stepsPerBeat;
            added.glide = true;
            added.resizeSteps();
            pattern.lanes.add (std::move (added));
            lane = &pattern.lanes.getReference (pattern.lanes.size() - 1);
        }
        else
        {
            lane->glide = true;
            if (replace)
                for (auto& step : lane->steps)
                    step = {};
        }

        const auto laneLengthPpq = juce::jmax (1.0 / 16.0, lane->lengthPpq());
        for (const auto* point : take.points)
        {
            auto eventPpq = startPhasePpq
                          + (double) (point->samplePosition - startSample) * ppqPerSample;
            eventPpq = std::fmod (eventPpq, laneLengthPpq);
            if (eventPpq < 0.0)
                eventPpq += laneLengthPpq;

            const auto exactStep = eventPpq * (double) lane->stepsPerBeat;
            const auto roundedStep = (int) std::llround (exactStep);
            const auto stepIndex = ((roundedStep % lane->stepCount) + lane->stepCount)
                                   % lane->stepCount;
            auto& step = lane->steps.getReference (stepIndex);
            step.active = true;
            step.value = point->value;
            step.microtiming = juce::jlimit (-0.5f, 0.5f,
                                              (float) (exactStep - roundedStep));
            step.probability = 100;
        }
    };

    if (targetClipId.isNotEmpty())
    {
        auto* clip = performance.findClip (targetClipId);
        auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
        if (clip == nullptr || pattern == nullptr
            || (! clip->looperLayer && ! clip->gestureClip))
        {
            emitError ("The target loop disappeared before the gesture take finished.");
            emitState();
            return;
        }

        // Copy the grid of the lane that already defines the pattern's full length. This
        // keeps odd meters and polymeters exact; adding automation must never lengthen a
        // MIDI loop by rounding its denominator to a different grid.
        auto grid = captureGridFor (pattern->lengthPpq());
        double longest = -1.0;
        for (const auto& lane : pattern->lanes)
            if (lane.lengthPpq() > longest)
            {
                longest = lane.lengthPpq();
                grid = { lane.stepCount, lane.stepsPerBeat };
            }

        for (const auto& take : takes)
            writeTake (*pattern, grid, take);

        ++clip->gesturePasses;
        lastGestureClipId = clip->clipId;
        recompilePerformance();
        savePerformance();
        emitState();
        return;
    }

    // A new gesture performance is a loop in its own right. Like the MIDI looper, the
    // button release rounds the outer length to beats; every movement keeps its sub-step
    // timing and the lane glides between the captured points.
    const auto rawLengthPpq = (double) (endSample - startSample) * ppqPerSample;
    const auto loopPpq = juce::jlimit (1.0, 128.0, std::round (rawLengthPpq));
    const auto grid = captureGridFor (loopPpq);
    const auto gestureNumber = std::count_if (performance.clips.begin(), performance.clips.end(),
                                               [] (const perf::Clip& clip)
                                               { return clip.gestureClip; }) + 1;
    const auto name = "Gesture " + juce::String ((int) gestureNumber);
    auto pattern = perf::Pattern::create (name);
    for (const auto& take : takes)
        writeTake (pattern, grid, take);

    perf::Clip clip;
    clip.clipId = juce::Uuid().toDashedString();
    clip.patternId = pattern.patternId;
    clip.name = name;
    clip.launchQuantize = perf::Quantize::immediate;
    clip.loop = true;
    clip.gestureClip = true;
    clip.gesturePasses = 1;

    const auto newClipIndex = performance.clips.size();
    lastGestureClipId = clip.clipId;
    performance.patterns.add (std::move (pattern));
    performance.clips.add (std::move (clip));
    recompilePerformance();
    engine.launchClip (newClipIndex, perf::Quantize::immediate);
    savePerformance();
    emitState();
}

void InstrumentHostService::cancelGestureRecording()
{
    if (! gestureRecording)
        return;

    gestureRecording = false;
    gestureReplace = false;
    gestureTruncated = false;
    gestureTargetClipId = {};
    gestureStartSample = 0;
    gestureStartPhasePpq = 0.0;
    gesturePoints.clear();
    emitState();
}

bool InstrumentHostService::isPerformanceReplayableCommand (const juce::String& command)
{
    // Construction commands are intentionally absent. A performance take restores the rig
    // it began with and then repeats what was played on it; it is not an edit-history format.
    static const juce::StringArray commands {
        "setParameter", "setParameterText", "resetParameter", "setPartMixer",
        "setReturnLevel", "setSendLevel", "setBusLevel", "setMasterLevel", "setMasterEq",
        "setControlSlotValue", "setMacroValue", "setEffectBypassed",
        "setModulationRoute", "setMidiLfo", "setMidiLfoOutput", "resetMidiLfo",
        "setEnvelope", "triggerEnvelope", "resetEnvelope", "setMseg", "resetMseg",
        "setRandomModulator", "resetRandomModulator", "launchScene", "launchClip",
        "stopClip", "stopAllClips", "setPerformanceFill", "setlistGo", "setlistNext",
        "setlistPrev", "startArrangement", "stopArrangement", "transportPlay",
        "transportContinue", "transportStop", "setTransportPosition", "setTempo",
        "setTimeSignature", "setExternalClock", "focusPart", "surfacePerformanceEncoder",
        "surfaceStepPad"
    };
    return commands.contains (command);
}

juce::String InstrumentHostService::encodePerformanceMidi (
    const std::vector<perf::MidiCaptureJournal::Event>& events, juce::int64 startSample)
{
    juce::MemoryOutputStream stream;
    for (const auto& event : events)
    {
        stream.writeInt64 (juce::jmax ((juce::int64) 0,
                                      (juce::int64) event.samplePosition - startSample));
        stream.writeInt ((int) event.packedMessage);
    }
    return stream.getMemoryBlock().toBase64Encoding();
}

std::vector<perf::MidiCaptureJournal::Event> InstrumentHostService::decodePerformanceMidi (
    const PerformanceTake& take)
{
    std::vector<perf::MidiCaptureJournal::Event> events;
    juce::MemoryBlock bytes;
    if (! bytes.fromBase64Encoding (take.midiDataBase64))
        return events;

    juce::MemoryInputStream stream (bytes, false);
    events.reserve ((size_t) juce::jmin (take.midiEventCount, 500000));
    while (stream.getNumBytesRemaining() >= 12 && events.size() < 500000)
    {
        perf::MidiCaptureJournal::Event event;
        event.samplePosition = juce::jmax ((juce::int64) 0, stream.readInt64());
        event.packedMessage = (std::uint32_t) stream.readInt();
        const auto size = event.size();
        if (size >= 1 && size <= 3)
            events.push_back (event);
    }
    return events;
}

void InstrumentHostService::startPerformanceRecording (const juce::String& requestedName)
{
    if (performanceRecording)
    {
        emitError ("A whole performance is already recording.");
        return;
    }
    if (performanceReplay.state != PerformanceReplayRuntime::State::idle)
    {
        emitError ("Stop Instant Replay before recording a new performance.");
        return;
    }

    auto initialState = rack.captureState().toVar();
    if (auto* root = initialState.getDynamicObject())
        root->removeProperty ("performanceTakes"); // no take-within-take exponential growth

    auto& engine = rack.getEngine();
    performanceRecordingTake = {};
    performanceRecordingTake.takeId = juce::Uuid().toDashedString();
    performanceRecordingTake.name = requestedName.trim().substring (0, 80);
    if (performanceRecordingTake.name.isEmpty())
        performanceRecordingTake.name = "Performance "
                                      + juce::String (rack.getPerformance().performanceTakes.size() + 1);
    performanceRecordingTake.createdAt = juce::Time::getCurrentTime().toISO8601 (true);
    performanceRecordingTake.sampleRate = juce::jmax (1.0, engine.midiHistorySampleRate());
    performanceRecordingTake.startPositionPpq = engine.getTransport().getPositionPpq();
    performanceRecordingTake.transportWasPlaying = engine.getTransport().isPlaying();
    performanceRecordingTake.initialStateJson = juce::JSON::toString (initialState);
    performanceRecordingStartSample = engine.midiHistorySamplePosition();
    performanceRecordingMidiCursor = performanceRecordingStartSample;
    performanceRecordingMidi.clear();
    performanceRecordingMidi.reserve (32768);
    performanceRecording = true;
    emitState();
}

void InstrumentHostService::drainPerformanceRecordingMidi()
{
    if (! performanceRecording)
        return;

    auto& engine = rack.getEngine();
    const auto now = engine.midiHistorySamplePosition();
    const auto rate = juce::jmax (1.0, engine.midiHistorySampleRate());
    const auto seconds = juce::jlimit (0.1, perf::MidiCaptureJournal::maxHistorySeconds,
        (double) juce::jmax ((juce::int64) 0, now - performanceRecordingMidiCursor) / rate + 0.1);
    const auto snapshot = engine.recentMidi (seconds);
    performanceRecordingTake.truncated = performanceRecordingTake.truncated
                                      || snapshot.eventCapacityReached;

    for (const auto& event : snapshot.events)
    {
        if (event.samplePosition < performanceRecordingMidiCursor
            || event.samplePosition < performanceRecordingStartSample)
            continue;
        if (performanceRecordingMidi.size() >= maxPerformanceMidiEvents)
        {
            performanceRecordingTake.truncated = true;
            break;
        }
        performanceRecordingMidi.push_back (event);
    }
    performanceRecordingMidiCursor = juce::jmax (performanceRecordingMidiCursor,
                                                  (juce::int64) snapshot.endSample);
}

void InstrumentHostService::recordPerformanceAction (const juce::var& payload)
{
    if (! performanceRecording || performanceReplayDispatching || ! payload.isObject())
        return;
    const auto command = payload.getProperty ("cmd", {}).toString();
    if (! isPerformanceReplayableCommand (command))
        return;

    if (performanceRecordingTake.actions.size() >= maxPerformanceActions)
    {
        performanceRecordingTake.truncated = true;
        return;
    }

    PerformanceTakeAction action;
    action.sampleOffset = juce::jmax ((juce::int64) 0,
        rack.getEngine().midiHistorySamplePosition() - performanceRecordingStartSample);
    action.commandJson = juce::JSON::toString (payload);
    performanceRecordingTake.actions.add (std::move (action));
}

void InstrumentHostService::finishPerformanceRecording()
{
    if (! performanceRecording)
    {
        emitError ("No whole performance is recording.");
        return;
    }

    drainPerformanceRecordingMidi();
    const auto endSample = rack.getEngine().midiHistorySamplePosition();
    performanceRecordingTake.durationSamples = juce::jmax ((juce::int64) 0,
        endSample - performanceRecordingStartSample);
    performanceRecordingTake.midiEventCount = (int) performanceRecordingMidi.size();
    performanceRecordingTake.midiDataBase64 = encodePerformanceMidi (
        performanceRecordingMidi, performanceRecordingStartSample);

    performanceRecording = false;
    performanceRecordingStartSample = 0;
    performanceRecordingMidiCursor = 0;
    performanceRecordingMidi.clear();
    const_cast<Performance&> (rack.getPerformance()).performanceTakes.add (
        std::move (performanceRecordingTake));
    performanceRecordingTake = {};
    savePerformance();
    emitState();
}

void InstrumentHostService::cancelPerformanceRecording()
{
    if (! performanceRecording)
        return;
    performanceRecording = false;
    performanceRecordingTake = {};
    performanceRecordingStartSample = 0;
    performanceRecordingMidiCursor = 0;
    performanceRecordingMidi.clear();
    emitState();
}

bool InstrumentHostService::startPerformanceReplay (const juce::String& takeId)
{
    if (performanceRecording)
    {
        emitError ("Finish or cancel the performance recording before replaying a take.");
        return false;
    }

    const auto& current = rack.getPerformance();
    const PerformanceTake* found = nullptr;
    for (const auto& take : current.performanceTakes)
        if (take.takeId == takeId)
        {
            found = &take;
            break;
        }
    if (found == nullptr)
    {
        emitError ("That performance take no longer exists.");
        return false;
    }

    juce::var stored;
    if (juce::JSON::parse (found->initialStateJson, stored).failed())
    {
        emitError ("That performance take's starting state is damaged.");
        return false;
    }
    Performance initial;
    if (! Performance::fromVar (stored, initial))
    {
        emitError ("That performance take's starting state cannot be restored.");
        return false;
    }

    const auto take = *found;
    const auto retainedTakes = current.performanceTakes;
    stopPerformanceReplay (false);
    initial.performanceTakes = retainedTakes;
    applyPerformance (std::move (initial));

    performanceReplay = {};
    performanceReplay.state = PerformanceReplayRuntime::State::restoring;
    performanceReplay.take = take;
    performanceReplay.midi = decodePerformanceMidi (take);
    performanceReplay.restoreStartedMs = juce::Time::getMillisecondCounterHiRes();
    rack.getEngine().clearReplayMidi();
    emitState();
    return true;
}

void InstrumentHostService::stopPerformanceReplay (bool announce)
{
    if (performanceReplay.state == PerformanceReplayRuntime::State::idle)
        return;
    rack.getEngine().clearReplayMidi();
    rack.getEngine().panic();
    performanceReplay = {};
    if (announce)
        emitState();
}

void InstrumentHostService::tickPerformanceReplay()
{
    if (performanceReplay.state == PerformanceReplayRuntime::State::idle)
        return;

    auto& engine = rack.getEngine();
    if (performanceReplay.state == PerformanceReplayRuntime::State::restoring)
    {
        bool ready = true;
        const auto& model = rack.getPerformance();
        for (const auto& part : model.parts)
        {
            if (! part.hardware && part.pluginCeId.isNotEmpty()
                && ! rack.partHasInstrument (part.partId))
                ready = false;
            for (const auto& effect : part.effects)
                if (effect.pluginCeId.isNotEmpty() && rack.getEffect (effect.effectId) == nullptr)
                    ready = false;
        }
        const auto inspectEffects = [&] (const auto& chains)
        {
            for (const auto& chain : chains)
                for (const auto& effect : chain.effects)
                    if (effect.pluginCeId.isNotEmpty() && rack.getEffect (effect.effectId) == nullptr)
                        ready = false;
        };
        inspectEffects (model.returns);
        inspectEffects (model.buses);
        for (const auto& effect : model.masterEffects)
            if (effect.pluginCeId.isNotEmpty() && rack.getEffect (effect.effectId) == nullptr)
                ready = false;

        const auto timedOut = juce::Time::getMillisecondCounterHiRes()
                            - performanceReplay.restoreStartedMs > 15000.0;
        if (! ready && ! timedOut)
            return;
        performanceReplay.degraded = ! ready;

        auto& transport = engine.getTransport();
        transport.setPosition (performanceReplay.take.startPositionPpq);
        if (performanceReplay.take.transportWasPlaying)
            transport.start();
        else
            transport.stop();
        performanceReplay.startSample = engine.midiHistorySamplePosition()
                                      + juce::jmax (1, options.blockSize);
        performanceReplay.state = PerformanceReplayRuntime::State::playing;
    }

    const auto currentSample = engine.midiHistorySamplePosition();
    const auto elapsed = juce::jmax ((juce::int64) 0,
                                     currentSample - performanceReplay.startSample);
    const auto recordedRate = juce::jmax (1.0, performanceReplay.take.sampleRate);
    const auto currentRate = juce::jmax (1.0, engine.midiHistorySampleRate());
    const auto sampleScale = currentRate / recordedRate;
    const auto recordedElapsed = (juce::int64) std::llround ((double) elapsed / sampleScale);
    const auto lookAhead = recordedElapsed + (juce::int64) std::llround (recordedRate * 2.0);

    while (performanceReplay.nextMidi < performanceReplay.midi.size()
           && performanceReplay.midi[performanceReplay.nextMidi].samplePosition <= lookAhead
           && engine.replayMidiSlotsAvailable() > 0)
    {
        const auto& event = performanceReplay.midi[performanceReplay.nextMidi];
        if (! engine.scheduleReplayMidi (event.message(),
                performanceReplay.startSample
                  + (juce::int64) std::llround ((double) event.samplePosition * sampleScale)))
            break;
        ++performanceReplay.nextMidi;
    }

    while (performanceReplay.nextAction < performanceReplay.take.actions.size()
           && performanceReplay.take.actions.getReference (performanceReplay.nextAction)
                    .sampleOffset <= recordedElapsed)
    {
        const auto& action = performanceReplay.take.actions.getReference (
            performanceReplay.nextAction++);
        juce::var payload;
        if (juce::JSON::parse (action.commandJson, payload).wasOk() && payload.isObject())
        {
            const juce::ScopedValueSetter<bool> replayScope (performanceReplayDispatching, true);
            handleCommand (payload);
        }
    }

    const auto duration = juce::jmax ((juce::int64) 1,
        (juce::int64) std::llround ((double) performanceReplay.take.durationSamples * sampleScale));
    performanceReplay.progress = (float) juce::jlimit (0.0, 1.0,
                                                        (double) elapsed / (double) duration);
    if (elapsed >= duration
        && performanceReplay.nextMidi >= performanceReplay.midi.size()
        && performanceReplay.nextAction >= performanceReplay.take.actions.size()
        && ! engine.hasReplayMidiPending())
    {
        performanceReplay.progress = 1.0f;
        performanceReplay.state = PerformanceReplayRuntime::State::idle;
        engine.panic();
        emitState();
    }
}

void InstrumentHostService::clearGestureLanes (const juce::String& clipId)
{
    auto& performance = const_cast<Performance&> (rack.getPerformance());
    auto* clip = performance.findClip (clipId);
    auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
    if (clip == nullptr || pattern == nullptr || (! clip->looperLayer && ! clip->gestureClip))
    {
        emitError ("That clip has no recorded gesture performance.");
        return;
    }
    if (gestureRecording && gestureTargetClipId == clipId)
    {
        emitError ("Finish or cancel the gesture take before clearing it.");
        return;
    }

    juce::StringArray removedSourceIds;
    for (const auto& lane : pattern->lanes)
        if (lane.type == perf::LaneType::parameter && lane.lockSourceLaneId.isEmpty())
            removedSourceIds.add (lane.laneId);

    for (int laneIndex = pattern->lanes.size(); --laneIndex >= 0;)
    {
        const auto& lane = pattern->lanes.getReference (laneIndex);
        if (removedSourceIds.contains (lane.laneId)
            || removedSourceIds.contains (lane.lockSourceLaneId))
            pattern->lanes.remove (laneIndex);
    }
    clip->gesturePasses = 0;

    recompilePerformance();
    savePerformance();
    emitState();
}

void InstrumentHostService::applyAutomationValue (const juce::String& targetId,
                                                  const juce::String& parameterId, float value)
{
    // No gestures: automation is a continuous stream, and a begin/end pair around every value
    // would tell the host a human is grabbing the control sixty times a second. The common
    // base path also marks plug-in writes as ours, preventing a gesture clip from recording
    // its own playback, and adds any active modulation afterwards.
    writeTargetBaseValue (targetId, parameterId, value);
}

void InstrumentHostService::applySceneState (const perf::Scene& scene)
{
    currentSceneId = scene.sceneId;
    // Boolean state remains a boundary action. Crossfading a mute or half-enabling a plug-in
    // has no useful meaning, whereas levels and normalized parameters can move coherently.
    sceneMorph = {};
    for (const auto& slot : scene.slots)
    {
        rack.setEnabled (slot.partId, slot.enabled);
        rack.setMute (slot.partId, slot.mute);
    }

    // Recalling a scene focuses the part it was made on. In Build that also brings its editor
    // up; on stage an editor opening over the set is the last thing wanted.
    if (scene.focusPartId.isNotEmpty() && rack.focusPart (scene.focusPartId) && ! stageLocked)
        showEditorFor (scene.focusPartId);

    if (scene.pageId.isNotEmpty() && rack.getPerformance().findPage (scene.pageId) != nullptr)
    {
        currentSurfacePageId = scene.pageId;
        requestedSurfacePageId = scene.pageId;
        requestedSurfacePageForSong = false;   // a song that launched this scene says so itself
    }

    if (scene.tempo > 0.0)
    {
        rack.getEngine().getTransport().setTempo (scene.tempo);
        const_cast<Performance&> (rack.getPerformance()).transport.tempo = scene.tempo;
    }

    const auto currentBaseValue = [this] (const juce::String& targetId,
                                           const juce::String& parameterId,
                                           float& value) -> bool
    {
        for (const auto& route : rack.getPerformance().modulationRoutes)
            if (route.targetId == targetId && route.parameterId == parameterId
                && (isVirtualParameterId (parameterId)
                    || route.targetCeId == targetClassCeId (targetId)))
            {
                value = route.baseValue;
                return true;
            }

        if (isVirtualParameterId (parameterId))
        {
            if (! virtualParameterExists (targetId, parameterId))
                return false;
            value = virtualParameterValue (targetId, parameterId);
            return true;
        }

        if (auto* parameter = resolveParameter (targetId, parameterId))
        {
            value = parameter->getValue();
            return true;
        }
        return false;
    };

    juce::Array<SceneMorphTarget> targets;
    const auto addTarget = [&] (const juce::String& targetId,
                                const juce::String& parameterId, float endValue)
    {
        float startValue = 0.0f;
        if (! currentBaseValue (targetId, parameterId, startValue))
            return;

        for (auto& existing : targets)
            if (existing.targetId == targetId && existing.parameterId == parameterId)
            {
                existing.endValue = juce::jlimit (0.0f, 1.0f, endValue);
                return;
            }
        targets.add ({ targetId, parameterId, juce::jlimit (0.0f, 1.0f, startValue),
                       juce::jlimit (0.0f, 1.0f, endValue) });
    };

    for (const auto& slot : scene.slots)
    {
        if (slot.applyVolume)
            addTarget (slot.partId, "@gain", slot.volume * 0.5f);
        if (slot.applyPan)
            addTarget (slot.partId, "@pan", (slot.pan + 1.0f) * 0.5f);
    }

    for (const auto& value : scene.macros)
        addTarget (value.macroId, "@macro", value.value);

    for (const auto& value : scene.parameters)
    {
        if (! isVirtualParameterId (value.parameterId)
            && value.targetCeId != targetClassCeId (value.targetId))
            continue;
        addTarget (value.targetId, value.parameterId, value.value);
    }

    if (scene.morphBeats <= 0.0 || targets.isEmpty())
    {
        for (const auto& target : targets)
            writeTargetBaseValue (target.targetId, target.parameterId, target.endValue);
    }
    else
    {
        auto& transport = rack.getEngine().getTransport();
        sceneMorph.active = true;
        sceneMorph.followsTransport = transport.isPlaying();
        sceneMorph.sceneId = scene.sceneId;
        sceneMorph.name = scene.name;
        sceneMorph.durationBeats = scene.morphBeats;
        sceneMorph.startPpq = transport.getPositionPpq();
        sceneMorph.lastPpq = sceneMorph.startPpq;
        sceneMorph.startMs = juce::Time::getMillisecondCounterHiRes();
        sceneMorph.durationMs = scene.morphBeats * 60000.0
                              / juce::jmax (1.0, transport.getTempo());
        sceneMorph.lastReportedBucket = 0;
        sceneMorph.targets = std::move (targets);
    }

    savePerformance();
}

void InstrumentHostService::tickSceneMorph()
{
    if (! sceneMorph.active)
        return;

    const auto& transport = rack.getEngine().getTransport();
    double progress = 0.0;
    if (sceneMorph.followsTransport)
    {
        // A stopped transport freezes a beat-defined morph. Restarting continues from the
        // same musical position instead of letting a wall clock silently finish the scene.
        if (! transport.isPlaying())
        {
            sceneMorph.lastPpq = -1.0;
            return;
        }

        const auto ppq = transport.getPositionPpq();
        if (sceneMorph.lastPpq >= 0.0)
        {
            const auto delta = ppq - sceneMorph.lastPpq;
            // A Play command may rewind; that is a new origin, not negative morph time.
            if (delta >= 0.0)
                sceneMorph.elapsedBeats += delta;
        }
        sceneMorph.lastPpq = ppq;
        progress = sceneMorph.elapsedBeats / juce::jmax (0.001, sceneMorph.durationBeats);
    }
    else
    {
        progress = (juce::Time::getMillisecondCounterHiRes() - sceneMorph.startMs)
                 / juce::jmax (1.0, sceneMorph.durationMs);
    }

    sceneMorph.progress = juce::jlimit (0.0f, 1.0f, (float) progress);
    for (const auto& target : sceneMorph.targets)
        writeTargetBaseValue (target.targetId, target.parameterId,
                              target.startValue
                                + (target.endValue - target.startValue) * sceneMorph.progress);

    const auto done = sceneMorph.progress >= 1.0f;
    const auto reportBucket = juce::jlimit (0, 20,
                                            (int) std::floor (sceneMorph.progress * 20.0f));
    const auto report = done || reportBucket != sceneMorph.lastReportedBucket;
    sceneMorph.lastReportedBucket = reportBucket;

    if (done)
    {
        // Persist only the landing, never thirty intermediate session revisions per second.
        savePerformance();
        sceneMorph = {};
    }

    if (report)
        emitState();
}

void InstrumentHostService::captureSceneFromRack (perf::Scene& scene)
{
    const auto& performance = rack.getPerformance();

    const auto currentBaseValue = [this, &performance] (const juce::String& targetId,
                                                         const juce::String& parameterId,
                                                         float& value) -> bool
    {
        for (const auto& route : performance.modulationRoutes)
            if (route.targetId == targetId && route.parameterId == parameterId
                && (isVirtualParameterId (parameterId)
                    || route.targetCeId == targetClassCeId (targetId)))
            {
                value = route.baseValue;
                return true;
            }

        if (isVirtualParameterId (parameterId))
        {
            if (! virtualParameterExists (targetId, parameterId))
                return false;
            value = virtualParameterValue (targetId, parameterId);
            return true;
        }
        if (auto* parameter = resolveParameter (targetId, parameterId))
        {
            value = parameter->getValue();
            return true;
        }
        return false;
    };

    scene.slots.clear();
    for (const auto& part : performance.parts)
    {
        float volume = part.volume * 0.5f;
        float pan = (part.pan + 1.0f) * 0.5f;
        currentBaseValue (part.partId, "@gain", volume);
        currentBaseValue (part.partId, "@pan", pan);
        scene.slots.add ({ part.partId, part.enabled, part.mute, volume * 2.0f, true,
                           pan * 2.0f - 1.0f, true });
    }

    scene.macros.clear();
    for (const auto& macro : performance.macros)
    {
        auto value = macro.value;
        currentBaseValue (macro.macroId, "@macro", value);
        scene.macros.add ({ macro.macroId, value });
    }

    scene.parameters.clear();
    juce::StringArray capturedAddresses;
    for (const auto& page : performance.pages)
        for (const auto& slot : page.slots)
        {
            const auto& binding = slot.binding;
            if (binding.isEmpty() || ! bindingResolves (binding)
                || binding.parameterId == "@gain" || binding.parameterId == "@pan"
                || binding.parameterId == "@macro")
                continue;

            const auto address = binding.partId + "\n" + binding.parameterId;
            if (capturedAddresses.contains (address))
                continue;

            float value = 0.0f;
            if (! currentBaseValue (binding.partId, binding.parameterId, value))
                continue;
            capturedAddresses.add (address);
            scene.parameters.add ({ binding.partId, binding.pluginCeId, binding.parameterId,
                                    juce::jlimit (0.0f, 1.0f, value) });
        }

    scene.clipIds.clear();
    for (int i = 0; i < performance.clips.size(); ++i)
        if (rack.getEngine().isClipActive (i))
            scene.clipIds.add (performance.clips.getReference (i).clipId);

    scene.focusPartId = performance.focusedPartId;
    scene.pageId = currentSurfacePageId;
}

int InstrumentHostService::queueSceneLaunch (const juce::String& sceneId,
                                             perf::Quantize quantize)
{
    const auto& performance = rack.getPerformance();
    const auto* scene = performance.findScene (sceneId);
    if (scene == nullptr)
        return 0;

    juce::Array<int> clipIndices;
    for (const auto& clipId : scene->clipIds)
    {
        const auto index = performance.indexOfClip (clipId);
        if (index >= 0)
            clipIndices.add (index);
    }

    // The engine decides WHEN (the quantization boundary) and tells us when it landed; the
    // rest of the scene is applied at that instant, so the whole recall is one musical event.
    const auto token = nextSceneToken++;
    pendingScenes[token] = sceneId;
    rack.getEngine().launchScene (clipIndices, scene->stopOtherClips, quantize, token);

    // A parked transport has no boundary to wait for, so the scene applies immediately —
    // otherwise recalling a scene before pressing play would appear to do nothing.
    if (! rack.getEngine().getTransport().isPlaying())
    {
        applySceneState (*scene);
        pendingScenes.erase (token);
    }

    return token;
}

bool InstrumentHostService::launchScene (const juce::String& sceneId)
{
    const auto* scene = rack.getPerformance().findScene (sceneId);
    return scene != nullptr && queueSceneLaunch (sceneId, scene->launchQuantize) != 0;
}

const perf::Arrangement& InstrumentHostService::playingArrangement() const
{
    const auto& performance = rack.getPerformance();
    if (juce::isPositiveAndBelow (performance.setlist.currentIndex, performance.setlist.items.size()))
        return performance.setlist.items.getReference (performance.setlist.currentIndex).sections;
    return performance.arrangement;
}

perf::Arrangement* InstrumentHostService::arrangementFor (const juce::String& songId)
{
    auto& performance = const_cast<Performance&> (rack.getPerformance());
    if (songId.isEmpty())
        return &performance.arrangement;
    for (auto& song : performance.setlist.items)
        if (song.itemId == songId)
            return &song.sections;
    return nullptr;
}

bool InstrumentHostService::startArrangementPlayback (int index)
{
    const auto& arrangement = playingArrangement();
    if (! juce::isPositiveAndBelow (index, arrangement.items.size()))
        return false;

    const auto& item = arrangement.items.getReference (index);
    if (rack.getPerformance().findScene (item.sceneId) == nullptr)
        return false;

    if (arrangementPlaying)
        stopArrangementPlayback (true);

    auto& transport = rack.getEngine().getTransport();
    const auto wasPlaying = transport.isPlaying();
    const auto startPpq = wasPlaying
                            ? transport.nextBoundary (transport.getPositionPpq() + 1.0e-4,
                                                      perf::Quantize::bar)
                            : 0.0;
    const auto token = queueSceneLaunch (item.sceneId, wasPlaying ? perf::Quantize::bar
                                                                  : perf::Quantize::immediate);
    if (token == 0)
        return false;

    arrangementPlaying = true;
    arrangementStopAtPpq = -1.0;
    arrangementItemStartPpq = startPpq;
    if (wasPlaying)
    {
        arrangementCurrentIndex = -1;
        arrangementQueuedIndex = index;
        pendingArrangementLaunches[token] = { index, startPpq };
    }
    else
    {
        // Start is the MIDI "start" verb and therefore rewinds. The scene is made visible
        // immediately while parked, then its clips begin at PPQ zero in the first audio block.
        arrangementCurrentIndex = index;
        arrangementQueuedIndex = -1;
        transport.start();
    }

    auto* event = new juce::DynamicObject();
    event->setProperty ("index", index);
    event->setProperty ("name", item.name);
    emitScriptEvent ("arrangementStarted", juce::var (event));
    return true;
}

void InstrumentHostService::stopArrangementPlayback (bool stopClips)
{
    if (stopClips)
        rack.getEngine().stopAllClips (perf::Quantize::immediate);

    for (const auto& [token, launch] : pendingArrangementLaunches)
    {
        juce::ignoreUnused (launch);
        pendingScenes.erase (token);
    }
    pendingArrangementLaunches.clear();
    arrangementPlaying = false;
    arrangementCurrentIndex = -1;
    arrangementQueuedIndex = -1;
    arrangementItemStartPpq = 0.0;
    arrangementStopAtPpq = -1.0;
}

void InstrumentHostService::tickArrangement()
{
    if (! arrangementPlaying)
        return;

    auto& transport = rack.getEngine().getTransport();
    if (! transport.isPlaying())
    {
        stopArrangementPlayback (false);
        emitState();
        return;
    }

    const auto position = transport.getPositionPpq();
    if (arrangementStopAtPpq >= 0.0)
    {
        if (position + 1.0e-6 >= arrangementStopAtPpq)
        {
            stopArrangementPlayback (false);
            emitScriptEvent ("arrangementStopped", juce::var());
            emitState();
        }
        return;
    }

    if (arrangementQueuedIndex >= 0 || arrangementCurrentIndex < 0)
        return;

    const auto& arrangement = playingArrangement();
    if (! juce::isPositiveAndBelow (arrangementCurrentIndex, arrangement.items.size()))
    {
        stopArrangementPlayback (true);
        emitState();
        return;
    }

    const auto& current = arrangement.items.getReference (arrangementCurrentIndex);
    const auto endPpq = arrangementItemStartPpq
                        + (double) current.bars * transport.barLengthPpq();
    // At 300 BPM the 30 Hz controlling-thread pump advances about 0.17 PPQ per tick. Half a
    // quarter-note is therefore ample look-ahead without visibly shortening the current item.
    if (position + 0.5 < endPpq)
        return;

    auto nextIndex = arrangementCurrentIndex + 1;
    if (nextIndex >= arrangement.items.size())
    {
        if (arrangement.loop && ! arrangement.items.isEmpty())
            nextIndex = 0;
        else
        {
            rack.getEngine().stopAllClips (perf::Quantize::bar);
            arrangementStopAtPpq = endPpq;
            return;
        }
    }

    const auto& next = arrangement.items.getReference (nextIndex);
    const auto token = queueSceneLaunch (next.sceneId, perf::Quantize::bar);
    if (token == 0)
    {
        stopArrangementPlayback (true);
        emitError ("The next arrangement scene is missing; playback stopped safely.");
        emitState();
        return;
    }

    arrangementQueuedIndex = nextIndex;
    pendingArrangementLaunches[token] = { nextIndex, endPpq };
}

bool InstrumentHostService::goToSetlistItem (int index)
{
    const auto& currentSetlist = rack.getPerformance().setlist;
    if (! juce::isPositiveAndBelow (index, currentSetlist.items.size()))
        return false;

    finishSoundcheck();
    const auto item = currentSetlist.items.getReference (index);
    const auto previous = currentSetlist.currentIndex;
    pendingSetlistRecall = {};
    // A song's load time runs from here to its last processor being ready (noteSongLoaded).
    const auto recallStartedMs = juce::Time::getMillisecondCounterHiRes();
    bool preloaded = false;
    // The sections that were playing belong to the song being left. Its clips are not cut:
    // the new song's scene takes over on its own boundary.
    if (arrangementPlaying)
        stopArrangementPlayback (false);

    if (item.rackRecordId.isNotEmpty())
    {
        ensureLibrary();
        const auto* record = library.find (item.rackRecordId);
        if (record == nullptr || record->type != "rack")
            return false;

        Performance restored;
        if (! Performance::fromVar (juce::JSON::parse (record->rackManifestJson), restored))
            return false;
        if (item.sceneId.isNotEmpty() && restored.findScene (item.sceneId) == nullptr)
            return false;
        if (item.pageId.isNotEmpty() && restored.findPage (item.pageId) == nullptr)
            return false;

        // A rack capture supplies the song, while the Setlist itself is the show-level
        // document and must survive the swap. Whole-performance takes remain reachable too.
        auto retainedSetlist = currentSetlist;
        retainedSetlist.currentIndex = index;
        restored.setlist = std::move (retainedSetlist);
        restored.performanceTakes = rack.getPerformance().performanceTakes;

        if (const auto warm = setlistPreloads.find (item.rackRecordId); warm != setlistPreloads.end())
            preloaded = warm->second.total > 0 && warm->second.ready + warm->second.failed >= warm->second.total;
        consumingSetlistPreloadRecordId = item.rackRecordId;
        applyPerformance (std::move (restored));
        consumingSetlistPreloadRecordId.clear();
        setlistPreloads.erase (item.rackRecordId);

        if (item.tempo > 0.0)
        {
            rack.getEngine().getTransport().setTempo (item.tempo);
            const_cast<Performance&> (rack.getPerformance()).transport.tempo = item.tempo;
        }

        if (rackProcessorsReady())
        {
            if (item.sceneId.isNotEmpty() && ! launchScene (item.sceneId))
            {
                const_cast<Performance&> (rack.getPerformance()).setlist.currentIndex = previous;
                return false;
            }
            if (item.pageId.isNotEmpty())
            {
                currentSurfacePageId = item.pageId;
                requestedSurfacePageId = item.pageId;
            }
        }
        else
        {
            pendingSetlistRecall.active = true;
            pendingSetlistRecall.index = index;
            pendingSetlistRecall.itemId = item.itemId;
            pendingSetlistRecall.sceneId = item.sceneId;
            pendingSetlistRecall.pageId = item.pageId;
            pendingSetlistRecall.tempo = item.tempo;
            pendingSetlistRecall.startedMs = juce::Time::getMillisecondCounterHiRes();
            pendingSetlistRecall.loadStartedMs = recallStartedMs;
            pendingSetlistRecall.preloaded = preloaded;
        }
    }
    else
    {
        // Validate everything before touching tempo or position. A broken row is a no-op,
        // which is the only safe failure mode in the middle of a performance.
        if (item.sceneId.isNotEmpty() && rack.getPerformance().findScene (item.sceneId) == nullptr)
            return false;
        if (item.pageId.isNotEmpty() && rack.getPerformance().findPage (item.pageId) == nullptr)
            return false;

        auto& setlist = const_cast<Performance&> (rack.getPerformance()).setlist;
        setlist.currentIndex = index;
        if (item.tempo > 0.0)
        {
            rack.getEngine().getTransport().setTempo (item.tempo);
            const_cast<Performance&> (rack.getPerformance()).transport.tempo = item.tempo;
        }
        if (item.sceneId.isNotEmpty() && ! launchScene (item.sceneId))
        {
            setlist.currentIndex = previous;
            return false;
        }
        if (item.pageId.isNotEmpty())
        {
            currentSurfacePageId = item.pageId;
            requestedSurfacePageId = item.pageId;
        }
    }

    // Whatever page is now waiting for the surface, the song's own or its scene's, a song asked
    // for it: the CUE page stays up over that (surfacePageRequestIsForSong).
    requestedSurfacePageForSong = requestedSurfacePageId.isNotEmpty();

    // The stage's timers: this song starts now, and so does the set when this is its first
    // song, either because nothing was on or because going to song 1 is starting the set
    // over (a soundcheck or a rehearsal run is not part of the show's time).
    const auto nowMs = juce::Time::currentTimeMillis();
    setlistSongStartedAtMs = nowMs;
    if (previous < 0 || index == 0 || setlistStartedAtMs == 0)
        setlistStartedAtMs = nowMs;
    // Ready already (a scene, or a warm rig): that is its load time. Otherwise it is measured
    // when the recall completes (tickPendingSetlistRecall).
    if (! pendingSetlistRecall.active)
        noteSongLoaded (item.itemId, (juce::Time::getMillisecondCounterHiRes() - recallStartedMs) / 1000.0,
                        preloaded, false);

    // A song with sections plays them from the top while the transport runs; stopped, it
    // waits on its first section's scene until Play.
    if (! item.sections.items.isEmpty())
    {
        if (rack.getEngine().getTransport().isPlaying())
            startArrangementPlayback (0);
        else if (item.sceneId.isEmpty())
            launchScene (item.sections.items.getFirst().sceneId);
    }

    auto* payload = new juce::DynamicObject();
    payload->setProperty ("index", index);
    payload->setProperty ("name", item.name);
    payload->setProperty ("notes", item.notes);
    payload->setProperty ("loading", pendingSetlistRecall.active);
    emitScriptEvent ("setlistChanged", juce::var (payload));

    savePerformance();
    refreshSetlistPreloads();
    return true;
}

bool InstrumentHostService::setClipFillState (const juce::String& clipId, bool active,
                                              bool reportError)
{
    const auto& performance = rack.getPerformance();
    const auto clipIndex = performance.indexOfClip (clipId);
    const auto* clip = performance.findClip (clipId);
    const auto fail = [this, reportError] (const juce::String& message)
    {
        if (reportError)
            emitError (message);
        return false;
    };

    if (clipIndex < 0 || clip == nullptr)
        return fail ("Unknown clip.");
    if (active && ! rack.getEngine().isClipActive (clipIndex))
        return fail ("Launch the clip before holding its fill.");
    if (active && clip->fillPatternId.isEmpty())
        return fail ("Choose a fill pattern for this clip first.");

    int patternIndex = -1;
    if (active)
    {
        const auto* song = rack.getEngine().getSong();
        patternIndex = song != nullptr ? song->indexOfPattern (clip->fillPatternId) : -1;
        if (patternIndex < 0)
            return fail ("The selected fill pattern is no longer available.");
    }

    rack.getEngine().setClipFill (clipIndex, patternIndex, clip->fillQuantize);
    fillPedalStates[clipId] = active;
    return true;
}

void InstrumentHostService::drainEngineEvents()
{
    auto& engine = rack.getEngine();
    const auto* song = engine.getSong();
    const auto generation = engine.getGeneration();

    bool stateChanged = false;
    bool modulationChanged = false;
    perf::PerformanceEngine::OutEvent event;

    while (engine.popEvent (event))
    {
        // Anything queued before the current song was published addresses indices that no
        // longer mean what they meant; dropping it is safer than guessing.
        if (event.generation != generation)
            continue;

        switch (event.type)
        {
            case perf::PerformanceEngine::OutEvent::Type::parameterValue:
                if (song != nullptr
                    && juce::isPositiveAndBelow (event.index, (int) song->parameterTargets.size()))
                {
                    const auto& target = song->parameterTargets[(size_t) event.index];
                    applyAutomationValue (target.targetId, target.parameterId, event.value);
                }
                break;

            case perf::PerformanceEngine::OutEvent::Type::sceneApplied:
            {
                const auto it = pendingScenes.find (event.index);
                if (it == pendingScenes.end())
                    break;
                const auto arranged = pendingArrangementLaunches.find (event.index);
                if (const auto* scene = rack.getPerformance().findScene (it->second))
                {
                    applySceneState (*scene);
                    auto* payload = new juce::DynamicObject();
                    payload->setProperty ("sceneId", scene->sceneId);
                    payload->setProperty ("name", scene->name);
                    emitScriptEvent ("sceneApplied", juce::var (payload));
                }
                if (arranged != pendingArrangementLaunches.end())
                {
                    arrangementCurrentIndex = arranged->second.index;
                    arrangementQueuedIndex = -1;
                    arrangementItemStartPpq = arranged->second.startPpq;
                    pendingArrangementLaunches.erase (arranged);
                }
                pendingScenes.erase (it);
                stateChanged = true;
                break;
            }

            case perf::PerformanceEngine::OutEvent::Type::clipStarted:
            case perf::PerformanceEngine::OutEvent::Type::clipStopped:
            {
                // Approved script events, on the controlling thread, from what the engine
                // reported — never from inside the scheduler (§18.8.11).
                const auto& clips = rack.getPerformance().clips;
                if (juce::isPositiveAndBelow (event.index, clips.size()))
                {
                    auto* payload = new juce::DynamicObject();
                    payload->setProperty ("clipId", clips.getReference (event.index).clipId);
                    payload->setProperty ("name", clips.getReference (event.index).name);
                    emitScriptEvent (event.type == perf::PerformanceEngine::OutEvent::Type::clipStarted
                                       ? "clipStarted" : "clipStopped",
                                     juce::var (payload));
                }
                stateChanged = true;
                break;
            }

            case perf::PerformanceEngine::OutEvent::Type::fillChanged:
                stateChanged = true;
                break;

            case perf::PerformanceEngine::OutEvent::Type::capturedNote:
            {
                // Played material becomes a step, on this thread, in the document — the audio
                // thread only ever said what it heard and where it fell (§18.8.2).
                auto& performance = const_cast<Performance&> (rack.getPerformance());
                auto* clip = performance.findClip (captureClipId);
                auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
                auto* lane = pattern != nullptr ? pattern->findLane (captureLaneId) : nullptr;
                auto* step = lane != nullptr ? lane->findStep (event.index) : nullptr;
                if (step == nullptr)
                    break;

                step->active = true;
                step->note = juce::jlimit (0, 127, event.data1);
                step->velocity = juce::jlimit (1, 127, event.data2);
                stateChanged = true;
                break;
            }

            case perf::PerformanceEngine::OutEvent::Type::modulationSource:
            {
                const auto channel = juce::jlimit (1, 16, event.data1);
                switch (event.index)
                {
                    case perf::PerformanceEngine::velocitySource:
                        setModulationSourceValue ("velocity", {}, channel, 0, event.value);
                        break;
                    case perf::PerformanceEngine::midiCcSource:
                        setModulationSourceValue ("midiCc", {}, channel, event.data2, event.value);
                        if (event.data2 == 1)
                            setModulationSourceValue ("modWheel", {}, channel, 0, event.value);
                        else if (event.data2 == 11)
                            setModulationSourceValue ("expression", {}, channel, 0, event.value);
                        break;
                    case perf::PerformanceEngine::channelPressureSource:
                        setModulationSourceValue ("channelPressure", {}, channel, 0, event.value);
                        break;
                    case perf::PerformanceEngine::polyAftertouchSource:
                        setModulationSourceValue ("polyAftertouch", {}, channel, 0, event.value);
                        break;
                    case perf::PerformanceEngine::pitchBendSource:
                        setModulationSourceValue ("pitchBend", {}, channel, 0, event.value);
                        break;
                    default:
                        break;
                }
                modulationChanged = ! rack.getPerformance().modulationRoutes.isEmpty();
                break;
            }

            case perf::PerformanceEngine::OutEvent::Type::envelopeGate:
                noteEnvelopeGate (juce::jlimit (1, 16, event.data1),
                                  juce::jlimit (0, 127, event.data2), event.index != 0,
                                  juce::jlimit (0.0f, 1.0f, event.value));
                break;
        }
    }

    if (stateChanged)
    {
        // A captured note changed what would play, so the compiled song has to follow.
        recompilePerformance();
        savePerformance();
        emitState();
    }
    else if (modulationChanged)
    {
        // Source meters and effective values are live state, never a reason to rewrite the
        // session or recompile the sequencer.
        emitState();
    }
}

void InstrumentHostService::noteMidiActivity (const juce::String& deviceName,
                                              const juce::MidiMessage& message)
{
    noteMidiActivity (deviceName, message, juce::Time::getMillisecondCounterHiRes());
}

void InstrumentHostService::noteMidiActivity (const juce::String& deviceName,
                                              const juce::MidiMessage& message, double nowMs)
{
    // System-exclusive is the one non-voice message that means something here: while a patch
    // capture is armed it IS the payload. Taken before the indicator filter below, because it
    // is not activity to display — it is the thing being collected.
    if (message.isSysEx() && patchCaptureListening.load())
    {
        const std::scoped_lock lock (midiActivityLock);
        if ((int) pendingPatchSysex.size() < maxCapturedPatchMessages)
            pendingPatchSysex.push_back (message);
        return;
    }

    // A Mackie section read as controls: its faders are pitch bend and its buttons are notes,
    // and none of it is playing. Decoded and queued for the controlling thread, and nothing
    // else — not the recent-play ring, not MIDI learn, not the activity readout's notes.
    if (mackieSection.load() && mackie::isMackiePort (deviceName))
    {
        auto event = mackie::decode (message);
        event.fromCtrl49 = deviceName.containsIgnoreCase ("CTRL49");
        event.ctrl49Blue = event.kind == mackie::Event::Kind::button && message.getChannel() == 1
                         && juce::isPositiveAndBelow (message.getNoteNumber() - 16, 8)
                         && deviceName.containsIgnoreCase ("CTRL49");
        if (event.kind == mackie::Event::Kind::none)
            return;
        const std::scoped_lock lock (midiActivityLock);
        if (event.kind == mackie::Event::Kind::fader)
            for (auto it=pendingMackie.rbegin(); it!=pendingMackie.rend(); ++it)
            {
                auto& queued=*it;
                if(queued.event.kind==mackie::Event::Kind::bank) break;
                if (queued.event.kind == event.kind && queued.event.index == event.index && queued.event.fromCtrl49 == event.fromCtrl49)
                {
                    queued.event.value = event.value;
                    queued.minimum = std::min (queued.minimum, event.value);
                    queued.maximum = std::max (queued.maximum, event.value);
                    return;
                }
            }
        if (pendingMackie.size() < 64)
            pendingMackie.push_back ({ event, event.value, event.value });
        return;
    }

    // Everything you play goes into the ring, so a preset can be auditioned with your own line
    // rather than a middle C. Notes only, and RecentPlay drops the rest itself.
    if (message.isNoteOnOrOff())
        recentPlay.add (nowBeats(), message);

    // Clock, active sensing and sysex housekeeping would light the indicator continuously and
    // prove nothing about the keys. Channel voice messages are what a person is testing.
    if (! (message.isNoteOnOrOff() || message.isController() || message.isPitchWheel()
           || message.isAftertouch() || message.isChannelPressure() || message.isProgramChange()))
        return;

    const auto text = message.isNoteOn()
        ? juce::MidiMessage::getMidiNoteName (message.getNoteNumber(), true, true, 4)
            + " on, velocity " + juce::String (message.getVelocity())
        : message.isNoteOff()
            ? juce::MidiMessage::getMidiNoteName (message.getNoteNumber(), true, true, 4) + " off"
            : message.getDescription();

    const std::scoped_lock lock (midiActivityLock);
    midiActivityDevice = deviceName;
    midiActivityText = text;
    midiActivityCc = message.isController() ? message.getControllerNumber() : -1;
    midiActivityNote = message.isNoteOnOrOff() ? message.getNoteNumber() : -1;
    midiActivityChannel = message.getChannel();
    midiActivityValue = message.isController() ? message.getControllerValue()
                      : message.isNoteOn()     ? message.getVelocity() : 0;
    ++midiActivitySeq;
    if (message.isNoteOn())
    {
        lastNoteDevice = deviceName;
        lastNoteKey = message.getNoteNumber();
        lastNoteVelocity = message.getVelocity();
        lastNoteChannel = message.getChannel();
        noteAttackPending = true;
    }
    if (recentTouchCount < (int) recentTouch.size())
    {
        if (message.isNoteOn())
            recentTouch[(size_t) recentTouchCount++] = { 0, message.getNoteNumber(), message.getVelocity() };
        else if (message.isController())
            recentTouch[(size_t) recentTouchCount++] = { 1, message.getControllerNumber(), message.getControllerValue() };
        else if (message.isChannelPressure())
            recentTouch[(size_t) recentTouchCount++] = { 2, 0, message.getChannelPressureValue() };
        else if (message.isAftertouch())
            recentTouch[(size_t) recentTouchCount++] = { 3, message.getNoteNumber(), message.getAfterTouchValue() };
    }

    // Health bookkeeping, still under the lock: the judging is the controlling thread's.
    {
        auto& health = midiInputHealth[deviceName];
        if (health.messages == 0)
            health.firstMs = nowMs;
        health.lastMs = nowMs;
        ++health.messages;
        const auto channel = message.getChannel();

        if (message.isNoteOn())
        {
            keyboardAttacksSinceDrain.set (static_cast<size_t> (message.getNoteNumber()));
            health.heldNotes[(channel << 8) | message.getNoteNumber()] = nowMs;
            health.heldVelocities[(channel << 8) | message.getNoteNumber()] = message.getVelocity();
        }
        else if (message.isNoteOff())
            health.heldNotes.erase ((channel << 8) | message.getNoteNumber());
        else if (message.isAllNotesOff() || message.isAllSoundOff())
        {
            for (auto it = health.heldNotes.begin(); it != health.heldNotes.end();)
                it = (it->first >> 8) == channel ? health.heldNotes.erase (it) : std::next (it);
        }
        else if (message.isController())
        {
            auto& c = health.controllers[(channel << 8) | message.getControllerNumber()];
            const auto value = message.getControllerValue();
            if (nowMs - c.windowStartMs > jitterWindowMs)
            {
                c.windowStartMs = nowMs;
                c.changes = 0;
                c.low = c.high = value;
            }
            if (value != c.lastValue)
            {
                ++c.changes;
                c.low = juce::jmin (c.low, value);
                c.high = juce::jmax (c.high, value);
            }
            c.lastValue = value;
            c.lastMs = nowMs;
        }
        else if (message.isProgramChange())
        {
            auto& pc = health.programChanges[(channel << 8) | message.getProgramChangeNumber()];
            pc.channel = channel;
            pc.program = message.getProgramChangeNumber();
            pc.lastMs = nowMs;
            ++pc.count;
        }
    }

    // Notes for the slots — a pad, or a key standing in for one — only while something is
    // listening for them; the rest of the time playing the keyboard costs this nothing.
    if (slotNotesWanted.load() && message.isNoteOnOrOff())
    {
        if (pendingCcs.size() < 64)
            pendingCcs.push_back ({ message.getChannel(), -1,
                                    message.isNoteOn() ? (int) message.getVelocity() : 0,
                                    message.getNoteNumber(), message.isNoteOn() });
    }

    // While a chord capture is armed, raw note on/offs feed it — the drain groups them
    // into "everything pressed until everything released", which is what a played chord is.
    if (chordLearnListening.load() && (message.isNoteOnOrOff()))
    {
        if (pendingChordNotes.size() < 64)
            pendingChordNotes.push_back ({ message.getNoteNumber(), message.isNoteOn() });
    }

    // Controller changes additionally feed MIDI learn and the learned-slot writes, which
    // happen on the controlling thread — this only queues. Coalesced per (channel, cc):
    // a knob sweep between drains is one entry carrying its latest position and extrema.
    // Relative steps also compose their offset and clamped limits, so fast back-and-forth
    // turns are retained even at an endpoint. Distinct controller order stays intact for learn.
    if (message.isController())
    {
        PendingCc event { message.getChannel(), message.getControllerNumber(),
                                message.getControllerValue() };
        for (int f = 0; f < MidiPickup::relativeFormatCount; ++f)
        {
            const auto step = MidiPickup::relativeStep (event.value, (MidiPickup::RelativeFormat) f);
            event.relativeDelta[(size_t) f] = step;
            event.relativeMinimum[(size_t) f] = juce::jlimit (0, 127, step);
            event.relativeMaximum[(size_t) f] = juce::jlimit (0, 127, 127 + step);
        }
        event.minimum = event.maximum = event.value;
        for (auto& queued : pendingCcs)
            if (queued.note < 0 && queued.channel == event.channel && queued.cc == event.cc)
            {
                queued.value = event.value;
                queued.minimum = std::min (queued.minimum, event.value);
                queued.maximum = std::max (queued.maximum, event.value);
                for (size_t f = 0; f < queued.relativeDelta.size(); ++f)
                {
                    const auto step = event.relativeDelta[f];
                    queued.relativeDelta[f] = juce::jlimit (-65536, 65536, queued.relativeDelta[f] + step);
                    queued.relativeMinimum[f] = juce::jlimit (0, 127, queued.relativeMinimum[f] + step);
                    queued.relativeMaximum[f] = juce::jlimit (0, 127, queued.relativeMaximum[f] + step);
                }
                return;
            }
        if (pendingCcs.size() < 64)
            pendingCcs.push_back (event);
    }
}

const juce::Array<juce::var>& InstrumentHostService::loadModulePresets() const
{
    if (! modulePresetsLoaded)
    {
        modulePresetsLoaded = true;
        modulePresetsCache.clear();
        if (options.dataDirectory != juce::File() && modulePresetsFile().existsAsFile())
        {
            const auto stored = juce::JSON::parse (modulePresetsFile().loadFileAsString());
            if (const auto* list = stored.getProperty ("presets", {}).getArray())
                modulePresetsCache = *list;
        }
    }
    return modulePresetsCache;
}

const juce::Array<juce::var>& InstrumentHostService::loadResponseProfiles() const
{
    if (! responseProfilesLoaded)
    {
        responseProfilesLoaded = true;
        responseProfilesCache.clear();
        if (options.dataDirectory != juce::File() && responseProfilesFile().existsAsFile())
        {
            // Held in a named var: a pointer into a temporary's array would dangle.
            const auto stored = juce::JSON::parse (responseProfilesFile().loadFileAsString());
            if (const auto* list = stored.getProperty ("profiles", {}).getArray())
                responseProfilesCache = *list;
        }
    }
    return responseProfilesCache;
}

juce::var InstrumentHostService::responseProfileForPorts() const
{
    if (loadResponseProfiles().isEmpty())
        return {};
    const auto now = juce::Time::getMillisecondCounter();
    if (responseProfilePortsAt == 0 || now - responseProfilePortsAt > 2000)
    {
        responseProfilePorts = midiPortNamesForProfiles != nullptr ? midiPortNamesForProfiles()
                                                                   : currentMidiPortNames();
        responseProfilePortsAt = juce::jmax ((juce::uint32) 1, now);
    }
    for (const auto& profile : loadResponseProfiles())
    {
        const auto hint = profile.getProperty ("portHint", {}).toString();
        if (hint.isNotEmpty())
            for (const auto& port : responseProfilePorts)
                if (port.containsIgnoreCase (hint))
                    return profile;
    }
    return {};
}

juce::StringArray InstrumentHostService::currentMidiPortNames()
{
    juce::StringArray names;
    for (const auto& input : juce::MidiInput::getAvailableDevices())
        names.addIfNotAlreadyThere (input.name);
    for (const auto& output : juce::MidiOutput::getAvailableDevices())
        names.addIfNotAlreadyThere (output.name);
    return names;
}

void InstrumentHostService::emitSurfaceLayout (const juce::String& requestedProfileId)
{
    // The layout is static per profile, so it is asked for rather than pushed: sixty-odd
    // controls have no business riding along on every status change.
    const auto& registry = ctrl49::SurfaceProfileRegistry::instance();
    const ctrl49::SurfaceProfile* profile = requestedProfileId.isNotEmpty()
                                              ? registry.find (requestedProfileId) : nullptr;

    // Unasked, the drawing is of what is plugged in: a profile whose port hints match a
    // connected MIDI port. Before, it was simply the first profile registered, whatever the
    // desk held.
    const auto connectedPorts = midiPortNamesForProfiles != nullptr ? midiPortNamesForProfiles()
                                                                    : currentMidiPortNames();
    const ctrl49::SurfaceProfile* connected = registry.findForPorts (connectedPorts);
    if (profile == nullptr && requestedProfileId.isEmpty())
        profile = connected;

    if (profile == nullptr && requestedProfileId.isEmpty())
        for (const auto& id : registry.profileIds())
            if (const auto* candidate = registry.find (id);
                candidate != nullptr && ! candidate->layout.isEmpty())
            {
                profile = candidate;
                break;
            }

    // The owner's own controller wins over an authored profile, and that is deliberate:
    // describing one is something you only do when the authored profile is not your device.
    // Clearing it hands the drawing straight back.
    loadUserSurface();
    const auto useOwn = userSurfaceName.isNotEmpty() && requestedProfileId.isEmpty();

    const auto layout = useOwn ? ctrl49::buildGenericLayout (userSurfaceCapabilities)
                               : (profile != nullptr ? profile->layout : ctrl49::SurfaceLayout());

    auto* root = new juce::DynamicObject();
    if (useOwn || profile != nullptr)
    {
        root->setProperty ("profileId",   useOwn ? juce::String ("user") : profile->profileId);
        root->setProperty ("displayName", useOwn ? userSurfaceName : profile->displayName);
        root->setProperty ("vendor",      useOwn ? juce::String ("Described by you")
                                                 : profile->vendor);
        root->setProperty ("aspect",      layout.aspect);
        // Whether this drawing is of a controller that is plugged in right now.
        root->setProperty ("connected",   ! useOwn && profile != nullptr && profile == connected);
        juce::Array<juce::var> controls;
        for (const auto& control : layout.controls)
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("controlId", control.controlId);
            obj->setProperty ("kind",      control.kind);
            obj->setProperty ("label",     control.label);
            obj->setProperty ("x",         control.x);
            obj->setProperty ("y",         control.y);
            obj->setProperty ("w",         control.w);
            obj->setProperty ("h",         control.h);
            obj->setProperty ("index",     control.index);
            controls.add (juce::var (obj));
        }
        root->setProperty ("controls", controls);
    }

    // Every authored drawing there is, so the panel can offer them beside the described one.
    // A described controller wins by default, but "I described one and now the CTRL49
    // picture is gone" is a support call — the choice has to be on screen, not in a form.
    juce::Array<juce::var> profiles;
    for (const auto& id : registry.profileIds())
        if (const auto* candidate = registry.find (id); candidate != nullptr && ! candidate->layout.isEmpty())
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("profileId",   candidate->profileId);
            obj->setProperty ("displayName", candidate->displayName);
            obj->setProperty ("vendor",      candidate->vendor);
            profiles.add (juce::var (obj));
        }
    root->setProperty ("profiles", profiles);
    root->setProperty ("own", useOwn);

    // What the panel needs to offer "describe your controller" without a second round trip:
    // whether one is described, and whether a count is running.
    root->setProperty ("userSurface",  userSurfaceName);
    root->setProperty ("userEncoders", userSurfaceCapabilities.encoders);
    root->setProperty ("userFaders",   userSurfaceCapabilities.faders);
    root->setProperty ("userPads",     userSurfaceCapabilities.pads);
    root->setProperty ("learning",     userSurfaceLearning);
    root->setProperty ("heard",        userSurfaceHeard.size());

    if (options.emit != nullptr)
        options.emit ("instrumentHostSurfaceLayout", juce::var (root));
}

void InstrumentHostService::loadUserSurface()
{
    if (userSurfaceLoaded)
        return;

    userSurfaceLoaded = true;
    if (options.dataDirectory == juce::File())
        return;

    const auto stored = juce::JSON::parse (userSurfaceFile().loadFileAsString());
    if (! stored.isObject())
        return;

    userSurfaceName = stored.getProperty ("name", {}).toString();
    // Clamped rather than trusted: these numbers come from a text field, and a layout is built
    // from them. Sixty-four of anything is already past any controller ever made.
    userSurfaceCapabilities.encoders = juce::jlimit (0, 64, (int) stored.getProperty ("encoders", 0));
    userSurfaceCapabilities.faders   = juce::jlimit (0, 64, (int) stored.getProperty ("faders", 0));
    userSurfaceCapabilities.pads     = juce::jlimit (0, 64, (int) stored.getProperty ("pads", 0));
}

bool InstrumentHostService::saveUserSurface() const
{
    if (options.dataDirectory == juce::File())
        return false;

    if (userSurfaceName.isEmpty())
    {
        return ! userSurfaceFile().existsAsFile() || userSurfaceFile().deleteFile();
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("name",     userSurfaceName);
    root->setProperty ("encoders", userSurfaceCapabilities.encoders);
    root->setProperty ("faders",   userSurfaceCapabilities.faders);
    root->setProperty ("pads",     userSurfaceCapabilities.pads);

    return writeTextAtomically (userSurfaceFile(), juce::JSON::toString (juce::var (root)));
}

void InstrumentHostService::loadParameterFavourites()
{
    if (parameterFavouritesLoaded)
        return;

    parameterFavouritesLoaded = true;
    if (options.dataDirectory == juce::File())
        return;

    const auto stored = juce::JSON::parse (parameterFavouritesFile().loadFileAsString());
    if (auto* object = stored.getDynamicObject())
        for (const auto& property : object->getProperties())
        {
            juce::StringArray ids;
            if (const auto* array = property.value.getArray())
                for (const auto& id : *array)
                    ids.addIfNotAlreadyThere (id.toString());

            if (! ids.isEmpty())
                parameterFavourites[property.name.toString()] = ids;
        }
}

bool InstrumentHostService::saveParameterFavouriteClass (const juce::String& ceId)
{
    if (options.dataDirectory == juce::File())
        return false;

    const auto ids = parameterFavourites[ceId];
    return updateSharedJsonObject (parameterFavouritesFile(), [&] (juce::DynamicObject& root)
    {
        if (ids.isEmpty())
        {
            root.removeProperty (ceId);
            return;
        }

        juce::Array<juce::var> values;
        for (const auto& id : ids)
            values.add (id);
        root.setProperty (ceId, values);
    });
}

void InstrumentHostService::emitParameterLearn (bool armed, const juce::String& pageId,
                                                const juce::String& slotId,
                                                const juce::String& parameterId)
{
    if (options.emit == nullptr)
        return;

    auto* obj = new juce::DynamicObject();
    obj->setProperty ("armed",       armed);
    obj->setProperty ("pageId",      pageId);
    obj->setProperty ("slotId",      slotId);
    obj->setProperty ("parameterId", parameterId);
    options.emit ("instrumentHostParamLearn", juce::var (obj));
}

void InstrumentHostService::emitMidiLearn (bool armed, const juce::String& pageId,
                                           const juce::String& slotId, int cc, int channel,
                                           int note)
{
    if (options.emit == nullptr)
        return;

    auto* obj = new juce::DynamicObject();
    obj->setProperty ("armed",   armed);
    obj->setProperty ("pageId",  pageId);
    obj->setProperty ("slotId",  slotId);
    obj->setProperty ("cc",      cc);
    obj->setProperty ("note",    note);   // -1 unless a pad's note was what bound
    obj->setProperty ("channel", channel);
    options.emit ("instrumentHostMidiLearn", juce::var (obj));
}

void InstrumentHostService::refreshSlotNoteListening()
{
    bool wanted = midiLearnPageId.isNotEmpty();
    if (! wanted)
        for (const auto& page : rack.getPerformance().pages)
            for (const auto& slot : page.slots)
                if (slot.midiNote >= 0)
                {
                    wanted = true;
                    break;
                }
    slotNotesWanted.store (wanted);
}

float InstrumentHostService::controlBindingPosition (const ControlBinding& binding)
{
    // writeMappedBinding changes the base of a modulated parameter. Pickup must follow
    // that same base, rather than continually chasing the LFO's current contribution.
    for (const auto& route : rack.getPerformance().modulationRoutes)
        if (route.targetId == binding.partId && route.parameterId == binding.parameterId
            && (isVirtualParameterId (binding.parameterId) || route.targetCeId == binding.pluginCeId))
            return slotPositionFor (binding, route.baseValue);
    if (isVirtualParameterId (binding.parameterId))
        return slotPositionFor (binding, virtualParameterValue (binding.partId, binding.parameterId));
    if (auto* parameter = resolveParameter (binding.partId, binding.parameterId))
        return slotPositionFor (binding, parameter->getValue());
    return 0.0f;
}

void InstrumentHostService::refreshMidiPickups()
{
    bool changed = false;
    for (auto it = midiPickups.begin(); it != midiPickups.end();)
    {
        const auto* page = rack.getPerformance().findPage (it->first.first);
        const auto* slot = page != nullptr ? page->findSlot (it->first.second) : nullptr;
        auto& runtime = it->second;
        if (slot == nullptr || ! runtime.matches (*slot) || ! bindingResolves (slot->binding))
        {
            changed = changed || runtime.reportedDirection != 0;
            it = midiPickups.erase (it);
            continue;
        }
        const int direction = runtime.pickup.direction (controlBindingPosition (slot->binding));
        changed = changed || direction != runtime.reportedDirection;
        runtime.reportedDirection = direction;
        ++it;
    }
    if (changed) emitState();
}

void InstrumentHostService::drainControllerEvents()
{
    drainMackieEvents();
    refreshMidiPickups();
    // Recomputed here, at the rate everything else is drained, so every path that binds or
    // unbinds a note — learn, clear, a page removed, a session restored — is covered by one
    // line rather than remembered at each of them.
    refreshSlotNoteListening();

    std::vector<PendingCc> events;
    {
        const std::scoped_lock lock (midiActivityLock);
        events.swap (pendingCcs);
    }
    if (events.empty())
        return;

    // Counting the owner's controls, when they are sweeping them. Distinct (channel, cc) pairs
    // only: one knob swept through its range is one control, not a hundred.
    if (userSurfaceLearning)
    {
        const auto before = userSurfaceHeard.size();
        for (const auto& event : events)
            userSurfaceHeard.add (event.channel * 128 + event.cc);

        if (userSurfaceHeard.size() != before)
            emitSurfaceLayout();     // the running count, so the sweep can be watched
    }

    // Learn first: the armed slot takes the first controller heard since arming — or the
    // first note, which is what a pad sends. A note-off is not a press and cannot arm.
    if (midiLearnPageId.isNotEmpty())
    {
        const auto* firstPress = [&events]() -> const PendingCc*
        {
            for (const auto& event : events)
                if (event.note < 0 || event.on)
                    return &event;
            return nullptr;
        }();

        if (firstPress != nullptr)
        {
            const auto pageId = std::exchange (midiLearnPageId, {});
            const auto slotId = std::exchange (midiLearnSlotId, {});
            const auto first = *firstPress;
            const auto isNote = first.note >= 0;

            // One controller drives one slot PER PAGE: learning a controller already bound on
            // this page moves it, because two slots silently riding one knob is a support call.
            // On other pages it stays: the same knob meaning different things on different pages
            // is what pages are for, and only the shown page answers it (the drain below).
            // The one exception on this page is the other layers of the same pad: they are the
            // same pad, only one answers at a time, and sharing its note is the point of them.
            const auto* learningPage = rack.getPerformance().findPage (pageId);
            const auto* learning = learningPage != nullptr ? learningPage->findSlot (slotId) : nullptr;
            for (const auto& page : rack.getPerformance().pages)
                for (const auto& other : page.slots)
                {
                    if (page.pageId != pageId)
                        continue;
                    if (other.slotId == slotId)
                        continue;
                    if (page.pageId == pageId && learning != nullptr && learning->kind == "pad"
                        && other.kind == "pad" && other.index == learning->index)
                        continue;
                    if (other.midiChannel != first.channel)
                        continue;
                    if (isNote ? other.midiNote == first.note : other.midiCc == first.cc)
                    {
                        rack.setSlotMidi (page.pageId, other.slotId, -1, 0);
                        rack.setSlotMidiNote (page.pageId, other.slotId, -1, 0);
                    }
                }

            const auto bound = isNote ? rack.setSlotMidiNote (pageId, slotId, first.note, first.channel)
                                      : rack.setSlotMidi (pageId, slotId, first.cc, first.channel);
            if (bound)
            {
                midiPickups.erase ({ pageId, slotId });
                savePerformance();
                emitState();
                emitMidiLearn (false, pageId, slotId, first.cc, first.channel, first.note);
            }
            else
            {
                // The slot vanished while armed (its page was removed): disarm out loud.
                emitMidiLearn (false, {}, {}, -1, 0);
            }
            refreshSlotNoteListening();
        }
    }

    // A configured MIDI CC is a momentary fill pedal. Thresholding at 64 works for both
    // switch pedals (0/127) and continuous pedals, and edge tracking prevents a stream of
    // repeated controller values from filling the engine command queue.
    for (const auto& event : events)
    {
        if (event.note >= 0)
            continue;
        for (const auto& clip : rack.getPerformance().clips)
        {
            if (clip.fillCc < 0 || clip.fillCc != event.cc)
                continue;
            if (clip.fillChannel != 0 && clip.fillChannel != event.channel)
                continue;

            const auto pressed = event.value >= 64;
            const auto previous = fillPedalStates.find (clip.clipId);
            if (previous != fillPedalStates.end() && previous->second == pressed)
                continue;
            setClipFillState (clip.clipId, pressed, false);
            auto* action = new juce::DynamicObject();
            action->setProperty ("cmd", "setPerformanceFill");
            action->setProperty ("clipId", clip.clipId);
            action->setProperty ("active", pressed);
            recordPerformanceAction (juce::var (action));
        }
    }

    // Every event lands on its bound slot. Absolute CCs scale the mapped range, optionally
    // waiting for pickup; configured relative CCs accumulate steps. Learning uses the same
    // path, so an opted-in absolute control cannot jump the parameter while being learned.
    //
    // A pad is a press, not a position. Momentary (the default): down is the top of the
    // range, up is the bottom — hold for a filter sweep, let go and it closes. Toggle: each
    // press flips, the release is ignored, and the state is kept on the slot so a session
    // comes back with the pad where it was left. A controller-sending pad (127 down, 0 up)
    // gets the same treatment through the toggle flag; without it, 127/0 already IS
    // momentary through the ordinary write.
    bool virtualWritten = false;
    bool latchChanged = false;
    const auto answers = [] (const ControlPage& page, const ControlSlot& slot, const PendingCc& event)
    {
        const auto isNote = event.note >= 0;
        if (isNote ? slot.midiNote != event.note : slot.midiCc != event.cc)
            return false;
        if (slot.midiChannel != 0 && slot.midiChannel != event.channel)
            return false;
        // A pad plays only the layer it is on: the same hardware note can be learned on
        // every layer, and exactly one of them answers.
        return page.isLive (slot);
    };
    const auto shownPage = hardwarePageId();
    for (const auto& event : events)
    {
        // The same knob learned on several pages drives only the page that is shown (on the
        // keyboard, its screen card, or picked in the Controller view): a page is a set of
        // assignments, and turning one knob should not move a parameter on a page you are not
        // looking at. A binding learned on a single page answers from anywhere, as before.
        int pagesAnswering = 0;
        for (const auto& page : rack.getPerformance().pages)
            for (const auto& slot : page.slots)
                if (answers (page, slot, event))
                {
                    ++pagesAnswering;
                    break;
                }
        const auto onlyShown = pagesAnswering > 1;

        for (const auto& page : rack.getPerformance().pages)
        {
            if (onlyShown && page.pageId != shownPage)
                continue;
            for (const auto& slot : page.slots)
            {
                const auto isNote = event.note >= 0;
                if (! answers (page, slot, event))
                    continue;
                if (slot.binding.isEmpty() || ! bindingResolves (slot.binding))
                    continue;

                float normalised = (float) event.value / 127.0f;
                if (slot.binding.toggle)
                {
                    const auto pressed = isNote ? event.on : event.value >= 64;
                    if (! pressed)
                        continue;
                    const auto latched = ! slot.latched;
                    rack.setSlotLatched (page.pageId, slot.slotId, latched);
                    latchChanged = true;
                    normalised = latched ? 1.0f : 0.0f;
                }
                else if (isNote)
                {
                    normalised = event.on ? 1.0f : 0.0f;
                }
                else if (slot.midiRelative)
                {
                    const auto f = (size_t) juce::jlimit (0, 2, slot.midiRelativeFormat);
                    if (event.relativeDelta[f] == 0 && event.relativeMinimum[f] == 0 && event.relativeMaximum[f] == 127) continue;
                    if (slot.binding.stepped())
                        normalised = slot.binding.stepBy (controlBindingPosition (slot.binding), event.relativeDelta[f]);
                    else
                    normalised = juce::jlimit ((float) event.relativeMinimum[f] / 127.0f,
                        (float) event.relativeMaximum[f] / 127.0f,
                        controlBindingPosition (slot.binding) + (float) event.relativeDelta[f] / 127.0f);
                }
                else if (slot.midiPickup && slot.binding.rangeMin != slot.binding.rangeMax)
                {
                    auto it = midiPickups.try_emplace (std::make_pair (page.pageId, slot.slotId),
                        PickupRuntime { slot.binding, slot.midiCc, slot.midiChannel }).first;
                    if (! it->second.pickup.accept (normalised, controlBindingPosition (slot.binding),
                            (float) event.minimum / 127.0f, (float) event.maximum / 127.0f))
                        continue;
                }

                writeMappedBinding (slot.binding, normalised);
                if (auto it = midiPickups.find ({ page.pageId, slot.slotId }); it != midiPickups.end())
                    it->second.pickup.written (controlBindingPosition (slot.binding));
                auto* action = new juce::DynamicObject();
                action->setProperty ("cmd", "setControlSlotValue");
                action->setProperty ("pageId", page.pageId);
                action->setProperty ("slotId", slot.slotId);
                action->setProperty ("value", normalised);
                recordPerformanceAction (juce::var (action));
                const auto positioned = slot.binding.inverted ? 1.0f - normalised : normalised;
                recordGestureValue (slot.binding.partId, slot.binding.parameterId,
                                    slot.binding.rangeMin
                                      + positioned * (slot.binding.rangeMax - slot.binding.rangeMin));
                virtualWritten = virtualWritten || isVirtualParameterId (slot.binding.parameterId);
            }
        }
    }

    // A virtual write changed the manifest (fader, send, macro): one save and one announce
    // per drain however many controllers moved — the contract the CTRL49 encoders set. A
    // latch flip is manifest too, and the drawing shows it.
    if (virtualWritten || latchChanged)
    {
        savePerformance();
        emitState();
    }
}

bool InstrumentHostService::editChordModule (const juce::String& partId, const juce::String& slotId,
                                             const std::function<bool (perf::MidiFxSettings&)>& edit)
{
    // Which chord module: the named slot; unnamed, the part's first Chords slot; with none,
    // the part-level block (the old chorder, which the "fx" slot mirrors).
    const auto* part = rack.getPerformance().findPart (partId);
    if (part == nullptr)
        return false;

    auto chain = part->midiChain;
    int index = -1;
    for (int i = 0; i < chain.size() && index < 0; ++i)
        if (slotId.isNotEmpty() ? chain.getReference (i).slotId == slotId
                                : chain.getReference (i).type == "chord")
            index = i;

    if (index >= 0)
    {
        if (! edit (chain.getReference (index).fx))
            return false;
        return rack.setPartMidiChain (partId, std::move (chain));
    }
    if (slotId.isNotEmpty())
        return false;

    auto fx = part->midiFx;
    if (! edit (fx))
        return false;
    return rack.setPartMidiFx (partId, fx);
}

void InstrumentHostService::emitChordLearn (bool armed, const juce::String& stage, int key,
                                            int chordSize)
{
    if (options.emit == nullptr)
        return;

    auto* obj = new juce::DynamicObject();
    obj->setProperty ("armed",  armed);
    obj->setProperty ("partId", chordLearn.partId);
    obj->setProperty ("stage",  stage);
    obj->setProperty ("key",    key);
    obj->setProperty ("size",   chordSize);
    options.emit ("instrumentHostChordLearn", juce::var (obj));
}

void InstrumentHostService::drainChordLearn()
{
    std::vector<PendingNoteEvent> events;
    {
        const std::scoped_lock lock (midiActivityLock);
        events.swap (pendingChordNotes);
    }
    if (! chordLearn.armed || events.empty())
        return;

    // The part can leave mid-capture; disarm out loud instead of learning into a hole.
    auto* part = rack.getPerformance().findPart (chordLearn.partId);
    if (part == nullptr)
    {
        chordLearn = {};
        chordLearnListening.store (false);
        emitChordLearn (false, "cancelled", -1, 0);
        return;
    }

    for (const auto& event : events)
    {
        if (event.on)
        {
            chordLearn.groupNotes.addIfNotAlreadyThere (event.note);
            ++chordLearn.downCount;
            continue;
        }

        if (! chordLearn.groupNotes.contains (event.note))
            continue;   // a key held from before arming, released now — not this capture's
        chordLearn.downCount = juce::jmax (0, chordLearn.downCount - 1);
        if (chordLearn.downCount != 0 || chordLearn.groupNotes.isEmpty())
            continue;

        // A group completed: everything pressed since the last silence is now released.
        if (chordLearn.key < 0)
        {
            if (chordLearn.groupNotes.size() != 1)
            {
                emitError ("Play the TARGET key alone first — then play the chord.");
                chordLearn.groupNotes.clear();
                continue;
            }
            chordLearn.key = chordLearn.groupNotes[0];
            chordLearn.groupNotes.clear();
            emitChordLearn (true, "chord", chordLearn.key, 0);
            continue;
        }

        // The chord itself: its notes join the set (or find the identical chord already
        // there), the key points at it, and the key-map layer switches on — learning a key
        // chord and then not hearing it would be a strange reward.
        auto notes = chordLearn.groupNotes;
        notes.sort();
        while (notes.size() > perf::MidiFxChain::maxVoices)
            notes.removeLast();
        const auto key = chordLearn.key;
        const auto learned = editChordModule (chordLearn.partId, chordLearn.slotId,
            [&notes, key] (perf::MidiFxSettings& fx)
            {
                const auto index = fx.findOrAddSetChord (notes);
                if (index < 0)
                    return false;
                fx.mapKey (key, index);
                fx.chordKeyMap = true;
                return true;
            });
        if (! learned)
            emitError ("This chord set is full (" + juce::String (perf::MidiFxSettings::maxSetChords)
                       + " chords) — remove one to learn another.");

        const auto size = learned ? notes.size() : 0;
        chordLearn = {};
        chordLearnListening.store (false);
        savePerformance();
        emitState();
        emitChordLearn (false, "done", key, size);
        return;   // one capture per arm; leftover events belong to nobody
    }
}

std::vector<juce::MidiMessage> InstrumentHostService::splitSysexBlob (const juce::MemoryBlock& blob)
{
    // F0 … F7, over and over. Nothing is inferred about what is between the delimiters —
    // that is the manufacturer's business and deliberately not ours.
    std::vector<juce::MidiMessage> out;
    const auto* bytes = static_cast<const juce::uint8*> (blob.getData());
    const auto size = (size_t) blob.getSize();

    for (size_t i = 0; i < size;)
    {
        if (bytes[i] != 0xf0)
        {
            ++i;                    // padding, or a truncated tail from an older file
            continue;
        }

        size_t end = i + 1;
        while (end < size && bytes[end] != 0xf7)
            ++end;
        if (end >= size)
            break;                  // unterminated: the last message never finished arriving

        // JUCE's createSysExMessage takes the body WITHOUT the delimiters and adds them back.
        out.push_back (juce::MidiMessage::createSysExMessage (bytes + i + 1, (int) (end - i - 1)));
        i = end + 1;
    }

    return out;
}

void InstrumentHostService::drainHardwarePatchCapture()
{
    std::vector<juce::MidiMessage> arrived;
    {
        const std::scoped_lock lock (midiActivityLock);
        arrived.swap (pendingPatchSysex);
    }
    if (arrived.empty())
        return;
    if (! patchCapture.armed)
        return;   // disarmed between the observer writing and this drain reading

    // The part can leave mid-capture; disarm out loud rather than collecting into a hole.
    if (rack.getPerformance().findPart (patchCapture.partId) == nullptr)
    {
        patchCaptureListening.store (false);
        patchCapture = {};
        emitHardwarePatchCapture (false, {}, 0, 0);
        return;
    }

    for (const auto& message : arrived)
    {
        if (patchCapture.bytes + message.getRawDataSize() > maxCapturedPatchBytes)
            break;   // a synth that will not stop talking gets a bounded amount of memory
        patchCapture.bytes += message.getRawDataSize();
        patchCapture.messages.push_back (message);
    }

    emitHardwarePatchCapture (true, patchCapture.partId,
                              (int) patchCapture.messages.size(), patchCapture.bytes);
}

void InstrumentHostService::emitHardwarePatchCapture (bool armed, const juce::String& partId,
                                                      int messages, int bytes)
{
    if (options.emit == nullptr)
        return;

    auto* obj = new juce::DynamicObject();
    obj->setProperty ("armed", armed);
    obj->setProperty ("partId", partId);
    obj->setProperty ("messages", messages);
    obj->setProperty ("bytes", bytes);
    options.emit ("instrumentHostHardwarePatchCapture", juce::var (obj));
}

void InstrumentHostService::queueHardwarePatchSend (const juce::String& partId)
{
    const auto* part = rack.getPerformance().findPart (partId);
    if (part == nullptr || ! part->hardware || part->hardwarePatchBase64.isEmpty())
        return;

    juce::MemoryBlock blob;
    if (! blob.fromBase64Encoding (part->hardwarePatchBase64))
        return;

    auto messages = splitSysexBlob (blob);
    if (messages.empty())
        return;

    // A second request for a part already sending replaces it rather than queueing behind
    // itself — pressing Send twice must not transmit the patch twice.
    for (auto it = patchSends.begin(); it != patchSends.end();)
        it = (it->partId == partId) ? patchSends.erase (it) : std::next (it);

    HardwarePatchSend send;
    send.partId = partId;
    send.messages = std::move (messages);
    patchSends.push_back (std::move (send));
}

void InstrumentHostService::drainHardwarePatchSends()
{
    if (patchSends.empty())
        return;

    auto& send = patchSends.front();

    // The part may have gone, or stopped being hardware, since the send was queued.
    const auto* part = rack.getPerformance().findPart (send.partId);
    if (part == nullptr || ! part->hardware)
    {
        patchSends.pop_front();
        return;
    }

    juce::MidiBuffer buffer;
    buffer.addEvent (send.messages[send.next], 0);
    const auto delivered = rack.sendHardwareMidi (send.partId, buffer);
    ++send.next;

    const auto total = (int) send.messages.size();
    const auto sent = (int) send.next;
    const auto percent = total > 0 ? (sent * 100) / total : 100;
    const auto done = send.next >= send.messages.size();

    // Progress speaks on whole percents and on the edges, not thirty times a second.
    if (options.emit != nullptr && (done || percent != send.lastReportedPercent))
    {
        send.lastReportedPercent = percent;
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("partId", send.partId);
        obj->setProperty ("sent", sent);
        obj->setProperty ("total", total);
        obj->setProperty ("done", done);
        // A sink that is not open is not an error worth stopping for — the port diagnostic
        // already says why — but it must not be reported as a patch that went home.
        obj->setProperty ("delivered", delivered);
        options.emit ("instrumentHostHardwarePatchSend", juce::var (obj));
    }

    if (done)
        patchSends.pop_front();
}

void InstrumentHostService::followPresetPages()
{
    // Watches every part's loaded preset rather than hooking each of the ten ways one gets
    // loaded (browser, walking, comparison, recall, capture...): a change is a change,
    // wherever it came from. The first sighting of a part only records it, so opening a
    // session does not jump the pages about.
    const auto& performance = rack.getPerformance();
    juce::String showPage;
    bool leavePresetPage = false;
    for (const auto& part : performance.parts)
    {
        auto [it, first] = seenPartPresets.try_emplace (part.partId, part.lastPresetRecordId);
        if (first || it->second == part.lastPresetRecordId)
            continue;
        it->second = part.lastPresetRecordId;
        if (part.lastPresetRecordId.isEmpty())
            continue;
        for (const auto& page : performance.pages)
            if (page.presetRecordId == part.lastPresetRecordId)
            {
                showPage = page.pageId;
                break;
            }
        if (showPage.isEmpty())
            leavePresetPage = true;
    }

    if (showPage.isEmpty() && leavePresetPage)
    {
        // A preset without a page of its own: if a preset page is showing, it belongs to a
        // sound that is no longer there, so go back to the first ordinary page.
        const auto* shown = performance.findPage (hardwarePageId());
        if (shown != nullptr && shown->presetRecordId.isNotEmpty())
            for (const auto& page : performance.pages)
                if (page.presetRecordId.isEmpty())
                {
                    showPage = page.pageId;
                    break;
                }
    }

    if (showPage.isNotEmpty() && showPage != currentSurfacePageId)
    {
        currentSurfacePageId = showPage;
        requestedSurfacePageId = showPage;
        requestedSurfacePageForSong = false;
    }
}

void InstrumentHostService::drainParameterEvents()
{
    tickShowSave();
    tickPlayerCreation();
    tickProductBuild();
    followPresetPages();
    drainProcessorFailures();
    tickAutomaticFailover();
    drainPerformanceRecordingMidi();
    tickPerformanceReplay();
    tickPendingSetlistRecall();
    drainEngineEvents();
    tickSceneMorph();
    tickArrangement();
    tickPresetAudition();
    // Generators run on this controlling-thread pump (30 Hz in both wrappers), where VST
    // parameter gestures and direct MIDI ports are safe to touch; musical phase still comes
    // from the audio engine's single transport.
    tickMidiLfos();
    tickEnvelopeGenerators();
    tickMsegs();
    tickRandomModulators();
    tickMidiHealth();
    tickLibrarySync();

    // A dedicated small packet, not a document/state push. Draining even when the browser
    // is hidden prevents old audio from flashing on reopening. The graph only accumulates
    // atomic peaks; all JSON allocation and event delivery happens here, at UI rate.
    const auto meterReadings = rack.drainMeters();
    if (surfaceMetersPage)
    {
        // The CTRL49's METERS page takes these at its own rate: keep the loudest until it does.
        const std::scoped_lock lock (surfaceMeterLock);
        for (const auto& reading : meterReadings)
        {
            auto& peak = surfaceMeterPeaks[reading.id];
            peak.first = juce::jmax (peak.first, reading.left);
            peak.second = juce::jmax (peak.second, reading.right);
        }
    }
    if (options.emit != nullptr)
    {
        juce::Array<juce::var> channels;
        for (const auto& reading : meterReadings)
        {
            auto* channel = new juce::DynamicObject();
            channel->setProperty ("id", reading.id);
            channel->setProperty ("left", reading.left);
            channel->setProperty ("right", reading.right);
            if (const auto* part = rack.getPerformance().findPart (reading.id); part != nullptr && ! part->hardware)
            {
                double total = 0.0;
                bool measured = false;
                const auto addLoad = [&] (juce::AudioProcessor* processor)
                {
                    if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (processor))
                        if (const auto load = worker->workerLoadPercent(); load >= 0.0)
                        { measured = true; total += load; }
                };
                addLoad (rack.getInstrument (reading.id));
                for (const auto& insert : part->effects)
                    if (! insert.bypassed) addLoad (rack.getEffect (insert.effectId));
                if (measured) channel->setProperty ("workerLoad", total);
            }
            channels.add (juce::var (channel));
        }
        auto* packet = new juce::DynamicObject();
        // Hardware feedback is display-only. Include attacks since the previous
        // tick so a tap shorter than a UI frame still lights the key once.
        std::bitset<128> lit;
        {
            const std::scoped_lock lock (midiActivityLock);
            for (const auto& [device, health] : midiInputHealth)
                if (! health.listed || lastPresentInputs.contains (device))
                    for (const auto& entry : health.heldNotes)
                        lit.set (static_cast<size_t> (entry.first & 127));
            lit |= keyboardAttacksSinceDrain;
            keyboardAttacksSinceDrain.reset();
        }
        juce::Array<juce::var> keyboardNotes;
        for (int note = 0; note < 128; ++note)
            if (lit.test (static_cast<size_t> (note))) keyboardNotes.add (note);
        packet->setProperty ("keyboardNotes", keyboardNotes);
        packet->setProperty ("channels", juce::var (channels));
        options.emit ("instrumentHostMeters", juce::var (packet));
    }

    // The MIDI activity readout: at most one event per drain, carrying the latest message —
    // a UI light needs "something arrived, this is what", not a message log.
    {
        juce::String device, text;
        int cc = -1, note = -1, channel = 0, value = 0;
        bool changed = false;
        juce::String attackDevice;
        int attackKey = -1, attackVelocity = 0, attackChannel = 0;
        juce::Array<juce::var> touch;
        {
            const std::scoped_lock lock (midiActivityLock);
            for (int i = 0; i < recentTouchCount; ++i)
            {
                const auto& t = recentTouch[(size_t) i];
                touch.add (juce::Array<juce::var> { t.kind, t.a, t.b });
            }
            recentTouchCount = 0;
            if (noteAttackPending)
            {
                attackDevice = lastNoteDevice;
                attackKey = lastNoteKey;
                attackVelocity = lastNoteVelocity;
                attackChannel = lastNoteChannel;
                noteAttackPending = false;
            }
            if (midiActivitySeq != midiActivityEmittedSeq)
            {
                midiActivityEmittedSeq = midiActivitySeq;
                device = midiActivityDevice;
                text = midiActivityText;
                cc = midiActivityCc;
                note = midiActivityNote;
                channel = midiActivityChannel;
                value = midiActivityValue;
                changed = true;
            }
        }
        if (changed && options.emit != nullptr)
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("device", device);
            obj->setProperty ("text", text);
            // -1 for anything that was not a controller: the drawing lights knobs, and a
            // note-on must not be allowed to match controller 0 by arithmetic accident.
            obj->setProperty ("cc", cc);
            obj->setProperty ("note", note);
            obj->setProperty ("channel", channel);
            obj->setProperty ("value", value);
            // [kind, a, b] per touch since the last drain: 0 note-on (note, velocity),
            // 1 controller (number, value), 2 channel pressure (-, value), 3 poly AT (note, value).
            obj->setProperty ("touch", touch);
            if (attackKey >= 0)
            {
                auto* attack = new juce::DynamicObject();
                attack->setProperty ("device", attackDevice);
                attack->setProperty ("note", attackKey);
                attack->setProperty ("velocity", attackVelocity);
                attack->setProperty ("channel", attackChannel);
                obj->setProperty ("attack", juce::var (attack));
            }
            options.emit ("instrumentHostMidiActivity", juce::var (obj));
        }
    }

    drainControllerEvents();
    drainChordLearn();
    drainHardwarePatchCapture();
    drainHardwarePatchSends();

    // The arp playhead: one tiny event whenever a part's live pattern step moved, nothing
    // while everything is idle. The UI only lights a column — timing stays the engine's,
    // never the WebView's (§18.8.13).
    if (options.emit != nullptr)
        for (const auto& part : rack.getPerformance().parts)
        {
            if (! part.arp.enabled || part.arp.velocityPattern.isEmpty())
                continue;

            const auto step = rack.arpLiveStep (part.partId);
            auto& last = lastArpStepByPart[part.partId];
            if (step == last)
                continue;
            last = step;

            auto* obj = new juce::DynamicObject();
            obj->setProperty ("partId", part.partId);
            obj->setProperty ("step", step);
            options.emit ("instrumentHostArpStep", juce::var (obj));
        }

    // The modules' lights: how many blocks each has changed something in. One small event per
    // part when any count moved, so an idle chain costs nothing.
    if (options.emit != nullptr)
        for (const auto& part : rack.getPerformance().parts)
        {
            std::array<perf::MidiInsertRack::ModuleActivity, perf::MidiInsertRack::maxSlots> counts;
            const auto n = rack.moduleActivity (part.partId, counts);
            juce::String key;
            for (int i = 0; i < n; ++i)
                key << counts[(size_t) i].slotId << '=' << (juce::int64) counts[(size_t) i].count << ';';
            auto& last = lastModuleActivityByPart[part.partId];
            if (key == last)
                continue;
            last = key;
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("partId", part.partId);
            auto* slots = new juce::DynamicObject();
            for (int i = 0; i < n; ++i)
                slots->setProperty (counts[(size_t) i].slotId, (juce::int64) counts[(size_t) i].count);
            obj->setProperty ("slots", juce::var (slots));
            options.emit ("instrumentHostModuleActivity", juce::var (obj));
        }

    // The Chords readout: what it last played from the set, the progression's next step and
    // which pads sound — one small event on change, for the editor's lights.
    if (options.emit != nullptr)
        for (const auto& part : rack.getPerformance().parts)
        {
            const auto live = rack.chordsLive (part.partId);
            if (! live.present)
                continue;
            const auto key = juce::String (live.lastChord) + ":" + juce::String (live.step)
                           + ":" + juce::String ((juce::int64) live.pads);
            auto& last = lastChordsLiveByPart[part.partId];
            if (key == last)
                continue;
            last = key;

            auto* obj = new juce::DynamicObject();
            obj->setProperty ("partId", part.partId);
            obj->setProperty ("chord", live.lastChord);
            obj->setProperty ("step", live.step);
            obj->setProperty ("pads", (juce::int64) live.pads);
            options.emit ("instrumentHostChordsLive", juce::var (obj));
        }

    // The hardware claim is a heartbeat, not a lock: an instance that dies stops writing and
    // the next one takes over after the timeout instead of finding a surface owned by a ghost.
    if (holdsHardwareSurface)
    {
        const auto now = juce::Time::currentTimeMillis();
        if (now - lastHardwareHeartbeat > hardwareHeartbeatMs)
        {
            lastHardwareHeartbeat = now;
            bool stillOwner = false;
            const auto locked = withHardwareClaimLock (hardwareOwnerFile(), [&]
            {
                const auto stored = juce::JSON::parse (hardwareOwnerFile().loadFileAsString());
                if (stored.getProperty ("instanceId", {}).toString() != instanceId)
                    return;

                auto* claim = new juce::DynamicObject();
                claim->setProperty ("instanceId", instanceId);
                claim->setProperty ("heartbeat", now);
                stillOwner = writeTextAtomically (hardwareOwnerFile(),
                                                   juce::JSON::toString (juce::var (claim)));
            });
            if (locked && stillOwner)
                lastHardwareHeartbeatConfirmed = now;
            else if (now - lastHardwareHeartbeatConfirmed >= hardwareSendFenceMs)
                holdsHardwareSurface = false;
        }
    }

    // The transport's own edges. The engine does not queue them (it has no reason to), so
    // they are noticed here, at the same rate everything else is drained.
    const auto playing = rack.getEngine().getTransport().isPlaying();
    if (playing != lastReportedPlaying)
    {
        lastReportedPlaying = playing;
        auto* payload = new juce::DynamicObject();
        payload->setProperty ("tempo", rack.getEngine().getTransport().getTempo());
        emitScriptEvent (playing ? "transportStarted" : "transportStopped", juce::var (payload));
    }

    for (auto& [partId, part] : partParameters)
    {
        // The plug-in says its program list changed: names that read "Empty" at load time
        // may be sounds now that its bank is in. Look again, and tell the browser if so.
        if (part.sync->takeProgramsChanged() && ingestProgramList (partId))
            emitLibrary (libraryView);

        juce::SortedSet<int> changed;
        juce::Array<PartParameterSync::Gesture> gestures;
        if (part.presetNameCheckDue > 0 && juce::Time::getMillisecondCounterHiRes() >= part.presetNameCheckDue)
        {
            part.presetNameCheckDue = 0;
            if (syncTyrellPresetName (partId)) emitState();
        }
        if (! part.sync->drain (changed, gestures))
            continue;

        auto* processor = targetProcessor (partId);
        if (processor == nullptr)
            continue;

        if (changed.size() > 1 && processor->getName().equalsIgnoreCase ("TyrellN6")
            && (editorTargetIds.contains (partId) || floatingEditorIds.contains (partId))
            && part.presetNameCheckDue == 0)
            part.presetNameCheckDue = juce::Time::getMillisecondCounterHiRes() + 250;

        const auto& processorParams = processor->getParameters();
        const auto idFor = [&part] (int index) -> juce::String
        {
            for (const auto& d : part.inventory.descriptors)
                if (d.index == index)
                    return d.definitionId;
            return {};
        };

        juce::Array<juce::var> changes;
        for (const auto index : changed)
        {
            if (! juce::isPositiveAndBelow (index, processorParams.size()))
                continue;
            auto* parameter = processorParams[index];
            const auto id = idFor (index);
            if (parameter == nullptr || id.isEmpty())
                continue;

            auto* obj = new juce::DynamicObject();
            obj->setProperty ("id",    id);
            obj->setProperty ("value", parameter->getValue());
            obj->setProperty ("text",  parameter->getCurrentValueAsText());
            changes.add (juce::var (obj));
            part.lastKnownValues[id] = parameter->getValue();
        }

        juce::Array<juce::var> gestureEvents;
        for (const auto& gesture : gestures)
        {
            const auto id = idFor (gesture.index);
            if (id.isEmpty())
                continue;
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("id",    id);
            obj->setProperty ("phase", gesture.begin ? "begin" : "end");
            gestureEvents.add (juce::var (obj));
        }

        // What the user reached for in the plug-in's OWN window, newest first. Our own writes
        // are excluded — they arrive as the same event and answer a different question.
        auto& touched = touchedParametersByTarget[partId];
        for (const auto index : changed)
        {
            const auto id = idFor (index);
            if (id.isEmpty() || parametersWrittenByUs.contains (id))
                continue;

            if (auto* parameter = processorParams[index])
            {
                const auto baseValue = parameter->getValue();
                if (updateModulationBase (partId, id, baseValue))
                    applyModulationTarget (partId, id);
                recordGestureValue (partId, id, baseValue);
                if (performanceRecording)
                {
                    auto* action = new juce::DynamicObject();
                    action->setProperty ("cmd", "setParameter");
                    action->setProperty ("partId", partId);
                    action->setProperty ("id", id);
                    action->setProperty ("value", baseValue);
                    recordPerformanceAction (juce::var (action));
                }
            }

            touched.removeString (id);
            touched.insert (0, id);

            // Armed: the first thing they moved is the thing they meant.
            if (parameterLearnPageId.isNotEmpty())
            {
                const auto pageId = std::exchange (parameterLearnPageId, {});
                const auto slotId = std::exchange (parameterLearnSlotId, {});

                // The same binding assignControlSlot builds, through the same call: a learned
                // assignment must be indistinguishable from a dragged one, class identity
                // included, or the two would resolve differently later.
                ControlBinding binding;
                binding.partId = partId;
                binding.pluginCeId = targetClassCeId (partId);
                binding.parameterId = id;

                if (rack.setSlotBinding (pageId, slotId, std::move (binding)))
                {
                    savePerformance();
                    emitState();
                }
                emitParameterLearn (false, pageId, slotId, id);
            }
        }
        while (touched.size() > maxTouchedParameters)
            touched.remove (touched.size() - 1);

        if (changes.isEmpty() && gestureEvents.isEmpty())
            continue;

        juce::Array<juce::var> touchedVars;
        for (const auto& id : touched)
            touchedVars.add (id);

        auto* root = new juce::DynamicObject();
        root->setProperty ("partId",   partId);
        root->setProperty ("changes",  changes);
        root->setProperty ("gestures", gestureEvents);
        root->setProperty ("touched",  touchedVars);
        if (options.emit != nullptr)
            options.emit ("instrumentHostParamValues", juce::var (root));
    }

    // Cleared at the END of the drain: a write made during this cycle is answered by a change
    // event in this cycle, and clearing earlier would let it through as a touch.
    parametersWrittenByUs.clear();
    refreshMidiPickups();
    tickSoundcheck();
}

void InstrumentHostService::setEditorPaneHooks (EditorPaneHooks hooks)
{
    options.editorPane = std::move (hooks);
}

void InstrumentHostService::reassertEditorPane()
{
    // showEditorFor may prune a target that disappeared while the outer editor was closed,
    // so iterate a copy rather than the live array.
    const auto intended = editorTargetIds;
    for (const auto& targetId : intended)
    {
        if (rack.getInstrument (targetId) != nullptr)
            showEditorFor (targetId);
        else
            showEditorForEffect (targetId);
    }
}

const PluginClassRecord* InstrumentHostService::findClass (const juce::String& ceId,
                                                           const ModuleRecord** moduleOut) const
{
    for (const auto& module : catalog.allModules())
        for (const auto& record : module.classes)
            if (record.ceId == ceId)
            {
                if (moduleOut != nullptr)
                    *moduleOut = &module;
                return &record;
            }

    return nullptr;
}

juce::File InstrumentHostService::snapshotCacheFile (const PluginClassRecord& record) const
{
    // Readable half so somebody looking in the folder can tell what they are looking at,
    // hashed half so it is unique: a ceId is an identifier string with characters a filename
    // cannot carry, and two vendors are perfectly free to both ship a "Compressor".
    const auto readable = juce::File::createLegalFileName (record.name).substring (0, 40).trim();
    const auto unique = juce::String::toHexString ((record.ceId + "|" + record.version).hashCode64());

    return options.dataDirectory.getChildFile ("plugin-thumbnails")
                                .getChildFile ((readable.isNotEmpty() ? readable + "-" : juce::String())
                                                 + unique + ".png");
}

juce::File InstrumentHostService::snapshotOverrideFile (const PluginClassRecord& record) const
{
    return snapshotCacheFile (record).getSiblingFile (
        snapshotCacheFile (record).getFileNameWithoutExtension() + "-custom.png");
}

juce::File InstrumentHostService::artworkFor (const PluginClassRecord& record) const
{
    // A picture the user chose beats everything, including the vendor's own. They looked at
    // what was there and decided otherwise, which is the end of the argument.
    if (options.dataDirectory != juce::File())
        if (const auto custom = snapshotOverrideFile (record); custom.existsAsFile())
            return custom;

    // Re-check worker output in the privileged process. A malicious plug-in controls the
    // disposable scanner, and old catalogues may predate its validation, so neither is a
    // trust boundary for an absolute path that the WebView can later request.
    if (record.snapshotPath.isNotEmpty())
        for (const auto& module : catalog.allModules())
            for (const auto& candidate : module.classes)
                if (candidate.ceId == record.ceId
                    && candidate.snapshotPath == record.snapshotPath)
                    if (const auto vendor = validatedVst3Snapshot (
                            juce::File (module.path), record.snapshotPath);
                        vendor != juce::File())
                        return vendor;

    if (options.dataDirectory == juce::File())
        return {};

    const auto cached = snapshotCacheFile (record);
    return cached.existsAsFile() ? cached : juce::File();
}

juce::String InstrumentHostService::artworkSourceFor (const PluginClassRecord& record) const
{
    const auto file = artworkFor (record);
    if (file == juce::File())
        return {};

    if (options.dataDirectory != juce::File() && file == snapshotOverrideFile (record))
        return "custom";

    return file.getFullPathName() == record.snapshotPath ? "vendor" : "capture";
}

bool InstrumentHostService::wantsEditorSnapshot (const juce::String& targetId) const
{
    const auto ceId = targetClassCeId (targetId);
    if (ceId.isEmpty() || options.dataDirectory == juce::File())
        return false;

    const std::scoped_lock lock (catalogLock);
    const auto* record = findClass (ceId);
    return record != nullptr && ! artworkFor (*record).existsAsFile();
}

void InstrumentHostService::offerEditorSnapshot (const juce::String& targetId,
                                                 const juce::Image& image)
{
    // Everything here is a reason to do nothing, and doing nothing costs the user a coloured
    // square with the right letters on it. Caching the wrong picture costs them a wrong
    // picture until they find the cache folder, so every gate fails towards the tile.
    if (! wantsEditorSnapshot (targetId))
        return;

    juce::File destination;
    {
        const std::scoped_lock lock (catalogLock);
        const auto* record = findClass (targetClassCeId (targetId));
        if (record == nullptr)
            return;

        destination = snapshotCacheFile (*record);
    }

    if (! editorSnapshot::writePng (editorSnapshot::downscaled (image, editorSnapshot::thumbnailMaxEdge),
                                    destination))
        return;

    // The picture exists now, and nothing else is going to say so: a thumbnail arriving is
    // not a rack mutation, so without this push it would appear the next time something
    // unrelated changed.
    emitState();
}

void InstrumentHostService::runScanNow()
{
    if (options.emit != nullptr)
        options.emit ("instrumentHostScanProgress", scanProgressPayload ("Scan started.", false));

    // The scan works on a COPY and swaps it in at the end: the coordinator holds a module's
    // scan for up to its timeout, and commands on the controlling thread (loading an
    // instrument, clearing a quarantine) must not block behind that, nor race the mutation.
    PluginCatalog working;
    {
        const std::scoped_lock lock (catalogLock);
        working = catalog;
    }

    juce::Array<juce::File> roots;
    if (options.includeDefaultScanRoots)
        roots = PluginScannerCoordinator::defaultWindowsVst3Roots();
    for (const auto& path : userScanPaths)
        if (juce::File (path).isDirectory())
            roots.add (juce::File (path));

    const auto candidates = PluginScannerCoordinator::enumerateVst3Candidates (roots);

    PluginScannerCoordinator::Options scanOptions;
    scanOptions.workerExecutable = options.workerExecutable;
    scanOptions.markerDirectory = options.dataDirectory;
    scanOptions.shouldContinue = [this] { return ! stopRequested.load(); };
    scanOptions.log = [this] (const juce::String& line)
    {
        if (options.emit != nullptr)
            options.emit ("instrumentHostScanProgress", scanProgressPayload (line, false));
    };

    PluginScannerCoordinator coordinator (scanOptions);
    const auto outcome = coordinator.scanModules (candidates, working);

    {
        const std::scoped_lock lock (catalogLock);
        catalog = working;
        saveCatalog();
    }

    scanBusy.store (false);

    if (options.emit != nullptr)
        options.emit ("instrumentHostScanProgress",
                      scanProgressPayload (juce::String (candidates.size()) + " candidates: "
                                           + juce::String (outcome.scanned) + " scanned, "
                                           + juce::String (outcome.skippedUnchanged) + " unchanged, "
                                           + juce::String (outcome.skippedQuarantined) + " quarantined, "
                                           + juce::String (outcome.skippedUnsupported) + " wrong architecture, "
                                           + juce::String (outcome.failed) + " failed.",
                                           true));
    // No state emit from here: this may be the scan thread, and the rack half of the state
    // payload belongs to the controlling thread. The final {done:true} above tells the UI to
    // ask for state through the normal command path.
}

juce::var InstrumentHostService::scanProgressPayload (const juce::String& line, bool done)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("line", line);
    obj->setProperty ("done", done);
    return juce::var (obj);
}

void InstrumentHostService::emitState()
{
    if (options.emit != nullptr)
        options.emit ("instrumentHostState", buildStatePayload());
}

void InstrumentHostService::emitError (const juce::String& message)
{
    if (options.emit != nullptr)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("message", message);
        options.emit ("instrumentHostError", juce::var (obj));
    }
}

juce::var InstrumentHostService::buildStatePayload()
{
    juce::Array<juce::var> instruments;
    juce::Array<juce::var> effectClasses;
    juce::Array<juce::var> modules;

    {
        const std::scoped_lock lock (catalogLock);

        // The plug-in's picture: the vendor's own if it shipped one, else the capture taken
        // the first time somebody opened its editor. Published rather than pathed — the
        // frontend gets a token it can fetch and nothing about where the file is.
        const auto classToVar = [this] (const PluginClassRecord& record)
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("ceId",    record.ceId);
            obj->setProperty ("name",    record.name);
            obj->setProperty ("vendor",  record.vendor);
            obj->setProperty ("version", record.version);
            if (const auto token = PluginSnapshotRegistry::instance()
                                     .publish (record.ceId, artworkFor (record));
                token.isNotEmpty())
            {
                // Absolute, at the resource provider's own root. A relative route resolved
                // against wherever the page came from: fine from the embedded bundle, but a dev
                // build's page comes from Vite, which answered with index.html, and every tile
                // showed its initials although the pictures were on disk and published. The
                // provider root is intercepted whichever origin loaded the page.
                obj->setProperty ("snapshotUrl", PluginSnapshotRegistry::routeUrl (token));
                // Which of the three is showing, so the UI can offer "use its own picture
                // again" only where there is one to go back to.
                obj->setProperty ("artworkSource", artworkSourceFor (record));
            }
            return juce::var (obj);
        };

        for (const auto& record : catalog.instrumentClasses())
            instruments.add (classToVar (record));

        for (const auto& record : catalog.effectClasses())
            effectClasses.add (classToVar (record));

        for (const auto& module : catalog.allModules())
        {
            // The browser projection lists instruments only, so the module row must say how
            // many of its classes qualify — "3 candidates scanned, nothing shown" is
            // undiagnosable without this number in the UI.
            int numInstruments = 0;
            for (const auto& record : module.classes)
                if (record.isInstrument)
                    ++numInstruments;

            auto* obj = new juce::DynamicObject();
            obj->setProperty ("path",              module.path);
            obj->setProperty ("quarantined",       module.quarantined);
            obj->setProperty ("missing",           module.missing);
            obj->setProperty ("failureCount",      module.failureCount);
            obj->setProperty ("lastFailureReason", module.lastFailureReason);
            // What the module says it is, and — when it is not on offer — the one sentence
            // saying why. A module absent from the browser with nothing anywhere explaining
            // its absence is the support question nobody can answer.
            juce::Array<juce::var> architectures;
            for (const auto& arch : module.architectures)
                architectures.add (arch);
            obj->setProperty ("architectures",      architectures);
            obj->setProperty ("unavailableReason",  module.unavailableReason());
            obj->setProperty ("numClasses",        module.classes.size());
            obj->setProperty ("numInstruments",    numInstruments);
            modules.add (juce::var (obj));
        }
    }

    const auto& performance = rack.getPerformance();

    const auto modulationBaseFor = [&performance] (const juce::String& targetId,
                                                   const juce::String& parameterId,
                                                   float fallback)
    {
        for (const auto& route : performance.modulationRoutes)
            if (route.targetId == targetId && route.parameterId == parameterId)
                return route.baseValue;
        return fallback;
    };

    const auto effectsProjection = [this] (const juce::Array<EffectSlot>& chain)
    {
        juce::Array<juce::var> out;
        for (const auto& slot : chain)
        {
            auto* e = new juce::DynamicObject();
            e->setProperty ("effectId",     slot.effectId);
            e->setProperty ("pluginCeId",   slot.pluginCeId);
            e->setProperty ("pluginName",   slot.pluginName);
            e->setProperty ("pluginVendor", slot.pluginVendor);
            e->setProperty ("bypassed",     slot.bypassed);
            e->setProperty ("hasProcessor", rack.effectHasProcessor (slot.effectId));
            e->setProperty ("unresolved",   slot.pluginCeId.isNotEmpty()
                                              && ! rack.effectHasProcessor (slot.effectId));
            out.add (juce::var (e));
        }
        return out;
    };

    juce::Array<juce::var> parts;
    for (const auto& part : performance.parts)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("effects", effectsProjection (part.effects));
        obj->setProperty ("partId",        part.partId);
        obj->setProperty ("pluginCeId",    part.pluginCeId);
        obj->setProperty ("pluginName",    part.pluginName);
        obj->setProperty ("pluginVendor",  part.pluginVendor);
        obj->setProperty ("destinationBusId", part.destinationBusId);
        obj->setProperty ("presetRecordId", part.lastPresetRecordId);
        if (const auto* preset = library.find (part.lastPresetRecordId); preset != nullptr
            && preset->sonic.measured && ! preset->sonic.silent && preset->sonic.peak > 0)
            obj->setProperty ("measuredPeak", preset->sonic.peak);
        obj->setProperty ("presetName",     part.lastPresetName);
        // Like gain and pan: the position the player set, not whatever a cable is doing
        // to it this instant.
        obj->setProperty ("morph",          morphProjection (part,
                                                modulationBaseFor (part.partId, "@morph",
                                                                   part.morphAmount)));
        obj->setProperty ("hasInstrument", rack.partHasInstrument (part.partId));
        obj->setProperty ("unresolved",    part.pluginCeId.isNotEmpty()
                                             && ! rack.partHasInstrument (part.partId));
        obj->setProperty ("channel",       part.midi.channel);
        obj->setProperty ("keyLow",        part.midi.keyLow);
        obj->setProperty ("keyHigh",       part.midi.keyHigh);
        obj->setProperty ("velocityLow",   part.midi.velocityLow);
        obj->setProperty ("velocityHigh",  part.midi.velocityHigh);
        obj->setProperty ("transpose",     part.midi.transpose);
        obj->setProperty ("enabled",       part.enabled);
        obj->setProperty ("mute",          part.mute);
        obj->setProperty ("solo",          part.solo);
        obj->setProperty ("volume",        modulationBaseFor (part.partId, "@gain",
                                                                part.volume * 0.5f) * 2.0f);
        obj->setProperty ("pan",           modulationBaseFor (part.partId, "@pan",
                                                                (part.pan + 1.0f) * 0.5f) * 2.0f - 1.0f);

        juce::Array<juce::var> sends;
        for (const auto& send : part.sends)
        {
            auto* s = new juce::DynamicObject();
            s->setProperty ("returnId", send.returnId);
            s->setProperty ("level",    modulationBaseFor (part.partId,
                                                             "@send:" + send.returnId,
                                                             send.level * 0.5f) * 2.0f);
            sends.add (juce::var (s));
        }
        obj->setProperty ("sends", sends);

        juce::Array<juce::var> extraOuts;
        for (const auto& extra : part.extraOuts)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("pairIndex", extra.pairIndex);
            o->setProperty ("gain",      extra.gain);
            extraOuts.add (juce::var (o));
        }
        obj->setProperty ("extraOuts", extraOuts);
        obj->setProperty ("outputChannels", rack.instrumentOutputChannels (part.partId));
        obj->setProperty ("outputPair",     part.outputPair);

        obj->setProperty ("midiSourcePartId", part.midiSourcePartId);
        obj->setProperty ("microtuningEnabled", part.microtuningEnabled);
        if (const auto tuningError = microtuningErrors.find (part.partId);
            tuningError != microtuningErrors.end())
            obj->setProperty ("microtuningError", tuningError->second);
        else
            obj->setProperty ("microtuningError", juce::String());
        obj->setProperty ("hardware", part.hardware);
        if (part.hardware)
        {
            obj->setProperty ("midiOutputId",       part.midiOutputId);
            obj->setProperty ("midiOutputName",     part.midiOutputName);
            obj->setProperty ("midiOutChannel",     part.midiOutChannel);
            obj->setProperty ("audioReturnChannel", part.audioReturnChannel);
            obj->setProperty ("audioReturnStereo",  part.audioReturnStereo);
            obj->setProperty ("programBank",        part.programBank);
            obj->setProperty ("programNumber",      part.programNumber);
            obj->setProperty ("deviceProfileId",    part.deviceProfileId);
            const auto errorIt = hardwareMidiErrors.find (part.partId);
            obj->setProperty ("midiOutError", errorIt != hardwareMidiErrors.end()
                                                ? errorIt->second : juce::String());

            // The patch itself never crosses the bridge. It is opaque manufacturer bytes
            // the WebView has no use for and every reason not to carry — a bank dump is
            // megabytes, and it would ride along on every state push. Its name and size are
            // what a person needs to see; "there is one" is what the buttons need to know.
            obj->setProperty ("hardwarePatchName",  part.hardwarePatchName);
            obj->setProperty ("hardwarePatchBytes", (int) ((part.hardwarePatchBase64.length() / 4) * 3));
            obj->setProperty ("hardwareRestore",    part.hardwareRestore);
            // What this synth's library patches are filed under, so the UI can offer the
            // right ones to compare with and to walk — the same target saveUserPreset writes.
            obj->setProperty ("hardwarePatchTarget", hardwarePatchTarget (part));
        }

        // What this part's own plug-ins cost. Shown because it names the thing to blame:
        // the graph compensates for it (JUCE's own PDC — see InstrumentRackHost.h), so the
        // part is not out of time, it is simply the reason everything else is waiting.
        obj->setProperty ("latencyMs", rack.partLatencySamples (part.partId)
                                         / rack.getSampleRate() * 1000.0);
        obj->setProperty ("arp",    perf::arpToVar (part.arp));
        obj->setProperty ("midiFx", perf::midiFxToVar (part.midiFx));
        obj->setProperty ("keyRoot", part.keyRoot);
        obj->setProperty ("keyScale", part.keyScale);
        {
            // The chain the UI actually edits. The legacy blocks above stay in the payload
            // because the part-level controls still read them — they are the first slot of
            // each family, projected where every existing panel already looks.
            juce::Array<juce::var> midiChain;
            for (const auto& slot : part.midiChain)
                midiChain.add (perf::midiSlotToVar (slot));
            obj->setProperty ("midiChain", midiChain);
        }
        parts.add (juce::var (obj));
    }

    juce::Array<juce::var> pages;
    for (const auto& page : performance.pages)
    {
        juce::Array<juce::var> slots;
        const auto liveSlots = surfaceSlots (page.pageId);
        for (int slotIndex = 0; slotIndex < page.slots.size(); ++slotIndex)
        {
            const auto& slot = page.slots.getReference (slotIndex);
            const auto& b = slot.binding;
            const auto resolved = bindingResolves (b);
            // Resolved live so a rename inside the plug-in shows through; the raw id for an
            // unresolved binding is exactly the diagnostic the repair needs.
            const auto displayName = slotDisplayName (b, resolved);

            auto* s = new juce::DynamicObject();
            s->setProperty ("slotId",      slot.slotId);
            s->setProperty ("assigned",    ! b.isEmpty());
            s->setProperty ("partId",      b.partId);
            s->setProperty ("parameterId", b.parameterId);
            s->setProperty ("label",       b.label);
            s->setProperty ("displayName", b.isEmpty() ? juce::String() : displayName);
            s->setProperty ("partName",    targetDisplayName (b.partId));
            s->setProperty ("rangeMin",    b.rangeMin);
            s->setProperty ("rangeMax",    b.rangeMax);
            s->setProperty ("inverted",    b.inverted);
            s->setProperty ("bipolar",     b.bipolar);
            s->setProperty ("resolved",    resolved);
            s->setProperty ("midiCc",      slot.midiCc);
            s->setProperty ("midiChannel", slot.midiChannel);
            s->setProperty ("midiNote",    slot.midiNote);
            s->setProperty ("midiPickup",  slot.midiPickup);
            s->setProperty ("midiRelative", slot.midiRelative);
            s->setProperty ("midiRelativeFormat", slot.midiRelativeFormat);
            int pickupDirection = 0;
            if (auto it = midiPickups.find ({ page.pageId, slot.slotId });
                it != midiPickups.end() && it->second.matches (slot) && resolved && slotIndex < liveSlots.size())
                pickupDirection = it->second.pickup.direction (controlBindingPosition (b));
            s->setProperty ("pickupDirection", pickupDirection);
            s->setProperty ("kind",        slot.kind);
            s->setProperty ("index",       slot.index);
            s->setProperty ("toggle",      b.toggle);
            s->setProperty ("steps",       b.steps);
            s->setProperty ("latched",     slot.latched);
            s->setProperty ("layer",       slot.layer);
            s->setProperty ("colour",      slot.colour);
            if (slotIndex < liveSlots.size())
            {
                const auto& live = liveSlots.getReference (slotIndex);
                s->setProperty ("value",     live.position);
                s->setProperty ("valueText", live.valueText);
            }
            else
            {
                s->setProperty ("value",     0.0);
                s->setProperty ("valueText", juce::String());
            }
            slots.add (juce::var (s));
        }

        auto* pg = new juce::DynamicObject();
        pg->setProperty ("pageId", page.pageId);
        pg->setProperty ("name",   page.name);
        pg->setProperty ("generated", page.generated);
        pg->setProperty ("envelopeLayout", page.envelopeLayout);
        pg->setProperty ("presetRecordId", page.presetRecordId);
        pg->setProperty ("presetName", page.presetName);
        pg->setProperty ("slots",  slots);
        // Every pad with more than one layer, and the one it is playing. A pad that is not
        // listed has a single layer — the drawing's default, as it is the model's.
        juce::Array<juce::var> padLayers;
        for (const auto& [padIndex, layers] : page.padLayers)
        {
            auto* l = new juce::DynamicObject();
            l->setProperty ("index",  padIndex);
            l->setProperty ("count",  layers.count);
            l->setProperty ("active", layers.active);
            padLayers.add (juce::var (l));
        }
        pg->setProperty ("padLayers", padLayers);
        auto* faderLayers = new juce::DynamicObject();
        faderLayers->setProperty ("count",  page.faderLayers.count);
        faderLayers->setProperty ("active", page.faderLayers.active);
        pg->setProperty ("faderLayers", juce::var (faderLayers));
        pages.add (juce::var (pg));
    }

    juce::Array<juce::var> macros;
    for (const auto& macro : performance.macros)
    {
        juce::Array<juce::var> targets;
        for (const auto& target : macro.targets)
        {
            auto* t = new juce::DynamicObject();
            t->setProperty ("targetId",    target.partId);
            t->setProperty ("parameterId", target.parameterId);
            t->setProperty ("targetName",  targetDisplayName (target.partId));
            t->setProperty ("displayName", slotDisplayName (target, bindingResolves (target)));
            t->setProperty ("rangeMin",    target.rangeMin);
            t->setProperty ("rangeMax",    target.rangeMax);
            t->setProperty ("inverted",    target.inverted);
            t->setProperty ("resolved",    bindingResolves (target));
            targets.add (juce::var (t));
        }

        auto* m = new juce::DynamicObject();
        m->setProperty ("macroId", macro.macroId);
        m->setProperty ("name",    macro.name);
        m->setProperty ("value",   macro.value);
        m->setProperty ("targets", targets);
        macros.add (juce::var (m));
    }

    juce::Array<juce::var> modulationRoutes;
    for (const auto& route : performance.modulationRoutes)
    {
        ControlBinding address;
        address.partId = route.targetId;
        address.pluginCeId = route.targetCeId;
        address.parameterId = route.parameterId;
        const auto resolved = modulationRouteResolves (route);

        auto* r = new juce::DynamicObject();
        r->setProperty ("routeId",       route.routeId);
        r->setProperty ("sourceType",    route.sourceType);
        r->setProperty ("sourceId",      route.sourceId);
        r->setProperty ("sourceChannel", route.sourceChannel);
        r->setProperty ("sourceNumber",  route.sourceNumber);
        r->setProperty ("sourceValue",   modulationSourceValue (route));
        r->setProperty ("targetId",      route.targetId);
        r->setProperty ("parameterId",   route.parameterId);
        r->setProperty ("targetName",    targetDisplayName (route.targetId));
        r->setProperty ("displayName",   slotDisplayName (address, resolved));
        r->setProperty ("amount",        route.amount);
        r->setProperty ("baseValue",     route.baseValue);
        r->setProperty ("enabled",       route.enabled);
        r->setProperty ("resolved",      resolved);
        modulationRoutes.add (juce::var (r));
    }

    juce::Array<juce::var> midiLfos;
    for (const auto& lfo : performance.midiLfos)
    {
        const auto runtime = midiLfoRuntimes.find (lfo.lfoId);
        juce::Array<juce::var> outputs;
        for (const auto& output : lfo.outputs)
        {
            const auto* target = performance.findPart (output.targetPartId);
            auto* o = new juce::DynamicObject();
            o->setProperty ("outputId",      output.outputId);
            o->setProperty ("type",          output.type);
            o->setProperty ("targetPartId",  output.targetPartId);
            o->setProperty ("targetName",    targetDisplayName (output.targetPartId));
            o->setProperty ("channel",       output.channel);
            o->setProperty ("number",        output.number);
            o->setProperty ("sysexTemplate", output.sysexTemplate);
            o->setProperty ("enabled",       output.enabled);
            o->setProperty ("resolved",      target != nullptr && target->hardware);
            outputs.add (juce::var (o));
        }

        auto* l = new juce::DynamicObject();
        l->setProperty ("lfoId",       lfo.lfoId);
        l->setProperty ("name",        lfo.name);
        l->setProperty ("shape",       lfo.shape);
        l->setProperty ("enabled",     lfo.enabled);
        l->setProperty ("sync",        lfo.sync);
        l->setProperty ("rateHz",      lfo.rateHz);
        l->setProperty ("syncBeats",   lfo.syncBeats);
        l->setProperty ("phaseOffset", lfo.phaseOffset);
        l->setProperty ("minimum",     lfo.minimum);
        l->setProperty ("maximum",     lfo.maximum);
        l->setProperty ("phase",       runtime != midiLfoRuntimes.end() ? runtime->second.phase : 0.0f);
        l->setProperty ("value",       runtime != midiLfoRuntimes.end() ? runtime->second.value : 0.0f);
        l->setProperty ("outputs",     outputs);
        midiLfos.add (juce::var (l));
    }

    juce::Array<juce::var> envelopes;
    for (const auto& envelope : performance.envelopes)
    {
        const auto runtime = envelopeRuntimes.find (envelope.envelopeId);
        auto* e = new juce::DynamicObject();
        e->setProperty ("envelopeId",    envelope.envelopeId);
        e->setProperty ("name",          envelope.name);
        e->setProperty ("enabled",       envelope.enabled);
        e->setProperty ("channel",       envelope.channel);
        e->setProperty ("noteLow",       envelope.noteLow);
        e->setProperty ("noteHigh",      envelope.noteHigh);
        e->setProperty ("retrigger",     envelope.retrigger);
        e->setProperty ("attackMs",      envelope.attackMs);
        e->setProperty ("decayMs",       envelope.decayMs);
        e->setProperty ("sustain",       envelope.sustain);
        e->setProperty ("releaseMs",     envelope.releaseMs);
        e->setProperty ("curve",         envelope.curve);
        e->setProperty ("velocityAmount", envelope.velocityAmount);
        e->setProperty ("stage",         runtime != envelopeRuntimes.end()
                                            ? envelopeStageName (runtime->second.stage) : "idle");
        e->setProperty ("stageProgress", runtime != envelopeRuntimes.end()
                                            ? runtime->second.progress : 0.0f);
        e->setProperty ("value",         runtime != envelopeRuntimes.end()
                                            ? runtime->second.value : 0.0f);
        e->setProperty ("gate",          runtime != envelopeRuntimes.end()
                                            && ! runtime->second.heldNotes.empty());
        envelopes.add (juce::var (e));
    }

    juce::Array<juce::var> msegs;
    for (const auto& mseg : performance.msegs)
    {
        const auto runtime = msegRuntimes.find (mseg.msegId);
        juce::Array<juce::var> points;
        for (const auto& point : mseg.points)
        {
            auto* p = new juce::DynamicObject();
            p->setProperty ("pointId",  point.pointId);
            p->setProperty ("position", point.position);
            p->setProperty ("value",    point.value);
            p->setProperty ("curve",    point.curve);
            points.add (juce::var (p));
        }
        auto* m = new juce::DynamicObject();
        m->setProperty ("msegId",      mseg.msegId);
        m->setProperty ("name",        mseg.name);
        m->setProperty ("enabled",     mseg.enabled);
        m->setProperty ("sync",        mseg.sync);
        m->setProperty ("rateHz",      mseg.rateHz);
        m->setProperty ("syncBeats",   mseg.syncBeats);
        m->setProperty ("phaseOffset", mseg.phaseOffset);
        m->setProperty ("phase",       runtime != msegRuntimes.end() ? runtime->second.phase : 0.0f);
        m->setProperty ("value",       runtime != msegRuntimes.end() ? runtime->second.value : 0.0f);
        m->setProperty ("points",      points);
        msegs.add (juce::var (m));
    }

    juce::Array<juce::var> randomModulators;
    for (const auto& random : performance.randomModulators)
    {
        const auto runtime = randomModulatorRuntimes.find (random.randomId);
        auto* r = new juce::DynamicObject();
        r->setProperty ("randomId",    random.randomId);
        r->setProperty ("name",        random.name);
        r->setProperty ("mode",        random.mode);
        r->setProperty ("enabled",     random.enabled);
        r->setProperty ("sync",        random.sync);
        r->setProperty ("rateHz",      random.rateHz);
        r->setProperty ("syncBeats",   random.syncBeats);
        r->setProperty ("seed",        random.seed);
        r->setProperty ("probability", random.probability);
        r->setProperty ("smoothing",   random.smoothing);
        r->setProperty ("stepSize",    random.stepSize);
        r->setProperty ("chaos",       random.chaos);
        r->setProperty ("minimum",     random.minimum);
        r->setProperty ("maximum",     random.maximum);
        r->setProperty ("phase",       runtime != randomModulatorRuntimes.end()
                                              ? runtime->second.phase : 0.0f);
        r->setProperty ("value",       runtime != randomModulatorRuntimes.end()
                                              ? runtime->second.value : 0.0f);
        r->setProperty ("step",        runtime != randomModulatorRuntimes.end()
                                              ? static_cast<juce::int64> (runtime->second.step) : -1);
        randomModulators.add (juce::var (r));
    }

    juce::Array<juce::var> layerGroups;
    for (const auto& group : performance.layerGroups)
    {
        juce::Array<juce::var> members;
        for (const auto& member : group.members)
        {
            const auto* part = performance.findPart (member.partId);
            auto* m = new juce::DynamicObject();
            m->setProperty ("partId",    member.partId);
            m->setProperty ("partName",  part == nullptr ? juce::String ("Missing part")
                                            : part->pluginName.isNotEmpty() ? part->pluginName
                                            : part->midiOutputName.isNotEmpty() ? part->midiOutputName
                                                                               : juce::String ("Empty part"));
            m->setProperty ("minimum",   member.minimum);
            m->setProperty ("maximum",   member.maximum);
            m->setProperty ("crossfade", member.crossfade);
            m->setProperty ("resolved",  part != nullptr && part->midiSourcePartId.isEmpty());
            members.add (juce::var (m));
        }

        auto* g = new juce::DynamicObject();
        g->setProperty ("layerGroupId", group.layerGroupId);
        g->setProperty ("name",         group.name);
        g->setProperty ("enabled",      group.enabled);
        g->setProperty ("allocation",   group.allocation);
        g->setProperty ("source",       group.source);
        g->setProperty ("controller",   group.controller);
        g->setProperty ("macroId",      group.macroId);
        g->setProperty ("members",      members);
        layerGroups.add (juce::var (g));
    }

    juce::Array<juce::var> buses;
    for (const auto& bus : performance.buses)
    {
        auto* b = new juce::DynamicObject();
        b->setProperty ("busId",            bus.busId);
        b->setProperty ("name",             bus.name);
        b->setProperty ("level",            bus.level);
        b->setProperty ("destinationBusId", bus.destinationBusId);
        b->setProperty ("effects",          effectsProjection (bus.effects));
        // What this bus adds on the way out, its own destination included. Compensated by
        // the graph, shown here because it is still what the bus costs the rig.
        b->setProperty ("latencyMs", rack.busLatencySamples (bus.busId)
                                       / rack.getSampleRate() * 1000.0);
        buses.add (juce::var (b));
    }

    juce::Array<juce::var> returns;
    for (const auto& chain : performance.returns)
    {
        auto* r = new juce::DynamicObject();
        r->setProperty ("returnId", chain.returnId);
        r->setProperty ("name",     chain.name);
        r->setProperty ("level",    chain.level);
        r->setProperty ("effects",  effectsProjection (chain.effects));
        returns.add (juce::var (r));
    }

    auto* rackObj = new juce::DynamicObject();
    rackObj->setProperty ("performanceId", performance.performanceId);
    rackObj->setProperty ("focusedPartId", performance.focusedPartId);
    rackObj->setProperty ("parts", parts);
    rackObj->setProperty("shortcutBanks",performance.bankState());
    rackObj->setProperty ("controllerNavigation", performance.controllerNavigation);
    rackObj->setProperty ("masterEq", performance.masterEq.toVar());
    rackObj->setProperty ("masterEffects", effectsProjection (performance.masterEffects));
    rackObj->setProperty ("returns", returns);
    rackObj->setProperty ("buses", buses);
    rackObj->setProperty ("macros", macros);
    rackObj->setProperty ("midiLfos", midiLfos);
    rackObj->setProperty ("envelopes", envelopes);
    rackObj->setProperty ("msegs", msegs);
    rackObj->setProperty ("randomModulators", randomModulators);
    rackObj->setProperty ("layerGroups", layerGroups);
    rackObj->setProperty ("modulationRoutes", modulationRoutes);
    rackObj->setProperty ("pages", pages);
    {
        const auto& audition = performance.presetAudition;
        auto* a = new juce::DynamicObject();
        a->setProperty ("enabled",      audition.enabled);
        a->setProperty ("phrase",       audition.phrase);
        a->setProperty ("rootNote",     audition.rootNote);
        a->setProperty ("velocity",     audition.velocity);
        a->setProperty ("noteLengthMs", audition.noteLengthMs);
        a->setProperty ("gapMs",        audition.gapMs);
        a->setProperty ("playing",      presetAuditionPlaying);
        rackObj->setProperty ("presetAudition", juce::var (a));
    }
    {
        auto* comparison = new juce::DynamicObject();
        comparison->setProperty ("active", soundComparison.active);
        comparison->setProperty ("partId", soundComparison.partId);
        comparison->setProperty ("index", soundComparison.index);
        comparison->setProperty ("count", soundComparison.recordIds.size());
        comparison->setProperty ("originalName",
                                 soundComparison.originalPresetName.isNotEmpty()
                                   ? soundComparison.originalPresetName
                                   : juce::String ("Original sound"));
        comparison->setProperty ("originalRecordId",
                                 soundComparison.originalPresetRecordId);
        juce::Array<juce::var> comparisonRecordIds;
        for (const auto& id : soundComparison.recordIds)
            comparisonRecordIds.add (id);
        comparison->setProperty ("recordIds", comparisonRecordIds);
        juce::String recordId, name;
        if (soundComparison.active
            && juce::isPositiveAndBelow (soundComparison.index,
                                         soundComparison.recordIds.size()))
        {
            recordId = soundComparison.recordIds[soundComparison.index];
            if (const auto* record = library.find (recordId))
                name = record->name;
        }
        comparison->setProperty ("recordId", recordId);
        comparison->setProperty ("name", name);
        rackObj->setProperty ("soundComparison", juce::var (comparison));
    }
    {
        const auto& tuning = performance.microtuning;
        auto* t = new juce::DynamicObject();
        t->setProperty ("enabled",            tuning.enabled);
        t->setProperty ("name",               tuning.name);
        t->setProperty ("sourceName",         tuning.sourceName);
        t->setProperty ("rootMidiNote",       tuning.rootMidiNote);
        t->setProperty ("referenceMidiNote",  tuning.referenceMidiNote);
        t->setProperty ("referenceFrequency", tuning.referenceFrequency);
        t->setProperty ("mtsDeviceId",        tuning.mtsDeviceId);
        t->setProperty ("mtsProgram",         tuning.mtsProgram);
        t->setProperty ("degreeCount",        juce::jmax (0, tuning.degreesCents.size() - 1));
        t->setProperty ("periodCents",        tuning.hasUsableScale()
                                                   ? tuning.degreesCents.getLast() : 0.0);
        juce::Array<juce::var> degrees;
        for (const auto cents : tuning.degreesCents)
            degrees.add (cents);
        t->setProperty ("degreesCents", degrees);
        rackObj->setProperty ("microtuning", juce::var (t));
    }
    {
        juce::Array<juce::var> canvasPositions;
        for (const auto& position : performance.canvasPositions)
        {
            auto* c = new juce::DynamicObject();
            c->setProperty ("nodeId", position.nodeId);
            c->setProperty ("x",      position.x);
            c->setProperty ("y",      position.y);
            canvasPositions.add (juce::var (c));
        }
        rackObj->setProperty ("canvasPositions", canvasPositions);
    }
    rackObj->setProperty ("masterLatencyMs", rack.masterLatencySamples()
                                               / rack.getSampleRate() * 1000.0);

    auto* audio = new juce::DynamicObject();
    auto* device = deviceManager.getCurrentAudioDevice();
    audio->setProperty ("enabled",    options.enableAudio);
    audio->setProperty ("running",    audioRunning && device != nullptr);
    audio->setProperty ("deviceName", device != nullptr ? device->getName() : juce::String());
    audio->setProperty ("sampleRate", device != nullptr ? device->getCurrentSampleRate() : 0.0);
    audio->setProperty ("bufferSize", device != nullptr ? device->getCurrentBufferSizeSamples() : 0);
    audio->setProperty ("inputChannels", device != nullptr
                                           ? device->getActiveInputChannels().countNumberOfSetBits() : 0);
    // §18.7.11's resource visibility, in the simplest honest form the device layer offers:
    // whole-engine DSP load and the xrun count. Zeros while audio is off.
    audio->setProperty ("cpu",   audioRunning && device != nullptr ? deviceManager.getCpuUsage() : 0.0);
    audio->setProperty ("xruns", audioRunning && device != nullptr ? deviceManager.getXRunCount() : 0);

    auto* root = new juce::DynamicObject();
    root->setProperty ("instruments", instruments);
    root->setProperty ("effectClasses", effectClasses);
    root->setProperty ("modules", modules);
    root->setProperty ("scanPaths", [this]
    {
        juce::Array<juce::var> paths;
        for (const auto& p : userScanPaths)
            paths.add (p);
        return paths;
    }());
    root->setProperty ("performance", performancePayload());
    root->setProperty ("soundcheck", soundcheckPayload());
    root->setProperty ("surfacePages", surfacePagesVar());
    // Which program the page is drawing: the editor, or a player (installed as one, or the
    // editor trying its show as one). The page hides what a player lacks; the refusal above is
    // what makes it true.
    root->setProperty ("player", isPlayer());
    root->setProperty ("playerInstalled", options.player);
    root->setProperty ("shows", showsPayload());
    root->setProperty ("players", playersPayload());
    root->setProperty ("creator", creatorPayload());
    root->setProperty ("product", productPayload());
    root->setProperty ("reliability", reliabilityPayload());
    root->setProperty ("licence", licencePayload());
    root->setProperty ("stageLocked", stageLocked);
    auto* history = new juce::DynamicObject();
    const auto blockedHistory = historyBlockedReason();
    history->setProperty ("blockedReason", blockedHistory);
    history->setProperty ("canUndo", blockedHistory.isEmpty() && ! editHistory.undo.empty());
    history->setProperty ("canRedo", blockedHistory.isEmpty() && ! editHistory.redo.empty());
    history->setProperty ("undoLabel", editHistory.undo.empty() ? juce::String() : editHistory.undo.back().label);
    history->setProperty ("redoLabel", editHistory.redo.empty() ? juce::String() : editHistory.redo.back().label);
    for (bool redo : {false,true})
    {
        juce::Array<juce::var> labels;
        const auto& entries=redo ? editHistory.redo : editHistory.undo;
        for(auto it=entries.rbegin();it!=entries.rend();++it) labels.add(it->label);
        history->setProperty(redo ? "redoSteps" : "undoSteps",labels);
    }
    root->setProperty ("editHistory", juce::var (history));
    root->setProperty ("scanning", scanBusy.load());
    juce::Array<juce::var> dockedEditors;
    for (const auto& targetId : editorTargetIds)
        dockedEditors.add (targetId);
    root->setProperty ("editorOpenPartIds", dockedEditors);
    // Kept for older front ends: the most recently opened card was the only value they knew.
    root->setProperty ("editorOpenPartId", editorTargetIds.isEmpty()
                                                ? juce::String()
                                                : editorTargetIds[editorTargetIds.size() - 1]);
    {
        juce::Array<juce::var> floating;
        for (const auto& partId : floatingEditorIds)
            floating.add (partId);
        root->setProperty ("floatingEditorPartIds", floating);
    }
    root->setProperty ("responseProfiles", loadResponseProfiles());
    root->setProperty ("modulePresets", loadModulePresets());
    root->setProperty ("responseProfileForPorts",
                       responseProfileForPorts().getProperty ("name", {}).toString());
    root->setProperty ("audio", juce::var (audio));
    root->setProperty ("rack", juce::var (rackObj));
    return juce::var (root);
}

// -- the performance surface runtime (Stage 6, §18.8.10) -------------------------------------

InstrumentHostService::SurfaceTransport InstrumentHostService::surfaceTransport() const
{
    const auto& transport = rack.getEngine().getTransport();

    SurfaceTransport view;
    view.playing = transport.isPlayingOrPending();
    view.tempo = transport.getTempo();
    double fraction = 0.0;
    transport.positionInBarsBeats (view.bar, view.beat, fraction);
    view.beatsPerBar = transport.getTimeSignatureNumerator();
    view.externalClock = transport.isExternalClockEnabled();
    view.clockLost = transport.hasLostExternalClock();

    const auto& performance = rack.getPerformance();
    if (juce::isPositiveAndBelow (performance.setlist.currentIndex, performance.setlist.items.size()))
        view.song = performance.setlist.items.getReference (performance.setlist.currentIndex).name;
    if (const auto* scene = performance.findScene (currentSceneId))
        view.scene = scene->name;
    return view;
}

juce::Array<InstrumentHostService::SurfaceClip> InstrumentHostService::surfaceClips() const
{
    juce::Array<SurfaceClip> views;
    const auto& performance = rack.getPerformance();
    const auto& engine = rack.getEngine();

    for (int i = 0; i < performance.clips.size(); ++i)
    {
        const auto& clip = performance.clips.getReference (i);
        views.add ({ clip.clipId, clip.name, engine.isClipActive (i), engine.isClipPending (i),
                     engine.clipPhase (i) });
    }

    return views;
}

juce::StringArray InstrumentHostService::surfaceSceneNames() const
{
    juce::StringArray names;
    for (const auto& scene : rack.getPerformance().scenes)
        names.add (scene.name);
    return names;
}

bool InstrumentHostService::surfaceClipPad (int padIndex)
{
    const auto& performance = rack.getPerformance();
    if (! juce::isPositiveAndBelow (padIndex, performance.clips.size()))
        return false;

    // The pad is a toggle, and it goes through the same quantized launch the UI uses — the
    // driver decides nothing about timing, and the clip's own quantization governs its stop
    // exactly as it governs its start.
    const auto stopping = rack.getEngine().isClipActive (padIndex);
    if (stopping)
        rack.getEngine().stopClip (padIndex, performance.clips.getReference (padIndex).launchQuantize);
    else
        rack.getEngine().launchClip (padIndex);

    if (! handlingCommand)
    {
        auto* action = new juce::DynamicObject();
        action->setProperty ("cmd", stopping ? "stopClip" : "launchClip");
        action->setProperty ("clipId", performance.clips.getReference (padIndex).clipId);
        recordPerformanceAction (juce::var (action));
    }

    return true;
}

bool InstrumentHostService::surfaceScenePad (int padIndex)
{
    const auto& scenes = rack.getPerformance().scenes;
    if (! juce::isPositiveAndBelow (padIndex, scenes.size()))
        return false;

    const auto sceneId = scenes.getReference (padIndex).sceneId;
    const auto launched = launchScene (sceneId);
    if (launched && ! handlingCommand)
    {
        auto* action = new juce::DynamicObject();
        action->setProperty ("cmd", "launchScene");
        action->setProperty ("sceneId", sceneId);
        recordPerformanceAction (juce::var (action));
    }
    return launched;
}

perf::Lane* InstrumentHostService::surfaceLane()
{
    auto& performance = const_cast<Performance&> (rack.getPerformance());

    auto* pattern = surfacePatternId.isNotEmpty() ? performance.findPattern (surfacePatternId)
                                                  : (performance.patterns.isEmpty()
                                                       ? nullptr
                                                       : &performance.patterns.getReference (0));
    if (pattern == nullptr)
        return nullptr;

    if (surfaceLaneId.isNotEmpty())
        if (auto* lane = pattern->findLane (surfaceLaneId))
            return lane;

    return pattern->lanes.isEmpty() ? nullptr : &pattern->lanes.getReference (0);
}

bool InstrumentHostService::setSurfaceLane (const juce::String& patternId, const juce::String& laneId)
{
    const auto& performance = rack.getPerformance();
    const auto* pattern = performance.findPattern (patternId);
    if (pattern == nullptr || pattern->findLane (laneId) == nullptr)
        return false;

    surfacePatternId = patternId;
    surfaceLaneId = laneId;
    return true;
}

bool InstrumentHostService::surfaceStepPad (int padIndex)
{
    auto* lane = surfaceLane();
    auto* step = lane != nullptr ? lane->findStep (padIndex) : nullptr;
    if (step == nullptr)
        return false;

    step->active = ! step->active;
    if (step->active && lane->type == perf::LaneType::note && step->note == 0)
        step->note = 60;

    if (! handlingCommand)
    {
        auto* action = new juce::DynamicObject();
        action->setProperty ("cmd", "surfaceStepPad");
        action->setProperty ("padIndex", padIndex);
        recordPerformanceAction (juce::var (action));
    }

    recompilePerformance();
    savePerformance();
    emitState();
    return true;
}

bool InstrumentHostService::nudgePerformanceEncoder (SurfaceEncoder encoder, int delta)
{
    // Relative movement, like Stage 3's slot nudge: there is no absolute knob position to
    // jump to, which is what keeps a page or Performance change from snapping a value.
    const auto amount = (float) delta / 127.0f;
    if (! handlingCommand)
    {
        auto* action = new juce::DynamicObject();
        action->setProperty ("cmd", "surfacePerformanceEncoder");
        action->setProperty ("encoder", (int) encoder);
        action->setProperty ("delta", delta);
        recordPerformanceAction (juce::var (action));
    }

    if (encoder == SurfaceEncoder::tempo)
    {
        auto& transport = rack.getEngine().getTransport();
        const auto tempo = juce::jlimit (20.0, 300.0, transport.getTempo() + (double) delta);
        transport.setTempo (tempo);
        const_cast<Performance&> (rack.getPerformance()).transport.tempo = tempo;
        savePerformance();
        emitState();
        return true;
    }

    if (encoder == SurfaceEncoder::masterLevel)
    {
        // The eighth encoder: the whole rack's level, as a hardware master knob. 0..2 like
        // the mixer's, so a full turn up from unity has somewhere to go.
        // The rack directly: this nudge is already recorded above as itself, and going through
        // setMasterLevel would record it a second time for replay.
        rack.setMasterLevel (juce::jlimit (0.0f, 2.0f, rack.getPerformance().masterLevel + amount));
        schedulePerformanceSave();
        emitState();
        return true;
    }

    auto* lane = surfaceLane();
    if (lane == nullptr)
        return false;

    auto& performance = const_cast<Performance&> (rack.getPerformance());
    auto* pattern = surfacePatternId.isNotEmpty() ? performance.findPattern (surfacePatternId)
                                                  : &performance.patterns.getReference (0);

    switch (encoder)
    {
        case SurfaceEncoder::swing:
            if (pattern != nullptr)
                pattern->swing = juce::jlimit (0.0f, 0.75f, pattern->swing + amount);
            break;

        case SurfaceEncoder::rate:
        {
            // Rate steps through the musically useful divisions rather than every integer.
            static const int rates[] = { 1, 2, 3, 4, 6, 8, 12, 16 };
            int index = 3;
            for (int i = 0; i < (int) std::size (rates); ++i)
                if (rates[i] == lane->stepsPerBeat)
                    index = i;
            index = juce::jlimit (0, (int) std::size (rates) - 1, index + (delta > 0 ? 1 : -1));
            lane->stepsPerBeat = rates[index];
            break;
        }

        case SurfaceEncoder::length:
            lane->stepCount = juce::jlimit (1, 128, lane->stepCount + (delta > 0 ? 1 : -1));
            lane->resizeSteps();
            break;

        case SurfaceEncoder::gate:
        case SurfaceEncoder::probability:
        case SurfaceEncoder::velocity:
            // These are per step, so they move every ACTIVE step of the focused lane
            // together: one encoder, the whole lane, which is what a groove box does.
            for (auto& step : lane->steps)
            {
                if (! step.active)
                    continue;
                if (encoder == SurfaceEncoder::gate)
                    step.gate = juce::jlimit (0.05f, 4.0f, step.gate + amount);
                else if (encoder == SurfaceEncoder::probability)
                    step.probability = juce::jlimit (0, 100, step.probability + delta);
                else
                    step.velocity = juce::jlimit (1, 127, step.velocity + delta);
            }
            break;

        case SurfaceEncoder::tempo:
            break;   // handled above
    }

    recompilePerformance();
    savePerformance();
    emitState();
    return true;
}

// -- the scripting surface (Stage 6, §18.8.11) ------------------------------------------------

void InstrumentHostService::emitScriptEvent (const juce::String& event, const juce::var& payload) const
{
    if (options.scriptEvent != nullptr)
        options.scriptEvent (event, payload);
}

juce::var InstrumentHostService::scriptPerformanceState() const
{
    const auto transport = surfaceTransport();

    auto* transportObj = new juce::DynamicObject();
    transportObj->setProperty ("playing", transport.playing);
    transportObj->setProperty ("tempo",   transport.tempo);
    transportObj->setProperty ("bar",     transport.bar);
    transportObj->setProperty ("beat",    transport.beat);

    juce::Array<juce::var> clips;
    for (const auto& clip : surfaceClips())
    {
        auto* c = new juce::DynamicObject();
        c->setProperty ("clipId", clip.clipId);
        c->setProperty ("name",   clip.name);
        c->setProperty ("active", clip.active);
        c->setProperty ("pending", clip.pending);
        clips.add (juce::var (c));
    }

    juce::Array<juce::var> scenes;
    for (const auto& scene : rack.getPerformance().scenes)
    {
        auto* s = new juce::DynamicObject();
        s->setProperty ("sceneId", scene.sceneId);
        s->setProperty ("name",    scene.name);
        scenes.add (juce::var (s));
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("transport", juce::var (transportObj));
    root->setProperty ("clips",     clips);
    root->setProperty ("scenes",    scenes);
    root->setProperty ("setlistIndex", rack.getPerformance().setlist.currentIndex);
    return juce::var (root);
}

juce::var InstrumentHostService::runScriptAction (const juce::String& action, const juce::var& payload)
{
    // A closed list. Anything not named here returns nothing at all, so a script cannot probe
    // its way into the rest of the command surface (§18.8.11's "bounded APIs").
    static const char* allowed[] =
    {
        "transport.play", "transport.stop", "transport.continue", "transport.setTempo",
        "clip.launch", "clip.stop", "clip.stopAll",
        "scene.launch",
        "setlist.next", "setlist.previous", "setlist.go",
        "performance.state",
        "panic",
    };

    bool known = false;
    for (const auto* name : allowed)
        known = known || action == name;
    if (! known)
        return {};

    // §20 puts "advanced scripting and package development" in Pro. Reading the performance
    // state is deliberately NOT gated: a script that can only look is how somebody decides
    // whether the tier is worth buying, and §26.3's rule against disabling half the keyboard
    // reads the same way here — the refusal is on acting, not on knowing.
    if (action != "performance.state"
        && ! entitlements().allows (licensing::Feature::advancedScripting))
    {
        auto* refused = new juce::DynamicObject();
        refused->setProperty ("ok", false);
        refused->setProperty ("error", licensing::featureRefusal (
            licensing::Feature::advancedScripting, entitlements().edition));
        return juce::var (refused);
    }

    if (action == "performance.state")
        return scriptPerformanceState();

    if (action == "transport.play")        { rack.getEngine().getTransport().start(); }
    else if (action == "transport.stop")   { rack.getEngine().getTransport().stop(); }
    else if (action == "transport.continue") { rack.getEngine().getTransport().continuePlayback(); }
    else if (action == "transport.setTempo")
    {
        const auto tempo = juce::jlimit (20.0, 300.0, (double) payload.getProperty ("tempo", 120.0));
        rack.getEngine().getTransport().setTempo (tempo);
        const_cast<Performance&> (rack.getPerformance()).transport.tempo = tempo;
        savePerformance();
    }
    else if (action == "clip.launch" || action == "clip.stop")
    {
        const auto clipId = payload.getProperty ("clipId", {}).toString();
        const auto index = rack.getPerformance().indexOfClip (clipId);
        const auto* clip = rack.getPerformance().findClip (clipId);
        if (index < 0 || clip == nullptr)
            return {};
        if (action == "clip.launch")
            rack.getEngine().launchClip (index);
        else
            rack.getEngine().stopClip (index, clip->launchQuantize);
    }
    else if (action == "clip.stopAll")
    {
        rack.getEngine().stopAllClips (rack.getPerformance().transport.defaultQuantize);
    }
    else if (action == "scene.launch")
    {
        if (! launchScene (payload.getProperty ("sceneId", {}).toString()))
            return {};
    }
    else if (action == "setlist.next" || action == "setlist.previous" || action == "setlist.go")
    {
        const auto current = rack.getPerformance().setlist.currentIndex;
        const auto index = action == "setlist.go" ? (int) payload.getProperty ("index", 0)
                         : action == "setlist.next" ? current + 1 : current - 1;
        if (! goToSetlistItem (index))
            return {};
    }
    else if (action == "panic")
    {
        rack.panicAll();
    }

    emitState();

    auto* ok = new juce::DynamicObject();
    ok->setProperty ("ok", true);
    return juce::var (ok);
}

// -- project portability, recovery and instance arbitration (Stage 7) -------------------------

InstrumentHostService::RestoreReport InstrumentHostService::lastRestoreReport() const
{
    RestoreReport restoreReport;
    const auto& performance = rack.getPerformance();

    for (const auto& part : performance.parts)
    {
        if (part.hardware || part.pluginCeId.isEmpty() || rack.partHasInstrument (part.partId))
            continue;
        restoreReport.missingInstruments.addIfNotAlreadyThere (
            part.pluginName.isNotEmpty() ? part.pluginName : part.pluginCeId);
    }

    const auto noteMissingEffects = [this, &restoreReport] (const juce::Array<EffectSlot>& chain)
    {
        for (const auto& slot : chain)
            if (slot.pluginCeId.isNotEmpty() && ! rack.effectHasProcessor (slot.effectId))
                restoreReport.missingEffects.addIfNotAlreadyThere (
                    slot.pluginName.isNotEmpty() ? slot.pluginName : slot.pluginCeId);
    };

    for (const auto& part : performance.parts)
        noteMissingEffects (part.effects);
    noteMissingEffects (performance.masterEffects);
    for (const auto& chain : performance.returns)
        noteMissingEffects (chain.effects);

    if (restoreReport.degraded())
        restoreReport.notes.add ("The parts and slots below kept their identity and saved state — "
                                 "install what is missing and reopen to get them back.");

    // Safe startup makes "missing" ambiguous, and the difference is the whole repair: a plug-in
    // that is not installed needs installing, while one this run REFUSED needs a click. Both
    // appear above as unresolved, because that is what the rack sees; only this note can tell
    // them apart, so it names the modules and says which repair applies.
    if (! safeModeRefusals.empty())
    {
        juce::StringArray refused;
        for (const auto& [modulePath, reason] : safeModeRefusals)
            refused.addIfNotAlreadyThere (juce::File (modulePath).getFileNameWithoutExtension());

        restoreReport.notes.add (
            (refused.size() == 1 ? refused[0] + " was not loaded"
                                 : refused.joinIntoString (", ") + " were not loaded")
            + " because safe startup is on. Nothing is missing from this machine — clear the "
              "suspect and reopen the project to load it again.");
    }

    return restoreReport;
}

SafeMode::Level InstrumentHostService::safeModeLevel() const
{
    return safeMode != nullptr ? safeMode->level() : SafeMode::Level::normal;
}

void InstrumentHostService::setSafeModeLevel (SafeMode::Level level)
{
    if (safeMode != nullptr)
        safeMode->setLevel (level);
}

juce::Array<SafeMode::Suspect> InstrumentHostService::safeModeSuspects() const
{
    return safeMode != nullptr ? safeMode->suspects() : juce::Array<SafeMode::Suspect>();
}

void InstrumentHostService::clearSafeModeSuspect (const juce::String& modulePath)
{
    if (safeMode != nullptr)
        safeMode->clearSuspect (modulePath);

    // The refusal record is about this run and stays until a restore actually retries the
    // module. Dropping it here would report a repair that has not happened yet.
}

void InstrumentHostService::clearAllSafeModeSuspects()
{
    if (safeMode != nullptr)
        safeMode->clearAllSuspects();
}

juce::String InstrumentHostService::safeModeRefusal (const juce::String& modulePath) const
{
    return safeMode != nullptr ? safeMode->reasonFor (modulePath) : juce::String();
}

PlatformReport InstrumentHostService::platformReport() const
{
    return checkPlatformSupport (options.dataDirectory);
}

juce::Array<ActiveHostingMarker::Incident> InstrumentHostService::activeHostingIncidents() const
{
    return activeMarker != nullptr ? activeMarker->incidents()
                                   : juce::Array<ActiveHostingMarker::Incident>();
}

juce::var InstrumentHostService::packageIdentity() const
{
    // Which product, and which revision of it, wrote this state. A project that travels to
    // another machine can then say "this was made by X 1.2" rather than failing mutely.
    auto* identity = new juce::DynamicObject();
    identity->setProperty ("packageId",      hostProject.getProperty ("appId", {}).toString());
    identity->setProperty ("packageName",    hostProject.getProperty ("productName", {}).toString());
    identity->setProperty ("packageVersion", hostProject.getProperty ("version", {}).toString());
    identity->setProperty ("schemaVersion",  Performance::currentSchemaVersion);
    return juce::var (identity);
}

SupportBundleContents InstrumentHostService::supportBundleContents() const
{
    SupportBundleContents contents;

    // The generated product's own identity, not CEditor's — a bundle from somebody's shipped
    // instrument has to say which instrument it came from.
    contents.productName    = hostProject.getProperty ("productName", {}).toString();
    contents.productVersion = hostProject.getProperty ("version", {}).toString();
    contents.buildStamp     = hostProject.getProperty ("appId", {}).toString();

    contents.osDescription = juce::SystemStats::getOperatingSystemName()
                               + " (" + juce::SystemStats::getDeviceDescription() + ")";
    contents.architecture  = PluginCatalog::hostArchitecture();

    if (auto* device = const_cast<juce::AudioDeviceManager&> (deviceManager).getCurrentAudioDevice())
        contents.audioDevices.add ("open: " + device->getName()
                                     + " @ " + juce::String (device->getCurrentSampleRate(), 0) + " Hz, "
                                     + juce::String (device->getCurrentBufferSizeSamples()) + " frames");

    if (auto* type = const_cast<juce::AudioDeviceManager&> (deviceManager).getCurrentDeviceTypeObject())
        for (const auto& name : type->getDeviceNames())
            contents.audioDevices.addIfNotAlreadyThere ("seen: " + name);

    for (const auto& input : juce::MidiInput::getAvailableDevices())
        contents.midiInputs.add (input.name);
    for (const auto& output : juce::MidiOutput::getAvailableDevices())
        contents.midiOutputs.add (output.name);

    // Surfaces by profile. The conformance verdict travels with them, because a registry entry
    // is not a claim that the controller works and a bundle implying otherwise would mislead
    // whoever reads it.
    const auto& registry = ctrl49::SurfaceProfileRegistry::instance();
    for (const auto& id : registry.profileIds())
        if (const auto* profile = registry.find (id))
            contents.hardwareSurfaces.add (profile->displayName + " (" + profile->vendor + ")");

    const auto conformance = registry.runConformance();
    for (const auto& line : conformance)
        contents.hardwareSurfaces.add ("conformance: " + line);
    if (conformance.isEmpty() && ! contents.hardwareSurfaces.isEmpty())
        contents.hardwareSurfaces.add ("conformance: every registered profile passed its checks.");

    // These are fixed, internally-owned paths rather than a directory sweep. A similarly named
    // file anywhere else in the product directory is not included.
    for (const auto& log : LiveWorkerDiagnostics::supportFiles (options.dataDirectory))
        contents.logFiles.add (log);

    // Fixed ring slots only: a file merely placed in crash-dumps with a .dmp suffix is not
    // support-bundled, and even these owned files require an explicit export opt-in.
    for (const auto& dump : plugin_worker::PluginWorkerCrashDumps::supportFiles (
             options.dataDirectory))
        contents.crashDumpFiles.add (dump);
    for (const auto& metadata : plugin_worker::PluginWorkerCrashDumps::supportMetadataFiles (
             options.dataDirectory))
        contents.crashDumpMetadataFiles.add (metadata);

    return contents;
}

juce::Array<SupportBundle::Entry>
InstrumentHostService::previewSupportBundle (const SupportBundleOptions& bundleOptions) const
{
    return SupportBundle (options.dataDirectory, supportBundleContents()).preview (bundleOptions);
}

juce::String InstrumentHostService::writeSupportBundle (const juce::File& destination,
                                                        const SupportBundleOptions& bundleOptions) const
{
    return SupportBundle (options.dataDirectory, supportBundleContents())
             .writeTo (destination, bundleOptions);
}

bool InstrumentHostService::ownsHardwareSurface() const
{
    return holdsHardwareSurface
            && juce::Time::currentTimeMillis() - lastHardwareHeartbeatConfirmed
                 < hardwareSendFenceMs;
}

/** Whether a claim stamped `stamp` is someone's, judged at `now`.

    Stale after the claim timeout: an instance that crashed must not hold the surface forever.
    A stamp AHEAD of `now` is still live, up to a whole timeout ahead: a racing claimer can read
    the clock a moment before the winner does, and a wall clock stepped back a little by NTP looks
    the same. Treating any future stamp as garbage let a second instance take a live claim
    (InstrumentHostServiceTests). Further ahead than that is a corrupt or forged file, and is
    nobody's. */
static bool hardwareClaimIsLive (juce::int64 stamp, juce::int64 now, juce::int64 timeoutMs)
{
    const auto age = now - stamp;
    return age <= timeoutMs && age >= -timeoutMs;
}

juce::String InstrumentHostService::hardwareSurfaceOwner() const
{
    if (ownsHardwareSurface())
        return "this instance";

    const auto stored = juce::JSON::parse (hardwareOwnerFile().loadFileAsString());
    const auto owner = stored.getProperty ("instanceId", {}).toString();
    if (owner.isEmpty())
        return "nobody";

    const auto stamp = (juce::int64) stored.getProperty ("heartbeat", 0);
    return hardwareClaimIsLive (stamp, juce::Time::currentTimeMillis(), hardwareClaimTimeoutMs)
               ? "another instance" : "nobody";
}

bool InstrumentHostService::claimHardwareSurface()
{
    if (ownsHardwareSurface())
        return true;

    bool acquired = false;
    juce::int64 now = 0;
    hardwareClaimDirectory().createDirectory();
    if (! withHardwareClaimLock (hardwareOwnerFile(), [&]
        {
            // The clock is read under the lock, so claims are ordered: one read before waiting
            // would be older than a heartbeat the winner wrote meanwhile.
            now = juce::Time::currentTimeMillis();
            const auto stored = juce::JSON::parse (hardwareOwnerFile().loadFileAsString());
            const auto owner = stored.getProperty ("instanceId", {}).toString();
            const auto stamp = (juce::int64) stored.getProperty ("heartbeat", 0);
            if (owner.isNotEmpty() && owner != instanceId
                 && hardwareClaimIsLive (stamp, now, hardwareClaimTimeoutMs))
                return;

            auto* claim = new juce::DynamicObject();
            claim->setProperty ("instanceId", instanceId);
            claim->setProperty ("heartbeat", now);
            acquired = writeTextAtomically (hardwareOwnerFile(),
                                             juce::JSON::toString (juce::var (claim)));
        }))
        return false;

    if (! acquired)
        return false;
    lastHardwareHeartbeat = now;
    lastHardwareHeartbeatConfirmed = now;
    holdsHardwareSurface = true;
    return true;
}

void InstrumentHostService::releaseHardwareSurface()
{
    if (! holdsHardwareSurface)
        return;

    holdsHardwareSurface = false;

    // Only clear the file if it is still OURS: an instance that took over in the meantime
    // must not have its claim deleted by the one it replaced.
    withHardwareClaimLock (hardwareOwnerFile(), [&]
    {
        const auto stored = juce::JSON::parse (hardwareOwnerFile().loadFileAsString());
        if (stored.getProperty ("instanceId", {}).toString() == instanceId)
            hardwareOwnerFile().deleteFile();
    });
}

// -- the generated product's DAW surface (Stage 7) --------------------------------------------

float InstrumentHostService::exposedMacroValue (int index) const
{
    const auto& macros = rack.getPerformance().macros;
    if (! juce::isPositiveAndBelow (index, macros.size()))
        return 0.0f;
    const auto& macro = macros.getReference (index);
    for (const auto& route : rack.getPerformance().modulationRoutes)
        if (route.targetId == macro.macroId && route.parameterId == "@macro")
            return route.baseValue;
    return macro.value;
}

bool InstrumentHostService::setExposedMacroValue (int index, float value)
{
    const auto& macros = rack.getPerformance().macros;
    if (! juce::isPositiveAndBelow (index, macros.size()))
        return false;   // the parameter exists, the macro does not: accepted, does nothing

    auto* macro = rack.findMutableMacro (macros.getReference (index).macroId);
    if (macro == nullptr)
        return false;

    const auto normalized = juce::jlimit (0.0f, 1.0f, value);
    writeTargetBaseValue (macro->macroId, "@macro", normalized);
    if (! handlingCommand)
    {
        auto* action = new juce::DynamicObject();
        action->setProperty ("cmd", "setMacroValue");
        action->setProperty ("macroId", macro->macroId);
        action->setProperty ("value", normalized);
        recordPerformanceAction (juce::var (action));
    }
    return true;
}

juce::String InstrumentHostService::exposedMacroName (int index) const
{
    const auto& macros = rack.getPerformance().macros;
    // The NAME is stable too: "Macro 3" is parameter 3 forever, and the rack's own name for
    // it rides along only as a suffix a host may or may not show.
    const auto base = "Macro " + juce::String (index + 1);
    if (! juce::isPositiveAndBelow (index, macros.size()))
        return base;

    const auto& name = macros.getReference (index).name;
    return name.isEmpty() ? base : base + " — " + name;
}

int InstrumentHostService::sceneCount() const
{
    return rack.getPerformance().scenes.size();
}

juce::String InstrumentHostService::sceneNameAt (int index) const
{
    const auto& scenes = rack.getPerformance().scenes;
    return juce::isPositiveAndBelow (index, scenes.size()) ? scenes.getReference (index).name
                                                            : juce::String();
}

int InstrumentHostService::selectedSceneIndex() const
{
    return lastSelectedScene;
}

bool InstrumentHostService::selectSceneByIndex (int index)
{
    const auto& scenes = rack.getPerformance().scenes;
    if (! juce::isPositiveAndBelow (index, scenes.size()))
    {
        lastSelectedScene = -1;
        return false;
    }

    lastSelectedScene = index;
    const auto sceneId = scenes.getReference (index).sceneId;
    const auto launched = launchScene (sceneId);
    if (launched && ! handlingCommand)
    {
        auto* action = new juce::DynamicObject();
        action->setProperty ("cmd", "launchScene");
        action->setProperty ("sceneId", sceneId);
        recordPerformanceAction (juce::var (action));
    }
    return launched;
}

float InstrumentHostService::masterLevel() const
{
    return rack.getPerformance().masterLevel;
}

void InstrumentHostService::setMasterLevel (float level)
{
    rack.setMasterLevel (level);
    if (! handlingCommand)
    {
        auto* action = new juce::DynamicObject();
        action->setProperty ("cmd", "setMasterLevel");
        action->setProperty ("level", rack.getPerformance().masterLevel);
        recordPerformanceAction (juce::var (action));
    }
}

int InstrumentHostService::reportedLatencySamples() const
{
    // The DAW compensates one number for the whole instance, and the graph is the only thing
    // that knows what that number is: it builds the render sequence, it inserts the
    // compensation delays, and it costs what it costs.
    //
    // This used to be a sum walked over the parts and the master chain, which is short
    // whenever a RETURN carries the longest path — a reverb return with a lookahead limiter
    // on it costs its samples even when every part chain is empty. The DAW was then told a
    // number smaller than the truth, which puts the whole instance early against every other
    // track in the project: not a subtle bug, and invisible from inside the app.
    if (const auto measured = rack.graphLatencySamples(); measured > 0)
        return measured;

    // Nothing prepared yet — the editor before an audio device opens, or a fresh instance
    // being asked what it will report. There is no render sequence to measure, so fall back
    // to the sum. It is right whenever no return is the longest path, and it is only ever
    // read for display: the wrapper asks again once the DAW has prepared it.
    int worst = 0;
    for (const auto& part : rack.getPerformance().parts)
        worst = juce::jmax (worst, rack.partLatencySamples (part.partId));
    return worst + rack.masterLatencySamples();
}

double InstrumentHostService::tailLengthSeconds() const
{
    return rack.tailLengthSeconds();
}

int InstrumentHostService::outputPairCount() const
{
    return rack.getPerformance().outputPairs;
}

void InstrumentHostService::setOfflineRender (bool offline)
{
    if (offline == offlineRender)
        return;

    offlineRender = offline;

    // A bounce renders faster than real time and must not push notes at hardware that is not
    // part of it; the ports come back when the render ends.
    for (const auto& part : rack.getPerformance().parts)
    {
        if (! part.hardware)
            continue;

        if (offline)
            rack.setHardwareMidiSink (part.partId, {});
        else
            openHardwareMidi (part.partId);
    }
}

juce::var InstrumentHostService::productPayload() const
{
    // Everything Stage 7 added, in one block: what the DAW sees, what this instance owns,
    // whether the platform actually supports us, and the evidence log §18.9.8 asks for.
    const auto& performance = rack.getPerformance();
    const auto& transport = rack.getEngine().getTransport();

    auto* daw = new juce::DynamicObject();
    daw->setProperty ("hostSync",        transport.isHostSyncEnabled());
    daw->setProperty ("followingHost",   transport.hasHostPosition());
    daw->setProperty ("offlineRender",   offlineRender);
    daw->setProperty ("latencySamples",  reportedLatencySamples());
    daw->setProperty ("tailSeconds",     tailLengthSeconds());
    daw->setProperty ("outputPairs",     performance.outputPairs);
    daw->setProperty ("masterLevel",     performance.masterLevel);

    juce::Array<juce::var> exposed;
    for (int i = 0; i < exposedMacroCount; ++i)
    {
        auto* row = new juce::DynamicObject();
        row->setProperty ("index", i);
        row->setProperty ("name",  exposedMacroName (i));
        row->setProperty ("value", exposedMacroValue (i));
        row->setProperty ("bound", i < performance.macros.size());
        exposed.add (juce::var (row));
    }
    daw->setProperty ("exposedMacros", exposed);

    const auto report = lastRestoreReport();
    juce::Array<juce::var> missingInstruments, missingEffects, notes;
    for (const auto& name : report.missingInstruments) missingInstruments.add (name);
    for (const auto& name : report.missingEffects)     missingEffects.add (name);
    for (const auto& note : report.notes)              notes.add (note);

    auto* restore = new juce::DynamicObject();
    restore->setProperty ("degraded",           report.degraded());
    restore->setProperty ("missingInstruments", missingInstruments);
    restore->setProperty ("missingEffects",     missingEffects);
    restore->setProperty ("notes",              notes);

    const auto platform = platformReport();
    juce::Array<juce::var> rows;
    for (const auto& row : platform.rows)
    {
        auto* r = new juce::DynamicObject();
        r->setProperty ("id",          row.id);
        r->setProperty ("description", row.description);
        r->setProperty ("required",    row.required);
        r->setProperty ("present",     row.present);
        r->setProperty ("detail",      row.detail);
        rows.add (juce::var (r));
    }

    auto* platformObj = new juce::DynamicObject();
    platformObj->setProperty ("name",      platform.platformName);
    platformObj->setProperty ("supported", platform.supported());
    platformObj->setProperty ("rows",      rows);

    juce::Array<juce::var> incidents;
    for (const auto& incident : activeHostingIncidents())
    {
        auto* i = new juce::DynamicObject();
        i->setProperty ("modulePath", incident.modulePath);
        i->setProperty ("name",       incident.name);
        i->setProperty ("count",      incident.count);
        incidents.add (juce::var (i));
    }

    auto* hardware = new juce::DynamicObject();
    hardware->setProperty ("owner",    hardwareSurfaceOwner());
    hardware->setProperty ("owned",    ownsHardwareSurface());

    auto* root = new juce::DynamicObject();
    root->setProperty ("daw",       juce::var (daw));
    root->setProperty ("restore",   juce::var (restore));
    root->setProperty ("platform",  juce::var (platformObj));
    root->setProperty ("hardware",  juce::var (hardware));
    root->setProperty ("activeHostingIncidents", incidents);
    root->setProperty ("surfaceProfiles", [] {
        juce::Array<juce::var> ids;
        for (const auto& id : ctrl49::SurfaceProfileRegistry::instance().profileIds())
            ids.add (id);
        return ids;
    }());

    // Where this program keeps its data, and what became of a rig an earlier build kept in the
    // folder every product shared.
    juce::Array<juce::var> legacyFailedNames;
    for (const auto& name : legacyFailed)
        legacyFailedNames.add (name);
    auto* data = new juce::DynamicObject();
    data->setProperty ("folder",       options.dataDirectory.getFullPathName());
    data->setProperty ("legacy",       legacyDataState());
    data->setProperty ("legacyFolder", options.legacyDataDirectory.getFullPathName());
    data->setProperty ("legacyFailed", legacyFailedNames);
    root->setProperty ("data", juce::var (data));
    return juce::var (root);
}

// -- making players (PlayerCreator.h) ----------------------------------------------------------
// A player is this program's own files with a manifest that says "player", its own identity
// and some shows. The editor makes them; a player is refused before this is reached.

void InstrumentHostService::createPlayer (const juce::var& payload)
{
    if (playerBusy)
    {
        emitError ("A player is already being made. Wait for it to finish.");
        return;
    }

    player::Request request;
    request.name = payload.getProperty ("name", {}).toString().trim();
    request.appId = juce::Uuid().toDashedString().toUpperCase();
    request.standalone = (bool) payload.getProperty ("standalone", true);
    request.vst3 = (bool) payload.getProperty ("vst3", true);
    request.portable = (bool) payload.getProperty ("portable", false);
    if (const auto* shows = payload.getProperty ("shows", {}).getArray())
        for (const auto& row : *shows)
        {
            const auto file = showFile (row.getProperty ("file", {}).toString(),
                                        (bool) row.getProperty ("builtIn", false));
            if (file != juce::File())
                request.shows.add (file);
        }

    // Everything that would stop it is said before a folder is asked for.
    if (const auto problems = player::problemsWith (options.playerTemplate, request, false); ! problems.isEmpty())
    {
        emitError (problems.joinIntoString (" "));
        return;
    }

    if (const auto destination = payload.getProperty ("destination", {}).toString(); destination.isNotEmpty())
    {
        request.destination = juce::File (destination);
        startPlayerCreation (std::move (request));
        return;
    }
    if (options.pickFolder == nullptr)
    {
        emitError ("Choosing a folder is not available in this build.");
        return;
    }
    options.pickFolder ("Choose where to put the player",
                        [this, aliveToken = alive, request] (const juce::String& folder) mutable
                        {
                            if (! aliveToken->load() || folder.isEmpty())
                                return;
                            request.destination = juce::File (folder);
                            startPlayerCreation (std::move (request));
                        });
}

void InstrumentHostService::startPlayerCreation (player::Request request)
{
    // Again here, for the same reason as startProductBuild: two choosers, one copy at a time.
    if (playerBusy)
    {
        emitError ("A player is already being made. Wait for it to finish.");
        return;
    }
    const auto plan = player::plan (options.playerTemplate, request);
    if (! plan.problems.isEmpty())
    {
        emitError (plan.problems.joinIntoString (" "));
        return;
    }
    if (playerThread.joinable())
        playerThread.join();

    playerBusy = true;
    lastPlayer = {};
    emitState();
    playerThread = std::thread ([this, plan, name = request.name]
    {
        const auto result = player::execute (plan);
        const std::scoped_lock lock (playerResultLock);
        playerResult = { true, result.wasOk(), name, plan.folder.getFullPathName(),
                         result.getErrorMessage(), plan.notes };
    });
}

void InstrumentHostService::tickPlayerCreation()
{
    PlayerResult finished;
    {
        const std::scoped_lock lock (playerResultLock);
        if (! playerResult.done)
            return;
        finished = playerResult;
        playerResult = {};
    }
    if (playerThread.joinable())
        playerThread.join();

    playerBusy = false;
    lastPlayer = finished;
    if (! finished.ok)
        emitError ("The player could not be made: " + finished.message);
    else if (options.emit != nullptr)
    {
        auto* made = new juce::DynamicObject();
        made->setProperty ("name", finished.name);
        made->setProperty ("folder", finished.folder);
        options.emit ("instrumentHostPlayerCreated", juce::var (made));
    }
    emitState();
}

juce::var InstrumentHostService::playersPayload() const
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("standalone", playerHasStandalone);
    root->setProperty ("vst3", playerHasVst3);
    root->setProperty ("canPick", options.pickFolder != nullptr);
    root->setProperty ("busy", playerBusy);
    if (lastPlayer.done)
    {
        juce::Array<juce::var> notes;
        for (const auto& note : lastPlayer.notes)
            notes.add (note);
        auto* last = new juce::DynamicObject();
        last->setProperty ("ok", lastPlayer.ok);
        last->setProperty ("name", lastPlayer.name);
        last->setProperty ("folder", lastPlayer.folder);
        last->setProperty ("message", lastPlayer.message);
        last->setProperty ("notes", notes);
        root->setProperty ("last", juce::var (last));
    }
    return juce::var (root);
}

// -- building products (ProductBuilder.h) ------------------------------------------------------
// The creator's Build product. The programs are the ones a player is made of; a product gets the
// editor's manifest, the Host Project's identity and the show this editor is running, and an
// installer when Inno Setup is there to make one. Elsewhere than the creator it is refused.

juce::File InstrumentHostService::innoCompiler() const
{
    return options.innoCompiler != juce::File() ? options.innoCompiler : product::findInnoCompiler();
}

licensing::LicenceStore& InstrumentHostService::ensureCreatorLicence()
{
    // Its own folder: the data folder's licence.celicence is the Hostage tab's product licence.
    if (creatorLicence == nullptr)
        creatorLicence = std::make_unique<licensing::LicenceStore> (options.dataDirectory.getChildFile ("creator"),
                                                                    options.creatorPublicKey,
                                                                    product::creatorProductId);
    return *creatorLicence;
}

void InstrumentHostService::emitBuildLine (const juce::String& line, bool done, bool ok)
{
    if (options.emit == nullptr || (line.isEmpty() && ! done))
        return;
    auto* progress = new juce::DynamicObject();
    progress->setProperty ("line", line);
    progress->setProperty ("done", done);
    if (done)
        progress->setProperty ("ok", ok);
    options.emit ("instrumentHostBuildProgress", juce::var (progress));
}

void InstrumentHostService::buildHostProduct (const juce::var& payload)
{
    ensureHostProject();
    if (! options.creator)
    {
        emitError ("Products are built in CEditor, the HoSTage creator. This HoSTage makes players "
                   "instead: Shows, Make a player.");
        return;
    }
    if (productBusy)
    {
        emitError ("A product is already being built. Wait for it to finish.");
        return;
    }
    if (creatorLicenceRequired() && ! ensureCreatorLicence().status().verified())
    {
        emitError ("Building a product needs a Creator licence. Install it in the Project utility.");
        return;
    }

    // Everything that would stop it is said before a folder is asked for.
    product::Request request;
    request.project = product::Project::fromVar (hostProject);
    if (const auto problems = product::problemsWith (options.playerTemplate, request, false); ! problems.isEmpty())
    {
        emitError (problems.joinIntoString (" "));
        return;
    }

    // The product ships the show this editor is running, sounds and all — not just the rack,
    // whose songs would arrive pointing at a library the product does not have. Stage notes
    // stay out unless the Host Project asks for them, as they always have.
    request.show = options.dataDirectory.getChildFile ("product-show" + show::extension());
    if (! writeShow (request.show, request.project.name, (bool) hostProject.getProperty ("includeStageNotes", false)))
    {
        emitError ("Could not write the show to build into the product, at "
                   + request.show.getFullPathName() + ".");
        return;
    }

    if (const auto destination = payload.getProperty ("outputDirectory", {}).toString(); destination.isNotEmpty())
    {
        if (! juce::File::isAbsolutePath (destination))
        {
            emitError ("Choose a folder to build the product in.");
            return;
        }
        request.destination = juce::File (destination);
        startProductBuild (std::move (request));
        return;
    }
    if (options.pickFolder == nullptr)
    {
        emitError ("Choosing a folder is not available in this build.");
        return;
    }
    options.pickFolder ("Choose where to build the product",
                        [this, aliveToken = alive, request] (const juce::String& folder) mutable
                        {
                            if (! aliveToken->load() || folder.isEmpty())
                                return;
                            request.destination = juce::File (folder);
                            startProductBuild (std::move (request));
                        });
}

void InstrumentHostService::startProductBuild (product::Request request)
{
    // Checked again here: two presses can each open a folder chooser before either build starts,
    // and joining a running build's thread below would freeze the window until Inno Setup ends.
    if (productBusy)
    {
        emitError ("A product is already being built. Wait for it to finish.");
        return;
    }
    const auto plan = product::plan (options.playerTemplate, request);
    if (! plan.problems.isEmpty())
    {
        emitError (plan.problems.joinIntoString (" "));
        return;
    }
    if (productThread.joinable())
        productThread.join();

    const auto script = options.installerScript;
    const auto compiler = innoCompiler();
    const auto args = product::isccArgs (options.playerTemplate, request, plan.folder, script);
    const auto setup = plan.folder.getChildFile (product::setupFileName (request.project));
    const auto& project = request.project;

    productBusy = true;
    productStop = false;
    lastProduct = {};
    emitBuildLine ("Building \"" + project.name + "\" " + project.version + " in " + plan.folder.getFullPathName(), false, false);
    emitState();

    productThread = std::thread ([this, plan, script, compiler, args, setup, name = project.name]
    {
        const auto say = [this] (const juce::String& line)
        {
            const std::scoped_lock lock (productLock);
            productLines.add (line);
        };
        const auto finish = [this, &plan, &name] (bool ok, const juce::String& installer, const juce::String& message)
        {
            const std::scoped_lock lock (productLock);
            productResult = { true, ok, name, plan.folder.getFullPathName(), installer, message };
        };

        say ("Copying the HoSTage programs, the show and the manifest.");
        if (const auto copied = player::execute (plan); copied.failed())
            return finish (false, {}, "The product could not be built: " + copied.getErrorMessage());
        say ("Made " + plan.folder.getFullPathName());

        // The folder is the product. The installer is the one part that needs more than CEditor,
        // so its absence is said, not failed: the folder runs, and a build later can add it.
        if (! script.existsAsFile())
            return finish (true, {}, "Built as a folder, without an installer: this CEditor does not have the "
                                     "installer's script (tools/installer/HostProductTemplate.iss).");
        if (! compiler.existsAsFile())
            return finish (true, {}, "Built as a folder, without an installer: Inno Setup 6 was not found. "
                                     "Install it (free, from jrsoftware.org) and build again for one.");

        say ("$ " + compiler.getFileName() + " " + args.joinIntoString (" "));
        auto command = args;
        command.insert (0, compiler.getFullPathName());
        juce::ChildProcess iscc;
        if (! iscc.start (command, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
            return finish (false, {}, "Inno Setup could not be started. The product's folder is made, at "
                                      + plan.folder.getFullPathName() + "; the installer is not.");

        juce::String pending;
        char buffer[4096];
        for (;;)
        {
            if (productStop)
            {
                iscc.kill();
                return finish (false, {}, "Stopped before the installer was made.");
            }
            const int n = iscc.readProcessOutput (buffer, (int) sizeof (buffer));
            if (n <= 0)
                break;
            pending += juce::String::fromUTF8 (buffer, n);
            for (int nl; (nl = pending.indexOfChar ('\n')) >= 0; pending = pending.substring (nl + 1))
                if (const auto line = pending.substring (0, nl).trimEnd(); line.isNotEmpty())
                    say (line);
        }
        if (pending.trim().isNotEmpty())
            say (pending.trimEnd());
        iscc.waitForProcessToFinish (60000);

        const auto code = (int) iscc.getExitCode();
        if (code != 0 || ! setup.existsAsFile())
            return finish (false, {}, "The installer could not be made (Inno Setup's exit code "
                                      + juce::String (code) + "). The product's folder is made, at "
                                      + plan.folder.getFullPathName() + ".");
        finish (true, setup.getFullPathName(), "Built the installer: " + setup.getFullPathName());
    });
}

void InstrumentHostService::tickProductBuild()
{
    juce::StringArray lines;
    ProductResult finished;
    {
        const std::scoped_lock lock (productLock);
        lines.swapWith (productLines);
        if (productResult.done)
        {
            finished = productResult;
            productResult = {};
        }
    }
    for (const auto& line : lines)
        emitBuildLine (line, false, false);
    if (! finished.done)
        return;

    if (productThread.joinable())
        productThread.join();
    productBusy = false;
    lastProduct = finished;
    creatorHasInstaller = options.installerScript.existsAsFile() && innoCompiler().existsAsFile();
    emitBuildLine (finished.message, true, finished.ok);
    if (! finished.ok)
        emitError (finished.message);
    else if (options.emit != nullptr)
    {
        auto* built = new juce::DynamicObject();
        built->setProperty ("name", finished.name);
        built->setProperty ("folder", finished.folder);
        built->setProperty ("installer", finished.installer);
        options.emit ("instrumentHostProductBuilt", juce::var (built));
    }
    emitState();
}

juce::var InstrumentHostService::creatorPayload()
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("available", options.creator);
    if (! options.creator)
        return juce::var (root);

    root->setProperty ("standalone", playerHasStandalone);
    root->setProperty ("vst3", playerHasVst3);
    root->setProperty ("helpers", creatorHasHelpers);
    root->setProperty ("installer", creatorHasInstaller);
    root->setProperty ("canPick", options.pickFolder != nullptr);
    root->setProperty ("busy", productBusy);

    auto* licence = new juce::DynamicObject();
    licence->setProperty ("required", creatorLicenceRequired());
    if (creatorLicenceRequired())
    {
        auto& store = ensureCreatorLicence();
        const auto status = store.status();
        licence->setProperty ("licensed", status.verified());
        licence->setProperty ("licensee", status.verified() ? status.document.licensee : juce::String());
        // The store's own sentence for no licence is the product's ("one plug-in can be
        // loaded"), which says nothing about building.
        licence->setProperty ("detail", store.licenceFile().existsAsFile() ? status.detail
                                                                           : juce::String ("No Creator licence is installed."));
    }
    root->setProperty ("licence", juce::var (licence));

    if (lastProduct.done)
    {
        auto* last = new juce::DynamicObject();
        last->setProperty ("ok", lastProduct.ok);
        last->setProperty ("name", lastProduct.name);
        last->setProperty ("folder", lastProduct.folder);
        last->setProperty ("installer", lastProduct.installer);
        last->setProperty ("message", lastProduct.message);
        root->setProperty ("last", juce::var (last));
    }
    return juce::var (root);
}

// -- a rig an earlier build kept elsewhere ------------------------------------------------------
// Until each product knew which one it was, every built product kept its data in one shared
// folder (HostageManifest.h). Nothing there says which product a rig belonged to, so a product
// starting in a folder of its own cannot know whether the shared rig is its own (an upgrade) or
// another product's (a first install beside it). It asks instead, once.

namespace
{
    /** What a running program keeps for itself — markers, logs, crash evidence, the keyboard
        claim, staged workers — as opposed to what a person set up. Everything else comes over,
        so data added to the folder later is brought over without anybody remembering to list
        it here. */
    bool isRuntimeState (const juce::File& item)
    {
        static const juce::StringArray runtime {
            "products", "hardware-owner.json", "legacy-data.json", "product.json",
            "logs", "crash-dumps", "crash-state", "worker-staging", "audition-jobs",
            "active-hosting-log.json", "safe-mode.json",
        };
        return runtime.contains (item.getFileName(), true) || item.hasFileExtension ("marker;tmp");
    }
}

bool InstrumentHostService::legacyDataWorthOffering() const
{
    const auto& from = options.legacyDataDirectory;
    if (from == juce::File() || from == options.dataDirectory || ! from.isDirectory())
        return false;
    for (const auto* name : { "session-performance.json", "plugin-catalog.json", "library.db",
                              "library.json", "licence.celicence" })
        if (from.getChildFile (name).existsAsFile())
            return true;
    return false;
}

void InstrumentHostService::adoptLegacyDataIfAsked()
{
    const auto stored = juce::JSON::parse (legacyDecisionFile().loadFileAsString());
    legacyDecision = stored.getProperty ("decision", {}).toString();
    if (const auto* failed = stored.getProperty ("failed", {}).getArray())
        for (const auto& name : *failed)
            legacyFailed.add (name.toString());

    if (legacyDecision != "adopt")
        return;

    const auto& from = options.legacyDataDirectory;
    juce::StringArray failed;
    if (from == juce::File() || ! from.isDirectory())
        failed.add (from.getFullPathName());
    else
    {
        options.dataDirectory.createDirectory();
        for (const auto& item : from.findChildFiles (juce::File::findFilesAndDirectories, false))
        {
            if (isRuntimeState (item))
                continue;
            const auto to = options.dataDirectory.getChildFile (item.getFileName());
            const auto copied = item.isDirectory() ? (to.deleteRecursively() && item.copyDirectoryTo (to))
                                                   : item.copyFileTo (to);
            if (! copied)
                failed.add (item.getFileName());
        }
    }
    writeLegacyDecision ("adopted", failed);
}

void InstrumentHostService::writeLegacyDecision (const juce::String& decision,
                                                 const juce::StringArray& failed)
{
    juce::Array<juce::var> failedNames;
    for (const auto& name : failed)
        failedNames.add (name);
    auto* record = new juce::DynamicObject();
    record->setProperty ("decision", decision);
    record->setProperty ("from", options.legacyDataDirectory.getFullPathName());
    record->setProperty ("failed", failedNames);

    options.dataDirectory.createDirectory();
    if (writeTextAtomically (legacyDecisionFile(), juce::JSON::toString (juce::var (record))))
    {
        legacyDecision = decision;
        legacyFailed = failed;
    }
    else
        emitError ("Could not record the choice in " + legacyDecisionFile().getFullPathName() + ".");
}

juce::String InstrumentHostService::legacyDataState() const
{
    if (legacyDecision == "adopted" || legacyDecision == "declined")
        return legacyDecision;
    if (legacyDecision == "adopt")
        return "pending";
    return legacyOffered ? "offered" : "none";
}

// -- shows (HostShow.h) -------------------------------------------------------------------------
// A show is the rig plus everything the rig points at, in one file a player can open. The rig
// itself stays where it always was — the session, saved after every change — so opening a show
// is a restore like any other, and the show's file is written only when somebody saves it or,
// if they chose so, as the rig changes.

juce::File InstrumentHostService::showFile (const juce::String& fileName, bool builtIn) const
{
    const auto folder = builtIn ? options.builtInShowsDirectory : userShowsDirectory();
    return folder == juce::File() || ! show::isShowFileName (fileName) ? juce::File()
                                                                       : folder.getChildFile (fileName);
}

juce::var InstrumentHostService::buildShow (const juce::String& name, bool includeStageNotes)
{
    ensureLibrary();
    auto performance = rack.captureState();
    if (! includeStageNotes)
        show::stripStageNotes (performance);

    // The records the rack points at, and the records those point at: a song's own rack names
    // sounds of its own. Each once, however many songs share it.
    juce::StringArray wanted;
    show::collectRecordIds (performance, wanted);
    std::map<juce::String, show::PluginNeed> plugins;
    show::collectPlugins (performance, plugins);

    Library carried;
    for (int i = 0; i < wanted.size(); ++i)
    {
        const auto* record = library.find (wanted[i]);
        if (record == nullptr)
            continue;   // missing here already; the other side is told the same way

        auto copy = *record;
        copy.versions.clear();   // the current sound travels; its history stays at home
        if (copy.rackManifestJson.isNotEmpty())
        {
            Performance nested;
            if (Performance::fromVar (juce::JSON::parse (copy.rackManifestJson), nested))
            {
                if (! includeStageNotes)
                {
                    show::stripStageNotes (nested);
                    copy.rackManifestJson = juce::JSON::toString (nested.toVar(), true);
                }
                show::collectRecordIds (nested, wanted);   // appended: this loop reaches them
                show::collectPlugins (nested, plugins);
            }
        }
        carried.adoptRecord (std::move (copy));
    }

    juce::Array<juce::var> needs;
    for (const auto& [ceId, need] : plugins)
    {
        auto* row = new juce::DynamicObject();
        row->setProperty ("ceId", need.ceId);
        row->setProperty ("name", need.name);
        row->setProperty ("vendor", need.vendor);
        needs.add (juce::var (row));
    }
    auto* required = new juce::DynamicObject();
    required->setProperty ("plugins", needs);

    // The controller the pages are drawn for. Written either way, so that opening a show made
    // for the built-in CTRL49 drawing clears a description another show left behind.
    loadUserSurface();
    juce::var controller (false);
    if (userSurfaceName.isNotEmpty())
    {
        auto* described = new juce::DynamicObject();
        described->setProperty ("name", userSurfaceName);
        described->setProperty ("encoders", userSurfaceCapabilities.encoders);
        described->setProperty ("faders", userSurfaceCapabilities.faders);
        described->setProperty ("pads", userSurfaceCapabilities.pads);
        controller = juce::var (described);
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("format", show::formatName);
    root->setProperty ("version", show::formatVersion);
    root->setProperty ("name", name);
    root->setProperty ("savedAtMs", juce::Time::currentTimeMillis());
    root->setProperty ("rack", performance.toVar());
    root->setProperty ("library", carried.toVar());
    root->setProperty ("controller", controller);
    root->setProperty ("stagePages", surfacePagesVar());
    root->setProperty ("requires", juce::var (required));
    return juce::var (root);
}

bool InstrumentHostService::writeShow (const juce::File& file, const juce::String& name,
                                       bool includeStageNotes)
{
    file.getParentDirectory().createDirectory();
    return writeTextAtomically (file, juce::JSON::toString (buildShow (name, includeStageNotes), true));
}

bool InstrumentHostService::saveCurrentShowAs (const juce::String& name, const juce::String& fileName)
{
    // Always into this program's own folder: a built-in show is part of the program and is
    // never written, so saving one keeps a copy here that takes its place in the list.
    const auto file = userShowsDirectory().getChildFile (fileName);
    if (! writeShow (file, name, true))
    {
        emitError ("Could not save the show to " + file.getFullPathName() + ".");
        return false;
    }
    currentShowName = name;
    currentShowFileName = fileName;
    currentShowBuiltIn = false;
    showChanged = false;
    showSaveDueMs = 0;
    saveShowState();
    refreshShowList();
    if (options.emit != nullptr)
    {
        auto* saved = new juce::DynamicObject();
        saved->setProperty ("name", name);
        saved->setProperty ("path", file.getFullPathName());
        options.emit ("instrumentHostShowSaved", juce::var (saved));
    }
    return true;
}

bool InstrumentHostService::openShow (const juce::File& file, const juce::String& fileName, bool builtIn)
{
    const auto parsed = juce::JSON::parse (file.loadFileAsString());
    if (parsed.getProperty ("format", {}).toString() != show::formatName)
    {
        emitError ("\"" + file.getFileName() + "\" is not a HoSTage show.");
        return false;
    }
    if ((int) parsed.getProperty ("version", 0) > show::formatVersion)
    {
        emitError ("\"" + file.getFileName() + "\" was saved by a newer HoSTage. Update this one to open it.");
        return false;
    }
    Performance incoming;
    if (! Performance::fromVar (parsed.getProperty ("rack", {}), incoming))
    {
        emitError ("The rig in \"" + file.getFileName() + "\" could not be read.");
        return false;
    }

    // The sounds first, so that what the rig points at is there when it loads. A record this
    // library already holds is the same record. A vendor preset it knows under an id of its own
    // (scanned on this computer from the same file) is pointed at rather than copied, so the
    // show's morphs and pages find the preset this computer can actually load.
    ensureLibrary();
    const auto carried = Library::fromVar (parsed.getProperty ("library", {}));
    std::map<juce::String, juce::String> sameHere;
    for (const auto& record : carried.allRecords())
    {
        if (! record.factory || record.fingerprint.isEmpty() || library.find (record.recordId) != nullptr)
            continue;
        for (const auto& local : library.allRecords())
            if (local.factory && local.sourceType == record.sourceType && local.fingerprint == record.fingerprint)
            {
                sameHere[record.recordId] = local.recordId;
                break;
            }
    }
    bool libraryChanged = false;
    for (const auto& record : carried.allRecords())
    {
        if (sameHere.count (record.recordId) > 0 || library.find (record.recordId) != nullptr)
            continue;
        auto copy = record;
        if (! sameHere.empty() && copy.rackManifestJson.isNotEmpty())
        {
            Performance nested;
            if (Performance::fromVar (juce::JSON::parse (copy.rackManifestJson), nested))
            {
                show::remapRecordIds (nested, sameHere);
                copy.rackManifestJson = juce::JSON::toString (nested.toVar(), true);
            }
        }
        libraryChanged = library.adoptRecord (std::move (copy)) || libraryChanged;
    }
    if (libraryChanged)
        if (const auto report = libraryStore.write (library); ! report.ok())
            emitError ("The show's sounds could not be added to the sound library at \""
                       + libraryFile().getFullPathName() + "\". Songs that load their own rack, "
                       "and morphs, may not work until it opens again.");
    show::remapRecordIds (incoming, sameHere);

    // The controller the pages are drawn for, and which CTRL49 stage pages are on.
    loadUserSurface();
    if (const auto controller = parsed.getProperty ("controller", juce::var (juce::String ("absent")));
        controller.isObject())
    {
        userSurfaceName = controller.getProperty ("name", {}).toString();
        userSurfaceCapabilities.encoders = juce::jlimit (0, 64, (int) controller.getProperty ("encoders", 0));
        userSurfaceCapabilities.faders   = juce::jlimit (0, 64, (int) controller.getProperty ("faders", 0));
        userSurfaceCapabilities.pads     = juce::jlimit (0, 64, (int) controller.getProperty ("pads", 0));
        saveUserSurface();
    }
    else if (controller.isBool())
    {
        userSurfaceName = {};
        userSurfaceCapabilities = {};
        saveUserSurface();
    }
    if (const auto pages = parsed.getProperty ("stagePages", {}); pages.isObject())
    {
        applySurfacePagesVar (pages);
        saveSurfacePages();
    }

    {
        const juce::ScopedValueSetter<bool> opening (openingShow, true);
        const SessionRecovery::ScopedOperation operation (recovery.get(), "openShow", file.getFileName());
        applyPerformance (std::move (incoming));
        savePerformance();
    }
    editHistory.clear();   // a different show: nothing before it can be undone into it

    // What this computer lacks. The plug-ins never travel, so the show names them, and the
    // player says so at once rather than one song at a time on stage.
    showMissing.clear();
    if (const auto* needs = parsed.getProperty ("requires", {}).getProperty ("plugins", {}).getArray())
    {
        const std::scoped_lock lock (catalogLock);
        for (const auto& need : *needs)
            if (findClass (need.getProperty ("ceId", {}).toString()) == nullptr)
            {
                const auto vendor = need.getProperty ("vendor", {}).toString();
                showMissing.add (need.getProperty ("name", {}).toString()
                                 + (vendor.isNotEmpty() ? " (" + vendor + ")" : juce::String()));
            }
    }

    currentShowName = parsed.getProperty ("name", {}).toString().trim();
    if (currentShowName.isEmpty())
        currentShowName = file.getFileNameWithoutExtension();
    currentShowFileName = fileName;
    currentShowBuiltIn = builtIn;
    showChanged = false;
    showSaveDueMs = 0;
    saveShowState();
    refreshShowList();
    return true;
}

bool InstrumentHostService::openFirstBuiltInShow()
{
    refreshShowList();
    const ShowEntry* first = nullptr;
    for (const auto& entry : showList)
        if (entry.builtIn && (first == nullptr || entry.fileName == options.firstShowFileName))
            first = &entry;
    if (first == nullptr)
        return false;
    const auto entry = *first;
    return openShow (showFile (entry.fileName, true), entry.fileName, true);
}

void InstrumentHostService::importShow (const juce::File& source)
{
    importShowDocument (source.loadFileAsString(), source.getFileName());
}

void InstrumentHostService::importShowDocument (const juce::String& document, const juce::String& sourceName)
{
    const auto parsed = juce::JSON::parse (document);
    if (parsed.getProperty ("format", {}).toString() != show::formatName)
    {
        emitError ("\"" + sourceName + "\" is not a HoSTage show.");
        emitState();
        return;
    }

    // Kept in this program's own folder, so it is in the list next time without the stick or
    // the download it came from. A show of the same name already here is not overwritten.
    auto name = parsed.getProperty ("name", {}).toString().trim();
    if (name.isEmpty())
        name = sourceName.upToLastOccurrenceOf (".", false, false);
    auto fileName = show::fileNameFor (name);
    if (fileName.isEmpty())
        fileName = "Show" + show::extension();
    const auto stem = fileName.dropLastCharacters (show::extension().length());
    for (int n = 2; userShowsDirectory().getChildFile (fileName).exists(); ++n)
        fileName = stem + " " + juce::String (n) + show::extension();

    const auto copy = userShowsDirectory().getChildFile (fileName);
    if (! userShowsDirectory().createDirectory().wasOk() || ! writeTextAtomically (copy, document))
    {
        emitError ("Could not copy the show into " + userShowsDirectory().getFullPathName() + ".");
        emitState();
        return;
    }
    openShow (copy, fileName, false);
    emitState();
}

void InstrumentHostService::refreshShowList()
{
    showList.clear();
    juce::StringArray here;
    const auto scan = [this, &here] (const juce::File& folder, bool builtIn)
    {
        if (folder == juce::File() || ! folder.isDirectory())
            return;
        for (const auto& file : folder.findChildFiles (juce::File::findFiles, false, "*" + show::extension()))
        {
            // A show saved here under a built-in show's name is this program's copy of it.
            if (builtIn && here.contains (file.getFileName()))
                continue;
            here.add (file.getFileName());
            showList.add ({ file.getFileNameWithoutExtension(), file.getFileName(), builtIn,
                            file.getLastModificationTime().toMilliseconds() });
        }
    };
    scan (userShowsDirectory(), false);
    scan (options.builtInShowsDirectory, true);
    std::sort (showList.begin(), showList.end(), [] (const ShowEntry& a, const ShowEntry& b)
               { return a.name.compareIgnoreCase (b.name) < 0; });
}

void InstrumentHostService::loadShowState()
{
    if (options.dataDirectory != juce::File())
    {
        const auto stored = juce::JSON::parse (showStateFile().loadFileAsString());
        const auto current = stored.getProperty ("current", {});
        currentShowFileName = current.getProperty ("file", {}).toString();
        if (! show::isShowFileName (currentShowFileName))
            currentShowFileName = {};
        currentShowName = currentShowFileName.isEmpty() ? juce::String()
                                                        : current.getProperty ("name", {}).toString();
        currentShowBuiltIn = (bool) current.getProperty ("builtIn", false);
        showChanged = currentShowFileName.isNotEmpty() && (bool) stored.getProperty ("changed", false);
        showChangesSaved = stored.getProperty ("changes", {}).toString() == "save";
    }
    refreshShowList();
}

void InstrumentHostService::saveShowState() const
{
    if (options.dataDirectory == juce::File())
        return;
    auto* root = new juce::DynamicObject();
    if (currentShowFileName.isNotEmpty())
    {
        auto* current = new juce::DynamicObject();
        current->setProperty ("name", currentShowName);
        current->setProperty ("file", currentShowFileName);
        current->setProperty ("builtIn", currentShowBuiltIn);
        root->setProperty ("current", juce::var (current));
    }
    root->setProperty ("changed", showChanged);
    root->setProperty ("changes", showChangesSaved ? "save" : "keep");
    options.dataDirectory.createDirectory();
    writeTextAtomically (showStateFile(), juce::JSON::toString (juce::var (root)));
}

void InstrumentHostService::noteShowChanged()
{
    if (! showTracking || openingShow || currentShowFileName.isEmpty())
        return;
    if (! showChanged)
    {
        showChanged = true;
        saveShowState();
    }
    // Into the show as well, once the changes settle: a show can be megabytes of plug-in
    // state, and a knob being turned is a hundred saves.
    if (showChangesSaved)
        showSaveDueMs = juce::Time::currentTimeMillis() + 1500;
}

void InstrumentHostService::tickShowSave()
{
    if (showSaveDueMs == 0 || juce::Time::currentTimeMillis() < showSaveDueMs)
        return;
    showSaveDueMs = 0;
    if (showChangesSaved && showChanged && currentShowFileName.isNotEmpty()
        && saveCurrentShowAs (currentShowName, currentShowFileName))
        emitState();
}

juce::var InstrumentHostService::showsPayload() const
{
    juce::Array<juce::var> list;
    for (const auto& entry : showList)
    {
        auto* row = new juce::DynamicObject();
        row->setProperty ("name", entry.name);
        row->setProperty ("file", entry.fileName);
        row->setProperty ("builtIn", entry.builtIn);
        row->setProperty ("savedAtMs", entry.savedAtMs);
        list.add (juce::var (row));
    }
    juce::Array<juce::var> missing;
    for (const auto& name : showMissing)
        missing.add (name);

    auto* root = new juce::DynamicObject();
    if (currentShowFileName.isNotEmpty())
    {
        auto* current = new juce::DynamicObject();
        current->setProperty ("name", currentShowName);
        current->setProperty ("file", currentShowFileName);
        current->setProperty ("builtIn", currentShowBuiltIn);
        root->setProperty ("current", juce::var (current));
    }
    root->setProperty ("changed", showChanged);
    root->setProperty ("changes", showChangesSaved ? "save" : "keep");
    root->setProperty ("list", list);
    root->setProperty ("missing", missing);
    root->setProperty ("canPick", options.pickShowFile != nullptr);
    return juce::var (root);
}

void InstrumentHostService::handleShowCommand (const juce::String& cmd, const juce::var& payload)
{
    if (options.dataDirectory == juce::File())
    {
        emitError ("Shows need a data folder, and this program has none.");
        return;
    }

    if (cmd == "refreshShows")
    {
        refreshShowList();
        emitState();
        return;
    }

    if (cmd == "setShowChanges")
    {
        showChangesSaved = payload.getProperty ("mode", {}).toString() == "save";
        saveShowState();
        if (showChangesSaved && showChanged)
            showSaveDueMs = juce::Time::currentTimeMillis();   // what was kept apart goes in now
        emitState();
        return;
    }

    if (cmd == "saveShow")
    {
        // A name saves a new show, or over this program's show of that name; none saves the
        // current show into the file it came from, so a built-in show's copy takes its place.
        auto name = payload.getProperty ("name", {}).toString().trim();
        auto fileName = name.isEmpty() ? currentShowFileName : show::fileNameFor (name);
        if (name.isEmpty())
            name = currentShowName;
        if (fileName.isEmpty() || name.isEmpty())
        {
            emitError ("Give the show a name to save it.");
            return;
        }
        saveCurrentShowAs (name, fileName);
        emitState();
        return;
    }

    if (cmd == "openShow" || cmd == "deleteShow")
    {
        const auto fileName = payload.getProperty ("file", {}).toString();
        const bool builtIn = (bool) payload.getProperty ("builtIn", false);
        const auto file = showFile (fileName, builtIn);
        if (file == juce::File() || ! file.existsAsFile())
        {
            emitError ("There is no show \"" + fileName + "\" here.");
            refreshShowList();
            emitState();
            return;
        }
        if (cmd == "deleteShow")
        {
            // A built-in show is part of the program, and the program is not edited from inside.
            if (builtIn)
            {
                emitError ("A show that came with this program cannot be deleted.");
                return;
            }
            if (! file.deleteFile())
                emitError ("Could not delete " + file.getFullPathName() + ".");
            else if (fileName == currentShowFileName && ! currentShowBuiltIn)
            {
                // The rig stays as it is; it just belongs to no show any more.
                currentShowName = {};
                currentShowFileName = {};
                showChanged = false;
                showSaveDueMs = 0;
                saveShowState();
            }
            refreshShowList();
            emitState();
            return;
        }
        openShow (file, fileName, builtIn);
        emitState();
        return;
    }

    if (cmd == "revertShow")
    {
        const auto file = showFile (currentShowFileName, currentShowBuiltIn);
        if (file == juce::File() || ! file.existsAsFile())
        {
            emitError ("There is no show open to go back to.");
            return;
        }
        openShow (file, currentShowFileName, currentShowBuiltIn);
        emitState();
        return;
    }

    if (cmd == "importShow" || cmd == "exportShow")
    {
        const bool exporting = cmd == "exportShow";
        if (! exporting && payload.hasProperty ("document"))
        {
            importShowDocument (payload["document"].toString(), payload["sourceName"].toString());
            return;
        }
        auto name = currentShowName;
        if (name.isEmpty())
            name = rack.getPerformance().name.trim();
        const auto act = [this, exporting, name] (const juce::String& path)
        {
            if (path.isEmpty())
                return;   // cancelled
            juce::File chosen (path);
            if (! exporting)
            {
                importShow (chosen);
                return;
            }
            if (! chosen.hasFileExtension (show::extension()))
                chosen = chosen.withFileExtension (show::extension());
            if (writeShow (chosen, name.isNotEmpty() ? name : chosen.getFileNameWithoutExtension(), true))
            {
                if (options.emit != nullptr)
                {
                    auto* saved = new juce::DynamicObject();
                    saved->setProperty ("name", name);
                    saved->setProperty ("path", chosen.getFullPathName());
                    options.emit ("instrumentHostShowSaved", juce::var (saved));
                }
            }
            else
                emitError ("Could not write the show to " + chosen.getFullPathName() + ".");
        };

        if (const auto path = payload.getProperty ("path", {}).toString(); path.isNotEmpty())
        {
            act (path);
            return;
        }
        if (options.pickShowFile == nullptr)
        {
            emitError ("Choosing a file is not available in this build.");
            return;
        }
        options.pickShowFile (exporting, show::fileNameFor (name),
                              [aliveToken = alive, act] (const juce::String& path)
                              {
                                  if (aliveToken->load())
                                      act (path);
                              });
        return;
    }
}

juce::var InstrumentHostService::reliabilityPayload() const
{
    juce::Array<juce::var> suspects;
    for (const auto& suspect : safeModeSuspects())
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("modulePath", suspect.modulePath);
        obj->setProperty ("name",       suspect.name);
        obj->setProperty ("reason",     suspect.reason);
        obj->setProperty ("incidents",  suspect.incidents);
        suspects.add (juce::var (obj));
    }

    auto* safe = new juce::DynamicObject();
    safe->setProperty ("level",    SafeMode::levelName (safeModeLevel()));
    safe->setProperty ("suspects", suspects);

    // What this run actually refused, as opposed to what it would refuse. Clearing a suspect
    // does not empty this list: the module is not loaded until a restore retries it, and a UI
    // that cleared the row on the click would be claiming a repair that has not happened.
    juce::Array<juce::var> refused;
    for (const auto& [modulePath, reason] : safeModeRefusals)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("modulePath", modulePath);
        obj->setProperty ("name",       juce::File (modulePath).getFileNameWithoutExtension());
        obj->setProperty ("reason",     reason);
        refused.add (juce::var (obj));
    }

    const auto report = recoveryReport();
    auto* recoveryObj = new juce::DynamicObject();
    recoveryObj->setProperty ("interrupted",         report.interrupted);
    recoveryObj->setProperty ("lastOperation",       report.lastOperation);
    recoveryObj->setProperty ("lastOperationDetail", report.lastOperationDetail);
    recoveryObj->setProperty ("preservedStateFile",  report.preservedStateFile);
    recoveryObj->setProperty ("hasLastKnownGood",    report.hasLastKnownGood);
    recoveryObj->setProperty ("lastKnownGoodAt",     report.lastKnownGoodAt);

    juce::Array<juce::var> damaged;
    for (const auto& note : stateDigestMismatches)
        damaged.add (note);

    const auto& failoverSettings = rack.getPerformance().automaticFailover;
    auto* automaticFailover = new juce::DynamicObject();
    automaticFailover->setProperty ("isolationAvailable", options.livePluginIsolationAvailable);
    automaticFailover->setProperty ("enabled",      failoverSettings.enabled);
    automaticFailover->setProperty ("maxAttempts",  failoverSettings.maxAttempts);
    automaticFailover->setProperty ("retryDelayMs", failoverSettings.retryDelayMs);

    const auto now = juce::Time::getMillisecondCounterHiRes();
    juce::Array<juce::var> failoverEvents;
    for (const auto& [targetId, runtime] : failovers)
    {
        auto* event = new juce::DynamicObject();
        event->setProperty ("targetId",      targetId);
        event->setProperty ("name",          runtime.name);
        event->setProperty ("effect",        runtime.effect);
        event->setProperty ("state",         runtime.state);
        event->setProperty ("attempts",      runtime.attempts);
        event->setProperty ("error",         runtime.error);
        event->setProperty ("nextAttemptMs", runtime.state == "waiting"
                                                   ? juce::jmax (0.0, runtime.nextAttemptMs - now)
                                                   : 0.0);
        failoverEvents.add (juce::var (event));
    }
    automaticFailover->setProperty ("events", failoverEvents);

    auto* root = new juce::DynamicObject();
    root->setProperty ("safeMode",       juce::var (safe));
    root->setProperty ("refusedThisRun", refused);
    root->setProperty ("recovery",       juce::var (recoveryObj));
    root->setProperty ("damagedState",   damaged);
    root->setProperty ("automaticFailover", juce::var (automaticFailover));
    if (midiHealthCache.isVoid())
    {
        auto* quiet = new juce::DynamicObject();
        quiet->setProperty ("inputs", juce::Array<juce::var>());
        quiet->setProperty ("issues", juce::Array<juce::var>());
        root->setProperty ("midi", juce::var (quiet));
    }
    else
        root->setProperty ("midi", midiHealthCache);
    return juce::var (root);
}

// -- MIDI health ------------------------------------------------------------------------------

void InstrumentHostService::tickMidiHealth()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastMidiHealthEvalMs < 500.0)
        return;
    lastMidiHealthEvalMs = now;

    // Asking the system for its device list is not free on every platform; twice a second is
    // plenty for "the keyboard is gone", which is a thing a person notices in seconds.
    if (now - lastMidiInputPollMs >= 2000.0 || lastMidiInputPollMs == 0.0)
    {
        lastMidiInputPollMs = now;
        lastPresentInputs.clear();
        for (const auto& input : juce::MidiInput::getAvailableDevices())
            lastPresentInputs.add (input.name);
    }
    evaluateMidiHealth (now, lastPresentInputs);
}

juce::Array<juce::var> InstrumentHostService::midiHealthPartsFor (int channel, int note) const
{
    juce::Array<juce::var> out;
    const auto& performance = rack.getPerformance();
    for (int i = 0; i < performance.parts.size(); ++i)
    {
        const auto& part = performance.parts.getReference (i);
        if (! part.enabled || part.midiSourcePartId.isNotEmpty())
            continue;
        if (part.midi.channel != 0 && part.midi.channel != channel)
            continue;
        if (note >= 0 && (note < part.midi.keyLow || note > part.midi.keyHigh))
            continue;
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("partId", part.partId);
        obj->setProperty ("name",   part.pluginName.isNotEmpty() ? part.pluginName
                                    : part.hardware && part.midiOutputName.isNotEmpty() ? part.midiOutputName
                                    : "Part " + juce::String (i + 1));
        obj->setProperty ("hasInstrument", rack.partHasInstrument (part.partId) || part.hardware);
        out.add (juce::var (obj));
    }
    return out;
}

void InstrumentHostService::forgetHeldNotesFor (const juce::String& partId)
{
    const auto* part = partId.isNotEmpty() ? rack.getPerformance().findPart (partId) : nullptr;
    const std::scoped_lock lock (midiActivityLock);
    for (auto& [device, health] : midiInputHealth)
    {
        juce::ignoreUnused (device);
        if (part == nullptr)
        {
            health.heldNotes.clear();
            continue;
        }
        for (auto it = health.heldNotes.begin(); it != health.heldNotes.end();)
        {
            const auto channel = it->first >> 8;
            const auto note = it->first & 0xff;
            const bool reaches = (part->midi.channel == 0 || part->midi.channel == channel)
                              && note >= part->midi.keyLow && note <= part->midi.keyHigh;
            it = reaches ? health.heldNotes.erase (it) : std::next (it);
        }
    }
}

void InstrumentHostService::evaluateMidiHealth (double nowMs, const juce::StringArray& presentInputNames)
{
    lastPresentInputs = presentInputNames;

    // Judge a copy: the MIDI thread keeps writing while the controlling thread reads, and the
    // few maps involved are small. The one write back — "the system has listed you" and the
    // jitter hysteresis — goes under the lock as well.
    std::map<juce::String, MidiInputHealth> snapshot;
    {
        const std::scoped_lock lock (midiActivityLock);
        for (auto& [name, health] : midiInputHealth)
        {
            if (presentInputNames.contains (name))
                health.listed = true;
            for (auto& [key, c] : health.controllers)
            {
                juce::ignoreUnused (key);
                const bool busy = nowMs - c.lastMs < jitterWindowMs;
                if (c.changes >= jitterMinChanges && c.high - c.low <= jitterMaxRange && busy)
                    c.jittering = true;
                else if (! busy || c.high - c.low > jitterMaxRange)
                    c.jittering = false;      // quiet, or actually being moved: not jitter
            }
        }
        snapshot = midiInputHealth;
    }

    const auto seconds = [] (double ms) { return juce::String (juce::roundToInt (ms / 1000.0)); };
    const auto noteName = [] (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 4); };

    juce::Array<juce::var> inputs, issues;
    juce::String signature;
    const auto addIssue = [&] (const juce::String& kind, const juce::String& key,
                               juce::DynamicObject* obj)
    {
        if (dismissedMidiIssues.contains (key))
        {
            delete obj;
            return;
        }
        obj->setProperty ("kind", kind);
        obj->setProperty ("key",  key);
        issues.add (juce::var (obj));
        signature << kind << ':' << key << '\n';
    };

    for (const auto& [name, health] : snapshot)
    {
        const bool present = presentInputNames.contains (name);
        const bool gone = health.listed && ! present;

        auto* input = new juce::DynamicObject();
        input->setProperty ("name",      name);
        input->setProperty ("present",   present);
        input->setProperty ("messages",  health.messages);
        input->setProperty ("lastAgoMs", juce::jmax (0.0, nowMs - health.lastMs));
        input->setProperty ("heldNotes", (int) health.heldNotes.size());
        inputs.add (juce::var (input));

        if (gone)
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("device",   name);
            obj->setProperty ("count",    health.messages);
            obj->setProperty ("agoMs",    juce::jmax (0.0, nowMs - health.lastMs));
            obj->setProperty ("text",     name + " is no longer listed by the system. It sent "
                                          + juce::String (health.messages) + " messages, the last "
                                          + seconds (nowMs - health.lastMs) + " s ago"
                                          + (health.heldNotes.empty() ? juce::String (".")
                                             : juce::String (", with ") + juce::String ((int) health.heldNotes.size())
                                               + (health.heldNotes.size() == 1 ? " note still down."
                                                                                : " notes still down.")));
            obj->setProperty ("parts",    midiHealthPartsFor (0, -1));
            addIssue ("inputGone", "gone:" + name, obj);
        }

        for (const auto& [key, onMs] : health.heldNotes)
        {
            const auto age = nowMs - onMs;
            if (age < stuckNoteMs && ! gone)
                continue;
            const auto channel = key >> 8;
            const auto note = key & 0xff;
            // Nothing from the keyboard since the key went down is the signature of a lost
            // note-off: a hand does not hold one key for twenty seconds and touch nothing else.
            // "Since" allows a second, so the other notes of the same chord do not count as
            // playing on. A keyboard still talking makes it a long-held note, not a fault.
            const bool stuck = gone || health.lastMs - onMs < 1000.0;
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("device",   name);
            obj->setProperty ("channel",  channel);
            obj->setProperty ("note",     note);
            obj->setProperty ("noteName", noteName (note));
            obj->setProperty ("agoMs",    age);
            obj->setProperty ("text",     noteName (note) + " on channel " + juce::String (channel)
                                          + " from " + name
                                          + (gone ? " has been down for " + seconds (age) + " s and the keyboard is gone: the note-off is never coming."
                                           : stuck ? " has been down for " + seconds (age) + " s and the keyboard has sent nothing since: a lost note-off."
                                                   : " has been down for " + seconds (age) + " s while the keyboard keeps playing — held, not stuck, unless you say so."));
            obj->setProperty ("parts",    midiHealthPartsFor (channel, note));
            addIssue (stuck ? "stuckNote" : "heldNote",
                      (stuck ? "stuck:" : "held:") + name + ":" + juce::String (channel) + ":" + juce::String (note), obj);
        }

        for (const auto& [key, c] : health.controllers)
        {
            if (! c.jittering)
                continue;
            const auto channel = key >> 8;
            const auto cc = key & 0xff;
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("device",   name);
            obj->setProperty ("channel",  channel);
            obj->setProperty ("cc",       cc);
            obj->setProperty ("low",      c.low);
            obj->setProperty ("high",     c.high);
            obj->setProperty ("count",    c.changes);
            obj->setProperty ("text",     "CC " + juce::String (cc) + " on channel " + juce::String (channel)
                                          + " from " + name + " is jittering between " + juce::String (c.low)
                                          + " and " + juce::String (c.high) + " (" + juce::String (c.changes)
                                          + " changes in " + seconds (jitterWindowMs)
                                          + " s). A noisy pot or a loose cable; nothing has to be touching it.");
            obj->setProperty ("parts",    midiHealthPartsFor (channel, -1));
            addIssue ("controllerJitter", "jitter:" + name + ":" + juce::String (channel) + ":" + juce::String (cc), obj);
        }

        for (const auto& [key, pc] : health.programChanges)
        {
            juce::ignoreUnused (key);
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("device",   name);
            obj->setProperty ("channel",  pc.channel);
            obj->setProperty ("program",  pc.program);
            obj->setProperty ("count",    pc.count);
            obj->setProperty ("agoMs",    juce::jmax (0.0, nowMs - pc.lastMs));
            obj->setProperty ("text",     name + " sent program change " + juce::String (pc.program)
                                          + " on channel " + juce::String (pc.channel)
                                          + (pc.count > 1 ? " (" + juce::String (pc.count) + "×, last " : " (")
                                          + seconds (nowMs - pc.lastMs) + " s ago). The zone passes it on, so an "
                                            "instrument on that channel changes sound without a preset being "
                                            "chosen here — usually a preset knob on the keyboard.");
            obj->setProperty ("parts",    midiHealthPartsFor (pc.channel, -1));
            addIssue ("programChange", "pc:" + name + ":" + juce::String (pc.channel) + ":" + juce::String (pc.program), obj);
        }
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("inputs", inputs);
    root->setProperty ("issues", issues);
    midiHealthCache = juce::var (root);

    // The set changed: state, so the tab warns and the panel redraws. While anything stands,
    // a light event once a second keeps the ages honest without re-announcing the rack.
    if (signature != midiHealthSignature)
    {
        midiHealthSignature = signature;
        lastMidiHealthEmitMs = nowMs;
        emitState();
    }
    else if (! issues.isEmpty() && nowMs - lastMidiHealthEmitMs >= 1000.0 && options.emit != nullptr)
    {
        lastMidiHealthEmitMs = nowMs;
        options.emit ("instrumentHostMidiHealth", midiHealthCache);
    }
}

// -- licensing (§19 "Trust", §20, §26.2, §27) -------------------------------------------------

void InstrumentHostService::ensureLicence()
{
    if (licence != nullptr)
        return;

    ensureHostProject();

    // The vendor's public key travels in the Host Project manifest, so a generated instrument
    // verifies licences issued for ITSELF and not for some other product built from the same
    // editor. A manifest with no key produces a store that can verify nothing and says so —
    // which is the honest outcome for a build nobody has set up to be sold.
    licence = std::make_unique<licensing::LicenceStore> (
        options.dataDirectory,
        hostProject.getProperty ("licencePublicKey", {}).toString(),
        hostProject.getProperty ("appId", {}).toString());
}

licensing::LicenceStatus InstrumentHostService::licenceStatus()
{
    ensureLicence();
    return licence->status();
}

licensing::Entitlements InstrumentHostService::entitlements()
{
    ensureLicence();
    return licence->entitlements();
}

juce::String InstrumentHostService::installLicence (const juce::String& licenceFileText)
{
    ensureLicence();
    return licence->install (licenceFileText);
}

void InstrumentHostService::removeLicence()
{
    ensureLicence();
    licence->remove();
}

juce::String InstrumentHostService::activateLicenceHere()
{
    ensureLicence();
    return licence->activateHere();
}

juce::String InstrumentHostService::deactivateLicenceHere()
{
    ensureLicence();
    return licence->deactivateHere();
}

juce::Array<licensing::LicenceStore::Activation> InstrumentHostService::licenceActivations()
{
    ensureLicence();
    return licence->activations();
}

bool InstrumentHostService::requireFeature (licensing::Feature feature)
{
    const auto allowed = entitlements();
    if (allowed.allows (feature))
        return true;

    emitError (licensing::featureRefusal (feature, allowed.edition));
    return false;
}

int InstrumentHostService::loadedPartCount() const
{
    int loaded = 0;
    for (const auto& part : rack.getPerformance().parts)
        if (rack.partHasInstrument (part.partId))
            ++loaded;
    return loaded;
}

juce::var InstrumentHostService::licencePayload()
{
    ensureLicence();

    const auto status = licence->status();
    const auto allowed = licence->entitlements();

    juce::Array<juce::var> seats;
    for (const auto& activation : licence->activations())
    {
        auto* obj = new juce::DynamicObject();
        // The fingerprint is a digest already; only its head is shown, because a person
        // identifying their own machine needs a few characters, not all of them.
        obj->setProperty ("fingerprint",   activation.fingerprint.substring (0, 8));
        obj->setProperty ("machineName",   activation.machineName);
        obj->setProperty ("firstSeen",     activation.firstSeen);
        obj->setProperty ("lastSeen",      activation.lastSeen);
        obj->setProperty ("isThisMachine", activation.isThisMachine);
        seats.add (juce::var (obj));
    }

    juce::Array<juce::var> gated;
    for (auto feature : { licensing::Feature::patternEngine, licensing::Feature::scenesAndSetlists,
                          licensing::Feature::advancedRouting, licensing::Feature::advancedScripting })
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("feature", licensing::featureName (feature));
        obj->setProperty ("allowed", allowed.allows (feature));
        gated.add (juce::var (obj));
    }

    juce::Array<juce::var> unconditional;
    for (const auto& capability : licensing::neverGated())
        unconditional.add (capability);

    auto* root = new juce::DynamicObject();
    root->setProperty ("edition",        licensing::editionName (allowed.edition));
    root->setProperty ("editionLabel",   allowed.label());
    root->setProperty ("state",          [&status]() -> juce::String
    {
        switch (status.state)
        {
            case licensing::LicenceStatus::State::licensed:       return "licensed";
            case licensing::LicenceStatus::State::updatesExpired: return "updatesExpired";
            case licensing::LicenceStatus::State::sunsetUnlocked: return "sunsetUnlocked";
            case licensing::LicenceStatus::State::wrongProduct:   return "wrongProduct";
            case licensing::LicenceStatus::State::tampered:       return "tampered";
            case licensing::LicenceStatus::State::unlicensed:     break;
        }
        return "unlicensed";
    }());
    root->setProperty ("detail",         status.detail);
    root->setProperty ("licensee",       status.verified() ? status.document.licensee : juce::String());
    root->setProperty ("orderId",        status.verified() ? status.document.orderId : juce::String());
    root->setProperty ("updatesUntil",   status.verified() ? status.document.updatesUntil : juce::String());
    root->setProperty ("updatesIncluded", status.updatesIncluded());
    // A constant, and it is in the payload precisely so the panel can state it: §27 says an
    // expired entitlement must never disable the application, and a person looking at a lapsed
    // licence deserves to read that rather than infer it.
    root->setProperty ("runnable",       licensing::LicenceStatus::runnable());
    root->setProperty ("maxLoadedParts", allowed.maxLoadedParts);
    root->setProperty ("loadedParts",    loadedPartCount());
    root->setProperty ("seatsAllowed",   licence->seatsAllowed());
    root->setProperty ("seatsUsed",      licence->seatsUsed());
    root->setProperty ("activatedHere",  licence->activatedHere());
    root->setProperty ("seats",          seats);
    root->setProperty ("features",       gated);
    root->setProperty ("neverGated",     unconditional);
    return juce::var (root);
}

juce::var InstrumentHostService::performancePayload() const
{
    const auto& performance = rack.getPerformance();
    const auto& engine = rack.getEngine();
    const auto& transport = engine.getTransport();

    int bar = 0, beat = 0;
    double fraction = 0.0;
    transport.positionInBarsBeats (bar, beat, fraction);

    auto* transportObj = new juce::DynamicObject();
    transportObj->setProperty ("playing",       transport.isPlayingOrPending());
    transportObj->setProperty ("tempo",         transport.getTempo());
    transportObj->setProperty ("numerator",     transport.getTimeSignatureNumerator());
    transportObj->setProperty ("denominator",   transport.getTimeSignatureDenominator());
    transportObj->setProperty ("positionPpq",   transport.getPositionPpq());
    transportObj->setProperty ("bar",           bar);
    transportObj->setProperty ("beat",          beat);
    transportObj->setProperty ("beatFraction",  fraction);
    transportObj->setProperty ("externalClock", transport.isExternalClockEnabled());
    transportObj->setProperty ("clockLost",     transport.hasLostExternalClock());
    transportObj->setProperty ("defaultQuantize", perf::quantizeName (performance.transport.defaultQuantize));

    juce::Array<juce::var> patterns;
    for (const auto& pattern : performance.patterns)
    {
        juce::Array<juce::var> lanes;
        for (const auto& lane : pattern.lanes)
        {
            juce::Array<juce::var> steps;
            for (const auto& step : lane.steps)
            {
                auto* s = new juce::DynamicObject();
                s->setProperty ("active",      step.active);
                s->setProperty ("note",        step.note);
                s->setProperty ("velocity",    step.velocity);
                s->setProperty ("value",       step.value);
                s->setProperty ("gate",        step.gate);
                s->setProperty ("microtiming", step.microtiming);
                s->setProperty ("probability", step.probability);
                s->setProperty ("ratchets",    step.ratchets);
                s->setProperty ("tie",         step.tie);
                if (! step.chordNotes.isEmpty())
                {
                    juce::Array<juce::var> chordNotes;
                    for (const auto note : step.chordNotes)
                        chordNotes.add (note);
                    s->setProperty ("chordNotes", chordNotes);
                }
                s->setProperty ("every",       step.conditionEvery);
                s->setProperty ("offset",      step.conditionOffset);
                steps.add (juce::var (s));
            }

            // An automation lane says whether its address still resolves, exactly as a page
            // slot and a macro target do.
            const bool isParameterLane = lane.type == perf::LaneType::parameter;
            const bool resolved = isParameterLane
                                    ? (targetClassCeId (lane.targetId) == lane.targetCeId
                                        || isVirtualParameterId (lane.parameterId))
                                      && const_cast<InstrumentHostService*> (this)
                                           ->targetParameterExists (lane.targetId, lane.parameterId)
                                    : rack.getPerformance().findPart (lane.targetPartId) != nullptr;

            auto* l = new juce::DynamicObject();
            l->setProperty ("laneId",       lane.laneId);
            l->setProperty ("type",         perf::laneTypeName (lane.type));
            l->setProperty ("name",         lane.name);
            l->setProperty ("targetPartId", lane.targetPartId);
            l->setProperty ("targetId",     lane.targetId);
            l->setProperty ("parameterId",  lane.parameterId);
            l->setProperty ("targetName",   isParameterLane ? targetDisplayName (lane.targetId)
                                                            : targetDisplayName (lane.targetPartId));
            l->setProperty ("resolved",     resolved);
            l->setProperty ("channel",      lane.channel);
            l->setProperty ("ccNumber",     lane.ccNumber);
            l->setProperty ("drumNote",     lane.drumNote);
            l->setProperty ("stepCount",    lane.stepCount);
            l->setProperty ("stepsPerBeat", lane.stepsPerBeat);
            l->setProperty ("muted",        lane.muted);
            l->setProperty ("glide",        lane.glide);
            l->setProperty ("lockSourceLaneId", lane.lockSourceLaneId);
            l->setProperty ("euclidPulses", lane.euclidPulses);
            l->setProperty ("steps",        steps);
            lanes.add (juce::var (l));
        }

        auto* p = new juce::DynamicObject();
        p->setProperty ("patternId", pattern.patternId);
        p->setProperty ("name",      pattern.name);
        p->setProperty ("swing",     pattern.swing);
        p->setProperty ("seed",      (int) pattern.seed);
        p->setProperty ("lengthPpq", pattern.lengthPpq());
        p->setProperty ("variationGroupId", pattern.variationGroupId);
        p->setProperty ("variationLabel", pattern.variationLabel);
        p->setProperty ("variationSourcePatternId", pattern.variationSourcePatternId);
        p->setProperty ("variationAmount", pattern.variationAmount);
        p->setProperty ("appliedGrooveId", pattern.appliedGrooveId);
        p->setProperty ("appliedGrooveAmount", pattern.appliedGrooveAmount);
        p->setProperty ("lanes",     lanes);
        patterns.add (juce::var (p));
    }

    juce::Array<juce::var> grooves;
    for (const auto& groove : performance.grooves)
        grooves.add (perf::grooveTemplateToVar (groove));

    juce::Array<juce::var> gestureShapes;
    for (const auto& gesture : performance.gestureShapes)
        gestureShapes.add (perf::gestureShapeToVar (gesture));

    juce::Array<juce::var> clips;
    for (int i = 0; i < performance.clips.size(); ++i)
    {
        const auto& clip = performance.clips.getReference (i);
        auto* c = new juce::DynamicObject();
        c->setProperty ("clipId",           clip.clipId);
        c->setProperty ("name",             clip.name);
        c->setProperty ("patternId",        clip.patternId);
        c->setProperty ("launchQuantize",   perf::quantizeName (clip.launchQuantize));
        c->setProperty ("loop",             clip.loop);
        c->setProperty ("followClipId",     clip.followClipId);
        c->setProperty ("followAfterLoops", clip.followAfterLoops);
        c->setProperty ("followAction",     clip.followAction);
        c->setProperty ("looperLayer",      clip.looperLayer);
        c->setProperty ("overdubPasses",    clip.overdubPasses);
        c->setProperty ("gestureClip",      clip.gestureClip);
        c->setProperty ("gesturePasses",    clip.gesturePasses);
        c->setProperty ("frozenMidi",       clip.frozenMidi);
        c->setProperty ("frozenFromClipId", clip.frozenFromClipId);
        c->setProperty ("frozenCycles",     clip.frozenCycles);
        c->setProperty ("frozenNoteCount",  clip.frozenNoteCount);
        c->setProperty ("fillPatternId",    clip.fillPatternId);
        c->setProperty ("fillQuantize",     perf::quantizeName (clip.fillQuantize));
        c->setProperty ("fillCc",           clip.fillCc);
        c->setProperty ("fillChannel",      clip.fillChannel);
        c->setProperty ("fillActive",       engine.isClipFillActive (i));
        c->setProperty ("fillPending",      engine.isClipFillPending (i));
        c->setProperty ("active",           engine.isClipActive (i));
        c->setProperty ("pending",          engine.isClipPending (i));
        c->setProperty ("phase",            engine.clipPhase (i));
        clips.add (juce::var (c));
    }

    juce::Array<juce::var> scenes;
    for (const auto& scene : performance.scenes)
    {
        juce::Array<juce::var> clipIds;
        for (const auto& clipId : scene.clipIds)
            clipIds.add (clipId);

        auto* s = new juce::DynamicObject();
        s->setProperty ("sceneId",        scene.sceneId);
        s->setProperty ("name",           scene.name);
        s->setProperty ("clipIds",        clipIds);
        s->setProperty ("focusPartId",    scene.focusPartId);
        s->setProperty ("pageId",         scene.pageId);
        s->setProperty ("launchQuantize", perf::quantizeName (scene.launchQuantize));
        s->setProperty ("stopOtherClips", scene.stopOtherClips);
        s->setProperty ("tempo",          scene.tempo);
        s->setProperty ("morphBeats",     scene.morphBeats);
        s->setProperty ("numSlots",       scene.slots.size());
        s->setProperty ("numMacros",      scene.macros.size());
        s->setProperty ("numParameters",  scene.parameters.size());
        scenes.add (juce::var (s));
    }

    auto* snapshotMorph = new juce::DynamicObject();
    snapshotMorph->setProperty ("active",        sceneMorph.active);
    snapshotMorph->setProperty ("sceneId",       sceneMorph.sceneId);
    snapshotMorph->setProperty ("name",          sceneMorph.name);
    snapshotMorph->setProperty ("durationBeats", sceneMorph.durationBeats);
    snapshotMorph->setProperty ("progress",      sceneMorph.progress);
    snapshotMorph->setProperty ("targetCount",   sceneMorph.targets.size());

    juce::Array<juce::var> setlistItems;
    for (const auto& item : performance.setlist.items)
    {
        const auto* scene = item.rackRecordId.isEmpty() ? performance.findScene (item.sceneId)
                                                        : nullptr;
        auto* i = new juce::DynamicObject();
        i->setProperty ("itemId",    item.itemId);
        i->setProperty ("name",      item.name);
        i->setProperty ("sceneId",   item.sceneId);
        i->setProperty ("rackRecordId", item.rackRecordId);
        i->setProperty ("pageId",       item.pageId);
        i->setProperty ("sceneName", scene != nullptr ? scene->name
                                                        : item.rackRecordId.isNotEmpty()
                                                            ? juce::String ("Full rack")
                                                            : juce::String());
        i->setProperty ("missing",   item.rackRecordId.isEmpty()
                                         && item.sceneId.isNotEmpty() && scene == nullptr);
        i->setProperty ("notes",     item.notes);
        i->setProperty ("tempo",     item.tempo);
        i->setProperty ("plannedSeconds", item.plannedSeconds);
        juce::Array<juce::var> sections;
        for (const auto& section : item.sections.items)
        {
            const auto* sectionScene = performance.findScene (section.sceneId);
            auto* sv = new juce::DynamicObject();
            sv->setProperty ("itemId",    section.itemId);
            sv->setProperty ("name",      section.name);
            sv->setProperty ("sceneId",   section.sceneId);
            sv->setProperty ("sceneName", sectionScene != nullptr ? sectionScene->name : juce::String());
            sv->setProperty ("missing",   sectionScene == nullptr);
            sv->setProperty ("bars",      section.bars);
            sections.add (juce::var (sv));
        }
        i->setProperty ("sections",     sections);
        i->setProperty ("sectionsLoop", item.sections.loop);
        setlistItems.add (juce::var (i));
    }

    auto* setlistObj = new juce::DynamicObject();
    setlistObj->setProperty ("items",        setlistItems);
    setlistObj->setProperty ("currentIndex", performance.setlist.currentIndex);
    setlistObj->setProperty ("preloadAhead", performance.setlist.preloadAhead);
    setlistObj->setProperty ("startedAtMs",     (double) setlistStartedAtMs);
    setlistObj->setProperty ("songStartedAtMs", (double) setlistSongStartedAtMs);
    setlistObj->setProperty ("loadingIndex", pendingSetlistRecall.active
                                               ? pendingSetlistRecall.index : -1);
    juce::Array<juce::var> preloads;
    for (const auto& [recordId, warm] : setlistPreloads)
    {
        auto* p = new juce::DynamicObject();
        p->setProperty ("recordId", recordId);
        p->setProperty ("name", warm.name);
        p->setProperty ("total", warm.total);
        p->setProperty ("ready", warm.ready);
        p->setProperty ("failed", warm.failed);
        p->setProperty ("error", warm.error);
        p->setProperty ("state", warm.failed > 0 && warm.ready + warm.failed >= warm.total
                                    ? "degraded"
                                    : warm.ready + warm.failed >= warm.total ? "ready" : "loading");
        preloads.add (juce::var (p));
    }
    setlistObj->setProperty ("preloads", preloads);

    const auto& playing = playingArrangement();
    juce::Array<juce::var> arrangementItems;
    for (const auto& item : playing.items)
    {
        const auto* scene = performance.findScene (item.sceneId);
        auto* i = new juce::DynamicObject();
        i->setProperty ("itemId",    item.itemId);
        i->setProperty ("name",      item.name);
        i->setProperty ("sceneId",   item.sceneId);
        i->setProperty ("sceneName", scene != nullptr ? scene->name : juce::String());
        i->setProperty ("missing",   scene == nullptr);
        i->setProperty ("bars",      item.bars);
        arrangementItems.add (juce::var (i));
    }

    auto* arrangementObj = new juce::DynamicObject();
    arrangementObj->setProperty ("items",        arrangementItems);
    arrangementObj->setProperty ("loop",         playing.loop);
    // Whose sections these are: the current song's id, or "" for the show-wide arrangement.
    arrangementObj->setProperty ("songId",       juce::isPositiveAndBelow (performance.setlist.currentIndex,
                                                                           performance.setlist.items.size())
                                                    ? performance.setlist.items.getReference (performance.setlist.currentIndex).itemId
                                                    : juce::String());
    arrangementObj->setProperty ("playing",      arrangementPlaying);
    arrangementObj->setProperty ("currentIndex", arrangementCurrentIndex);
    arrangementObj->setProperty ("queuedIndex",  arrangementQueuedIndex);
    arrangementObj->setProperty ("ending",       arrangementStopAtPpq >= 0.0);
    auto arrangementProgress = 0.0;
    auto arrangementBar = 0;
    if (arrangementPlaying
        && juce::isPositiveAndBelow (arrangementCurrentIndex,
                                     playing.items.size()))
    {
        const auto length = (double) playing.items
                              .getReference (arrangementCurrentIndex).bars
                            * transport.barLengthPpq();
        const auto elapsed = juce::jmax (0.0, transport.getPositionPpq()
                                               - arrangementItemStartPpq);
        arrangementProgress = length > 0.0 ? juce::jlimit (0.0, 1.0, elapsed / length) : 0.0;
        arrangementBar = juce::jlimit (1, playing.items
                                            .getReference (arrangementCurrentIndex).bars,
                                       1 + (int) std::floor (elapsed / transport.barLengthPpq()));
    }
    arrangementObj->setProperty ("progress", arrangementProgress);
    arrangementObj->setProperty ("bar",      arrangementBar);

    auto* capture = new juce::DynamicObject();
    capture->setProperty ("armed",  engine.isCapturing());
    capture->setProperty ("clipId", captureClipId);
    capture->setProperty ("laneId", captureLaneId);
    capture->setProperty ("historySeconds", engine.midiHistorySecondsAvailable());
    capture->setProperty ("historyEvents", engine.midiHistoryEventCount());
    capture->setProperty ("historyHasNotes", engine.hasRecentMidiNotes (
                                                    perf::MidiCaptureJournal::maxHistorySeconds));
    capture->setProperty ("historyCapacitySeconds", perf::MidiCaptureJournal::maxHistorySeconds);
    capture->setProperty ("lastPatternId", lastRetrospectivePatternId);
    capture->setProperty ("lastClipId", lastRetrospectiveClipId);
    capture->setProperty ("lastNoteCount", lastRetrospectiveNoteCount);
    capture->setProperty ("lastStepCount", lastRetrospectiveStepCount);
    capture->setProperty ("lastSeconds", lastRetrospectiveSeconds);
    capture->setProperty ("lastTrimmed", lastRetrospectiveTrimmed);

    auto* looper = new juce::DynamicObject();
    looper->setProperty ("recording", midiLoopRecording);
    looper->setProperty ("overdubbing", midiLoopOverdub);
    looper->setProperty ("targetClipId", midiLoopTargetClipId);
    looper->setProperty ("maxLengthBeats", 128);
    const auto historyRate = engine.midiHistorySampleRate();
    looper->setProperty ("elapsedSeconds",
                         midiLoopRecording && historyRate > 0.0
                           ? (double) (engine.midiHistorySamplePosition() - midiLoopStartSample)
                               / historyRate
                           : 0.0);

    int gestureTargetCount = 0;
    juce::StringArray gestureTargets;
    for (const auto& point : gesturePoints)
    {
        const auto address = point.targetId + "\n" + point.parameterId;
        if (! gestureTargets.contains (address))
        {
            gestureTargets.add (address);
            ++gestureTargetCount;
        }
    }
    auto* gestures = new juce::DynamicObject();
    gestures->setProperty ("recording", gestureRecording);
    gestures->setProperty ("mode", gestureTargetClipId.isEmpty() ? "new"
                                            : gestureReplace ? "replace" : "overdub");
    gestures->setProperty ("targetClipId", gestureTargetClipId);
    gestures->setProperty ("pointCount", (int) gesturePoints.size());
    gestures->setProperty ("targetCount", gestureTargetCount);
    gestures->setProperty ("truncated", gestureTruncated);
    gestures->setProperty ("maxPoints", (int) maxGesturePoints);
    gestures->setProperty ("lastClipId", lastGestureClipId);
    gestures->setProperty ("elapsedSeconds",
                           gestureRecording && historyRate > 0.0
                             ? (double) (engine.midiHistorySamplePosition() - gestureStartSample)
                                 / historyRate
                             : 0.0);

    juce::Array<juce::var> performanceTakes;
    for (const auto& take : performance.performanceTakes)
    {
        auto* t = new juce::DynamicObject();
        t->setProperty ("takeId", take.takeId);
        t->setProperty ("name", take.name);
        t->setProperty ("createdAt", take.createdAt);
        t->setProperty ("durationSeconds", take.sampleRate > 0.0
            ? (double) take.durationSamples / take.sampleRate : 0.0);
        t->setProperty ("midiEventCount", take.midiEventCount);
        t->setProperty ("actionCount", take.actions.size());
        t->setProperty ("truncated", take.truncated);
        performanceTakes.add (juce::var (t));
    }

    auto* recorder = new juce::DynamicObject();
    recorder->setProperty ("recording", performanceRecording);
    recorder->setProperty ("name", performanceRecordingTake.name);
    recorder->setProperty ("midiEventCount", (int) performanceRecordingMidi.size());
    recorder->setProperty ("actionCount", performanceRecordingTake.actions.size());
    recorder->setProperty ("truncated", performanceRecordingTake.truncated);
    recorder->setProperty ("elapsedSeconds",
        performanceRecording && historyRate > 0.0
          ? (double) (engine.midiHistorySamplePosition() - performanceRecordingStartSample)
              / historyRate
          : 0.0);

    auto* replay = new juce::DynamicObject();
    replay->setProperty ("state", performanceReplay.state == PerformanceReplayRuntime::State::restoring
                                   ? "restoring"
                                   : performanceReplay.state == PerformanceReplayRuntime::State::playing
                                       ? "playing" : "idle");
    replay->setProperty ("takeId", performanceReplay.take.takeId);
    replay->setProperty ("name", performanceReplay.take.name);
    replay->setProperty ("progress", performanceReplay.progress);
    replay->setProperty ("degraded", performanceReplay.degraded);

    auto* root = new juce::DynamicObject();
    root->setProperty ("transport", juce::var (transportObj));
    root->setProperty ("grooves",    grooves);
    root->setProperty ("gestureShapes", gestureShapes);
    root->setProperty ("patterns",  patterns);
    root->setProperty ("clips",     clips);
    root->setProperty ("scenes",    scenes);
    root->setProperty ("snapshotMorph", juce::var (snapshotMorph));
    root->setProperty ("setlist",   juce::var (setlistObj));
    root->setProperty ("currentSceneId", rack.getPerformance().findScene (currentSceneId) != nullptr
                                           ? currentSceneId : juce::String());
    root->setProperty ("queuedSceneId", pendingScenes.empty() ? juce::String()
                                                              : pendingScenes.rbegin()->second);
    root->setProperty ("arrangement", juce::var (arrangementObj));
    root->setProperty ("capture",   juce::var (capture));
    root->setProperty ("looper",    juce::var (looper));
    root->setProperty ("gestures",  juce::var (gestures));
    root->setProperty ("performanceTakes", performanceTakes);
    root->setProperty ("performanceRecorder", juce::var (recorder));
    root->setProperty ("performanceReplay", juce::var (replay));
    root->setProperty ("scales",    [] {
        juce::Array<juce::var> names;
        for (const auto& name : perf::scaleNames())
            names.add (name);
        return names;
    }());
    return juce::var (root);
}

bool InstrumentHostService::rackChangedForClose()
{
    if (! openingRackDocument.isObject())
        return false;
    juce::String error;
    const auto live = rack.captureState (&error);
    return historyPendingLoads > 0 || error.isNotEmpty()
        || juce::JSON::toString (live.toVar()) != openingRackComparison;
}

juce::Result InstrumentHostService::finishRackClose (bool keepChanges)
{
    if (openingRackDocument.isObject())
    {
        auto document = openingRackDocument;
        if (keepChanges)
        {
            if (historyPendingLoads > 0)
                return juce::Result::fail ("A plug-in is still loading. Close the rack again once it finishes.");
            juce::String error;
            document = rack.captureState (&error).toVar();
            if (error.isNotEmpty())
                return juce::Result::fail (error);
        }

        if ((keepChanges || sessionWrittenThisRun) && ! writePerformanceDocument (document))
            return juce::Result::fail ("Could not write the startup rack. Check the session error in HoSTage.");
    }

    // An earlier autosave may still be queued on the message thread.
    ++performanceSaveGeneration;
    performanceSavePending.store (false);
    options.persistSession = false;
    return juce::Result::ok();
}

void InstrumentHostService::savePerformance()
{
    noteShowChanged();
    ++performanceSaveGeneration;
    if (! options.persistSession)
    {
        performanceSavePending.store (false);
        return;
    }

    performanceSavePending.store (! writePerformanceDocument (rack.captureState().toVar()));
}

void InstrumentHostService::schedulePerformanceSave()
{
    if (! options.persistSession)
        return;

    performanceSavePending.store (true);
    const auto generation = ++performanceSaveGeneration;
    const auto lifetime = alive;
    juce::Timer::callAfterDelay (250, [this, lifetime, generation]
    {
        if (! lifetime->load() || generation != performanceSaveGeneration.load())
            return;
        savePerformance();
    });
}

void InstrumentHostService::savePerformanceModel()
{
    if (! options.persistSession)
        return;

    performanceSavePending.store (! writePerformanceDocument (rack.getPerformance().toVar()));
}

bool InstrumentHostService::writePerformanceDocument (const juce::var& document)
{
    performanceConflictCopy = juce::File();
    const auto reportFailure = [this] (const juce::String& message)
    {
        if (! performanceWriteErrorReported)
        {
            performanceWriteErrorReported = true;
            emitError (message);
        }
        return false;
    };

    if (performanceSavesBlocked)
        return reportFailure (
            "Session changes are not being saved because the existing session file could not "
            "be read and has been left untouched.");

    static std::mutex inProcessSaveMutex;
    const std::scoped_lock inProcessLock (inProcessSaveMutex);

    auto lockPath = performanceFile().getFullPathName();
   #if JUCE_WINDOWS
    lockPath = lockPath.toLowerCase();
   #endif
    juce::InterProcessLock processLock (
        "CEditorPerformance-" + juce::String::toHexString (lockPath.hashCode64()));
    if (! processLock.enter (1000))
        return reportFailure ("Could not save the current session because another CEditor "
                              "instance is writing it. The session remains dirty.");

    struct Unlock
    {
        explicit Unlock (juce::InterProcessLock& lockToUse) : lock (lockToUse) {}
        ~Unlock() { lock.exit(); }
        juce::InterProcessLock& lock;
    } unlock (processLock);

    if (performanceBaselineKnown)
    {
        const bool existsNow = performanceFile().existsAsFile();
        const auto textNow = existsNow ? performanceFile().loadFileAsString() : juce::String();
        if (existsNow != performanceBaselineExisted
            || (existsNow && textNow != performanceBaselineText))
        {
            const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
            const auto recovery = performanceFile().getSiblingFile (
                performanceFile().getFileName() + ".conflict-" + stamp + "-"
                + juce::Uuid().toDashedString() + ".json");
            if (writeTextAtomically (recovery, juce::JSON::toString (document)))
                performanceConflictCopy = recovery;

            return reportFailure (
                "The session changed in another CEditor instance. Its newer file was not "
                "overwritten."
                + (performanceConflictCopy != juce::File()
                     ? " This instance's unsaved session was preserved at \""
                         + performanceConflictCopy.getFullPathName() + "\"."
                     : juce::String()));
        }
    }

    maybeSnapshotRevision();
    const auto text = juce::JSON::toString (document);

    if (writeTextAtomically (performanceFile(), text))
    {
        performanceBaselineKnown = true;
        performanceBaselineExisted = true;
        performanceBaselineText = text;
        sessionWrittenThisRun = true;
        performanceWriteErrorReported = false;
        return true;
    }

    return reportFailure ("Could not save the current session to \""
                          + performanceFile().getFullPathName()
                          + "\". The previous complete session file was left untouched.");
}

void InstrumentHostService::maybeSnapshotRevision()
{
    // Every mutation saves, so the revisions cannot be one-per-save — they would be a
    // keystroke log. Instead the current file is copied aside when the newest copy is older
    // than the interval: what survives is a trail of rigs minutes apart, not edits.
    constexpr double snapshotIntervalMinutes = 10.0;
    constexpr int maxRevisions = 12;

    const auto current = performanceFile();
    if (! current.existsAsFile())
        return;

    const auto directory = revisionsDirectory();
    directory.createDirectory();

    juce::Array<juce::File> revisions = directory.findChildFiles (juce::File::findFiles, false, "*.json");
    revisions.sort();   // ISO-stamped names sort chronologically

    if (! revisions.isEmpty())
    {
        const auto newest = revisions.getLast().getLastModificationTime();
        if ((juce::Time::getCurrentTime() - newest).inMinutes() < snapshotIntervalMinutes)
            return;
    }

    // Milliseconds keep snapshots in the same second apart, and the sibling bump covers even
    // the same millisecond — rare live, routine when tests replay a day in a few hundred ms.
    const auto now = juce::Time::getCurrentTime();
    const auto stamp = now.formatted ("%Y%m%d-%H%M%S")
                         + "-" + juce::String (now.getMilliseconds()).paddedLeft ('0', 3);
    current.copyFileTo (directory.getChildFile ("session-" + stamp + ".json")
                            .getNonexistentSibling());

    revisions = directory.findChildFiles (juce::File::findFiles, false, "*.json");
    revisions.sort();
    while (revisions.size() > maxRevisions)
    {
        revisions.getFirst().deleteFile();
        revisions.remove (0);
    }
}

bool InstrumentHostService::saveScanPath (const juce::String& path, bool add)
{
    juce::StringArray mergedPaths;
    const auto saved = updateSharedJsonObject (scanPathsFile(), [&] (juce::DynamicObject& root)
    {
        if (const auto* stored = root.getProperty ("paths").getArray())
            for (const auto& item : *stored)
                mergedPaths.addIfNotAlreadyThere (item.toString());
        if (add) mergedPaths.addIfNotAlreadyThere (path);
        else     mergedPaths.removeString (path);

        juce::Array<juce::var> values;
        for (const auto& item : mergedPaths) values.add (item);
        root.setProperty ("paths", values);
    });
    if (saved)
        userScanPaths = mergedPaths;
    return saved;
}

} // namespace ceditor::host
