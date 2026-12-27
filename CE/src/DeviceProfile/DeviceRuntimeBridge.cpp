#include "DeviceRuntimeBridge.h"
#include "DeviceProfileService.h"

namespace conspire::device
{
juce::WebBrowserComponent::Options withDeviceRuntimeEvents (
    juce::WebBrowserComponent::Options options,
    DeviceProfileService& service,
    DeviceEmitFn emit)
{
    // Weak, not a raw pointer: the request is POSTED, and the service can be gone by the time it
    // runs. A standalone Player owns its service and a plug-in's processor owns the other, and
    // closing either one with a request still queued used to run the handler on freed memory
    // (release audit X-02). The weak reference is read and cleared on the message thread, which
    // is where both the post runs and the service is destroyed.
    juce::WeakReference<DeviceProfileService> weak (&service);

    // Run a handler on the message thread, then emit. Mirrors the editor bridge's
    // callAsync pattern so service access stays on a single thread.
    auto on = [weak, emit] (auto handler)
    {
        return [weak, emit, handler] (const juce::var& payload)
        {
            juce::MessageManager::callAsync ([weak, emit, handler, payload]()
            {
                if (auto* svc = weak.get())
                    handler (*svc, emit, payload);
            });
        };
    };

    using S = DeviceProfileService;
    using E = const DeviceEmitFn&;

    return options
        .withEventListener ("listDeviceProfiles", on ([] (S& s, E e, const juce::var&)
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("profiles", s.listProfiles());
            e ("deviceProfilesListed", juce::var (obj));
        }))
        .withEventListener ("setDeviceRoleMapping", on ([] (S& s, E e, const juce::var& p)
        {
            e ("deviceRoleMappingSet", s.setDeviceRoleMapping (p));
            e ("deviceSessionState", s.getSessionState());
            e ("deviceTransportCapabilities", s.getTransportCapabilities());
            e ("deviceDiagnostics", s.getDiagnostics());
        }))
        .withEventListener ("listProfileParameters", on ([] (S& s, E e, const juce::var& p)
        {
            e ("profileParametersListed", s.listProfileParameters (p));
        }))
        .withEventListener ("getProfileParameterDetail", on ([] (S& s, E e, const juce::var& p)
        {
            e ("profileParameterDetail", s.getProfileParameterDetail (p));
        }))
        .withEventListener ("listMidiDestinations", on ([] (S& s, E e, const juce::var&)
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("destinations", s.listMidiDestinations());
            e ("midiDestinationsListed", juce::var (obj));
        }))
        .withEventListener ("listMidiInputs", on ([] (S& s, E e, const juce::var&)
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("inputs", s.listMidiInputs());
            e ("midiInputsListed", juce::var (obj));
        }))
        .withEventListener ("getDeviceTransportCapabilities", on ([] (S& s, E e, const juce::var&)
        {
            e ("deviceTransportCapabilities", s.getTransportCapabilities());
        }))
        .withEventListener ("getDeviceSessionState", on ([] (S& s, E e, const juce::var&)
        {
            e ("deviceSessionState", s.getSessionState());
        }))
        .withEventListener ("overrideDeviceIdentityMismatch", on ([] (S& s, E e, const juce::var& p)
        {
            e ("deviceIdentityOverride", s.overrideDeviceIdentityMismatch (p));
            e ("deviceSessionState", s.getSessionState());
            s.publishMonitorEvents();
        }))
        .withEventListener ("startDeviceSync", on ([] (S& s, E e, const juce::var& p)
        {
            e ("deviceSyncStarted", s.startDeviceSync (p));
            e ("deviceSessionState", s.getSessionState());
            s.publishMonitorEvents();
        }))
        .withEventListener ("startPresetListScan", on ([] (S& s, E e, const juce::var& p)
        {
            e ("presetListScanStarted", s.startPresetListScan (p));
            e ("deviceSessionState", s.getSessionState());
            s.publishMonitorEvents();
        }))
        .withEventListener ("cancelPresetListScan", on ([] (S& s, E e, const juce::var& p)
        {
            e ("presetListScanUpdated", s.cancelPresetListScan (p));
            e ("deviceSessionState", s.getSessionState());
        }))
        .withEventListener ("getPresetListScans", on ([] (S& s, E e, const juce::var&)
        {
            e ("presetListScans", s.getPresetListScans());
        }))
        .withEventListener ("startBulkDumpSend", on ([] (S& s, E e, const juce::var& p)
        {
            e ("bulkDumpSendStarted", s.startBulkDumpSend (p));
            e ("deviceSessionState", s.getSessionState());
            s.publishMonitorEvents();
        }))
        .withEventListener ("cancelBulkDumpSend", on ([] (S& s, E e, const juce::var& p)
        {
            e ("bulkDumpSendUpdated", s.cancelBulkDumpSend (p));
            e ("deviceSessionState", s.getSessionState());
        }))
        .withEventListener ("getBulkDumpSends", on ([] (S& s, E e, const juce::var&)
        {
            e ("bulkDumpSends", s.getBulkDumpSends());
        }))
        .withEventListener ("compileParameterMessage", on ([] (S& s, E e, const juce::var& p)
        {
            e ("midiPreview", s.compileParameterMessage (p, false));
        }))
        .withEventListener ("setDeviceParameter", on ([] (S& s, E e, const juce::var& p)
        {
            auto result = s.compileParameterMessage (p, true);
            e ("deviceParameterSet", result);
            e ("midiPreview", result);
            s.publishMonitorEvents();
            e ("deviceSessionState", s.getSessionState());
        }))
        .withEventListener ("compileRawMidiAction", on ([] (S& s, E e, const juce::var& p)
        {
            e ("rawMidiPreview", s.compileRawMidiAction (p, false));
        }))
        .withEventListener ("triggerRawMidiAction", on ([] (S& s, E e, const juce::var& p)
        {
            auto result = s.compileRawMidiAction (p, true);
            e ("rawMidiActionTriggered", result);
            e ("rawMidiPreview", result);
            s.publishMonitorEvents();
            e ("deviceSessionState", s.getSessionState());
        }))
        .withEventListener ("parseDumpMessage", on ([] (S& s, E e, const juce::var& p)
        {
            e ("dumpMessageParsed", s.parseDumpMessage (p, true));
            e ("deviceRuntimeState", s.getRuntimeState());
            s.publishMonitorEvents();
            e ("deviceSessionState", s.getSessionState());
        }))
        .withEventListener ("ingestIncomingMidiMessage", on ([] (S& s, E e, const juce::var& p)
        {
            e ("incomingMidiIngested", s.ingestIncomingMidiMessage (p));
            // The service publishes the same events as hardware input, including
            // coalesced monitor snapshots. Do not resend an unchanged runtime cache.
        }))
        .withEventListener ("requestMidiCiDiscovery", on ([] (S& s, E e, const juce::var& p)
        {
            e ("midiCiDiscoveryStarted", s.startMidiCiDiscovery (p));
            s.publishMonitorEvents();
            e ("deviceSessionState", s.getSessionState());
        }))
        // ce.ci: one script command. The answer comes back at once under the page's requestId; what the
        // device says follows as "ciReply" device events under the command's token.
        .withEventListener ("ciCommand", on ([] (S& s, E e, const juce::var& p)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("requestId", p.getProperty ("requestId", {}));
            o->setProperty ("answer", s.ciCommand (p));
            e ("ciCommandAnswered", juce::var (o));
        }))
        // ce.osc: one script command for the panel's OSC transport (Osc/OscService.h). The answer comes
        // back under the page's requestId; what arrives later comes as "oscMessage" device events.
        .withEventListener ("oscCommand", on ([] (S& s, E e, const juce::var& p)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("requestId", p.getProperty ("requestId", {}));
            o->setProperty ("op", p.getProperty ("op", {}));
            o->setProperty ("answer", s.oscCommand (p));
            e ("oscCommandAnswered", juce::var (o));
        }))
        .withEventListener ("setMidiCiProfile", on ([] (S& s, E e, const juce::var& p)
        {
            e ("midiCiProfileSet", s.setMidiCiProfile (p));
            s.publishMonitorEvents();
        }))
        .withEventListener ("runDeviceProfileTests", on ([] (S& s, E e, const juce::var& p)
        {
            e ("deviceProfileTestsFinished", s.runProfileTests (p));
        }))
        .withEventListener ("getDeviceRuntimeState", on ([] (S& s, E e, const juce::var&)
        {
            e ("deviceRuntimeState", s.getRuntimeState());
        }))
        // The whole log, for a page that has just opened; after this it is sent only what is new.
        .withEventListener ("getMidiMonitorEvents", on ([] (S& s, E e, const juce::var&)
        {
            e ("midiMonitorEvents", s.takeMonitorSnapshot());
        }))
        .withEventListener ("clearMidiMonitorEvents", on ([] (S& s, E e, const juce::var&)
        {
            // Emitted back, whole, so the UI's list is replaced by the engine's, rather than merely
            // agreeing with it until the next message arrives and contradicts it.
            s.clearMonitorEvents();
            e ("midiMonitorEvents", s.takeMonitorSnapshot());
        }))
        .withEventListener ("getDeviceDiagnostics", on ([] (S& s, E e, const juce::var&)
        {
            e ("deviceDiagnostics", s.getDiagnostics());
        }));
}
}
