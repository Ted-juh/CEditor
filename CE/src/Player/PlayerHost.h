#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "DeviceProfile/DeviceProfileService.h"
#include "ScriptFileDialog.h"

/**
 * Phase B4 — standalone player host.
 *
 * Hosts a WebBrowserComponent that loads the player frontend (player.html), owns a
 * per-instance DeviceProfileService, and wires the shared device-runtime surface
 * (withDeviceRuntimeEvents) plus a panel-load handshake:
 *   JS Player mounts -> emits "playerReady" -> C++ emits "loadPanel" with the panel doc.
 *
 * No editor concerns (no ValueTreeBridge, undo, file dialogs). This is the runtime that
 * an exported VST3/standalone (Phase C/D) wraps.
 */
class PlayerHost : public juce::Component,
                   private juce::Timer
{
public:
    // externalService: when the plugin processor owns the MIDI engine (so it persists window-closed),
    // it passes its service here. nullptr (the standalone) makes PlayerHost own its own.
    explicit PlayerHost (juce::File panelFile = {},
                         conspire::device::DeviceProfileService* externalService = nullptr,
                         const juce::var& document = {});
    ~PlayerHost() override;

    void resized() override;

    // --- Host-parameter sync (M2) ---
    // Called when the user moves a control in the panel (JS "paramChanged"): the plugin sets the
    // matching host parameter so the DAW records automation. Set by the plugin editor.
    std::function<void (const juce::String& parameterId, float value)> onUiParamChange;
    // The page's press on a control began or ended (JS "paramGesture"): every value between is one
    // DAW gesture, so a DAW writing in touch mode holds the parameter for the whole drag.
    std::function<void (const juce::String& parameterId, bool begin)> onUiParamGesture;

    // Push a host-parameter value into the panel UI (automation playback -> on-screen control moves).
    // `fromHost` is false for a value the panel itself set, which the page must not take for the
    // DAW's (ce.daw's automationIn and origin()).
    void pushParamToUi (const juce::String& parameterId, float value, bool fromHost = true);

    // Push the DAW playhead into the panel UI, for a Transport control set to "Host / DAW".
    // Fields the host did not report are omitted from the payload rather than sent as 0 --
    // the JS side has to be able to tell "no tempo yet" from "tempo is zero".
    struct HostTransport
    {
        bool playing = false;
        bool recording = false;
        bool hasTempo = false;
        bool hasPpq = false;
        bool hasTimeSig = false;
        double bpm = 0.0;
        double ppqPosition = 0.0;
        int timeSigNumerator = 0;
        int timeSigDenominator = 0;
    };
    void pushHostTransport (const HostTransport& t);

    // The UI is ready and wants the current value of every parameter (re-push them all).
    std::function<void()> onResyncRequest;

    // --- Total Recall S2: the restore question -------------------------------------------------
    // A reopened project holds the patch; the synth holds whatever it was left on. Pushing without
    // asking would be a plugin blasting SysEx at whatever is plugged in whenever a project opens,
    // so the panel asks once and remembers the answer. The question can only be asked with a window
    // to ask it in, which is why the processor holds the pending restore until there is one.
    void showRestorePrompt (const juce::String& deviceName);

    /** The user's answer: "always", "never" or "load" (take the synth's patch). Set by the editor. */
    std::function<void (const juce::String& answer)> onRestoreAnswer;

    // --- Where the patch comes from on startup ---------------------------------------------------
    // A new instance reads the synth; a reopened project is never read over, because the project is
    // the patch that song was made with. The Player needs to know which one it is before it opens
    // the port, so the page is told before the panel loads, and told again if a host restores state
    // into a window that is already open.
    std::function<bool()> isSessionRestored;
    void notifySessionRestored();

    // --- ce.storage, window open --------------------------------------------------------------
    // The instance's two stores ({ panel: {...}, local: {...} }), handed to the page with the panel,
    // and each write the page makes ({ store, key, value } or { store, key, forget: true }) handed
    // back, so the page and the window-closed runtime keep one store between them. Unset (the
    // CONspire Player app, which has no plug-in instance), the page keeps its own.
    std::function<juce::var()> scriptStores;
    std::function<void (const juce::var& change)> onScriptSetting;

    // --- The DAW-state hooks, window open -----------------------------------------------------------
    // What the instance last saved for its scripts (onDawSaveState's merged store), handed to the page
    // with the panel so its scripts start from it; and what the page's scripts would save now
    // (JS "scriptDawState"), handed back so the project saves the state of the scripts that run.
    // Unset (the CONspire Player app), the page raises neither hook.
    std::function<juce::var()> scriptDawState;
    std::function<void (const juce::var& state)> onScriptDawState;
    /** A project restored while the window is open: the page's onDawRestoreState hears it too. */
    void pushDawRestoreToPage (const juce::var& state);

    // --- ce.daw, window open -----------------------------------------------------------------------
    // What the page's scripts read of the DAW (the host, the parameters with their names now, the
    // bank and the program, the spare parameters' assignments), pushed whenever it changes; the
    // page's ce.daw answers from it, as the bridge cannot answer while a script waits. What a page's
    // script changes (JS "dawCommand": a gesture, a name, an assignment, markChanged) goes to the
    // processor, which pushes the new picture back. Unset (the CONspire Player app), the page has no DAW.
    std::function<void (const juce::var& command)> onDawCommand;
    void pushDawInfo (const juce::var& info);
    /** The DAW chose a program and the plug-in has sent it: the page raises dawProgramIn. */
    void pushDawProgram (const juce::var& program);

    // --- Whether the webview came up ------------------------------------------------------------
    /** The name of the WebView2 profile folder this window's webview was given; empty when there
        is no webview (the runtime is missing). Off Windows the folder is made and goes unused. */
    juce::String webViewProfile() const { return webViewProfileName; }

    /** "page ready" when the page first answers, "panel shown" when it has the panel loaded. */
    std::function<void (const juce::String& stage)> onWebViewStage;

    // --- Keys for the DAW --------------------------------------------------------------------------
    /** Set by the plug-in's editor: the keys the page does not use go to the host's window, so Space
        starts the transport and the DAW's shortcuts work while the panel has focus. Windows only,
        where the webview takes every key (HostKeyForwarding.h); elsewhere, and in the CONspire Player
        app, which has no host, the page keeps them. Set before the page loads, which is told. */
    bool forwardKeysToHost = false;

private:
    void timerCallback() override;
    void sendHostWindow();
    void showStatusMessage (const juce::String& title, const juce::String& message);
    void loadPanelIntoWebView();
    void emitToWebView (const juce::String& eventName, const juce::var& payload);
    bool keysGoToHost() const;
    void forwardKeyToHost (const juce::var& payload);

    juce::File panelFile;
    juce::String panelJson;
    std::unique_ptr<conspire::device::DeviceProfileService> ownedService; // standalone only
    conspire::device::DeviceProfileService& service;                      // owned or the processor's
    std::unique_ptr<juce::WebBrowserComponent> webView;
    std::unique_ptr<juce::Label> statusLabel;
    juce::String webViewProfileName;
    bool hostWindowShown = true;   // the host's window shows ours (timerCallback, Windows only)
    // ce.file while the window is open (ScriptFiles.h). Declared last, so it goes first: no dialog
    // answers into a host that is half gone. The files chosen go with the window.
    std::shared_ptr<std::unique_ptr<juce::FileChooser>> scriptFileChooser = std::make_shared<std::unique_ptr<juce::FileChooser>>();
    conspire::ScriptFiles scriptFiles { conspire::scriptFileDialog (scriptFileChooser) };
};
