#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <map>
#include <optional>
#include <set>
#include <vector>
#include "PlayerHost.h"
#include "Osc/OscQuestion.h"

#include "PlayerPanelFile.h"
#include "StateLoadReport.h"

#ifndef CONSPIRE_VALUE_LAYER
 #define CONSPIRE_VALUE_LAYER 0
#endif

#ifndef CONSPIRE_SCRIPTING
 #define CONSPIRE_SCRIPTING 0
#endif

#if CONSPIRE_VALUE_LAYER
 #include "HostMidiInputQueue.h"
#include "ScriptMidiOutQueue.h"
#include "../ProductName.h"
 #include "PanelParameters.h"
 #include "ProgramBank.h"
 #include "RestorePolicy.h"
 #include "DumpCapturePolicy.h"
#endif

#if CONSPIRE_SCRIPTING
 #include "PanelValueModel.h"
 #include "SharedPropertiesFile.h"
 #include "Scripting/BridgeScriptHost.h"
 #include "Scripting/TimerManager.h"
 #include "Scripting/MidiInDecoder.h"
#endif

/**
 * Phase C — wrap the standalone player runtime as a plugin.
 *
 * The AudioProcessor is intentionally minimal (audio passthrough). The real product is the
 * editor, which hosts the SAME PlayerHost component the standalone uses — so a panel renders
 * and drives MIDI identically whether run standalone or as a VST3. For this hand-built proof
 * the panel is loaded from a fixed path; Phase D bakes it per-panel with a unique identity.
 */
class PlayerAudioProcessor : public juce::AudioProcessor
                           , public conspire::ReportsStateLoad
                          #if CONSPIRE_VALUE_LAYER
                           , private juce::Timer
                          #endif
{
public:
    PlayerAudioProcessor() : PlayerAudioProcessor (readPanelDocument()) {}

private:
    /** The panel document, parsed ONCE for everything construction reads out of it: the host
        parameters, the restore policy, the program bank and the window-closed script model.

        It used to be parsed three times, once by each, and a parse is most of a second on a large
        panel (GAIA's 12 MB took 0.37 s each), all of it on the thread the host builds us on, for
        every instance in a project.

        And once for every instance of the panel in the process, with scripting: the script model
        keeps the document, its controls rebuilt from the defaults the payload carries, and each
        instance holding its own was most of what it cost (GAIA: 14 MB parsed, 9.5 MB rebuilt, per
        instance). The instances now share one (SharedPanelDocument), and each owns only what its
        scripts write. Without scripting nothing is held once we are built, so nothing is shared. */
    static std::shared_ptr<const conspire::SharedPanelDocument> readPanelDocument()
    {
       #if CONSPIRE_SCRIPTING
        return conspire::PanelValueModel::sharedForFile (conspirePlayerPanelFile());
       #elif CONSPIRE_VALUE_LAYER
        return std::make_shared<const conspire::SharedPanelDocument> (
            conspire::SharedPanelDocument { juce::JSON::parse (conspirePlayerPanelFile().loadFileAsString()) });
       #else
        return std::make_shared<const conspire::SharedPanelDocument>();
       #endif
    }

    explicit PlayerAudioProcessor (std::shared_ptr<const conspire::SharedPanelDocument> panel)
        : juce::AudioProcessor (BusesProperties()
              .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
              .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
#if CONSPIRE_VALUE_LAYER
        , panelParams (ce::parseExportParameters (panel->doc))
        , apvts (*this, nullptr, "CONSPIRE_PARAMS", ce::buildParameterLayout (panelParams, ce::readSpareParameterCount (panel->doc)))
#endif
        // The profiles this panel names, not the whole library: every profile there is was ten seconds
        // of creating each instance (DeviceProfileService's panel-document constructor).
        , deviceService (panel->doc)
    {
        const juce::var& panelDocument = panel->doc;
        logTag = logTagFor (panelDocument);
#if CONSPIRE_VALUE_LAYER
        // The two things the processor reads out of the panel directly: the restore policy and the
        // baked program bank. Both are constant for the life of the plugin — the host caches
        // getNumPrograms() the moment it loads us, so the bank had better not change afterwards.
        //
        // Absent policy means Ask, which is the conservative reading: a panel exported before that
        // setting existed pushed nothing at all.
        restorePolicy = ce::readPanelRestorePolicy (panelDocument);
        programBank = ce::parseProgramBank (panelDocument);
        spareCount = ce::readSpareParameterCount (panelDocument);
        // ce.osc asks the user before the network is used, with the window open or shut.
        deviceService.askAboutNetwork = conspire::osc::askAboutNetworkWithDialog;
        // Window-CLOSED automation -> MIDI: a message-thread timer that sends bound parameters to the
        // synth when there is no editor (when open, the WebView/JS does the sending). The MIDI service
        // lives here on the processor, so it persists across the editor window being closed.
        startTimerHz (30);
#endif
#if CONSPIRE_SCRIPTING
        // window-closed: load the panel's scripts + fire onPanelLoad — ON the message thread,
        // whichever thread the host is building us on (see onMessageThread). onMessageThread waits
        // for it, so the document outlives the call.
        onMessageThread ([this, &panel] { setupScripting (panel); });
#endif
    }

public:

    /**
     * Run `fn` on JUCE's message thread, now, and return when it is done.
     *
     * The scripts belong to the message thread. Their timers, this processor's 30 Hz timer and the
     * device callbacks all run there and call straight into the Lua, JavaScript and Python engines,
     * and the engines themselves are tied to the thread that creates them: QuickJS measures its
     * stack limit from the creating thread's stack, and CPython's thread state is per thread. A
     * host may build and destroy the plug-in on a thread of its own, though. On Linux an LV2 (and a
     * VST3 in some hosts) runs a message thread INSIDE the plug-in, and the host constructs and
     * frees instances from wherever it likes — pluginval does both from its test thread.
     *
     * What pluginval found on the LV2 build, in order: a crash in JavascriptEngine::evaluate on the
     * message thread while ~JavascriptEngine ran on the host's, with a Lua "invalid key to 'next'"
     * before it (the destroy handlers racing a timer in one Lua state); and under a lock instead,
     * every JavaScript call failing with "stack overflow" — 1.1 million of them in the player log —
     * because each engine had been created on the host's thread and was being run on this one.
     *
     * So script setup and teardown are handed to the message thread and the caller waits. On the
     * message thread already — Windows, macOS and most hosts — `fn` just runs.
     */
    template <typename Fn>
    static void onMessageThread (Fn&& fn)
    {
        auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        if (mm == nullptr || mm->isThisTheMessageThread() || mm->currentThreadHasLockedMessageManager())
        {
            fn();
            return;
        }
        std::function<void()> call (std::forward<Fn> (fn));
        mm->callFunctionOnMessageThread ([] (void* context) -> void*
        {
            (*static_cast<std::function<void()>*> (context))();
            return nullptr;
        }, &call);
    }

#if CONSPIRE_VALUE_LAYER
    ~PlayerAudioProcessor() override
    {
        // The WHOLE teardown on the message thread — the destroy handlers, the timer stops AND the
        // runtime itself — so no callback is mid-flight and every engine dies on the thread that
        // made it (onMessageThread).
        onMessageThread ([this]
        {
           #if CONSPIRE_SCRIPTING
            // FIRST, while everything a teardown handler needs still works: its timers, its state,
            // the device service, set() and sendCC(). This is the plugin being unloaded — the real
            // end of the scripts, as distinct from the window closing (onPanelClose), which they
            // survive.
            if (scriptRuntime != nullptr) scriptRuntime->onPanelDestroy();
            endScriptGestures (false, "the plug-in closed");
           #endif
            stopTimer();
           #if CONSPIRE_SCRIPTING
            deviceService.setEventCallback (nullptr);  // stop device events reaching the about-to-die runtime
            scriptTimers.stopAll();                    // stop script timers before the runtime is destroyed
            scriptRuntime.reset();                     // here, not later as a member
           #endif
        });
    }
#endif

    // Kept for ce.daw.host(): nothing here plays audio, but a script may want to know.
    void prepareToPlay (double sampleRate, int blockSize) override
    {
       #if CONSPIRE_VALUE_LAYER
        hostSampleRate.store (sampleRate);
        hostBlockSize.store (blockSize);
       #else
        juce::ignoreUnused (sampleRate, blockSize);
       #endif
    }
    void releaseResources() override {}
    // The plugin PRODUCES MIDI on its output bus; the DAW routes that track to the synth's port (the
    // standard VST3 path — no in-plugin port picker). Drain whatever the panel queued on the message
    // thread (script sendCC/NRPN/Sysex) into the host's MIDI buffer here.
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
       #if CONSPIRE_VALUE_LAYER
        // Capture input before the outgoing collector appends script output, using
        // metadata directly so even SysEx does not allocate a MidiMessage on the audio thread.
        for (const auto message : midi)
            hostMidiInput.push (message.data, message.numBytes);
       #endif
        scriptMidiOut.drainInto (midi);   // no lock, no allocation: Player/ScriptMidiOutQueue.h
        captureHostPosition();
    }

    // --- Host playhead (transport "Host / DAW" source) --------------------------------
    // getPlayHead() is only valid inside processBlock, so the position is read HERE, on the
    // audio thread, into plain atomics -- no allocation, no locking, nothing that could
    // block. The editor's existing 30Hz timer reads them back on the message thread and
    // pushes to the panel. Same shape as the parameter polling below it, and for the same
    // reason: the audio thread must not touch the WebView.
    //
    // Hosts disagree about what they report and when (no tempo until playback starts, no
    // ppq at all in some offline renders), so each field carries its own validity flag
    // rather than a magic value -- the JS side treats "missing" and "zero" differently.
    struct HostPositionSnapshot
    {
        bool  valid = false;         // the host gave us a position at all
        bool  playing = false;
        bool  recording = false;
        bool  hasTempo = false;
        bool  hasPpq = false;
        bool  hasTimeSig = false;
        double bpm = 0.0;
        double ppqPosition = 0.0;
        int   timeSigNumerator = 0;
        int   timeSigDenominator = 0;
    };

    HostPositionSnapshot hostPosition() const noexcept
    {
        HostPositionSnapshot s;
        s.valid = hostPosValid.load (std::memory_order_relaxed);
        s.playing = hostPosPlaying.load (std::memory_order_relaxed);
        s.recording = hostPosRecording.load (std::memory_order_relaxed);
        s.hasTempo = hostPosHasTempo.load (std::memory_order_relaxed);
        s.hasPpq = hostPosHasPpq.load (std::memory_order_relaxed);
        s.hasTimeSig = hostPosHasTimeSig.load (std::memory_order_relaxed);
        s.bpm = hostPosBpm.load (std::memory_order_relaxed);
        s.ppqPosition = hostPosPpq.load (std::memory_order_relaxed);
        s.timeSigNumerator = hostPosTimeSigNum.load (std::memory_order_relaxed);
        s.timeSigDenominator = hostPosTimeSigDen.load (std::memory_order_relaxed);
        return s;
    }

private:
    void captureHostPosition() noexcept
    {
        auto* ph = getPlayHead();
        if (ph == nullptr)
        {
            hostPosValid.store (false, std::memory_order_relaxed);
            return;
        }

        const auto pos = ph->getPosition();
        if (! pos.hasValue())
        {
            hostPosValid.store (false, std::memory_order_relaxed);
            return;
        }

        if (const auto bpm = pos->getBpm())
        {
            hostPosBpm.store (*bpm, std::memory_order_relaxed);
            hostPosHasTempo.store (*bpm > 0.0, std::memory_order_relaxed);
        }
        else
        {
            hostPosHasTempo.store (false, std::memory_order_relaxed);
        }

        if (const auto ppq = pos->getPpqPosition())
        {
            hostPosPpq.store (*ppq, std::memory_order_relaxed);
            hostPosHasPpq.store (true, std::memory_order_relaxed);
        }
        else
        {
            hostPosHasPpq.store (false, std::memory_order_relaxed);
        }

        if (const auto sig = pos->getTimeSignature())
        {
            hostPosTimeSigNum.store (sig->numerator, std::memory_order_relaxed);
            hostPosTimeSigDen.store (sig->denominator, std::memory_order_relaxed);
            hostPosHasTimeSig.store (sig->numerator > 0 && sig->denominator > 0, std::memory_order_relaxed);
        }
        else
        {
            hostPosHasTimeSig.store (false, std::memory_order_relaxed);
        }

        hostPosPlaying.store (pos->getIsPlaying(), std::memory_order_relaxed);
        hostPosRecording.store (pos->getIsRecording(), std::memory_order_relaxed);
        hostPosValid.store (true, std::memory_order_relaxed);
    }

    std::atomic<bool>   hostPosValid { false };
    std::atomic<bool>   hostPosPlaying { false };
    std::atomic<bool>   hostPosRecording { false };
    std::atomic<bool>   hostPosHasTempo { false };
    std::atomic<bool>   hostPosHasPpq { false };
    std::atomic<bool>   hostPosHasTimeSig { false };
    std::atomic<double> hostPosBpm { 0.0 };
    std::atomic<double> hostPosPpq { 0.0 };
    std::atomic<int>    hostPosTimeSigNum { 0 };
    std::atomic<int>    hostPosTimeSigDen { 0 };

    // What lastStateLoadAccepted reports (StateLoadReport.h): set by the state forms
    // setStateInformation recognises, cleared at the start of every call.
    std::atomic<bool>   stateLoadAccepted { false };

public:

    // Everything the panel sends is queued here off the audio thread and drained into the host's output
    // bus in processBlock (above). Lives outside the value/scripting #ifs so processBlock always has it.
    // It was a juce::MidiMessageCollector, which locks on the audio thread; ScriptMidiOutQueue.h says why
    // it is not any more.
    ce::ScriptMidiOutQueue scriptMidiOut;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    /** A line about the editor's webview, in this instance's log (scriptLogLine, below). */
    void webViewLogLine (const juce::String& line) const { scriptLogLine ("[webview] " + line); }

    const juce::String getName() const override
    {
       #if CEDITOR_SIDECAR_IDENTITY
        static const auto sidecar = conspire::exporter::readIdentityBesideModule (
            juce::File::getSpecialLocation (juce::File::currentExecutableFile));
        if (sidecar.valid) return sidecar.identity.productName;
       #endif
        return JucePlugin_Name;
    }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    // --- Total Recall S4: host-visible programs ---------------------------------------------------
    //
    // These four reported one nameless program, so a DAW's program menu was empty and there was no
    // host-automatable way to change patch — while the preset librarian had persisted banks,
    // captured patch data and recall sitting in the editor's web layer where the plugin never saw
    // them. The editor bakes a chosen bank into the panel document at export; ProgramBank.h reads
    // it, and these are a thin adapter over that.
    //
    // The honest limit, which the Export tab states too: this is a PANEL-AUTHORED bank — a list
    // somebody curated — not a live view of what is in the synth right now. The alternative is a
    // memory scan on every project load, which is not a thing a plugin should do.
#if CONSPIRE_VALUE_LAYER
    int getNumPrograms() override { return ce::hostProgramCount (programBank); }

    int getCurrentProgram() override { return currentProgram; }

    /**
     * The host asked for a different patch.
     *
     * NOTHING IS SENT HERE. A host may call this from the audio thread — VST3 maps a program change
     * onto a parameter, and JUCE delivers it wherever the message arrived — and the send path runs
     * a script's interceptMidiOut filter, which is message-thread work. So this records the request
     * and the timer performs it, the same discipline the restore push follows and for the same
     * reason.
     */
    void setCurrentProgram (int index) override
    {
        if (! juce::isPositiveAndBelow (index, ce::hostProgramCount (programBank))) return;
        if (index == currentProgram) return;
        currentProgram = index;
        programChangePending.store (true);
    }

    const juce::String getProgramName (int index) override { return ce::hostProgramName (programBank, index); }

    // Renaming is refused rather than accepted-and-dropped. The bank is baked into the exported
    // panel, so a name changed here would live until the plugin is unloaded and then be gone —
    // which reads as the DAW losing the edit. The place to rename a preset is the librarian.
    void changeProgramName (int, const juce::String&) override {}
#else
    // No value layer, no bank: the pre-S4 behaviour, unchanged.
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
#endif

    // DAW session save/restore: the APVTS state (every parameter value) AND the device role→port
    // mapping, so a reopened project restores control positions AND reconnects to the synth (the
    // hardware drives automation window-closed without reopening the editor).
    void getStateInformation (juce::MemoryBlock& destData) override
    {
#if CONSPIRE_VALUE_LAYER
        juce::XmlElement root ("CONSPIRE_PLUGIN_STATE");
        if (auto apvtsXml = apvts.copyState().createXml())
            root.addChildElement (apvtsXml.release());
        root.createNewChildElement ("DeviceMappings")
            ->addTextElement (juce::JSON::toString (deviceService.exportRoleMappings()));
        // The answer to "restore the hardware from this session?", if it has been given. Saved with
        // the project rather than globally: the decision was made about THIS session's patch and
        // this session's synth, and a different project is a different question.
        if (const auto answer = getRestoreAnswer(); answer.isNotEmpty())
            root.createNewChildElement ("RestoreAnswer")->addTextElement (answer);
        // Which program the host had selected. Hosts do restore this themselves through
        // setCurrentProgram, but not all of them and not always before setStateInformation, so it
        // rides along and the two agree either way.
        if (currentProgram != 0)
            root.createNewChildElement ("CurrentProgram")->addTextElement (juce::String (currentProgram));
        // ce.daw: the names scripts gave parameters and the controls on the spare parameters, so a
        // reopened project's automation lands on the control it was written for.
        {
            const juce::SpinLock::ScopedLockType lock (dawStateLock);
            if (dawStateJson.isNotEmpty())
                root.createNewChildElement ("DawState")->addTextElement (dawStateJson);
        }

        // S3: the whole patch, as bytes, beside the automation list.
        //
        // The APVTS is NOT the patch and was never going to be. buildParameterLayout builds one
        // parameter per entry in `exportParameters` — the controls the author chose to expose to the
        // host — and a sensible panel exposes a few dozen of a synth's several hundred. Restoring
        // only those is a patch with the other four hundred left wherever the instrument had them.
        //
        // Read from a cache the message-thread timer maintains rather than built here: the host may
        // call this from any thread, and assembling two dumps means walking the profile and running
        // the shared encoder over every parameter in it.
        //
        // What the cache holds is narrower than "the whole patch": only dumps the panel's exported
        // parameters cover completely (DumpCapturePolicy.h). The rest of a dump is not something
        // this session knows, and saving it would mean saving the profile's default byte as if it
        // were the user's sound.
        {
            const juce::SpinLock::ScopedLockType lock (capturedDumpsLock);
            if (capturedDumps.isNotEmpty())
                root.createNewChildElement ("DeviceDumps")->addTextElement (capturedDumps);
        }
       #if CONSPIRE_SCRIPTING
        if (scriptRuntimeReady.load())
        {
            juce::String stateJson, settingsJson, localJson;
            {
                const juce::SpinLock::ScopedLockType lock (scriptStateLock);
                stateJson = cachedScriptStateJson;
                settingsJson = cachedScriptSettingsJson;
                localJson = cachedScriptLocalJson;
            }
            root.createNewChildElement ("ScriptState")->addTextElement (stateJson);
            // ce.storage settings ride along separately: they are the runtime's, not any one
            // script's, so merging them into `store` would let a script overwrite another's key.
            root.createNewChildElement ("ScriptSettings")->addTextElement (settingsJson);
            // "local" scope, per machine (localSettingsForState).
            root.createNewChildElement ("ScriptLocal")->addTextElement (localJson);
        }
        // OSC learn: the port this instance listens on, so a reopened project's instances each find
        // their own again rather than taking turns on the panel's.
        if (const auto oscPort = oscPortInUse.load(); oscPort > 0)
            root.createNewChildElement ("OscPort")->addTextElement (juce::String (oscPort));
       #endif
        copyXmlToBinary (root, destData);
#else
        juce::ignoreUnused (destData);
#endif
    }

    bool lastStateLoadAccepted() const noexcept override { return stateLoadAccepted.load(); }

    void setStateInformation (const void* data, int sizeInBytes) override
    {
        stateLoadAccepted.store (false);
#if CONSPIRE_VALUE_LAYER
        auto xml = getXmlFromBinary (data, sizeInBytes);
        if (xml == nullptr) return;
        if (xml->hasTagName ("CONSPIRE_PLUGIN_STATE"))
        {
            if (auto* apvtsXml = xml->getChildByName (apvts.state.getType()))
                apvts.replaceState (juce::ValueTree::fromXml (*apvtsXml));
            if (auto* dev = xml->getChildByName ("DeviceMappings"))
                deviceService.importRoleMappings (juce::JSON::parse (dev->getAllSubText()));
            // The answer and the program are this session's, replaced wholesale — absent means
            // unanswered and program 0, not "whatever the instance had" (RestorePolicy.h, X-03).
            // Set WITHOUT sending the program: the restore push is about to run and will put the
            // whole patch back; a program change on top of it would recall a slot over the top of
            // the patch that was just restored, which is the wrong sound and the wrong order. A
            // change the host asked for before this state arrived goes with the state it preceded.
            {
                const juce::SpinLock::ScopedLockType lock (dawStateLock);
                auto* daw = xml->getChildByName ("DawState");
                pendingDawStateJson = daw != nullptr ? daw->getAllSubText() : juce::String();
                dawStateJson = pendingDawStateJson;
            }
            dawStateRestorePending.store (true);
            loadPending.store (true);
            const auto recall = ce::readSessionRecall (*xml, ce::hostProgramCount (programBank));
            setRestoreAnswer (recall.restoreAnswer);
            currentProgram = recall.program;
            programChangePending.store (false);
            juce::var dumps;
            if (auto* d = xml->getChildByName ("DeviceDumps"))
                dumps = juce::JSON::parse (d->getAllSubText());
            markSessionRestored();

            // ARM THE RESTORE PUSH — do not send here. This call can arrive before the ports are
            // open, before prepareToPlay, and on a thread with no business emitting SysEx. The
            // message-thread timer picks it up when the device says it is ready.
            //
            // Without this the whole feature was: values restored, ports reconnected, and the synth
            // left on whatever patch it happened to be on. The state was known and not transmitted,
            // which from the user's chair is the same as not having been saved.
            stageRestorePush (std::move (dumps));
           #if CONSPIRE_SCRIPTING
            {
                const juce::SpinLock::ScopedLockType lock (scriptStateLock);
                pendingScriptSettingsPresent = false;
                pendingScriptStatePresent = false;
                pendingScriptLocalPresent = false;
                if (auto* sset = xml->getChildByName ("ScriptSettings"))
                {
                    pendingScriptSettingsJson = sset->getAllSubText();
                    pendingScriptSettingsPresent = true;
                }
                if (auto* sloc = xml->getChildByName ("ScriptLocal"))
                {
                    pendingScriptLocalJson = sloc->getAllSubText();
                    pendingScriptLocalPresent = true;
                }
                if (auto* op = xml->getChildByName ("OscPort"))
                    oscPortRestored.store (op->getAllSubText().getIntValue());
                if (auto* sx = xml->getChildByName ("ScriptState"))
                {
                    pendingScriptStateJson = sx->getAllSubText();
                    pendingScriptStatePresent = true;
                }
                // Until the timer hands this to the scripts, a save writes what was just loaded,
                // not what the scripts held before. A host may save straight after loading (an
                // undo snapshot, a save as the project opens), and the restore and the refresh
                // after it wait for the message thread, which is busy while a project loads. The
                // timer applies the restore before it refreshes, so nothing older replaces these.
                // Written again as a save writes JSON, not as read: the XML reader turns the
                // "\r\n" JUCE writes into "\n", and a host may compare the two saves byte by byte.
                const auto asSaved = [] (const juce::String& json) { return juce::JSON::toString (juce::JSON::parse (json)); };
                if (pendingScriptSettingsPresent) cachedScriptSettingsJson = asSaved (pendingScriptSettingsJson);
                if (pendingScriptLocalPresent)    cachedScriptLocalJson    = asSaved (pendingScriptLocalJson);
                if (pendingScriptStatePresent)    cachedScriptStateJson    = asSaved (pendingScriptStateJson);
            }
            scriptRestorePending.store (true);
           #endif
        }
        else if (xml->hasTagName (apvts.state.getType())) // backward-compat: APVTS-only state
        {
            // A state from before recall existed answered nothing and selected nothing.
            setRestoreAnswer ({});
            currentProgram = 0;
            programChangePending.store (false);
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            loadPending.store (true);
            markSessionRestored();
        }
        else
        {
            return;
        }
        stateLoadAccepted.store (true);

        // Every parameter may have just moved, and the host has to be told to read them again. A
        // DAW reopening a project builds a FRESH instance and loads the state into it, so what it
        // read at creation was the defaults; without this it keeps showing them. JUCE's VST3
        // wrapper re-reads after setState on its own, but the CLAP wrapper only rescans on a
        // "program changed" notice — clap-validator's state-reproducibility tests failed on every
        // export until this was sent. Synchronous, and on the calling (main) thread.
        updateHostDisplay (ChangeDetails().withProgramChanged (true));
#else
        juce::ignoreUnused (data, sizeInBytes);
#endif
    }

    bool isBusesLayoutSupported (const BusesLayout&) const override { return true; }

    juce::File panelFile() const { return conspirePlayerPanelFile(); }

#if CONSPIRE_VALUE_LAYER
    juce::AudioProcessorValueTreeState& parameters() { return apvts; }
    const juce::Array<ce::PanelParameter>& parameterDescriptors() const { return panelParams; }

    // The panel UI moved a control -> drive the matching host parameter with a gesture so the DAW
    // records the automation. Called on the message thread from the editor.
    //
    // A value inside a press (beginUiGesture .. endUiGesture) is part of that one gesture. Every
    // value used to be a gesture of its own, so a drag of 200 steps was 200 gestures and a DAW
    // writing in touch or latch mode saw the knob let go 200 times.
    void setParamFromUi (const juce::String& parameterId, float value)
    {
        if (auto* p = apvts.getParameter (parameterId))
        {
            // Inside a hand's press, or a gesture a script began (ce.daw.beginGesture): one move.
            const auto inGesture = uiGestures.count (parameterId) > 0 || scriptGestures.count (parameterId) > 0
                                || pageScriptGestures.count (parameterId) > 0;
            if (! inGesture) p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            if (! inGesture) p->endChangeGesture();
            // The panel's own value: when the DAW reads it back, it is not the DAW's move.
            if (auto* raw = apvts.getRawParameterValue (parameterId)) ownValue[parameterId] = raw->load();
        }
    }

    // --- ce.daw, for the window ------------------------------------------------------------------
    std::function<void()> onDawInfoChanged;                      // the picture changed: push it
    std::function<void (const juce::var& program)> onDawProgramForPage;
    juce::var dawInfoNow() const { return dawInfoForPage(); }
    void applyDawCommandFromPage (const juce::var& command) { dawQuery (command, true); }
    /** Whether `value` is what the panel itself last set this parameter to: then it is not news. */
    bool valueIsOwn (const juce::String& parameterId, float value) const
    {
        const auto it = ownValue.find (parameterId);
        return it != ownValue.end() && it->second == value;
    }
    int spareParameterCount() const { return spareCount; }
    /** The gestures a script in the window left open end with the window. */
    void endPageScriptGestures() { endScriptGestures (true, "the window closed"); }

    void beginUiGesture (const juce::String& parameterId)
    {
        if (auto* p = apvts.getParameter (parameterId))
            if (uiGestures.insert (parameterId).second)
                p->beginChangeGesture();
    }

    void endUiGesture (const juce::String& parameterId)
    {
        if (uiGestures.erase (parameterId) > 0)
            if (auto* p = apvts.getParameter (parameterId))
                p->endChangeGesture();
    }

    /** Ends every open press: the window is closing, and a gesture left open holds the DAW's
        parameter in touch mode until the project is closed. */
    void endAllUiGestures()
    {
        for (const auto& id : std::vector<juce::String> (uiGestures.begin(), uiGestures.end()))
            endUiGesture (id);
    }

    // The processor owns the MIDI engine so it survives the editor window closing. The editor's
    // PlayerHost shares this instance (so the WebView still drives it window-open).
    conspire::device::DeviceProfileService& getDeviceService() { return deviceService; }
#endif

private:
#if CONSPIRE_VALUE_LAYER
    // Parameters the page holds a press on (beginUiGesture .. endUiGesture). Message thread only.
    std::set<juce::String> uiGestures;

    // Window-closed automation -> MIDI. While the editor is open the WebView/JS sends (and we skip,
    // to avoid double-sends); when it closes we re-send current values then stream changes.
   #if CONSPIRE_SCRIPTING
    // ce.time events, raised from this same 30Hz message-thread timer. That polling rate is the
    // honest limit: a beat at 120bpm is 500ms, so onBeat lands within a frame of it — right for
    // lighting an LED or stepping a sequencer, and NEVER to be used to time audio. Only
    // TRANSITIONS are raised, so a stopped transport is silent rather than repeating itself.
    int  lastScriptBeat = -1;
    int  lastScriptBar = -1;
    bool lastScriptPlaying = false;
    double lastScriptBpm = 0.0;

    /** Rebuild the DAW-save snapshot while the engines are safely on the message thread. */
    void refreshScriptStateCache()
    {
        if (scriptRuntime == nullptr || refreshingScriptState)
            return;

        const juce::ScopedValueSetter<bool> guard (refreshingScriptState, true);
        juce::var store (new juce::DynamicObject());
        scriptRuntime->onDawSaveState (store);

        auto stateJson = juce::JSON::toString (store);
        auto settingsJson = juce::JSON::toString (settingsToVar (scriptSettings));
        auto localJson = juce::JSON::toString (localSettingsForState());
        const juce::SpinLock::ScopedLockType lock (scriptStateLock);
        // With the window open the page's scripts are the running ones; their state stands.
        if (! pageOwnsScriptState)
            cachedScriptStateJson = std::move (stateJson);
        cachedScriptSettingsJson = std::move (settingsJson);
        cachedScriptLocalJson = std::move (localJson);
    }

    /** Apply state parsed by a host callback. The timer is the thread handoff. */
    void servicePendingScriptRestore()
    {
        if (scriptRuntime == nullptr || ! scriptRestorePending.exchange (false))
            return;

        juce::String stateJson, settingsJson, localJson;
        bool hasState = false, hasSettings = false, hasLocal = false;
        {
            const juce::SpinLock::ScopedLockType lock (scriptStateLock);
            stateJson = std::move (pendingScriptStateJson);
            settingsJson = std::move (pendingScriptSettingsJson);
            localJson = std::move (pendingScriptLocalJson);
            hasState = pendingScriptStatePresent;
            hasSettings = pendingScriptSettingsPresent;
            hasLocal = pendingScriptLocalPresent;
            pendingScriptStatePresent = false;
            pendingScriptSettingsPresent = false;
            pendingScriptLocalPresent = false;
        }

        // Settings first: a script's onDawRestoreState may well read one back.
        if (hasSettings) settingsFromVar (scriptSettings, juce::JSON::parse (settingsJson));
        if (hasLocal)    localSettingsFromState (juce::JSON::parse (localJson));
        if (hasState)
        {
            const auto state = juce::JSON::parse (stateJson);
            scriptRuntime->onDawRestoreState (state);
            // The window is open: its scripts are the ones running, so they are told as well, and
            // until they answer, the restored state is what a save would write.
            if (pageOwnsScriptState)
            {
                const juce::SpinLock::ScopedLockType lock (scriptStateLock);
                cachedScriptStateJson = stateJson;
            }
            if (onDawRestoreForPage != nullptr)
                onDawRestoreForPage (state);
        }
        refreshScriptStateCache();
    }

    void dispatchScriptTimeEvents()
    {
        if (scriptRuntime == nullptr) return;
        const auto pos = hostPosition();

        const bool playing = pos.valid && pos.playing;
        const double bpm = pos.valid && pos.hasTempo ? pos.bpm : 0.0;
        const int beatsPerBar = pos.valid && pos.hasTimeSig && pos.timeSigNumerator > 0
                                  ? pos.timeSigNumerator : 4;

        auto makePayload = [&] (int bar, int beat)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("playing", playing);
            if (bpm > 0.0) o->setProperty ("bpm", bpm);
            o->setProperty ("beats", pos.valid && pos.hasPpq ? pos.ppqPosition : 0.0);
            o->setProperty ("bar", bar);
            o->setProperty ("beat", beat);
            o->setProperty ("beatsPerBar", beatsPerBar);
            o->setProperty ("source", "host");
            return juce::var (o);
        };

        // Transport edges: started, stopped, or the tempo moved enough to matter.
        if (playing != lastScriptPlaying || std::abs (bpm - lastScriptBpm) > 0.001)
        {
            lastScriptPlaying = playing;
            lastScriptBpm = bpm;
            scriptRuntime->dispatchEvent ("onTransport", "panel", makePayload (0, 0));
        }

        if (! playing || ! pos.valid || ! pos.hasPpq)
        {
            // Stopped or position-less: forget where we were, so restarting raises the first beat
            // again instead of swallowing it as "no change".
            lastScriptBeat = -1;
            lastScriptBar = -1;
            return;
        }

        const int absoluteBeat = (int) std::floor (pos.ppqPosition);
        if (absoluteBeat == lastScriptBeat) return;
        lastScriptBeat = absoluteBeat;

        const int bar = absoluteBeat / juce::jmax (1, beatsPerBar) + 1;
        const int beat = absoluteBeat % juce::jmax (1, beatsPerBar) + 1;
        scriptRuntime->dispatchEvent ("onBeat", "panel", makePayload (bar, beat));
        if (bar != lastScriptBar)
        {
            lastScriptBar = bar;
            scriptRuntime->dispatchEvent ("onBar", "panel", makePayload (bar, beat));
        }
    }
   #endif

    void timerCallback() override
    {
        applyStagedRestore();
        servicePendingDawState();   // before any value is read, so automation lands where it was written
        const bool windowOpen = getActiveEditor() != nullptr;
        const bool loading = loadPending.exchange (false);
        juce::ignoreUnused (loading);
       #if CONSPIRE_SCRIPTING
        servicePendingScriptRestore();
        if (scriptRuntime != nullptr)
        {
            // GUI lifecycle edges: scripts keep running window-closed; these fire only on open/close.
            if (windowOpen && ! scriptWindowWasOpen)      { scriptRuntime->onPanelReady (! scriptReadyFired); scriptReadyFired = true; }
            else if (! windowOpen && scriptWindowWasOpen)
            {
               #if CONSPIRE_VALUE_LAYER
                // The page's scripts ran while the window was open; the window-shut engines carry on
                // from what they last saved, rather than from where they stopped when it opened.
                if (pageOwnsScriptState)
                {
                    pageOwnsScriptState = false;
                    scriptRuntime->onDawRestoreState (scriptDawStateForPage());
                    refreshScriptStateCache();
                }
               #endif
                scriptRuntime->onPanelClose();
                installScriptDeviceCallback();   // PlayerHost nulled it on close — reclaim
                // The window's panel may have closed the OSC port, or moved it, as it went: the
                // bindings listen again on this instance's port, and name their targets again.
                listenForOscBindings (oscPortInUse.load());
            }
            scriptWindowWasOpen = windowOpen;
            // A host can construct and destroy an editor to query it between timer ticks.
            // PlayerHost then clears the callback without an observable open/close edge.
            if (! windowOpen && ! deviceService.hasEventCallback()) installScriptDeviceCallback();
        }
        if (scriptStateDirty.exchange (false))
            refreshScriptStateCache();
        // A project's OSC port, once the scripts are up: listen there again.
        if (scriptRuntime != nullptr)
            if (const auto oscPort = oscPortRestored.exchange (0); oscPort > 0 && oscPort != oscPortInUse.load())
                listenForOscBindings (oscPort);
       #endif
        // The service's existing callback routes to the WebView while open and to the native
        // script runtime while closed. Use that same path for DAW input and device input.
        serviceHostMidiInput();
        // BEFORE the window-open early return, deliberately: a project reopened with the editor
        // showing still has a synth sitting on the wrong patch, and the restore is exactly as due
        // then as it is with the window closed. It is also the only state in which the question can
        // be asked at all.
        serviceRestorePush (windowOpen);
        serviceDumpCapture();
        serviceProgramChange();

        if (windowOpen) { wasWindowOpen = true; return; }
        if (wasWindowOpen)
        {
            // Just closed. While it was open the panel sent every change itself, so the synth already
            // has what the parameters hold: take them as sent. Clearing the cache here resent every
            // parameter on close, which pushed a reopened project at the synth after the user had
            // answered "Not now" or "Never" — the restore decision is the only thing that may do that.
            rebaselineSentMidi();
           #if CONSPIRE_SCRIPTING
            // The window's scripts heard what moved while it was open; the window-shut ones take the
            // values as they are now, rather than hearing them again as the DAW's.
            for (const auto& desc : panelParams)
                if (auto* raw = apvts.getRawParameterValue (desc.id))
                {
                    lastScriptValue[desc.id] = raw->load();
                    if (desc.path.isNotEmpty()) scriptValues.setValue (desc.path, raw->load());
                }
            for (int slot = 1; slot <= spareCount; ++slot)
                if (auto* spare = spareParameter (slot)) lastSpareValue[slot] = spare->position();
           #endif
            wasWindowOpen = false;
        }
        for (const auto& desc : panelParams)
        {
            // A raw-MIDI-bound control has no deviceParameterId and still has something to send.
            // Skipping it here is what made every CC / NRPN / aftertouch binding automate in the DAW
            // and reach the synth only while the window was open.
            if (desc.deviceParameterId.isEmpty() && ! desc.hasMidiControl) continue;
            if (auto* raw = apvts.getRawParameterValue (desc.id))
            {
                const float v = raw->load();
                auto it = lastSentMidi.find (desc.id);
                if (it == lastSentMidi.end() || it->second != v)
                {
                    lastSentMidi[desc.id] = v;
                    sendParamMidi (desc, v);
                }
            }
        }
       #if CONSPIRE_SCRIPTING
        // ce.anim, from the same message-thread timer as everything else. The engine lives in
        // ScriptRuntime so ONE list exists; this only hands it the clock. 30Hz means a 300ms ramp
        // gets ~9 steps, which is right for a value and would be wrong for audio — nothing here
        // touches the audio thread.
        if (scriptRuntime != nullptr)
            scriptRuntime->tickAnimations ((double) juce::Time::getMillisecondCounterHiRes());
        dispatchScriptTimeEvents();
        // Window-closed value events: when a parameter changes, update the mirror and raise the value
        // events the window raises, with origin() saying who moved it: "host" for the DAW, which
        // also raises automationIn, and "load" for a project's values arriving. The panel's own
        // change (a script's set(), a hand while the window was open) is not news, and used to come
        // back here as if the DAW had made it. Change-detected, so once per move, not every tick.
        if (scriptRuntime != nullptr)
        {
            for (const auto& desc : panelParams)
            {
                if (desc.path.isEmpty()) continue;
                auto* raw = apvts.getRawParameterValue (desc.id);
                if (raw == nullptr) continue;
                const float v = raw->load();
                const auto it = lastScriptValue.find (desc.id);
                if (it != lastScriptValue.end() && it->second == v) continue;
                lastScriptValue[desc.id] = v;
                scriptValues.setValue (desc.path, v);
                if (! loading && valueIsOwn (desc.id, v)) continue;
                followSpare (desc.path);
                dispatchValueEvents (desc.path, juce::var (v), loading ? "load" : "host", desc.id);
            }
            for (int slot = 1; slot <= spareCount; ++slot)
            {
                auto* spare = spareParameter (slot);
                if (spare == nullptr) continue;
                const float v = spare->position();
                const auto it = lastSpareValue.find (slot);
                if (it != lastSpareValue.end() && it->second == v) continue;
                lastSpareValue[slot] = v;
                if (! loading && valueIsOwn (spare->paramID, v)) continue;
                spareMovedByHost (slot, v, loading ? "load" : "host");
            }
        }
       #endif
    }

    // --- ce.daw (docs/design/ce-daw-module.md) ---------------------------------------------------
    //
    // What a script sees of the DAW, and the changes it may make to what the DAW sees. Everything
    // here is the message thread's except what the host reads from its own threads: the names
    // (the parameters hold them behind a lock of their own), and the saved picture of names and
    // assignments (dawStateJson, behind dawStateLock).

    std::atomic<double> hostSampleRate { 0.0 };
    std::atomic<int> hostBlockSize { 0 };
    int spareCount = 0;
    std::map<juce::String, float> ownValue;          // id -> the value the panel itself last set it to
    std::set<juce::String> scriptGestures;           // ids a window-shut script holds a gesture on
    std::set<juce::String> pageScriptGestures;       // ids a script in the window holds one on
    std::map<juce::String, juce::String> dawNames;   // id -> the name a script gave it
    struct SpareAssignment { juce::String path, name; ce::SpareDisplay display; };
    std::map<int, SpareAssignment> spareAssignments; // slot -> the control on it
    std::map<int, float> lastSpareValue;
    juce::SpinLock dawStateLock;
    juce::String dawStateJson;                       // names and assignments as a save writes them
    juce::String pendingDawStateJson;                // as a load read them, until the timer applies them
    std::atomic<bool> dawStateRestorePending { false };
    std::atomic<bool> loadPending { false };         // a project's values are arriving: origin "load"

    static juce::String controlPath (const juce::String& path)
    {
        return path.containsChar ('.') ? path : path + ".value";
    }

    static juce::String controlNameOf (const juce::String& path)
    {
        return path.upToFirstOccurrenceOf (".", false, false);
    }

    const ce::PanelParameter* descForPath (const juce::String& path) const
    {
        const auto wanted = controlPath (path);
        for (const auto& desc : panelParams)
            if (desc.path == wanted) return &desc;
        return nullptr;
    }

    ce::SpareParameter* spareParameter (int slot) const
    {
        return dynamic_cast<ce::SpareParameter*> (apvts.getParameter ("spare" + juce::String (slot)));
    }

    /** "vst3", "clap", "lv2", "au" or "standalone". The CLAP wrapper leaves JUCE's wrapper type
        undefined (clap-juce-extensions' README says so), and is the only one here that does. */
    juce::String pluginFormat() const
    {
        switch (wrapperType)
        {
            case wrapperType_VST3:        return "vst3";
            case wrapperType_LV2:         return "lv2";
            case wrapperType_AudioUnit:
            case wrapperType_AudioUnitv3: return "au";
            case wrapperType_Standalone:  return "standalone";
            case wrapperType_Undefined:   return "clap";
            default:                      return "other";
        }
    }

    juce::var dawHostInfo() const
    {
        auto* o = new juce::DynamicObject();
        const juce::String name (juce::PluginHostType().getHostDescription());
        o->setProperty ("name", name.isEmpty() ? juce::String ("Unknown") : name);
        o->setProperty ("format", pluginFormat());
        if (const auto rate = hostSampleRate.load(); rate > 0.0) o->setProperty ("sampleRate", rate);
        if (const auto block = hostBlockSize.load(); block > 0) o->setProperty ("blockSize", block);
        o->setProperty ("editorOpen", getActiveEditor() != nullptr);
        return juce::var (o);
    }

    juce::var dawParameterEntry (const ce::PanelParameter& desc) const
    {
        auto* o = new juce::DynamicObject();
        auto* parameter = apvts.getParameter (desc.id);
        o->setProperty ("id", desc.id);
        o->setProperty ("name", parameter != nullptr ? parameter->getName (1024) : desc.label);
        o->setProperty ("path", desc.path);
        o->setProperty ("control", controlNameOf (desc.path));
        o->setProperty ("min", desc.min);
        o->setProperty ("max", desc.max);
        o->setProperty ("default", desc.defaultValue);
        o->setProperty ("unit", desc.unit);
        o->setProperty ("kind", desc.valueKind);
        if (desc.valueKind == "choice")
        {
            juce::Array<juce::var> choices;
            for (const auto& c : desc.choiceLabels) choices.add (c);
            o->setProperty ("choices", choices);
        }
        if (desc.group.isNotEmpty()) o->setProperty ("group", desc.group);
        // The value as get() gives it, in the control's own terms; the parameter's when no script
        // model is built in.
       #if CONSPIRE_SCRIPTING
        if (const auto value = scriptValues.getValue (desc.path); ! value.isVoid()) o->setProperty ("value", value);
        else
       #endif
        if (auto* raw = apvts.getRawParameterValue (desc.id)) o->setProperty ("value", raw->load());
        return juce::var (o);
    }

    juce::var dawSpareEntry (int slot) const
    {
        auto* o = new juce::DynamicObject();
        auto* spare = spareParameter (slot);
        o->setProperty ("id", "spare" + juce::String (slot));
        o->setProperty ("name", spare != nullptr ? spare->getName (1024) : "Spare " + juce::String (slot));
        o->setProperty ("slot", slot);
        const auto it = spareAssignments.find (slot);
        const auto raw = spare != nullptr ? spare->position() : 0.0f;
        if (it == spareAssignments.end())
        {
            o->setProperty ("min", 0.0); o->setProperty ("max", 1.0); o->setProperty ("default", 0.0);
            o->setProperty ("unit", ""); o->setProperty ("kind", "float"); o->setProperty ("value", raw);
            return juce::var (o);
        }
        const auto& d = it->second.display;
        o->setProperty ("path", it->second.path);
        o->setProperty ("control", controlNameOf (it->second.path));
        o->setProperty ("min", d.min); o->setProperty ("max", d.max); o->setProperty ("default", d.min);
        o->setProperty ("unit", d.unit);
        o->setProperty ("kind", d.choices.isEmpty() ? "float" : "choice");
        if (! d.choices.isEmpty())
        {
            juce::Array<juce::var> choices;
            for (const auto& c : d.choices) choices.add (c);
            o->setProperty ("choices", choices);
        }
        o->setProperty ("value", ce::SpareParameter::controlValueAt (d, raw));
        return juce::var (o);
    }

    juce::var dawParameterList() const
    {
        juce::Array<juce::var> list;
        for (const auto& desc : panelParams) list.add (dawParameterEntry (desc));
        for (int slot = 1; slot <= spareCount; ++slot) list.add (dawSpareEntry (slot));
        return list;
    }

    juce::var dawProgramInfo() const
    {
        const auto* program = ce::programForIndex (programBank, currentProgram);
        if (program == nullptr) return {};
        auto* o = new juce::DynamicObject();
        o->setProperty ("index", currentProgram);
        o->setProperty ("number", currentProgram + 1);
        o->setProperty ("name", program->name);
        o->setProperty ("count", programBank.size());
        return juce::var (o);
    }

    juce::var dawProgramList() const
    {
        juce::Array<juce::var> list;
        for (int i = 0; i < programBank.size(); ++i)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("index", i);
            o->setProperty ("number", i + 1);
            o->setProperty ("name", programBank.programs.getReference (i).name);
            list.add (juce::var (o));
        }
        return list;
    }

    /** Everything the window's ce.daw reads, in one push (PlayerHost::pushDawInfo). */
    juce::var dawInfoForPage() const
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("host", dawHostInfo());
        o->setProperty ("parameters", dawParameterList());
        o->setProperty ("program", dawProgramInfo());
        o->setProperty ("programs", dawProgramList());
        o->setProperty ("spares", spareCount);
        return juce::var (o);
    }

    void dawInfoChanged()
    {
        if (onDawInfoChanged != nullptr) onDawInfoChanged();
    }

    bool dawBeginGesture (const juce::String& path, bool page)
    {
        const auto* desc = descForPath (path);
        if (desc == nullptr) return false;
        auto* parameter = apvts.getParameter (desc->id);
        if (parameter == nullptr || scriptGestures.count (desc->id) > 0 || pageScriptGestures.count (desc->id) > 0)
            return false;
        (page ? pageScriptGestures : scriptGestures).insert (desc->id);
        // A hand already holding it holds the DAW's gesture: the script's joins it rather than
        // beginning a second one inside it.
        if (uiGestures.count (desc->id) == 0) parameter->beginChangeGesture();
        return true;
    }

    bool dawEndGesture (const juce::String& path, bool page)
    {
        const auto* desc = descForPath (path);
        if (desc == nullptr) return false;
        if ((page ? pageScriptGestures : scriptGestures).erase (desc->id) == 0) return false;
        if (uiGestures.count (desc->id) == 0)
            if (auto* parameter = apvts.getParameter (desc->id))
                parameter->endChangeGesture();
        return true;
    }

    /** Every gesture a script left open is closed: its scripts are going, or its window is. */
    void endScriptGestures (bool page, const juce::String& why)
    {
        auto& open = page ? pageScriptGestures : scriptGestures;
        for (const auto& id : std::vector<juce::String> (open.begin(), open.end()))
        {
            open.erase (id);
            if (uiGestures.count (id) == 0)
                if (auto* parameter = apvts.getParameter (id))
                    parameter->endChangeGesture();
            scriptLogLine ("[ce.daw] the gesture on \"" + id + "\" was still open when " + why + ", so it was ended.");
        }
    }

    bool dawRename (const juce::String& path, const juce::String& name)
    {
        const auto* desc = descForPath (path);
        if (desc == nullptr) return false;
        if (! ce::renameParameter (apvts.getParameter (desc->id), name)) return false;
        if (name.isEmpty()) dawNames.erase (desc->id); else dawNames[desc->id] = name;
        saveDawState();
        updateHostDisplay (ChangeDetails().withParameterInfoChanged (true));
        dawInfoChanged();
        return true;
    }

    /** How the control at `path` is shown on a spare: the exported parameter's range and texts
        when it is one, else its own range. False for a control with nothing to show. */
    bool spareDisplayFor (const juce::String& path, ce::SpareDisplay& d) const
    {
        d = {};
        if (const auto* desc = descForPath (path))
        {
            d.assigned = true; d.min = desc->min; d.max = desc->max; d.unit = desc->unit;
            if (desc->valueKind == "choice") d.choices = desc->choiceLabels;
            return true;
        }
       #if CONSPIRE_SCRIPTING
        const auto control = scriptValues.controlByName (controlNameOf (path));
        double lo = 0.0, hi = 0.0;
        if (! control.isObject() || ! conspire::PanelValueModel::rangeOf (control, lo, hi)) return false;
        d.assigned = true; d.min = (float) lo; d.max = (float) hi;
        const auto behavior = conspire::PanelValueModel::readChildValue (control, "Behavior");
        const auto unit = behavior.getProperty ("unit", juce::var());
        if (unit.isString()) d.unit = unit.toString();
        return true;
       #else
        return false;
       #endif
    }

    /** Put `path` on spare `slot` (empty empties it). `display` is the window's reading of the
        control when the window asked; the window-shut engines leave it void and it is worked out
        here. */
    bool dawAssign (int slot, const juce::String& pathIn, const juce::String& name, const juce::var& display)
    {
        auto* spare = spareParameter (slot);
        if (spare == nullptr) return false;
        if (pathIn.isEmpty())
        {
            spareAssignments.erase (slot);
            spare->setDisplay ({});
            spare->setNameOverride ({});
        }
        else
        {
            const auto path = controlPath (pathIn);
            ce::SpareDisplay d;
            if (auto* given = display.getDynamicObject())
            {
                d.assigned = true;
                d.min = (float) (double) given->getProperty ("min");
                d.max = (float) (double) given->getProperty ("max");
                d.unit = given->getProperty ("unit").toString();
                if (auto* choices = given->getProperty ("choices").getArray())
                    for (const auto& c : *choices) d.choices.add (c.toString());
                if (d.max <= d.min) return false;
            }
            else if (! spareDisplayFor (path, d)) return false;
            // A control is on one slot at a time: assigning it again moves it.
            for (auto it = spareAssignments.begin(); it != spareAssignments.end();)
            {
                if (it->first != slot && it->second.path == path)
                {
                    if (auto* other = spareParameter (it->first)) { other->setDisplay ({}); other->setNameOverride ({}); }
                    it = spareAssignments.erase (it);
                }
                else ++it;
            }
            spareAssignments[slot] = { path, name, d };
            spare->setDisplay (d);
            spare->setNameOverride (name.isNotEmpty() ? name : controlNameOf (path));
            followSpare (path);
        }
        saveDawState();
        updateHostDisplay (ChangeDetails().withParameterInfoChanged (true));
        dawInfoChanged();
        return true;
    }

    /** The control on a spare moved, not by the spare: the spare follows, so the DAW shows it. */
    void followSpare (const juce::String& pathIn)
    {
       #if CONSPIRE_SCRIPTING
        const auto path = controlPath (pathIn);
        for (const auto& [slot, a] : spareAssignments)
        {
            if (a.path != path) continue;
            auto* spare = spareParameter (slot);
            if (spare == nullptr || a.display.max <= a.display.min) continue;
            const auto value = scriptValues.getValue (path);
            if (value.isVoid()) continue;
            const auto at = juce::jlimit (0.0f, 1.0f, ((float) (double) value - a.display.min) / (a.display.max - a.display.min));
            if (std::abs (spare->position() - at) < 1.0e-6f) continue;
            spare->setValueNotifyingHost (at);
            ownValue[spare->paramID] = spare->position();
            lastSpareValue[slot] = spare->position();
        }
       #else
        juce::ignoreUnused (pathIn);
       #endif
    }

    bool dawMarkChanged()
    {
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
       #if CONSPIRE_SCRIPTING
        scriptStateDirty.store (true);   // onDawSaveState on the next tick, ready when the DAW asks
       #endif
        return true;
    }

    /** One ce.daw question or change, from a window-shut script ("daw" device query) or from the
        window's (`page`). */
    juce::var dawQuery (const juce::var& q, bool page)
    {
        const auto op = q.getProperty ("op", "").toString();
        const auto path = q.getProperty ("path", "").toString();
        if (op == "host") return dawHostInfo();
        if (op == "parameters") return dawParameterList();
        if (op == "program") return dawProgramInfo();
        if (op == "programs") return dawProgramList();
        if (op == "beginGesture") return dawBeginGesture (path, page);
        if (op == "endGesture") return dawEndGesture (path, page);
        if (op == "rename") return dawRename (path, q.getProperty ("name", "").toString());
        if (op == "assign")
            return dawAssign ((int) q.getProperty ("slot", 0), path, q.getProperty ("name", "").toString(),
                              q.getProperty ("display", juce::var()));
        if (op == "markChanged") return dawMarkChanged();
        return {};
    }

    /** The names and assignments as a save writes them. Rebuilt on the message thread after each
        change; getStateInformation, on any thread, takes the text. */
    void saveDawState()
    {
        auto* names = new juce::DynamicObject();
        for (const auto& [id, name] : dawNames) names->setProperty (id, name);
        juce::Array<juce::var> spares;
        for (const auto& [slot, a] : spareAssignments)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("slot", slot);
            o->setProperty ("path", a.path);
            if (a.name.isNotEmpty()) o->setProperty ("name", a.name);
            o->setProperty ("min", a.display.min);
            o->setProperty ("max", a.display.max);
            if (a.display.unit.isNotEmpty()) o->setProperty ("unit", a.display.unit);
            if (! a.display.choices.isEmpty())
            {
                juce::Array<juce::var> choices;
                for (const auto& c : a.display.choices) choices.add (c);
                o->setProperty ("choices", choices);
            }
            spares.add (juce::var (o));
        }
        juce::String json;
        if (! dawNames.empty() || ! spares.isEmpty())
        {
            auto* state = new juce::DynamicObject();
            state->setProperty ("names", juce::var (names));
            state->setProperty ("spares", spares);
            json = juce::JSON::toString (juce::var (state), true);
        }
        else delete names;
        const juce::SpinLock::ScopedLockType lock (dawStateLock);
        dawStateJson = json;
    }

    /** A project's names and assignments, on the message thread, before any of its automation is
        read: the timer applies them first on the tick after the load. */
    void servicePendingDawState()
    {
        if (! dawStateRestorePending.exchange (false)) return;
        juce::String json;
        {
            const juce::SpinLock::ScopedLockType lock (dawStateLock);
            json = pendingDawStateJson;
        }
        for (const auto& [id, name] : dawNames) ce::renameParameter (apvts.getParameter (id), {});
        dawNames.clear();
        for (const auto& [slot, a] : spareAssignments)
            if (auto* spare = spareParameter (slot)) { spare->setDisplay ({}); spare->setNameOverride ({}); }
        spareAssignments.clear();
        const auto state = juce::JSON::parse (json);
        if (auto* names = state.getProperty ("names", juce::var()).getDynamicObject())
            for (const auto& entry : names->getProperties())
                if (ce::renameParameter (apvts.getParameter (entry.name.toString()), entry.value.toString()))
                    dawNames[entry.name.toString()] = entry.value.toString();
        if (auto* spares = state.getProperty ("spares", juce::var()).getArray())
            for (const auto& s : *spares)
            {
                // Not dawAssign's followSpare: the spare's value is the project's, restored with it.
                const auto slot = (int) s.getProperty ("slot", 0);
                auto* spare = spareParameter (slot);
                if (spare == nullptr) continue;
                ce::SpareDisplay d;
                d.assigned = true;
                d.min = (float) (double) s.getProperty ("min", 0.0);
                d.max = (float) (double) s.getProperty ("max", 1.0);
                d.unit = s.getProperty ("unit", "").toString();
                if (auto* choices = s.getProperty ("choices", juce::var()).getArray())
                    for (const auto& c : *choices) d.choices.add (c.toString());
                if (d.max <= d.min) continue;
                const auto name = s.getProperty ("name", "").toString();
                const auto path = s.getProperty ("path", "").toString();
                spareAssignments[slot] = { path, name, d };
                spare->setDisplay (d);
                spare->setNameOverride (name.isNotEmpty() ? name : controlNameOf (path));
                lastSpareValue[slot] = spare->position();
            }
        saveDawState();
        updateHostDisplay (ChangeDetails().withParameterInfoChanged (true));
        dawInfoChanged();
    }

   #if CONSPIRE_SCRIPTING
    /** The value events for a control a change reached, as the window raises them, with origin()
        saying who made it; and automationIn when it was the DAW. */
    void dispatchValueEvents (const juce::String& path, const juce::var& value, const juce::String& origin,
                              const juce::String& parameterId)
    {
        if (scriptRuntime == nullptr) return;
        if (origin != "osc") oscFollowBinding (path, value);   // a tablet following the control sees it move
        OriginScope scope (scriptOrigin, origin);
        const auto control = controlNameOf (path);
        scriptRuntime->dispatchEvent ("onValueChange", control, value);
        auto* changed = new juce::DynamicObject();
        changed->setProperty ("target", control);
        changed->setProperty ("value", value);
        scriptRuntime->dispatchEvent ("onControlChanged", "", juce::var (changed));
        scriptRuntime->dispatchEvent ("onValueChanged", control, value);
        if (origin != "host") return;
        auto* move = new juce::DynamicObject();
        move->setProperty ("control", control);
        move->setProperty ("path", path);
        move->setProperty ("value", value);
        move->setProperty ("id", parameterId);
        scriptRuntime->dispatchEvent ("onAutomationIn", "", juce::var (move));
    }

    /** The DAW moved a spare: its control moves, and the control's own parameter with it. */
    void spareMovedByHost (int slot, float at, const juce::String& origin)
    {
        const auto it = spareAssignments.find (slot);
        if (it == spareAssignments.end()) return;
        const auto& a = it->second;
        const auto value = ce::SpareParameter::controlValueAt (a.display, at);
        scriptValues.setValue (a.path, value);
        const auto bound = scriptBoundParamByPath.find (a.path);
        if (bound != scriptBoundParamByPath.end())
            if (auto* parameter = apvts.getParameter (bound->second))
            {
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
                if (auto* raw = apvts.getRawParameterValue (bound->second))
                {
                    ownValue[bound->second] = raw->load();
                    lastScriptValue[bound->second] = raw->load();
                }
            }
        dispatchValueEvents (a.path, value, origin, "spare" + juce::String (slot));
    }

    // --- OSC learn with the window shut (docs/design/ce-osc-module.md, "Panel side") ---------------
    //
    // The same as the panel view does with the window open (panelRuntime.js, oscBindingsHeard): a
    // control with an oscControl binding takes the value of a message to its address, and sends its
    // value back when anything else moves it. Read once from the panel; the port is the instance's own,
    // kept with the project, so two instances in one project do not take turns on one port.
    struct OscBinding
    {
        juce::String name, path, address, sendTo;
        int valueIndex = 1;
        double min = 0.0, max = 1.0;
        bool sendBack = true;
    };
    std::vector<OscBinding> oscBindings;
    std::map<juce::String, juce::var> oscLastSender;   // control name -> { host, port }
    int oscPanelPort = 8000;
    bool oscPanelNetwork = false;

    void readOscBindings()
    {
        oscBindings.clear();
        const auto settings = scriptValues.panel().getProperty ("osc", juce::var());
        const auto port = (int) settings.getProperty ("port", 8000);
        oscPanelPort = port >= 1024 && port <= 65535 ? port : 8000;
        oscPanelNetwork = (bool) settings.getProperty ("network", false);
        scriptValues.eachControl ([this] (const juce::var& control)
        {
            const auto bindings = conspire::PanelValueModel::readChildValue (control, "DeviceBindings");
            if (! (bool) bindings.getProperty ("enabled", true)) return;
            const auto core = conspire::PanelValueModel::readChildValue (control, "Core");
            auto name = core.getProperty ("name", juce::var()).toString();
            if (name.isEmpty()) name = core.getProperty ("id", "").toString();
            if (auto* list = bindings.getProperty ("bindings", juce::var()).getArray())
                for (const auto& b : *list)
                {
                    const auto address = b.getProperty ("address", "").toString();
                    if (b.getProperty ("kind", "").toString() != "oscControl" || ! address.startsWithChar ('/')) continue;
                    OscBinding o;
                    o.name = name;
                    o.path = name + ".value";
                    o.address = address;
                    o.sendTo = b.getProperty ("sendTo", "").toString().trim();
                    o.valueIndex = juce::jmax (1, (int) b.getProperty ("valueIndex", 1));
                    o.min = (double) b.getProperty ("min", 0.0);
                    o.max = (double) b.getProperty ("max", 1.0);
                    o.sendBack = (bool) b.getProperty ("sendBack", true);
                    oscBindings.push_back (o);
                }
        });
    }
    std::atomic<int> oscPortInUse { 0 };      // what a save writes: this instance's port
    std::atomic<int> oscPortRestored { 0 };   // what a load read, until the timer listens on it

    /** Open the panel's port for its bindings, and name its targets. `wanted` 0: the panel's port. */
    void listenForOscBindings (int wanted = 0)
    {
        if (oscBindings.empty()) return;
        auto* q = new juce::DynamicObject();
        q->setProperty ("op", "listen");
        q->setProperty ("port", wanted > 0 ? wanted : oscPanelPort);
        q->setProperty ("network", oscPanelNetwork);
        q->setProperty ("nextFree", true);
        q->setProperty ("panel", oscPanelKey());
        const auto answer = deviceService.oscCommand (juce::var (q));
        if ((bool) answer.getProperty ("ok", false) && answer.hasProperty ("port"))
            oscPortInUse.store ((int) answer.getProperty ("port", 0));
        else if (answer.getProperty ("why", "").toString().isNotEmpty())
            scriptLogLine ("[osc] the panel's OSC bindings are not listening: " + answer.getProperty ("why", "").toString());
        const auto targets = scriptValues.panel().getProperty ("osc", juce::var()).getProperty ("targets", "").toString();
        for (const auto& line : juce::StringArray::fromLines (targets))
        {
            const auto name = line.upToFirstOccurrenceOf ("=", false, false).trim();
            const auto where = line.fromFirstOccurrenceOf ("=", false, false).trim();
            const auto colon = where.lastIndexOfChar (':');
            if (name.isEmpty() || colon <= 0) continue;
            auto* t = new juce::DynamicObject();
            t->setProperty ("op", "target");
            t->setProperty ("name", name);
            t->setProperty ("host", where.substring (0, colon));
            t->setProperty ("port", where.substring (colon + 1).getIntValue());
            t->setProperty ("panel", oscPanelKey());
            deviceService.oscCommand (juce::var (t));
        }
    }

    /** A message for the bindings, with the window shut: each control whose address matches takes the
        value, as a hand's move would reach the DAW and the synth, with origin() giving "osc". */
    void oscBindingHeard (const juce::var& message)
    {
        const auto address = message.getProperty ("address", "").toString();
        const auto* args = message.getProperty ("args", juce::var()).getArray();
        if (args == nullptr) return;
        for (const auto& b : oscBindings)
        {
            if (! conspire::osc::addressMatches (b.address, address)) continue;
            if (b.valueIndex - 1 >= args->size()) continue;
            const auto& v = args->getReference (b.valueIndex - 1);
            double x = 0.0;
            if (v.isBool()) x = (bool) v ? 1.0 : 0.0;
            else if (v.isInt() || v.isInt64() || v.isDouble()) x = (double) v;
            else continue;
            const auto t = b.max == b.min ? 0.0 : juce::jlimit (0.0, 1.0, (x - b.min) / (b.max - b.min));
            const auto control = scriptValues.controlByName (b.name);
            double lo = 0.0, hi = 0.0;
            if (! conspire::PanelValueModel::rangeOf (control, lo, hi)) continue;
            oscLastSender[b.name] = message.getProperty ("from", juce::var());
            const auto value = lo + t * (hi - lo);
            scriptValues.setValue (b.path, value);
            if (const auto bound = scriptBoundParamByPath.find (b.path); bound != scriptBoundParamByPath.end())
            {
                setParamFromUi (bound->second, (float) value);   // the DAW records it; the next tick sends its MIDI
                if (auto* raw = apvts.getRawParameterValue (bound->second)) lastScriptValue[bound->second] = raw->load();
            }
            followSpare (b.path);
            dispatchValueEvents (b.path, juce::var (value), "osc", {});
        }
    }

    /** A control with an OSC binding moved, not by OSC: its value goes back to the address. */
    void oscFollowBinding (const juce::String& pathIn, const juce::var& valueIn)
    {
        if (oscBindings.empty() || ! (valueIn.isInt() || valueIn.isInt64() || valueIn.isDouble() || valueIn.isBool())) return;
        const auto path = controlPath (pathIn);
        for (const auto& b : oscBindings)
        {
            if (b.path != path || ! b.sendBack) continue;
            double lo = 0.0, hi = 0.0;
            if (! conspire::PanelValueModel::rangeOf (scriptValues.controlByName (b.name), lo, hi)) continue;
            const auto t = juce::jlimit (0.0, 1.0, ((double) valueIn - lo) / (hi - lo));
            const juce::var to = b.sendTo.isNotEmpty() ? juce::var (b.sendTo) : oscLastSender[b.name];
            if (to.isVoid()) continue;   // nobody has sent to it yet, and no target is named
            auto* q = new juce::DynamicObject();
            q->setProperty ("op", "send");
            q->setProperty ("to", to);
            q->setProperty ("address", b.address.removeCharacters ("*?[]{}"));
            q->setProperty ("args", juce::Array<juce::var> { b.min + t * (b.max - b.min) });
            q->setProperty ("types", "f");
            q->setProperty ("panel", oscPanelKey());
            deviceService.oscCommand (juce::var (q));
        }
    }
   #endif

    ce::HostMidiInputQueue hostMidiInput;
    juce::MemoryBlock hostMidiMessage;

    void serviceHostMidiInput()
    {
        // Bound work per timer tick when a host floods the bus; overflow is observable in
        // the existing player log instead of blocking its audio callback.
        for (int count = 0; count < 1024 && hostMidiInput.pop (hostMidiMessage); ++count)
        {
            auto* payload = new juce::DynamicObject();
            payload->setProperty ("deviceRole", "mainSynth");
            payload->setProperty ("origin", "hostInput");
            payload->setProperty ("hex", juce::String::toHexString (
                hostMidiMessage.getData(), static_cast<int> (hostMidiMessage.getSize()), 1));
            deviceService.ingestIncomingMidiMessage (juce::var (payload));
        }
        if (const auto dropped = hostMidiInput.takeDroppedCount(); dropped != 0)
            scriptLogLine ("Host MIDI input queue full: " + juce::String (dropped) + " messages dropped");
    }

    // --- Total Recall S2: pushing a restored patch back at the hardware --------------------------
    //
    // The rules are in RestorePolicy.h and are a pure function, so every ordering they encode is
    // driven by RestorePolicyTests on any machine. What is here is the wiring: arming the flag,
    // asking the service whether the device is ready, raising the question, and doing the send.

    /** Take every parameter's current value as already on the synth. Sends nothing. */
    void rebaselineSentMidi()
    {
        lastSentMidi.clear();
        for (const auto& desc : panelParams)
            if (auto* raw = apvts.getRawParameterValue (desc.id))
                lastSentMidi[desc.id] = raw->load();
    }

    /** Saved state arrived: this is a reopened project, not a new instance. Any thread. */
    void markSessionRestored()
    {
        sessionRestored.store (true);
        sessionRestoreCount.fetch_add (1);
    }

    /** Called from setStateInformation, on whatever thread the host calls it from. Never sends —
        see the comment there for why — and touches nothing the timer owns: it stages the restore,
        and applyStagedRestore arms it on the message thread.

        It used to arm it here, and that wrote lastSentMidi from the host's thread while the timer
        read and wrote it on the message thread. Most hosts call this on the message thread, so the
        two never met. An LV2 on Linux runs a message thread of its own inside the plug-in while the
        host restores from its own thread, and pluginval met them: a SIGSEGV inside the map's
        comparator, in two LV2 runs of ten on a loaded machine. */
    void stageRestorePush (juce::var dumps)
    {
        // Treat the restored snapshot as the baseline until the restore policy decides what may
        // be sent. Otherwise the ordinary automation loop sees an empty cache on its first tick
        // and pushes every parameter even when the policy is Never or still waiting for an answer.
        // Taken here, from the values this call just restored (the raw parameters are atomics), so
        // it is the same snapshot it always was however late the timer picks it up.
        StagedRestore staged;
        for (const auto& desc : panelParams)
            if (auto* raw = apvts.getRawParameterValue (desc.id))
                staged.baseline[desc.id] = raw->load();
        staged.dumps = std::move (dumps);
        staged.armedAtMs = juce::Time::getMillisecondCounterHiRes();
        {
            const juce::SpinLock::ScopedLockType lock (stagedRestoreLock);
            stagedRestore = std::move (staged);
        }
        restoreStaged.store (true);
    }

    /** On the message thread, first thing on every tick: arm a restore setStateInformation staged,
        before anything below can read lastSentMidi or the restore flags. */
    void applyStagedRestore()
    {
        if (! restoreStaged.exchange (false)) return;
        std::optional<StagedRestore> staged;
        {
            const juce::SpinLock::ScopedLockType lock (stagedRestoreLock);
            staged.swap (stagedRestore);
        }
        if (! staged.has_value()) return;
        lastSentMidi = std::move (staged->baseline);
        restoredDumps = std::move (staged->dumps);
        restorePending = true;
        restorePromptSent = false;
        restoreArmedAtMs = staged->armedAtMs;
    }

    /** The user's answer is written by setStateInformation (the host's thread) and the editor, and
        read by getStateInformation (any thread) and the timer, so it lives behind a lock. */
    juce::String getRestoreAnswer() const
    {
        const juce::SpinLock::ScopedLockType lock (restoreAnswerLock);
        return restoreAnswer;
    }
    void setRestoreAnswer (const juce::String& answer)
    {
        const juce::SpinLock::ScopedLockType lock (restoreAnswerLock);
        restoreAnswer = answer;
    }

    /** Is any role this panel actually binds reporting `ready`? */
    bool anyBoundDeviceReady() const
    {
        const auto session = deviceService.getSessionState();
        auto* sessionObj = session.getDynamicObject();
        if (sessionObj == nullptr) return false;

        juce::StringArray roles;
        for (const auto& desc : panelParams)
            if (desc.deviceParameterId.isNotEmpty())
                roles.addIfNotAlreadyThere (desc.deviceRole.isNotEmpty() ? desc.deviceRole : juce::String ("mainSynth"));

        // A panel of purely raw-MIDI bindings names no role. Those go out on the plugin's MIDI bus
        // rather than through a profile, so there is no port to be ready — the host is the route,
        // and it is there.
        if (roles.isEmpty()) return true;

        for (const auto& role : roles)
        {
            auto* record = sessionObj->getProperty (role).getDynamicObject();
            if (record != nullptr && record->getProperty ("state").toString() == "ready")
                return true;
        }
        return false;
    }

    /** Anything at all to push? A panel that binds nothing must not raise a question about it. */
    bool hasRestorableParameters() const
    {
        for (const auto& desc : panelParams)
            if (desc.deviceParameterId.isNotEmpty() || desc.hasMidiControl)
                return true;
        return false;
    }

    /**
     * Keep the captured-dump cache roughly current, cheaply.
     *
     * Every four seconds, and only when the patch has actually moved. A dump is a walk over the
     * whole profile, and a knob being dragged would otherwise rebuild it thirty times a second for
     * a save that may never come. Four seconds of staleness costs at most the last few knob moves
     * before a save, and the APVTS values — which restore after the dump — carry those anyway.
     */
    void serviceDumpCapture()
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (now - dumpsLastCapturedMs < 4000.0) return;

        // Cheap change detection off the same map the send loop keeps. An unchanged patch is the
        // common case — a project sitting open — and it must cost nothing. The first build always
        // runs; that is a flag rather than `capturedDumps.isEmpty()`, because a panel that covers no
        // dump completely legitimately captures nothing, and that must not mean walking the whole
        // profile again every four seconds.
        bool changed = ! dumpCaptureBuilt;
        for (const auto& desc : panelParams)
        {
            if (desc.deviceParameterId.isEmpty()) continue;
            auto* raw = apvts.getRawParameterValue (desc.id);
            if (raw == nullptr) continue;
            const float v = raw->load();
            const auto it = lastCapturedValue.find (desc.id);
            if (it == lastCapturedValue.end() || it->second != v) { changed = true; }
            lastCapturedValue[desc.id] = v;
        }
        if (! changed) return;

        dumpsLastCapturedMs = now;
        refreshCapturedDumps();
    }

    /**
     * Perform a program change the host asked for. Message thread.
     *
     * TWO WAYS to recall, and the choice is the librarian's own: an entry that captured the patch
     * sends THAT (the exact bytes, so the synth ends up on the sound somebody saved), and a
     * name-only entry sends the profile's recall action for the slot (a Program Change, a bank
     * select pair plus one, or a SysEx template — whatever the instrument wants). The second is
     * weaker and honest: it tells the synth which of its own patches to load, and what is in that
     * slot today is the synth's business.
     */
    /** The DAW chose a program and its MIDI has gone: dawProgramIn, in whichever runtime runs. */
    void dawProgramChosen()
    {
        const auto program = dawProgramInfo();
        if (! program.isObject()) return;
        auto* o = new juce::DynamicObject();
        for (const auto* key : { "index", "number", "name" }) o->setProperty (key, program.getProperty (key, juce::var()));
        const juce::var payload = juce::var (o);
        dawInfoChanged();
        if (getActiveEditor() != nullptr)
        {
            if (onDawProgramForPage != nullptr) onDawProgramForPage (payload);
            return;
        }
       #if CONSPIRE_SCRIPTING
        if (scriptRuntime != nullptr)
        {
            OriginScope scope (scriptOrigin, "host");
            scriptRuntime->dispatchEvent ("onDawProgramIn", "", payload);
        }
       #endif
    }

    void serviceProgramChange()
    {
        if (! programChangePending.exchange (false)) return;

        const auto* program = ce::programForIndex (programBank, currentProgram);
        if (program == nullptr) return;

        if (program->hasData())
        {
            const auto bytes = ce::bytesFromHex (program->hex);
            if (bytes.isEmpty())
            {
                scriptLogLine ("[program] \"" + program->name + "\" carries unreadable patch data");
                return;
            }
            sendRawMidiBytes ("program_" + juce::String (program->slot), bytes);
            scriptLogLine ("[program] sent captured patch \"" + program->name + "\" ("
                           + juce::String (bytes.size()) + " bytes)");
            dawProgramChosen();
            return;
        }

        auto* engine = deviceService.engineForRole ({});
        if (engine == nullptr)
        {
            scriptLogLine ("[program] no profile loaded, cannot recall slot " + juce::String (program->slot));
            return;
        }

        const auto recall = engine->compilePresetRecall ({}, program->slot);
        if (! recall.ok)
        {
            scriptLogLine ("[program] slot " + juce::String (program->slot) + " would not compile: " + recall.error);
            return;
        }
        // A recall can be more than one message — `bankPc` is CC 0, CC 32 and a Program Change —
        // and each goes out on its own so the funnel splits them the way a real sequence arrives.
        for (const auto& message : recall.transaction.messages)
            sendRawMidiBytes ("program_recall_" + juce::String (program->slot), message.bytes);
        scriptLogLine ("[program] recalled slot " + juce::String (program->slot) + " (\"" + program->name
                       + "\", " + juce::String (recall.transaction.messages.size()) + " message(s))");
        dawProgramChosen();
    }

    void serviceRestorePush (bool windowOpen)
    {
        if (! restorePending) return;

        // Not thirty times a second. A pending restore under Ask with the window closed waits
        // indefinitely and correctly, and asking the service to build a whole session-state object
        // at 30Hz for the entire life of that project would be a real cost for no extra
        // responsiveness — half a second is imperceptible against a device that takes seconds to
        // come up and a question that waits on a person.
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (now - restoreLastCheckedMs < 500.0) return;
        restoreLastCheckedMs = now;

        // The window that was carrying the question went away with it unanswered. Ask again when
        // one comes back: closing a plugin window is not an answer, and the patch is still not on
        // the synth. Without this the bar is shown once ever, and a user who closed the window
        // before reading it never sees the question again.
        if (restorePromptSent && ! windowOpen) restorePromptSent = false;

        ce::RestoreSituation situation;
        situation.policy = restorePolicy;
        situation.rememberedAnswer = getRestoreAnswer();
        situation.deviceReady = anyBoundDeviceReady();
        situation.windowOpen = windowOpen;
        situation.promptAlreadySent = restorePromptSent;
        situation.waitedMs = juce::Time::getMillisecondCounterHiRes() - restoreArmedAtMs;
        situation.hasParametersToSend = hasRestorableParameters();

        const auto verdict = ce::decideRestore (situation);

        switch (verdict.action)
        {
            case ce::RestoreAction::Wait:
                return;

            case ce::RestoreAction::Abandon:
                // Logged, always. A restore that silently did not happen is the failure this whole
                // feature exists to prevent, so "it did not, and here is why" is part of the deal.
                restorePending = false;
                scriptLogLine ("[restore] not pushing: " + verdict.reason);
                return;

            case ce::RestoreAction::Ask:
                // No callback means no window has claimed the question yet — the editor sets it in
                // its constructor. Marking it sent here would leave the restore pending forever
                // with nothing on screen, which is the silent no-restore this feature exists to
                // prevent. Try again on the next tick instead.
                if (onRestorePrompt == nullptr) return;
                restorePromptSent = true;
                scriptLogLine ("[restore] " + verdict.reason);
                onRestorePrompt (restorePromptDeviceName());
                return;

            case ce::RestoreAction::Send:
                restorePending = false;
                runRestorePush (verdict.reason);
                return;
        }
    }

    /**
     * What to call the instrument in the question.
     *
     * "Send this session's values to the connected device?" is a question nobody can answer with
     * confidence — the whole risk being guarded against is that the thing plugged in today is not
     * the thing the session was saved against, and a generic noun hides exactly that. So: the port
     * the role is actually bound to, then the profile it is bound as, then the generic.
     *
     * The session record has no `deviceName`; it has `midiDestination` (which carries the port's
     * name) and `profileId`. `pendingRequests` is a sibling of the role entries rather than one of
     * them, and is skipped by name.
     */
    juce::String restorePromptDeviceName() const
    {
        const auto session = deviceService.getSessionState();
        auto* sessionObj = session.getDynamicObject();
        if (sessionObj == nullptr) return "the connected device";

        juce::String profileFallback;
        for (const auto& property : sessionObj->getProperties())
        {
            if (property.name.toString() == "pendingRequests") continue;
            auto* record = property.value.getDynamicObject();
            if (record == nullptr) continue;
            if (record->getProperty ("state").toString() != "ready") continue;

            const auto port = record->getProperty ("midiDestination").getProperty ("name", juce::var()).toString();
            if (port.isNotEmpty()) return port;
            if (profileFallback.isEmpty()) profileFallback = record->getProperty ("profileId").toString();
        }
        return profileFallback.isNotEmpty() ? profileFallback : juce::String ("the connected device");
    }

    // --- Total Recall S3: the whole patch, not just the automation list ---------------------------
    //
    // The APVTS holds `exportParameters` — the controls the author exposed to the host, a few dozen
    // of a synth's several hundred. A restore built only from those puts the automatable values
    // back and leaves everything else wherever the instrument happened to be, which is a patch
    // nobody saved. The dump is the patch.
    //
    // Two layers on restore, in this order: send the DUMP (the whole thing, exactly), then apply
    // the VALUES (the automation-visible ones, which the host may have moved since the dump was
    // captured). Dump first — the same rule the Setlist follows when it sends MIDI before values,
    // and for the same reason: the stored values belong to the patch being restored, so the patch
    // has to land first or they are overwritten by it.
    //
    // A dump is captured only when every parameter it carries comes from the session; a partial
    // one is skipped, never padded (release audit C-11 — see DumpCapturePolicy.h).

    /** Semantic values for every device-bound parameter, keyed by parameter id, out of the APVTS. */
    juce::var boundParameterValues() const
    {
        auto* values = new juce::DynamicObject();
        for (const auto& desc : panelParams)
        {
            if (desc.deviceParameterId.isEmpty()) continue;
            if (auto* raw = apvts.getRawParameterValue (desc.id))
                values->setProperty (desc.deviceParameterId, (double) raw->load());
        }
        return juce::var (values);
    }

    /**
     * Rebuild the captured-dump cache. Message thread only.
     *
     * Not done inside getStateInformation, because a host may call that from any thread and this
     * walks the profile and runs the shared encoder over every parameter in every dump. The cache
     * is a string under a spin lock; the lock is held only for the swap.
     */
    void refreshCapturedDumps()
    {
        auto* engine = deviceService.engineForRole ({});
        if (engine == nullptr) return;

        const auto ids = engine->dumpDefinitionIds();
        if (ids.isEmpty()) return;

        // Only dumps the panel covers COMPLETELY (DumpCapturePolicy.h). A dump built from part of
        // a patch has every other parameter at the profile's default byte, and restoring it sends
        // those zeros to the synth — the GAIA's whole System block, the AN1x's user memory.
        const auto capture = ce::captureCompleteDumps (*engine, boundParameterValues());
        dumpCaptureBuilt = true;

        // Said once per dump, not every four seconds: which part of the patch this session will
        // NOT carry is worth knowing, and worth knowing once.
        for (const auto& skipped : capture.skipped)
            if (loggedSkippedDumps.insert (skipped.id).second)
                scriptLogLine ("[dumps] not saving \"" + skipped.id + "\" with the session: " + skipped.reason);

        auto json = juce::JSON::toString (capture.captured, true);
        const juce::SpinLock::ScopedLockType lock (capturedDumpsLock);
        capturedDumps = capture.capturedCount > 0 ? json : juce::String();
    }

    /**
     * Send the restored dumps, in the profile's declared order.
     *
     * Order is the profile's own and it matters: a device with a common block and per-part blocks
     * wants the common block first, and the profile author is the only one who knows which is
     * which. Returns how many were sent, for the log.
     */
    int sendRestoredDumps()
    {
        // Re-checked against today's profile and panel, not sent verbatim: a project saved by an
        // older export carries the zero-filled partial dumps capture used to keep, and the synth
        // must not receive those either. A stored dump goes out only if the current panel would
        // capture it whole; the rest are dropped by name. Same engine lookup as capture, so the
        // two cannot disagree about which profile they mean.
        auto* engine = deviceService.engineForRole ({});
        const auto plan = ce::planRestoredDumps (engine, restoredDumps, boundParameterValues());

        for (const auto& dropped : plan.dropped)
            scriptLogLine ("[restore] not sending saved dump \"" + dropped.id + "\": " + dropped.reason);

        int sent = 0;
        for (const auto& dump : plan.send)
        {
            sendRawMidiBytes ("restore_dump_" + dump.id, dump.bytes);
            ++sent;
        }
        return sent;
    }

    /**
     * Send every bound parameter's restored value.
     *
     * `lastSentMidi` is cleared first, which is what makes this a full push rather than a diff: the
     * map holds what was sent to a synth that is no longer the one in front of us, and a restore
     * that skipped every value matching a stale cache entry would leave exactly those parameters
     * wrong. Pacing is the engine's job — compileParameterMessage goes through the same paced
     * transaction path a `syncDirection: push` already uses.
     */
    void runRestorePush (const juce::String& reason)
    {
        // THE DUMP FIRST. The values below belong to the patch this dump IS, so sending them first
        // would have the dump overwrite them a moment later — the same ordering rule the Setlist
        // follows when it sends MIDI before values.
        const int dumps = sendRestoredDumps();

        lastSentMidi.clear();

        int sent = 0;
        for (const auto& desc : panelParams)
        {
            if (desc.deviceParameterId.isEmpty() && ! desc.hasMidiControl) continue;
            if (auto* raw = apvts.getRawParameterValue (desc.id))
            {
                const float v = raw->load();
                lastSentMidi[desc.id] = v;
                sendParamMidi (desc, v);
                ++sent;
            }
        }

        scriptLogLine ("[restore] pushed " + juce::String (dumps) + " dump(s) and "
                       + juce::String (sent) + " parameter(s) to the device (" + reason + ")");
        // The instrument is now on the restored patch, so the cache should describe that rather
        // than whatever it held from the previous project.
        refreshCapturedDumps();
    }

public:
    /**
     * The user's answer to the restore question: "always" or "never".
     *
     * Remembered for the session and saved with the project, so the question is asked once. Called
     * from the editor on the message thread; the push itself still happens on the next timer tick,
     * through the same decision path as every other route into it.
     */
    void answerRestorePrompt (const juce::String& answer)
    {
        const auto a = answer.trim().toLowerCase();
        if (a == "load")
        {
            // The patch goes the other way: the Player reads the synth and what arrives becomes the
            // project's values. So the pending push is settled without sending, and nothing is
            // remembered — the next time this project opens it holds the loaded sound and is asked
            // about that, which is the honest question.
            if (restorePending)
            {
                restorePending = false;
                scriptLogLine ("[restore] not pushing: the user chose to load the device's patch instead");
            }
            return;
        }
        if (a != "always" && a != "never") return;
        setRestoreAnswer (a);
        updateHostDisplay();   // the project is dirty: this choice is saved with it
    }

    /** True once saved state has been loaded — a reopened project rather than a new instance. */
    bool wasSessionRestored() const { return sessionRestored.load(); }
    /** Bumped on every state load, so the editor can tell a host restoring into an open window. */
    int sessionRestoreGeneration() const { return sessionRestoreCount.load(); }

    /** True while a restore is armed and unresolved — the editor shows the question off this. */
    bool isRestorePending() const { return restorePending; }

    /** Raised when the question needs asking. The editor wires this to the panel UI. */
    std::function<void (const juce::String& deviceName)> onRestorePrompt;

private:
    void sendParamMidi (const ce::PanelParameter& desc, float value)
    {
        if (desc.deviceParameterId.isEmpty() && desc.hasMidiControl)
        {
            sendParamRawMidi (desc, value);
            return;
        }

        auto* payload = new juce::DynamicObject();
        payload->setProperty ("deviceRole", desc.deviceRole.isNotEmpty() ? desc.deviceRole : juce::String ("mainSynth"));
        payload->setProperty ("parameterId", desc.deviceParameterId);
        payload->setProperty ("value", value);
        payload->setProperty ("dryRun", false);
        deviceService.compileParameterMessage (juce::var (payload), true);
    }

    /**
     * A raw-MIDI-bound parameter, automated with the window closed.
     *
     * MIRRORS utils/midiControlBindings.js midiControlMessage() byte for byte, including the two
     * things about it that look like oversights and are not:
     *
     *   - the value is clamped, NOT scaled. A raw binding carries three bytes and no range, so the
     *     control's own value is already in MIDI units; scaling here and not in the editor would
     *     make the exported plugin send different numbers from the panel it was exported from.
     *   - Bank Select is not folded into a program change. It is CC 0 and CC 32, which the cc kind
     *     already sends, and a bank pair baked silently into every program change is a message the
     *     user did not ask for going to a synth that may not want it.
     *
     * Out through sendRawMidiBytes, the same funnel every raw send uses, so a script's
     * ce.midi.interceptOut sees these too.
     */
    void sendParamRawMidi (const ce::PanelParameter& desc, float value)
    {
        const auto& midi = desc.midiControl;
        const int channel = juce::jlimit (1, 16, midi.channel > 0 ? midi.channel : 1);
        const int status = 0xb0 + channel - 1;
        const int number = juce::roundToInt (value);

        juce::Array<int> bytes;

        if (midi.kind == "aftertouch")
        {
            bytes.add (0xd0 + channel - 1);
            bytes.add (juce::jlimit (0, 127, number));
        }
        else if (midi.kind == "programChange")
        {
            bytes.add (0xc0 + channel - 1);
            bytes.add (juce::jlimit (0, 127, number));
        }
        else if (midi.kind == "nrpn" || midi.kind == "rpn")
        {
            const bool isRpn = midi.kind == "rpn";
            const int selectMsb = isRpn ? 101 : 99;
            const int selectLsb = isRpn ? 100 : 98;
            const bool wide = midi.valueResolution == 14;
            const int v = juce::jlimit (0, wide ? 16383 : 127, number);

            bytes.addArray ({ status, selectMsb, juce::jlimit (0, 127, midi.parameterMsb) });
            bytes.addArray ({ status, selectLsb, juce::jlimit (0, 127, midi.parameterLsb) });
            bytes.addArray ({ status, 6, wide ? ((v >> 7) & 0x7f) : v });
            if (wide) bytes.addArray ({ status, 38, v & 0x7f });
            if (midi.nullAfterSend)
            {
                bytes.addArray ({ status, selectMsb, 127 });
                bytes.addArray ({ status, selectLsb, 127 });
            }
        }
        else    // cc
        {
            bytes.addArray ({ status, midi.controller & 0x7f, juce::jlimit (0, 127, number) });
        }

        if (! bytes.isEmpty())
            sendRawMidiBytes ("automation_" + desc.id, bytes);
    }

    juce::Array<ce::PanelParameter> panelParams;  // declared before apvts (init order matters)
    juce::AudioProcessorValueTreeState apvts;
    conspire::device::DeviceProfileService deviceService;
    std::map<juce::String, float> lastSentMidi;

    // Total Recall S2. `restorePolicy` is the panel author's default, read once at construction;
    // `restoreAnswer` is the user's decision, which outranks it and is saved with the project.
    ce::RestorePolicy restorePolicy = ce::RestorePolicy::Ask;
    juce::String restoreAnswer;          // "", "always" or "never" — only through get/setRestoreAnswer
    mutable juce::SpinLock restoreAnswerLock;
    std::atomic<bool> sessionRestored { false };   // setStateInformation ran: a reopened project
    std::atomic<int> sessionRestoreCount { 0 };
    bool restorePending = false;         // these four, and lastSentMidi, are the message thread's:
    bool restorePromptSent = false;      // setStateInformation stages a restore and the timer arms it
    double restoreArmedAtMs = 0.0;
    double restoreLastCheckedMs = 0.0;
    struct StagedRestore
    {
        std::map<juce::String, float> baseline;   // the restored values, taken as already on the synth
        juce::var dumps;                          // what becomes restoredDumps
        double armedAtMs = 0.0;
    };
    juce::SpinLock stagedRestoreLock;
    std::optional<StagedRestore> stagedRestore;   // guarded by stagedRestoreLock
    std::atomic<bool> restoreStaged { false };

    // S3. `capturedDumps` is a JSON object of dumpId -> hex, rebuilt on the message thread and read
    // by getStateInformation, which the host may call from another one — hence the lock, held only
    // for the swap. `restoredDumps` is what came back out of the project file.
    juce::String capturedDumps;
    juce::SpinLock capturedDumpsLock;
    juce::var restoredDumps;
    double dumpsLastCapturedMs = 0.0;
    std::map<juce::String, float> lastCapturedValue;
    bool dumpCaptureBuilt = false;                 // refreshCapturedDumps has reached a profile
    std::set<juce::String> loggedSkippedDumps;     // dumps already reported as not captured
    std::set<juce::String> deviceOverrideWarned;   // setVariable / setTiming names that have said a value was not used as given

    // S4. The bank is baked at export and never changes — the host caches getNumPrograms() the
    // moment it loads us. `programChangePending` is atomic because setCurrentProgram can arrive on
    // the audio thread; the send itself happens on the timer.
    ce::ProgramBank programBank;
    int currentProgram = 0;
    std::atomic<bool> programChangePending { false };
    // What preset each role is on, as far as anything has said — a recall going out or a Program
    // Change coming in. Not a reading of the instrument: a synth does not announce its patch, so
    // "unknown" (-1) is a real answer a script can act on rather than a confident wrong one.
    std::map<juce::String, int> currentPresetSlot;
    std::map<juce::String, juce::String> currentPresetSource;
    /**
     * THE ONE FUNNEL every raw MIDI send leaves through, script or not.
     *
     * Queues the bytes onto the plugin's MIDI OUTPUT BUS (drained in processBlock). The DAW routes
     * that track to the synth's hardware port; this funnel opens no port itself, since a plugin
     * opening hardware ports fights the host and is not portable. (The plug-in does open other
     * ports: a profile-bound send reaches a mapped MIDI output, audit finding C-27, and ce.osc
     * opens a UDP port when a script or an OSC binding asks for one.)
     * `bytes` may be a multi-message stream (an NRPN is four CCs), so it is split into messages.
     *
     * IT LIVES HERE, NOT IN THE SCRIPTING BLOCK, and that is the whole point of this shape. It used
     * to be `scriptSendRawMidi`, defined under `#if CONSPIRE_SCRIPTING`. The automation path calls it
     * too — a raw-MIDI-bound control moved by the host — and that call sits under CONSPIRE_VALUE_LAYER
     * alone. The two flags are independent, so a build with the value layer ON and scripting OFF had
     * the call and not the callee: `error C3861: 'scriptSendRawMidi': identifier not found`. It
     * compiled everywhere scripting happened to be on, which is every configuration anyone had run.
     */
    void sendRawMidiBytes (const juce::String& actionId, const juce::Array<int>& bytesIn)
    {
        if (bytesIn.isEmpty()) return;

        juce::Array<int> bytes = bytesIn;

       #if CONSPIRE_SCRIPTING
        // interceptMidiOut runs HERE, at the funnel, so a filter sees the assembled bytes rather
        // than each verb's arguments — and so it sees AUTOMATION sends as well as script ones, which
        // is the reason the automation path was routed through here in the first place. A filter
        // that swallows the message stops it dead: nothing reaches the output queue, nothing is
        // reported as sent.
        if (scriptRuntime != nullptr)
        {
            juce::Array<juce::var> asVar;
            for (const int b : bytes) asVar.add (b);
            juce::var payload (asVar);
            if (! scriptRuntime->filterMidi (false, payload)) return;    // swallowed by a script
            if (auto* arr = payload.getArray())
            {
                bytes.clearQuick();
                for (const auto& x : *arr) bytes.add (juce::jlimit (0, 255, (int) x));
            }
            if (bytes.isEmpty()) return;
        }
       #endif

        std::vector<juce::uint8> raw;
        raw.reserve ((size_t) bytes.size());
        for (const int b : bytes) raw.push_back ((juce::uint8) (b & 0xff));

        int pos = 0; juce::uint8 status = 0;
        while (pos < (int) raw.size())
        {
            int used = 0;
            juce::MidiMessage m (raw.data() + pos, (int) raw.size() - pos, used, status, 0.0, false);
            if (used <= 0) break;
            if (raw[(size_t) pos] >= 0x80) status = raw[(size_t) pos];
            scriptMidiOut.push (m.getRawData(), m.getRawDataSize());
            pos += used;
        }
        // Full only if the host has stopped calling processBlock while something keeps sending: 256 KB
        // is several bank dumps. Say so once per send rather than once per message.
        if (const auto dropped = scriptMidiOut.takeDroppedCount(); dropped != 0)
            scriptLogLine ("MIDI output queue full: " + juce::String (dropped) + " message(s) from '" + actionId + "' dropped");

       #if CONSPIRE_SCRIPTING
        juce::StringArray hex;
        for (const int b : bytes) hex.add (juce::String::toHexString (b & 0xff).paddedLeft ('0', 2).toUpperCase());
        // The routed role is logged, not applied: in the plugin every send leaves through the
        // plugin's own MIDI output bus, and which synth that reaches is the DAW's routing decision,
        // not ours. Saying so in the log is honest; silently accepting a role we cannot honour is the
        // failure mode this whole audit keeps finding. routeMidi() is fully applied in the panel
        // view, where sends are addressed to a device role directly.
        scriptLogLine ("midi out  [" + actionId + "]"
                       + (scriptRouteRole.isNotEmpty() ? "  {route " + scriptRouteRole + ", DAW-routed here}" : juce::String())
                       + "  " + hex.joinIntoString (" "));
       #else
        juce::ignoreUnused (actionId);
       #endif
    }

    bool wasWindowOpen = false;
#endif

    // Window-closed activity, appended to a file, so it is observable without a debugger or a MIDI
    // monitor: tail %TEMP%\conspire-player-scripts.log.
    //
    // Every line says which instance wrote it — the panel's name and an id of this instance's own —
    // because every instance of every panel on the machine writes to this one file, and two copies
    // of a panel used to read as one, their lines interleaved with nothing to tell them apart.
    //
    // OUTSIDE BOTH GUARDS, for the reason written up on sendRawMidiBytes below: it used to live
    // under `#if CONSPIRE_SCRIPTING`, and the restore push (CONSPIRE_VALUE_LAYER) logs through it
    // too. The two flags are independent, so a build with the value layer on and scripting off had
    // the call and not the callee — the exact `C3861: identifier not found` that bit once already.
    void scriptLogLine (const juce::String& line) const
    {
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("conspire-player-scripts.log");
        f.appendText (juce::Time::getCurrentTime().toString (true, true, true, true) + "  [" + logTag + "]  "
                      + line + juce::newLine);
    }

    /** "GAIA SH-01 3f2a": the panel's name, and four hex digits that are this instance's. Set
        first thing in the constructor, from the document it is built with. */
    juce::String logTag;

    static juce::String logTagFor (const juce::var& panelDocument)
    {
        auto name = juce::String (juce::CharPointer_UTF8 (JucePlugin_Name));
        if (auto* doc = panelDocument.getDynamicObject())
            if (const auto n = doc->getProperty ("name").toString(); n.isNotEmpty()) name = n;
        return name + " " + juce::String::toHexString (juce::Random().nextInt (0x10000)).paddedLeft ('0', 4);
    }

#if CONSPIRE_SCRIPTING
    // Window-closed script runtime (Model 2). The full-mirror value model (scriptValues) backs
    // get/set so a script behaves identically whether the GUI is open (WebView/JS) or closed (here).
    // Stage 3 wires instantiation + lifecycle + DAW state; Stage 4 (script MIDI sends) now transmits
    // via the plugin's MIDI output bus (scriptMidiOut -> processBlock). JS<->C++ value sync for
    // UNBOUND controls (Stage 5) is still TODO. Declared after deviceService and in this order so the
    // runtime (holds host&) tears down before the host, and scriptValues outlives both.

   #if CONSPIRE_VALUE_LAYER
    // The role a routeMidi(role, fn) block is in force for, empty outside one.
    juce::String scriptRouteRole;

    // Receive device events window-CLOSED and route them to the C++ runtime. PlayerHost owns the
    // single service callback while the window is open (routing to JS); it nulls it on close, so we
    // reclaim it here (at setup + on each close edge). The window check is belt-and-braces.
    /** Deliver one inbound MIDI message to the scripts: interceptMidiIn first, then
        onMidiIn / onCcIn / onNoteIn|onNoteOffIn. Named rather than inline because feedMidi() has to
        mean EXACTLY this — same filters, same events, same order — and two copies of that ordering
        would be two chances for a fed message to behave unlike a real one. */
    void deliverInboundMidi (const juce::var& message)
    {
        auto* o = message.getDynamicObject();
        if (o == nullptr || scriptRuntime == nullptr) return;

        auto bytes = hexToByteVarArray (o->getProperty ("hex").toString());
        const juce::String messageType = o->getProperty ("messageType").toString();
        OriginScope origin (scriptOrigin, "device");

        // interceptMidiIn runs BEFORE any of the three events below, so a filter that transposes or
        // remaps is seen by every handler rather than by whichever one happened to be dispatched
        // first — and a filter that swallows means no events at all.
        {
            juce::var filtered (bytes);
            if (! scriptRuntime->filterMidi (true, filtered)) return;
            if (auto* arr = filtered.getArray())
            {
                bytes.clearQuick();
                for (const auto& x : *arr) bytes.add ((int) x);
            }
            if (bytes.isEmpty()) return;
        }

        const int status = bytes.size() > 0 ? (int) bytes.getReference (0) : 0;

        auto* mo = new juce::DynamicObject();
        mo->setProperty ("bytes", juce::var (bytes));
        mo->setProperty ("status", status);
        mo->setProperty ("channel", status != 0 ? (status & 0x0F) : 0);

        // Decoded once, here, as the panel view's midiInDecoder.js decodes it (MidiInDecoder.h):
        // notes with their MPE ids, bends, pressure, programs, NRPNs, RPNs and transport.
        auto role = o->getProperty ("deviceRole").toString();
        if (role.isEmpty()) role = "mainSynth";
        mo->setProperty ("from", role);
        scriptRuntime->dispatchEvent ("onMidiIn", "", juce::var (mo));
        std::vector<int> raw;
        for (const auto& b : bytes) raw.push_back ((int) b);
        const auto decoded = midiInDecoder.feed (role, raw, juce::Time::getMillisecondCounterHiRes());

        if (messageType == "cc" && bytes.size() >= 3 && ! decoded.ccTaken)
        {
            auto* co = new juce::DynamicObject();
            co->setProperty ("channel", ((int) bytes.getReference (0)) & 0x0F);
            co->setProperty ("cc", (int) bytes.getReference (1));
            co->setProperty ("value", (int) bytes.getReference (2));
            co->setProperty ("from", role);
            scriptRuntime->dispatchEvent ("onCcIn", "", juce::var (co));
        }

        // A Program Change is the instrument saying which preset it is on. Raised as its own event
        // rather than left to onMidiIn, because it carries the PROFILE's reading of that slot — the
        // name, the bank, whether it is writable — which is a different thing from "a 0xC0 arrived".
        // Same shape and same reasoning as panelRuntime.js's inbound path.
        if ((status & 0xF0) == 0xC0 && bytes.size() >= 2)
        {
            auto role = o->getProperty ("deviceRole").toString();
            if (role.isEmpty()) role = "mainSynth";
            const int program = ((int) bytes.getReference (1)) & 0x7f;
            const auto previous = currentPresetSlot.find (role);
            // Change-detected, so a device echoing its own Program Change back does not raise twice.
            if (previous == currentPresetSlot.end() || previous->second != program
                || currentPresetSource[role] != "device")
            {
                currentPresetSlot[role] = program;
                currentPresetSource[role] = "device";

                auto* po = new juce::DynamicObject();
                po->setProperty ("role", role);
                po->setProperty ("slot", program);
                po->setProperty ("source", "device");
                auto* engine = deviceService.engineForRole (role);
                const auto info = engine != nullptr
                    ? engine->presetSlotInfo (program)
                    : conspire::device::DeviceProfileEngine::PresetSlotInfo{};
                po->setProperty ("program", info.program);
                po->setProperty ("name", info.catalogName);
                po->setProperty ("category", info.category);
                po->setProperty ("bankId", info.bankId);
                po->setProperty ("bankLabel", info.bankLabel);
                po->setProperty ("writable", info.writable);
                scriptRuntime->dispatchEvent ("onPresetChange", "", juce::var (po));
            }
        }

        for (const auto& e : decoded.events) scriptRuntime->dispatchEvent (e.name, "", e.payload);
        scheduleMidiInFlush();
    }

    /** The thinned events whose time has come (a bend, pressure or expression that waited its 10 ms,
        an NRPN's coarse half that waited 5 ms for its fine half), and the next wait. */
    void flushMidiIn()
    {
        midiInFlushTimer.stopTimer();
        if (scriptRuntime != nullptr && getActiveEditor() == nullptr)
            for (const auto& e : midiInDecoder.flush (juce::Time::getMillisecondCounterHiRes()))
                scriptRuntime->dispatchEvent (e.name, "", e.payload);
        scheduleMidiInFlush();
    }

    void scheduleMidiInFlush()
    {
        if (const auto due = midiInDecoder.nextDue())
            midiInFlushTimer.startTimer (juce::jmax (1, (int) std::ceil (*due - juce::Time::getMillisecondCounterHiRes())));
    }

    void installScriptDeviceCallback()
    {
        deviceService.setEventCallback ([this] (const juce::String& name, const juce::var& payload)
        {
            if (getActiveEditor() != nullptr || scriptRuntime == nullptr) return;  // window open -> JS handles it
            auto* o = payload.getDynamicObject();

            // Raw inbound taps. onMidiIn for every message; onCcIn/onNoteIn refine it.
            if (name == "midiInputMessage") { deliverInboundMidi (payload); return; }

            if (name == "sysexInputMessage")
            {
                if (o == nullptr) return;
                const auto bytes = hexToByteVarArray (o->getProperty ("hex").toString());
                scriptRuntime->dispatchEvent ("onSysexIn", "", juce::var (bytes));  // bare byte array

                // …and then the layouts the SCRIPT declared (ce.device.defineDump). onSysexIn fires
                // either way: a declared layout ADDS a decoded reading, it does not take the raw one
                // away, and a panel that handles both must see both. matchDeviceDump returns void
                // when nothing is declared, so a panel that never called defineDump is untouched.
                juce::String role = o->getProperty ("deviceRole").toString();
                if (role.isEmpty()) role = "mainSynth";
                const auto declared = scriptRuntime->matchDeviceDump (role, juce::var (bytes));
                if (auto* d = declared.getDynamicObject())
                    dispatchDumpReceived (d->getProperty ("values"), d->getProperty ("kind").toString(), role);
                return;
            }

            // ce.ci: a device's answers go to the prelude's waiters; who answered, left or turned a
            // profile on or off is an event any script can handle.
            if (name == "ciReply") { scriptRuntime->dispatchEvent ("__ciReply", "", payload); return; }
            if (name == "ciDiscovered") { scriptRuntime->dispatchEvent ("onCiDiscovered", "", payload); return; }
            if (name == "ciDeviceRemoved") { scriptRuntime->dispatchEvent ("onCiDeviceRemoved", "", payload); return; }
            if (name == "ciProfileChanged") { scriptRuntime->dispatchEvent ("onCiProfileChanged", "", payload); return; }

            // ce.osc: a message arrived. Each script's patterns hear it (__oscIn), then onOscIn, with
            // origin() giving "osc".
            if (name == "oscMessage")
            {
                oscBindingHeard (payload);   // OSC learn: the controls bound to its address move first
                OriginScope origin (scriptOrigin, "osc");
                scriptRuntime->dispatchEvent ("__oscIn", "", payload);
                scriptRuntime->dispatchEvent ("onOscIn", "", payload);
                return;
            }

            if (name != "dumpMessageParsed") return;
            if (o == nullptr) return;

            juce::String role = o->getProperty ("deviceRole").toString();
            if (role.isEmpty()) role = "mainSynth";
            juce::String kind = o->getProperty ("dumpId").toString();
            if (kind.isEmpty()) kind = o->getProperty ("dumpName").toString();
            dispatchDumpReceived (o->getProperty ("values"), kind, role);
        });
    }

    /** One decoded dump, however it was decoded: by the device profile's codec, or by a layout the
        script declared. Shared so the two cannot fill the panel or raise events differently — the
        second decoder is the point at which "nearly the same" becomes a bug nobody can reproduce. */
    void dispatchDumpReceived (const juce::var& values, const juce::String& kind, const juce::String& role)
    {
        if (scriptRuntime == nullptr) return;

        // Fill the mirror: decoded { deviceParameterId: value } -> control path -> value.
        if (auto* vobj = values.getDynamicObject())
            for (const auto& prop : vobj->getProperties())
            {
                const auto it = scriptDumpParamPaths.find (prop.name.toString());
                if (it != scriptDumpParamPaths.end()) scriptValues.setValue (it->second, prop.value);
            }

        // Inbound: set()s inside these handlers are silent by default.
        conspire::scripting::InboundScope inbound (*scriptRuntime);
        OriginScope origin (scriptOrigin, "device");

        // onDumpReceived({ values, kind, role }).
        auto* sp = new juce::DynamicObject();
        sp->setProperty ("values", values);
        sp->setProperty ("kind", kind);
        sp->setProperty ("role", role);
        scriptRuntime->dispatchEvent ("onDumpReceived", "", juce::var (sp));

        // onParameterReceived({ parameter, value }) — one per decoded parameter (the DPD payoff).
        if (auto* vobj = values.getDynamicObject())
            for (const auto& prop : vobj->getProperties())
            {
                auto* pp = new juce::DynamicObject();
                pp->setProperty ("parameter", prop.name.toString());
                pp->setProperty ("value", prop.value);
                scriptRuntime->dispatchEvent ("onParameterReceived", "", juce::var (pp));
            }
    }

    // Parse a hex string (spaced or unspaced, e.g. "B0 4A 64") into an array of byte values.
    static juce::Array<juce::var> hexToByteVarArray (const juce::String& hexIn)
    {
        juce::Array<juce::var> out;
        const juce::String h = hexIn.removeCharacters (" ");
        for (int i = 0; i + 1 < h.length(); i += 2)
            out.add ((int) h.substring (i, i + 2).getHexValue32());
        return out;
    }
   #endif

    void setupScripting (const std::shared_ptr<const conspire::SharedPanelDocument>& panel)
    {
        // The document construction already parsed, shared with every other instance of the panel:
        // the script model copies what a script writes and leaves the shared document as it is.
        if (panel == nullptr || ! panel->doc.isObject()) return;
        scriptValues.load (panel);

        using namespace conspire::scripting;
        BridgeScriptHost::Callbacks cb;
        // `form` is honoured, not dropped: PanelValueModel maps "normalizedValue" against the
        // control's own Behavior.min/max, so get("cutoff.normalizedValue") answers window-closed
        // exactly as it does in the panel view.
        cb.getValue = [this] (const juce::String& path, const juce::String& form) { return scriptValues.getValue (path, form); };
        cb.whyNoValue = [this] (const juce::String& path) { return scriptValues.whyNoAnswer (path); };
        // A colour is read by the editor's rule before it is written, and ce.anim refuses a colour
        // property as its path (Scripting/ScriptColours.h), in the editor's words, so "red" written
        // here is stored as "#FF0000" and "redd" is refused, window shut as in the panel view.
        cb.colourWrites = [this] (const juce::String& call, const juce::String& path, const juce::var& value,
                                  const juce::String& form) { return scriptValues.colourWrites (call, path, value, form); };
        cb.isColourProperty = [this] (const juce::String& path) { return scriptValues.isColourProperty (path); };
        cb.namesMissingControl = [this] (const juce::String& path) { return scriptValues.namesMissingControl (path); };
        cb.writeNeedsNumber = [this] (const juce::String& path, const juce::String& form)
            { return scriptValues.writeNeedsNumber (path, form); };
        cb.setValue = [this] (const juce::String& path, const juce::var& value, bool transmit, const juce::String& form)
        {
           #if CONSPIRE_VALUE_LAYER
            // A bound control: drive the host parameter so the DAW records automation AND the M2 timer
            // transmits it to the synth window-closed. Unbound controls live only in the mirror.
            const auto it = scriptBoundParamByPath.find (path);
            if (transmit && it != scriptBoundParamByPath.end())
            {
                // Read as the editor reads it (scriptParameterValue): a choice by its name, a switch by
                // on or off, and text that is neither refused, where `(float) value` sent it as 0.
                const ce::PanelParameter* desc = nullptr;
                for (const auto& p : panelParams)
                    if (p.id == it->second) { desc = &p; break; }
                const auto read = conspire::scripting::scriptParameterValue (
                    desc != nullptr ? desc->valueKind : juce::String ("float"),
                    desc != nullptr ? desc->choiceLabels : juce::StringArray(), value);
                if (! read.ok)
                    scriptLogLine ("[script] set(\"" + path + "\"): " + read.refused);
                else
                {
                    auto parameterValue = read.value;
                    if (form == "normalizedValue")
                        if (auto* parameter = apvts.getParameter (it->second))
                            parameterValue = parameter->convertFrom0to1 (
                                juce::jlimit (0.0f, 1.0f, parameterValue));
                    setParamFromUi (it->second, parameterValue);
                    // Taken as seen: a script's set() is never raised back to it as the DAW's move.
                    if (auto* raw = apvts.getRawParameterValue (it->second)) lastScriptValue[it->second] = raw->load();
                }
            }
           #else
            juce::ignoreUnused (transmit);
           #endif
            // mirror always (immediate read-back, drives unbound) — and SAY so when the path led
            // nowhere. A write that vanishes is the defect the panel-view runtime spent a round
            // removing, and it read exactly the same here: the contract's headline is that coverage
            // is total, so a path that resolves to nothing has to report rather than disappear.
            if (! scriptValues.setValue (path, value, form))
                scriptLogLine ("[script] set(\"" + path + "\"): nothing was written — that path does "
                               "not lead anywhere on this panel. A state patch key like "
                               "\"Background.Fill.colour\" is ONE map key rather than three path steps.");
           #if CONSPIRE_VALUE_LAYER
            else
            {
                if (transmit) followSpare (path);   // a control on a spare parameter: the DAW sees it move
                oscFollowBinding (path, scriptValues.getValue (controlPath (path)));   // and a tablet following it
            }
           #endif
        };
        // Only a control bound to a host parameter sends anything window-closed (setValue above), so
        // only a write to one spends the flood budget.
        cb.transmitsTo = [this] (const juce::String& path)
        {
           #if CONSPIRE_VALUE_LAYER
            return scriptBoundParamByPath.find (path) != scriptBoundParamByPath.end();
           #else
            juce::ignoreUnused (path);
            return false;
           #endif
        };
       #if CONSPIRE_VALUE_LAYER
        // Raw CC/NRPN/Sysex mirror the byte construction in panelRuntime.js so a script transmits
        // identically whether it runs window-open (JS) or window-closed (here). Role = "mainSynth".
        cb.sendCC = [this] (int ch, int cc, const juce::var& v)
        {
            const int c = juce::jlimit (1, 16, ch) - 1, n = juce::jlimit (0, 127, cc);
            sendRawMidiBytes ("cc_" + juce::String (n), { 0xB0 | c, n, juce::jlimit (0, 127, (int) v) });
        };
        cb.sendNRPN = [this] (int ch, int msb, int lsb, const juce::var& v)
        {
            const int s = 0xB0 | (juce::jlimit (1, 16, ch) - 1);
            const int m = juce::jlimit (0, 127, msb), l = juce::jlimit (0, 127, lsb), val = juce::jlimit (0, 16383, (int) v);
            sendRawMidiBytes ("nrpn_" + juce::String (m) + "_" + juce::String (l),
                               { s, 0x63, m, s, 0x62, l, s, 0x06, (val >> 7) & 0x7f, s, 0x26, val & 0x7f });
        };
        cb.sendSysex = [this] (const juce::var& bytes)
        {
            juce::Array<int> b;
            if (auto* arr = bytes.getArray())
                for (const auto& x : *arr) b.add (juce::jlimit (0, 255, (int) x));
            else if (bytes.isString())
                for (const auto& tok : juce::StringArray::fromTokens (bytes.toString(), " ,", ""))
                    if (tok.isNotEmpty()) b.add (tok.getHexValue32() & 0xff);
            if (b.isEmpty()) return;
            if (b.getFirst() != 0xF0) b.insert (0, 0xF0);
            if (b.getLast()  != 0xF7) b.add (0xF7);
            sendRawMidiBytes ("sysex", b);
        };
        // Raw bytes straight out — notes, program change, bend, aftertouch, clock all arrive here
        // already assembled by the prelude, so the host does no interpretation.
        cb.sendMidi = [this] (const juce::var& bytes)
        {
            juce::Array<int> b;
            if (auto* arr = bytes.getArray())
                for (const auto& x : *arr) b.add (juce::jlimit (0, 255, (int) x));
            if (b.isEmpty()) return;
            sendRawMidiBytes ("raw", b);
        };
        // routeMidi(role, fn): the role in force for the block's sends. Stored rather than pushed
        // through every sender, and restored by endRoute — a throw inside the block unwinds through
        // the engine's own finally, so the override cannot outlive it.
        cb.beginRoute = [this] (const juce::String& role) { scriptRouteRole = role; };
        cb.endRoute   = [this] { scriptRouteRole.clear(); };

        // feedMidi(bytes): inject as if the hardware had sent it. With the window closed there is no
        // panel view to drive, so "as if received" means exactly what a real message means here —
        // the same three script events, through the same inbound filters, in the same order.
        cb.feedMidi = [this] (const juce::var& bytes)
        {
            juce::StringArray hex;
            if (auto* arr = bytes.getArray())
                for (const auto& x : *arr)
                    hex.add (juce::String::toHexString (juce::jlimit (0, 255, (int) x)).paddedLeft ('0', 2));
            if (hex.isEmpty()) return;
            const int status = bytes.getArray() != nullptr && bytes.getArray()->size() > 0
                             ? juce::jlimit (0, 255, (int) bytes.getArray()->getReference (0)) : 0;
            auto* fo = new juce::DynamicObject();
            fo->setProperty ("hex", hex.joinIntoString (" "));
            fo->setProperty ("messageType", (status & 0xF0) == 0xB0 ? "cc" : "raw");
            deliverInboundMidi (juce::var (fo));
        };
        cb.requestDump = [this] (const juce::String& kind)
        {
            auto* p = new juce::DynamicObject();
            p->setProperty ("deviceRole", "mainSynth");
            p->setProperty ("request", kind);
            deviceService.startDeviceSync (juce::var (p));
        };
        cb.applyDump = [this] (const juce::var& bytes)
        {
            juce::String hex;
            if (auto* arr = bytes.getArray())
            {
                juce::StringArray hp;
                for (const auto& x : *arr) hp.add (juce::String::toHexString (juce::jlimit (0, 255, (int) x)).paddedLeft ('0', 2));
                hex = hp.joinIntoString (" ");
            }
            else hex = bytes.toString();
            if (hex.isEmpty()) return;
            auto* p = new juce::DynamicObject();
            p->setProperty ("deviceRole", "mainSynth");
            p->setProperty ("message", hex);
            deviceService.parseDumpMessage (juce::var (p), true);   // decode (panel fill arrives via Stage 5 sync)
        };
        cb.sendDump = [this] (const juce::String& kind)
        {
            auto* p = new juce::DynamicObject();
            p->setProperty ("deviceRole", "mainSynth");
            p->setProperty ("expectedDumpId", kind);
            p->setProperty ("dryRun", false);
            deviceService.startBulkDumpSend (juce::var (p));
        };
       #else
        cb.sendCC     = [] (int, int, const juce::var&) {};
        cb.sendNRPN   = [] (int, int, int, const juce::var&) {};
        cb.sendSysex  = [] (const juce::var&) {};
        cb.requestDump = [] (const juce::String&) {};
        cb.applyDump  = [] (const juce::var&) {};
        cb.sendDump   = [] (const juce::String&) {};
       #endif
        // buildDump — the encode direction, and the counterpart to the requestDump/onDumpReceived
        // pair above. It returned an empty var for a long time, which meant a script could read a
        // patch out of an instrument and had no way to assemble one to send back.
        //
        // Values come from the panel itself. Every mapping in a dump definition names a device
        // PARAMETER, and `panelParams` already knows which control drives which parameter (its
        // `deviceParameterId`, derived at export), so the control's current value in `scriptValues`
        // is the value that parameter should carry. Parameters no control is bound to are simply not
        // supplied, and the engine leaves the definition's default bytes in place and says which
        // they were — the ordinary case for a panel that covers part of a dump.
        //
        // A dump it cannot build gives nothing back and says why, as the editor's runtime does: it
        // gave back { ok = false, error }, which a script testing the result for truth took for a
        // dump, and said nothing. A kind the profile has no dump by is refused before this, in
        // BridgeScriptHost::buildDump.
        cb.buildDump = [this] (const juce::String& kind) -> juce::var
        {
            auto* engine = deviceService.engineForRole ({});
            if (engine == nullptr)
            {
                scriptLogLine ("[script] buildDump(\"" + kind + "\"): no device profile is chosen for mainSynth, so nothing was built.");
                return {};
            }

            auto* values = new juce::DynamicObject();
            for (const auto& desc : panelParams)
            {
                if (desc.deviceParameterId.isEmpty())
                    continue;
                const auto value = scriptValues.getValue (desc.path, {});
                if (! value.isVoid())
                    values->setProperty (desc.deviceParameterId, value);
            }

            const auto built = engine->buildDumpMessage (kind, juce::var (values));
            if (! built.ok)
            {
                scriptLogLine ("[script] buildDump(\"" + kind + "\"): " + built.error);
                return {};
            }

            // The shape a script gets back: the bytes to send, plus what was and was not covered.
            // `unmapped` is the interesting field — it is how a script can tell it is about to send
            // a patch with forty of sixty parameters left at their defaults.
            auto* out = new juce::DynamicObject();
            out->setProperty ("ok", true);
            out->setProperty ("dumpId", built.dumpId);
            out->setProperty ("hex", built.hex);
            out->setProperty ("checksum", built.checksumStatus);
            juce::Array<juce::var> byteVars;
            for (const auto byte : built.bytes)
                byteVars.add (byte);
            out->setProperty ("bytes", byteVars);
            out->setProperty ("unmapped", juce::var (built.unmappedParameters.joinIntoString (",")));
            return juce::var (out);
        };
        // ce.device reads. Window-CLOSED these are synchronous calls straight into
        // DeviceProfileService, so a script gets the complete answer on the first call — unlike
        // the editor, where the parameter table arrives over the async bridge (documented there).
        // What the panel document holds. One query verb, like deviceQuery, so a later question does
        // not change the interface every host implements. "controls" is what ce.panel.snapshot walks.
        cb.panelQuery = [this] (const juce::String& kind, const juce::var&) -> juce::var
        {
            if (kind != "controls") return {};
            juce::Array<juce::var> names;
            for (const auto& n : scriptValues.controlNames()) names.add (n);
            return juce::var (names);
        };

        cb.deviceWrite = [this] (const juce::String& parameterId, const juce::var& value,
                                 const juce::String& roleIn) -> bool
        {
            if (parameterId.isEmpty()) return false;
            const auto role = roleIn.isEmpty() ? juce::String ("mainSynth") : roleIn;
            auto* req = new juce::DynamicObject();
            req->setProperty ("deviceRole", role);
            req->setProperty ("parameterId", parameterId);
            req->setProperty ("value", value);
            req->setProperty ("dryRun", false);      // actually send it
            const auto result = deviceService.compileParameterMessage (juce::var (req), true);
            auto* obj = result.getDynamicObject();
            if (obj != nullptr && (bool) obj->getProperty ("ok")) return true;
            // A parameter the profile does not have, and a device no profile is chosen for, both
            // answered false without a word. Each is said, in the words the editor's runtime says it
            // in (CE/web/src/CE_Application/scripting/deviceWords.js;
            // test/deviceParameterTable.test.js holds the two to one text). A parameter the script
            // declared never comes here: BridgeScriptHost sends it without a profile.
            const auto error = obj != nullptr ? obj->getProperty ("error").toString() : juce::String();
            if (error.startsWith ("Unknown parameter: "))
                scriptLogLine ("[script] ce.device.write: \"" + parameterId + "\" is not a parameter of the "
                               + role
                               + " profile, so nothing was sent.");
            else if (error.startsWith ("No device profile mapped for role: "))
                scriptLogLine ("[script] ce.device.write: no device profile is chosen for " + role + ", so \""
                               + parameterId
                               + "\" was not sent. A parameter declared with ce.device.defineParameter is sent without one.");
            return false;
        };

        // setVariable / setTiming. The override goes onto this project's ROLE MAPPING, merged over
        // the profile's defaults on the way to every recipe — a profile is a shared document and
        // two panels driving two units of the same synth must not have to edit it to disagree
        // about a device id.
        //
        // A name left out, a role no profile is chosen for, a value that is no number, and a number
        // used as the nearest whole one in range each answered false or was stored without a word,
        // text and all. Each is said now, in the editor's runtime's words and order (deviceWords.js;
        // test/deviceOverrides.test.js holds the two to them), the last once per name.
        cb.deviceSet = [this] (const juce::String& kind, const juce::String& nameIn,
                               const juce::var& value, const juce::String& roleIn) -> bool
        {
            const auto role = roleIn.isEmpty() ? juce::String ("mainSynth") : roleIn;
            const bool wantVars = kind == "variable";
            if (! wantVars && kind != "timing") return false;
            const juce::String label = wantVars ? "setVariable" : "setTiming";
            const auto name = nameIn.trim();
            if (name.isEmpty())
            {
                scriptLogLine ("[script] ce.device." + label + ": a name is required, so nothing was changed.");
                return false;
            }

            const auto session = deviceService.getSessionState();
            auto* sessionObj = session.getDynamicObject();
            const auto record = sessionObj != nullptr ? sessionObj->getProperty (role) : juce::var();
            auto* recordObj = record.getDynamicObject();
            const auto profileId = recordObj != nullptr ? recordObj->getProperty ("profileId").toString()
                                                        : juce::String();
            if (profileId.isEmpty())
            {
                scriptLogLine ("[script] ce.device." + label + ": no device profile is chosen for " + role
                               + ", so nothing was changed.");
                return false;
            }
            const auto read = deviceOverrideValue (label, name, value, 0, wantVars ? 127 : 60000);
            if (! read.ok)
            {
                scriptLogLine ("[script] " + read.refused);
                return false;
            }
            if (read.said.isNotEmpty() && deviceOverrideWarned.insert (label + "/" + role + "/" + name).second)
                scriptLogLine ("[script] " + read.said + " This is said only the first time.");

            // Carried forward whole: setDeviceRoleMapping replaces the mapping, so dropping the
            // ports here would silently unplug the device this call is about.
            auto* req = new juce::DynamicObject();
            req->setProperty ("role", role);
            req->setProperty ("profileId", profileId);
            if (recordObj != nullptr)
                for (const char* key : { "midiDestination", "midiInput", "syncDirection" })
                    req->setProperty (key, recordObj->getProperty (key));

            const char* slot = wantVars ? "variables" : "timingOverrides";
            auto* merged = new juce::DynamicObject();
            if (recordObj != nullptr)
                if (auto* existing = recordObj->getProperty (slot).getDynamicObject())
                    for (const auto& e : existing->getProperties())
                        merged->setProperty (e.name, e.value);
            merged->setProperty (juce::Identifier (name), read.value);
            req->setProperty (slot, juce::var (merged));
            if (recordObj != nullptr)
                req->setProperty (wantVars ? "timingOverrides" : "variables",
                                  recordObj->getProperty (wantVars ? "timingOverrides" : "variables"));

            const auto result = deviceService.setDeviceRoleMapping (juce::var (req));
            auto* obj = result.getDynamicObject();
            return obj == nullptr || (bool) obj->getProperty ("ok");
        };

        cb.deviceQuery = [this] (const juce::String& kind, const juce::var& payload) -> juce::var
        {
            auto* p = payload.getDynamicObject();
            auto role = p != nullptr ? p->getProperty ("role").toString() : juce::String();
            if (role.isEmpty()) role = "mainSynth";

            const auto session = deviceService.getSessionState();
            auto* sessionObj = session.getDynamicObject();
            const auto record = sessionObj != nullptr ? sessionObj->getProperty (role) : juce::var();
            auto* recordObj = record.getDynamicObject();
            const auto state = recordObj != nullptr ? recordObj->getProperty ("state").toString() : juce::String();
            const bool ready = state == "ready";

            if (kind == "connected")
                return juce::var (ready);

            // ports() — what is actually plugged in. connected(role) only answers yes/no for a role
            // somebody configured in advance; this enumerates the real ports, so a panel can offer
            // a choice or notice a device that showed up. Both directions come back as one flat
            // list with a `direction` field, because "everything I could reach" is the question,
            // and `opts.direction` narrows it.
            if (kind == "ports")
            {
                const auto wanted = p != nullptr ? p->getProperty ("direction").toString().toLowerCase()
                                                 : juce::String();
                juce::Array<juce::var> out;

                const auto addAll = [&] (const juce::var& list, const char* dir, const char* mappingKey)
                {
                    auto* arr = list.getArray();
                    if (arr == nullptr) return;
                    for (const auto& item : *arr)
                    {
                        auto* src = item.getDynamicObject();
                        if (src == nullptr) continue;
                        const auto id = src->getProperty ("id").toString();
                        const auto type = src->getProperty ("type").toString();

                        // Which role is currently using this port, or "". A field rather than a
                        // cross-reference the script has to build for itself.
                        juce::String usedBy;
                        if (auto* sessionRoles = session.getDynamicObject())
                            for (const auto& entry : sessionRoles->getProperties())
                                if (auto* rec = entry.value.getDynamicObject())
                                    if (auto* port = rec->getProperty (mappingKey).getDynamicObject())
                                        if (port->getProperty ("id").toString() == id)
                                        { usedBy = entry.name.toString(); break; }

                        auto* o = new juce::DynamicObject();
                        o->setProperty ("id", id);
                        o->setProperty ("name", src->getProperty ("name").toString());
                        o->setProperty ("direction", dir);
                        o->setProperty ("type", type);
                        // The placeholder rows the service always lists are choices, not hardware,
                        // and so are the internal cables and the simulated device. All are reported —
                        // they are what a mapping can be set to — but a script asking "did a device
                        // show up" wants this flag, not a list of magic type strings to compare against.
                        o->setProperty ("hardware", type == "hardwareOutput" || type == "hardwareInput");
                        o->setProperty ("role", usedBy);
                        out.add (juce::var (o));
                    }
                };

                if (wanted != "out" && wanted != "output")
                    addAll (deviceService.listMidiInputs(), "in", "midiInput");
                if (wanted != "in" && wanted != "input")
                    addAll (deviceService.listMidiDestinations(), "out", "midiDestination");
                return juce::var (out);
            }

            // The LAST KNOWN value — what the synth most recently told us, from a dump or a
            // parameter message. Not a live query: asking the synth is asynchronous and this verb
            // is not. Void when it has never been reported, which is not the same as zero.
            if (kind == "read")
            {
                const auto id = p != nullptr ? p->getProperty ("id").toString() : juce::String();
                if (id.isEmpty()) return {};
                auto* runtime = deviceService.getRuntimeState().getDynamicObject();
                if (runtime == nullptr) return {};
                auto* forRole = runtime->getProperty (role).getDynamicObject();
                if (forRole == nullptr) return {};
                const juce::Identifier key (id);
                return forRole->hasProperty (key) ? forRole->getProperty (key) : juce::var();
            }

            // Preset recall and readback. `recallPreset` goes through the service, which compiles
            // the profile's own action and sends it — the same door the editor's librarian uses, so
            // a preset recalled window-closed addresses the patch a preset recalled window-open
            // does. `preset` answers from what has been SEEN (a recall going out, a Program Change
            // coming in) rather than by asking the instrument, which almost none can be asked.
            if (kind == "recallPreset")
            {
                const auto slot = p != nullptr ? p->getProperty ("slot") : juce::var (0);
                auto* request = new juce::DynamicObject();
                request->setProperty ("deviceRole", role);
                request->setProperty ("slot", slot);
                request->setProperty ("dryRun", false);
                auto result = deviceService.compilePresetRecallAction (juce::var (request), true);

                auto* answered = result.getDynamicObject();
                if (answered != nullptr && answered->getProperty ("ok").equals (juce::var (true)))
                {
                    currentPresetSlot[role] = static_cast<int> (answered->getProperty ("slot"));
                    currentPresetSource[role] = "panel";
                    return result;
                }

                // A recall that recalled nothing answered { ok: false } without a word. Said as the
                // editor says it (CE/web/.../presetWords.js and panelRuntime's recallPresetImpl):
                // the slot as it reads it, a role with no profile, and else the engine's own reason,
                // which is the editor's local engine's too.
                const double asNumber = slot.isString() ? slot.toString().getDoubleValue() : static_cast<double> (slot);
                const bool isNumber = slot.isInt() || slot.isInt64() || slot.isDouble() || (slot.isString() && slot.toString().trim().containsOnly ("0123456789.-+eE"));
                if (! isNumber || ! std::isfinite (asNumber) || juce::roundToInt (asNumber) < 0)
                    scriptLogLine ("[script] recallPreset(slot): slot must be an integer >= 0.");
                else if (deviceService.engineForRole (role) == nullptr)
                    scriptLogLine ("[script] recallPreset(" + juce::String (juce::roundToInt (asNumber)) + "): no device profile is chosen for "
                                   + role + ", so nothing was recalled.");
                else
                    scriptLogLine ("[script] recallPreset(" + juce::String (juce::roundToInt (asNumber)) + "): "
                                   + (answered != nullptr ? answered->getProperty ("error").toString() : juce::String ("nothing was recalled.")));
                return result;
            }

            if (kind == "preset")
            {
                const auto slotIt = currentPresetSlot.find (role);
                const int slot = slotIt != currentPresetSlot.end() ? slotIt->second : -1;
                auto* out = new juce::DynamicObject();
                out->setProperty ("role", role);
                out->setProperty ("slot", slot);
                const auto sourceIt = currentPresetSource.find (role);
                out->setProperty ("source", sourceIt != currentPresetSource.end() ? sourceIt->second : juce::String());
                // -1 means nothing has told us yet, and the name/bank fields would be a guess.
                if (slot < 0)
                {
                    out->setProperty ("program", -1);
                    out->setProperty ("name", juce::String());
                    out->setProperty ("category", juce::String());
                    out->setProperty ("bankId", juce::String());
                    out->setProperty ("bankLabel", juce::String());
                    out->setProperty ("writable", true);
                    return juce::var (out);
                }

                auto* engine = deviceService.engineForRole (role);
                const auto info = engine != nullptr
                    ? engine->presetSlotInfo (slot)
                    : conspire::device::DeviceProfileEngine::PresetSlotInfo{};
                out->setProperty ("program", info.program);
                out->setProperty ("name", info.catalogName);
                out->setProperty ("category", info.category);
                out->setProperty ("bankId", info.bankId);
                out->setProperty ("bankLabel", info.bankLabel);
                out->setProperty ("writable", info.writable);
                return juce::var (out);
            }

            if (kind == "profile")
            {
                const auto profileId = recordObj != nullptr ? recordObj->getProperty ("profileId").toString()
                                                            : juce::String();
                if (profileId.isEmpty()) return {};   // no profile mapped — nil, not an empty object

                juce::String name = profileId;
                if (auto* list = deviceService.listProfiles().getArray())
                    for (const auto& item : *list)
                        if (auto* o = item.getDynamicObject())
                            if (o->getProperty ("id").toString() == profileId)
                                name = o->getProperty ("name").toString();

                auto* out = new juce::DynamicObject();
                out->setProperty ("id", profileId);
                out->setProperty ("name", name);
                out->setProperty ("role", role);
                out->setProperty ("connected", ready);
                out->setProperty ("state", state.isNotEmpty() ? state : juce::String ("unknown"));
                return juce::var (out);
            }

            // The profile DOCUMENT, rather than the catalogue row `profile` answers from. Every
            // question below needs the authored JSON: what the recipes interpolate, what the
            // profile claims it can do, what messages it can build.
            const auto profileDocument = [&] () -> juce::var
            {
                const auto profileId = recordObj != nullptr ? recordObj->getProperty ("profileId").toString()
                                                            : juce::String();
                if (profileId.isEmpty()) return {};
                auto* q = new juce::DynamicObject();
                q->setProperty ("profileId", profileId);
                const auto got = deviceService.getProfileSource (juce::var (q));
                auto* gotObj = got.getDynamicObject();
                if (gotObj == nullptr) return {};
                const auto text = gotObj->getProperty ("source").toString();
                if (text.isEmpty()) return {};
                return juce::JSON::parse (text);
            };

            // variables / timing read as their EFFECTIVE values: the profile's defaults with this
            // project's role-mapping overrides on top. That precedence is the send path's own —
            // a write goes to the mapping, never to the profile, because a profile is shared.
            if (kind == "variables" || kind == "timing")
            {
                const bool wantVars = kind == "variables";
                const auto doc = profileDocument();
                auto* docObj = doc.getDynamicObject();
                if (docObj == nullptr && recordObj == nullptr) return {};

                auto* out = new juce::DynamicObject();
                const auto merge = [&] (const juce::var& src)
                {
                    if (auto* o = src.getDynamicObject())
                        for (const auto& e : o->getProperties())
                            out->setProperty (e.name, e.value);
                };
                if (docObj != nullptr) merge (docObj->getProperty (wantVars ? "variables" : "timing"));
                if (recordObj != nullptr)
                    merge (recordObj->getProperty (wantVars ? "variables" : "timingOverrides"));
                return juce::var (out);
            }

            // What the profile says it can do, in ITS OWN WORDS. Not a boolean: real profiles
            // answer "complete", "partial" and "notImplemented" but also "filter-block-rq1", so a
            // yes/no would be a guess wearing the clothes of a fact.
            if (kind == "coverage")
            {
                const auto doc = profileDocument();
                auto* docObj = doc.getDynamicObject();
                if (docObj == nullptr) return {};
                const auto coverage = docObj->getProperty ("coverage");
                auto* covObj = coverage.getDynamicObject();
                if (covObj == nullptr) return {};

                const auto feature = p != nullptr ? p->getProperty ("feature").toString() : juce::String();
                if (feature.isEmpty()) return coverage;
                for (const auto& e : covObj->getProperties())
                    if (e.name.toString().equalsIgnoreCase (feature)) return e.value;
                return {};
            }

            // ce.ci: one MIDI-CI command for the device layer's session (DeviceProfileService::ciCommand).
            // Answers at once; what the device says comes later as the "__ciReply" event.
            if (kind == "ci") return deviceService.ciCommand (payload);

            // ce.osc: the panel's OSC transport, kept with the device layer (Osc/OscService.h). The
            // user's yes for the network is kept per panel, so the panel is named here.
            if (kind == "osc")
            {
                juce::var q = payload.isObject() ? payload : juce::var (new juce::DynamicObject());
                if (auto* o = q.getDynamicObject()) o->setProperty ("panel", oscPanelKey());
                return deviceService.oscCommand (q);
            }

           #if CONSPIRE_VALUE_LAYER
            // ce.daw: what the DAW is and sees, and the changes a script may make to it.
            if (kind == "daw") return dawQuery (payload, false);
           #endif
            // origin(): who made the change the running handler is for; nothing outside one.
            if (kind == "origin") return scriptOrigin.isEmpty() ? juce::var() : juce::var (scriptOrigin);

            // ce.mpe.listen: how the input decoder reads MPE from a role ("" for every input); no
            // opts stops reading it. Answered here, on the thread the decoder is fed on.
            if (kind == "mpeListen")
            {
                auto* p = payload.getDynamicObject();
                if (p == nullptr) return false;
                midiInDecoder.listen (p->getProperty ("role").toString(), p->getProperty ("opts"));
                return true;
            }

            // ce.patch: the profile's `patch` section, as the author wrote it (which dumps make a
            // patch, how to store a slot). Void when the profile has none, and ce.patch works out the
            // rest from the parameters.
            if (kind == "patch")
            {
                const auto doc = profileDocument();
                if (auto* docObj = doc.getDynamicObject())
                    return docObj->getProperty ("patch");
                return {};
            }

            // ce.verify: the dumps as the profile wrote them, what asks for each, every parameter's
            // encoding (how many payload bytes it reads) and the gap between messages, from which
            // verifyCore.js works out which dump holds a parameter and how long a dump should be.
            if (kind == "dumpLayout")
            {
                const auto doc = profileDocument();
                auto* docObj = doc.getDynamicObject();
                if (docObj == nullptr) return {};
                auto* out = new juce::DynamicObject();
                out->setProperty ("dumps", docObj->getProperty ("dumpDefinitions"));
                out->setProperty ("requests", docObj->getProperty ("requests"));
                auto* encodings = new juce::DynamicObject();
                if (auto* arr = docObj->getProperty ("parameters").getArray())
                    for (const auto& item : *arr)
                        if (auto* o = item.getDynamicObject())
                            if (const auto id = o->getProperty ("id").toString(); id.isNotEmpty() && o->hasProperty ("encoding"))
                                encodings->setProperty (juce::Identifier (id), o->getProperty ("encoding"));
                out->setProperty ("encodings", juce::var (encodings));
                // The effective gap, as "timing" reads it: the profile's, with the mapping's on top.
                juce::var gap;
                if (auto* timing = docObj->getProperty ("timing").getDynamicObject())
                    gap = timing->getProperty ("minDelayBetweenMessagesMs");
                if (recordObj != nullptr)
                    if (auto* overrides = recordObj->getProperty ("timingOverrides").getDynamicObject())
                        if (overrides->hasProperty ("minDelayBetweenMessagesMs"))
                            gap = overrides->getProperty ("minDelayBetweenMessagesMs");
                out->setProperty ("gapMs", gap);
                return juce::var (out);
            }

            // ce.patch: when a patch was kept. The engines have no clock of their own that is a date.
            // UTC in the panel view's form (toISOString), so the two sort together as text.
            if (kind == "now")
            {
                const auto local = juce::Time::getCurrentTime();
                const juce::Time utc (local.toMilliseconds() - (juce::int64) local.getUTCOffsetSeconds() * 1000);
                return juce::String::formatted ("%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", utc.getYear(), utc.getMonth() + 1,
                                                utc.getDayOfMonth(), utc.getHours(), utc.getMinutes(), utc.getSeconds(),
                                                utc.getMilliseconds());
            }

            // The ids of what a profile can build or ask for.
            // The dumps the profile defines, by id: what requestDump, sendDump and buildDump take
            // (BridgeScriptHost::unknownDumpKind). Void, not empty, when there is no document to
            // say, so a kind is not refused for want of one.
            if (kind == "dumps")
            {
                const auto doc = profileDocument();
                auto* docObj = doc.getDynamicObject();
                if (docObj == nullptr) return {};
                juce::Array<juce::var> out;
                if (auto* arr = docObj->getProperty ("dumpDefinitions").getArray())
                    for (const auto& item : *arr)
                        if (auto* o = item.getDynamicObject())
                            if (const auto id = o->getProperty ("id").toString(); id.isNotEmpty())
                                out.add (juce::var (id));
                return juce::var (out);
            }

            // The dump a request answers with: requestDump(kind, fn) waits for it under that id,
            // which is the one its answer arrives under. Void for a kind that is no request.
            if (kind == "answers")
            {
                const auto wanted = p != nullptr ? p->getProperty ("request").toString() : juce::String();
                const auto doc = profileDocument();
                if (auto* docObj = doc.getDynamicObject())
                    if (auto* arr = docObj->getProperty ("requests").getArray())
                        for (const auto& item : *arr)
                            if (auto* o = item.getDynamicObject(); o != nullptr && o->getProperty ("id").toString() == wanted)
                            {
                                auto* response = o->getProperty ("response").getDynamicObject();
                                const auto dump = response != nullptr ? response->getProperty ("dump").toString()
                                                                      : o->getProperty ("expectedDump").toString();
                                return dump.isNotEmpty() ? juce::var (dump) : juce::var();
                            }
                return {};
            }

            // How long requestDump(kind, fn) waits by default: every try the profile allows
            // (timeoutMs, sent 1 + retries times by the service), and never less than the 3000 ms it
            // always waited. A fixed 3000 ms timed out an AN1x request whose own timeout is 4000 ms.
            // The same sum as requestWaitMs in panelRuntime.js. Void for a kind that is no request.
            if (kind == "answerWaitMs")
            {
                const auto wanted = p != nullptr ? p->getProperty ("request").toString() : juce::String();
                const auto doc = profileDocument();
                if (auto* docObj = doc.getDynamicObject())
                    if (auto* arr = docObj->getProperty ("requests").getArray())
                        for (const auto& item : *arr)
                            if (auto* o = item.getDynamicObject(); o != nullptr && o->getProperty ("id").toString() == wanted)
                            {
                                const auto timeoutMs = o->hasProperty ("timeoutMs") ? juce::jmax (1, (int) o->getProperty ("timeoutMs")) : 2000;
                                const auto retries = o->hasProperty ("retries") ? juce::jmax (0, (int) o->getProperty ("retries")) : 0;
                                return juce::var (juce::jmax (3000, timeoutMs * (1 + retries) + 500));
                            }
                return {};
            }

            if (kind == "recipes" || kind == "requests")
            {
                const auto doc = profileDocument();
                auto* docObj = doc.getDynamicObject();
                juce::Array<juce::var> out;
                if (docObj != nullptr)
                    if (auto* arr = docObj->getProperty (kind == "recipes" ? "messageRecipes" : "requests").getArray())
                        for (const auto& item : *arr)
                            if (auto* o = item.getDynamicObject())
                            {
                                const auto id = o->getProperty ("id").toString();
                                if (id.isNotEmpty()) out.add (juce::var (id));
                            }
                return juce::var (out);
            }

            if (kind == "parameters" || kind == "parameter")
            {
                auto* query = new juce::DynamicObject();
                query->setProperty ("deviceRole", role);
                // listProfileParameters pages; a script asking "what does this synth have" wants
                // the lot, so ask for the service's maximum rather than its default page.
                query->setProperty ("limit", 500);
                if (p != nullptr)
                {
                    for (const char* key : { "query", "group", "type", "access" })
                        if (p->getProperty (key).isString())
                            query->setProperty (juce::Identifier (key), p->getProperty (key));
                    if (kind == "parameters" && p->getProperty ("limit").isInt())
                        query->setProperty ("limit", p->getProperty ("limit"));
                }

                const auto result = deviceService.listProfileParameters (juce::var (query));
                auto* resultObj = result.getDynamicObject();
                if (resultObj == nullptr || ! (bool) resultObj->getProperty ("ok"))
                    return kind == "parameters" ? juce::var (juce::Array<juce::var>()) : juce::var();

                const auto parameters = resultObj->getProperty ("parameters");
                if (kind == "parameters") return parameters;

                const auto wanted = p != nullptr ? p->getProperty ("id").toString() : juce::String();
                if (auto* arr = parameters.getArray())
                    for (const auto& item : *arr)
                        if (auto* o = item.getDynamicObject())
                            if (o->getProperty ("id").toString() == wanted)
                                return item;
                return {};   // no such parameter — nil, which is what the contract promises
            }

            return {};
        };
        // runAction / emitEvent are left unset on purpose: BridgeScriptHost routes them to the
        // ScriptRuntime, which resolves them against the loaded scripts. Stubbing them here is
        // what made run() and emit() silent no-ops in the shipped plugin.
        cb.log = [this] (const juce::String& msg, const juce::var& value)
        {
            scriptLogLine ("[script] " + msg + (value.isVoid() ? juce::String() : " " + juce::JSON::toString (value)));
        };
        // ce.storage settings. The plugin has no .conspire to write, so they live in memory and ride
        // along in the DAW project state the processor already saves (see getStateInformation).
        // ce.time. The playhead is already captured on the audio thread into plain atomics
        // (captureHostPosition); this just reshapes the snapshot into the contract's vocabulary.
        // `valid` is the host's own answer, so a DAW that reports no position gives the script
        // valid=false rather than a plausible-looking 120bpm it never measured.
        cb.transportState = [this] () -> juce::var
        {
            const auto pos = hostPosition();
            auto* o = new juce::DynamicObject();
            o->setProperty ("valid", pos.valid);
            o->setProperty ("playing", pos.valid && pos.playing);
            o->setProperty ("recording", pos.valid && pos.recording);
            if (pos.valid && pos.hasTempo) o->setProperty ("bpm", pos.bpm);
            o->setProperty ("beats", pos.valid && pos.hasPpq ? pos.ppqPosition : 0.0);
            o->setProperty ("beatsPerBar", pos.valid && pos.hasTimeSig && pos.timeSigNumerator > 0
                                             ? pos.timeSigNumerator : 4);
            o->setProperty ("source", "host");
            return juce::var (o);
        };
        // Both scopes are this instance's own and ride in the DAW project state: "panel" scope as
        // it is, "local" scope under this machine's id, so it applies on no other (see
        // scriptMachineId). Window open, the page reads and writes these same two sets
        // (scriptStoresForPage, applyScriptSettingFromPage).
        cb.saveSetting = [this] (const juce::String& key, const juce::var& value, const juce::String& store)
        {
            settingsFor (store).set (key, value);
            noteScriptSettingsChanged();
        };
        cb.loadSetting = [this] (const juce::String& key, const juce::String& store)
        {
            return settingsFor (store).getWithDefault (key, juce::var());
        };
        cb.listSettings = [this] (const juce::String& store)
        {
            const auto& set = settingsFor (store);
            juce::Array<juce::var> keys;
            for (int i = 0; i < set.size(); ++i) keys.add (set.getName (i).toString());
            return juce::var (keys);
        };
        cb.forgetSetting = [this] (const juce::String& key, const juce::String& store)
        {
            auto& set = settingsFor (store);
            if (! set.contains (key)) return false;      // so "cleaned up" reads differently from
            set.remove (key);                            // "there was nothing there"
            noteScriptSettingsChanged();
            return true;
        };
        // Both stores are real here: the project state carries both.
        cb.settingsAvailable = [] (const juce::String&) { return true; };
        cb.startTimer = [this] (const juce::String& id, int intervalMs) { scriptTimers.start (id, intervalMs); };
        cb.stopTimer  = [this] (const juce::String& id) { scriptTimers.stop (id); };

        scriptHost = std::make_unique<BridgeScriptHost> (std::move (cb));
        scriptRuntime = std::make_unique<ScriptRuntime> (*scriptHost);
        scriptHost->attachRuntime (scriptRuntime.get());
        scriptRuntime->setErrorLogger ([this] (const juce::String& line) { scriptLogLine ("[script-error] " + line); });
       #if CONSPIRE_VALUE_LAYER
        scriptRuntime->setActivityCallback ([this] { scriptStateDirty.store (true); });
       #endif

        // Fire onTimer({ id }) on the message thread when a script timer elapses.
        scriptTimers.setFireCallback ([this] (const juce::String& id)
        {
            // The WebView owns script execution while the editor is open. Dispatching the native
            // timer too would run the same handler twice and can send duplicate MIDI notes.
            if (scriptRuntime == nullptr || getActiveEditor() != nullptr) return;
            auto* info = new juce::DynamicObject();
            info->setProperty ("id", id);
            scriptRuntime->dispatchEvent ("onTimer", "", juce::var (info));
        });

       #if CONSPIRE_VALUE_LAYER
        // Map control script-path <-> bound parameter, both directions: setValue routes bound writes to
        // the APVTS; an incoming dump fills the mirror by deviceParameterId. Built once from the panel.
        for (const auto& desc : panelParams)
        {
            if (desc.path.isNotEmpty())
            {
                scriptBoundParamByPath[desc.path] = desc.id;
                if (desc.path.endsWithIgnoreCase (".value"))
                    scriptBoundParamByPath[desc.path.dropLastCharacters (6)] = desc.id;
            }
            if (desc.deviceParameterId.isNotEmpty() && desc.path.isNotEmpty())
                scriptDumpParamPaths[desc.deviceParameterId] = desc.path;
        }
        installScriptDeviceCallback();   // receive window-closed device events (PlayerHost owns it open)
        // OSC learn: a panel whose controls follow OSC addresses listens on its port from the start.
        readOscBindings();
        listenForOscBindings (oscPortRestored.exchange (0));
       #endif

        // Third-party modules FIRST — a module that is not installed cannot be enabled, and the
        // exporter bundles a copy of each one this panel uses into the document precisely because
        // a shipped plugin has no CONspire install to read them from.
        const auto extensions = conspire::scripting::ScriptRuntime::extensionsFromPanel (scriptValues.panel());
        if (extensions.isArray())
        {
            scriptRuntime->setExtensionModules (extensions);
            juce::StringArray ids;
            for (const auto& e : *extensions.getArray())
                if (auto* o = e.getDynamicObject())
                    ids.add (o->getProperty ("id").toString() + "@" + o->getProperty ("version").toString());
            scriptLogLine ("bundled modules: " + ids.joinIntoString (", "));
        }

        // Then the panel's declared modules, still BEFORE loadScripts — a script's top-level code
        // runs during the load, so the gate has to already be in place. The exporter resolves
        // `auto` and bakes an explicit list into the panel, so what arrives here is either a real
        // list or nothing (nothing = every module on, which is what an unmigrated panel gets).
        const auto declaredModules = conspire::scripting::ScriptRuntime::modulesFromPanel (scriptValues.panel());
        scriptRuntime->setEnabledModules (declaredModules);
        if (! declaredModules.isEmpty())
            scriptLogLine ("scripting modules: " + declaredModules.joinIntoString (", "));

        // "panel" scope starts from the settings the author saved into the document, as it does in
        // the editor and as the page did window open. A restored project replaces them after.
        if (scriptSettings.isEmpty())
            if (auto* scripting = scriptValues.panel().getProperty ("scripting", {}).getDynamicObject())
                settingsFromVar (scriptSettings, scripting->getProperty ("settings"));

        const auto loaded = conspire::gatherPanelScripts (scriptValues.panel());
        scriptRuntime->loadScripts (loaded);
        for (const auto& f : scriptRuntime->failedScripts())
            scriptLogLine ("[script-error] script '" + (f.name.isNotEmpty() ? f.name : f.id)
                           + "' (" + f.language + ") is INACTIVE — " + f.message);
        scriptRuntime->onPanelLoad();   // window-closed init phase (before any GUI exists)
       #if CONSPIRE_VALUE_LAYER
        refreshScriptStateCache();
        scriptRuntimeReady.store (true);
       #endif
        const auto failedCount = (int) scriptRuntime->failedScripts().size();
        scriptLogLine ("runtime ready — " + juce::String (scriptRuntime->loadedScriptCount()) + " script(s) loaded"
                       + (failedCount > 0 ? ", " + juce::String (failedCount) + " FAILED" : juce::String())
                       + " (window-closed active)");
    }

    conspire::PanelValueModel scriptValues;
    /** Which panel a yes for the network is for: its name, as the window names it too (a saved panel
        keeps no id), so the window open and shut ask once between them. */
    juce::String oscPanelKey() const
    {
        const auto& doc = scriptValues.panel();
        const auto name = doc.getProperty ("name", juce::var()).toString();
        return name.isNotEmpty() ? name : doc.getProperty ("id", "panel").toString();
    }
    // origin(): who made the change the handlers dispatched now are for. Set by OriginScope around
    // each dispatch that has a "who": the DAW, the synth, a project being opened.
    juce::String scriptOrigin;
    struct OriginScope
    {
        OriginScope (juce::String& slotIn, const juce::String& now) : slot (slotIn), previous (slotIn) { slot = now; }
        ~OriginScope() { slot = previous; }
        juce::String& slot;
        juce::String previous;
    };
    std::unique_ptr<conspire::scripting::BridgeScriptHost> scriptHost;
    std::unique_ptr<conspire::scripting::ScriptRuntime> scriptRuntime;
    // The MIDI a device sends, decoded once for the window-shut scripts (Scripting/MidiInDecoder.h),
    // and the timer that lets a thinned bend or a lone NRPN coarse half go when its time comes.
    conspire::scripting::MidiInDecoder midiInDecoder;
   #if CONSPIRE_VALUE_LAYER
    juce::TimedCallback midiInFlushTimer { [this] { flushMidiIn(); } };   // flushMidiIn is the value layer's
   #endif
    // Declared after scriptRuntime so it is destroyed FIRST (stops its juce::Timer before the
    // runtime the fire callback references goes away).
    conspire::scripting::TimerManager scriptTimers;
    // ce.storage settings. The plugin cannot write the .conspire, so these live here and are saved
    // with the DAW project alongside the scripts' own onDawSaveState data.
    juce::NamedValueSet scriptSettings;
   #if CONSPIRE_VALUE_LAYER
    // DAWs may call state methods off the message thread. Engines and NamedValueSet stay on the
    // message thread; host callbacks exchange only immutable JSON under this short lock.
    juce::SpinLock scriptStateLock;
    juce::String cachedScriptStateJson { "{}" };
    juce::String cachedScriptSettingsJson { "{}" };
    juce::String cachedScriptLocalJson { "{}" };
    juce::String pendingScriptStateJson, pendingScriptSettingsJson, pendingScriptLocalJson;
    bool pendingScriptStatePresent = false;
    bool pendingScriptSettingsPresent = false;
    bool pendingScriptLocalPresent = false;
    bool refreshingScriptState = false;
    std::atomic<bool> scriptRuntimeReady { false };
    std::atomic<bool> scriptRestorePending { false };
    std::atomic<bool> scriptStateDirty { false };
    // True while the window's page has handed over its scripts' state (applyDawStateFromPage): the
    // page's scripts are the ones running, so theirs is what the project saves, and the window-shut
    // engines' must not overwrite it. Message thread only.
    bool pageOwnsScriptState = false;
   #endif
    // …and "local" scope: this machine only, and this instance only. It is not the panel's to carry
    // — a session handed to somebody else should carry the patch, not the sender's MIDI port choice
    // — so it rides in the project state under this machine's id (scriptMachineId) and is applied
    // on that machine alone; what other machines stored is carried through unread.
    //
    // Until October 2026 this was one properties file for the plugin as a whole, keyed by panel id,
    // so every instance of a panel on the machine read and wrote the same values: two copies in one
    // DAW, a standalone beside a plug-in, each overwrote the other's MIDI port choice. And the page,
    // window open, kept its own copy in the WebView's localStorage instead.
    juce::NamedValueSet localSettings;
    juce::var otherMachinesLocal;   // { machineId: { key: value } } for every machine but this one

    juce::NamedValueSet& settingsFor (const juce::String& store) { return store == "local" ? localSettings : scriptSettings; }

    /** A setting moved: the saved-state cache is rebuilt on the next timer tick. */
    void noteScriptSettingsChanged()
    {
       #if CONSPIRE_VALUE_LAYER
        scriptStateDirty.store (true);
       #endif
    }

    static juce::var settingsToVar (const juce::NamedValueSet& set)
    {
        auto* o = new juce::DynamicObject();
        for (int i = 0; i < set.size(); ++i) o->setProperty (set.getName (i), set.getValueAt (i));
        return juce::var (o);
    }

    static void settingsFromVar (juce::NamedValueSet& set, const juce::var& from)
    {
        set.clear();
        if (auto* o = from.getDynamicObject())
            for (const auto& p : o->getProperties()) set.set (p.name, p.value);
    }

    /** This machine, as "local" scope means it: an id made once and kept beside the app's own
        preferences. JUCE's getUniqueDeviceID would do, but on Linux it runs cat and lscpu as child
        processes, which a plug-in has no business doing inside a DAW. If the file cannot be
        written, the computer's name is the next best thing. */
    static juce::String scriptMachineId()
    {
        static const juce::String id = []
        {
            juce::PropertiesFile::Options options;
            options.applicationName     = conspire::product::name;
            options.filenameSuffix      = ".machine";
#if JUCE_LINUX
            options.folderName          = "~/.config/Modus Operandi/CONspire";
#else
            options.folderName          = "Modus Operandi/CONspire";
#endif
            options.osxLibrarySubFolder = "Application Support";
            conspire::SharedPropertiesFile file (options);
            juce::String made;
            const bool kept = file.update ([&made] (juce::PropertySet& values)
            {
                made = values.getValue ("id");
                if (made.isEmpty()) { made = juce::Uuid().toString(); values.setValue ("id", made); }
            });
            return kept && made.isNotEmpty() ? made : juce::SystemStats::getComputerName();
        }();
        return id;
    }

    /** The "local" element of the saved state: every machine's settings, this one's as they are now. */
    juce::var localSettingsForState() const
    {
        auto* all = new juce::DynamicObject();
        if (auto* others = otherMachinesLocal.getDynamicObject())
            for (const auto& p : others->getProperties()) all->setProperty (p.name, p.value);
        all->setProperty (scriptMachineId(), settingsToVar (localSettings));
        return juce::var (all);
    }

    /** …and back: this machine's settings into localSettings, every other machine's kept aside. */
    void localSettingsFromState (const juce::var& saved)
    {
        const juce::Identifier here (scriptMachineId());
        auto* others = new juce::DynamicObject();
        juce::var mine;
        if (auto* all = saved.getDynamicObject())
            for (const auto& p : all->getProperties())
            {
                if (p.name == here) mine = p.value;
                else others->setProperty (p.name, p.value);
            }
        settingsFromVar (localSettings, mine);
        otherMachinesLocal = juce::var (others);
    }

public:
    /** Both of this instance's stores, for the page to start from when the window opens. */
    juce::var scriptStoresForPage() const
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("panel", settingsToVar (scriptSettings));
        o->setProperty ("local", settingsToVar (localSettings));
        return juce::var (o);
    }

    /** What the instance last saved for its scripts, for the page to start from when the window
        opens (its onDawRestoreState runs with it). */
    juce::var scriptDawStateForPage() const
    {
       #if CONSPIRE_VALUE_LAYER
        juce::String json;
        {
            const juce::SpinLock::ScopedLockType lock (scriptStateLock);
            json = cachedScriptStateJson;
        }
        const auto parsed = juce::JSON::parse (json);
        return parsed.isObject() ? parsed : juce::var (new juce::DynamicObject());
       #else
        return juce::var (new juce::DynamicObject());
       #endif
    }

    /** What the page's onDawSaveState handlers would save now, window open. It is what the project
        saves until the window closes, when the window-shut engines are handed it to continue from. */
    void applyDawStateFromPage (const juce::var& state)
    {
       #if CONSPIRE_VALUE_LAYER
        auto json = juce::JSON::toString (state.isObject() ? state : juce::var (new juce::DynamicObject()));
        {
            const juce::SpinLock::ScopedLockType lock (scriptStateLock);
            cachedScriptStateJson = std::move (json);
        }
        pageOwnsScriptState = true;
       #else
        juce::ignoreUnused (state);
       #endif
    }

    /** A project restored while the window is open: set by the editor, so the page hears it too. */
    std::function<void (const juce::var& state)> onDawRestoreForPage;

    /** A write the page made, window open: { store, key, value } or { store, key, forget: true }. */
    void applyScriptSettingFromPage (const juce::var& change)
    {
        const auto key = change.getProperty ("key", {}).toString();
        if (key.isEmpty()) return;
        auto& set = settingsFor (change.getProperty ("store", "panel").toString());
        if ((bool) change.getProperty ("forget", false)) set.remove (key);
        else set.set (key, change.getProperty ("value", {}));
        noteScriptSettingsChanged();
    }

private:
    std::map<juce::String, juce::String> scriptBoundParamByPath;  // control path -> APVTS param id (bound)
    std::map<juce::String, juce::String> scriptDumpParamPaths;    // deviceParameterId -> control path (dump fill)
    std::map<juce::String, float> lastScriptValue;                // change-detect for window-closed onValueChanged
    bool scriptWindowWasOpen = false;
    bool scriptReadyFired = false;
#endif
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlayerAudioProcessor)
};

class PlayerAudioProcessorEditor : public juce::AudioProcessorEditor
                                 , private juce::Timer
{
public:
    explicit PlayerAudioProcessorEditor (PlayerAudioProcessor& p)
        : juce::AudioProcessorEditor (&p),
         #if CONSPIRE_VALUE_LAYER
          host (p.panelFile(), &p.getDeviceService()),
         #else
          host (p.panelFile()),
         #endif
          processor (p)
    {
        addAndMakeVisible (host);
        setResizable (true, true);
        setSize (800, 480);

        // In a DAW, the keys the panel does not use are the DAW's: Space starts its transport while
        // the plug-in has focus. The plug-in's own Standalone window has no host to hand them to.
        host.forwardKeysToHost = p.wrapperType != juce::AudioProcessor::wrapperType_Standalone;

        // A blank window and a drawn one look the same from outside the page, so the log says which
        // it was: the profile folder the webview was given (WebViewProfileFolders.h, the switch for
        // one engine per process included), then when the page answered and when the panel was in
        // it. A window that logs "opened" and nothing after never got a working webview.
        const auto opened = juce::Time::getMillisecondCounterHiRes();
        const auto profile = host.webViewProfile();
        p.webViewLogLine (profile.isEmpty() ? juce::String ("opened, no webview (runtime unavailable)")
                                            : "opened, profile " + profile);
        host.onWebViewStage = [&p, opened, profile] (const juce::String& stage)
        {
            p.webViewLogLine (stage + ", profile " + profile + ", "
                              + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - opened))
                              + " ms after opening");
        };

        // The DAW playhead -> panel push runs whether or not the value layer is compiled
        // in: a Transport set to "Host / DAW" needs it, and that has nothing to do with
        // host parameters. startTimerHz is idempotent, so the value-layer block below
        // asking for the same rate is harmless.
        startTimerHz (30);

       #if CONSPIRE_VALUE_LAYER
        // UI -> host parameter: the user moved a control, so record automation.
        host.onUiParamChange = [&p] (const juce::String& id, float value) { p.setParamFromUi (id, value); };
        host.onUiParamGesture = [&p] (const juce::String& id, bool begin) { if (begin) p.beginUiGesture (id); else p.endUiGesture (id); };
        // UI is ready -> force a full re-push of current parameter values on the next tick, and of
        // what ce.daw reads.
        host.onResyncRequest = [this, &p] { lastPushed.clear(); host.pushDawInfo (p.dawInfoNow()); };
        // ce.daw, window open: the page's scripts read the DAW from what is pushed, and what they
        // change comes back here.
        p.onDawInfoChanged = [this, &p] { host.pushDawInfo (p.dawInfoNow()); };
        p.onDawProgramForPage = [this] (const juce::var& program) { host.pushDawProgram (program); };
        host.onDawCommand = [&p] (const juce::var& command) { p.applyDawCommandFromPage (command); };
        // Total Recall S2: the processor decides WHEN to ask, the panel is WHERE the question goes.
        // Both directions are set here rather than in PlayerHost, because the processor is the only
        // thing that outlives the window and the answer has to be remembered by something that does.
        p.onRestorePrompt = [this] (const juce::String& deviceName) { host.showRestorePrompt (deviceName); };
        host.onRestoreAnswer = [&p] (const juce::String& answer) { p.answerRestorePrompt (answer); };
        // A new instance reads the synth on connect; a reopened project must not be read over.
        host.isSessionRestored = [&p] { return p.wasSessionRestored(); };
       #if CONSPIRE_SCRIPTING
        // ce.storage, window open: the page starts from this instance's stores and writes back to
        // them, so one store serves the window open and closed.
        host.scriptStores = [&p] { return p.scriptStoresForPage(); };
        host.onScriptSetting = [&p] (const juce::var& change) { p.applyScriptSettingFromPage (change); };
        // The DAW-state hooks, window open: the page starts from the instance's saved state, hands
        // back what it would save, and hears a restore that arrives while it is open.
        host.scriptDawState = [&p] { return p.scriptDawStateForPage(); };
        host.onScriptDawState = [&p] (const juce::var& state) { p.applyDawStateFromPage (state); };
        p.onDawRestoreForPage = [this] (const juce::var& state) { host.pushDawRestoreToPage (state); };
       #endif
        seenSessionRestore = p.sessionRestoreGeneration();
        // host parameter -> UI: poll the (atomic) parameter values and push changes to the panel so
        // automation playback moves the on-screen controls. Polling keeps us off the audio thread.
        startTimerHz (30);
       #endif
    }

    ~PlayerAudioProcessorEditor() override
    {
        stopTimer();
       #if CONSPIRE_VALUE_LAYER
        // The processor outlives this window and is holding a lambda that captures `this`. Leaving
        // it set means the next restore prompt calls into a destroyed editor — and the prompt is
        // raised precisely when a window has just been noticed, so it would be a live path rather
        // than a theoretical one. host.onRestoreAnswer needs no such care: it lives on `host`,
        // which is a member and dies here.
        processor.onRestorePrompt = nullptr;
        processor.onDawInfoChanged = nullptr;      // the same lambda-captures-this hazard
        processor.onDawProgramForPage = nullptr;
        // A gesture a script in the window began and never ended must not hold the DAW's parameter.
        processor.endPageScriptGestures();
       #if CONSPIRE_SCRIPTING
        processor.onDawRestoreForPage = nullptr;   // the same lambda-captures-this hazard
       #endif
        // A press the closing window never finished must not hold a DAW parameter in touch mode.
        processor.endAllUiGestures();
       #endif
    }

    void resized() override { host.setBounds (getLocalBounds()); }

private:
    PlayerHost host;

    void timerCallback() override
    {
        pushHostTransportIfChanged();

       #if CONSPIRE_VALUE_LAYER
        // A host restoring state into a window that is already open (a preset switch, an undo of a
        // project load): tell the Player before it runs a startup read over the restored sound.
        if (const int generation = processor.sessionRestoreGeneration(); generation != seenSessionRestore)
        {
            seenSessionRestore = generation;
            host.notifySessionRestored();
        }
        // Each value that moved, saying whether it is the DAW's (ce.daw's automationIn, origin()) or
        // one the panel set itself; the spare parameters too, which the page maps to their controls.
        const auto push = [this] (const juce::String& id)
        {
            if (auto* raw = processor.parameters().getRawParameterValue (id))
            {
                const float value = raw->load();
                auto it = lastPushed.find (id);
                if (it == lastPushed.end() || it->second != value)
                {
                    lastPushed[id] = value;
                    host.pushParamToUi (id, value, ! processor.valueIsOwn (id, value));
                }
            }
        };
        for (const auto& desc : processor.parameterDescriptors()) push (desc.id);
        for (int slot = 1; slot <= processor.spareParameterCount(); ++slot) push ("spare" + juce::String (slot));
       #endif
    }

    // 30 pushes a second while the DAW rolls is fine; 30 a second while it sits stopped at
    // the same bar is not, so a snapshot identical to the last one is dropped. Position is
    // compared exactly rather than with an epsilon: a playing host changes ppq every block,
    // and a stopped one repeats the same double bit-for-bit.
    void pushHostTransportIfChanged()
    {
        const auto snap = processor.hostPosition();
        if (! snap.valid)
        {
            // Nothing from the host. Tell the panel once so a Transport following it can
            // drop its lock indicator, then stay quiet.
            if (! sentHostUnavailable)
            {
                sentHostUnavailable = true;
                hasLastHostSnap = false;
                host.pushHostTransport ({});
            }
            return;
        }
        sentHostUnavailable = false;

        if (hasLastHostSnap
            && lastHostSnap.playing == snap.playing
            && lastHostSnap.recording == snap.recording
            && lastHostSnap.hasTempo == snap.hasTempo
            && lastHostSnap.hasPpq == snap.hasPpq
            && lastHostSnap.hasTimeSig == snap.hasTimeSig
            && lastHostSnap.bpm == snap.bpm
            && lastHostSnap.ppqPosition == snap.ppqPosition
            && lastHostSnap.timeSigNumerator == snap.timeSigNumerator
            && lastHostSnap.timeSigDenominator == snap.timeSigDenominator)
            return;

        lastHostSnap = snap;
        hasLastHostSnap = true;

        PlayerHost::HostTransport t;
        t.playing = snap.playing;
        t.recording = snap.recording;
        t.hasTempo = snap.hasTempo;
        t.hasPpq = snap.hasPpq;
        t.hasTimeSig = snap.hasTimeSig;
        t.bpm = snap.bpm;
        t.ppqPosition = snap.ppqPosition;
        t.timeSigNumerator = snap.timeSigNumerator;
        t.timeSigDenominator = snap.timeSigDenominator;
        host.pushHostTransport (t);
    }

    PlayerAudioProcessor& processor;
    PlayerAudioProcessor::HostPositionSnapshot lastHostSnap {};
    bool hasLastHostSnap = false;
    bool sentHostUnavailable = false;

   #if CONSPIRE_VALUE_LAYER
    std::map<juce::String, float> lastPushed;
    int seenSessionRestore = 0;   // the processor's state-load generation this window has reported
   #endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlayerAudioProcessorEditor)
};
