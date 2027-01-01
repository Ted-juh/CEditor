#pragma once

// Ported to the standard library and our own code (CE/hostage/PORTING.md). Every type below that
// is not yet ported where it lives is declared in HostForward.h, which says who ports it; members
// of those types are Boxes (HostTypes.h) until then, and inline bodies that called into them now
// live in the .cpp (PORTING.md lists them).
#include "HostTypes.h"
#include "BuiltInEffects.h"
#include "HostForward.h"
#include "InterfaceChannelMap.h"
#include "InterfaceMidiMap.h"
#include "LineCheck.h"
#include "Ctrl49PresetBrowser.h"
#include "HostEditHistory.h"
#include "MidiPickup.h"
#include "MackieControl.h"
#include "RecentPlay.h"
#include "PlatformMatrix.h"
#include "ActiveHostingMarker.h"
#include "SafeMode.h"
#include "SessionRecovery.h"
#include "SupportBundle.h"
#include "SurfaceProfile.h"
#include "SurfaceBrowse.h"
#include "SoundcheckMeter.h"
#include "ListenDevice.h"
#include "LinkSession.h"
#include "Ctrl49ScreenLayout.h"
#include <cl/LicenceStore.h>
#include <co/OscService.h>
#include <cm/MidiSystem.h>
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

// InstrumentHostService — the Hostage engine behind one bridge event.
//
// The WebView drives the host through a single "instrumentHost" listener whose payload carries
// `cmd` plus arguments, and hears back through emitted events. This class is that whole
// surface, deliberately OUTSIDE the editor's bridge handlers: the handlers file compiles only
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
//   browseLibraryPath | saveUserPreset {partId,name?,category?} | saveRack {name?} | newRack |
//   openRack {recordId} | newShow (the last three: saveFirst?, saveName?)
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
//   setPluginMidiOutput {partId, midiOutputId, midiOutputName}
//     (a software part's plug-in MIDI output, off until a port is named: what the plug-in
//      itself sends goes there as it sent it; the notes it fed the plug-in never echo back.)
//     (hardware-instrument parts, §18.7.6: the part reaches an external synth over the named
//      MIDI output — opened through Options::openMidiOutput, port failures reported per part
//      in state — and can return audio through the interface's inputs, where it runs the
//      part's own inserts, fader and sends. Absent config fields keep their value.)
//
//   -- the Stage 6 performance system (§18.8) --
//   transportPlay | transportStop | transportContinue | setTempo {tempo}
//   setTimeSignature {numerator,denominator} | setTransportPosition {ppq} | moveSong {songId?, bars | by}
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
//   addSongTrack {songId,name?,partId?,kind: notes|chords|drums} | setSongTrack {songId,trackId,name?,partId?,follow?: off|nearest|root,silent?}
//   removeSongTrack {songId,trackId} | moveSongTrack {songId,trackId,index} | addSongSection {songId,name?,bars?,index?,fromItemId?|copied?}
//   setSongBlock {songId,trackId,sceneId,action: new|put|own|length|remove,bars?,clipId?}
//   setSongBlocks {songId, blocks:[{trackId,sceneId,clipId|copied,same?}], remove:[{trackId,sceneId}]}
//     (several at once: a copy of a block, or with same the block itself; copied counts in copySongBlocks)
//   copySongBlocks {songId, blocks:[{trackId,sceneId}]} | copySongSection {songId,itemId}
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
// form: default output device, every MIDI input enabled, the player driving the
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
    using InstantiateCallback = std::function<void (std::unique_ptr<cr::Processor>,
                                                    const std::string& error)>;

    struct EditorPaneHooks
    {
        std::function<void (const std::string& partId, cr::Processor& processor,
                            const std::string& title)> show;
        std::function<void (const std::string& partId)> close;
        std::function<void()> closeAll;
        /** The part's (or effect's) plug-in has gone: what the pane kept for its editor (where
            it was scrolled) goes too. Optional. */
        std::function<void (const std::string& partId)> forget;
    };

    /** Floating editor windows — any number at once, owned by the app like the pane is.
        The service only decides WHICH parts float; the windows themselves live behind
        these hooks so the service stays headless and testable. */
    struct EditorWindowHooks
    {
        std::function<void (const std::string& partId, cr::Processor& processor,
                            const std::string& title)> show;
        std::function<void (const std::string& partId)> close;
        std::function<void()> closeAll;
    };

    struct Options
    {
        std::shared_ptr<ListenDevice> listenDevice;
        fs::path dataDirectory;
        fs::path workerExecutable;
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
        std::function<void (const std::string& eventName, const cv::Value& payload)> emit;
        std::function<void (const std::string& descriptionXml, double sampleRate, int blockSize,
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
        // operation that the old framework marshalled, so doing it here and rendering immediately measures the
        // state that was there before), destroying a plug-in instance, and writing findings
        // into the library. Default (nullptr) = run it inline, which is what a test with an
        // inline executor wants and what an app must NOT leave unset.
        std::function<void (std::function<void()>)> onControlThread;
        // Ported: what the old framework's message-thread post (callAsync) did: runs work later
        // on the controlling thread. Every program sets it from its own loop (CONspire's Session
        // has one); a test queues the work and runs it when it pumps. Absent: run inline.
        Post post;
        // Ported: the old one-shot timer (callAfterDelay): runs work on the controlling thread
        // after `ms`. Absent: post it now, without the delay.
        std::function<void (int ms, std::function<void()>)> postAfter;
        // -- Build product: the creator's (ProductBuilder.h) --------------------------------
        /** This program builds products: CONspire's Hostage tab, the creator. A HoSTage program
            is not one (it makes players), and buildHostProduct says where products are built.
            What a product is copied from is playerTemplate, the same programs a player is. */
        bool creator = false;
        /** tools/installer/HostProductTemplate.iss, the installer's script. Not there: products
            are built as their folders, and the build says the installer is what it skipped. */
        fs::path installerScript;
        /** Inno Setup's compiler. Empty: looked for where Inno Setup installs it
            (product::findInnoCompiler). A file that is not there: none, which is what a test
            that wants the folder alone passes. */
        fs::path innoCompiler;
        /** The public half of the key Creator licences are signed with (HoSTageLicenceTool
            keypair), compiled into the creator. Empty: this build asks for no Creator licence
            and Build product is open, which is every build until the owner sets one. */
        std::string creatorPublicKey;
        // Opens the native directory picker and calls back with the chosen path — empty for
        // cancel. The app provides an async FileChooser; absent (tests, plain browser) makes
        // browseScanPath refuse aloud rather than silently do nothing.
        std::function<void (std::function<void (const std::string& directory)>)> pickDirectory;
        // Opens the native picker filtered to images and calls back with the chosen file —
        // empty for cancel. Absent (tests, plain browser) makes setPluginArtwork refuse
        // aloud rather than silently do nothing, the same contract as pickDirectory.
        std::function<void (std::function<void (const std::string& imageFile)>)> pickImage;
        /** Whether a command may name a file on this computer itself: setPluginArtwork's "file",
            installLicence's and installCreatorLicence's "path", exportSupportBundle's "path".
            Commands come from the page, and what runs in the page must not get to read or write
            any file it can name, so the programs leave this off: the page sends the text of a
            licence, and the native choosers (pickImage and the rest) give the service their
            paths without passing them through the page. A test or a scripted driver that owns
            the service turns it on. */
        bool commandsMayNamePaths = false;
        // Applies a vendor .vstpreset file to a live instrument. The app passed the old framework's own
        // VST3 preset loader (it re-validates the class id internally); tests stub it.
        // Absent = vendor preset records refuse to load, aloud.
        std::function<bool (cr::Processor&, const fs::path& presetFile)> applyVstPreset;
        // Hardware-part MIDI (Stage 5). Absent = the service talks to the real system
        // devices (cm::MidiSystem::Output); tests inject an id→name map and capture sinks.
        // openMidiOutput returns the sink that will receive the part's MIDI, or nullptr
        // with `errorOut` set.
        // Approved performance events for scripts (§18.8.11): transportStarted/Stopped,
        // clipStarted/clipStopped, sceneApplied, setlistChanged. Called on the controlling
        // thread only — a script never runs anywhere near the scheduler.
        std::function<void (const std::string& event, const cv::Value& payload)> scriptEvent;
        std::function<std::map<std::string, std::string>()> listMidiOutputs;
        std::function<bool(const std::string&)> midiInputEnabled;
        std::function<MidiSink (const std::string& deviceId,
                                               std::string& errorOut)> openMidiOutput;
        struct PanelWindow
        {
            std::function<cb::Result (const RackPart&, const cm::LivePort&, const cm::LivePort&,
                                        std::function<bool (const cm::MidiMessage&)>)> open;
            std::function<void()> close;
            std::function<bool()> visible;
            std::function<void (const cm::MidiMessage&)> receive;
        } panelWindow;
        std::function<void(const cv::Value&, std::function<void(const std::string&,float)>,
                          std::function<cv::Value()>)> previewLayout;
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
        fs::path factoryPerformanceFile;
        bool enableAudio = false;
        // The editor and the standalone persist the rack session to dataDirectory after every
        // mutation; the outer VST3 sets this false because the DAW owns the session through
        // get/setStateInformation — a host file would fight the project file over the truth.
        bool persistSession = true;
        // The licence of the HoSTage that is sold (docs/selling.md): its fixed product id and the
        // public key built into it. Empty (a test, a build nobody set up to sell, or a product
        // made from a Host Project): the Host Project's own appId and licencePublicKey are used.
        std::string licenceProductId;
        std::string licencePublicKey;
        std::function<std::unique_ptr<perf::LinkSession> (double)> joinLink;
        std::function<void (std::function<void (bool)>)> askLinkNetwork;
        std::function<void (const std::string&, std::function<void (bool)>)> askCueNetwork;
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
        fs::path hardwareClaimDirectory;
        /** Where this program's data was kept before it had a folder of its own: the folder every
            built product shared until each knew which product it was (HostageManifest.h). When
            it holds a rig, the page offers once to bring it over (adoptLegacyData, applied at the
            next start, before anything reads the data folder) or to leave it (declineLegacyData).
            Empty: nothing to offer. */
        fs::path legacyDataDirectory;
        /** Shows that ship with the program (HostShow.h). Read-only; listed beside the shows saved
            in the data folder's shows/. The runtime shells find them beside the program. Empty:
            none. */
        fs::path builtInShowsDirectory;
        /** Which built-in show a program opens the first time it starts, before it has a session:
            a file name in builtInShowsDirectory. Empty: the first one there. */
        std::string firstShowFileName;
        /** Native open/save chooser. An empty result means the player cancelled. */
        std::function<void (bool saving, const std::string& title, const std::string& filter,
                            const std::string& suggestedName,
                            std::function<void (const std::string& file)>)> pickDocumentFile;
        /** The programs a player is made of (PlayerCreator.h): this HoSTage's own standalone, its
            helpers and its VST3, found by the shell. Empty: this program cannot make players,
            and createPlayer says so. */
        Box<player::Template> playerTemplate;
        /** Opens the native folder chooser under a title and calls back with the chosen folder,
            empty for cancel. Absent: createPlayer needs its destination in the command. */
        std::function<void (const std::string& title,
                            std::function<void (const std::string& folder)>)> pickFolder;
        double sampleRate = 44100.0;
        int blockSize = 512;
    };

    explicit InstrumentHostService (Options optionsToUse);
    ~InstrumentHostService();

    /** Dispatches one command payload ({ cmd, ... }). Unknown commands emit
        instrumentHostError rather than throwing or silently vanishing. */
    void handleCommand (const cv::Value& payload);

    /** Loads the catalogue and saved session from the data directory, quarantines any module
        a leftover dead-man marker names, rebuilds the rack and asks the instantiator for
        every resolved part's instrument. Falls back to Options::factoryPerformanceFile when
        no user session exists. Runs once — getState calls it lazily so plug-in code only
        ever loads after the UI is up and asking. */
    void restoreSession();
    bool rackChangedForClose();
    cb::Result finishRackClose (bool keepChanges);

    const InstrumentRackHost& getRackHost() const     { return *rack; }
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
    cr::Graph& getGraph();                            // ported: body in the .cpp (rack.getGraph())

    /** The plug-in wrapper's prepareToPlay: adopt the host's rate and block size and
        (re)prepare the graph. Safe to call repeatedly; later instantiations use the new
        values too. `numInputChannels` feeds hardware parts' audio returns — the outer VST3
        passes none, tests pass what their buffers carry. */
    void prepareRuntime (double sampleRate, int blockSize, int numInputChannels = 0);

    /** The plug-in wrapper's releaseResources. */
    void releaseRuntime();

    /** The whole rack session as a var, for getStateInformation. */
    cv::Value captureStateVar();

    /** Replaces the rack from a var captureStateVar produced — setStateInformation. Restores
        the catalogue first if it has not loaded yet, so part ceIds can resolve; a var that
        does not parse keeps the current rack rather than tearing it down. */
    void restoreFromVar (const cv::Value& state);
    /** Goes up with every change to the rack, for a DAW that has to know its project changed. */
    int rackEditCount() const noexcept { return rackEdits.load(); }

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
    bool wantsEditorSnapshot (const std::string& targetId) const;

    /** Offers the editor's own picture for this target. Blank or empty images are dropped,
        an existing picture is never overwritten, and a picture that lands is published and
        pushed so the tile changes without waiting for the next rack mutation. */
    void offerEditorSnapshot (const std::string& targetId, const EditorImage& image);

    // -- surface runtime API (Stage 3) ------------------------------------------------------
    // What a hardware bridge needs from the parameter model and nothing else: a display
    // projection per page, and a relative nudge per slot. The driver never touches plug-in
    // objects (baseline §18.5.1) — it consumes these views and emits normalized movements,
    // and both sides go through the same binding resolution as every other path, so an
    // unresolved slot renders as such and refuses to move anything.

    struct SurfaceSlot
    {
        std::string slotId;
        std::string shortLabel;
        std::string displayName;   // label override, else the parameter's live name, else the id
        std::string valueText;     // the plug-in's own formatted value — never a second numeric guess
        float position = 0.0f;      // 0..1 slot position, the binding's range/inversion inverse-mapped
        bool assigned = false;
        bool resolved = false;
    };

    struct ChainParameterPage
    {
        std::string name, authoredPage;
        int count = 0;
        std::array<SurfaceSlot,8> controls;
    };
    ChainParameterPage chainParameters (const std::string& target, int group, bool pinned, bool follow = false);
    std::vector<std::string> chainBlocks (const std::string& owner) const;
    /** A setting of one of HoSTage's own effects, for its page on the keyboard. Nothing for a
        plug-in's effect, or for one that is not loaded. */
    std::optional<builtin::SettingView> builtInSetting (const std::string& effectId, const std::string& settingId) const;

    /** The display projection for one page — empty for an unknown pageId. */
    std::vector<SurfaceSlot> surfaceSlots (const std::string& pageId) const;

    /** What each widget of a page's screen layout shows now (Ctrl49ScreenLayout.h): the label,
        position and text of the control it is the face of, on the layer that control is playing.
        Empty for a page with no layout, which is drawn the standard way. `activeEncoder` is the
        encoder turned last, 0-based. */
    using LayoutLevels = std::function<std::array<int, 2> (const std::string& meterId)>;
    std::vector<ctrl49::LayoutWidgetView> surfaceLayoutViews (const std::string& pageId, int activeEncoder,
                                                              const LayoutLevels& levelOf = {}) const;
    /** True for a page whose layout has a meter on it. The surface says while it shows one
        (showLayoutMeters), and the peaks are then kept for it as for the METERS page; `levelOf`
        above gives a meter's left and right level, 0..127, by its id ("@master" or a part's). */
    bool pageShowsMeters (const std::string& pageId) const;
    void showLayoutMeters (bool shown)           { layoutMetersShown.store (shown); }

    /** Relative encoder movement: moves the slot's position by delta/127 through the
        binding's range and inversion, wrapped in a begin/end gesture. Relative behavior is
        what makes page and Performance changes jump-free — there is no stale absolute
        position to snap to. Returns false, moving nothing, for an unknown, unassigned or
        unresolved slot. */
    bool nudgeControlSlot (const std::string& pageId, const std::string& slotId, int delta);

    /** A long press on a pad's layer button: the pad steps to its next layer, wrapping at its
        count. Returns the layer now active, or -1 for an unknown page. */
    int cyclePadLayer (const std::string& pageId, int padIndex);

    /** The colour a pad should be lit on the hardware, 0xRRGGBB with its state already in the
        brightness: the active layer's colour at full strength when it is assigned (and ON, for
        a latching pad), a third of it for a latching pad that is off, a tenth for an empty
        layer of a pad that has several (so the layer still reads), and dark for a plain empty
        pad. An assignment that no longer resolves is dim red. */
    int padLight (const std::string& pageId, int padIndex) const;

    /** How bright switch `index` (S1..S8, above pad `index`) is on the keyboard, 0..127: full
        when a short press of it goes to this page, the one showing (or its parameter is on),
        low when it does anything else, dark when the page gives it nothing. The same rule as
        its tile on the screen (screenLayout.js, switchFace). */
    int switchLight (const std::string& pageId, int index);

    /** A pad struck (down) or released on the surface's own port: drives the slot on the pad's
        active layer the way a learned note would — momentary follows the pad, a latching pad
        flips on the strike. Skipped (false) when that slot has a learned binding, because the
        learned path already plays it and a toggle driven twice is a toggle that did nothing. */
    /** A pad with NOTHING on its active layer (no binding, no learned note) plays the Chords
        pads instead, in the CTRL49's own bank (0..3 = A..D): the focused part's Chords module
        when it has the Pads layer on, else the first part that does. */
    bool pressSurfacePad (const std::string& pageId, int padIndex, bool down,
                          int velocity = 100, int bank = 0);
    /** padLight for the pad bank the surface is on: a free pad playing chords is lit in its
        chord's colour, bright while it sounds. */
    int padLight (const std::string& pageId, int padIndex, int bank) const;
    /** " | B Am7" — the bank and the chord the surface's Chords part last played from the
        set, for a control page's title; empty when no part plays chords from pads. */
    std::string surfaceChordTitle (int bank) const;
    /** The same for any pressable control — a pad or a button, on the layer it is playing. */
    bool pressSurfaceControl (const std::string& pageId, const std::string& kind, int index, bool down);

    /** A fader on the surface's own section moved to position 0..1 (minimum/maximum: what it
        swept through since the last call). Drives the fader slot on the active fader layer,
        with soft takeover always on: these faders have no motors, so after a page or layer
        change the fader only takes over once it reaches the value it would otherwise jump. */
    bool moveSurfaceFader (const std::string& pageId, int faderIndex, float position,
                           float minimum, float maximum, const std::string& sourceId = {});

    /** Bank ◀ ▶: the whole fader bank steps to its previous or next layer. Returns the layer now
        active, -1 for an unknown page. */
    int stepFaderLayer (const std::string& pageId, int delta);

    /** Whether HoSTage reads Mackie Control / HUI ports as controls (the default) rather than
        passing them to the instruments as MIDI. Persisted in mackie-section.json. */
    // Message thread. The connected LIVE page consumes this row; other pages use normal mappings.
    std::function<bool(int)> onCtrl49Bank;
    std::function<bool (int, float, float, float)> onCtrl49Fader;
    std::function<bool (int, bool)> onCtrl49BlueButton, onCtrl49YellowButton, onCtrl49GreenButton, onCtrl49RedButton;
    const std::string& feedbackFinderTarget() const { return feedbackTarget; }
    int feedbackCandidateHz() const { return feedbackHz; }
    void holdTalkback (const std::string& returnId, const std::string& owner, bool down);
    bool mackieSectionEnabled() const { return mackieSection.load(); }

    /** The surface broker reports manual page changes so a captured scene can remember the
        layout the player was actually looking at. Recall is a one-shot request: consuming it
        prevents the service from fighting later Page Left/Right presses. */
    void noteSurfacePage (const std::string& pageId) { currentSurfacePageId = pageId; }
    std::string consumeSurfacePageRequest()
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
    std::pair<std::string,std::string> requestedChainModule() const { return {surfaceChainPart,surfaceChainSlot}; }

    void releaseBuildPad (const std::string& key);
    std::string buildPatternId,buildSamplePart;
    bool buildLaneMuted(const std::string& pattern,const std::string& lane)const {return liveKitMutes.count({pattern,lane})!=0;}
    void buildPressure(int pad,int pressure);
    std::map<int,std::pair<std::string,int>> sampleAuditions;
    void releaseSampleAudition(int pad);
    std::vector<std::string> buildToolPage(const std::string& kind,int encoder=-1,int delta=0,int pad=-1);
    std::set<std::pair<std::string,std::string>> liveKitMutes;
    bool buildEnergyLinked=false,buildRecordPads=false;
    bool padPressureSeen=false;int firstKitVelocity=-1;bool variableKitVelocity=false;
    int toolLane=0,toolStep=0,toolBars=4,toolMic=0,beatboxBars=1,toolSample=0;
    std::string consumeSurfaceStagePageRequest()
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
    std::function<std::vector<std::string>()> midiPortNamesForProfiles;
    static std::vector<std::string> currentMidiPortNames();

    // -- the Stage 6 performance system ------------------------------------------------------

    /** Recompiles the patterns and clips and publishes them to the engine. Called after any
        edit that changes what would play — a pattern, a clip, the part roster, or a plug-in
        load that makes an automation target resolvable again. */
    void recompilePerformance();

    perf::PerformanceEngine& getEngine();             // ported: body in the .cpp (rack.getEngine())

    /** Launches a scene by id: its clips through the engine's quantized launch, the rest of
        it (slots, macros, focus, page, tempo) when the launch actually lands. Returns false
        for an unknown scene. */
    bool launchScene (const std::string& sceneId);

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
        std::string song;    // the setlist song that is on, "" before the set starts
        std::string scene;   // the scene last applied
    };

    struct SurfaceClip
    {
        std::string clipId;
        std::string name;
        bool active = false;
        bool pending = false;
        float phase = 0.0f;
    };

    SurfaceTransport surfaceTransport() const;
    /** Clips in document order — which is pad order, so pad N is clip N and stays clip N. */
    std::vector<SurfaceClip> surfaceClips() const;
    std::vector<std::string> surfaceSceneNames() const;

    /** A pad press on the clip bank: launches an idle clip, stops a running one. */
    bool surfaceClipPad (int padIndex);
    /** A pad press on the scene bank. */
    bool surfaceScenePad (int padIndex);
    /** A pad press on the step bank: toggles that step of the surface-focused lane, which is
        step triggering without a second editing model. */
    bool surfaceStepPad (int padIndex);
    /** Which lane the surface's encoders and step pads address. */
    bool setSurfaceLane (const std::string& patternId, const std::string& laneId);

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
    cv::Value runScriptAction (const std::string& action, const cv::Value& payload);

    /** A read-only snapshot for scripts: transport, clips, scenes and the setlist position. */
    cv::Value scriptPerformanceState() const;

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
    std::string exposedMacroName (int index) const;

    int sceneCount() const;
    std::string sceneNameAt (int index) const;
    /** Launches scene `index`; -1 (or an unknown index) is "no scene", not an error. */
    bool selectSceneByIndex (int index);
    int selectedSceneIndex() const;

    float masterLevel() const;
    void setMasterLevel (float level);
    /** The macros and the master level to the page, after the DAW moved one. */
    void emitDawValues();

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
        std::vector<std::string> missingInstruments;   // display names, or ceIds when that is all we have
        std::vector<std::string> missingEffects;
        std::vector<std::string> notes;                // anything else worth saying out loud
        bool degraded() const { return ! missingInstruments.empty() || ! missingEffects.empty(); }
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
    std::vector<SurfacePreset> surfacePartPresets (const std::string& partId);
    void loadSurfacePartPreset (const std::string& partId, const std::string& recordId);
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
    const practice::Session& getPracticeSession() const { return *practiceSession; }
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
        std::string id, name;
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
        std::string song;
        double tempo = 0.0;
        int songSeconds = 0, setSeconds = 0, plannedSeconds = 0;
        std::vector<std::string> notes;          // a line each, blank lines dropped
        std::string section, nextSection;
        int sectionBar = 0, sectionBars = 0;
        std::string nextSong;
        int nextReady = -1;               // the next song's rig preloaded, 0-100; -1 = nothing to preload
        std::vector<std::string> names;          // every song's name, for E1's pick
        std::vector<std::string> sections;       // the song's, for E2's pick
        int playingSection = -1;
        bool staying = false;                    // the section repeats until told to go on
        std::string chord, nextChord;            // "Am7"; empty when the section has none
        struct Track { std::string trackId, name; bool byHand = false, plays = true; };
        std::vector<Track> tracks;
    };
    SurfaceCue surfaceCue();

    /** The CTRL49's CHANGES page: the focused part's live parameters against a save of its
        sound. `back` 0 is the latest save, then older ones, then the sound it branched from (or,
        never saved, the sound as loaded). Reading a save applies it to the plug-in and puts back
        what was there, as diffVersions does, so each save is read once and kept. */
    struct SurfaceChangeRow
    {
        std::string id, name, savedText, nowText;   // id: the parameter's definitionId
        float saved = 0.0f, now = 0.0f;              // normalised
    };
    struct SurfaceChanges
    {
        std::string problem;          // why there is nothing to compare; empty when there is
        std::string partId, sound, against;
        std::int64_t savedAtMs = 0;
        int saves = 0, back = 0, total = 0;
        float listen = 1.0f;           // where between the save (0) and now (1) the part plays
        std::vector<SurfaceChangeRow> changed;
    };
    SurfaceChanges surfaceChanges (int back);
    /** Plays the focused part `amount` of the way from save `back` (0) to how it is now (1), on
        its parameters, as morphVersions blends. 1 puts back exactly what was there, and so does
        any command other than reading or the surface's own input. */
    void surfaceChangesListen (int back, float amount);

    struct SurfaceSoundcheckSong
    {
        std::string name;
        bool checked = false;         // the reference check has run for it
        std::string basis;           // what it was checked against
        std::vector<std::string> problems;   // what the check found, as the check words it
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
    std::vector<SurfaceSoundcheckSong> surfaceSoundcheck();
    /** The notes held on the MIDI inputs now, as they were played: note number and velocity, one
        entry a note whichever input or channel holds it, lowest first. */
    std::vector<std::pair<int, int>> surfaceHeldNotes();

    struct SurfaceDiscoverSound
    {
        std::string recordId, name, instrument, category;
        float brightness = 0, attack = 0;   // where it sits on the map, 0..1 (SonicProfile)
        int percent = 0;                    // how like what you load, as the app words it
        bool kept = false;                  // a favourite
        std::string likeName;              // the sound you load that it is nearest
        int likeLoads = 0;                  // and how often you have loaded that one
    };
    struct SurfaceDiscover
    {
        bool enough = false;                // habitualProfile had enough to go on
        std::vector<SurfaceDiscoverSound> sounds;   // never opened, nearest first, kept to the kind
        std::vector<std::string> kinds;            // the categories among the suggestions, most first
        float centreBrightness = 0, centreAttack = 0;
        std::vector<std::pair<float, float>> regulars;   // brightness, attack of what you load most
        int neverOpened = 0;                // the library's count, as the Sounds page gives it
        int regularsCounted = 0;            // measured sounds you have loaded: the centre's basis
    };
    /** What you own and have never opened, nearest first to what you load (unplayedLikeHabits),
        with the map around it: for the CTRL49's DISCOVER page. `kind` keeps the list to one
        category; empty is every kind. */
    SurfaceDiscover surfaceDiscover (const std::string& kind, int count);

   #if defined (__linux__)
    void reopenCtrl49PlayingInputs();
   #endif
    bool ownsHardwareSurface() const;
    /** Claims the surface for this instance, taking it from an instance whose heartbeat has
        gone stale. Returns false when another live instance holds it. */
    bool claimHardwareSurface();
    void releaseHardwareSurface();
    /** A human-readable owner for the UI ("this instance", "another instance", "nobody"). */
    std::string hardwareSurfaceOwner() const;

    // -- platform support and active-hosting evidence (Stage 7, §18.9.7, §18.9.8) -------------

    /** The compatibility matrix, run on this machine. "It compiles" is not support. */
    PlatformReport platformReport() const;

    /** Incidents where a plug-in was live when the process died — the field data §18.9.8
        requires before anyone builds active isolation. Not isolation itself, on purpose. */
    std::vector<ActiveHostingMarker::Incident> activeHostingIncidents() const;

    // -- safe startup (§17.1, §18.3.3) --------------------------------------------------------
    // The other half of the marker Stage 7 wrote. A plug-in that was live when the process
    // died does not load again on the next start; the part keeps its identity and state and
    // reports itself degraded, exactly as a missing plug-in already does.

    SafeMode::Level safeModeLevel() const;
    /** Levels are sticky. Raising to noThirdParty takes effect at the next restore; dropping
        to normal does not resurrect the parts this run refused — reopening the project does,
        which is the same repair a newly installed plug-in needs. */
    void setSafeModeLevel (SafeMode::Level level);
    std::vector<SafeMode::Suspect> safeModeSuspects() const;
    /** The user vouches for a module: it loads again from the next restore. */
    void clearSafeModeSuspect (const std::string& modulePath);
    void clearAllSafeModeSuspects();
    /** Why this module will not be loaded on this run, or empty when it will be. */
    std::string safeModeRefusal (const std::string& modulePath) const;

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
    std::vector<std::string> damagedStateNotes() const   { return stateDigestMismatches; }

    // -- licensing (§19 "Trust", §20, §26.2, §27) ----------------------------------------------
    // The public key and the product id come from the Host Project manifest, so a generated
    // instrument carries its own — one build's licence is not another's.

    cl::LicenceStatus licenceStatus();
    cl::Entitlements entitlements();
    /** Installs a licence from the text of a licence file. Empty on success, else the reason. */
    std::string installLicence (const std::string& licenceFileText);
    void removeLicence();
    std::string activateLicenceHere();
    std::string deactivateLicenceHere();
    std::vector<cl::LicenceStore::Activation> licenceActivations();

    /** True when the edition allows it. When it does not, emits the refusal — one sentence
        naming what would allow it and what still works — so no caller has to compose one. */
    bool requireFeature (cl::Feature feature);

    // -- support bundle (§17.7) ----------------------------------------------------------------

    /** What this machine would contribute to a bundle: version, OS, architecture, the devices
        and surfaces actually seen. Filled here because only the service knows them. */
    SupportBundleContents supportBundleContents() const;
    /** Exactly what would be written, before anything is. §17.7's "with user review" is this. */
    std::vector<SupportBundle::Entry> previewSupportBundle (const SupportBundleOptions& bundleOptions) const;
    /** Writes the bundle. Empty on success, otherwise the reason. */
    std::string writeSupportBundle (const fs::path& destination,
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
    void observeMidiEndpoint (const std::string& id, const std::string& name, const cm::MidiMessage& message);
    void noteMidiActivity (const std::string& deviceName, const cm::MidiMessage& message);
    /** The same, stamped with the caller's clock (milliseconds, any epoch — only differences
        are read). The two-argument form stamps the real clock; tests pass their own so "held
        for twenty seconds" can be asserted in twenty microseconds. */
    void noteMidiActivity (const std::string& deviceName, const cm::MidiMessage& message,
                           double nowMs, const std::string& endpointId = {});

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
    void evaluateMidiHealth (double nowMs, const std::vector<std::string>& presentInputNames);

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
        std::string ceId, modulePath, name, vendor;
    };

    void emitState();
    /** Options::post, or inline when a test left it unset (ported: was the old message-thread
        post). Body in the .cpp. */
    void post (std::function<void()> work);
    /** Options::postAfter, else post (ported: was the old one-shot timer). Body in the .cpp. */
    void postAfter (int ms, std::function<void()> work);
    void emitStateSoon();                       // at most four a second
    std::atomic<bool> stateEmitPending { false };
    std::string historyModel() const;
    std::string historySnapshot (bool capturePluginState = true);
    std::string historyBlockedReason(bool includePendingLoads = true);
    void restoreEditHistory (bool redo, int steps);
    void emitError (const std::string& message);
    /** True when the edition holds no more loaded plug-ins. Asked by what a person does to add one:
        it then also opens the page's popup that says Pro has no such limit. A player has no
        licence to buy, so there it is an error line. */
    bool refusedByPluginLimit (int adding = 1);
    /** Not const, and that is the licence block's doing: the licence store is built on first
        need because its public key lives in the Host Project, which is itself loaded lazily.
        Its one caller, emitState, is not const either. */
    cv::Value buildStatePayload();
    static cv::Value scanProgressPayload (const std::string& line, bool done);

    /** Runs the load transaction for a part: begin ticket, instantiate, commit; on success
        `afterCommit` runs with the live instrument before anything is announced — the
        vendor-preset apply rides there. `primedState` is a library preset's state, handed
        to the commit (InstrumentRackHost::commitLoad) rather than written into the part
        first, so a load that never commits leaves the part as it was. */
    struct PartHistoryEdit
    {
        std::string label;
        bool newPart = false;
        bool replacesChain = false;
    };
    std::string partHistorySnapshot(const std::string& partId, bool newPart, bool includeInserts=false);
    std::string effectHistorySnapshot (const std::string& effectId, bool newSlot);
    bool validRackPlacement (const cv::Value& plan, const std::string& targetId = {}) const;
    void applyRackPlacement (const std::string& targetId, const cv::Value& plan);
    void recordPartHistory(std::string snapshot, const std::string& label);
    void requestInstrument (const std::string& partId, const std::string& ceId,
                            std::function<void (cr::Processor&)> afterCommit = {},
                            std::function<void (bool, const std::string&)> completion = {},
                            bool failoverAttempt = false,
                            std::optional<std::string> primedState = std::nullopt,
                            PartHistoryEdit edit = { {}, false, false });

    std::vector<fs::path> scanRoots() const;
    void pollPluginFolders();
    void runScanNow(const std::vector<fs::path>& roots, const std::vector<std::string>& selected);
    void restoreSessionImpl (bool includePerformance);
    void ensureHostProject();
    void ensureLibrary();

    /** Writes the library's pending changes and SAYS when that failed. Every call site used to
        drop the result, so a read-only folder, a full disk or a library that could not be opened
        all looked exactly like a save. Returns false on any of those.

        A row update now, not a rewrite of the whole index: milliseconds, where the JSON index cost
        a second per click at 12,000 presets. A failure no longer loses the change either: it stays
        in the library's journal, and the next sync (any save, or tickLibrarySync) writes it. */
    bool saveLibrary();                 // ported: body in the .cpp (syncLibrary (false).ok())
    /** `readOthers` also reads what other processes wrote, which can move records in memory:
        only tickLibrarySync passes true, because a command may be holding a record pointer. */
    LibrarySyncReport syncLibrary (bool readOthers);

    /** Another CONspire on the same library (the standalone and the plug-in in a DAW, say) writes
        to it too. Once a second, on the controlling-thread pump: write anything still pending
        from a busy moment, and read what the other process wrote, so the browser shows it. The
        check is one counter read when nothing has changed. */
    void tickLibrarySync();
    std::uint32_t lastLibrarySyncCheckMs = 0;
    /** Merges and saves the shared plug-in catalogue, reporting a failure once per streak. */
    bool saveCatalog();

    /** One record's worth of work for the auditioner, copied off the library on the controlling
        thread so the job never reads a structure somebody else is editing. */
    struct AnalysisTask
    {
        std::string recordId, name, targetCeId, sourceType, sourceLocator, stateBlobBase64,
                     fingerprint, descriptionXml;
    };

    std::vector<AnalysisTask> analysisBacklog (bool remeasureEverything) const;

    /** Plays a record's snapshot immediately if there is one. Returns what happened, for the
        event the browser draws its indicator from: "snapshot", "live" (nothing stored, so the
        plug-in is the only route) or "silent". */
    std::string beginAudition (const LibraryRecord& record, const std::string& partId);
    void emitAudition (const std::string& recordId, const std::string& stage,
                       const std::string& detail = {});
    /** The phrase an audition plays: a single note, a chord, or what you last played. */
    std::vector<RecentNote> auditionPhrase() const;
    void emitSurfaceBrowse();
    /** Where the beat clock is now: the transport's position while it rolls, and a free count
        at the same tempo while it is parked — the convention the arpeggiator already uses. */
    double nowBeats() const;
    void playPhrase (const std::string& partId);
    /** The live instrument arrived: fade the snapshot out and play the phrase through it. */
    void handOffAudition (const std::string& partId);
    void runAnalysisNow (std::vector<AnalysisTask> tasks);
    void emitAnalysisProgress (int done, int total, const std::string& what, bool running);
    /** Applies a record's stored state to a live processor. Empty return = it took; otherwise
        the sentence to show. One definition, because loading a preset onto a part and playing
        it to measure it are the same operation with different reasons. */
    std::string applyRecordState (cr::Processor& instrument, const LibraryRecord& record) const;
    /** A raw captured state onto a live processor. Empty return = it took. */
    static std::string applyStateBlob (cr::Processor& instrument, const std::string& base64);
    /** Every host-visible parameter's normalised value and its text, in descriptor order. */
    struct ParameterReading { std::string definitionId, name, text; float value = 0.0f; };
    static std::vector<ParameterReading> readParameters (cr::Processor& instrument);

    // -- CHANGES (surfaceChanges) --------------------------------------------------------------
    std::string heldSoundPart;
    std::vector<cv::Value> heldSoundDifferences;
    void releaseSoundMark();
    void handleSoundMark(const std::string& cmd, const cv::Value& payload);

    struct ChangesTarget
    {
        std::string key, name;
        std::int64_t savedAtMs = 0;
        int version = -1;              // its index in the record's versions; -1 = `blob`
        std::string blob;
    };
    std::vector<ChangesTarget> changesTargets (const LibraryRecord& record) const;
    /** A save's parameters as the plug-in reads them, read once and then kept. nullptr when the
        plug-in refuses the state, or while listening (reading would disturb what is heard). */
    const std::vector<ParameterReading>* changesSaved (const std::string& partId, cr::Processor& instrument,
                                                        const LibraryRecord& record, const ChangesTarget& target);
    void stopChangesListen();
    std::map<std::string, std::vector<ParameterReading>> changesSavedReadings;
    struct ChangesListen
    {
        bool active = false;
        std::string partId;
        std::vector<std::uint8_t> nowState;              // exactly what was there, put back at the end
        std::vector<ParameterReading> now;       // and its parameters, the "now" end of the blend
        float amount = 1.0f;
    } changesListen;
    /** The part a version command acts on: the one named, else the focused one. */
    std::string versionTargetPart (const cv::Value& payload) const;

    // -- preset morph ("@morph") ---------------------------------------------------------
    /** Reads both ends of the part's morph through its live plug-in — apply A, read, apply
        B, read, put back what was there — and keeps the two parameter vectors. Empty return
        = sampled. The endpoints are runtime: a session opens with the pair and no vectors,
        and the first ride samples them, so nothing stale is ever stored. */
    std::string sampleMorph (const std::string& partId);
    /** Moves the part to `amount` between its two ends on every parameter the plug-in
        exposes that differs between them. Anything a plug-in keeps out of its parameter list
        does not move — a parameter blend, said plainly, the same honesty as morphVersions. */
    void applyMorphAmount (const std::string& partId, float amount);
    /** The part's morph as state carries it: the pair, the amount (the caller passes the
        unmodulated one, as with gain and pan), and why it cannot be ridden right now when it
        cannot. Void when the part has none. */
    cv::Value morphProjection (const RackPart& part, float amount) const;
    /** The records `query` keeps, from `offset`, at most `limit` of them (0 = all), plus the
        counts, facets and rail. `counts.matched` is always the whole result, so a page holding
        one slice still knows how long the list is. */
    void emitLibrary (const LibraryQuery& query, const std::string& consumer = {},
                      int offset = 0, int limit = 0);
    std::uint64_t songRigSerial = 0;
    std::map<std::string,std::uint64_t> pendingSongRigs;
    LibraryRecord rackRecordOf (const Performance&, const std::string& name) const;
    std::string saveRackCapture(const Performance&,const std::string& name);
    // HostService_9.cpp: the rack is opened and saved on its own, and the songs stay (carryShow).
    bool handleRackCommands (const std::string& cmd, const cv::Value& payload);
    bool saveRack (std::string name);
    void emitRacks();
    void replaceRack (Performance&& next, const std::string& label);
    bool savedFirst (const cv::Value& payload, bool show);
    void newShow();
    void refreshRackMark();
    void noteRackTouched();
    bool rackMarkDirty = true, rackSettling = false, rackChanged = false;
    // HostService_11.cpp: a song as a WAV or a MIDI file.
    struct SongExport
    {
        enum class Phase { none, quieting, starting, recording, ringing, saved };
        Phase phase = Phase::none;
        std::string songId, name;
        fs::path file;
        double sinceMs = 0.0;
        int dropouts = 0;
    };
    SongExport songExport;
    bool handleExportCommands (const std::string& cmd, const cv::Value& payload);
    void exportSong (const std::string& songId, const std::string& what);
    void beginSongRecording (const std::string& songId, const std::string& name, const fs::path& target);
    void endSongRecording (const std::string& problem);
    void tickSongExport();
    bool songExportRunning() const;
    cv::Value songExportPayload() const;
    // HostService_10.cpp: what is kept in files of its own.
    struct SavedEntry { std::string kind, name; std::int64_t savedAtMs = 0; };
    static constexpr std::array<const char*, 9> savedKinds { "song", "pattern", "notes", "drums", "chords", "lfo", "envelope", "mseg", "random" };
    std::vector<SavedEntry> savedList;
    std::set<std::string> savedChanged;
    fs::path savedFolder (const std::string& kind) const;
    void refreshSavedList();
    std::optional<cv::Value> savedContent (const std::string& kind, const std::string& id) const;
    std::string savedDigest (const std::string& kind, const std::string& id) const;
    void refreshSavedMarks (bool settle);
    void applyOtherRack (Performance next);
    bool savedHold = false;
    void noteSavedAs (const std::string& kind, const std::string& id, const std::string& name);
    void callSaved (const std::string& kind, const std::string& id, const std::string& name);
    cv::Value savedPayload() const;
    bool openSavedSong (const cv::Value& content, const std::string& name);
    bool openSavedPattern (const std::string& kind, const cv::Value& content, const std::string& name, const cv::Value& place);
    bool openSavedModulator (const std::string& kind, const cv::Value& content, const std::string& name, const std::string& id);
    std::vector<std::pair<perf::GrooveTemplate, fs::path>> keptGrooves;
    std::vector<std::pair<perf::GestureShape, fs::path>> keptShapes;
    void refreshKept();
    bool keepInFile (const char* kind, const std::string& wanted, const std::function<cv::Value (const std::string&)>& content);
    void keepGroove (perf::GrooveTemplate groove);
    void keepShape (perf::GestureShape shape);
    std::vector<perf::GrooveTemplate> allGrooves() const;
    std::vector<perf::GestureShape> allShapes() const;
    void dropKept (const std::string& id);
    bool openSaved (const std::string& kind, const cv::Value& content, const std::string& name, const cv::Value& payload);
    bool handleSavedCommands (const std::string& cmd, const cv::Value& payload);
    void makeSongRigFromSound(const std::string& itemId,const std::string& partId,const std::string& recordId);
    std::string saveCapturedLibraryRecord (LibraryRecord record);
    void scanVstPresets();
    void scanCataloguePrograms (std::shared_ptr<std::vector<PluginClassRecord>>, int index);
    bool ingestProcessorPrograms (cr::Processor&, const PluginClassRecord&);
    std::function<void (const std::string&)> beginLibraryLoad (const LibraryRecord&, const std::string& partId);
    void loadEffectPresetRecord (const LibraryRecord&, const std::string& partId,
                                 bool addNew, std::function<void()> afterLoaded = {});
    /** Availability, computed live against the catalogue (caller holds no locks; this takes
        catalogLock itself): empty = loadable, else the actionable reason. */
    std::vector<const LibraryRecord*> orderedPartPresets (const RackPart& part);
    std::string recordUnavailableReason (const LibraryRecord& record) const;
    /** What `availableOnly` means here: the source is still on disk AND the plug-in the record
        targets is in the catalogue. Only the service knows the second half. */
    LibraryAvailability libraryAvailability() const;
    /** One ranked list, shaped for the page: the record, the percentage a person reads, the
        distance it came from, and the axes that agreed or did not. */
    void handleRecordingSelection(const cv::Value& payload, bool play);
    std::vector<cv::Value> matchesToVar (const std::vector<SoundMatch>& matches,
                                         const SonicProfile& to, bool includeDynamics = true) const;
    void loadPresetRecord (const LibraryRecord& record, const std::string& partId,
                           std::function<void()> afterLoaded = {}, bool newPart = false);
    /** A chain capture applied onto one part: the instrument, its MIDI modules and its
        insert chain, all at once. The instrument and every effect load through the same
        transactions a plain load uses — a capture is a shortcut for the player, never a
        second path into the rack. */
    void loadChainRecord (const LibraryRecord& record, const std::string& partId, bool newPart);
    void applyChainInserts(const RackPart& source,const std::string& partId,const std::string& name);
    /** Layer B of the preset engine: enumerates the live instrument's program list into
        the library as vendor records, scoped to its class. No-op below two programs. */
    /** True when the plug-in had a list and it went into the library - the caller re-emits
        the library then, because a merge nobody is told about is a browser that does not
        show the sounds until something unrelated refreshes it. */
    bool syncTyrellPresetName (const std::string& partId);
    bool ingestProgramList (const std::string& partId);
    void loadRackRecord (const LibraryRecord& record);
    void attachParameters (const std::string& partId);
    /** `keptPlugins`, when given: plug-ins the document keeps in the same place, as the same
        class, stay loaded and take its state in place (cr::RackHost::loadModel's keepLive); it
        gets the ids of those kept. The rest are reloaded. */
    void applyPerformance (Performance&& performance, std::vector<std::string>* keptPlugins = nullptr);
    /** Mirrors requestInstrument for an effect slot, through the rack's effect transaction. */
    /** An empty insert at the end of the chain, its Mix where this effect should start: part way for
        HoSTage's own reverb and delay, but full on a return, which carries only the effect. */
    std::string addEffectSlotFor (const std::string& chainId, const std::string& ceId);
    void requestEffect (const std::string& effectId, const std::string& ceId,
                        std::function<void (bool, const std::string&)> completion = {},
                        bool failoverAttempt = false,
                        std::string historyLabel = {}, bool newSlot = false,bool partOfChain=false);
    /** The live processor behind any target id — a part's instrument or an effect. */
    cr::Processor* targetProcessor (const std::string& targetId) const;
    /** After initial parameter/state traffic settles, asks an idle isolated worker to construct
        its editor invisibly. The target is looked up again whenever the timer retries. */
    void scheduleEditorPrewarm (const std::string& targetId);
    /** The class identity any target currently carries (for binding capture/resolution). */
    std::string targetClassCeId (const std::string& targetId) const;
    std::string targetDisplayName (const std::string& targetId) const;
    void showEditorForEffect (const std::string& effectId);
    /** Applies one macro's value to every resolved target through the parameter path. */
    void applyMacroValue (const Macro& macro);
    cr::Parameter* resolveParameter (const std::string& partId,
                                                     const std::string& definitionId,
                                                     const ParameterDescriptor** descriptorOut = nullptr);

    // -- virtual parameter addresses (Stage 5) -----------------------------------------
    // '@'-prefixed ids resolve against the rack's own state: "@gain"/"@pan"/"@send:<id>" and
    // "@morph" on a part, "@macro" on a macro id. Values are normalized 0..1 like everything else on
    // the parameter path; writes go through the rack's setters, never a second store.
    static bool isVirtualParameterId (const std::string& parameterId)
    {
        return txt::startsWith (parameterId, "@");
    }
    bool virtualParameterExists (const std::string& targetId, const std::string& parameterId) const;
    float virtualParameterValue (const std::string& targetId, const std::string& parameterId) const;
    std::string virtualParameterText (const std::string& targetId, const std::string& parameterId) const;
    std::string virtualParameterName (const std::string& targetId, const std::string& parameterId) const;
    float virtualParameterDefault (const std::string& targetId, const std::string& parameterId) const;
    void setVirtualParameter (const std::string& targetId, const std::string& parameterId,
                              float normalized);
    /** Writes the destination itself without changing a modulation route's remembered base. */
    void writeTargetValueRaw (const std::string& targetId, const std::string& parameterId,
                              float value, bool wrapGesture = false);
    /** A human or automation write changes the base, then active routes are summed onto it. */
    void writeTargetBaseValue (const std::string& targetId, const std::string& parameterId,
                               float value, bool wrapGesture = false);
    /** True when targetId+parameterId can be written right now — plug-in or virtual. */
    bool targetParameterExists (const std::string& targetId, const std::string& parameterId);
    /** One mapped, gesture-wrapped write through a binding — page slots, nudges and macro
        targets all funnel here so plug-in and virtual addresses share the transform. */
    float writeMappedBinding (const ControlBinding& binding, float value01);

    /** A slot binding resolves only when its part still carries the class it was assigned
        against AND that parameter exists in the live registry — anything else is unresolved,
        shown, and refused for writes. Virtual addresses resolve on existence alone: they
        belong to the rack, not a plug-in class. */
    bool bindingResolves (const ControlBinding& binding) const;
    std::string slotDisplayName (const ControlBinding& binding, bool resolved) const;
    /** The parameter's current value inverse-mapped into the slot's 0..1 position. */
    static float slotPositionFor (const ControlBinding& binding, float parameterValue);
    /** Where a captured editor picture for this class lives. Keyed by class AND version: a
        plug-in that got a new interface in an update should not keep showing the old one.
        The name is readable and the hash makes it unique — a ceId is an identifier string,
        not a filename, and two classes can share a display name. */
    fs::path snapshotCacheFile (const PluginClassRecord& record) const;
    /** A picture the USER chose for this class. Kept beside the capture rather than
        overwriting it, so "use the plug-in's own picture again" restores whatever was there
        before instead of leaving the class with nothing. */
    fs::path snapshotOverrideFile (const PluginClassRecord& record) const;
    /** Which of the three the class is actually showing: "custom", "vendor", "capture", or
        empty for the generated tile. Published so the UI can offer "revert" only where there
        is something to revert to. */
    std::string artworkSourceFor (const PluginClassRecord& record) const;
    /** The artwork to publish for a class: the vendor's own, else a captured one, else
        nothing. Order matters — the vendor's picture is of the plug-in, ours is of whatever
        preset happened to be open. */
    fs::path artworkFor (const PluginClassRecord& record) const;
    /** Favourite parameters, per plug-in CLASS rather than per part or per session: you reach
        for the same dozen on the same synth every time, whichever rack it happens to be in
        today. A per-user preference about a plug-in, so it lives beside the catalogue and the
        thumbnails rather than in the Performance. */
    /** Velocity/expression calibrations, per keyboard: named, with the port name they belong
        to. A fact about the owner's hands and desk, so it lives beside the catalogue. */
    /** Module settings saved by name, per module type ("saveModulePreset"). */
    fs::path modulePresetsFile() const
    {
        return options.dataDirectory / "module-presets.json";
    }
    const std::vector<cv::Value>& loadModulePresets() const;
    mutable std::vector<cv::Value> modulePresetsCache;
    mutable bool modulePresetsLoaded = false;
    std::map<std::string, std::string> lastModuleActivityByPart;

    fs::path responseProfilesFile() const
    {
        return options.dataDirectory / "response-profiles.json";
    }
    /** The saved profiles, read once and again after each save. */
    const std::vector<cv::Value>& loadResponseProfiles() const;
    /** The saved profile whose port hint matches a connected MIDI port, or a void var. The
        port list is refreshed at most every two seconds: state goes out on every edit. */
    cv::Value responseProfileForPorts() const;
    mutable std::vector<cv::Value> responseProfilesCache;
    mutable bool responseProfilesLoaded = false;
    mutable std::vector<std::string> responseProfilePorts;
    mutable std::uint32_t responseProfilePortsAt = 0;

    fs::path parameterFavouritesFile() const
    {
        return options.dataDirectory / "parameter-favourites.json";
    }
    // -- the owner's own controller --------------------------------------------------------
    // Everything CONspire drives, it drives over MIDI learn, which never cared what device sent
    // the message. So a controller nobody authored a profile for is not unsupported — it is
    // undrawn, and the only thing missing is how many of each control it has. The owner can
    // say, or CONspire can count while they sweep. Stored per user beside the catalogue: it is
    // a fact about their desk, not about a song.
    fs::path userSurfaceFile() const
    {
        return options.dataDirectory / "surface-profile.json";
    }
    /** Answers instrumentHostSurfaceLayout with the drawing in force: the profile named, the
        owner's own controller when they described one, else the first authored profile that
        has a layout. */
    void emitSurfaceLayout (const std::string& requestedProfileId = {});
    void loadUserSurface();
    bool saveUserSurface() const;
    /** Empty name = the owner has not described a controller, and authored profiles decide. */
    std::string userSurfaceName;
    ctrl49::SurfaceCapabilities userSurfaceCapabilities;
    bool userSurfaceLoaded = false;
    /** Counting distinct controllers while the owner sweeps everything they want to use. */
    bool userSurfaceLearning = false;
    std::set<int> userSurfaceHeard;

    void loadParameterFavourites();
    bool saveParameterFavouriteClass (const std::string& ceId);
    /** ceId -> the parameter ids marked on that class. Loaded once, on first use. */
    std::map<std::string, std::vector<std::string>> parameterFavourites;
    bool parameterFavouritesLoaded = false;

    fs::path libraryFile() const      { return options.dataDirectory / "library.db"; }
    /** Where the library lived before it was a database. Imported once when there is no database
        yet, then left alone as the backup (LibraryStore.h). */
    fs::path legacyLibraryFile() const { return options.dataDirectory / "library.json"; }

    /** The substitutes you accepted, kept DELIBERATELY OUTSIDE library.json (Stage E).
        A library is portable — a Sound Pack is a bundle you hand somebody — and "when this
        rack asks for a plug-in I do not have, play that one instead" is an answer about THIS
        machine and nobody else's. Putting it in the library would export a stranger's
        substitutes onto your rig, so it lives in its own file that never travels. */
    fs::path substitutionsFile() const
        { return options.dataDirectory / "substitutions.json"; }

    /** The sound a rack part wanted, as one key: the plug-in it named and the preset it was
        playing. Keying on the plug-in alone would answer for every preset it ever held, and
        substituting a brass lead is not substituting a soft pad. */
    static std::string substitutionKey (const std::string& pluginCeId,
                                         const std::string& presetName);

    void loadSubstitutions();
    bool saveSubstitution (const std::string& key);
    fs::path snapshotDirectory() const { return options.dataDirectory / "snapshots"; }
    fs::path libraryPathsFile() const { return options.dataDirectory / "library-paths.json"; }
    void emitHostProject();
    void showEditorFor (const std::string& partId);
    void hideEditor (const std::string& targetId = {});
    /** Where a target's editor is open now: docked in the pane, in a window of its own, or not. */
    enum class EditorPlace { none, docked, floating };
    EditorPlace openEditorPlace (const std::string& targetId) const;
    /** The floatEditor command: the target's editor in a window of its own, leaving the dock.
        False when nothing is loaded there; true when it is shown or refused with a reason. */
    bool floatEditorFor (const std::string& targetId);
    /** Brings back an editor that went with its plug-in's worker (a failover, the relaunch a
        take's replay restores through), in the place it had. Nothing when it is open already. */
    void reopenEditor (const std::string& targetId, EditorPlace place);
    /** The user closed every docked editor (or Stage Lock did): none comes back by itself. */
    void forgetDockedEditorReopens();
    /** True, and the reason said (emitError), when `processor` has a window of its own that
        HoSTage cannot show: an LV2 plug-in whose UI needs Gtk or Qt, say. */
    bool showFloatingOnly (const std::string&, cr::Processor&);
    bool editorCannotBeShown (cr::Processor& processor);
    void startAudio();
    void saveAudioPreferences();
    void refreshListenRoute();
    void rememberListenDevice(const std::string&);
    std::string listenDeviceName;
    std::map<std::string,std::string> listenOutputs;
    bool listenDeviceReady=false;
    double nextListenPoll=0;
    void refreshClockOutput();
    void enableAvailableMidiInputs();
   #if defined (_WIN32) || defined (__APPLE__)
    // Ported: was a device-list connection object; now whatever the MIDI side hands back for
    // "tell me when the ports change" (cm::MidiSystem::Callbacks). Dropping it unsubscribes.
    std::shared_ptr<void> midiInputListener;
   #endif
    std::shared_ptr<void> clockPortListener;
    void setLinkEnabled (bool enabled);
    bool linkConsentPending = false;
    int linkRequest = 0, displayedLinkPeers = -1;
    double nextLinkStatus = 0, displayedLinkTempo = 0;
    bool openClockOutput (const std::string& id);
    std::string clockOutputId, activeClockOutputId;
    // The thread that sends the clock at its times (MidiClockSender.h); nothing while no clock
    // output is open. The rack's clock sink holds it too.
    std::shared_ptr<class MidiClockSender> clockSender;
    int activeAuxPair (const std::map<std::string,int>& routes) const;
    std::map<std::string,int> listenPairByOutput, talkChannelByInput;
    std::string talkOwner;
    int selectedTalkInput() const;
    std::unique_ptr<FeedbackFinder> feedbackFinder;
    std::string feedbackTarget, feedbackRack;
    int feedbackHz = 0, feedbackPair = -1;
    void endFeedbackFinder();
    bool pollFeedbackFinder();
    std::map<std::string, int> clickPairByOutput;
    mutable PlatformReport cachedPlatformReport;
    mutable double nextPlatformProbeMs = 0;
    std::vector<std::string> disabledMidiIds;
    std::map<std::string,std::string> midiDisabledAt;
    void stopAudio();
    /** Reopens the device when a hardware audio return now needs more input channels than
        the running device has. */
    void restartAudioIfNeeded();
    /** Input channels the model's hardware returns need — 0 when none are configured. */
    void openRequiredOutputPairs();
    InterfaceChannelMap inputConnections, outputConnections {"HoSTageOutputs"};
    void applyOutputConnections();
    std::string outputInterfaceKey() const;
    bool saveOutputConnections (const InterfaceChannelMap&);

    Box<InputSignalProbe> lineCheckProbe;
    double lastLinePortCheck = 0;
    LineCheck lineCheck;
    std::atomic<bool> watchLineMidi {false};
    bool watchingLineAudio=false;
    std::mutex lineMidiLock;
    std::vector<MappedMidiPort> pendingLineMidi;
    std::map<std::string, std::string> lineMidiSources;
    double lastLineUpdate=0;
    void endLineCheck();
    void emitLineCheck();
    void pollLineCheck();
    void lineCheckAction (const cv::Value&);
    Box<InputSignalProbe> inputSignalProbe;
    std::optional<Box<ca::AudioSetup>> beforeInputLearn;
    std::string learningPart, learningName, learningDevice;
    double learningStarted = 0;
    void beginInputLearn (const std::string&, const std::string&);
    void endInputLearn();
    void pollInputLearn();
    std::string midiInterfaceKey() const;
    bool saveMidiConnections (const InterfaceMidiMap&);
    void refreshHardwarePorts (bool refreshClock = true);
    void pollMidiPortLearn();
    void stopMidiPortLearn (const std::string& result = {});
    std::atomic<bool> midiPortLearnArmed {false};
    std::mutex midiPortLearnLock;
    std::string receivedPortId, receivedPortName, midiLearnPart, midiLearnConnection, midiLearnInterface;
    double midiLearnDeadline=0;
    InterfaceMidiMap midiConnections;
    std::string inputInterfaceKey() const;
    void applyInputConnections();
    bool saveInputConnections (const InterfaceChannelMap&);
    int neededInputChannels() const;
    void emitAudioDevices();

    // -- hardware-part MIDI (Stage 5) ---------------------------------------------------
    std::map<std::string, std::string> listMidiOutputsNow() const;
    std::map<std::string, std::weak_ptr<cm::MidiSystem::Output>> openMidiPorts;
    std::map<std::string, std::string> openMidiPortNames, enabledInputNames;
    std::shared_ptr<cm::MidiSystem::Output> sharedMidiPort (const std::string& id);
    MidiSink openMidiOutputNow (const std::string& deviceId, std::string& errorOut);
    /** (Re)opens the part's configured MIDI output into its sender; failures land in
        `hardwareMidiErrors` and the state payload, never in silence. */
    mutable std::map<std::string,std::unique_ptr<HardwarePageProfile>> hardwareProfiles;
    HardwarePageProfile* pageProfile (const std::string& partId) const;
    const HardwarePageControl* profileControl (const std::string& partId,const std::string& id) const;
    void writeHardwareControl (const std::string& partId,const std::string& id,float value);
    void tickHardwareWrites();
    void beginHardwareRead (const cv::Value&);
    void pollHardwareRead();
    void clearHardwareRead();
    struct ProfileRead
    {
        std::string part, source, input, output, dump, status;
        int channel = 0;
        double deadline = 0;
        std::vector<std::string> fragments;
        size_t bytes = 0;
        cv::Object collected;   // the values of a dump's messages so far
    } profileRead;
    std::atomic<bool> readingProfile { false };
    std::mutex profileReadLock;
    std::string readEndpoint, readEndpointName;
    std::vector<cm::MidiMessage> readMessages;
    size_t readBytes = 0;
    void importPanelDocument (const std::string& partId, bool profile);
    void openHardwarePanel (const std::string& partId);
    void closeHardwarePanel();
    void pollHardwarePanel();
    void refreshHardwareInputs();
    Box<TabletRemote> tablet;
    Box<BandFollower> bandFollower;
    std::string bandStatus;
    std::shared_ptr<std::atomic<bool>> spareMuted=std::make_shared<std::atomic<bool>>(false);
    void setSpareMuted(bool);

    void applyBandCue(const cv::Value&);

    double nextTabletSnapshot = 0;
    void tickTablet();
    cv::Value pageCopyReview;
    void reviewPageCopy (const cv::Value&);
    void finishPageCopy (const cv::Value&);
    Box<HardwareDiscovery> discovery;
    std::map<std::string,std::unique_ptr<cm::MidiSystem::Input>> discoveryInputs;
    double nextDiscoveryPoll = 0;
    bool loadedDiscoveryPreferences = false;
    void pollHardwareDiscovery();
    void handleHardwareOffer (const cv::Value&);
    unsigned shownLayerNote = 0;
    void publishLayerNote();
    std::string openedPanelPart, openedPanelOutput, panelInput, panelInputName;
    std::mutex panelMidiLock;
    std::vector<cm::MidiMessage> panelMidi;
    std::atomic<bool> panelListening { false };
    unsigned panelEpoch = 0, panelWindowGeneration = 0;
    void openHardwareMidi (const std::string& partId, bool refresh = false);
    /** Opens the software part's plug-in MIDI output port into its sender (none = off); a port
        already open stays as it is unless `reopen`. Failures land in `pluginMidiErrors`. */
    void openPluginMidi (const std::string& partId, bool reopen = false);
    void forgetPluginMidi (const std::string& partId) { pluginMidiErrors.erase (partId); resolvedPluginOutputs.erase (partId); }
    /** Builds and sends the Performance-global MIDI Tuning Standard table to one opted-in
        hardware device or software instrument. Compatibility is the destination's concern;
        delivery failures are exposed per part instead of silently pretending it was tuned. */
    bool sendMicrotuningToPart (const std::string& partId, bool reportError = true, const perf::Microtuning* reset = nullptr);
    void sendMicrotuningToEnabledParts();

    /** Caller holds catalogLock. */
    const PluginClassRecord* findClass (const std::string& ceId,
                                        const ModuleRecord** moduleOut = nullptr) const;

    // -- Stage 6 internals -------------------------------------------------------------------
    /** Pops everything the engine queued: automation values (applied through the Stage 2
        path), scene landings, clip state changes and captured notes. Runs on the same pump as
        drainParameterEvents. */
    void drainEngineEvents();
    /** Shared scene-launch primitive. Returns the engine token, or zero for an unknown scene.
        The quantize override lets the arranger make every transition a bar boundary without
        changing how the same scene behaves when launched manually. */
    int queueSceneLaunch (const std::string& sceneId, perf::Quantize quantize, double intoPpq = 0.0);
    /** Starts the song at a section: at the next bar when something plays already. */
    bool startArrangementPlayback (int index);
    /** Starts the current song at a bar of it, counted from 0 and not only whole ones. While it
        plays this moves it there, at once or at the next bar. */
    bool startSong (double bars, bool atNextBar);

    // What the play, stop and position buttons do, wherever they are. They work on the song when
    // there is one to play, and otherwise on the patterns and the clock.
    std::optional<std::string> songToPlay (const std::string& asked);
    void playTransport (const std::string& songId, bool fromTop);
    void stopTransport();
    void continueTransport();
    void moveSong (const std::string& songId, double bars, bool byBars);
    std::string currentSongId() const;
    double songBars() const;                 // where the current song is, in bars from its beginning
    void parkSong();                         // back to where it was started
    void shownPosition (int& bar, int& beat, double& fraction) const;
    /** Goes to a section of the song while it plays: when this one ends, or with `now` (or asked
        for twice) at the next bar. Starts the song there when it is not playing. */
    bool goToSection (int index, bool now);
    int sectionAfterThis() const;            // -1: the song ends
    bool setTrackByHand (const std::string& trackId, bool byHand);
    /** Where the song is, for the stage: its chord and the different one after it. */
    struct SongPlace { int bar = 0; double progress = 0.0; std::vector<int> chord, nextChord; };
    SongPlace songPlace() const;
    void tellSongPlace();
    void tellPlayhead();
    void stopArrangementPlayback (bool stopClips);
    // What plays: the current song's sections, or the show-wide arrangement when no song is
    // current. `arrangementFor` finds a song's sections by its setlist item id ("" = show-wide).
    const perf::Arrangement& playingArrangement() const;
    perf::Arrangement* arrangementFor (const std::string& songId);
    void tickArrangement();
    /** Queues one held-fill edge after resolving the clip's configured alternate pattern. */
    bool setClipFillState (const std::string& clipId, bool active, bool reportError = true);
    /** Converts the requested tail of the always-listening MIDI journal into an ordinary
        editable pattern and clip. Pairing, quantization and document mutation are all
        controlling-thread work; the audio thread only fills the fixed history ring. */
    void createRetrospectiveClip (double seconds);
    void freezeMidiClip (const std::string& clipId, int cycles);
    /** Starts the persisted browse phrase only after the requested preset has committed.
        Events are advanced by the normal 30 Hz controlling-thread pump and injected into
        the one target part, so rapid browsing can cancel the old phrase without leaving
        future note-ons hidden in a global MIDI collector. */
    void startPresetAudition (const std::string& partId, bool force = false);
    void stopPresetAudition();
    void tickPresetAudition();
    bool startSoundComparison (const std::string& partId,
                               const std::vector<std::string>& requestedRecordIds);
    bool applySoundComparisonIndex (int index);
    void finishSoundComparison (bool keepSelection);
    void startMidiLoop (const std::string& clipId);
    void finishMidiLoop();
    void cancelMidiLoop();
    void erasePerformanceClip (Performance&, int index);
    void removeMidiLoop (const std::string& clipId);
    void startGestureRecording (const std::string& clipId, bool replace);
    void finishGestureRecording();
    void cancelGestureRecording();
    void clearGestureLanes (const std::string& clipId);
    /** Captures a human-originated normalized value while the gesture recorder is armed.
        Automation playback deliberately never calls this path, so it cannot record itself. */
    struct MacroMovement { float start = 0, last = 0; };
    using ParameterAddress = std::pair<std::string, std::string>;
    struct PageTouch { float value = 0; int count = 0; std::int64_t last = 0; };
    std::map<ParameterAddress, PageTouch> pageTouches;
    std::int64_t touchSequence = 0;
    void touchedPageCommand(const std::string& command,const cv::Value& payload);
    std::map<ParameterAddress, MacroMovement> macroLearnValues;
    std::set<ParameterAddress> macroLearnMoved;
    bool macroLearning = false, macroLearnDirty = false;
    struct BindingRangeCapture
    {
        std::string pageId, slotId, macroId, name;
        Box<ControlBinding> binding;
        std::optional<float> bottom;
    } rangeCapture;
    const ControlBinding* rangeBinding(const BindingRangeCapture&) const;
    void handleRangeCapture(const std::string& cmd, const cv::Value& payload);
    void rememberMacroStart(const std::string& targetId);
    void finishMacroLearn(bool keep, const std::string& name);
    void recordGestureValue (const std::string& targetId, const std::string& parameterId,
                             float value, bool moved = true, std::optional<bool> hold = {});
    /** Writes one automation value to its target. No gestures: automation is a continuous
        stream, and wrapping every value would spam the host with begin/end pairs. */
    void applyAutomationValue (const std::string& targetId, const std::string& parameterId,
                               float value);
    // -- whole-performance capture and deterministic replay -----------------------------
    void startPerformanceRecording (const std::string& name, bool rehearsal);
    void finishPerformanceRecording();
    void cancelPerformanceRecording();
    bool drainPerformanceRecordingMidi();
    void recordPerformanceAction (const cv::Value& payload);
    bool startPerformanceReplay (const std::string& takeId);
    bool liveRackMatches (const Performance& start) const;
    /** Every plug-in place in a document: part or insert slot id -> class (empty for a part with
        none, a hardware part or a live input). */
    static std::map<std::string, std::string> pluginPlaces (const Performance& performance);
    void stopPerformanceReplay (bool announce = true);
    void tickPerformanceReplay();
    static bool isPerformanceReplayableCommand (const std::string& command);
    static std::string encodePerformanceMidi (
        const std::vector<perf::CapturedMidiEvent>& events,
        std::int64_t startSample);
    static std::vector<perf::CapturedMidiEvent> decodePerformanceMidi (
        const PerformanceTake& take);
    // -- modulation matrix ---------------------------------------------------------------
    static bool validModulationSourceType (const std::string& sourceType);
    bool modulationRouteResolves (const ModulationRoute& route);
    float modulationSourceValue (const ModulationRoute& route) const;
    void setModulationSourceValue (const std::string& sourceType,
                                   const std::string& sourceId, int channel, int number,
                                   float value);
    void applyModulationTarget (const std::string& targetId,
                                const std::string& parameterId);
    void applyAllModulationRoutes();
    bool updateModulationBase (const std::string& targetId,
                               const std::string& parameterId, float value);
    static std::string modulationSourceKey (const std::string& sourceType,
                                             const std::string& sourceId,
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
    static bool validMidiLfoShape (const std::string& shape);
    static bool validMidiLfoOutputType (const std::string& type);
    static bool buildMidiLfoSysEx (const std::string& text, int value7, int value14,
                                   cm::MidiMessage& message);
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
    static bool validRandomModulatorMode (const std::string& mode);
    static float deterministicRandomUnit (int seed, std::int64_t step, std::uint32_t salt);
    /** The half of a scene that is not clips — discrete state lands immediately while its
        continuous snapshot is either cut or handed to sceneMorph. */
    co::OscService showOsc { [this] (std::function<void()> work) { post (std::move (work)); } };
    cv::Value oscOutputs() const;
    std::map<std::string, int> oscEdits;
    int nextOscEdit = 0;
    void configureOscOutput (const cv::Value&);
    void importBackingFile (const std::string& songId);
    fs::path backingFile (const std::string& asset) const;
    cb::Result collectBackingFiles (const cv::Value& show, std::vector<fs::path>& files) const;
    void selectSongBacking (const std::vector<perf::BackingStem>&);
   #if defined (_WIN32)
    bool checkingWindowsReadiness = false;
    std::vector<PlatformRow> windowsReadiness;
    std::unique_ptr<JobThread> readinessWorker;
   #endif
    std::unique_ptr<JobThread> backingImports;
    void sendShowOscCues (const std::vector<perf::ShowOscCue>&);
    std::vector<cv::Value> sequenceCapture;
    bool sequenceCapturing = false;
    unsigned sequenceErrorCount = 0;
    void editCommandSequence (const cv::Value&);
    void captureSequenceCommand (const cv::Value&);
    struct QueuedCommand { cv::Value step; std::vector<std::string> path; double due; };
    struct SequenceRamp { double start, end, from, to; };
    std::vector<QueuedCommand> queuedCommands;
    std::map<std::string, SequenceRamp> sequenceRamps;
    std::map<int, std::vector<std::string>> sceneSequencePaths;
    std::vector<std::string> sequencePath;
    void queueCommandSequence (const cv::Value&, const std::string& source);
    void tickCommandSequences();
    void sendShowMidiCues (const std::vector<perf::ShowMidiCue>& cues);
    void applySceneState (const perf::Scene& scene);
    void tickSceneMorph();
    /** Fills a scene from the rig as it stands right now. */
    void captureSceneFromRack (perf::Scene& scene);
    void refreshSetlistPreloads();
    struct SoundcheckEntry
    {
        std::vector<std::string> issues;
        std::string basis, measurementError;
        std::int64_t checkedAt = 0, measuredAt = 0;
        SoundcheckMeter::Reading level;
        // How long its rig took to be ready the last time it was recalled, from setlistGo to
        // the last processor loaded: -1 until it has been recalled. Whether the rig was warm
        // (preloaded) then, and whether the recall gave up waiting (the 15 s timeout).
        double loadSeconds = -1.0;
        bool loadPreloaded = false, loadTimedOut = false;
        std::int64_t loadedAt = 0;
    };
    void noteSongLoaded (const std::string& itemId, double seconds, bool preloaded, bool timedOut);
    std::map<std::string, SoundcheckEntry> soundcheckEntries;
    std::string soundcheckItemId;
    uint64_t soundcheckToken = 0;
    double soundcheckStartedMs = 0, soundcheckEmittedMs = 0;
    SoundcheckMeter::Reading soundcheckReading;
    void checkSetlistSoundcheck();
    void startSoundcheck (const std::string& itemId);
    void finishSoundcheck();
    void tickSoundcheck();
    std::string soundcheckCurrentItem() const;
    std::string soundcheckBlockedReason() const;
    cv::Value soundcheckPayload();
    void pumpSetlistPreloadQueue();
    void tickPendingSetlistRecall();
    void drainProcessorFailures();
    void tickAutomaticFailover();
    void beginFailoverAttempt (const std::string& targetId);
    void retryFailedProcessor (const std::string& targetId);
    bool rackProcessorsReady() const;
    std::unique_ptr<cr::Processor> takePreloadedProcessor (
        const std::string& targetId, const std::string& ceId, bool effect);
    cv::Value performancePayload() const;
    /** The Stage 7 block: the DAW surface, the restore report, the platform matrix, the
        hardware owner and the active-hosting evidence. */
    cv::Value productPayload() const;
    /** Everything about whether this install is healthy and what it did about it when it was
        not: safe startup and its suspects, and what this run actually refused. */
    cv::Value reliabilityPayload() const;
    /** The edition, the licence behind it, its seats, and what is gated. Never a nag: the
        panel reads this to say what somebody has, not to interrupt them. */
    cv::Value licencePayload();

    void savePerformance();
    void savePerformance (bool markShowChanged);
    /** Coalesces continuous mixer gestures before capturing and writing the complete rack. */
    void schedulePerformanceSave();
    /** Persists Hostage-only metadata using the already-captured plug-in blobs. Use for
        changes such as focus and MIDI zones that must never call into every VST. */
    void savePerformanceModel();
    /** Atomically writes one session document and reports a run of failures once. */
    std::atomic<int> rackEdits { 0 };
    bool writePerformanceDocument (const cv::Value& document);
    /** Keeps previous manifest revisions beside the session file: before an overwrite, the
        current file is copied into the revisions directory when the newest copy there is
        older than the snapshot interval, and the directory is pruned to a fixed count. A
        crash or a bad edit costs keystrokes, not the last good rig. */
    void maybeSnapshotRevision();
    bool saveScanPath (const std::string& path, bool add);

    fs::path catalogFile() const      { return options.dataDirectory / "plugin-catalog.json"; }
    fs::path performanceFile() const  { return options.dataDirectory / "session-performance.json"; }
    fs::path revisionsDirectory() const { return options.dataDirectory / "session-revisions"; }
    /** Checks every stored state blob against the digest saved with it and fills
        stateDigestMismatches. Reports; never repairs, and never deletes a blob. */
    void checkStateDigests();
    fs::path scanPathsFile() const    { return options.dataDirectory / "scan-paths.json"; }
    fs::path hostProjectFile() const  { return options.dataDirectory / "host-project.json"; }

    Options options;
    Box<PluginCatalog> catalog;
    // Guards `catalog` only: a scan mutates a copy on its own thread and swaps it in under
    // this lock, so controlling-thread commands never block behind a module's scan timeout.
    // The rack is controlling-thread-only and needs no lock (its audio-thread story lives in
    // the per-part processors' atomics).
    mutable std::mutex catalogLock;
    Box<InstrumentRackHost> rack;
    // The engine's hook in the rack. Kept because the MIDI clock is sent where the hook was last
    // told to send it: openClockOutput tells it again each time the clock output changes.
    std::shared_ptr<perf::EngineHook> engineHook;
    std::vector<std::string> userScanPaths;
    std::vector<std::string> editorTargetIds; // instrument/effect editors stacked in the docked pane
    std::vector<std::string> floatingEditorIds;   // parts whose editors float in their own windows
    bool sessionRestored = false;
    struct EditorVisit
    {
        std::string classId, blob, presetId, presetName;
        std::vector<float> values;
    };
    std::map<std::string,EditorVisit> editorVisits;
    void beginEditorVisit(const std::string& id);
    void finishEditorVisit(const std::string& id);
    HostEditHistory editHistory;
    bool restoringEditHistory = false;
    int historyPendingLoads = 0;
    // partId -> the generation of its instrument load still being constructed. While one is,
    // the part's live instrument is on its way out, so a preset picked meanwhile must not be
    // applied to it in place: it loads through the transaction and supersedes the first.
    std::map<std::string, int> instrumentLoadsInFlight;
    // part or effect id -> the newest load asked for it, numbered by a count that never starts
    // again. The rack's own ticket is kept with the live part, and loading a rack (an undo, a
    // show reopened) makes those parts afresh and their tickets start at 1 again: an older load
    // still being constructed could then hold the same ticket as a newer one, commit after it,
    // and put back its plug-in with no saved state. Only the load named here may commit.
    std::map<std::string, std::uint64_t> newestLoadAsked;
    std::uint64_t loadsAsked = 0;
    bool historyRestorationPending = false;
    std::vector<std::string> historyUnloadedParts;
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
    cv::Value hostProject;          // the Host Project manifest; loaded/minted on first ask
    bool hostProjectLoaded = false;
    Box<Library> library;                // the Stage 4 unified index; loaded on first ask
    Box<LibraryStore> libraryStore;      // where it is kept; the constructor makes it with options.libraryBusyTimeoutMs
    // The rendered previews that make browsing instant, and the ring that remembers what you
    // played so a preset can be auditioned with your own line rather than a middle C.
    std::unique_ptr<SnapshotStore> snapshots;
    /** What the snapshot cache is allowed to cost. Four hundred megabytes is roughly a
        twelve-thousand-preset library; past it, the least recently heard go first. */
    static constexpr std::int64_t snapshotBudgetBytes = 400ll * 1024 * 1024;
    RecentPlay recentPlay;
    std::string auditionPhraseMode { "recent" };   // "phrase" (the audition settings) | "recent"
    int auditionBars = 4;
    std::string auditioningRecordId, referencePlayback;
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
    std::map<std::string, std::array<float,3>> surfaceMeterPeaks;
    std::mutex surfaceMeterLock;
    surface::BrowseCursor browseCursor;
    const double freeRunEpoch = cb::counterMs() * 0.001;
    // What the browser is currently looking at. Every mutation re-emits THIS rather than an
    // empty query: favouriting a record must not silently drop you back to all 12,000 sounds
    // while the filter chips on screen still claim to be on.
    Box<LibraryQuery> libraryView;
    // How much of `libraryView` the browser has asked for so far (0 = all of it). An answer the
    // host sends on its own (a favourite toggled, a scan finished) re-sends that much from the
    // top, so the page does not lose the rows it had scrolled to.
    int libraryViewLimit = 0;
    std::vector<std::string> libraryPaths; // user-added .vstpreset folders, beside the standard roots

    // A folder of one plug-in's presets in a format only that plug-in reads (its own saved state
    // under a vendor extension). Indexed only after a test load showed the plug-in taking two
    // of its files as two different sounds, and taking the first again as the same one.
    struct StateFolder
    {
        std::string path, ceId, pluginName, extension;
        std::string status;    // "checking" | "ok" | "refused"
        std::string detail;
        int count = 0;
    };
    std::vector<StateFolder> stateFolders;
    int findStateFolder (const std::string& path) const;
    void saveStateFolders();
    void verifyStateFolder (const std::string& path);
    void indexStateFolder (int index, std::vector<LibraryRecord> records);

    // "When a rack asks for that sound and the plug-in is gone, I chose this one." Keyed by
    // substitutionKey(); the value is a library record id. Machine-local — see
    // substitutionsFile() for why it is not in the library.
    std::map<std::string, std::string> substitutions;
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
        std::string input,pattern,lane,mode,endpoint;
        int trainingNote = -1;
        std::vector<std::array<float,4>> examples;
        std::map<std::string,std::vector<std::array<float,4>>> classes;
        std::vector<cv::Value> hits;
        double start=0,end=0,leak=0;
        int bars=1;
    } beatbox;
    std::map<std::string, cv::Value> unsavedBeatboxProfiles;
    cv::Value beatboxProfile (const std::string& endpoint) const;
    std::string beatboxEndpoint (const RackPart&) const;
    void tickBeatbox();
    struct StepFxBase { float value; bool restore; std::set<int> clips; std::string ceId; };
    std::map<std::pair<std::string,std::string>,StepFxBase> stepFxBases;
    void releaseStepFx(int clip);
    std::string energySection;
    std::set<std::string> manualSectionEnergy;
    void endSectionEnergy();
    struct KitGrooveHit { std::string pattern, lane; double beat, transportBeat; int velocity; };
    std::deque<KitGrooveHit> kitGrooveHistory;
    struct KitProbe{std::string part,lane,pattern;double deadline=0;};
    KitProbe kitProbe;std::string kitProbeResult;
    std::string glideReport,glideReportPart;
    std::string grooveReport, grooveReportPattern;
    struct HeldBuildPad
    {
        std::string pattern, lane, mode, clip;
        int pad, velocity, rate, lastStep = -1;
        double nextBeat, startedMs, startBeat;
        std::set<int> erased;int repeatSlot=-1;
    };
    std::map<std::string,HeldBuildPad> heldBuildPads;
    void tickBuildPads();
    struct DrumRelease { std::string part; int channel, note; double due; std::string pattern; int choke; };
    std::vector<DrumRelease> drumReleases;
    std::set<int> presetAuditionHeldNotes;
    std::string presetAuditionPartId;
    double presetAuditionStartedMs = 0.0;
    bool presetAuditionPlaying = false;
    struct MorphSample
    {
        std::vector<ParameterReading> a, b;
    };
    std::map<std::string, MorphSample> morphSamples;   // partId → endpoints, sampled lazily
    std::map<std::string, std::string> morphRefusals; // partId → why the last ride could not
    std::map<std::string, double> morphRetryAtMs;     // partId → counterMs before which a refused sampling is not tried again
    struct SoundComparisonRuntime
    {
        bool active = false;
        std::string partId;
        std::vector<std::string> recordIds;
        int index = -1;
        std::vector<std::uint8_t> originalState;
        std::string originalPresetRecordId;
        std::string originalPresetName;
    } soundComparison;
    // Per-part MIDI-output failures ("port is gone"), reported in state until the next
    // successful open — the §18.7.7 missing-device diagnostic.
    std::map<std::string, std::string> hardwareMidiErrors, resolvedHardwareOutputs;
    std::map<std::string, std::string> pluginMidiErrors, resolvedPluginOutputs;
    std::map<std::string, std::set<std::tuple<std::string,int,int>>> deliveredTunings;
    std::map<std::string, std::string> microtuningErrors;

    // Stage 6: the compiled song's generation, and the scene launches waiting for the engine
    // to tell us they landed (so the non-audio half arrives at the same musical instant).
    int songGeneration = 0;
    int nextSceneToken = 1;
    std::map<int, std::string> pendingScenes;
    std::string currentSurfacePageId;
    std::string requestedSurfacePageId;
    bool requestedSurfacePageForSong = false;
    bool knobsFollow = true, followingSelection = false;
    std::string requestedSurfaceStagePage, surfaceChainPart, surfaceChainSlot;
    std::vector<std::vector<std::uint8_t>> virtualSurfaceInput;
    // Each part's loaded preset as last seen, so a change can show that preset's page.
    struct H2pGroups { std::string fingerprint, bank; std::vector<std::vector<std::string>> categories; };
    std::map<std::string, H2pGroups> surfaceH2pGroups;
    std::map<std::string, std::string> seenPartPresets;
    void followPresetPages();
    bool surfaceWanted = true;
    struct WarmSetlistProcessor
    {
        std::string ceId;
        bool effect = false;
        std::unique_ptr<cr::Processor> processor;
    };
    struct SetlistPreloadRig
    {
        std::string recordId, name, error, manifestJson;
        uint64_t generation = 0;
        int total = 0;
        int ready = 0;
        int failed = 0;
        std::map<std::string, WarmSetlistProcessor> processors;
    };
    struct SetlistPreloadJob
    {
        std::string recordId, targetId, ceId, descriptionXml, modulePath, name;
        uint64_t generation = 0;
        std::string stateBlobBase64;
        bool effect = false;
    };
    std::map<std::string, SetlistPreloadRig> setlistPreloads;
    std::deque<SetlistPreloadJob> setlistPreloadQueue;
    uint64_t preloadGeneration = 0;
    bool setlistPreloadBusy = false;
    bool setlistPreloadPumpActive = false;
    std::string consumingSetlistPreloadRecordId;
    struct PendingSetlistRecall
    {
        bool active = false;
        int index = -1;
        std::string itemId, sceneId, pageId, preparingRecord;
        double tempo = 0.0;
        double startedMs = 0.0;
        double loadStartedMs = 0.0;     // before the rack was applied: what a load time counts from
        bool preloaded = false;         // the song's rig was warm when it was recalled
    } pendingSetlistRecall;
    // The stage's clocks, in wall-clock milliseconds: when the set began (the first song of a
    // run) and when the current song did. Kept for the session only; a restart is a new set.
    std::int64_t setlistStartedAtMs = 0;
    std::int64_t setlistSongStartedAtMs = 0;
    // The scene whose state was applied last: what the stage calls "the scene you are in".
    std::string currentSceneId;
    struct FailoverRuntime
    {
        std::string targetId, ceId, name, error;
        bool effect = false;
        std::string state { "waiting" }; // waiting | loading | recovered | failed | bypassed
        int attempts = 0;
        double nextAttemptMs = 0.0;
        double recoveredAtMs = 0.0;
        // The most recent values observed by the controlling thread. The opaque state is still
        // authoritative, but many plug-ins do not serialize every automatable value promptly;
        // replaying this stable-ID overlay avoids jumping back to an older captured sound.
        std::map<std::string, float> parameterValues;
        // The editor that closed with the failed worker, reopened where it was once the
        // replacement loads; cleared when the user closes it in the meantime.
        EditorPlace editor = EditorPlace::none;
    };
    std::map<std::string, FailoverRuntime> failovers;
    struct SceneMorphTarget
    {
        std::string targetId, parameterId;
        float startValue = 0.0f;
        float endValue = 0.0f;
    };
    struct SceneMorphRuntime
    {
        bool active = false;
        bool followsTransport = false;
        std::string sceneId, name;
        double durationBeats = 0.0;
        double startPpq = 0.0;
        double lastPpq = -1.0;
        double elapsedBeats = 0.0;
        double startMs = 0.0;
        double durationMs = 0.0;
        float progress = 0.0f;
        int lastReportedBucket = -1;
        std::vector<SceneMorphTarget> targets;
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
    std::string rehearsalLoopId;
    std::string songCursorId;                // whose place songCursor is
    double songCursor = 0.0;                 // in bars: where play starts
    double songStoppedAt = -1.0;             // where continue picks it up; -1 when it was not stopped
    std::string songToStart;                 // plays as soon as its rack is up
    bool shownAtCursor = false;              // stopped in a song: the counter shows its place
    int chosenSection = -1;                  // to go to when this one ends; -1 the next in line
    bool sectionStays = false;
    std::string toldSongPlace;
    std::vector<std::string> toldPlayingClips;
    bool toldPlayhead = false;
    int playheadTicks = 0;
    double arrangementItemStartPpq = 0.0;
    double arrangementStopAtPpq = -1.0;
    std::string captureClipId, captureLaneId;
    std::map<std::string, bool> fillPedalStates;
    std::string lastRetrospectivePatternId, lastRetrospectiveClipId;
    int lastRetrospectiveNoteCount = 0;
    int lastRetrospectiveStepCount = 0;
    double lastRetrospectiveSeconds = 0.0;
    bool lastRetrospectiveTrimmed = false;
    bool midiLoopRecording = false;
    bool midiLoopOverdub = false;
    std::string midiLoopTargetClipId;
    std::int64_t midiLoopStartSample = 0;
    double midiLoopStartPhasePpq = 0.0;
    struct GesturePoint
    {
        std::int64_t samplePosition = 0;
        std::string targetId, parameterId, targetCeId, name;
        float value = 0.0f;
        bool held = false;
    };
    bool gestureRecording = false;
    bool gestureReplace = false;
    bool gestureTruncated = false;
    std::string gestureTargetClipId;
    std::string lastGestureClipId;
    std::int64_t gestureStartSample = 0;
    double gestureStartPhasePpq = 0.0;
    std::vector<GesturePoint> gesturePoints;
    static constexpr std::size_t maxGesturePoints = 8192;
    bool performanceRecording = false;
    Box<PerformanceTake> performanceRecordingTake;
    std::int64_t performanceRecordingStartSample = 0;
    std::uint64_t performanceRecordingGeneration = 0;
    std::int64_t performanceRecordingMidiCursor = 0;
    std::vector<perf::CapturedMidiEvent> performanceRecordingMidi;
    static constexpr std::size_t maxPerformanceMidiEvents = 500000;
    static constexpr int maxPerformanceActions = 100000;
    struct PerformanceReplayRuntime
    {
        enum class State { idle, restoring, playing };
        State state = State::idle;
        Box<PerformanceTake> take;
        std::vector<perf::CapturedMidiEvent> midi;
        std::size_t nextMidi = 0;
        int nextAction = 0;
        std::int64_t startSample = 0;
        double restoreStartedMs = 0.0;
        float progress = 0.0f;
        bool degraded = false;
        // How the start was restored: inPlace when every plug-in took its starting state where
        // it was running; otherwise the counts say how many were reused and how many reloaded.
        bool inPlace = false;
        int reusedPlugins = 0, reloadedPlugins = 0;
        // The editors open when the replay began: restoring the take's start by a rebuild
        // relaunches every worker, and they come back once the rack has loaded again.
        std::vector<std::pair<std::string, EditorPlace>> editors;
    } performanceReplay;
    bool performanceReplayDispatching = false;
    bool handlingCommand = false;
    // What the surface's encoders and step pads address; empty = the first lane of the first
    // pattern, so an unconfigured surface still does something sensible.
    std::string surfacePatternId, surfaceLaneId;
    bool lastReportedPlaying = false;
    bool offlineRender = false;
    int lastSelectedScene = -1;
    std::string instanceId { cb::uuid() };
    bool holdsHardwareSurface = false;
    std::int64_t lastHardwareHeartbeat = 0;
    std::int64_t lastHardwareHeartbeatConfirmed = 0;
    std::unique_ptr<ActiveHostingMarker> activeMarker;
    ActiveHostingMarker::Incident pendingActiveIncident;   // reported once, at the first state
    std::unique_ptr<SafeMode> safeMode;
    std::unique_ptr<SessionRecovery> recovery;
    std::unique_ptr<cl::LicenceStore> licence;
    /** Constructs the store on first need, because the public key lives in the Host Project
        and that manifest is itself loaded lazily. */
    void ensureLicence();
    /** How many parts currently hold a plug-in — what §26.2's free-tier limit counts. */
    int loadedPartCount() const;
    /** Anything whose saved state did not match the digest stored beside it, in words. */
    std::vector<std::string> stateDigestMismatches;
    /** Modules this run actually refused, with the reason, so the restore report can say what
        happened rather than reporting them as merely missing. Keyed by module path. */
    std::map<std::string, std::string> safeModeRefusals;
    // A claim is refreshed this often and considered abandoned after this long, so an
    // instance that crashed frees the surface without anyone having to clean up after it.
    static constexpr std::int64_t hardwareHeartbeatMs = 2000;
    static constexpr std::int64_t hardwareSendFenceMs = 6000;
    static constexpr std::int64_t hardwareClaimTimeoutMs = 8000;

    fs::path hardwareClaimDirectory() const
    {
        return options.hardwareClaimDirectory != fs::path() ? options.hardwareClaimDirectory
                                                              : options.dataDirectory;
    }
    fs::path hardwareOwnerFile() const { return hardwareClaimDirectory() / "hardware-owner.json"; }

    // -- bringing over a rig an earlier build kept elsewhere (Options::legacyDataDirectory) --
    fs::path legacyDecisionFile() const { return options.dataDirectory / "legacy-data.json"; }
    /** Whether the earlier folder holds anything worth bringing over. Read once, at start. */
    bool legacyDataWorthOffering() const;
    /** At start: copies the earlier folder's data in if the user asked for it last time. */
    void adoptLegacyDataIfAsked();
    void writeLegacyDecision (const std::string& decision, const std::vector<std::string>& failed);
    /** "none", "offered", "pending" (asked for, applied at the next start), "adopted" or
        "declined". */
    std::string legacyDataState() const;
    // -- shows (HostShow.h) ---------------------------------------------------------------
    // One show is current: its rig is the session, which saves after every change as it always
    // has. Whether a change also goes into the show's file is the user's choice
    // (showChangesSaved); kept apart, the show is what Back to the show returns to.
    struct ShowEntry
    {
        std::string name;          // the file's name without its extension
        std::string fileName;
        bool builtIn = false;
        std::int64_t savedAtMs = 0;
    };
    /** handleCommand's ten thousand lines, cut by group of commands when the service was ported
        (PORTING.md, "handleCommand's groups"). handleCommand keeps the preamble (stage lock,
        editor-only refusals, history and sequence guards) and asks each in the old order; each
        returns true when the command was its own, false to pass it on. */
    bool handleSurfaceCommands (const std::string& cmd, const cv::Value& payload);
    bool handleInputCommands (const std::string& cmd, const cv::Value& payload);
    bool handlePartCommands (const std::string& cmd, const cv::Value& payload);
    bool handlePartSettingsCommands (const std::string& cmd, const cv::Value& payload);
    bool handleParameterCommands (const std::string& cmd, const cv::Value& payload);
    bool handleModulationCommands (const std::string& cmd, const cv::Value& payload);
    bool handleRoutingCommands (const std::string& cmd, const cv::Value& payload);
    bool handleSongCommands (const std::string& cmd, const cv::Value& payload);
    void dropUnusedSongScenes (Performance& performance);

    // What was copied from a song, kept here whole: it can still be pasted after the original
    // was changed or cut, and in another song.
    struct CopiedBlock
    {
        perf::SongTrack track;           // where it stood: what it plays, and the name to find it by
        perf::Clip clip;
        perf::Pattern pattern;
    };
    struct CopiedSection
    {
        perf::ArrangementItem item;
        perf::Scene scene;
        std::vector<CopiedBlock> blocks;
    };
    std::vector<CopiedBlock> copiedBlocks;
    std::optional<CopiedSection> copiedSection;
    std::optional<CopiedBlock> copyOfBlock (const Performance& performance, const std::string& clipId) const;
    std::optional<CopiedSection> copyOfSection (const Performance& performance, const perf::ArrangementItem& item) const;
    bool handlePatternCommands (const std::string& cmd, const cv::Value& payload);
    bool handleSceneCommands (const std::string& cmd, const cv::Value& payload);
    bool handleRigCommands (const std::string& cmd, const cv::Value& payload);
    bool handleLibraryCommands (const std::string& cmd, const cv::Value& payload);
    bool handleModuleCommands (const std::string& cmd, const cv::Value& payload);
    void handleShowCommand (const std::string& cmd, const cv::Value& payload);
    fs::path userShowsDirectory() const { return options.dataDirectory / "shows"; }
    fs::path showStateFile() const      { return options.dataDirectory / "show-state.json"; }
    fs::path showFile (const std::string& fileName, bool builtIn) const;
    cv::Value buildShow (const std::string& name, bool includeStageNotes,
                         std::string* captureError = nullptr, const Performance* captured = nullptr);
    cb::Result writeShow (const fs::path& file, const std::string& name, bool includeStageNotes);
    bool saveCurrentShowAs (const std::string& name, const std::string& fileName, const Performance* captured = nullptr);
    bool openShow (const fs::path& file, const std::string& fileName, bool builtIn);
    bool openFirstBuiltInShow();
    void importShow (const fs::path& source);
    void importShowDocument (const std::string& document, const std::string& sourceName);
    void refreshShowList();
    void loadShowState();
    void saveShowState() const;
    void noteShowChanged();
    void tickShowSave();
    cv::Value showsPayload() const;
    cv::Value surfacePagesVar() const;
    void applySurfacePagesVar (const cv::Value& stored);
    fs::path gigDirectory() const;
    void refreshGigList();
    void handleGigCommand (const std::string& cmd, const cv::Value& payload);
    std::vector<cv::Value> gigList;
    std::string gigOwner, comparedGig;
    std::vector<std::string> gigChanges;
    std::vector<ShowEntry> showList;
    std::string currentShowName, currentShowFileName;
    bool currentShowBuiltIn = false;
    bool showChanged = false;           // the rig moved on since the show was opened or saved
    bool showChangesSaved = false;      // the setting: changes go into the show's file as they happen
    bool showTracking = false;          // from the end of the session restore: its own saves are not changes
    bool openingShow = false;           // nor are the saves an opening show makes
    std::optional<Box<RackShowCapture>> showCapture;
    std::future<void> showReader;
    uint64_t showRevision = 0, captureRevision = 0;
    unsigned showRetries = 0;
    std::string showBaseline, showSaveError;
    std::int64_t showSaveDueMs = 0;
    std::vector<std::string> showMissing;      // plug-ins the show opened last needs and this computer lacks

    // -- making players (PlayerCreator.h) -------------------------------------------------
    // The copying runs on a thread of its own (a hundred megabytes to a USB stick is not a
    // pause anybody should sit through with the window frozen); the result is collected on
    // the pump, like the library's.
    struct PlayerResult
    {
        bool done = false, ok = false;
        std::string name, folder, message;
        std::vector<std::string> notes;
    };
    void createPlayer (const cv::Value& payload);
    void startPlayerCreation (player::Request request);
    void tickPlayerCreation();
    cv::Value playersPayload() const;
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
        std::string name, folder, installer, message;
    };
    void buildHostProduct (const cv::Value& payload);
    void startProductBuild (product::Request request);
    void tickProductBuild();
    void emitBuildLine (const std::string& line, bool done, bool ok);
    fs::path innoCompiler() const;
    cv::Value creatorPayload();
    std::thread productThread;
    std::mutex productLock;
    std::vector<std::string> productLines;     // printed by the build thread, not yet sent; under the lock
    ProductResult productResult;        // written by the build thread, under the lock
    ProductResult lastProduct;          // the last one finished, for the page
    std::atomic<bool> productStop { false };   // the service is going: stop Inno Setup
    // Kills Inno Setup while the build thread is reading its output; set and cleared by that
    // thread, called by the destructor, all under productLock.
    std::function<void()> productKill;
    bool productBusy = false;
    bool creatorHasInstaller = false;   // Inno Setup and the script, looked at when the page asks
    bool creatorHasHelpers = false;     // the scanner and the worker, which every product needs

    /** The Creator licence (docs/design/hostage-creator-editor-player.md, step 5): a licence
        for the creator's own product id, verified against options.creatorPublicKey and kept in
        the data folder's creator/. Only asked for when a key is compiled in. */
    std::unique_ptr<cl::LicenceStore> creatorLicence;
    cl::LicenceStore& ensureCreatorLicence();
    bool creatorLicenceRequired() const { return ! options.creatorPublicKey.empty(); }

    std::string legacyDecision;        // as legacy-data.json says
    std::vector<std::string> legacyFailed;     // what the copy could not bring over
    bool legacyOffered = false;
    /** The package identity a saved state carries, so a project reopened elsewhere can say
        which product and revision wrote it (§18.9.4). */
    cv::Value packageIdentity() const;

    void emitScriptEvent (const std::string& event, const cv::Value& payload) const;
    /** The lane the surface currently addresses, or nullptr. */
    perf::Lane* surfaceLane();

    // The Stage 2 registry, per part with a live instrument: descriptors plus the RT-safe
    // change listener. Attached on every successful commit, dropped from the same rack hook
    // that hides the editor — the sync must stop listening before its processor dies.
    struct PartParameters
    {
        Box<ParameterInventory> inventory;
        std::optional<std::vector<ControlPage>> chainPages;
        std::map<std::string, std::pair<float,std::string>> chainText;
        double presetNameCheckDue = 0;
        std::unique_ptr<PartParameterSync> sync;
        std::map<std::string, float> lastKnownValues;
    };
    std::map<std::string, PartParameters> partParameters;
    // The target the page last asked getParameters for. A plug-in loads asynchronously (an
    // isolated worker reports its parameters only once it has started), so the page's request
    // often arrives first and is answered with the mixer rows alone; attachParameters answers
    // again for this target once the plug-in's own rows exist, after a load or a failover.
    std::string parametersShownFor;
    struct SwapTarget
    {
        std::string key, location, oldId;
        ControlBinding* binding = nullptr;
        ModulationRoute* route = nullptr;
    };
    struct SwapReview
    {
        std::string partId, oldClass, newClass, token;
        cv::Value view;
        double loadHistoryTime = -1;
    };
    std::map<std::string,SwapReview> swapReviews;
    std::vector<SwapTarget> swapTargets(const std::string& partId, const std::string& oldClass);
    void offerSwap(const std::string& partId,const std::string& oldClass,const std::string& oldName,
                   const ParameterInventory& oldInventory,double historyTime);
    void finishSwap(const cv::Value& payload);

    // Declared after the rack so destruction stops them first; stopAudio() in the destructor
    // detaches the callbacks before the graph they drive goes down.
    // Ported: deviceManager was the old AudioDeviceManager, which both listed devices and held
    // the open one; ca splits that into the system and the device it opened (audioDevice, new).
    // player was the old framework's player, the callback that ran the rack's graph.
    std::unique_ptr<ca::AudioSystem> deviceManager;
    std::unique_ptr<ca::AudioDevice> audioDevice;
    std::unique_ptr<ca::AudioCallback> player;
    Box<StandaloneOutputGate> deviceGate;      // was {player}: the .cpp's constructor passes *player
    Box<SilentRackClock> silentClock;
    std::mutex midiIngress;
    Box<cr::MidiInputHolds> inputHolds;
    void routePlayingMidi (const MidiSource*, const cm::MidiMessage&);
    void sendInputRelease (const cm::MidiMessage&);
    bool collectorReady=false;
    bool waitingForInterface=false;
    std::string expectedAudioType;
    Box<ca::AudioSetup> expectedAudioSetup;
    double lastAudioRetry=0;
    void pollAudioConnection();
    void rememberCurrentAudio();
    void resumeExpectedAudio();
    void admitExpectedAudio();
    bool matchesExpectedAudio() const;
    Box<AudioLoopbackProbe> loopbackProbe;
    std::optional<Box<ca::AudioSetup>> beforeProbe;
    std::string probeTimingKey;
    double probeRate = 0.0;
    double probeDeadline = 0.0;
    double roundTripMs = -1.0;
    std::string probeStatus;
    std::string audioTimingKey() const;
    std::map<std::string, double> measuredRoundTrips;
    void startLoopbackProbe();
    void finishLoopbackProbe (bool cancelled);

    /** Forwards incoming MIDI to noteMidiActivity beside the player's own callback — an
        observer, not a second consumer: nothing here reaches the graph. */
    // Ported: these two were MIDI input callbacks of the old framework; they are plain objects
    // now, called by whatever opens the inputs (cm::MidiSystem's OnMessage, with the port's
    // name and id as a MidiSource).
    struct MidiActivityObserver
    {
        explicit MidiActivityObserver (InstrumentHostService& ownerToUse) : owner (ownerToUse) {}
        void handleIncomingMidiMessage (const MidiSource* source, const cm::MidiMessage& message)
        {
            const auto name = source != nullptr ? source->getName() : std::string();
            const auto id = source != nullptr ? source->getIdentifier() : std::string();
            if (source != nullptr) owner.observeMidiEndpoint (id, name, message);
            owner.noteMidiActivity (name, message, cb::counterMs(), id);
        }
        InstrumentHostService& owner;
    };
    MidiActivityObserver midiObserver { *this };

    /** Stands between the MIDI inputs and the player, so a Mackie section being read as
        controls never also reaches the instruments as pitch bend and notes. Everything else
        passes straight through. */
    struct MidiPlayerGate
    {
        explicit MidiPlayerGate (InstrumentHostService& ownerToUse) : owner (ownerToUse) {}
        void handleIncomingMidiMessage (const MidiSource* source, const cm::MidiMessage& message)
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
    Box<practice::Session> practiceSession;
    fs::path practiceSettingsFile;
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
        std::int64_t messages = 0;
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
    std::map<std::string, MidiInputHealth> midiInputHealth;
    std::vector<std::string> dismissedMidiIssues;
    std::vector<std::string> lastPresentInputs;
    std::string midiHealthSignature;
    cv::Value midiHealthCache;
    double lastMidiHealthEvalMs = 0.0, lastMidiInputPollMs = 0.0, lastMidiHealthEmitMs = 0.0;
    void tickMidiHealth();
    /** The rack parts a keyboard message on this channel (and note, or -1 for any) reaches:
        enabled, fed by the keyboard rather than another part, zone admitting it. */
    std::vector<cv::Value> midiHealthPartsFor (int channel, int note) const;
    /** Forgets the held notes that reach `partId` (all of them when empty): a panic silenced
        them, and a row that outlives the silence is a false alarm. */
    void forgetHeldNotesFor (const std::string& partId);
    // -- parameter learn -------------------------------------------------------------------
    // The answer to a plug-in with five hundred parameters, which is a list nobody can search
    // and a name nobody knows. Arm a slot, then move the control in the plug-in's OWN window:
    // the parameter that moved is the one you meant, and it never had to be named.
    //
    // The events were already flowing — PartParameterSync has always reported every change,
    // because that is what drives the live readouts. All that was missing was remembering
    // which ones moved and why.
    std::string parameterLearnPageId, parameterLearnSlotId;
    /** Parameters CONspire itself wrote since the last drain. Excluded from "touched", because
        a list of what you just dragged in CONspire answers a question nobody asked — the point
        is what moved in the VENDOR's window. */
    std::map<ParameterAddress,float> parametersWrittenByUs;
    /** Live source positions are performance state, not document state. */
    std::map<std::string, float> modulationSourceValues;
    bool applyingModulation = false;
    std::map<std::string, MidiLfoRuntime> midiLfoRuntimes;
    std::map<std::string, int> midiLfoLastSentValue;
    std::map<std::string, double> midiLfoLastSentSeconds;
    double lastMidiLfoActivitySeconds = 0.0;
    std::map<std::string, EnvelopeRuntime> envelopeRuntimes;
    double lastEnvelopeActivitySeconds = 0.0;
    std::map<std::string, MsegRuntime> msegRuntimes;
    double lastMsegActivitySeconds = 0.0;
    std::map<std::string, RandomModulatorRuntime> randomModulatorRuntimes;
    double lastRandomModulatorActivitySeconds = 0.0;
    /** Most recently touched first, per target. Capped: this is a shortcut to the handful you
        were just working on, and a hundred of them is the list it exists to replace. */
    std::map<std::string, std::vector<std::string>> touchedParametersByTarget;
    static constexpr int maxTouchedParameters = 12;

    void emitParameterLearn (bool armed, const std::string& pageId, const std::string& slotId,
                             const std::string& parameterId);

    std::string midiActivityDevice, midiActivityText;
    std::string lastNoteDevice;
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
    std::int64_t midiActivitySeq = 0, midiActivityEmittedSeq = 0;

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
        std::string source;
    };
    static constexpr size_t maxPendingControls = 2048;
    std::map<std::string, std::bitset<2048>> controllerSwitches;
    std::vector<PendingCc> pendingCcs;

    // MIDI-learn armed target — controlling thread only, like every other piece of service
    // state. Empty page id = not armed.
    std::string midiLearnPageId, midiLearnSlotId;
    /** Gates the observer's note queue: true while learn is armed or any slot is bound to a
        note, false the rest of the time so ordinary playing costs the MIDI thread nothing. */
    std::atomic<bool> slotNotesWanted { false };
    void refreshSlotNoteListening();
    /** After a pad or the fader bank changes layer: re-listen, drop stale pickups, save, and
        tell the page. */
    void surfaceLayerChanged (const std::string& pageId);

    // -- the CTRL49's stage pages, remembered ----------------------------------------------
    // Off until asked for, and then on until asked otherwise — across sessions, in
    // surface-pages.json. They used to be forgotten at every launch, so a set rehearsed with
    // METERS and CUE on the keyboard opened the next evening without them. The browser is not
    // among them: it is a mode entered for a moment, and a keyboard that woke up as a browser
    // would have stopped doing what it was doing.
    fs::path surfacePagesFile() const { return options.dataDirectory / "surface-pages.json"; }
    void loadSurfacePages();
    bool saveSurfacePages() const;

    // -- the Mackie section ---------------------------------------------------------------
    std::atomic<bool> mackieSection { true };
    fs::path mackieSectionFile() const { return options.dataDirectory / "mackie-section.json"; }
    void loadMackieSection();
    bool saveMackieSection() const;
    // Decoded on the MIDI thread, applied on the controlling thread (drainMackieEvents), under
    // midiActivityLock. A fader sweep between drains is one entry with its latest position
    // and extremes, as a knob's is.
    struct PendingMackie
    {
        mackie::Event event;
        std::string sourceId;
        float minimum = 0.0f, maximum = 0.0f;
    };
    std::vector<PendingMackie> pendingMackie;
    void drainMackieEvents();
    /** The page the hardware is looking at: the one the surface broker last reported, else the
        first. Empty when there are no pages. */
    std::string hardwarePageId() const;
    struct SurfaceFaderPickup
    {
        std::string sourceId, pageId, slotId;
        Box<ControlBinding> binding;
        MidiPickup pickup;
    };
    std::array<SurfaceFaderPickup, 9> faderPickups; // eight channel strips and master

    // Last arp playhead step announced per part, so the drain only speaks on change.
    std::map<std::string, int> lastArpStepByPart;

    // Chord learn (the chorder's capture). Armed state lives on the controlling thread;
    // the observer only queues raw note on/offs — gated by the atomic so the audio path
    // pays nothing while nobody is learning.
    struct ChordLearn
    {
        bool setOnly = false;
        bool armed = false;
        std::string partId;
        std::string slotId;           // the Chords module learning; empty = the part's first
        int key = -1;                  // -1 until the target key was tapped
        std::vector<int> groupNotes;   // the notes of the group currently held
        int downCount = 0;
    };
    ChordLearn chordLearn;
    std::atomic<bool> chordLearnListening { false };
    struct PendingNoteEvent { int note = 0; bool on = false; };
    std::vector<PendingNoteEvent> pendingChordNotes;
    void drainChordLearn();
    /** The part whose Chords pads the surface plays: focused first. Empty when none. */
    std::string surfaceChordsPart() const;
    /** True when the pad's active layer has no binding and no learned MIDI of its own. */
    bool padIsFree (const std::string& pageId, int padIndex) const;
    std::map<std::string, std::string> lastChordsLiveByPart;
    // What each surface pad struck, so its release reaches the same chord pad even if the
    // bank or the focused part changed while it was held.
    std::array<std::pair<std::string, int>, 8> surfaceChordPadsHeld {};
    /** Edits one chord module's settings: the slot named, else the part's first Chords slot,
        else the part-level block. `edit` returns false to change nothing. */
    bool editChordModule (const std::string& partId, const std::string& slotId,
                          const std::function<bool (perf::MidiFxSettings&)>& edit);
    void emitChordLearn (bool armed, const std::string& stage, int key, int chordSize);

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
        std::string partId;
        std::vector<cm::MidiMessage> messages;   // controlling thread's copy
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
    std::vector<cm::MidiMessage> pendingPatchSysex;
    static constexpr int maxCapturedPatchMessages = 512;
    static constexpr int maxCapturedPatchBytes = 4 * 1024 * 1024;

    void drainHardwarePatchCapture();
    void emitHardwarePatchCapture (bool armed, const std::string& partId, int messages, int bytes);

    /** A send in flight. Sysex goes out paced rather than in one burst: an older synth's
        input buffer is small, and a bank dump pushed at once is a synth that hangs or drops
        the tail. One message per drain (~30Hz) is slower than any device needs and faster
        than anybody waits for. */
    struct HardwarePatchSend
    {
        std::string partId;
        std::vector<cm::MidiMessage> messages;
        size_t next = 0;
        int lastReportedPercent = -1;

        // The synth's handshake (SysexHandshake.h), resolved when the send was queued. With
        // one, a message that has gone out is not done until the synth acknowledges it, the
        // timeout passes, or it is refused; the next waits until then.
        Box<handshake::Rules> rules;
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
        std::string error;             // why the send stopped early; empty when it did not
        bool delivered = false;         // the last message reached an open sink
        bool converted = false;         // a dump made into the messages that load it (loadFormat)
    };
    std::deque<HardwarePatchSend> patchSends;
    /** Up when a send is waiting for an answer, so the MIDI thread hands system-exclusive to
        `pendingHandshakeReplies` only then. Written on the controlling thread. */
    std::atomic<bool> patchSendAwaitingReply { false };
    /** Written on the MIDI thread under midiActivityLock, drained by drainHardwarePatchSends.
        Capped like the capture: a chatty synth costs a bounded amount of memory. */
    std::vector<cm::MidiMessage> pendingHandshakeReplies;
    static constexpr int maxPendingHandshakeReplies = 64;
    double hardwareClockMs() const;
    void emitHardwarePatchSend (HardwarePatchSend& send, bool done, bool force);
    void queueHardwarePatchSend (const std::string& partId);
    void drainHardwarePatchSends();

    /** Splits a stored blob back into the messages it was made of. System-exclusive is
        self-delimiting (F0 … F7), so the concatenation is lossless and this is its inverse;
        anything outside a pair of delimiters is ignored rather than guessed at. */
    static std::vector<cm::MidiMessage> splitSysexBlob (const std::vector<std::uint8_t>& blob);
    void drainControllerEvents();
    struct PickupRuntime
    {
        Box<ControlBinding> binding;
        int cc = -1, channel = 0;
        MidiPickup pickup;
        int reportedDirection = 0;
        bool matches (const ControlSlot& slot) const;   // ported: body in the .cpp
    };
    std::map<std::pair<std::string, std::string>, PickupRuntime> midiPickups;
    float controlBindingPosition (const ControlBinding& binding);
    void refreshMidiPickups();
    void emitMidiLearn (bool armed, const std::string& pageId, const std::string& slotId,
                        int cc, int channel, int note = -1);
   #if defined (__linux__)
    static bool isCtrl49PlayingInput (const std::string& name);
    std::vector<std::string> openedCtrl49Inputs, disabledCtrl49Inputs;
   #endif
    bool audioRunning = false;

    // Cleared in the destructor so an asynchronous instantiate callback that outlives this
    // service returns without touching a corpse — the editor's bridge used the same pattern.
    std::shared_ptr<std::atomic<bool>> alive { std::make_shared<std::atomic<bool>> (true) };
    std::atomic<std::uint64_t> performanceSaveGeneration { 0 };
    std::atomic<bool> performanceSavePending { false };
    bool performanceWriteErrorReported = false;
    std::string openingRackComparison;
    cv::Value openingRackDocument;
    bool sessionWrittenThisRun = false;
    bool recoveryUsesCachedPlugInState = false;
    bool performanceBaselineKnown = false;
    bool performanceBaselineExisted = false;
    bool performanceSavesBlocked = false;
    std::string performanceBaselineText;
    fs::path performanceConflictCopy;

    using FolderSnapshot = std::map<std::string, std::string>;
    std::future<FolderSnapshot> folderObservation;
    std::optional<FolderSnapshot> previousFolders;
    std::vector<std::string> noticedModules;
    std::thread scanThread;
    std::thread libraryScanThread;
    bool checkedTyrellPresetLibrary = false;
    bool libraryScanBusy = false;
    bool libraryScanFinished = false;
    std::vector<cv::Value> libraryScanReport;
    // What the last update found on disk for plug-ins with no readable presets, by ceId: a
    // folder named after the plug-in, in a format it alone reads. Offered for a test load.
    std::map<std::string, cv::Value> presetCandidates;
    fs::path libraryScanReportFile() const { return options.dataDirectory / "library-scan-report.json"; }
    void refreshScanReportCounts();
    std::uint64_t libraryLoadSerial = 0;
    std::atomic<bool> scanBusy { false };
    std::atomic<bool> stopRequested { false };

    std::thread analysisThread;
    std::atomic<bool> analysisBusy { false };
    std::atomic<bool> analysisStopRequested { false };

    InstrumentHostService (const InstrumentHostService&) = delete;
    InstrumentHostService& operator= (const InstrumentHostService&) = delete;

    // == Additions by the eight range ports ==========================================================
    // Each range adds the declarations it finds missing under its own marker, and nowhere else, so
    // eight ports can add at once and merge cleanly.

    // -- range 1 additions (HostService_1.cpp) --
    // (none yet: range 1)

    // -- range 2 additions (HostService_2.cpp) --
    // (none yet: range 2)

    // -- range 3 additions (HostService_3.cpp) --
    // (none yet: range 3)

    // -- range 4 additions (HostService_4.cpp) --
    // Ported: the old device manager did three jobs ca and cm split. It ran any number of audio
    // callbacks on the open device side by side, their outputs summed (the gate, and the line
    // check, input learn and loopback probes beside it): ca runs one callback per device, so the
    // device runs audioCallbacks and that runs the rest. It opened, listed and switched devices
    // by name: the helpers below do that over deviceManager (the ca::AudioSystem, made on first
    // use) and audioDevice. And it held the MIDI inputs, each enabled one feeding playerGate and
    // midiObserver: midiSystem and enabledMidiInputs now. A MIDI port's identifier is its live
    // handle (cm::LivePort::handle), its name the port's display name.
    struct AudioCallbackList;                              // HostService_4.cpp
    std::shared_ptr<AudioCallbackList> audioCallbacks;     // shared: the open device keeps it alive
    void addAudioCallback (ca::AudioCallback* callback);
    void removeAudioCallback (ca::AudioCallback* callback);
    ca::AudioSystem* audioSystem();                        // deviceManager, made on first use
    std::string currentAudioDeviceType() const;            // the system's name, or empty
    ca::AudioSetup currentAudioSetup() const;              // the open device's, or empty
    ca::AudioDevice* currentAudioDevice() const;           // the open device, or null
    std::string currentAudioDeviceName() const;            // what the old device's getName() said
    int deviceInputChannelCount() const;                   // the open device's channels, active or not
    int deviceOutputChannelCount() const;
    /** Closes the open device and opens `setup`, running audioCallbacks. Empty, or why not. */
    std::string setAudioDeviceSetup (const ca::AudioSetup& setup);
    /** Starts the open device again after a stop(), running audioCallbacks as before. */
    /** Starts the open device on the whole callback list. Returns why it could not, or nothing. */
    std::string startAudioDevice();
    /** Stops and closes the open device; the callbacks are told they stopped. */
    void closeAudioDevice();
    std::unique_ptr<cm::MidiSystem> midiSystem;
    std::map<std::string, std::unique_ptr<cm::MidiSystem::Input>> enabledMidiInputs;   // by identifier
    cm::MidiSystem* midiDevices();                         // midiSystem, opened on first use; may be null
    std::vector<MidiSource> availableMidiInputs();         // what MidiInput::getAvailableDevices() was
    bool isMidiInputDeviceEnabled (const std::string& identifier) const;
    void setMidiInputDeviceEnabled (const std::string& identifier, bool enabled);

    // -- range 5 additions (HostService_5.cpp) --
    // (none yet: range 5)

    // -- range 6 additions (HostService_6.cpp) --
    // (none yet: range 6)

    // -- range 7 additions (HostService_7.cpp) --
    // (none yet: range 7)

    // -- range 8 additions (HostService_8.cpp) --
    // (none yet: range 8)
};

} // namespace conspire::host
