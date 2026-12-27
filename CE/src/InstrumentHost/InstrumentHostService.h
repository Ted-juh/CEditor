#pragma once

#include "InterfaceChannelMap.h"
#include "InterfaceMidiMap.h"
#include "MidiInputHolds.h"
#include "LineCheck.h"
#include "StandaloneAudioContinuity.h"
#include "InputSignalProbe.h"
#include "ControlSurface/Ctrl49PresetBrowser.h"
#include <bitset>

#include <array>
#include <atomic>
#include <deque>
#include <functional>
#include <future>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <vector>
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginScannerCoordinator.h"
#include "InstrumentRackHost.h"
#include "HostEditHistory.h"
#include "Performance/PracticeSession.h"
#include "AudioLoopbackProbe.h"
#include "MidiPickup.h"
#include "MackieControl.h"
#include "SetlistSoundcheck.h"
#include "ParameterModel.h"
#include "HardwarePageProfile.h"
#include "HardwareDiscovery.h"
#include "TabletRemote.h"
#include "BandFollower.h"
#include "Library.h"
#include "ProductBuilder.h"
#include "Osc/OscService.h"
#include "LibraryStore.h"
#include "SnapshotStore.h"
#include "RecentPlay.h"
#include "PlatformMatrix.h"
#include "ActiveHostingMarker.h"
#include "SafeMode.h"
#include "SessionRecovery.h"
#include "SupportBundle.h"
#include "Licensing/LicenceStore.h"
#include "ControlSurface/SurfaceProfile.h"
#include "ControlSurface/SurfaceBrowse.h"

// InstrumentHostService — the Hostage engine behind one bridge event.
//
// The WebView drives the host through a single "instrumentHost" listener whose payload carries
// `cmd` plus arguments, and hears back through emitted events. This class is that whole
// surface, deliberately OUTSIDE ValueTreeBridgeHandlers.cpp: the handlers file compiles only
// with WebView2 on the app targets, while everything that can go wrong here — command
// dispatch, the load transaction, session persistence, scan orchestration — is provable by a
// plain test executable on any machine. The app glue shrinks to one listener, one emit
// marshaller and one real instantiator.
//
// EVENTS OUT (via Options::emit — MAY BE CALLED FROM THE SCAN THREAD; the app glue marshals
// to the message thread, tests just collect):
//   instrumentHostState         the full state snapshot, after every mutation
//   instrumentHostScanProgress  { line } while a scan runs
//   instrumentHostError         { message } for refused or failed commands
//
// COMMANDS IN (handleCommand payload.cmd):
//   getState                                     (first call restores the saved session)
//   setStageLock {enabled} | beginStageUnlock | cancelStageUnlock
//     (locking is immediate; unlocking requires beginStageUnlock to remain active for the
//      native hold interval. While locked, construction commands are refused before dispatch.)
//   scan | addScanPath {path} | removeScanPath {path} | browseScanPath | clearQuarantine {modulePath}
//     (browseScanPath opens the native directory picker through Options::pickDirectory and
//      adds whatever the user chose; cancelling chooses nothing and changes nothing)
//   addPart | removePart {partId} | movePart {partId,index} | focusPart {partId}
//   setPartMidiRules {partId, channel,keyLow,keyHigh,velocityLow,velocityHigh,transpose}
//   importScalaTuning {text,sourceName?} | resetMicrotuning
//   setMicrotuning {enabled?,name?,rootMidiNote?,referenceMidiNote?,referenceFrequency?,
//     mtsDeviceId?,mtsProgram?} | setPartMicrotuning {partId,enabled}
//   sendMicrotuning {partId?}    (MTS SysEx; absent partId sends to every opted-in part)
//   setPartMixer {partId, enabled?,mute?,solo?,volume?,pan?}    (absent fields untouched)
//   loadInstrument {partId, ceId} | unloadInstrument {partId} | panic {partId?}
//   dismissMidiIssue {key}
//     (MIDI health: stuck notes, a jittering controller, program changes from a keyboard and
//      an input that vanished are detected on the incoming stream, named in state under
//      reliability.midi with the parts they reach, and cleared by the event that ends them —
//      a note-off, a quiet controller, a panic. Program changes and a vanished input are
//      facts that stay until dismissed.)
//   openEditor {partId} | closeEditor
//   getAudioDevices | setAudioDevice {name} | setMidiInputEnabled {id, enabled}
//     (getAudioDevices answers with instrumentHostAudioDevices — enumeration can touch
//      drivers, so it runs on demand rather than inside every state push)
//   getHostProject | setHostProject {productName?,version?,publisher?,includeStandalone?,
//     includeVst3?} | buildHostProduct {outputDirectory?}
//     (both project commands answer with instrumentHostProject; the appId is minted once and
//      never writable from the page — installer identity survives every rename. Building is
//      the creator's (Options::creator): the programs copied into a product folder and Inno
//      Setup run over it when it is there, on a thread, printing instrumentHostBuildProgress
//      lines; without outputDirectory it asks for a folder. Elsewhere it refuses aloud.)
//   installCreatorLicence {text | path} | removeCreatorLicence
//     (the Creator licence that Build product needs when a key is compiled in; state.creator)
//   getParameters {partId} | setParameter {partId,id,value} | resetParameter {partId,id}
//   beginParameterGesture {partId,id} | endParameterGesture {partId,id}
//     (the Stage 2 parameter model: getParameters answers with instrumentHostParameters —
//      the part's full registry with live values; vendor-editor edits arrive as coalesced
//      instrumentHostParamValues deltas whenever the owner pumps drainParameterEvents().
//      Addresses are partId + the plug-in's own parameter ID, never display names; a wrong
//      part or unknown ID refuses instead of writing to an arbitrary index.)
//   addControlPage {name?} | removeControlPage {pageId} | renameControlPage {pageId,name}
//   generateControlPages {partId}   (the automatic first pass over the part's registry;
//     replaces only that part's previously generated pages, never a user-authored one)
//   getLibrary {query?,type?} | scanLibrary | addLibraryPath {path} | removeLibraryPath {path}
//   browseLibraryPath | saveUserPreset {partId,name?,category?} | saveRackToLibrary {name?}
//   setPresetAudition {enabled?,phrase?,rootNote?,velocity?,noteLengthMs?,gapMs?}
//   auditionLibraryRecord {recordId,action,partId?}
//   startSoundComparison {partId?,recordIds?} | stepSoundComparison {delta}
//   keepSoundComparison | cancelSoundComparison
//   addLayerGroup {name?,partIds?} | removeLayerGroup {layerGroupId}
//   setLayerGroup {layerGroupId,name?,enabled?,allocation?,source?,controller?,macroId?}
//   addLayerMember {layerGroupId,partId} | removeLayerMember {layerGroupId,partId}
//   setLayerMember {layerGroupId,partId,minimum?,maximum?,crossfade?}
//     (allocation is all|roundRobin|leastBusy; source is velocity|key|cc|expression|macro.
//      A part belongs to one group and must take MIDI from the keyboard. Continuous sources
//      in all mode crossfade live audio; key/velocity sources shape incoming note velocity.)
//   setLibraryUserMetadata {recordId, favourite?,rating?,notes?,tags?,collections?}
//   saveSmartCollection {collectionId?,name,query?} | removeSmartCollection {collectionId}
//   commitVersion {recordId?,partId?,label?} | applyVersion {recordId,versionId,partId?}
//   diffVersions {recordId, versionIdA?, versionIdB?, partId?} | morphVersions {…, amount}
//     (versions: every save is kept, never an overwrite. A factory preset's first save
//      branches into a record of your own that remembers where it came from.)
//   setMorph {partId?, recordIdA?, recordIdB} | clearMorph {partId?}
//     (two sounds of the part's plug-in — two map neighbours — become the ends of the part's
//      "@morph" address, ridden like any parameter: setParameter, a page slot, a macro, a
//      modulation cable. A missing recordIdA is the preset the part last loaded. The blend is
//      by parameter, read through the plug-in, and the pair persists with the session.)
//   browseOnSurface {on?} | browseTurn {encoder,delta} | browsePad {pad}
//   cueOnSurface {on?} | soundcheckOnSurface {on?} | layersOnSurface {on?} | discoverOnSurface {on?}
//   | changesOnSurface {on?}
//     (the CTRL49's pages beyond the knobs, off until asked for like the browser: the setlist
//      checked before the show, every part's zone over the keys, and what you own and have never
//      opened nearest to what you load. Turning SOUNDCHECK on runs the setlist's reference check,
//      so the page opens on fresh results.)
//     (the library on the hardware: nothing here names a device — a surface arrives as its
//      capabilities and the browser is built to fit it, or is told what it cannot do.)
//   similarSounds {recordId,count?} | rackSubstitutes {recordId}
//     (one distance function, two faces: "sounds like", and the nearest thing you own when a
//      rack's plug-in has gone. Reporting only — a substitution never rewrites the record.)
//   analyseLibrary {all?} | cancelAnalysis
//   auditionRecord {recordId, load?} | stopAudition | setAuditionPhrase {phrase, bars?}
//     (instant audition: the snapshot plays now, the plug-in takes over when it arrives)
//     (the auditioner: plays every preset once and writes down what came out. Answers with
//      instrumentHostAnalysisProgress as it goes and instrumentHostLibrary when it lands.)
//   removeLibraryRecord {recordId} | loadLibraryRecord {recordId, action, partId?}
//     (getLibrary takes the full LibraryQuery — text/type/collection/facets with their
//      include and exclude lists/favouritesOnly/minRating/availableOnly — and the older
//      {query,type} payload still reads as one. It answers with instrumentHostLibrary — records
//      projected with live availability. Loading goes through Stage 1's one transaction:
//      action is "focused", "replace" (with partId) or "add"; a vendor .vstpreset applies
//      through Options::applyVstPreset after the normal commit; a rack record restores
//      through the same path the session file uses, degraded-but-loud when classes are
//      missing. Vendor rescans never touch favourites, notes or captured records.)
//   addEffect {chainId,ceId} | removeEffect {effectId} | moveEffect {effectId,index}
//   setEffectBypassed {effectId,bypassed} | openEffectEditor {effectId}
//     (Stage 5 insert chains: chainId is a partId or "master". Effects load through the same
//      prime/begin/commit transaction as instruments, show in the same editor pane, register
//      in the same parameter model — their targetId is the effectId wherever a partId is
//      accepted: getParameters, setParameter, page-slot and macro assignment.)
//   addMacro {name?} | removeMacro {macroId} | renameMacro {macroId,name}
//   setMacroValue {macroId,value,final?} | addMacroTarget {macroId,targetId,parameterId}
//   removeMacroTarget {macroId,targetId,parameterId}
//   setMacroTargetOptions {macroId,targetId,parameterId, rangeMin?,rangeMax?,inverted?}
//     (a macro fans one 0..1 value into several parameter addresses through the SAME write
//      path as everything else — mapped per target, gesture-wrapped, unresolved targets
//      skipped and shown. `final:true` persists and re-announces state; drags without it
//      stay cheap.)
//   addModulationRoute {sourceType,sourceId?,sourceChannel?,sourceNumber?,targetId,parameterId,amount?}
//   setModulationRoute {routeId,amount?,enabled?,sourceChannel?,sourceNumber?}
//   removeModulationRoute {routeId} | clearModulationRoutes
//   addMidiLfo {name?} | setMidiLfo {lfoId,name?,shape?,enabled?,sync?,rateHz?,syncBeats?,
//                                   phaseOffset?,minimum?,maximum?}
//   resetMidiLfo {lfoId} | removeMidiLfo {lfoId}
//   addMidiLfoOutput {lfoId,type,targetPartId,channel?,number?,sysexTemplate?}
//   setMidiLfoOutput {lfoId,outputId,type?,targetPartId?,channel?,number?,sysexTemplate?,enabled?}
//   removeMidiLfoOutput {lfoId,outputId}
//   addEnvelope {name?} | setEnvelope {envelopeId,name?,enabled?,channel?,noteLow?,noteHigh?,
//                                        retrigger?,attackMs?,decayMs?,sustain?,releaseMs?,
//                                        curve?,velocityAmount?}
//   triggerEnvelope {envelopeId,gate,velocity?} | resetEnvelope {envelopeId}
//   removeEnvelope {envelopeId}
//   addMseg {name?} | setMseg {msegId,name?,enabled?,sync?,rateHz?,syncBeats?,
//                              phaseOffset?,points?}
//   resetMseg {msegId} | removeMseg {msegId}
//   addRandomModulator {name?} | setRandomModulator {randomId,name?,mode?,enabled?,sync?,
//       rateHz?,syncBeats?,seed?,probability?,smoothing?,stepSize?,chaos?,minimum?,maximum?}
//   resetRandomModulator {randomId} | removeRandomModulator {randomId}
//     (velocity, CC/mod wheel/expression, pressure, pitch bend and macros are usable sources
//      now. Several routes sum at one destination while its unmodulated base stays intact.)
//   addReturn {name?} | removeReturn {returnId} | renameReturn {returnId,name}
//   setReturnLevel {returnId,level} | setSendLevel {partId,returnId,level}
//     (Stage 5 shared buses: each return is one more effect chain — addEffect and the whole
//      effect transaction take a returnId as the chainId — fed by post-fader sends from any
//      part and rejoining ahead of the master inserts.)
//   setExtraOut {partId,pairIndex,gain} | removeExtraOut {partId,pairIndex}
//     (explicit multi-output routing: an instrument's extra stereo pair gets its own gain
//      into the master path; the main pair keeps the inserts and the fader.)
//   setHardwareConfig {partId, midiOutputId?,midiOutputName?,midiOutChannel?,
//     audioReturnChannel?,audioReturnStereo?,programBank?,programNumber?,deviceProfileId?}
//   clearHardware {partId} | sendHardwareProgram {partId}
//     (hardware-instrument parts, §18.7.6: the part reaches an external synth over the named
//      MIDI output — opened through Options::openMidiOutput, port failures reported per part
//      in state — and can return audio through the interface's inputs, where it runs the
//      part's own inserts, fader and sends. Absent config fields keep their value.)
//
//   -- the Stage 6 performance system (§18.8) --
//   transportPlay | transportStop | transportContinue | setTempo {tempo}
//   setTimeSignature {numerator,denominator} | setTransportPosition {ppq}
//   setExternalClock {enabled}
//     (one transport for everything: the sequencer, the arpeggiators and the hardware
//      display all read it, and nothing else schedules musical events.)
//   addPattern {name?} | removePattern {patternId} | renamePattern {patternId,name}
//   setPatternOptions {patternId, swing?, seed?}
//   addLane {patternId, type?, targetPartId?} | removeLane {patternId,laneId}
//   setLaneOptions {patternId,laneId, name?,targetPartId?,targetId?,parameterId?,channel?,
//     ccNumber?,drumNote?,stepCount?,stepsPerBeat?,muted?,glide?}
//   euclidFill {patternId,laneId,pulses,rotation?} | clearLane {patternId,laneId}
//   setStep {patternId,laneId,index, active?,note?,velocity?,value?,gate?,microtiming?,
//     probability?,ratchets?,tie?,every?,offset?,chord?}
//   toggleStep {patternId,laneId,index}
//     (one Pattern object with typed lanes — note, chord, drum, cc and parameter — each with
//      its own length and rate, which is polymeter without a special case.)
//   setStepParameterLock {patternId,laneId,index,targetId,parameterId,value}
//   setStepCcLock {patternId,laneId,index,targetPartId,channel?,ccNumber,value}
//   removeStepLock {patternId,laneId,index,lockLaneId} | clearStepLocks {patternId,laneId,index?}
//     (locks are ordinary non-gliding parameter/CC lanes linked to the visible source lane;
//      the existing compiler schedules them, while the editor presents them on the step.)
//   addClip {patternId,name?} | removeClip {clipId}
//   setClipOptions {clipId, name?,launchQuantize?,loop?,followClipId?,followAfterLoops?}
//   launchClip {clipId} | stopClip {clipId} | stopAllClips
//   armCapture {clipId,laneId} | disarmCapture
//     (capture snaps played notes to the armed lane's grid and writes them into the pattern
//      on this thread — the audio thread only ever reports what it heard.)
//   captureRecentMidi {seconds?}
//     (turns the always-listening MIDI history into a new editable pattern and clip; unlike
//      armed capture it also hears ordinary playing while the transport is stopped.)
//   freezeMidiClip {clipId,cycles?}
//     (renders 1..8 cycles through each addressed part's MIDI modules into a new editable
//      clip. The result joins after those modules on replay, so generated notes occur once.)
//   startMidiLoop {clipId?} | finishMidiLoop | cancelMidiLoop | removeMidiLoop {clipId}
//     (no clipId records a new independently looping layer; a looper clipId records an
//      overdub whose notes fold into that layer's established length and phase.)
//   startGestureRecording {clipId?,mode?} | finishGestureRecording | cancelGestureRecording
//   clearGestureLanes {clipId}
//     (records plug-in, macro and mixer movements into gliding parameter lanes. No clipId
//      creates a reusable automation clip; a clipId writes into an existing gesture or MIDI
//      loop. mode is "overdub" or "replace"; replace affects only controls touched in the take.)
//   addScene {name?} | removeScene {sceneId} | renameScene {sceneId,name}
//   captureScene {sceneId} | setSceneOptions {sceneId, launchQuantize?,stopOtherClips?,tempo?,morphBeats?,pageId?}
//   setSceneClip {sceneId,clipId,included} | launchScene {sceneId}
//     (a scene recalls clips, slot states, macros, focus and page through the SAME rack and
//      parameter systems built earlier — it is not a second snapshot engine. captureScene
//      takes the current rig as the scene's content.)
//   addSetlistItem {sceneId?,rackRecordId?,pageId?,name?} | removeSetlistItem {itemId}
//   setSetlistItem {itemId,name?,notes?,tempo?,sceneId?,rackRecordId?,pageId?}
//   setSetlistOptions {preloadAhead?} | moveSetlistItem {itemId,index}
//   setlistGo {index} | setlistNext | setlistPrev
//     (a row can recall the current rig's scene or a full-rack Library capture, then recall a
//      CTRL49 page. The next 0..2 full rigs are warmed according to preloadAhead.)
//   setAutomaticFailover {enabled?,maxAttempts?,retryDelayMs?}
//   retryFailedProcessor {targetId} | dismissFailoverEvent {targetId}
//     (a processor that throws is removed from the audio path and optionally re-instantiated
//      from its last saved identity/state. Effects pass dry audio; instruments fall silent.)
//   addArrangementItem {sceneId,name?} | removeArrangementItem {itemId}
//   setArrangementItem {itemId,name?,sceneId?,bars?} | moveArrangementItem {itemId,index}
//   setArrangementOptions {loop?} | startArrangement {index?} | stopArrangement
//     (an ordered, bar-counted scene chain: enough to make a song repeatable without a DAW
//      timeline or a second clock. Scene changes still land in the native quantized engine.)
//   setPartArp {partId, enabled?,mode?,stepsPerBeat?,gate?,swing?,octaves?,latch?,
//     constrainToScale?,velocityPattern?}
//   setPartMidiFx {partId, transpose?,constrainToScale?,scaleRoot?,scaleType?,chord?,
//     chordFollow?,chordFollowLow?,chordFollowHigh?,chordBass?,chordTopAccent?,chordKeyMap?,
//     chordSet?[{name,notes,root,quality,inversion,voicing,bass}],keyMap?[{key,chord}],
//     velocityFixed?,velocityScale?}
//   learnKeyChord {partId, slotId?} | cancelKeyChordLearn | clearKeyChord {partId, slotId?, key}
//     (both are modes over the shared transport, applied in the part's own event chain.)
//
// VIRTUAL PARAMETER ADDRESSES (Stage 5). A parameterId starting with '@' resolves against
// the rack's own state instead of a plug-in registry: "@gain" and "@pan" on any part,
// "@send:<returnId>" for that part's send level, "@macro" with the macroId as the target id,
// "@morph" on a part that has a morph pair (setMorph).
// They work everywhere a plug-in parameter does — setParameter, page slots, macro targets
// (except "@macro" itself: a macro may not target a macro), surface nudges — so hardware
// encoders drive faders, sends and whole macros through the same binding math. Their writes
// persist and re-announce state, because the value lives in the manifest, not a plug-in.
//   assignControlSlot {pageId,slotId,partId,parameterId} | clearControlSlot {pageId,slotId}
//   setControlSlotOptions {pageId,slotId, rangeMin?,rangeMax?,inverted?,bipolar?,label?}
//   setControlSlotValue {pageId,slotId,value}
//     (neutral pages over parameter addresses — no hardware bytes. Assignment captures the
//      part's class identity; a part that later loads a different class shows the slot
//      unresolved in state rather than driving whatever answers to the same id, and
//      setControlSlotValue refuses an unresolved slot. Values map through the binding's
//      range/inversion so hardware and UI share one transform.)
//
// THE EDITOR PANE is presentation the service commands but does not own: Options::editorPane
// carries add/close hooks into the native PluginEditorHost (stubs in tests). The service owns
// the explicit stack of docked target ids: each affected card is hidden before its processor
// dies (via the rack's onInstrumentWillBeRemoved), re-shown across a same-target replacement,
// and close is never unload. The pane object must outlive this service or be unhooked first;
// in the app the pane is destroyed before the bridge that owns this service, which also
// guarantees every last editor dies before the rack's processors do.
//
// AUDIO (Options::enableAudio) makes the editor the Preview Runtime in the simplest honest
// form: default output device, every MIDI input enabled, AudioProcessorPlayer driving the
// rack's graph. Explicit device selection is a later step; the state payload reports what is
// actually open so the UI never pretends.
//
// THE INSTANTIATOR is injected because it is the one piece that genuinely needs a real
// plug-in format: shipping runtimes pass the out-of-process live-worker factory over the
// catalogue's stored PluginDescription XML; tests pass a factory of stub processors. Its
// callback may arrive asynchronously (the message thread, in the app); the commit then runs
// through the rack host's generation ticket, so a part removed or re-targeted in the meantime
// refuses the stale arrival instead of activating it.
//
// PERSISTENCE lives in one per-user directory (Options::dataDirectory): the plug-in catalogue,
// the scanner's dead-man marker, the scan paths, and the session's Performance — saved after
// every rack mutation, so a crash costs keystrokes, not the rig. A leftover dead-man marker
// quarantines the module it names before anything else loads (safe startup, baseline §17.1).
// This directory is machine-level runtime data beside the catalogue, not app UI preference —
// which is why it is here and not in AppSettings.
//
// THREADING. Commands arrive on one controlling thread (the message thread in the app). A
// scan runs through Options::scanExecutor — the app passes a background-thread launcher (the
// default here), tests pass an inline executor. One scan at a time; the destructor asks a
// running scan to stop (checked between modules) and joins it.

namespace conspire::host
{

class FeedbackFinder;
class InstrumentHostService
{
public:
    using InstantiateCallback = std::function<void (std::unique_ptr<juce::AudioProcessor>,
                                                    const juce::String& error)>;

    struct EditorPaneHooks
    {
        std::function<void (const juce::String& partId, juce::AudioProcessor& processor,
                            const juce::String& title)> show;
        std::function<void (const juce::String& partId)> close;
        std::function<void()> closeAll;
    };

    /** Floating editor windows — any number at once, owned by the app like the pane is.
        The service only decides WHICH parts float; the windows themselves live behind
        these hooks so the service stays headless and testable. */
    struct EditorWindowHooks
    {
        std::function<void (const juce::String& partId, juce::AudioProcessor& processor,
                            const juce::String& title)> show;
        std::function<void (const juce::String& partId)> close;
        std::function<void()> closeAll;
    };

    struct Options
    {
        std::shared_ptr<ListenDevice> listenDevice;
        juce::File dataDirectory;
        juce::File workerExecutable;
        // Whether the auditioner plays presets in a child process (Stage B2). It uses the same
        // helper the scan does — `workerExecutable` above — and falls back to measuring in this
        // process when there is no worker to be had, saying so in the log rather than silently.
        //
        // The default is the isolated one because that is what every shipping caller wants: a
        // plug-in that dies while being auditioned costs a child process and one blamed preset
        // instead of the editor. A test with no worker, or one measuring a processor that lives
        // in the test's own process, sets this false.
        bool auditionOutOfProcess = true;
        // How long a library write waits for another CONspire's write to finish before the change
        // is kept for later instead (LibraryStore). Writes take milliseconds; a test that holds
        // the lock on purpose sets this short.
        int libraryBusyTimeoutMs = 1000;
        std::function<void (const juce::String& eventName, const juce::var& payload)> emit;
        std::function<void (const juce::String& descriptionXml, double sampleRate, int blockSize,
                            InstantiateCallback)> instantiate;
        // Set by shipping entry points only when the disposable live-worker executable was
        // resolved on disk. This is projected to the Reliability panel so it never claims
        // process isolation merely because an instantiation callback happens to be configured.
        bool livePluginIsolationAvailable = false;
        // Runs the scan body. Default (nullptr) = the service's own background thread;
        // tests pass [] (auto fn) { fn(); } to run inline.
        std::function<void (std::function<void()>)> scanExecutor;
        // The same, for the auditioner (analyseLibrary). Separate because the two must be able
        // to run at once: a scan finds plug-ins, the auditioner plays what they hold.
        //
        // THIS ONE MUST NOT RUN INLINE ON THE CONTROLLING THREAD when `instantiate` is
        // asynchronous — the job borrows an instance and waits for it, so running on the
        // thread that would deliver it is a deadlock. The default (a background thread) is
        // right; only a test whose instantiate answers synchronously may pass an inline one.
        std::function<void (std::function<void()>)> analysisExecutor;
        // Runs something back on the controlling thread. The auditioner needs it for three
        // things that must not happen on its own thread: APPLYING A PRESET (a controller
        // operation that JUCE marshals, so doing it here and rendering immediately measures the
        // state that was there before), destroying a plug-in instance, and writing findings
        // into the library. Default (nullptr) = run it inline, which is what a test with an
        // inline executor wants and what an app must NOT leave unset.
        std::function<void (std::function<void()>)> onControlThread;
        // -- Build product: the creator's (ProductBuilder.h) --------------------------------
        /** This program builds products: CONspire's Hostage tab, the creator. A HoSTage program
            is not one (it makes players), and buildHostProduct says where products are built.
            What a product is copied from is playerTemplate, the same programs a player is. */
        bool creator = false;
        /** tools/installer/HostProductTemplate.iss, the installer's script. Not there: products
            are built as their folders, and the build says the installer is what it skipped. */
        juce::File installerScript;
        /** Inno Setup's compiler. Empty: looked for where Inno Setup installs it
            (product::findInnoCompiler). A file that is not there: none, which is what a test
            that wants the folder alone passes. */
        juce::File innoCompiler;
        /** The public half of the key Creator licences are signed with (HoSTageLicenceTool
            keypair), compiled into the creator. Empty: this build asks for no Creator licence
            and Build product is open, which is every build until the owner sets one. */
        juce::String creatorPublicKey;
        // Opens the native directory picker and calls back with the chosen path — empty for
        // cancel. The app provides an async FileChooser; absent (tests, plain browser) makes
        // browseScanPath refuse aloud rather than silently do nothing.
        std::function<void (std::function<void (const juce::String& directory)>)> pickDirectory;
        // Opens the native picker filtered to images and calls back with the chosen file —
        // empty for cancel. Absent (tests, plain browser) makes setPluginArtwork refuse
        // aloud rather than silently do nothing, the same contract as pickDirectory.
        std::function<void (std::function<void (const juce::String& imageFile)>)> pickImage;
        // Applies a vendor .vstpreset file to a live instrument. The app passes JUCE's own
        // VST3 preset loader (it re-validates the class id internally); tests stub it.
        // Absent = vendor preset records refuse to load, aloud.
        std::function<bool (juce::AudioProcessor&, const juce::File& presetFile)> applyVstPreset;
        // Hardware-part MIDI (Stage 5). Absent = the service talks to the real system
        // devices (juce::MidiOutput); tests inject an id→name map and capture sinks.
        // openMidiOutput returns the sink that will receive the part's MIDI, or nullptr
        // with `errorOut` set.
        // Approved performance events for scripts (§18.8.11): transportStarted/Stopped,
        // clipStarted/clipStopped, sceneApplied, setlistChanged. Called on the controlling
        // thread only — a script never runs anywhere near the scheduler.
        std::function<void (const juce::String& event, const juce::var& payload)> scriptEvent;
        std::function<juce::StringPairArray()> listMidiOutputs;
        std::function<bool(const juce::String&)> midiInputEnabled;
        std::function<MidiSendProcessor::Sink (const juce::String& deviceId,
                                               juce::String& errorOut)> openMidiOutput;
        struct PanelWindow
        {
            std::function<juce::Result (const RackPart&, const juce::MidiDeviceInfo&, const juce::MidiDeviceInfo&,
                                        std::function<bool (const juce::MidiMessage&)>)> open;
            std::function<void()> close;
            std::function<bool()> visible;
            std::function<void (const juce::MidiMessage&)> receive;
        } panelWindow;
        std::function<void(const juce::var&, std::function<void(const juce::String&,float)>,
                          std::function<juce::var()>)> previewLayout;
        std::function<void()> closeLayout;
        // The clock a hardware patch send waits by, in milliseconds (any epoch; only
        // differences are read). Absent = the real one; tests pass their own so a five-second
        // handshake timeout can be asserted without five seconds passing.
        std::function<double()> clockMs;
        EditorPaneHooks editorPane;
        EditorWindowHooks editorWindows;
        // The Host Project's authored rack, shipped beside the generated binaries. Loaded
        // when nothing newer exists: the standalone uses it until the user has a session of
        // their own; the outer VST3 uses it for a fresh instance until the DAW hands over a
        // project chunk. Never written to — the product's factory state is read-only.
        juce::File factoryPerformanceFile;
        bool enableAudio = false;
        // The editor and the standalone persist the rack session to dataDirectory after every
        // mutation; the outer VST3 sets this false because the DAW owns the session through
        // get/setStateInformation — a host file would fight the project file over the truth.
        bool persistSession = true;
        std::function<std::unique_ptr<perf::LinkSession> (double)> joinLink;
        std::function<void (std::function<void (bool)>)> askLinkNetwork;
        std::function<void (const juce::String&, std::function<void (bool)>)> askCueNetwork;
        bool confirmRackChangesOnClose = false;
        /** Whether a scan also sweeps the standard system VST3 folders (§8.6.5) on top of the
            user's own scan paths. The product wants them; a TEST must not, because a test that
            reads whatever the developer happens to have installed is not a test — it passes on
            a clean machine and fails on a working one, which is the worst way round. */
        bool includeDefaultScanRoots = true;
        /** Which program this is (docs/design/hostage-creator-editor-player.md). The editor
            makes screens, control pages and players; a player shows the ones it was given and
            refuses the commands that would change them — here, natively, the way Stage Lock
            refuses rig edits, so nothing the page or a script sends gets around it. The runtime
            shells read it from hostage.json beside the program (HostageManifest.h); CONspire's
            tab is always the editor. Everything else a player keeps, and Stage Lock restricts. */
        bool player = false;
        /** Where the claim on the hardware surface is kept. One keyboard has one owner, so
            every HoSTage on the machine — CONspire's tab, each product, each instance in a DAW —
            claims it in the same place, whichever folder its own data is in. Empty means
            dataDirectory, which is what a test with one service wants. */
        juce::File hardwareClaimDirectory;
        /** Where this program's data was kept before it had a folder of its own: the folder every
            built product shared until each knew which product it was (HostageManifest.h). When
            it holds a rig, the page offers once to bring it over (adoptLegacyData, applied at the
            next start, before anything reads the data folder) or to leave it (declineLegacyData).
            Empty: nothing to offer. */
        juce::File legacyDataDirectory;
        /** Shows that ship with the program (HostShow.h). Read-only; listed beside the shows saved
            in the data folder's shows/. The runtime shells find them beside the program. Empty:
            none. */
        juce::File builtInShowsDirectory;
        /** Which built-in show a program opens the first time it starts, before it has a session:
            a file name in builtInShowsDirectory. Empty: the first one there. */
        juce::String firstShowFileName;
        /** Native open/save chooser. An empty result means the player cancelled. */
        std::function<void (bool saving, const juce::String& title, const juce::String& filter,
                            const juce::String& suggestedName,
                            std::function<void (const juce::String& file)>)> pickDocumentFile;
        /** The programs a player is made of (PlayerCreator.h): this HoSTage's own standalone, its
            helpers and its VST3, found by the shell. Empty: this program cannot make players,
            and createPlayer says so. */
        player::Template playerTemplate;
        /** Opens the native folder chooser under a title and calls back with the chosen folder,
            empty for cancel. Absent: createPlayer needs its destination in the command. */
        std::function<void (const juce::String& title,
                            std::function<void (const juce::String& folder)>)> pickFolder;
        double sampleRate = 44100.0;
        int blockSize = 512;
    };

    explicit InstrumentHostService (Options optionsToUse);
    ~InstrumentHostService();

    /** Dispatches one command payload ({ cmd, ... }). Unknown commands emit
        instrumentHostError rather than throwing or silently vanishing. */
    void handleCommand (const juce::var& payload);

    /** Loads the catalogue and saved session from the data directory, quarantines any module
        a leftover dead-man marker names, rebuilds the rack and asks the instantiator for
        every resolved part's instrument. Falls back to Options::factoryPerformanceFile when
        no user session exists. Runs once — getState calls it lazily so plug-in code only
        ever loads after the UI is up and asking. */
    void restoreSession();
    bool rackChangedForClose();
    juce::Result finishRackClose (bool keepChanges);

    const InstrumentRackHost& getRackHost() const     { return rack; }
    bool isScanning() const                           { return scanBusy.load(); }
    bool isStageLocked() const noexcept               { return stageLocked; }
    /** Acting as a player: installed as one, or an editor trying its show as one. */
    bool isPlayer() const noexcept                    { return options.player || tryingPlayer; }

    // -- wrapper-context API --------------------------------------------------------------
    // The generated targets drive the service beside the bridge, not through it. The
    // standalone shell only needs enableAudio; the outer VST3 needs all of this: the DAW
    // owns audio (delegate processBlock to the graph), owns the session (capture/restore a
    // var through the plug-in state chunk), and opens/closes the editor window at will
    // (detach and reassert the pane).

    /** The rack's graph, for the plug-in wrapper's processBlock delegation. */
    juce::AudioProcessorGraph& getGraph()             { return rack.getGraph(); }

    /** The plug-in wrapper's prepareToPlay: adopt the host's rate and block size and
        (re)prepare the graph. Safe to call repeatedly; later instantiations use the new
        values too. `numInputChannels` feeds hardware parts' audio returns — the outer VST3
        passes none, tests pass what their buffers carry. */
    void prepareRuntime (double sampleRate, int blockSize, int numInputChannels = 0);

    /** The plug-in wrapper's releaseResources. */
    void releaseRuntime();

    /** The whole rack session as a var, for getStateInformation. */
    juce::var captureStateVar();

    /** Replaces the rack from a var captureStateVar produced — setStateInformation. Restores
        the catalogue first if it has not loaded yet, so part ceIds can resolve; a var that
        does not parse keeps the current rack rather than tearing it down. */
    void restoreFromVar (const juce::var& state);

    /** Swaps the editor-pane hooks. The plug-in's editor component owns the real pane and
        comes and goes at the DAW's pleasure: it attaches on construction and detaches (empty
        hooks) on destruction. The service keeps its editor intent across the gap. */
    void setEditorPaneHooks (EditorPaneHooks hooks);

    /** Re-shows every intended editor into a freshly attached pane — the DAW reopened the
        plug-in window and the pane is new, but the stack is service state and survived. */
    void reassertEditorPane();

    // -- editor thumbnails ------------------------------------------------------------------
    // Most plug-ins ship no artwork, so the second-best picture of a plug-in is its own
    // window, captured the first time the user opens it. The service owns the policy — which
    // classes still want one, where the file goes, when it becomes visible — and the pane
    // owns the pixels, because the pane is what holds the editor. Two calls, in that order.
    //
    // NEVER AT SCAN TIME. Snapshotting a library of several hundred plug-ins means
    // instantiating several hundred plug-ins, which is the whole reason the scanner is a
    // separate process. A thumbnail is a side effect of the user opening an editor and
    // nothing else.

    /** True when this target's plug-in class has no picture yet — no vendor snapshot and
        nothing cached. The pane asks first so an already-pictured plug-in costs nothing. */
    bool wantsEditorSnapshot (const juce::String& targetId) const;

    /** Offers the editor's own picture for this target. Blank or empty images are dropped,
        an existing picture is never overwritten, and a picture that lands is published and
        pushed so the tile changes without waiting for the next rack mutation. */
    void offerEditorSnapshot (const juce::String& targetId, const juce::Image& image);

    // -- surface runtime API (Stage 3) ------------------------------------------------------
    // What a hardware bridge needs from the parameter model and nothing else: a display
    // projection per page, and a relative nudge per slot. The driver never touches plug-in
    // objects (baseline §18.5.1) — it consumes these views and emits normalized movements,
    // and both sides go through the same binding resolution as every other path, so an
    // unresolved slot renders as such and refuses to move anything.

    struct SurfaceSlot
    {
        juce::String slotId;
        juce::String shortLabel;
        juce::String displayName;   // label override, else the parameter's live name, else the id
        juce::String valueText;     // the plug-in's own formatted value — never a second numeric guess
        float position = 0.0f;      // 0..1 slot position, the binding's range/inversion inverse-mapped
        bool assigned = false;
        bool resolved = false;
    };

    struct ChainParameterPage
    {
        juce::String name, authoredPage;
        int count = 0;
        std::array<SurfaceSlot,8> controls;
    };
    ChainParameterPage chainParameters (const juce::String& target, int group, bool pinned, bool follow = false);
    juce::StringArray chainBlocks (const juce::String& owner) const;

    /** The display projection for one page — empty for an unknown pageId. */
    juce::Array<SurfaceSlot> surfaceSlots (const juce::String& pageId) const;

    /** What each widget of a page's screen layout shows now (Ctrl49ScreenLayout.h): the label,
        position and text of the control it is the face of, on the layer that control is playing.
        Empty for a page with no layout, which is drawn the standard way. `activeEncoder` is the
        encoder turned last, 0-based. */
    using LayoutLevels = std::function<std::array<int, 2> (const juce::String& meterId)>;
    std::vector<ctrl49::LayoutWidgetView> surfaceLayoutViews (const juce::String& pageId, int activeEncoder,
                                                              const LayoutLevels& levelOf = {}) const;
    /** True for a page whose layout has a meter on it. The surface says while it shows one
        (showLayoutMeters), and the peaks are then kept for it as for the METERS page; `levelOf`
        above gives a meter's left and right level, 0..127, by its id ("@master" or a part's). */
    bool pageShowsMeters (const juce::String& pageId) const;
    void showLayoutMeters (bool shown)           { layoutMetersShown.store (shown); }

    /** Relative encoder movement: moves the slot's position by delta/127 through the
        binding's range and inversion, wrapped in a begin/end gesture. Relative behavior is
        what makes page and Performance changes jump-free — there is no stale absolute
        position to snap to. Returns false, moving nothing, for an unknown, unassigned or
        unresolved slot. */
    bool nudgeControlSlot (const juce::String& pageId, const juce::String& slotId, int delta);

    /** A long press on a pad's layer button: the pad steps to its next layer, wrapping at its
        count. Returns the layer now active, or -1 for an unknown page. */
    int cyclePadLayer (const juce::String& pageId, int padIndex);

    /** The colour a pad should be lit on the hardware, 0xRRGGBB with its state already in the
        brightness: the active layer's colour at full strength when it is assigned (and ON, for
        a latching pad), a third of it for a latching pad that is off, a tenth for an empty
        layer of a pad that has several (so the layer still reads), and dark for a plain empty
        pad. An assignment that no longer resolves is dim red. */
    int padLight (const juce::String& pageId, int padIndex) const;

    /** How bright switch `index` (S1..S8, above pad `index`) is on the keyboard, 0..127: full
        when a short press of it goes to this page, the one showing (or its parameter is on),
        low when it does anything else, dark when the page gives it nothing. The same rule as
        its tile on the screen (screenLayout.js, switchFace). */
    int switchLight (const juce::String& pageId, int index);

    /** A pad struck (down) or released on the surface's own port: drives the slot on the pad's
        active layer the way a learned note would — momentary follows the pad, a latching pad
        flips on the strike. Skipped (false) when that slot has a learned binding, because the
        learned path already plays it and a toggle driven twice is a toggle that did nothing. */
    /** A pad with NOTHING on its active layer (no binding, no learned note) plays the Chords
        pads instead, in the CTRL49's own bank (0..3 = A..D): the focused part's Chords module
        when it has the Pads layer on, else the first part that does. */
    bool pressSurfacePad (const juce::String& pageId, int padIndex, bool down,
                          int velocity = 100, int bank = 0);
    /** padLight for the pad bank the surface is on: a free pad playing chords is lit in its
        chord's colour, bright while it sounds. */
    int padLight (const juce::String& pageId, int padIndex, int bank) const;
    /** " | B Am7" — the bank and the chord the surface's Chords part last played from the
        set, for a control page's title; empty when no part plays chords from pads. */
    juce::String surfaceChordTitle (int bank) const;
    /** The same for any pressable control — a pad or a button, on the layer it is playing. */
    bool pressSurfaceControl (const juce::String& pageId, const juce::String& kind, int index, bool down);

    /** A fader on the surface's own section moved to position 0..1 (minimum/maximum: what it
        swept through since the last call). Drives the fader slot on the active fader layer,
        with soft takeover always on: these faders have no motors, so after a page or layer
        change the fader only takes over once it reaches the value it would otherwise jump. */
    bool moveSurfaceFader (const juce::String& pageId, int faderIndex, float position,
                           float minimum, float maximum, const juce::String& sourceId = {});

    /** Bank ◀ ▶: the whole fader bank steps to its previous or next layer. Returns the layer now
        active, -1 for an unknown page. */
    int stepFaderLayer (const juce::String& pageId, int delta);

    /** Whether HoSTage reads Mackie Control / HUI ports as controls (the default) rather than
        passing them to the instruments as MIDI. Persisted in mackie-section.json. */
    // Message thread. The connected LIVE page consumes this row; other pages use normal mappings.
    std::function<bool(int)> onCtrl49Bank;
    std::function<bool (int, float, float, float)> onCtrl49Fader;
    std::function<bool (int, bool)> onCtrl49BlueButton, onCtrl49YellowButton, onCtrl49GreenButton, onCtrl49RedButton;
    const juce::String& feedbackFinderTarget() const { return feedbackTarget; }
    int feedbackCandidateHz() const { return feedbackHz; }
    void holdTalkback (const juce::String& returnId, const juce::String& owner, bool down);
    bool mackieSectionEnabled() const { return mackieSection.load(); }

    /** The surface broker reports manual page changes so a captured scene can remember the
        layout the player was actually looking at. Recall is a one-shot request: consuming it
        prevents the service from fighting later Page Left/Right presses. */
    void noteSurfacePage (const juce::String& pageId) { currentSurfacePageId = pageId; }
    juce::String consumeSurfacePageRequest()
    {
        requestedSurfacePageForSong = false;
        return std::exchange (requestedSurfacePageId, {});
    }
    /** Whether the page waiting in consumeSurfacePageRequest was asked for by a song gone to in
        the setlist (its own page, or its scene's). Read before consuming. The broker leaves the
        CUE page up over such a request: whoever is on CUE is reading the set. */
    bool surfacePageRequestIsForSong() const { return requestedSurfacePageForSong; }

    /** A stage page that was just switched on ("cueOnSurface" and the rest) asks to be shown,
        once: "cue", "live", "layers", "meters", "soundcheck", "discover" or "changes". Whoever
        switches a page on wants to see it. Empty when nothing is waiting. */
    bool chainFollowsSelection() const { return followingSelection && knobsFollow; }
    std::pair<juce::String,juce::String> requestedChainModule() const { return {surfaceChainPart,surfaceChainSlot}; }

    void releaseBuildPad (const juce::String& key);
    juce::String buildPatternId,buildSamplePart;
    bool buildLaneMuted(const juce::String& pattern,const juce::String& lane)const {return liveKitMutes.count({pattern,lane})!=0;}
    void buildPressure(int pad,int pressure);
    std::map<int,std::pair<juce::String,int>> sampleAuditions;
    void releaseSampleAudition(int pad);
    juce::StringArray buildToolPage(const juce::String& kind,int encoder=-1,int delta=0,int pad=-1);
    std::set<std::pair<juce::String,juce::String>> liveKitMutes;
    bool buildEnergyLinked=false,buildRecordPads=false;
    bool padPressureSeen=false;int firstKitVelocity=-1;bool variableKitVelocity=false;
    int toolLane=0,toolStep=0,toolBars=4,toolMic=0,beatboxBars=1,toolSample=0;
    juce::String consumeSurfaceStagePageRequest()
    {
        return std::exchange (requestedSurfaceStagePage, {});
    }

    /** Hardware-surface input from the screen in the app ("surfaceInput"): three-byte CC
        messages shaped exactly as the keyboard's hidden cable sends them, so the broker reads
        a click on the app's Page Right and a press of the real one through the same reducer.
        Drained by the broker on its tick; the queue is bounded so a UI with nobody draining
        it cannot grow it without end. */
    std::vector<std::vector<std::uint8_t>> consumeVirtualSurfaceInput()
    {
        return std::exchange (virtualSurfaceInput, {});
    }

    /** Whether the hardware surface should be driven at all ("setSurfaceActive"). The editor
        clears it when its HoSTage tab closes, so the keyboard goes back to its own screen then
        rather than when the whole program exits; reopening the tab sets it again. A shell with
        no such tab never sends it, and the default is on. */
    bool hardwareSurfaceWanted() const noexcept { return surfaceWanted; }

    /** The MIDI port names the controller drawing is matched against (SurfaceProfile::
        portNameHints). Null uses the system's ports; tests put fake ones here. */
    std::function<juce::StringArray()> midiPortNamesForProfiles;
    static juce::StringArray currentMidiPortNames();

    // -- the Stage 6 performance system ------------------------------------------------------

    /** Recompiles the patterns and clips and publishes them to the engine. Called after any
        edit that changes what would play — a pattern, a clip, the part roster, or a plug-in
        load that makes an automation target resolvable again. */
    void recompilePerformance();

    perf::PerformanceEngine& getEngine()              { return rack.getEngine(); }

    /** Launches a scene by id: its clips through the engine's quantized launch, the rest of
        it (slots, macros, focus, page, tempo) when the launch actually lands. Returns false
        for an unknown scene. */
    bool launchScene (const juce::String& sceneId);

    /** Recalls setlist item `index`, or the next/previous one. A scene that cannot be
        recalled leaves the rig where it was and reports why (§18.8.9). */
    bool goToSetlistItem (int index);

    // -- the performance surface runtime (Stage 6, §18.8.10) ---------------------------------
    // Stage 3's rule again: the hardware driver never touches an engine object. It reads
    // these projections and sends these movements, and both go through the same code the UI
    // does. Polling here is deliberately the caller's business — the surface refreshes at
    // whatever rate it can stand, entirely apart from musical scheduling.

    struct SurfaceTransport
    {
        bool playing = false;
        double tempo = 120.0;
        int bar = 1;
        int beat = 1;
        int beatsPerBar = 4;
        bool externalClock = false;
        bool clockLost = false;
        juce::String song;    // the setlist song that is on, "" before the set starts
        juce::String scene;   // the scene last applied
    };

    struct SurfaceClip
    {
        juce::String clipId;
        juce::String name;
        bool active = false;
        bool pending = false;
        float phase = 0.0f;
    };

    SurfaceTransport surfaceTransport() const;
    /** Clips in document order — which is pad order, so pad N is clip N and stays clip N. */
    juce::Array<SurfaceClip> surfaceClips() const;
    juce::StringArray surfaceSceneNames() const;

    /** A pad press on the clip bank: launches an idle clip, stops a running one. */
    bool surfaceClipPad (int padIndex);
    /** A pad press on the scene bank. */
    bool surfaceScenePad (int padIndex);
    /** A pad press on the step bank: toggles that step of the surface-focused lane, which is
        step triggering without a second editing model. */
    bool surfaceStepPad (int padIndex);
    /** Which lane the surface's encoders and step pads address. */
    bool setSurfaceLane (const juce::String& patternId, const juce::String& laneId);

    enum class SurfaceEncoder { tempo = 0, swing, gate, rate, length, probability, velocity, masterLevel };

    /** A relative encoder movement on the performance page. Returns false when there is
        nothing focused for that encoder to move. */
    bool nudgePerformanceEncoder (SurfaceEncoder encoder, int delta);

    // -- the scripting surface (Stage 6, §18.8.11) -------------------------------------------
    // Scripts observe approved events and call a bounded set of actions. They never see the
    // engine, never run on the audio thread, and cannot reach anything not named here — the
    // baseline's "bounded APIs" made literal.

    /** Runs one approved action. Returns an empty var for an unknown or refused action, so a
        script cannot discover the rest of the command surface by probing. */
    juce::var runScriptAction (const juce::String& action, const juce::var& payload);

    /** A read-only snapshot for scripts: transport, clips, scenes and the setlist position. */
    juce::var scriptPerformanceState() const;

    // -- the generated product's DAW surface (Stage 7, §18.9.3) ------------------------------
    // The curated automation set, deliberately small and deliberately INDEX-STABLE: macro
    // slot N is DAW parameter N whether or not a macro exists there yet, so a project's
    // automation lane still means the same thing after the rack is edited. Exposing every
    // inner plug-in parameter instead would make a DAW project unmanageable and would break
    // the moment an instrument was swapped — which is exactly what the baseline forbids.

    static constexpr int exposedMacroCount = 16;

    float exposedMacroValue (int index) const;
    /** Writes one exposed macro through the Stage 5 macro path (its targets, its ranges).
        An index with no macro behind it is accepted and does nothing — the parameter still
        exists, because a stable surface is the point. */
    bool setExposedMacroValue (int index, float value);
    juce::String exposedMacroName (int index) const;

    int sceneCount() const;
    juce::String sceneNameAt (int index) const;
    /** Launches scene `index`; -1 (or an unknown index) is "no scene", not an error. */
    bool selectSceneByIndex (int index);
    int selectedSceneIndex() const;

    float masterLevel() const;
    void setMasterLevel (float level);

    /** What the DAW should be told about this instance: what the render sequence actually
        costs, and the longest tail anything loaded claims.

        The latency comes from the graph rather than from a sum computed beside it, because
        the graph is what builds the sequence and inserts the compensation delays. A sum over
        parts and the master chain misses a return chain entirely, and a short latency report
        puts the whole instance early against every other track in the project. */
    int reportedLatencySamples() const;
    double tailLengthSeconds() const;

    /** How many stereo output buses the product renders (§18.9.3 multi-output). */
    int outputPairCount() const;

    // -- project portability and recovery (Stage 7, §18.9.4) ---------------------------------
    // A DAW instance uses the SAME Runtime State schema as the standalone — there is no
    // DAW-only Performance format — and carries the identity and compatibility data a project
    // needs to be reopened somewhere else and either work or say exactly why not.

    /** What a restore could not resolve, kept until the next successful one. A project opened
        on a machine missing a plug-in reports it here rather than quietly dropping the part:
        the identity and state blob stay in the manifest, so installing the plug-in and
        reopening the project is the whole repair (§18.9.3 "missing-content recovery"). */
    struct RestoreReport
    {
        juce::StringArray missingInstruments;   // display names, or ceIds when that is all we have
        juce::StringArray missingEffects;
        juce::StringArray notes;                // anything else worth saying out loud
        bool degraded() const { return ! missingInstruments.isEmpty() || ! missingEffects.isEmpty(); }
    };

    /** Computed live from what the rack could and could not resolve — always current, and
        therefore never a stale claim about a repair that has since happened. */
    RestoreReport lastRestoreReport() const;

    // -- multi-instance arbitration (Stage 7, §18.9.3) ---------------------------------------
    // Several outer-VST3 instances (and the standalone) share one per-user data directory, so
    // two things need an owner: the hardware surface, which is a physical device only one
    // instance can drive, and the catalogue, which is a file two scanners must not interleave.

    /** True when this instance currently owns the hardware surface. */
    /** The library browser as the hardware sees it (Sound Browser Stage F). Public because the
        CTRL49 broker draws and drives it, and it owns no browsing state of its own: the screen,
        the workspace's mirror of it and the encoders are all faces on the one flag and the one
        cursor kept here, or they drift apart the first time somebody browses from the computer
        instead of from the keys.

        A surface that declares nothing gets a zeroed BrowseSurface, which every function in
        SurfaceBrowse.h handles by refusing rather than by inventing. */
    using SurfacePreset = ctrl49::BrowserPreset;
    std::vector<SurfacePreset> surfacePartPresets (const juce::String& partId);
    void loadSurfacePartPreset (const juce::String& partId, const juce::String& recordId);
    surface::BrowseSurface browseSurface() const;
    /** The facets the encoders turn — the library's own values, never invented ones. */
    std::vector<surface::BrowseFacet> browseFacets() const;
    std::vector<surface::BrowseEntry> browseResults() const;
    bool browsingOnSurface() const               { return surfaceBrowsing; }
    surface::BrowseCursor browsePosition() const { return browseCursor; }

    // -- the CTRL49's stage pages (Ctrl49StagePages.h) --------------------------------------
    // Each is a page the surface has only once it is asked for, like the browser.
    int controlScreenSkin() const { return surfaceSkin; }
    const LineCheck& getLineCheck() const { return lineCheck; }
    void startLineCheck();
    const practice::Session& getPracticeSession() const { return practiceSession; }
    bool soundcheckOnSurface() const             { return surfaceSoundcheckPage; }
    bool layersOnSurface() const                 { return surfaceLayersPage; }
    bool discoverOnSurface() const               { return surfaceDiscoverPage; }
    bool cueOnSurface() const                    { return surfaceCuePage; }
    bool changesOnSurface() const                { return surfaceChangesPage; }
    bool metersOnSurface() const                 { return surfaceMetersPage; }
    bool liveOnSurface() const                   { return surfaceLivePage; }

    /** The CTRL49's METERS page: every part's level after its inserts and fader, left and right,
        and the master's after its fader, as the rack meters them for the app. The levels are the
        loudest peak since the page last took them (the pump drains the rack at 30 Hz, the page
        redraws at 10), so no transient falls between two redraws; taking them starts the next
        interval. The faders are the parts' volumes and the master level, linear 0..2. */
    struct SurfaceMeterPart
    {
        juce::String id, name;
        float left = 0.0f, right = 0.0f;   // linear peak, 1 = 0 dBFS
        float volume = 1.0f, reduction = 0.0f;
        bool muted = false, enabled = true;
    };
    struct SurfaceMeters
    {
        std::vector<SurfaceMeterPart> parts;   // the rack's parts, in order
        float masterLeft = 0.0f, masterRight = 0.0f, masterVolume = 1.0f;
    };
    SurfaceMeters takeSurfaceMeters();

    /** The setlist's cue screen for the CTRL49 (CUE): the song on stage, its clocks, the section
        playing and what comes next. Empty (no songs) without the setlist feature. */
    struct SurfaceCue
    {
        int songs = 0, current = -1;
        bool loading = false;
        juce::String song;
        double tempo = 0.0;
        int songSeconds = 0, setSeconds = 0, plannedSeconds = 0;
        juce::StringArray notes;          // a line each, blank lines dropped
        juce::String section, nextSection;
        int sectionBar = 0, sectionBars = 0;
        juce::String nextSong;
        int nextReady = -1;               // the next song's rig preloaded, 0-100; -1 = nothing to preload
        juce::StringArray names;          // every song's name, for E1's pick
    };
    SurfaceCue surfaceCue();

    /** The CTRL49's CHANGES page: the focused part's live parameters against a save of its
        sound. `back` 0 is the latest save, then older ones, then the sound it branched from (or,
        never saved, the sound as loaded). Reading a save applies it to the plug-in and puts back
        what was there, as diffVersions does, so each save is read once and kept. */
    struct SurfaceChangeRow
    {
        juce::String id, name, savedText, nowText;   // id: the parameter's definitionId
        float saved = 0.0f, now = 0.0f;              // normalised
    };
    struct SurfaceChanges
    {
        juce::String problem;          // why there is nothing to compare; empty when there is
        juce::String partId, sound, against;
        juce::int64 savedAtMs = 0;
        int saves = 0, back = 0, total = 0;
        float listen = 1.0f;           // where between the save (0) and now (1) the part plays
        juce::Array<SurfaceChangeRow> changed;
    };
    SurfaceChanges surfaceChanges (int back);
    /** Plays the focused part `amount` of the way from save `back` (0) to how it is now (1), on
        its parameters, as morphVersions blends. 1 puts back exactly what was there, and so does
        any command other than reading or the surface's own input. */
    void surfaceChangesListen (int back, float amount);

    struct SurfaceSoundcheckSong
    {
        juce::String name;
        bool checked = false;         // the reference check has run for it
        juce::String basis;           // what it was checked against
        juce::StringArray problems;   // what the check found, as the check words it
        bool measured = false;
        double rmsDb = -120.0;        // the measured average level, dBFS
        double peakDb = -120.0;
        double seconds = 0.0;         // how long it was measured
        double loadSeconds = -1.0;    // how long it took to load when last recalled; -1 = not yet
        bool loadPreloaded = false, loadTimedOut = false;
    };
    /** Whether the setlist preloads ahead at all: a slow song is a problem only when it is off. */
    bool setlistPreloadsAhead() const;
    /** The setlist in order with what its soundcheck holds for each song, the song being
        measured read live. Empty without the setlist feature. */
    juce::Array<SurfaceSoundcheckSong> surfaceSoundcheck();
    /** The notes held on the MIDI inputs now, as they were played: note number and velocity, one
        entry a note whichever input or channel holds it, lowest first. */
    std::vector<std::pair<int, int>> surfaceHeldNotes();

    struct SurfaceDiscoverSound
    {
        juce::String recordId, name, instrument, category;
        float brightness = 0, attack = 0;   // where it sits on the map, 0..1 (SonicProfile)
        int percent = 0;                    // how like what you load, as the app words it
        bool kept = false;                  // a favourite
        juce::String likeName;              // the sound you load that it is nearest
        int likeLoads = 0;                  // and how often you have loaded that one
    };
    struct SurfaceDiscover
    {
        bool enough = false;                // habitualProfile had enough to go on
        juce::Array<SurfaceDiscoverSound> sounds;   // never opened, nearest first, kept to the kind
        juce::StringArray kinds;            // the categories among the suggestions, most first
        float centreBrightness = 0, centreAttack = 0;
        juce::Array<std::pair<float, float>> regulars;   // brightness, attack of what you load most
        int neverOpened = 0;                // the library's count, as the Sounds page gives it
        int regularsCounted = 0;            // measured sounds you have loaded: the centre's basis
    };
    /** What you own and have never opened, nearest first to what you load (unplayedLikeHabits),
        with the map around it: for the CTRL49's DISCOVER page. `kind` keeps the list to one
        category; empty is every kind. */
    SurfaceDiscover surfaceDiscover (const juce::String& kind, int count);

   #if JUCE_LINUX
    void reopenCtrl49PlayingInputs();
   #endif
    bool ownsHardwareSurface() const;
    /** Claims the surface for this instance, taking it from an instance whose heartbeat has
        gone stale. Returns false when another live instance holds it. */
    bool claimHardwareSurface();
    void releaseHardwareSurface();
    /** A human-readable owner for the UI ("this instance", "another instance", "nobody"). */
    juce::String hardwareSurfaceOwner() const;

    // -- platform support and active-hosting evidence (Stage 7, §18.9.7, §18.9.8) -------------

    /** The compatibility matrix, run on this machine. "It compiles" is not support. */
    PlatformReport platformReport() const;

    /** Incidents where a plug-in was live when the process died — the field data §18.9.8
        requires before anyone builds active isolation. Not isolation itself, on purpose. */
    juce::Array<ActiveHostingMarker::Incident> activeHostingIncidents() const;

    // -- safe startup (§17.1, §18.3.3) --------------------------------------------------------
    // The other half of the marker Stage 7 wrote. A plug-in that was live when the process
    // died does not load again on the next start; the part keeps its identity and state and
    // reports itself degraded, exactly as a missing plug-in already does.

    SafeMode::Level safeModeLevel() const;
    /** Levels are sticky. Raising to noThirdParty takes effect at the next restore; dropping
        to normal does not resurrect the parts this run refused — reopening the project does,
        which is the same repair a newly installed plug-in needs. */
    void setSafeModeLevel (SafeMode::Level level);
    juce::Array<SafeMode::Suspect> safeModeSuspects() const;
    /** The user vouches for a module: it loads again from the next restore. */
    void clearSafeModeSuspect (const juce::String& modulePath);
    void clearAllSafeModeSuspects();
    /** Why this module will not be loaded on this run, or empty when it will be. */
    juce::String safeModeRefusal (const juce::String& modulePath) const;

    // -- session recovery (§17.3) --------------------------------------------------------------

    /** What the last run was doing when it stopped, and what there is to go back to. */
    SessionRecovery::Report recoveryReport() const;
    /** The user has read it; the standing last-known-good offer survives. */
    void acknowledgeRecoveryReport();
    /** Replaces the live session with the last state this product is known to have run
        cleanly, and restores the rack from it. Returns false when there is none. */
    bool restoreLastKnownGood();
    /** Parts and effect slots whose stored state no longer matches the digest saved with it.
        Never emptied by loading: a damaged blob is kept and reported, never quietly dropped. */
    juce::StringArray damagedStateNotes() const   { return stateDigestMismatches; }

    // -- licensing (§19 "Trust", §20, §26.2, §27) ----------------------------------------------
    // The public key and the product id come from the Host Project manifest, so a generated
    // instrument carries its own — one build's licence is not another's.

    licensing::LicenceStatus licenceStatus();
    licensing::Entitlements entitlements();
    /** Installs a licence from the text of a licence file. Empty on success, else the reason. */
    juce::String installLicence (const juce::String& licenceFileText);
    void removeLicence();
    juce::String activateLicenceHere();
    juce::String deactivateLicenceHere();
    juce::Array<licensing::LicenceStore::Activation> licenceActivations();

    /** True when the edition allows it. When it does not, emits the refusal — one sentence
        naming what would allow it and what still works — so no caller has to compose one. */
    bool requireFeature (licensing::Feature feature);

    // -- support bundle (§17.7) ----------------------------------------------------------------

    /** What this machine would contribute to a bundle: version, OS, architecture, the devices
        and surfaces actually seen. Filled here because only the service knows them. */
    SupportBundleContents supportBundleContents() const;
    /** Exactly what would be written, before anything is. §17.7's "with user review" is this. */
    juce::Array<SupportBundle::Entry> previewSupportBundle (const SupportBundleOptions& bundleOptions) const;
    /** Writes the bundle. Empty on success, otherwise the reason. */
    juce::String writeSupportBundle (const juce::File& destination,
                                     const SupportBundleOptions& bundleOptions) const;

    /** Offline render/bounce (§18.9.3). A bounce must be deterministic and must not spray
        MIDI at hardware that is not part of the render, so hardware ports are released while
        it runs and re-opened when it ends. Everything else is already deterministic: the
        engine's randomness is seeded. */
    void setOfflineRender (bool offline);
    bool isOfflineRender() const                       { return offlineRender; }

    /** MIDI arriving from any enabled input, noted for the activity readout (§26.2's "test
        keys" — a person plugging a keyboard in needs to SEE notes arrive before anything is
        loaded to play them). Called from the MIDI thread by the observer below; tests call it
        directly, which is the whole reason it is public. Only channel voice messages are
        noted — clock and active-sensing would light the indicator continuously. */
    void observeMidiEndpoint (const juce::String& id, const juce::String& name, const juce::MidiMessage& message);
    void noteMidiActivity (const juce::String& deviceName, const juce::MidiMessage& message);
    /** The same, stamped with the caller's clock (milliseconds, any epoch — only differences
        are read). The two-argument form stamps the real clock; tests pass their own so "held
        for twenty seconds" can be asserted in twenty microseconds. */
    void noteMidiActivity (const juce::String& deviceName, const juce::MidiMessage& message,
                           double nowMs, const juce::String& endpointId = {});

    /** MIDI health, judged from what the inputs have sent (§26.2's "test keys", grown up):
        - a note down for stuckNoteMs with nothing else from its keyboard since is a stuck
          note; down that long with the keyboard still talking is a long-held note, named
          as such and not as a fault;
        - a controller that changed jitterMinChanges times inside jitterWindowMs while moving
          no more than jitterMaxRange steps is jittering — a noisy pot, nobody's hand;
        - a program change from an input is named, because the zone filter forwards it and
          the instrument on that channel changes sound without a preset being chosen here;
        - an input the system listed once and no longer lists is gone, and every note it
          left down is stuck by definition.
        `presentInputNames` is the system's current list; the pump passes the real one,
        tests pass what they like. Re-emits state when the set of issues changes, and a
        light instrumentHostMidiHealth event while any issue stands so the ages tick. */
    void evaluateMidiHealth (double nowMs, const juce::StringArray& presentInputNames);

    static constexpr double stuckNoteMs = 20000.0;
    static constexpr double jitterWindowMs = 2000.0;
    static constexpr int jitterMinChanges = 12;
    static constexpr int jitterMaxRange = 3;

    /** Controlling thread. Drains every part's parameter-change marks (vendor editors and
        automation report through listeners that may fire on the audio thread) and emits one
        coalesced instrumentHostParamValues per part that changed — current value and text,
        read now, not whatever the callback once saw. The owner pumps this from a UI-rate
        timer; tests call it directly. */
    void drainParameterEvents();
    // The same UI-rate pump emits instrumentHostMeters { channels:[{id,left,right}] }.
    // Peaks are linear, may exceed unity, and never enter the saved Performance state.

private:
    struct ClassInfoForCommit
    {
        juce::String ceId, modulePath, name, vendor;
    };

    void emitState();
    void emitStateSoon();                       // at most four a second
    std::atomic<bool> stateEmitPending { false };
    juce::String historyModel() const;
    juce::String historySnapshot (bool capturePluginState = true);
    juce::String historyBlockedReason(bool includePendingLoads = true);
    void restoreEditHistory (bool redo, int steps);
    void emitError (const juce::String& message);
    /** Not const, and that is the licence block's doing: the licence store is built on first
        need because its public key lives in the Host Project, which is itself loaded lazily.
        Its one caller, emitState, is not const either. */
    juce::var buildStatePayload();
    static juce::var scanProgressPayload (const juce::String& line, bool done);

    /** Runs the load transaction for a part: begin ticket, instantiate, commit; on success
        `afterCommit` runs with the live instrument before anything is announced — the
        vendor-preset apply rides there. `primedState` is a library preset's state, handed
        to the commit (InstrumentRackHost::commitLoad) rather than written into the part
        first, so a load that never commits leaves the part as it was. */
    struct PartHistoryEdit
    {
        juce::String label;
        bool newPart;
        bool replacesChain;
    };
    juce::String partHistorySnapshot(const juce::String& partId, bool newPart, bool includeInserts=false);
    juce::String effectHistorySnapshot (const juce::String& effectId, bool newSlot);
    bool validRackPlacement (const juce::var& plan, const juce::String& targetId = {}) const;
    void applyRackPlacement (const juce::String& targetId, const juce::var& plan);
    void recordPartHistory(juce::String snapshot, const juce::String& label);
    void requestInstrument (const juce::String& partId, const juce::String& ceId,
                            std::function<void (juce::AudioProcessor&)> afterCommit = {},
                            std::function<void (bool, const juce::String&)> completion = {},
                            bool failoverAttempt = false,
                            std::optional<juce::String> primedState = std::nullopt,
                            PartHistoryEdit edit = {{},false});

    juce::Array<juce::File> scanRoots() const;
    void pollPluginFolders();
    void runScanNow(const juce::Array<juce::File>& roots, const juce::StringArray& selected);
    void restoreSessionImpl (bool includePerformance);
    void ensureHostProject();
    void ensureLibrary();

    /** Writes the library's pending changes and SAYS when that failed. Every call site used to
        drop the result, so a read-only folder, a full disk or a library that could not be opened
        all looked exactly like a save. Returns false on any of those.

        A row update now, not a rewrite of the whole index: milliseconds, where the JSON index cost
        a second per click at 12,000 presets. A failure no longer loses the change either: it stays
        in the library's journal, and the next sync (any save, or tickLibrarySync) writes it. */
    bool saveLibrary()                  { return syncLibrary (false).ok(); }
    /** `readOthers` also reads what other processes wrote, which can move records in memory:
        only tickLibrarySync passes true, because a command may be holding a record pointer. */
    LibraryStore::SyncReport syncLibrary (bool readOthers);

    /** Another CONspire on the same library (the standalone and the plug-in in a DAW, say) writes
        to it too. Once a second, on the controlling-thread pump: write anything still pending
        from a busy moment, and read what the other process wrote, so the browser shows it. The
        check is one counter read when nothing has changed. */
    void tickLibrarySync();
    juce::uint32 lastLibrarySyncCheckMs = 0;
    /** Merges and saves the shared plug-in catalogue, reporting a failure once per streak. */
    bool saveCatalog();

    /** One record's worth of work for the auditioner, copied off the library on the controlling
        thread so the job never reads a structure somebody else is editing. */
    struct AnalysisTask
    {
        juce::String recordId, name, targetCeId, sourceType, sourceLocator, stateBlobBase64,
                     fingerprint, descriptionXml;
    };

    juce::Array<AnalysisTask> analysisBacklog (bool remeasureEverything) const;

    /** Plays a record's snapshot immediately if there is one. Returns what happened, for the
        event the browser draws its indicator from: "snapshot", "live" (nothing stored, so the
        plug-in is the only route) or "silent". */
    juce::String beginAudition (const LibraryRecord& record, const juce::String& partId);
    void emitAudition (const juce::String& recordId, const juce::String& stage,
                       const juce::String& detail = {});
    /** The phrase an audition plays: a single note, a chord, or what you last played. */
    juce::Array<RecentNote> auditionPhrase() const;
    void emitSurfaceBrowse();
    /** Where the beat clock is now: the transport's position while it rolls, and a free count
        at the same tempo while it is parked — the convention the arpeggiator already uses. */
    double nowBeats() const;
    void playPhrase (const juce::String& partId);
    /** The live instrument arrived: fade the snapshot out and play the phrase through it. */
    void handOffAudition (const juce::String& partId);
    void runAnalysisNow (juce::Array<AnalysisTask> tasks);
    void emitAnalysisProgress (int done, int total, const juce::String& what, bool running);
    /** Applies a record's stored state to a live processor. Empty return = it took; otherwise
        the sentence to show. One definition, because loading a preset onto a part and playing
        it to measure it are the same operation with different reasons. */
    juce::String applyRecordState (juce::AudioProcessor& instrument, const LibraryRecord& record) const;
    /** A raw captured state onto a live processor. Empty return = it took. */
    static juce::String applyStateBlob (juce::AudioProcessor& instrument, const juce::String& base64);
    /** Every host-visible parameter's normalised value and its text, in descriptor order. */
    struct ParameterReading { juce::String definitionId, name, text; float value = 0.0f; };
    static juce::Array<ParameterReading> readParameters (juce::AudioProcessor& instrument);

    // -- CHANGES (surfaceChanges) --------------------------------------------------------------
    juce::String heldSoundPart;
    juce::Array<juce::var> heldSoundDifferences;
    void releaseSoundMark();
    void handleSoundMark(const juce::String& cmd, const juce::var& payload);

    struct ChangesTarget
    {
        juce::String key, name;
        juce::int64 savedAtMs = 0;
        int version = -1;              // its index in the record's versions; -1 = `blob`
        juce::String blob;
    };
    juce::Array<ChangesTarget> changesTargets (const LibraryRecord& record) const;
    /** A save's parameters as the plug-in reads them, read once and then kept. nullptr when the
        plug-in refuses the state, or while listening (reading would disturb what is heard). */
    const juce::Array<ParameterReading>* changesSaved (const juce::String& partId, juce::AudioProcessor& instrument,
                                                        const LibraryRecord& record, const ChangesTarget& target);
    void stopChangesListen();
    std::map<juce::String, juce::Array<ParameterReading>> changesSavedReadings;
    struct ChangesListen
    {
        bool active = false;
        juce::String partId;
        juce::MemoryBlock nowState;              // exactly what was there, put back at the end
        juce::Array<ParameterReading> now;       // and its parameters, the "now" end of the blend
        float amount = 1.0f;
    } changesListen;
    /** The part a version command acts on: the one named, else the focused one. */
    juce::String versionTargetPart (const juce::var& payload) const;

    // -- preset morph ("@morph") ---------------------------------------------------------
    /** Reads both ends of the part's morph through its live plug-in — apply A, read, apply
        B, read, put back what was there — and keeps the two parameter vectors. Empty return
        = sampled. The endpoints are runtime: a session opens with the pair and no vectors,
        and the first ride samples them, so nothing stale is ever stored. */
    juce::String sampleMorph (const juce::String& partId);
    /** Moves the part to `amount` between its two ends on every parameter the plug-in
        exposes that differs between them. Anything a plug-in keeps out of its parameter list
        does not move — a parameter blend, said plainly, the same honesty as morphVersions. */
    void applyMorphAmount (const juce::String& partId, float amount);
    /** The part's morph as state carries it: the pair, the amount (the caller passes the
        unmodulated one, as with gain and pan), and why it cannot be ridden right now when it
        cannot. Void when the part has none. */
    juce::var morphProjection (const RackPart& part, float amount) const;
    /** The records `query` keeps, from `offset`, at most `limit` of them (0 = all), plus the
        counts, facets and rail. `counts.matched` is always the whole result, so a page holding
        one slice still knows how long the list is. */
    void emitLibrary (const LibraryQuery& query, const juce::String& consumer = {},
                      int offset = 0, int limit = 0);
    juce::uint64 songRigSerial = 0;
    std::map<juce::String,juce::uint64> pendingSongRigs;
    juce::String saveRackCapture(const Performance&,const juce::String& name);
    void makeSongRigFromSound(const juce::String& itemId,const juce::String& partId,const juce::String& recordId);
    juce::String saveCapturedLibraryRecord (LibraryRecord record);
    void scanVstPresets();
    void scanCataloguePrograms (std::shared_ptr<juce::Array<PluginClassRecord>>, int index);
    bool ingestProcessorPrograms (juce::AudioProcessor&, const PluginClassRecord&);
    std::function<void (const juce::String&)> beginLibraryLoad (const LibraryRecord&, const juce::String& partId);
    void loadEffectPresetRecord (const LibraryRecord&, const juce::String& partId,
                                 bool addNew, std::function<void()> afterLoaded = {});
    /** Availability, computed live against the catalogue (caller holds no locks; this takes
        catalogLock itself): empty = loadable, else the actionable reason. */
    juce::Array<const LibraryRecord*> orderedPartPresets (const RackPart& part);
    juce::String recordUnavailableReason (const LibraryRecord& record) const;
    /** What `availableOnly` means here: the source is still on disk AND the plug-in the record
        targets is in the catalogue. Only the service knows the second half. */
    LibraryAvailability libraryAvailability() const;
    /** One ranked list, shaped for the page: the record, the percentage a person reads, the
        distance it came from, and the axes that agreed or did not. */
    void handleRecordingSelection(const juce::var& payload, bool play);
    juce::Array<juce::var> matchesToVar (const juce::Array<SoundMatch>& matches,
                                         const SonicProfile& to, bool includeDynamics = true) const;
    void loadPresetRecord (const LibraryRecord& record, const juce::String& partId,
                           std::function<void()> afterLoaded = {}, bool newPart = false);
    /** A chain capture applied onto one part: the instrument, its MIDI modules and its
        insert chain, all at once. The instrument and every effect load through the same
        transactions a plain load uses — a capture is a shortcut for the player, never a
        second path into the rack. */
    void loadChainRecord (const LibraryRecord& record, const juce::String& partId, bool newPart);
    void applyChainInserts(const RackPart& source,const juce::String& partId,const juce::String& name);
    /** Layer B of the preset engine: enumerates the live instrument's program list into
        the library as vendor records, scoped to its class. No-op below two programs. */
    /** True when the plug-in had a list and it went into the library - the caller re-emits
        the library then, because a merge nobody is told about is a browser that does not
        show the sounds until something unrelated refreshes it. */
    bool syncTyrellPresetName (const juce::String& partId);
    bool ingestProgramList (const juce::String& partId);
    void loadRackRecord (const LibraryRecord& record);
    void attachParameters (const juce::String& partId);
    void applyPerformance (Performance&& performance);
    /** Mirrors requestInstrument for an effect slot, through the rack's effect transaction. */
    void requestEffect (const juce::String& effectId, const juce::String& ceId,
                        std::function<void (bool, const juce::String&)> completion = {},
                        bool failoverAttempt = false,
                        juce::String historyLabel = {}, bool newSlot = false,bool partOfChain=false);
    /** The live processor behind any target id — a part's instrument or an effect. */
    juce::AudioProcessor* targetProcessor (const juce::String& targetId) const;
    /** After initial parameter/state traffic settles, asks an idle isolated worker to construct
        its editor invisibly. The target is looked up again whenever the timer retries. */
    void scheduleEditorPrewarm (const juce::String& targetId);
    /** The class identity any target currently carries (for binding capture/resolution). */
    juce::String targetClassCeId (const juce::String& targetId) const;
    juce::String targetDisplayName (const juce::String& targetId) const;
    void showEditorForEffect (const juce::String& effectId);
    /** Applies one macro's value to every resolved target through the parameter path. */
    void applyMacroValue (const Macro& macro);
    juce::AudioProcessorParameter* resolveParameter (const juce::String& partId,
                                                     const juce::String& definitionId,
                                                     const ParameterDescriptor** descriptorOut = nullptr);

    // -- virtual parameter addresses (Stage 5) -----------------------------------------
    // '@'-prefixed ids resolve against the rack's own state: "@gain"/"@pan"/"@send:<id>" and
    // "@morph" on a part, "@macro" on a macro id. Values are normalized 0..1 like everything else on
    // the parameter path; writes go through the rack's setters, never a second store.
    static bool isVirtualParameterId (const juce::String& parameterId)
    {
        return parameterId.startsWith ("@");
    }
    bool virtualParameterExists (const juce::String& targetId, const juce::String& parameterId) const;
    float virtualParameterValue (const juce::String& targetId, const juce::String& parameterId) const;
    juce::String virtualParameterText (const juce::String& targetId, const juce::String& parameterId) const;
    juce::String virtualParameterName (const juce::String& targetId, const juce::String& parameterId) const;
    float virtualParameterDefault (const juce::String& targetId, const juce::String& parameterId) const;
    void setVirtualParameter (const juce::String& targetId, const juce::String& parameterId,
                              float normalized);
    /** Writes the destination itself without changing a modulation route's remembered base. */
    void writeTargetValueRaw (const juce::String& targetId, const juce::String& parameterId,
                              float value, bool wrapGesture = false);
    /** A human or automation write changes the base, then active routes are summed onto it. */
    void writeTargetBaseValue (const juce::String& targetId, const juce::String& parameterId,
                               float value, bool wrapGesture = false);
    /** True when targetId+parameterId can be written right now — plug-in or virtual. */
    bool targetParameterExists (const juce::String& targetId, const juce::String& parameterId);
    /** One mapped, gesture-wrapped write through a binding — page slots, nudges and macro
        targets all funnel here so plug-in and virtual addresses share the transform. */
    float writeMappedBinding (const ControlBinding& binding, float value01);

    /** A slot binding resolves only when its part still carries the class it was assigned
        against AND that parameter exists in the live registry — anything else is unresolved,
        shown, and refused for writes. Virtual addresses resolve on existence alone: they
        belong to the rack, not a plug-in class. */
    bool bindingResolves (const ControlBinding& binding) const;
    juce::String slotDisplayName (const ControlBinding& binding, bool resolved) const;
    /** The parameter's current value inverse-mapped into the slot's 0..1 position. */
    static float slotPositionFor (const ControlBinding& binding, float parameterValue);
    /** Where a captured editor picture for this class lives. Keyed by class AND version: a
        plug-in that got a new interface in an update should not keep showing the old one.
        The name is readable and the hash makes it unique — a ceId is an identifier string,
        not a filename, and two classes can share a display name. */
    juce::File snapshotCacheFile (const PluginClassRecord& record) const;
    /** A picture the USER chose for this class. Kept beside the capture rather than
        overwriting it, so "use the plug-in's own picture again" restores whatever was there
        before instead of leaving the class with nothing. */
    juce::File snapshotOverrideFile (const PluginClassRecord& record) const;
    /** Which of the three the class is actually showing: "custom", "vendor", "capture", or
        empty for the generated tile. Published so the UI can offer "revert" only where there
        is something to revert to. */
    juce::String artworkSourceFor (const PluginClassRecord& record) const;
    /** The artwork to publish for a class: the vendor's own, else a captured one, else
        nothing. Order matters — the vendor's picture is of the plug-in, ours is of whatever
        preset happened to be open. */
    juce::File artworkFor (const PluginClassRecord& record) const;
    /** Favourite parameters, per plug-in CLASS rather than per part or per session: you reach
        for the same dozen on the same synth every time, whichever rack it happens to be in
        today. A per-user preference about a plug-in, so it lives beside the catalogue and the
        thumbnails rather than in the Performance. */
    /** Velocity/expression calibrations, per keyboard: named, with the port name they belong
        to. A fact about the owner's hands and desk, so it lives beside the catalogue. */
    /** Module settings saved by name, per module type ("saveModulePreset"). */
    juce::File modulePresetsFile() const
    {
        return options.dataDirectory.getChildFile ("module-presets.json");
    }
    const juce::Array<juce::var>& loadModulePresets() const;
    mutable juce::Array<juce::var> modulePresetsCache;
    mutable bool modulePresetsLoaded = false;
    std::map<juce::String, juce::String> lastModuleActivityByPart;

    juce::File responseProfilesFile() const
    {
        return options.dataDirectory.getChildFile ("response-profiles.json");
    }
    /** The saved profiles, read once and again after each save. */
    const juce::Array<juce::var>& loadResponseProfiles() const;
    /** The saved profile whose port hint matches a connected MIDI port, or a void var. The
        port list is refreshed at most every two seconds: state goes out on every edit. */
    juce::var responseProfileForPorts() const;
    mutable juce::Array<juce::var> responseProfilesCache;
    mutable bool responseProfilesLoaded = false;
    mutable juce::StringArray responseProfilePorts;
    mutable juce::uint32 responseProfilePortsAt = 0;

    juce::File parameterFavouritesFile() const
    {
        return options.dataDirectory.getChildFile ("parameter-favourites.json");
    }
    // -- the owner's own controller --------------------------------------------------------
    // Everything CONspire drives, it drives over MIDI learn, which never cared what device sent
    // the message. So a controller nobody authored a profile for is not unsupported — it is
    // undrawn, and the only thing missing is how many of each control it has. The owner can
    // say, or CONspire can count while they sweep. Stored per user beside the catalogue: it is
    // a fact about their desk, not about a song.
    juce::File userSurfaceFile() const
    {
        return options.dataDirectory.getChildFile ("surface-profile.json");
    }
    /** Answers instrumentHostSurfaceLayout with the drawing in force: the profile named, the
        owner's own controller when they described one, else the first authored profile that
        has a layout. */
    void emitSurfaceLayout (const juce::String& requestedProfileId = {});
    void loadUserSurface();
    bool saveUserSurface() const;
    /** Empty name = the owner has not described a controller, and authored profiles decide. */
    juce::String userSurfaceName;
    ctrl49::SurfaceCapabilities userSurfaceCapabilities;
    bool userSurfaceLoaded = false;
    /** Counting distinct controllers while the owner sweeps everything they want to use. */
    bool userSurfaceLearning = false;
    juce::SortedSet<int> userSurfaceHeard;

    void loadParameterFavourites();
    bool saveParameterFavouriteClass (const juce::String& ceId);
    /** ceId -> the parameter ids marked on that class. Loaded once, on first use. */
    std::map<juce::String, juce::StringArray> parameterFavourites;
    bool parameterFavouritesLoaded = false;

    juce::File libraryFile() const      { return options.dataDirectory.getChildFile ("library.db"); }
    /** Where the library lived before it was a database. Imported once when there is no database
        yet, then left alone as the backup (LibraryStore.h). */
    juce::File legacyLibraryFile() const { return options.dataDirectory.getChildFile ("library.json"); }

    /** The substitutes you accepted, kept DELIBERATELY OUTSIDE library.json (Stage E).
        A library is portable — a Sound Pack is a bundle you hand somebody — and "when this
        rack asks for a plug-in I do not have, play that one instead" is an answer about THIS
        machine and nobody else's. Putting it in the library would export a stranger's
        substitutes onto your rig, so it lives in its own file that never travels. */
    juce::File substitutionsFile() const
        { return options.dataDirectory.getChildFile ("substitutions.json"); }

    /** The sound a rack part wanted, as one key: the plug-in it named and the preset it was
        playing. Keying on the plug-in alone would answer for every preset it ever held, and
        substituting a brass lead is not substituting a soft pad. */
    static juce::String substitutionKey (const juce::String& pluginCeId,
                                         const juce::String& presetName);

    void loadSubstitutions();
    bool saveSubstitution (const juce::String& key);
    juce::File snapshotDirectory() const { return options.dataDirectory.getChildFile ("snapshots"); }
    juce::File libraryPathsFile() const { return options.dataDirectory.getChildFile ("library-paths.json"); }
    void emitHostProject();
    void showEditorFor (const juce::String& partId);
    void hideEditor (const juce::String& targetId = {});
    void startAudio();
    void saveAudioPreferences();
    void refreshListenRoute();
    void rememberListenDevice(const juce::String&);
    juce::String listenDeviceName;
    std::map<std::string,std::string> listenOutputs;
    bool listenDeviceReady=false;
    double nextListenPoll=0;
    void refreshClockOutput();
    void enableAvailableMidiInputs();
   #if JUCE_WINDOWS || JUCE_MAC
    juce::MidiDeviceListConnection midiInputListener;
   #endif
    juce::MidiDeviceListConnection clockPortListener;
    void setLinkEnabled (bool enabled);
    bool linkConsentPending = false;
    int linkRequest = 0, displayedLinkPeers = -1;
    double nextLinkStatus = 0, displayedLinkTempo = 0;
    bool openClockOutput (const juce::String& id);
    juce::String clockOutputId, activeClockOutputId;
    int activeAuxPair (const std::map<juce::String,int>& routes) const;
    std::map<juce::String,int> listenPairByOutput, talkChannelByInput;
    juce::String talkOwner;
    int selectedTalkInput() const;
    std::unique_ptr<FeedbackFinder> feedbackFinder;
    juce::String feedbackTarget, feedbackRack;
    int feedbackHz = 0, feedbackPair = -1;
    void endFeedbackFinder();
    bool pollFeedbackFinder();
    std::map<juce::String, int> clickPairByOutput;
    mutable PlatformReport cachedPlatformReport;
    mutable double nextPlatformProbeMs = 0;
    juce::StringArray disabledMidiIds;
    std::map<juce::String,juce::String> midiDisabledAt;
    void stopAudio();
    /** Reopens the device when a hardware audio return now needs more input channels than
        the running device has. */
    void restartAudioIfNeeded();
    /** Input channels the model's hardware returns need — 0 when none are configured. */
    void openRequiredOutputPairs();
    InterfaceChannelMap inputConnections, outputConnections {"HoSTageOutputs"};
    void applyOutputConnections();
    juce::String outputInterfaceKey() const;
    bool saveOutputConnections (const InterfaceChannelMap&);

    InputSignalProbe lineCheckProbe;
    double lastLinePortCheck = 0;
    LineCheck lineCheck;
    std::atomic<bool> watchLineMidi {false};
    bool watchingLineAudio=false;
    std::mutex lineMidiLock;
    std::vector<MappedMidiPort> pendingLineMidi;
    juce::StringPairArray lineMidiSources;
    double lastLineUpdate=0;
    void endLineCheck();
    void emitLineCheck();
    void pollLineCheck();
    void lineCheckAction (const juce::var&);
    InputSignalProbe inputSignalProbe;
    std::optional<juce::AudioDeviceManager::AudioDeviceSetup> beforeInputLearn;
    juce::String learningPart, learningName, learningDevice;
    double learningStarted = 0;
    void beginInputLearn (const juce::String&, const juce::String&);
    void endInputLearn();
    void pollInputLearn();
    juce::String midiInterfaceKey() const;
    bool saveMidiConnections (const InterfaceMidiMap&);
    void refreshHardwarePorts();
    void pollMidiPortLearn();
    void stopMidiPortLearn (const juce::String& result = {});
    std::atomic<bool> midiPortLearnArmed {false};
    std::mutex midiPortLearnLock;
    juce::String receivedPortId, receivedPortName, midiLearnPart, midiLearnConnection, midiLearnInterface;
    double midiLearnDeadline=0;
    InterfaceMidiMap midiConnections;
    juce::String inputInterfaceKey() const;
    void applyInputConnections();
    bool saveInputConnections (const InterfaceChannelMap&);
    int neededInputChannels() const;
    void emitAudioDevices();

    // -- hardware-part MIDI (Stage 5) ---------------------------------------------------
    juce::StringPairArray listMidiOutputsNow() const;
    std::map<juce::String, std::weak_ptr<juce::MidiOutput>> openMidiPorts;
    std::shared_ptr<juce::MidiOutput> sharedMidiPort (const juce::String& id);
    MidiSendProcessor::Sink openMidiOutputNow (const juce::String& deviceId, juce::String& errorOut);
    /** (Re)opens the part's configured MIDI output into its sender; failures land in
        `hardwareMidiErrors` and the state payload, never in silence. */
    mutable std::map<juce::String,std::unique_ptr<HardwarePageProfile>> hardwareProfiles;
    HardwarePageProfile* pageProfile (const juce::String& partId) const;
    const HardwarePageProfile::Control* profileControl (const juce::String& partId,const juce::String& id) const;
    void writeHardwareControl (const juce::String& partId,const juce::String& id,float value);
    void tickHardwareWrites();
    void beginHardwareRead (const juce::var&);
    void pollHardwareRead();
    void clearHardwareRead();
    struct ProfileRead
    {
        juce::String part, source, input, output, dump, status;
        int channel = 0;
        double deadline = 0;
        juce::StringArray fragments;
        size_t bytes = 0;
    } profileRead;
    std::atomic<bool> readingProfile { false };
    std::mutex profileReadLock;
    juce::String readEndpoint;
    std::vector<juce::MidiMessage> readMessages;
    size_t readBytes = 0;
    void importPanelDocument (const juce::String& partId, bool profile);
    void openHardwarePanel (const juce::String& partId);
    void closeHardwarePanel();
    void pollHardwarePanel();
    TabletRemote tablet;
    BandFollower bandFollower;
    juce::String bandStatus;
    std::shared_ptr<std::atomic<bool>> spareMuted=std::make_shared<std::atomic<bool>>(false);
    void setSpareMuted(bool);

    void applyBandCue(const juce::var&);

    double nextTabletSnapshot = 0;
    void tickTablet();
    juce::var pageCopyReview;
    void reviewPageCopy (const juce::var&);
    void finishPageCopy (const juce::var&);
    HardwareDiscovery discovery;
    std::map<juce::String,std::unique_ptr<juce::MidiInput>> discoveryInputs;
    double nextDiscoveryPoll = 0;
    bool loadedDiscoveryPreferences = false;
    void pollHardwareDiscovery();
    void handleHardwareOffer (const juce::var&);
    unsigned shownLayerNote = 0;
    void publishLayerNote();
    juce::String openedPanelPart, openedPanelOutput, panelInput;
    std::mutex panelMidiLock;
    std::vector<juce::MidiMessage> panelMidi;
    std::atomic<bool> panelListening { false };
    unsigned panelEpoch = 0, panelWindowGeneration = 0;
    void openHardwareMidi (const juce::String& partId);
    /** Builds and sends the Performance-global MIDI Tuning Standard table to one opted-in
        hardware device or software instrument. Compatibility is the destination's concern;
        delivery failures are exposed per part instead of silently pretending it was tuned. */
    bool sendMicrotuningToPart (const juce::String& partId, bool reportError = true, const perf::Microtuning* reset = nullptr);
    void sendMicrotuningToEnabledParts();

    /** Caller holds catalogLock. */
    const PluginClassRecord* findClass (const juce::String& ceId,
                                        const ModuleRecord** moduleOut = nullptr) const;

    // -- Stage 6 internals -------------------------------------------------------------------
    /** Pops everything the engine queued: automation values (applied through the Stage 2
        path), scene landings, clip state changes and captured notes. Runs on the same pump as
        drainParameterEvents. */
    void drainEngineEvents();
    /** Shared scene-launch primitive. Returns the engine token, or zero for an unknown scene.
        The quantize override lets the arranger make every transition a bar boundary without
        changing how the same scene behaves when launched manually. */
    int queueSceneLaunch (const juce::String& sceneId, perf::Quantize quantize);
    bool startArrangementPlayback (int index);
    void stopArrangementPlayback (bool stopClips);
    // What plays: the current song's sections, or the show-wide arrangement when no song is
    // current. `arrangementFor` finds a song's sections by its setlist item id ("" = show-wide).
    const perf::Arrangement& playingArrangement() const;
    perf::Arrangement* arrangementFor (const juce::String& songId);
    void tickArrangement();
    /** Queues one held-fill edge after resolving the clip's configured alternate pattern. */
    bool setClipFillState (const juce::String& clipId, bool active, bool reportError = true);
    /** Converts the requested tail of the always-listening MIDI journal into an ordinary
        editable pattern and clip. Pairing, quantization and document mutation are all
        controlling-thread work; the audio thread only fills the fixed history ring. */
    void createRetrospectiveClip (double seconds);
    void freezeMidiClip (const juce::String& clipId, int cycles);
    /** Starts the persisted browse phrase only after the requested preset has committed.
        Events are advanced by the normal 30 Hz controlling-thread pump and injected into
        the one target part, so rapid browsing can cancel the old phrase without leaving
        future note-ons hidden in a global MIDI collector. */
    void startPresetAudition (const juce::String& partId, bool force = false);
    void stopPresetAudition();
    void tickPresetAudition();
    bool startSoundComparison (const juce::String& partId,
                               const juce::StringArray& requestedRecordIds);
    bool applySoundComparisonIndex (int index);
    void finishSoundComparison (bool keepSelection);
    void startMidiLoop (const juce::String& clipId);
    void finishMidiLoop();
    void cancelMidiLoop();
    void erasePerformanceClip (Performance&, int index);
    void removeMidiLoop (const juce::String& clipId);
    void startGestureRecording (const juce::String& clipId, bool replace);
    void finishGestureRecording();
    void cancelGestureRecording();
    void clearGestureLanes (const juce::String& clipId);
    /** Captures a human-originated normalized value while the gesture recorder is armed.
        Automation playback deliberately never calls this path, so it cannot record itself. */
    struct MacroMovement { float start = 0, last = 0; };
    using ParameterAddress = std::pair<juce::String, juce::String>;
    struct PageTouch { float value = 0; int count = 0; juce::int64 last = 0; };
    std::map<ParameterAddress, PageTouch> pageTouches;
    juce::int64 touchSequence = 0;
    void touchedPageCommand(const juce::String& command,const juce::var& payload);
    std::map<ParameterAddress, MacroMovement> macroLearnValues;
    std::set<ParameterAddress> macroLearnMoved;
    bool macroLearning = false, macroLearnDirty = false;
    struct BindingRangeCapture
    {
        juce::String pageId, slotId, macroId, name;
        ControlBinding binding;
        std::optional<float> bottom;
    } rangeCapture;
    const ControlBinding* rangeBinding(const BindingRangeCapture&) const;
    void handleRangeCapture(const juce::String& cmd, const juce::var& payload);
    void rememberMacroStart(const juce::String& targetId);
    void finishMacroLearn(bool keep, const juce::String& name);
    void recordGestureValue (const juce::String& targetId, const juce::String& parameterId,
                             float value, bool moved = true);
    /** Writes one automation value to its target. No gestures: automation is a continuous
        stream, and wrapping every value would spam the host with begin/end pairs. */
    void applyAutomationValue (const juce::String& targetId, const juce::String& parameterId,
                               float value);
    // -- whole-performance capture and deterministic replay -----------------------------
    void startPerformanceRecording (const juce::String& name, bool rehearsal);
    void finishPerformanceRecording();
    void cancelPerformanceRecording();
    bool drainPerformanceRecordingMidi();
    void recordPerformanceAction (const juce::var& payload);
    bool startPerformanceReplay (const juce::String& takeId);
    void stopPerformanceReplay (bool announce = true);
    void tickPerformanceReplay();
    static bool isPerformanceReplayableCommand (const juce::String& command);
    static juce::String encodePerformanceMidi (
        const std::vector<perf::MidiCaptureJournal::Event>& events,
        juce::int64 startSample);
    static std::vector<perf::MidiCaptureJournal::Event> decodePerformanceMidi (
        const PerformanceTake& take);
    // -- modulation matrix ---------------------------------------------------------------
    static bool validModulationSourceType (const juce::String& sourceType);
    bool modulationRouteResolves (const ModulationRoute& route);
    float modulationSourceValue (const ModulationRoute& route) const;
    void setModulationSourceValue (const juce::String& sourceType,
                                   const juce::String& sourceId, int channel, int number,
                                   float value);
    void applyModulationTarget (const juce::String& targetId,
                                const juce::String& parameterId);
    void applyAllModulationRoutes();
    bool updateModulationBase (const juce::String& targetId,
                               const juce::String& parameterId, float value);
    static juce::String modulationSourceKey (const juce::String& sourceType,
                                             const juce::String& sourceId,
                                             int channel, int number);
    // -- MIDI LFOs ----------------------------------------------------------------------
    struct MidiLfoRuntime
    {
        double cycles = 0.0;
        double lastSeconds = 0.0;
        double syncOriginPpq = 0.0;
        float phase = 0.0f;
        float value = 0.0f;
        bool initialized = false;
        bool retriggered = false;
    };
    void tickMidiLfos();
    float evaluateMidiLfo (const MidiLfo& lfo, MidiLfoRuntime& runtime,
                           double nowSeconds);
    void sendMidiLfoOutputs (const MidiLfo& lfo, float value, double nowSeconds);
    void emitMidiLfoActivity();
    static bool validMidiLfoShape (const juce::String& shape);
    static bool validMidiLfoOutputType (const juce::String& type);
    static bool buildMidiLfoSysEx (const juce::String& text, int value7, int value14,
                                   juce::MidiMessage& message);
    // -- envelope generators ------------------------------------------------------------
    struct EnvelopeRuntime
    {
        enum class Stage { idle, attack, decay, sustain, release };
        Stage stage = Stage::idle;
        std::set<int> heldNotes;
        double stageElapsed = 0.0;
        double lastSeconds = 0.0;
        float stageStartValue = 0.0f;
        float peak = 1.0f;
        float value = 0.0f;
        float progress = 0.0f;
        bool initialized = false;
    };
    void noteEnvelopeGate (int channel, int note, bool on, float velocity);
    void triggerEnvelopeAttack (const EnvelopeGenerator& envelope, EnvelopeRuntime& runtime,
                                float velocity);
    void triggerEnvelopeRelease (EnvelopeRuntime& runtime);
    void tickEnvelopeGenerators();
    float advanceEnvelope (const EnvelopeGenerator& envelope, EnvelopeRuntime& runtime,
                           double nowSeconds);
    void emitEnvelopeActivity();
    static float shapeEnvelopeProgress (float progress, float curve, bool falling);
    static const char* envelopeStageName (EnvelopeRuntime::Stage stage);
    // -- multi-segment envelope generators ---------------------------------------------
    struct MsegRuntime
    {
        double cycles = 0.0;
        double lastSeconds = 0.0;
        float phase = 0.0f;
        float value = 0.0f;
        bool initialized = false;
    };
    void tickMsegs();
    float evaluateMseg (const MsegGenerator& mseg, MsegRuntime& runtime,
                        double nowSeconds);
    void emitMsegActivity();
    // -- random/probability modulators -------------------------------------------------
    struct RandomModulatorRuntime
    {
        double cycles = 0.0;
        double lastSeconds = 0.0;
        std::int64_t step = -1;
        float phase = 0.0f;
        float previous = 0.5f;
        float target = 0.5f;
        float chaosValue = 0.5f;
        float walkValue = 0.5f;
        float value = 0.0f;
        bool initialized = false;
    };
    void tickRandomModulators();
    float evaluateRandomModulator (const RandomModulator& random,
                                   RandomModulatorRuntime& runtime, double nowSeconds);
    void emitRandomModulatorActivity();
    static bool validRandomModulatorMode (const juce::String& mode);
    static float deterministicRandomUnit (int seed, std::int64_t step, std::uint32_t salt);
    /** The half of a scene that is not clips — discrete state lands immediately while its
        continuous snapshot is either cut or handed to sceneMorph. */
    osc::OscService showOsc;
    juce::var oscOutputs() const;
    std::map<juce::String, int> oscEdits;
    int nextOscEdit = 0;
    void configureOscOutput (const juce::var&);
    void importBackingFile (const juce::String& songId);
    juce::File backingFile (const juce::String& asset) const;
    juce::Result collectBackingFiles (const juce::var& show, juce::Array<juce::File>& files) const;
    void selectSongBacking (const juce::Array<perf::BackingStem>&);
   #if JUCE_WINDOWS
    bool checkingWindowsReadiness = false;
    juce::Array<PlatformRow> windowsReadiness;
    std::unique_ptr<juce::ThreadPool> readinessWorker;
   #endif
    std::unique_ptr<juce::ThreadPool> backingImports;
    void sendShowOscCues (const juce::Array<perf::ShowOscCue>&);
    juce::Array<juce::var> sequenceCapture;
    bool sequenceCapturing = false;
    unsigned sequenceErrorCount = 0;
    void editCommandSequence (const juce::var&);
    void captureSequenceCommand (const juce::var&);
    struct QueuedCommand { juce::var step; juce::StringArray path; double due; };
    struct SequenceRamp { double start, end, from, to; };
    std::vector<QueuedCommand> queuedCommands;
    std::map<juce::String, SequenceRamp> sequenceRamps;
    std::map<int, juce::StringArray> sceneSequencePaths;
    juce::StringArray sequencePath;
    void queueCommandSequence (const juce::var&, const juce::String& source);
    void tickCommandSequences();
    void sendShowMidiCues (const juce::Array<perf::ShowMidiCue>& cues);
    void applySceneState (const perf::Scene& scene);
    void tickSceneMorph();
    /** Fills a scene from the rig as it stands right now. */
    void captureSceneFromRack (perf::Scene& scene);
    void refreshSetlistPreloads();
    struct SoundcheckEntry
    {
        juce::StringArray issues;
        juce::String basis, measurementError;
        juce::int64 checkedAt = 0, measuredAt = 0;
        SoundcheckMeter::Reading level;
        // How long its rig took to be ready the last time it was recalled, from setlistGo to
        // the last processor loaded: -1 until it has been recalled. Whether the rig was warm
        // (preloaded) then, and whether the recall gave up waiting (the 15 s timeout).
        double loadSeconds = -1.0;
        bool loadPreloaded = false, loadTimedOut = false;
        juce::int64 loadedAt = 0;
    };
    void noteSongLoaded (const juce::String& itemId, double seconds, bool preloaded, bool timedOut);
    std::map<juce::String, SoundcheckEntry> soundcheckEntries;
    juce::String soundcheckItemId;
    uint64_t soundcheckToken = 0;
    double soundcheckStartedMs = 0, soundcheckEmittedMs = 0;
    SoundcheckMeter::Reading soundcheckReading;
    void checkSetlistSoundcheck();
    void startSoundcheck (const juce::String& itemId);
    void finishSoundcheck();
    void tickSoundcheck();
    juce::String soundcheckCurrentItem() const;
    juce::String soundcheckBlockedReason() const;
    juce::var soundcheckPayload();
    void pumpSetlistPreloadQueue();
    void tickPendingSetlistRecall();
    void drainProcessorFailures();
    void tickAutomaticFailover();
    void beginFailoverAttempt (const juce::String& targetId);
    void retryFailedProcessor (const juce::String& targetId);
    bool rackProcessorsReady() const;
    std::unique_ptr<juce::AudioProcessor> takePreloadedProcessor (
        const juce::String& targetId, const juce::String& ceId, bool effect);
    juce::var performancePayload() const;
    /** The Stage 7 block: the DAW surface, the restore report, the platform matrix, the
        hardware owner and the active-hosting evidence. */
    juce::var productPayload() const;
    /** Everything about whether this install is healthy and what it did about it when it was
        not: safe startup and its suspects, and what this run actually refused. */
    juce::var reliabilityPayload() const;
    /** The edition, the licence behind it, its seats, and what is gated. Never a nag: the
        panel reads this to say what somebody has, not to interrupt them. */
    juce::var licencePayload();

    void savePerformance();
    /** Coalesces continuous mixer gestures before capturing and writing the complete rack. */
    void schedulePerformanceSave();
    /** Persists Hostage-only metadata using the already-captured plug-in blobs. Use for
        changes such as focus and MIDI zones that must never call into every VST. */
    void savePerformanceModel();
    /** Atomically writes one session document and reports a run of failures once. */
    bool writePerformanceDocument (const juce::var& document);
    /** Keeps previous manifest revisions beside the session file: before an overwrite, the
        current file is copied into the revisions directory when the newest copy there is
        older than the snapshot interval, and the directory is pruned to a fixed count. A
        crash or a bad edit costs keystrokes, not the last good rig. */
    void maybeSnapshotRevision();
    bool saveScanPath (const juce::String& path, bool add);

    juce::File catalogFile() const      { return options.dataDirectory.getChildFile ("plugin-catalog.json"); }
    juce::File performanceFile() const  { return options.dataDirectory.getChildFile ("session-performance.json"); }
    juce::File revisionsDirectory() const { return options.dataDirectory.getChildFile ("session-revisions"); }
    /** Checks every stored state blob against the digest saved with it and fills
        stateDigestMismatches. Reports; never repairs, and never deletes a blob. */
    void checkStateDigests();
    juce::File scanPathsFile() const    { return options.dataDirectory.getChildFile ("scan-paths.json"); }
    juce::File hostProjectFile() const  { return options.dataDirectory.getChildFile ("host-project.json"); }

    Options options;
    PluginCatalog catalog;
    // Guards `catalog` only: a scan mutates a copy on its own thread and swaps it in under
    // this lock, so controlling-thread commands never block behind a module's scan timeout.
    // The rack is controlling-thread-only and needs no lock (its audio-thread story lives in
    // the per-part processors' atomics).
    mutable std::mutex catalogLock;
    InstrumentRackHost rack;
    juce::StringArray userScanPaths;
    juce::StringArray editorTargetIds; // instrument/effect editors stacked in the docked pane
    juce::StringArray floatingEditorIds;   // parts whose editors float in their own windows
    bool sessionRestored = false;
    struct EditorVisit
    {
        juce::String classId, blob, presetId, presetName;
        std::vector<float> values;
    };
    std::map<juce::String,EditorVisit> editorVisits;
    void beginEditorVisit(const juce::String& id);
    void finishEditorVisit(const juce::String& id);
    HostEditHistory editHistory;
    bool restoringEditHistory = false;
    int historyPendingLoads = 0;
    // partId -> the generation of its instrument load still being constructed. While one is,
    // the part's live instrument is on its way out, so a preset picked meanwhile must not be
    // applied to it in place: it loads through the transaction and supersedes the first.
    std::map<juce::String, int> instrumentLoadsInFlight;
    bool historyRestorationPending = false;
    juce::StringArray historyUnloadedParts;
    // Stage Lock is deliberately session-only: reopening the application must not strand the
    // owner in a performance view. The unlock clock is native so a WebView click cannot
    // bypass the hold gesture by sending `enabled: false` directly.
    bool stageLocked = false;
    // "Try as player" — the editor running its show as the player will, to test before it
    // creates one. Session-only like Stage Lock; a program installed as a player has no editor
    // to go back to and refuses to leave.
    bool tryingPlayer = false;
    double stageUnlockStartedMs = 0.0;
    static constexpr double stageUnlockHoldMs = 900.0;
    juce::var hostProject;          // the Host Project manifest; loaded/minted on first ask
    bool hostProjectLoaded = false;
    Library library;                // the Stage 4 unified index; loaded on first ask
    LibraryStore libraryStore { options.libraryBusyTimeoutMs };   // where it is kept
    // The rendered previews that make browsing instant, and the ring that remembers what you
    // played so a preset can be auditioned with your own line rather than a middle C.
    std::unique_ptr<SnapshotStore> snapshots;
    /** What the snapshot cache is allowed to cost. Four hundred megabytes is roughly a
        twelve-thousand-preset library; past it, the least recently heard go first. */
    static constexpr juce::int64 snapshotBudgetBytes = 400ll * 1024 * 1024;
    RecentPlay recentPlay;
    juce::String auditionPhraseMode { "recent" };   // "phrase" (the audition settings) | "recent"
    int auditionBars = 4;
    juce::String auditioningRecordId, referencePlayback;
    // Where the hardware browser is. Off until asked for, because a surface that suddenly
    // becomes a browser under somebody's hands is a surface that stopped doing what they had
    // it doing.
    bool surfaceBrowsing = false;
    static constexpr int numControlSkins = 15; // Classic plus live_skin_names.json entries 1–14
    int surfaceSkin = 6; // Midnight on first launch. Existing rigs restore their saved skin ID.
    bool surfaceSoundcheckPage = false;
    bool surfaceLayersPage = false;
    bool surfaceDiscoverPage = false;
    bool surfaceCuePage = false;
    bool surfaceChangesPage = false;
    bool surfaceMetersPage = false;
    std::atomic<bool> layoutMetersShown { false };
    bool surfaceLivePage = false;
    // The loudest peak per meter id since the METERS page last took them (takeSurfaceMeters),
    // filled by the pump from the readings it drains for the app.
    std::map<juce::String, std::array<float,3>> surfaceMeterPeaks;
    std::mutex surfaceMeterLock;
    surface::BrowseCursor browseCursor;
    const double freeRunEpoch = juce::Time::getMillisecondCounterHiRes() * 0.001;
    // What the browser is currently looking at. Every mutation re-emits THIS rather than an
    // empty query: favouriting a record must not silently drop you back to all 12,000 sounds
    // while the filter chips on screen still claim to be on.
    LibraryQuery libraryView;
    // How much of `libraryView` the browser has asked for so far (0 = all of it). An answer the
    // host sends on its own (a favourite toggled, a scan finished) re-sends that much from the
    // top, so the page does not lose the rows it had scrolled to.
    int libraryViewLimit = 0;
    juce::StringArray libraryPaths; // user-added .vstpreset folders, beside the standard roots

    // A folder of one plug-in's presets in a format only that plug-in reads (its own saved state
    // under a vendor extension). Indexed only after a test load showed the plug-in taking two
    // of its files as two different sounds, and taking the first again as the same one.
    struct StateFolder
    {
        juce::String path, ceId, pluginName, extension;
        juce::String status;    // "checking" | "ok" | "refused"
        juce::String detail;
        int count = 0;
    };
    juce::Array<StateFolder> stateFolders;
    int findStateFolder (const juce::String& path) const;
    void saveStateFolders();
    void verifyStateFolder (const juce::String& path);
    void indexStateFolder (int index, juce::Array<LibraryRecord> records);

    // "When a rack asks for that sound and the plug-in is gone, I chose this one." Keyed by
    // substitutionKey(); the value is a library record id. Machine-local — see
    // substitutionsFile() for why it is not in the library.
    juce::StringPairArray substitutions;
    bool libraryLoaded = false;
    /** Whether the current run of library write failures has already been reported. Saves
        happen on favourites, ratings, auditions and every program ingest, so a read-only data
        directory would otherwise put the same notice on screen dozens of times a minute. Reset
        by the first save that works. */
    bool libraryWriteErrorReported = false;
    bool catalogWriteErrorReported = false;
    struct PresetAuditionEvent
    {
        double dueMs = 0.0;
        int note = 60;
        int velocity = 100;
        bool noteOn = true;
    };
    std::deque<PresetAuditionEvent> presetAuditionEvents;
    struct BeatboxTake
    {
        juce::String input,pattern,lane,mode,endpoint;
        int trainingNote = -1;
        std::vector<std::array<float,4>> examples;
        std::map<juce::String,std::vector<std::array<float,4>>> classes;
        juce::Array<juce::var> hits;
        double start=0,end=0,leak=0;
        int bars=1;
    } beatbox;
    std::map<juce::String, juce::var> unsavedBeatboxProfiles;
    juce::var beatboxProfile (const juce::String& endpoint) const;
    juce::String beatboxEndpoint (const RackPart&) const;
    void tickBeatbox();
    struct StepFxBase { float value; bool restore; std::set<int> clips; juce::String ceId; };
    std::map<std::pair<juce::String,juce::String>,StepFxBase> stepFxBases;
    void releaseStepFx(int clip);
    juce::String energySection;
    std::set<juce::String> manualSectionEnergy;
    void endSectionEnergy();
    struct KitGrooveHit { juce::String pattern, lane; double beat, transportBeat; int velocity; };
    std::deque<KitGrooveHit> kitGrooveHistory;
    struct KitProbe{juce::String part,lane,pattern;double deadline=0;};
    KitProbe kitProbe;juce::String kitProbeResult;
    juce::String glideReport,glideReportPart;
    juce::String grooveReport, grooveReportPattern;
    struct HeldBuildPad
    {
        juce::String pattern, lane, mode, clip;
        int pad, velocity, rate, lastStep = -1;
        double nextBeat, startedMs, startBeat;
        std::set<int> erased;int repeatSlot=-1;
    };
    std::map<juce::String,HeldBuildPad> heldBuildPads;
    void tickBuildPads();
    struct DrumRelease { juce::String part; int channel, note; double due; juce::String pattern; int choke; };
    std::vector<DrumRelease> drumReleases;
    std::set<int> presetAuditionHeldNotes;
    juce::String presetAuditionPartId;
    double presetAuditionStartedMs = 0.0;
    bool presetAuditionPlaying = false;
    struct MorphSample
    {
        juce::Array<ParameterReading> a, b;
    };
    std::map<juce::String, MorphSample> morphSamples;   // partId → endpoints, sampled lazily
    std::map<juce::String, juce::String> morphRefusals; // partId → why the last ride could not
    struct SoundComparisonRuntime
    {
        bool active = false;
        juce::String partId;
        juce::StringArray recordIds;
        int index = -1;
        juce::MemoryBlock originalState;
        juce::String originalPresetRecordId;
        juce::String originalPresetName;
    } soundComparison;
    // Per-part MIDI-output failures ("port is gone"), reported in state until the next
    // successful open — the §18.7.7 missing-device diagnostic.
    std::map<juce::String, juce::String> hardwareMidiErrors, resolvedHardwareOutputs;
    std::map<juce::String, std::set<std::tuple<juce::String,int,int>>> deliveredTunings;
    std::map<juce::String, juce::String> microtuningErrors;

    // Stage 6: the compiled song's generation, and the scene launches waiting for the engine
    // to tell us they landed (so the non-audio half arrives at the same musical instant).
    int songGeneration = 0;
    int nextSceneToken = 1;
    std::map<int, juce::String> pendingScenes;
    juce::String currentSurfacePageId;
    juce::String requestedSurfacePageId;
    bool requestedSurfacePageForSong = false;
    bool knobsFollow = true, followingSelection = false;
    juce::String requestedSurfaceStagePage, surfaceChainPart, surfaceChainSlot;
    std::vector<std::vector<std::uint8_t>> virtualSurfaceInput;
    // Each part's loaded preset as last seen, so a change can show that preset's page.
    struct H2pGroups { juce::String fingerprint, bank; std::vector<juce::StringArray> categories; };
    std::map<juce::String, H2pGroups> surfaceH2pGroups;
    std::map<juce::String, juce::String> seenPartPresets;
    void followPresetPages();
    bool surfaceWanted = true;
    struct WarmSetlistProcessor
    {
        juce::String ceId;
        bool effect = false;
        std::unique_ptr<juce::AudioProcessor> processor;
    };
    struct SetlistPreloadRig
    {
        juce::String recordId, name, error, manifestJson;
        uint64_t generation = 0;
        int total = 0;
        int ready = 0;
        int failed = 0;
        std::map<juce::String, WarmSetlistProcessor> processors;
    };
    struct SetlistPreloadJob
    {
        juce::String recordId, targetId, ceId, descriptionXml, modulePath, name;
        uint64_t generation = 0;
        juce::String stateBlobBase64;
        bool effect = false;
    };
    std::map<juce::String, SetlistPreloadRig> setlistPreloads;
    std::deque<SetlistPreloadJob> setlistPreloadQueue;
    uint64_t preloadGeneration = 0;
    bool setlistPreloadBusy = false;
    bool setlistPreloadPumpActive = false;
    juce::String consumingSetlistPreloadRecordId;
    struct PendingSetlistRecall
    {
        bool active = false;
        int index = -1;
        juce::String itemId, sceneId, pageId, preparingRecord;
        double tempo = 0.0;
        double startedMs = 0.0;
        double loadStartedMs = 0.0;     // before the rack was applied: what a load time counts from
        bool preloaded = false;         // the song's rig was warm when it was recalled
    } pendingSetlistRecall;
    // The stage's clocks, in wall-clock milliseconds: when the set began (the first song of a
    // run) and when the current song did. Kept for the session only; a restart is a new set.
    juce::int64 setlistStartedAtMs = 0;
    juce::int64 setlistSongStartedAtMs = 0;
    // The scene whose state was applied last: what the stage calls "the scene you are in".
    juce::String currentSceneId;
    struct FailoverRuntime
    {
        juce::String targetId, ceId, name, error;
        bool effect = false;
        juce::String state { "waiting" }; // waiting | loading | recovered | failed | bypassed
        int attempts = 0;
        double nextAttemptMs = 0.0;
        double recoveredAtMs = 0.0;
        // The most recent values observed by the controlling thread. The opaque state is still
        // authoritative, but many plug-ins do not serialize every automatable value promptly;
        // replaying this stable-ID overlay avoids jumping back to an older captured sound.
        std::map<juce::String, float> parameterValues;
    };
    std::map<juce::String, FailoverRuntime> failovers;
    struct SceneMorphTarget
    {
        juce::String targetId, parameterId;
        float startValue = 0.0f;
        float endValue = 0.0f;
    };
    struct SceneMorphRuntime
    {
        bool active = false;
        bool followsTransport = false;
        juce::String sceneId, name;
        double durationBeats = 0.0;
        double startPpq = 0.0;
        double lastPpq = -1.0;
        double elapsedBeats = 0.0;
        double startMs = 0.0;
        double durationMs = 0.0;
        float progress = 0.0f;
        int lastReportedBucket = -1;
        juce::Array<SceneMorphTarget> targets;
    } sceneMorph;
    struct PendingArrangementLaunch
    {
        int index = -1;
        double startPpq = 0.0;
    };
    std::map<int, PendingArrangementLaunch> pendingArrangementLaunches;
    bool arrangementPlaying = false;
    int arrangementCurrentIndex = -1;
    int arrangementQueuedIndex = -1;
    juce::String rehearsalLoopId;
    double arrangementItemStartPpq = 0.0;
    double arrangementStopAtPpq = -1.0;
    juce::String captureClipId, captureLaneId;
    std::map<juce::String, bool> fillPedalStates;
    juce::String lastRetrospectivePatternId, lastRetrospectiveClipId;
    int lastRetrospectiveNoteCount = 0;
    int lastRetrospectiveStepCount = 0;
    double lastRetrospectiveSeconds = 0.0;
    bool lastRetrospectiveTrimmed = false;
    bool midiLoopRecording = false;
    bool midiLoopOverdub = false;
    juce::String midiLoopTargetClipId;
    juce::int64 midiLoopStartSample = 0;
    double midiLoopStartPhasePpq = 0.0;
    struct GesturePoint
    {
        juce::int64 samplePosition = 0;
        juce::String targetId, parameterId, targetCeId, name;
        float value = 0.0f;
    };
    bool gestureRecording = false;
    bool gestureReplace = false;
    bool gestureTruncated = false;
    juce::String gestureTargetClipId;
    juce::String lastGestureClipId;
    juce::int64 gestureStartSample = 0;
    double gestureStartPhasePpq = 0.0;
    std::vector<GesturePoint> gesturePoints;
    static constexpr std::size_t maxGesturePoints = 8192;
    bool performanceRecording = false;
    PerformanceTake performanceRecordingTake;
    juce::int64 performanceRecordingStartSample = 0;
    std::uint64_t performanceRecordingGeneration = 0;
    juce::int64 performanceRecordingMidiCursor = 0;
    std::vector<perf::MidiCaptureJournal::Event> performanceRecordingMidi;
    static constexpr std::size_t maxPerformanceMidiEvents = 500000;
    static constexpr int maxPerformanceActions = 100000;
    struct PerformanceReplayRuntime
    {
        enum class State { idle, restoring, playing };
        State state = State::idle;
        PerformanceTake take;
        std::vector<perf::MidiCaptureJournal::Event> midi;
        std::size_t nextMidi = 0;
        int nextAction = 0;
        juce::int64 startSample = 0;
        double restoreStartedMs = 0.0;
        float progress = 0.0f;
        bool degraded = false;
    } performanceReplay;
    bool performanceReplayDispatching = false;
    bool handlingCommand = false;
    // What the surface's encoders and step pads address; empty = the first lane of the first
    // pattern, so an unconfigured surface still does something sensible.
    juce::String surfacePatternId, surfaceLaneId;
    bool lastReportedPlaying = false;
    bool offlineRender = false;
    int lastSelectedScene = -1;
    juce::String instanceId { juce::Uuid().toDashedString() };
    bool holdsHardwareSurface = false;
    juce::int64 lastHardwareHeartbeat = 0;
    juce::int64 lastHardwareHeartbeatConfirmed = 0;
    std::unique_ptr<ActiveHostingMarker> activeMarker;
    ActiveHostingMarker::Incident pendingActiveIncident;   // reported once, at the first state
    std::unique_ptr<SafeMode> safeMode;
    std::unique_ptr<SessionRecovery> recovery;
    std::unique_ptr<licensing::LicenceStore> licence;
    /** Constructs the store on first need, because the public key lives in the Host Project
        and that manifest is itself loaded lazily. */
    void ensureLicence();
    /** How many parts currently hold a plug-in — what §26.2's free-tier limit counts. */
    int loadedPartCount() const;
    /** Anything whose saved state did not match the digest stored beside it, in words. */
    juce::StringArray stateDigestMismatches;
    /** Modules this run actually refused, with the reason, so the restore report can say what
        happened rather than reporting them as merely missing. Keyed by module path. */
    std::map<juce::String, juce::String> safeModeRefusals;
    // A claim is refreshed this often and considered abandoned after this long, so an
    // instance that crashed frees the surface without anyone having to clean up after it.
    static constexpr juce::int64 hardwareHeartbeatMs = 2000;
    static constexpr juce::int64 hardwareSendFenceMs = 6000;
    static constexpr juce::int64 hardwareClaimTimeoutMs = 8000;

    juce::File hardwareClaimDirectory() const
    {
        return options.hardwareClaimDirectory != juce::File() ? options.hardwareClaimDirectory
                                                              : options.dataDirectory;
    }
    juce::File hardwareOwnerFile() const { return hardwareClaimDirectory().getChildFile ("hardware-owner.json"); }

    // -- bringing over a rig an earlier build kept elsewhere (Options::legacyDataDirectory) --
    juce::File legacyDecisionFile() const { return options.dataDirectory.getChildFile ("legacy-data.json"); }
    /** Whether the earlier folder holds anything worth bringing over. Read once, at start. */
    bool legacyDataWorthOffering() const;
    /** At start: copies the earlier folder's data in if the user asked for it last time. */
    void adoptLegacyDataIfAsked();
    void writeLegacyDecision (const juce::String& decision, const juce::StringArray& failed);
    /** "none", "offered", "pending" (asked for, applied at the next start), "adopted" or
        "declined". */
    juce::String legacyDataState() const;
    // -- shows (HostShow.h) ---------------------------------------------------------------
    // One show is current: its rig is the session, which saves after every change as it always
    // has. Whether a change also goes into the show's file is the user's choice
    // (showChangesSaved); kept apart, the show is what Back to the show returns to.
    struct ShowEntry
    {
        juce::String name;          // the file's name without its extension
        juce::String fileName;
        bool builtIn = false;
        juce::int64 savedAtMs = 0;
    };
    void handleShowCommand (const juce::String& cmd, const juce::var& payload);
    juce::File userShowsDirectory() const { return options.dataDirectory.getChildFile ("shows"); }
    juce::File showStateFile() const      { return options.dataDirectory.getChildFile ("show-state.json"); }
    juce::File showFile (const juce::String& fileName, bool builtIn) const;
    juce::var buildShow (const juce::String& name, bool includeStageNotes,
                         juce::String* captureError = nullptr, const Performance* captured = nullptr);
    juce::Result writeShow (const juce::File& file, const juce::String& name, bool includeStageNotes);
    bool saveCurrentShowAs (const juce::String& name, const juce::String& fileName, const Performance* captured = nullptr);
    bool openShow (const juce::File& file, const juce::String& fileName, bool builtIn);
    bool openFirstBuiltInShow();
    void importShow (const juce::File& source);
    void importShowDocument (const juce::String& document, const juce::String& sourceName);
    void refreshShowList();
    void loadShowState();
    void saveShowState() const;
    void noteShowChanged();
    void tickShowSave();
    juce::var showsPayload() const;
    juce::var surfacePagesVar() const;
    void applySurfacePagesVar (const juce::var& stored);
    juce::File gigDirectory() const;
    void refreshGigList();
    void handleGigCommand (const juce::String& cmd, const juce::var& payload);
    juce::Array<juce::var> gigList;
    juce::String gigOwner, comparedGig;
    juce::StringArray gigChanges;
    juce::Array<ShowEntry> showList;
    juce::String currentShowName, currentShowFileName;
    bool currentShowBuiltIn = false;
    bool showChanged = false;           // the rig moved on since the show was opened or saved
    bool showChangesSaved = false;      // the setting: changes go into the show's file as they happen
    bool showTracking = false;          // from the end of the session restore: its own saves are not changes
    bool openingShow = false;           // nor are the saves an opening show makes
    std::optional<InstrumentRackHost::ShowCapture> showCapture;
    std::future<void> showReader;
    uint64_t showRevision = 0, captureRevision = 0;
    unsigned showRetries = 0;
    juce::String showBaseline, showSaveError;
    juce::int64 showSaveDueMs = 0;
    juce::StringArray showMissing;      // plug-ins the show opened last needs and this computer lacks

    // -- making players (PlayerCreator.h) -------------------------------------------------
    // The copying runs on a thread of its own (a hundred megabytes to a USB stick is not a
    // pause anybody should sit through with the window frozen); the result is collected on
    // the pump, like the library's.
    struct PlayerResult
    {
        bool done = false, ok = false;
        juce::String name, folder, message;
        juce::StringArray notes;
    };
    void createPlayer (const juce::var& payload);
    void startPlayerCreation (player::Request request);
    void tickPlayerCreation();
    juce::var playersPayload() const;
    std::thread playerThread;
    std::mutex playerResultLock;
    PlayerResult playerResult;          // written by the copying thread, under the lock
    PlayerResult lastPlayer;            // the last one finished, for the page
    bool playerBusy = false;
    bool playerHasStandalone = false, playerHasVst3 = false;   // the template, looked at once

    // -- building products (ProductBuilder.h) ---------------------------------------------
    // The creator's Build product: the programs copied into a product folder, then Inno Setup
    // over it when it is there, both on a thread of their own. What the build prints is queued
    // under the lock and sent to the page from the pump, as instrumentHostBuildProgress lines.
    struct ProductResult
    {
        bool done = false, ok = false;
        juce::String name, folder, installer, message;
    };
    void buildHostProduct (const juce::var& payload);
    void startProductBuild (product::Request request);
    void tickProductBuild();
    void emitBuildLine (const juce::String& line, bool done, bool ok);
    juce::File innoCompiler() const;
    juce::var creatorPayload();
    std::thread productThread;
    std::mutex productLock;
    juce::StringArray productLines;     // printed by the build thread, not yet sent; under the lock
    ProductResult productResult;        // written by the build thread, under the lock
    ProductResult lastProduct;          // the last one finished, for the page
    std::atomic<bool> productStop { false };   // the service is going: stop Inno Setup
    bool productBusy = false;
    bool creatorHasInstaller = false;   // Inno Setup and the script, looked at when the page asks
    bool creatorHasHelpers = false;     // the scanner and the worker, which every product needs

    /** The Creator licence (docs/design/hostage-creator-editor-player.md, step 5): a licence
        for the creator's own product id, verified against options.creatorPublicKey and kept in
        the data folder's creator/. Only asked for when a key is compiled in. */
    std::unique_ptr<licensing::LicenceStore> creatorLicence;
    licensing::LicenceStore& ensureCreatorLicence();
    bool creatorLicenceRequired() const { return options.creatorPublicKey.isNotEmpty(); }

    juce::String legacyDecision;        // as legacy-data.json says
    juce::StringArray legacyFailed;     // what the copy could not bring over
    bool legacyOffered = false;
    /** The package identity a saved state carries, so a project reopened elsewhere can say
        which product and revision wrote it (§18.9.4). */
    juce::var packageIdentity() const;

    void emitScriptEvent (const juce::String& event, const juce::var& payload) const;
    /** The lane the surface currently addresses, or nullptr. */
    perf::Lane* surfaceLane();

    // The Stage 2 registry, per part with a live instrument: descriptors plus the RT-safe
    // change listener. Attached on every successful commit, dropped from the same rack hook
    // that hides the editor — the sync must stop listening before its processor dies.
    struct PartParameters
    {
        ParameterInventory inventory;
        std::optional<juce::Array<ControlPage>> chainPages;
        std::map<juce::String, std::pair<float,juce::String>> chainText;
        double presetNameCheckDue = 0;
        std::unique_ptr<PartParameterSync> sync;
        std::map<juce::String, float> lastKnownValues;
    };
    std::map<juce::String, PartParameters> partParameters;
    struct SwapTarget
    {
        juce::String key, location, oldId;
        ControlBinding* binding = nullptr;
        ModulationRoute* route = nullptr;
    };
    struct SwapReview
    {
        juce::String partId, oldClass, newClass, token;
        juce::var view;
        double loadHistoryTime = -1;
    };
    std::map<juce::String,SwapReview> swapReviews;
    std::vector<SwapTarget> swapTargets(const juce::String& partId, const juce::String& oldClass);
    void offerSwap(const juce::String& partId,const juce::String& oldClass,const juce::String& oldName,
                   const ParameterInventory& oldInventory,double historyTime);
    void finishSwap(const juce::var& payload);

    // Declared after the rack so destruction stops them first; stopAudio() in the destructor
    // detaches the callbacks before the graph they drive goes down.
    juce::AudioDeviceManager deviceManager;
    juce::AudioProcessorPlayer player;
    StandaloneOutputGate deviceGate {player};
    SilentRackClock silentClock;
    std::mutex midiIngress;
    MidiInputHolds inputHolds;
    void routePlayingMidi (juce::MidiInput*, const juce::MidiMessage&);
    void sendInputRelease (const juce::MidiMessage&);
    bool collectorReady=false;
    bool waitingForInterface=false;
    juce::String expectedAudioType;
    juce::AudioDeviceManager::AudioDeviceSetup expectedAudioSetup;
    double lastAudioRetry=0;
    void pollAudioConnection();
    void rememberCurrentAudio();
    void resumeExpectedAudio();
    void admitExpectedAudio();
    bool matchesExpectedAudio() const;
    AudioLoopbackProbe loopbackProbe;
    std::optional<juce::AudioDeviceManager::AudioDeviceSetup> beforeProbe;
    juce::String probeTimingKey;
    double probeRate = 0.0;
    double probeDeadline = 0.0;
    double roundTripMs = -1.0;
    juce::String probeStatus;
    juce::String audioTimingKey() const;
    std::map<juce::String, double> measuredRoundTrips;
    void startLoopbackProbe();
    void finishLoopbackProbe (bool cancelled);

    /** Forwards incoming MIDI to noteMidiActivity beside the player's own callback — an
        observer, not a second consumer: nothing here reaches the graph. */
    struct MidiActivityObserver : juce::MidiInputCallback
    {
        explicit MidiActivityObserver (InstrumentHostService& ownerToUse) : owner (ownerToUse) {}
        void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override
        {
            const auto name = source != nullptr ? source->getName() : juce::String();
            const auto id = source != nullptr ? source->getIdentifier() : juce::String();
            if (source != nullptr) owner.observeMidiEndpoint (id, name, message);
            owner.noteMidiActivity (name, message, juce::Time::getMillisecondCounterHiRes(), id);
        }
        InstrumentHostService& owner;
    };
    MidiActivityObserver midiObserver { *this };

    /** Stands between the MIDI inputs and the player, so a Mackie section being read as
        controls never also reaches the instruments as pitch bend and notes. Everything else
        passes straight through. */
    struct MidiPlayerGate : juce::MidiInputCallback
    {
        explicit MidiPlayerGate (InstrumentHostService& ownerToUse) : owner (ownerToUse) {}
        void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override
        {
            if (source != nullptr && owner.mackieSection.load() && mackie::isMackiePort (source->getName()))
                return;
            owner.routePlayingMidi (source, message);
        }
        InstrumentHostService& owner;
    };
    MidiPlayerGate playerGate { *this };
    // Written on the MIDI thread, drained on the controlling thread; the mutex spans a few
    // string copies, far from any audio path.
    std::mutex midiActivityLock;
    practice::Session practiceSession;
    juce::File practiceSettingsFile;
    std::atomic<bool> practiceListening { false };
    struct PracticeAttack { int pitch; double time; };
    std::array<PracticeAttack, 512> practiceAttacks {};
    size_t practiceAttackCount = 0;
    void tickPractice (double now);
    void emitPractice (bool score, bool settings);
    void savePractice();
    std::bitset<128> keyboardAttacksSinceDrain;

    // -- MIDI health (see evaluateMidiHealth) --------------------------------------------
    // Per input, what it has sent that could still be wrong: the notes it has not released,
    // the controllers it is moving, the program changes it sent. Written on the MIDI thread
    // under midiActivityLock — a map lookup and an integer or two per message — and read on
    // the controlling thread, where the judging happens.
    struct MidiInputHealth
    {
        double firstMs = 0.0, lastMs = 0.0;
        juce::int64 messages = 0;
        bool listed = false;                     // the system has named it at least once
        std::map<int, double> heldNotes;         // (channel << 8 | note) → note-on time
        std::map<int, int> heldVelocities;       // the same key → its note-on velocity, for the
                                                 // CTRL49's LAYERS page (surfaceHeldNotes)
        struct Controller
        {
            int lastValue = -1;
            double windowStartMs = 0.0, lastMs = 0.0;
            int changes = 0, low = 128, high = -1;
            bool jittering = false;
        };
        std::map<int, Controller> controllers;   // (channel << 8 | cc)
        struct ProgramChange
        {
            int channel = 0, program = 0, count = 0;
            double lastMs = 0.0;
        };
        std::map<int, ProgramChange> programChanges;   // (channel << 8 | program)
    };
    std::map<juce::String, MidiInputHealth> midiInputHealth;
    juce::StringArray dismissedMidiIssues;
    juce::StringArray lastPresentInputs;
    juce::String midiHealthSignature;
    juce::var midiHealthCache;
    double lastMidiHealthEvalMs = 0.0, lastMidiInputPollMs = 0.0, lastMidiHealthEmitMs = 0.0;
    void tickMidiHealth();
    /** The rack parts a keyboard message on this channel (and note, or -1 for any) reaches:
        enabled, fed by the keyboard rather than another part, zone admitting it. */
    juce::Array<juce::var> midiHealthPartsFor (int channel, int note) const;
    /** Forgets the held notes that reach `partId` (all of them when empty): a panic silenced
        them, and a row that outlives the silence is a false alarm. */
    void forgetHeldNotesFor (const juce::String& partId);
    // -- parameter learn -------------------------------------------------------------------
    // The answer to a plug-in with five hundred parameters, which is a list nobody can search
    // and a name nobody knows. Arm a slot, then move the control in the plug-in's OWN window:
    // the parameter that moved is the one you meant, and it never had to be named.
    //
    // The events were already flowing — PartParameterSync has always reported every change,
    // because that is what drives the live readouts. All that was missing was remembering
    // which ones moved and why.
    juce::String parameterLearnPageId, parameterLearnSlotId;
    /** Parameters CONspire itself wrote since the last drain. Excluded from "touched", because
        a list of what you just dragged in CONspire answers a question nobody asked — the point
        is what moved in the VENDOR's window. */
    std::map<ParameterAddress,float> parametersWrittenByUs;
    /** Live source positions are performance state, not document state. */
    std::map<juce::String, float> modulationSourceValues;
    bool applyingModulation = false;
    std::map<juce::String, MidiLfoRuntime> midiLfoRuntimes;
    std::map<juce::String, int> midiLfoLastSentValue;
    std::map<juce::String, double> midiLfoLastSentSeconds;
    double lastMidiLfoActivitySeconds = 0.0;
    std::map<juce::String, EnvelopeRuntime> envelopeRuntimes;
    double lastEnvelopeActivitySeconds = 0.0;
    std::map<juce::String, MsegRuntime> msegRuntimes;
    double lastMsegActivitySeconds = 0.0;
    std::map<juce::String, RandomModulatorRuntime> randomModulatorRuntimes;
    double lastRandomModulatorActivitySeconds = 0.0;
    /** Most recently touched first, per target. Capped: this is a shortcut to the handful you
        were just working on, and a hundred of them is the list it exists to replace. */
    std::map<juce::String, juce::StringArray> touchedParametersByTarget;
    static constexpr int maxTouchedParameters = 12;

    void emitParameterLearn (bool armed, const juce::String& pageId, const juce::String& slotId,
                             const juce::String& parameterId);

    juce::String midiActivityDevice, midiActivityText;
    juce::String lastNoteDevice;
    int lastNoteKey = -1, lastNoteVelocity = 0, lastNoteChannel = 0;
    bool noteAttackPending = false;
    // The controller behind the readout, when the message was one. The surface drawing lights
    // the knob you are turning, and it can only find it by matching the controller against
    // what the control slots are bound to — which the frontend already has. So the event
    // carries the numbers rather than a second lookup living here.
    int midiActivityCc = -1, midiActivityChannel = 0, midiActivityValue = 0;
    int midiActivityNote = -1;   // the drawing lights a pad the same way it lights a knob
    // Everything touch-shaped since the last drain, for the Velocity designer's live dots: a
    // chord is several notes in one UI tick, and "the latest message" would show one of them.
    // kind: 0 = note-on (a = note, b = velocity), 1 = controller (a = number, b = value),
    // 2 = channel pressure (b), 3 = poly aftertouch (a = note, b).
    struct TouchEvent { int kind = 0; int a = 0; int b = 0; };
    std::array<TouchEvent, 32> recentTouch {};
    int recentTouchCount = 0;
    juce::int64 midiActivitySeq = 0, midiActivityEmittedSeq = 0;

    // Consecutive sweeps on one input retain their range and encoder deltas. Reversals
    // and switch edges stay in arrival order. The MIDI observer holds midiActivityLock.
    // A note rides the same queue with cc = -1: a pad that sends notes is a controller too,
    // and a key is a pad if you say so. Notes are never coalesced — each press counts.
    struct PendingCc {
        int channel = 0; int cc = 0; int value = 0; int note = -1; bool on = false;
        int minimum = 0, maximum = 0;
        std::array<int, MidiPickup::relativeFormatCount> delta {};
        int region() const noexcept
        {
            // All supported relative formats have constant direction within each region.
            return value == 0 || value == 64 ? value : value < 64 ? 1 : 65;
        }
        bool rising = false, countsForLearn = true;
        juce::String source;
    };
    static constexpr size_t maxPendingControls = 2048;
    std::map<juce::String, std::bitset<2048>> controllerSwitches;
    std::vector<PendingCc> pendingCcs;

    // MIDI-learn armed target — controlling thread only, like every other piece of service
    // state. Empty page id = not armed.
    juce::String midiLearnPageId, midiLearnSlotId;
    /** Gates the observer's note queue: true while learn is armed or any slot is bound to a
        note, false the rest of the time so ordinary playing costs the MIDI thread nothing. */
    std::atomic<bool> slotNotesWanted { false };
    void refreshSlotNoteListening();
    /** After a pad or the fader bank changes layer: re-listen, drop stale pickups, save, and
        tell the page. */
    void surfaceLayerChanged (const juce::String& pageId);

    // -- the CTRL49's stage pages, remembered ----------------------------------------------
    // Off until asked for, and then on until asked otherwise — across sessions, in
    // surface-pages.json. They used to be forgotten at every launch, so a set rehearsed with
    // METERS and CUE on the keyboard opened the next evening without them. The browser is not
    // among them: it is a mode entered for a moment, and a keyboard that woke up as a browser
    // would have stopped doing what it was doing.
    juce::File surfacePagesFile() const { return options.dataDirectory.getChildFile ("surface-pages.json"); }
    void loadSurfacePages();
    bool saveSurfacePages() const;

    // -- the Mackie section ---------------------------------------------------------------
    std::atomic<bool> mackieSection { true };
    juce::File mackieSectionFile() const { return options.dataDirectory.getChildFile ("mackie-section.json"); }
    void loadMackieSection();
    bool saveMackieSection() const;
    // Decoded on the MIDI thread, applied on the controlling thread (drainMackieEvents), under
    // midiActivityLock. A fader sweep between drains is one entry with its latest position
    // and extremes, as a knob's is.
    struct PendingMackie
    {
        mackie::Event event;
        juce::String sourceId;
        float minimum = 0.0f, maximum = 0.0f;
    };
    std::vector<PendingMackie> pendingMackie;
    void drainMackieEvents();
    /** The page the hardware is looking at: the one the surface broker last reported, else the
        first. Empty when there are no pages. */
    juce::String hardwarePageId() const;
    struct SurfaceFaderPickup
    {
        juce::String sourceId, pageId, slotId;
        ControlBinding binding;
        MidiPickup pickup;
    };
    std::array<SurfaceFaderPickup, 9> faderPickups; // eight channel strips and master

    // Last arp playhead step announced per part, so the drain only speaks on change.
    std::map<juce::String, int> lastArpStepByPart;

    // Chord learn (the chorder's capture). Armed state lives on the controlling thread;
    // the observer only queues raw note on/offs — gated by the atomic so the audio path
    // pays nothing while nobody is learning.
    struct ChordLearn
    {
        bool setOnly = false;
        bool armed = false;
        juce::String partId;
        juce::String slotId;           // the Chords module learning; empty = the part's first
        int key = -1;                  // -1 until the target key was tapped
        juce::Array<int> groupNotes;   // the notes of the group currently held
        int downCount = 0;
    };
    ChordLearn chordLearn;
    std::atomic<bool> chordLearnListening { false };
    struct PendingNoteEvent { int note = 0; bool on = false; };
    std::vector<PendingNoteEvent> pendingChordNotes;
    void drainChordLearn();
    /** The part whose Chords pads the surface plays: focused first. Empty when none. */
    juce::String surfaceChordsPart() const;
    /** True when the pad's active layer has no binding and no learned MIDI of its own. */
    bool padIsFree (const juce::String& pageId, int padIndex) const;
    std::map<juce::String, juce::String> lastChordsLiveByPart;
    // What each surface pad struck, so its release reaches the same chord pad even if the
    // bank or the focused part changed while it was held.
    std::array<std::pair<juce::String, int>, 8> surfaceChordPadsHeld {};
    /** Edits one chord module's settings: the slot named, else the part's first Chords slot,
        else the part-level block. `edit` returns false to change nothing. */
    bool editChordModule (const juce::String& partId, const juce::String& slotId,
                          const std::function<bool (perf::MidiFxSettings&)>& edit);
    void emitChordLearn (bool armed, const juce::String& stage, int key, int chordSize);

    // -- hardware total recall -------------------------------------------------------------
    // A hardware part remembered everything about the synth except the sound. This is the
    // sound: whatever the synth answers a dump request with, kept verbatim and handed back
    // when the session opens again.
    //
    // Capture is armed, not automatic, and for a reason worth stating. A patch dump is
    // indistinguishable from any other system-exclusive traffic — an editor's handshake, a
    // librarian's backup, the synth's own chatter — so CONspire never guesses. You arm the
    // part, press Send on the synth, and what arrives in that window is the patch.
    struct HardwarePatchCapture
    {
        bool armed = false;
        juce::String partId;
        std::vector<juce::MidiMessage> messages;   // controlling thread's copy
        int bytes = 0;
        bool requested = false;   // the synth was asked for its patch (its handshake's dump request)
        bool complete = false;    // and its reply says the dump is complete
    };
    HardwarePatchCapture patchCapture;
    /** Gates the observer: while this is false the MIDI thread does not even look at a
        system-exclusive message, which is the state it is in for all but a few seconds. */
    std::atomic<bool> patchCaptureListening { false };
    /** Written on the MIDI thread under midiActivityLock, drained on the controlling one.
        Capped: a runaway sender must cost a bounded amount of memory, not all of it. */
    std::vector<juce::MidiMessage> pendingPatchSysex;
    static constexpr int maxCapturedPatchMessages = 512;
    static constexpr int maxCapturedPatchBytes = 4 * 1024 * 1024;

    void drainHardwarePatchCapture();
    void emitHardwarePatchCapture (bool armed, const juce::String& partId, int messages, int bytes);

    /** A send in flight. Sysex goes out paced rather than in one burst: an older synth's
        input buffer is small, and a bank dump pushed at once is a synth that hangs or drops
        the tail. One message per drain (~30Hz) is slower than any device needs and faster
        than anybody waits for. */
    struct HardwarePatchSend
    {
        juce::String partId;
        std::vector<juce::MidiMessage> messages;
        size_t next = 0;
        int lastReportedPercent = -1;

        // The synth's handshake (SysexHandshake.h), resolved when the send was queued. With
        // one, a message that has gone out is not done until the synth acknowledges it, the
        // timeout passes, or it is refused; the next waits until then.
        handshake::Rules rules;
        bool awaiting = false;          // the message at `next` is out and unanswered
        double deadlineMs = 0.0;
        int attempts = 0;               // sends of the message at `next`, refusals retried
        int acknowledged = 0;           // messages the synth acknowledged
        int unanswered = 0;             // messages the timeout passed on
        int refusals = 0;               // refusals heard, retried ones included
        int silentInARow = 0;
        bool heardAnything = false;
        /** Set when the first two messages went unanswered: whatever is on the port does not
            speak this handshake, and the rest of the send goes out paced as it always did
            rather than waiting out every timeout. */
        bool stoppedWaiting = false;
        juce::String error;             // why the send stopped early; empty when it did not
        bool delivered = false;         // the last message reached an open sink
        bool converted = false;         // a dump made into the messages that load it (loadFormat)
    };
    std::deque<HardwarePatchSend> patchSends;
    /** Up when a send is waiting for an answer, so the MIDI thread hands system-exclusive to
        `pendingHandshakeReplies` only then. Written on the controlling thread. */
    std::atomic<bool> patchSendAwaitingReply { false };
    /** Written on the MIDI thread under midiActivityLock, drained by drainHardwarePatchSends.
        Capped like the capture: a chatty synth costs a bounded amount of memory. */
    std::vector<juce::MidiMessage> pendingHandshakeReplies;
    static constexpr int maxPendingHandshakeReplies = 64;
    double hardwareClockMs() const;
    void emitHardwarePatchSend (HardwarePatchSend& send, bool done, bool force);
    void queueHardwarePatchSend (const juce::String& partId);
    void drainHardwarePatchSends();

    /** Splits a stored blob back into the messages it was made of. System-exclusive is
        self-delimiting (F0 … F7), so the concatenation is lossless and this is its inverse;
        anything outside a pair of delimiters is ignored rather than guessed at. */
    static std::vector<juce::MidiMessage> splitSysexBlob (const juce::MemoryBlock& blob);
    void drainControllerEvents();
    struct PickupRuntime
    {
        ControlBinding binding;
        int cc = -1, channel = 0;
        MidiPickup pickup;
        int reportedDirection = 0;
        bool matches (const ControlSlot& slot) const
        {
            const auto& b = slot.binding;
            return slot.midiPickup && ! slot.midiRelative && ! b.toggle && slot.midiNote < 0
                && slot.midiCc >= 0 && b.rangeMin != b.rangeMax
                && cc == slot.midiCc && channel == slot.midiChannel
                && binding.sameFaderMapping (b);
        }
    };
    std::map<std::pair<juce::String, juce::String>, PickupRuntime> midiPickups;
    float controlBindingPosition (const ControlBinding& binding);
    void refreshMidiPickups();
    void emitMidiLearn (bool armed, const juce::String& pageId, const juce::String& slotId,
                        int cc, int channel, int note = -1);
   #if JUCE_LINUX
    static bool isCtrl49PlayingInput (const juce::String& name);
    juce::StringArray openedCtrl49Inputs, disabledCtrl49Inputs;
   #endif
    bool audioRunning = false;

    // Cleared in the destructor so an asynchronous instantiate callback that outlives this
    // service returns without touching a corpse — ValueTreeBridge.h documents the pattern.
    std::shared_ptr<std::atomic<bool>> alive { std::make_shared<std::atomic<bool>> (true) };
    std::atomic<juce::uint64> performanceSaveGeneration { 0 };
    std::atomic<bool> performanceSavePending { false };
    bool performanceWriteErrorReported = false;
    juce::String openingRackComparison;
    juce::var openingRackDocument;
    bool sessionWrittenThisRun = false;
    bool recoveryUsesCachedPlugInState = false;
    bool performanceBaselineKnown = false;
    bool performanceBaselineExisted = false;
    bool performanceSavesBlocked = false;
    juce::String performanceBaselineText;
    juce::File performanceConflictCopy;

    using FolderSnapshot = std::map<juce::String, juce::String>;
    std::future<FolderSnapshot> folderObservation;
    std::optional<FolderSnapshot> previousFolders;
    juce::StringArray noticedModules;
    std::thread scanThread;
    std::thread libraryScanThread;
    bool checkedTyrellPresetLibrary = false;
    bool libraryScanBusy = false;
    bool libraryScanFinished = false;
    juce::Array<juce::var> libraryScanReport;
    // What the last update found on disk for plug-ins with no readable presets, by ceId: a
    // folder named after the plug-in, in a format it alone reads. Offered for a test load.
    std::map<juce::String, juce::var> presetCandidates;
    juce::File libraryScanReportFile() const { return options.dataDirectory.getChildFile ("library-scan-report.json"); }
    void refreshScanReportCounts();
    juce::uint64 libraryLoadSerial = 0;
    std::atomic<bool> scanBusy { false };
    std::atomic<bool> stopRequested { false };

    std::thread analysisThread;
    std::atomic<bool> analysisBusy { false };
    std::atomic<bool> analysisStopRequested { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InstrumentHostService)
};

} // namespace conspire::host
