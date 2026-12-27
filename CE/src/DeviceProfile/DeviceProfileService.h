#pragma once

#include "DeviceProfileEngine.h"
#include "MidiCiSession.h"
#include "Osc/OscService.h"
#include "SimulatedDevice.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace conspire::device
{
class DeviceProfileService final : private juce::Timer,
                                   private juce::MidiInputCallback
{
public:
    using EventCallback = std::function<void (const juce::String&, const juce::var&)>;

    struct RackPort
    {
        juce::MidiDeviceInfo output, input;
        std::function<bool (const juce::MidiMessage&)> send;
    };
    /** Every profile in the profile folders: the editor's, which offers them all. With a port,
        a rack panel's service, bound to that one pair of MIDI endpoints. */
    explicit DeviceProfileService (std::optional<RackPort> port = {});
    void receiveRackMidi (const juce::MidiMessage&);

    /** Only the profiles a panel names (profileIdsNamedIn), the two every service may fall back to
        (test-cc-synth, generic-cc-dpd), and any other asked for by id later: a player's, exported or
        standalone. The library is some 400 MB of JSON, and loading all of it took a GAIA plug-in
        instance ten seconds to create, past clap-validator's 45 on CI. A document that is not an
        object names nothing to go by, and gets every profile. */
    explicit DeviceProfileService (const juce::var& panelDocument);

    ~DeviceProfileService() override;

    /** Every `profileId` value anywhere in a panel document (its requiredProfiles, its device
        session's role mappings, a binding's), once each, in the order first met. The exporter copies
        the same profiles beside a plug-in (tools/scripts/export-panel-template.mjs). */
    static juce::StringArray profileIdsNamedIn (const juce::var& panelDocument);

    juce::var listProfiles();
    juce::var loadProfileFromFile (const juce::File& file);

    /** Profiles made in the editor (File → New Device Profile, saved from the Designer) have no file
        until their first save, which puts one in this folder, named by the profile's id; they are
        read from here with the bundled ones from then on. */
    static juce::File defaultUserProfilesFolder();
    juce::var getProfileSource (const juce::var& payload);
    juce::var validateProfileSource (const juce::var& payload);
    juce::var saveProfileSource (const juce::var& payload);
    juce::var listProfileParameters (const juce::var& payload);
    juce::var getProfileParameterDetail (const juce::var& payload);
    juce::var saveProfileParameterDetail (const juce::var& payload);
    juce::var listMidiDestinations() const;
    juce::var listMidiInputs() const;
    juce::var setDeviceRoleMapping (const juce::var& payload);
    // Serialize / restore the role→{profile, MIDI port} mappings for plugin-state persistence so a
    // reloaded DAW project reconnects to the hardware without reopening the editor window.
    juce::var exportRoleMappings() const;
    void importRoleMappings (const juce::var& data);
    juce::var getTransportCapabilities() const;
    juce::var getSessionState() const;
    juce::var overrideDeviceIdentityMismatch (const juce::var& payload);
    juce::var startDeviceSync (const juce::var& payload);
    juce::var getPendingDeviceRequests() const;
    juce::var startPresetListScan (const juce::var& payload);
    juce::var cancelPresetListScan (const juce::var& payload);
    juce::var getPresetListScans() const;
    juce::var startBulkDumpSend (const juce::var& payload);
    juce::var cancelBulkDumpSend (const juce::var& payload);
    juce::var getBulkDumpSends() const;
    juce::var compileParameterMessage (const juce::var& payload, bool updateState);
    juce::var compileRawMidiAction (const juce::var& payload, bool appendToMonitor);
    /**
     * Recall a preset by slot, through the profile's own recall action.
     *
     * The engine compiles it (DeviceProfileEngine::compilePresetRecall); this sends it and reports
     * it, exactly as compileRawMidiAction does for a hand-written message. Payload:
     * { requestId, deviceRole, slot, dryRun }.
     */
    juce::var compilePresetRecallAction (const juce::var& payload, bool appendToMonitor);

    /** The engine backing a role, for a caller that needs to read the profile rather than send. */
    DeviceProfileEngine* engineForRole (const juce::String& deviceRole)
    {
        return resolveEngine ({}, deviceRole.isNotEmpty() ? deviceRole : juce::String ("mainSynth"));
    }
    juce::var ingestIncomingMidiMessage (const juce::var& payload);
    juce::var startMidiCiDiscovery (const juce::var& payload);
    juce::var setMidiCiProfile (const juce::var& payload);
    /** ce.ci (docs/design/ce-ci-module.md): one script command. Answers at once with { ok, token },
        or { ok = false, error }, or, for the commands that need no device, the answer itself
        (devices, profiles without a token, unsubscribe, setProfile). What a device says comes later
        as a "ciReply" device event, { token, final, result }; a device that answers, leaves or turns
        a profile on or off is raised as "ciDiscovered", "ciDeviceRemoved" or "ciProfileChanged".
        payload: { op, role, muid, resource, body, opts, token, id, on, channel, timeoutMs }; a
        caller that names `token` gets its replies under it (the panel view's own ids). */
    juce::var ciCommand (const juce::var& payload);
    /** ce.osc (docs/design/ce-osc-module.md): one command for the panel's OSC transport
        (Osc/OscService.h), made on first use, since nothing opens until asked. A message that arrives
        is raised as an "oscMessage" device event. */
    juce::var oscCommand (const juce::var& payload);
    /** How to ask the user a yes-or-no question about the network, set by whoever has a window to
        ask in (the editor, the player, the plug-in). Unset: nobody to ask, and the answer is no. */
    std::function<void (const juce::String& question, std::function<void (bool yes)> answer)> askAboutNetwork;
    /** Tests stand in for the MIDI output: a role's raw MIDI (MIDI-CI) goes here instead of a port. */
    std::function<void (const juce::String& role, const juce::MidiMessage&)> rawMidiTapForTesting;
    juce::var parseDumpMessage (const juce::var& payload, bool updateState);
    juce::var runProfileTests (const juce::var& payload);
    juce::var getRuntimeState() const;
    juce::var getMonitorEvents() const;
    /** Send the UI the monitor events it has not been sent: midiMonitorEvents, { events, full: false }.
        Coalesced to 20 a second, and what is new is worked out when it is sent, so nothing a
        coalesced call held back is lost. Every caller goes through here; the payload of an
        emitDeviceEvent ("midiMonitorEvents", ...) is not used. */
    void publishMonitorEvents();
    /** The whole log, for a page that has just opened: { events, full: true }. What it holds is
        not sent again by publishMonitorEvents. */
    juce::var takeMonitorSnapshot();
    /** Forget the monitor log. The engine owns it, so clearing only the UI's copy does nothing. */
    void clearMonitorEvents();
    juce::var getDiagnostics() const;
    void setEventCallback (EventCallback callback);
    bool hasEventCallback() const { return static_cast<bool> (eventCallback); }

private:
    const std::optional<RackPort> rackPort;
    struct LoadedProfile
    {
        juce::File file;
        juce::Time lastModificationTime;
        // Shared with every other service in the process that loaded the same file, unchanged
        // (loadProfileFile): an engine only answers questions once loaded, and never loads again.
        std::shared_ptr<DeviceProfileEngine> engine;
    };

    struct MidiDestination
    {
        juce::String type = "previewOnly";
        juce::String id = "previewOnly";
        juce::String name = "Preview Only";
    };

    struct MidiInputEndpoint
    {
        juce::String type = "none";
        juce::String id = "none";
        juce::String name = "No MIDI Input";
    };

    struct RoleMapping
    {
        juce::String profileId;
        MidiDestination destination;
        MidiInputEndpoint input;
        juce::String syncDirection = "pull";
        juce::String sessionState = "preview";
        juce::String sessionMessage = "Preview only";
        juce::String identityStatus = "unknown";
        juce::String identityMessage;
        double lastInboundAtMs = 0.0;
        double lastReadyAtMs = 0.0;
        double lastIdentityAtMs = 0.0;
    };

    struct QueuedTransaction
    {
        juce::String deviceRole;
        MidiTransaction transaction;
        double dueTimeMs = 0.0;
        int nextMessageIndex = 0;
    };

    struct PendingDeviceRequest
    {
        juce::String correlationId;
        juce::String deviceRole;
        juce::String profileId;
        juce::String requestId;
        juce::String expectedResponseKind = "dump";
        juce::String expectedDumpId;
        juce::String nextRequestId;
        juce::String continueRequestId;
        juce::String sentHex;
        juce::String purpose;
        juce::String scanId;
        double createdAtMs = 0.0;
        double timeoutAtMs = 0.0;
        // What was sent and how long each try waits, so a request whose reply did not come can be
        // sent again (processPendingRequestTimeouts) rather than only counting its retries.
        MidiTransaction transaction;
        int timeoutMs = 0;
        int retriesRemaining = 0;
        int continuationCount = 0;
        bool continueSent = false;
        int slot = -1;
    };

    struct PresetScanEntry
    {
        int slot = -1;
        juce::String requestId;
        juce::String requestHex;
        juce::String status = "queued";
        juce::String name;
        juce::String error;
        juce::String dumpId;
        juce::var dumpCollection;
    };

    struct PresetScanJob
    {
        juce::String scanId;
        juce::String deviceRole;
        juce::String profileId;
        juce::String requestId;
        juce::String slotVariable = "slot";
        juce::String status = "running";
        int total = 0;
        int completed = 0;
        int failed = 0;
        bool cancelled = false;
        std::map<int, PresetScanEntry> entries;
    };

    struct BulkSendChunk
    {
        int index = 0;
        int offset = 0;
        juce::Array<int> bytes;
        juce::String status = "queued";
        juce::String error;
        double dueTimeMs = 0.0;
        double sentAtMs = 0.0;
    };

    struct BulkSendJob
    {
        juce::String bulkSendId;
        juce::String deviceRole;
        juce::String profileId;
        juce::String label;
        juce::String status = "running";
        juce::String error;
        juce::String messageType = "sysex";
        int totalBytes = 0;
        int sentBytes = 0;
        int chunkSizeBytes = 256;
        int chunkDelayMs = 50;
        int totalChunks = 0;
        int sentChunks = 0;
        int failedChunks = 0;
        bool cancelled = false;
        bool dryRun = true;
        juce::String expectedCollectionId;
        juce::String verificationStatus = "none";
        juce::String ackStatus = "none";
        juce::String ackHex;
        juce::String nakHex;
        int retriesRemaining = 0;
        int retryCount = 0;
        juce::var dumpCollection;
        std::vector<BulkSendChunk> chunks;
    };

    struct SysexAssembly
    {
        juce::Array<int> bytes;
        double startedAtMs = 0.0;
        double updatedAtMs = 0.0;
        int chunks = 0;
    };

    struct DumpCollectionState
    {
        juce::String deviceRole;
        juce::String profileId;
        juce::String collectionId;
        juce::StringArray hexMessages;
        juce::StringArray dumpIds;   // beside hexMessages: which dump each one parsed as
        juce::var latestResult;
        double updatedAtMs = 0.0;
    };

    std::map<juce::String, LoadedProfile> profiles;
    std::map<juce::String, RoleMapping> roleMappings;
    std::map<juce::String, std::unique_ptr<juce::MidiOutput>> midiOutputs;
    std::map<juce::String, std::unique_ptr<juce::MidiInput>> midiInputsByRole;
    std::map<juce::String, double> lastSentAtMs;
    std::deque<QueuedTransaction> queuedTransactions;
    std::map<juce::String, PendingDeviceRequest> pendingDeviceRequests;
    std::map<juce::String, PresetScanJob> presetScanJobs;
    std::map<juce::String, BulkSendJob> bulkSendJobs;
    std::map<juce::String, SysexAssembly> sysexAssemblies;
    std::map<juce::String, DumpCollectionState> dumpCollections;
    std::map<juce::String, std::map<juce::String, juce::var>> runtimeState;
    juce::Array<juce::var> monitorEvents;
    juce::int64 monitorEventSequence = 0;
    juce::int64 lastPublishedMonitorEventId = 0;   // the newest event the UI has been sent
    juce::var takeNewMonitorEvents();
    double lastMonitorEmitMs = -1000.0;
    bool monitorEmitPending = false;
    double lastInboundHeavyEmitMs = 0.0;  // throttles per-incoming heavy bridge emits (CC streams)
    double lastProfileScanMs = 0.0;       // throttles the profile directory rescan (see loadInternalTestProfiles)
    std::map<juce::String, juce::Time> refusedProfiles;  // path -> mtime of the copy we already refused
    // A player's service reads only these profiles' files (a file is named by its profile's id);
    // the editor's reads them all. See the panel-document constructor.
    bool limitedToProfiles = false;
    juce::StringArray wantedProfileIds;
    EventCallback eventCallback;
    mutable juce::CriticalSection midiInputLock;

    // MIDI that never leaves the process (DeviceProfileServiceLoopback.cpp): the internal cables, and
    // the simulated device each role can send to. What either delivers is queued and handed to
    // ingestIncomingMidiBytes from the timer, never during the send — a reply that arrived inside
    // the send would land before the request it answers had been registered as waiting.
    struct LoopbackDelivery
    {
        juce::String deviceRole;
        juce::Array<int> bytes;
        double dueTimeMs = 0.0;
        juce::String origin;
    };
    struct RoleSimulator
    {
        juce::String profileId;
        std::unique_ptr<SimulatedDevice> device;
    };
    std::deque<LoopbackDelivery> loopbackDeliveries;
    std::map<juce::String, RoleSimulator> simulatorsByRole;
    static constexpr int internalCableCount = 4;
    static constexpr double simulatedReplyIntervalMs = 20.0;   // the SH-201's own pace between packets
    static bool isWithinProcess (const juce::String& endpointType);
    static void addWithinProcessDestinations (juce::Array<juce::var>& destinations);
    static void addWithinProcessInputs (juce::Array<juce::var>& inputs);
    void sendWithinProcess (const juce::String& deviceRole, const MidiDestination& destination, const juce::Array<int>& bytes);
    SimulatedDevice* simulatorForRole (const juce::String& deviceRole);
    void processLoopbackDeliveries (bool deliverAll = false);

    // MIDI-CI live discovery (MIDI 2.0 plan, phase M1). The session is driven entirely on the message
    // thread: pumped from timerCallback, fed incoming SysEx from processIncomingMidiMessage.
    juce::String midiCiRole;
    double midiCiDeadlineMs = 0.0;
    bool midiCiActive = false;
    std::set<uint32_t> midiCiReported; // muids already emitted as midiCiDiscovered

    // ce.ci: one session per role, kept while the service lives, so replies, later reads and
    // subscriptions are heard at any time, and the app keeps one MUID (ciSessionFor).
    std::map<juce::String, std::unique_ptr<MidiCiSession>> ciSessions;
    std::unique_ptr<conspire::osc::OscService> oscTransport;   // made on the first ce.osc command
    struct CiDiscovery { juce::var token; juce::String role; double deadline = 0.0; };
    std::vector<CiDiscovery> ciDiscoveries;
    std::map<juce::String, std::pair<juce::String, int>> ciSubscriptions;   // token -> (role, session id)
    int ciNextToken = 1;
    MidiCiSession* ciSessionFor (const juce::String& role, bool create);
    juce::var ciDescribe (const juce::String& role, uint32_t muid);
    juce::String ciRoleOf (uint32_t muid) const;
    void ciReply (const juce::var& token, bool final, const juce::var& result);
    void pollCiSessions();

    // `force` skips the rescan throttle, for the cold paths that must see a profile written a moment
    // ago (the profile list behind the settings dropdown, and validating a newly chosen profile id).
    void loadInternalTestProfiles (bool force = false);
    // Where profiles made in the editor live (defaultUserProfilesFolder, public). A member so the
    // tests can point it at a folder of their own.
    juce::File userProfilesFolder = defaultUserProfilesFolder();
    bool isLoadedProfileCurrent (const juce::File& file) const;
    bool loadProfileFile (const juce::File& file, juce::String& error);
    void startUp();
    bool wantsProfileFile (const juce::File& file) const;
    /** A limited service adds an id it is asked for; true when it was not wanted before. */
    bool wantProfile (const juce::String& profileId);
    DeviceProfileEngine* resolveEngine (const juce::String& profileId, const juce::String& deviceRole);
    juce::String resolveProfileId (const juce::String& profileId, const juce::String& deviceRole) const;
    MidiDestination resolveDestination (const juce::String& deviceRole) const;
    juce::String resolveRoleForMidiInput (const juce::MidiInput* source) const;
    void updateRoleSessionState (const juce::String& role, const juce::String& state, const juce::String& message);
    void updateRoleIdentityState (const juce::String& role, const IdentityMatchResult& result);
    void syncMidiInputForRole (const juce::String& role);
    juce::var pushRuntimeStateToDevice (const juce::String& correlationId,
                                        const juce::String& deviceRole,
                                        const juce::String& profileId,
                                        const juce::var& values,
                                        bool dryRun);
    bool sendTransactionNow (const juce::String& deviceRole,
                             const MidiTransaction& transaction,
                             juce::String& error,
                             juce::String* status = nullptr,
                             int startMessageIndex = 0);
    juce::String sendOrQueueTransaction (const juce::String& deviceRole, const MidiTransaction& transaction);
    void addPendingDeviceRequest (const PendingDeviceRequest& request);
    // Two instances on one MIDI input both hear every reply; a reply to a request the other one made
    // is the other one's (processIncomingMidiMessage). awaitsReply: whether one of this service's
    // pending requests on that input is answered by `hex`. wasAnsweredWith: whether this service
    // took `hex` on that input as the answer to one in the last answeredReplyGraceMs — the other
    // instance may handle the same message after it.
    bool awaitsReply (const juce::String& inputId, const juce::String& hex);
    bool wasAnsweredWith (const juce::String& inputId, const juce::String& hex) const;
    bool replyBelongsToAnotherInstance (const juce::String& role, const juce::String& hex);
    struct AnsweredReply { juce::String inputId, fingerprint; double atMs = 0.0; };
    static constexpr double answeredReplyGraceMs = 3000.0;
    std::vector<AnsweredReply> answeredReplies;
    // …and in another process: each service publishes what it waits for and what it was just
    // answered with, on hardware inputs, as a file in pendingRequestsDirectory(), and reads the
    // other processes' before applying a reply.
    static juce::File pendingRequestsDirectory();
    void publishPendingRequests();
    bool anotherProcessAwaitsReply (const juce::String& inputId, const juce::String& hex);
    juce::File publishedRequestsFile;   // this service's, named on first use
    juce::String publishedRequests;     // what is in it, as a signature; empty when there is no file
    friend struct DeviceProfileServiceTestAccess;
    bool resolvePendingRequestsForIdentity (const juce::String& deviceRole,
                                            const juce::String& profileId,
                                            const IdentityMatchResult& result);
    void resolvePendingRequestsForDump (const juce::String& deviceRole,
                                        const juce::String& profileId,
                                        const DumpParseResult& result);
    void resolvePendingRequestsForDumpCollection (const juce::String& deviceRole,
                                                  const juce::String& profileId,
                                                  const DumpCollectionResult& result);
    static bool waitsForCollection (const PendingDeviceRequest& request,
                                    const juce::String& collectionId,
                                    const juce::var& collectedMessages);
    void startNextStartupRequest (const PendingDeviceRequest& request);
    void updatePresetScanForResolvedDump (const PendingDeviceRequest& request,
                                          const DumpParseResult& result);
    void updatePresetScanForResolvedDumpCollection (const PendingDeviceRequest& request,
                                                    const DumpCollectionResult& result);
    void updatePresetScanForDumpCollectionProgress (const PendingDeviceRequest& request,
                                                    const DumpCollectionResult& result);
    void updatePresetScanForTimeout (const PendingDeviceRequest& request);
    void refreshPresetScanJob (PresetScanJob& job);
    juce::var updateDumpCollectionForParsedDump (const juce::String& deviceRole,
                                                 const juce::String& profileId,
                                                 const juce::String& hex,
                                                 const DumpParseResult& result);
    void processBulkSendJobs();
    void refreshBulkSendJob (BulkSendJob& job);
    bool hasRunningBulkSendJobs() const;
    void updateBulkSendJobsForDumpCollection (const juce::String& deviceRole,
                                              const juce::String& profileId,
                                              const DumpCollectionResult& result);
    bool updateBulkSendJobsForProtocolReply (const juce::String& deviceRole,
                                             const juce::String& hex);
    void processPendingRequestTimeouts();
    void processSysexAssemblyTimeouts();
    void timerCallback() override;
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;
    juce::var ingestIncomingMidiBytes (const juce::String& deviceRole,
                                       const juce::Array<int>& bytes,
                                       const juce::String& messageType,
                                       double timestampSeconds,
                                       const juce::String& origin = "hardwareInput");
    void processIncomingMidiMessage (const juce::String& deviceRole,
                                     const juce::String& hex,
                                     const juce::String& messageType,
                                     double timestampSeconds,
                                     const juce::String& origin);
    void emitDeviceEvent (const juce::String& eventName, const juce::var& payload);
    void sendRawMidiToRole (const juce::String& deviceRole, const juce::MidiMessage& message);
    void pollMidiCiDiscovery();

    static juce::var transactionToVar (const MidiTransaction& transaction);
    static juce::var midiDestinationToVar (const MidiDestination& destination);
    static juce::var midiInputToVar (const MidiInputEndpoint& input);
    static juce::var pendingDeviceRequestToVar (const PendingDeviceRequest& request);
    static juce::var identityMatchResultToVar (const juce::String& profileId,
                                               const juce::String& deviceRole,
                                               const IdentityMatchResult& result);
    static juce::var presetScanJobToVar (const PresetScanJob& job);
    static juce::var bulkSendJobToVar (const BulkSendJob& job);
    static juce::Array<int> presetScanSlotsFromVar (const juce::var& slotsValue);
    static juce::String sessionStateForMapping (const RoleMapping& mapping);
    static juce::String normalizeSyncDirection (const juce::String& value);
    static juce::var dumpParseResultToVar (const juce::String& requestId,
                                           const juce::String& profileId,
                                           const juce::String& deviceRole,
                                           const DumpParseResult& result);
    static juce::var dumpCollectionResultToVar (const juce::String& requestId,
                                                const juce::String& profileId,
                                                const juce::String& deviceRole,
                                                const DumpCollectionResult& result);
    static juce::var testResultsToVar (const juce::String& profileId, const juce::Array<ProfileTestResult>& results);
    static juce::var validationMessagesToVar (const juce::Array<ValidationMessage>& messages);
    static juce::var errorResponse (const juce::String& requestId, const juce::String& error);
    static juce::String validationLevelToString (ValidationMessage::Level level);
    static bool parseRawMidiHex (const juce::String& hex, juce::Array<int>& bytes, juce::String& error);
    static bool parseMidiHexBytes (const juce::String& hex, juce::Array<int>& bytes, juce::String& error);
    void appendMonitorEvent (const juce::String& direction,
                             const juce::String& deviceRole,
                             const juce::String& messageType,
                             const juce::String& semantic,
                             const juce::String& hex,
                             const juce::String& status);

    JUCE_DECLARE_WEAK_REFERENCEABLE (DeviceProfileService)
};
}
