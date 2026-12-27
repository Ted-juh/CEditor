// ScriptRuntimeTests — a standalone smoke test for the scripting runtime (Milestone 1, tasks 5-7).
//
// Verifies the engine actually RUNS scripts, independent of any app wiring:
//   • Lua (Sol3) loads + executes, helpers work, set() crosses to the host
//   • JavaScript (juce_javascript) loads + executes, log() crosses to the host
//   • event dispatch routes to the right handlers, payloads pass through
//   • lifecycle hooks fire (onPanelReady with firstTime)
//
// Build with -DCONSPIRE_SCRIPTING=ON, then run ./CONspireScriptingTests.
// Prints PASS/FAIL per check and returns non-zero on any failure.

#include "Scripting/ScriptRuntime.h"
#include "Player/PanelValueModel.h"
#if defined(CONSPIRE_NATIVE_HANDLERS) && defined(_WIN32)
 #include "Scripting/NativeHandlerCrashGuard.h"
#endif
#include <juce_core/juce_core.h>
#include <iostream>

using namespace conspire::scripting;

#if defined(CONSPIRE_NATIVE_HANDLERS) && defined(_WIN32)
static int CE_CALL raiseNativeHardwareFault (void*, CeStr, CeStr, const CeValue*, CeValue*)
{
    *static_cast<volatile int*> (nullptr) = 1;
    return 0;
}
#endif

// A host that just records what scripts ask it to do.
class TestHost : public ScriptHostApi
{
public:
    ScriptRuntime* runtime = nullptr; // set after construction so emit() can re-dispatch (feedback-loop test)
    std::map<juce::String, juce::var> values;
    juce::StringArray logs;
    juce::StringArray ccSends;

    // Values are a flat path->var map by default, which is all most tests need. Attach a
    // PanelValueModel instead when a test needs REAL path semantics — sections, nesting, the
    // "has a value at all" distinction snapshot depends on.
    conspire::PanelValueModel* model = nullptr;

    juce::var getValue (const juce::String& path, const juce::String& form) override
    {
        if (model != nullptr) return model->getValue (path, form.isEmpty() ? "value" : form);
        auto it = values.find (path); return it != values.end() ? it->second : juce::var();
    }

    void setValue (const juce::String& path, const juce::var& value, const juce::var&) override
    {
        if (model != nullptr) { model->setValue (path, value); return; }
        values[path] = value;
    }

    juce::var panelQuery (const juce::String& kind, const juce::var&) override
    {
        if (model == nullptr || kind != "controls") return {};
        juce::Array<juce::var> names;
        for (const auto& n : model->controlNames()) names.add (n);
        return juce::var (names);
    }

    void sendCC (int ch, int cc, const juce::var& v) override
    { ccSends.add (juce::String (ch) + ":" + juce::String (cc) + ":" + v.toString()); }

    void sendNRPN (int, int, int, const juce::var&) override {}

    // Raw byte sends, recorded as hex so a test can assert the exact wire bytes — which is where a
    // status nibble or an lsb/msb swap actually hides.
    juce::StringArray rawSends;
    void sendMidi (const juce::var& bytes) override
    {
        juce::StringArray hex;
        if (auto* arr = bytes.getArray())
            for (const auto& b : *arr) hex.add (juce::String::toHexString ((int) b).paddedLeft ('0', 2).toUpperCase());
        rawSends.add (hex.joinIntoString (" "));
    }

    // routeMidi / feedMidi. `routes` records the block boundaries as well as the role, because the
    // bug worth catching is an override that is never lifted — every later send in the session
    // would then go to the wrong synth, and nothing would say so.
    juce::StringArray routes, fed;
    void beginRouteOverride (const juce::String& role) override { routes.add (role); }
    void endRouteOverride() override { routes.add ("<end>"); }
    void feedMidi (const juce::var& bytes) override { fed.add (juce::JSON::toString (bytes, true)); }

    // One store: the `store` argument ("panel"/"local") is accepted and ignored, matching a
    // host with a single settings home (see ScriptHostApi — settingsAvailable's default).
    std::map<juce::String, juce::var> settings;
    void saveSetting (const juce::String& key, const juce::var& value, const juce::String&) override { settings[key] = value; }
    juce::var listSettings (const juce::String&) override
    {
        juce::Array<juce::var> keys;
        for (const auto& [k, v] : settings) { juce::ignoreUnused (v); keys.add (k); }
        return juce::var (keys);
    }
    bool forgetSetting (const juce::String& key, const juce::String&) override { return settings.erase (key) > 0; }
    bool settingsAvailable (const juce::String&) override { return true; }   // the prelude refuses to save otherwise
    juce::var loadSetting (const juce::String& key, const juce::String&) override
    { auto it = settings.find (key); return it != settings.end() ? it->second : juce::var(); }
    void sendSysex (const juce::var&) override {}

    // requestDump / deviceDefine mirror what BridgeScriptHost does, because that is the behaviour a
    // script sees: a layout the SCRIPT declared is asked for with its own request bytes and never
    // reaches the profile path at all. (PlayerScriptIntegrationTests pins the real BridgeScriptHost
    // doing this; here it keeps the prelude-level tests honest.)
    juce::StringArray dumpRequests;
    void requestDump (const juce::String& kind) override
    {
        if (runtime != nullptr && runtime->hasDeviceDump ("mainSynth", kind))
        {
            const auto bytes = runtime->deviceDumpRequest ("mainSynth", kind);
            if (auto* arr = bytes.getArray(); arr != nullptr && ! arr->isEmpty()) { sendMidi (bytes); return; }
        }
        dumpRequests.add (kind);
    }

    bool deviceDefine (const juce::String& what, const juce::String& id, const juce::var& spec) override
    {
        if (runtime == nullptr) return false;
        juce::String role = "mainSynth";
        if (auto* o = spec.getDynamicObject())
            if (o->getProperty ("role").toString().isNotEmpty()) role = o->getProperty ("role").toString();
        if (what == "parameter") return runtime->defineDeviceParameter (role, id, spec);
        if (what == "dump")      return runtime->defineDeviceDump (role, id, spec);
        return false;
    }

    void applyDump (const juce::var&) override {}
    void sendDump (const juce::String&) override {}
    juce::var buildDump (const juce::String&) override { return {}; }

    // A stand-in device profile, so ce.device's reads have something real to read. `deviceHost`
    // off means "no device host attached", which is what the requiresDeviceHost members have to
    // report rather than quietly answering "this synth has nothing".
    bool deviceHost = true;
    juce::StringArray deviceQueries;
    // "role/parameterId" -> the value the synth last reported.
    std::map<juce::String, juce::var> deviceValues;
    juce::StringArray deviceWrites;

    bool deviceWrite (const juce::String& id, const juce::var& value, const juce::String& role) override
    {
        // A parameter the script DECLARED carries its own wire format, so it is compiled and sent
        // raw — the path that needs no profile, which is the whole point of defineParameter.
        if (runtime != nullptr)
        {
            const auto bytes = runtime->encodeDeviceParameter (role.isEmpty() ? juce::String ("mainSynth") : role,
                                                               id, value);
            if (auto* arr = bytes.getArray(); arr != nullptr && ! arr->isEmpty()) { sendMidi (bytes); return true; }
        }
        if (! deviceHost || id.isEmpty()) return false;
        deviceWrites.add (role + "/" + id + "=" + value.toString());
        deviceValues[role + "/" + id] = value;   // the real service updates runtime state on send
        return true;
    }

    juce::var deviceQuery (const juce::String& kind, const juce::var& payload) override
    {
        auto* p = payload.getDynamicObject();
        const auto role = p != nullptr ? p->getProperty ("role").toString() : juce::String();
        deviceQueries.add (kind + ":" + role);
        if (! deviceHost) return {};

        if (kind == "connected") return juce::var (role == "mainSynth");
        // The LAST KNOWN value, from whatever the synth last reported. Absent means never reported,
        // which a script has to be able to tell apart from zero — so the map holds a real 0 for
        // "reso" and has no entry at all for anything else.
        if (kind == "read")
        {
            const auto id = p != nullptr ? p->getProperty ("id").toString() : juce::String();
            auto it = deviceValues.find (role + "/" + id);
            return it != deviceValues.end() ? it->second : juce::var();
        }
        if (kind == "profile")
        {
            if (role != "mainSynth") return {};
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", "test-cc-synth");
            o->setProperty ("name", "Test CC Synth");
            o->setProperty ("role", role);
            o->setProperty ("connected", true);
            return juce::var (o);
        }
        if (kind == "parameters" || kind == "parameter")
        {
            auto make = [] (const char* id, const char* name, const char* group, int max)
            {
                auto* o = new juce::DynamicObject();
                o->setProperty ("id", id); o->setProperty ("name", name);
                o->setProperty ("group", group); o->setProperty ("type", "continuous");
                o->setProperty ("min", 0); o->setProperty ("max", max);
                return juce::var (o);
            };
            juce::Array<juce::var> all;
            all.add (make ("cutoff", "Filter Cutoff", "Filter", 127));
            all.add (make ("resonance", "Filter Resonance", "Filter", 127));
            all.add (make ("attack", "Amp Attack", "Envelope", 100));

            if (kind == "parameters")
            {
                const auto group = p != nullptr ? p->getProperty ("group").toString() : juce::String();
                if (group.isEmpty()) return juce::var (all);
                juce::Array<juce::var> hit;
                for (const auto& v : all)
                    if (v.getDynamicObject()->getProperty ("group").toString() == group) hit.add (v);
                return juce::var (hit);
            }
            const auto wanted = p != nullptr ? p->getProperty ("id").toString() : juce::String();
            for (const auto& v : all)
                if (v.getDynamicObject()->getProperty ("id").toString() == wanted) return v;
            return {};
        }
        return {};
    }
    // Delegated to the runtime, the way BridgeScriptHost does when the app supplies no callback:
    // run() resolves against the loaded script set, which is what makes it work cross-language.
    juce::var runAction (const juce::String& ref, const juce::var& args) override
    { return runtime != nullptr ? runtime->runAction (ref, args) : juce::var(); }
    void emitEvent (const juce::String& name, const juce::var& data) override
    { if (runtime != nullptr) runtime->dispatchEvent (name, "panel", data); }
    void log (const juce::String& message, const juce::var&) override { logs.add (message); }

    // A stand-in transport, so ce.time's reads have something real to read. All of them go through
    // this one snapshot, which is the point: tempo(), isPlaying() and transportInfo() cannot
    // disagree with each other because there is only one thing to disagree about.
    bool  transportValid = true;
    bool  transportPlaying = true;
    double transportBpm = 120.0;
    double transportBeats = 0.0;
    int   transportBeatsPerBar = 4;
    juce::var transportState() override
    {
        if (! transportValid) return {};
        auto* o = new juce::DynamicObject();
        o->setProperty ("valid", true);
        o->setProperty ("playing", transportPlaying);
        if (transportBpm > 0.0) o->setProperty ("bpm", transportBpm);
        o->setProperty ("beats", transportBeats);
        o->setProperty ("beatsPerBar", transportBeatsPerBar);
        o->setProperty ("source", "host");
        return juce::var (o);
    }

    // ce.anim routes to the runtime, the way BridgeScriptHost does — the animation list has to
    // live in ONE place, so a host forwards rather than keeping its own.
    bool startAnimation (const juce::String& kind, const juce::var& path,
                         double target, const juce::var& opts) override
    { return runtime != nullptr && runtime->startAnimation (kind, path, target, opts); }
    void stopAnimation (const juce::String& path) override
    { if (runtime != nullptr) runtime->stopAnimation (path); }
    bool animationRunning (const juce::String& path) override
    { return runtime != nullptr && runtime->animationRunning (path); }
    juce::var animationValue (const juce::String& path) override
    { return runtime != nullptr ? runtime->animationValue (path) : juce::var(); }
    juce::var animationList() override
    { return runtime != nullptr ? runtime->animationList() : juce::var(); }
    bool animationPause (const juce::String& path) override
    { return runtime != nullptr && runtime->animationPause (path); }
    bool animationResume (const juce::String& path) override
    { return runtime != nullptr && runtime->animationResume (path); }
    bool animationReverse (const juce::String& path) override
    { return runtime != nullptr && runtime->animationReverse (path); }
    bool animationFinish (const juce::String& path) override
    { return runtime != nullptr && runtime->animationFinish (path); }

    // Levelled log lines, "warn:…" / "error:…", so a test can tell them apart from log().
    juce::StringArray levelled;
    void logAt (const juce::String& kind, const juce::String& message, const juce::var& value) override
    { levelled.add (kind + ":" + message); log (message, value); }

    juce::StringArray uiMessages;
    void uiNotify (const juce::String& m, const juce::var&) override { uiMessages.add ("notify:" + m); }
    void uiStatus (const juce::String& m) override { uiMessages.add ("status:" + m); }

    juce::StringArray timerOps;
    // The ids alone, too: after() generates its own and a test needs to read it back rather than
    // reconstruct the "start:<id>:<ms>" string it was recorded in.
    juce::StringArray timerStarts, timerStops;
    void startTimer (const juce::String& id, int ms) override
    { timerOps.add ("start:" + id + ":" + juce::String (ms)); timerStarts.add (id); }
    void stopTimer (const juce::String& id) override { timerOps.add ("stop:" + id); timerStops.add (id); }
};

static int failures = 0;
static void check (bool ok, const juce::String& name)
{
    std::cout << (ok ? "  PASS  " : "  FAIL  ") << name << "\n";
    if (! ok) ++failures;
}

static juce::var makeScript (const char* id, const char* lang, const char* scope,
                             const char* event, const char* target, const juce::String& source,
                             const juce::String& compiledJs = {})
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", id);
    o->setProperty ("name", id);
    o->setProperty ("language", lang);
    o->setProperty ("scope", scope);
    o->setProperty ("event", event);
    o->setProperty ("target", target);
    o->setProperty ("source", source);
    if (compiledJs.isNotEmpty()) o->setProperty ("compiledJs", compiledJs);
    o->setProperty ("enabled", true);
    return juce::var (o);
}

int main()
{
    std::cout << "ScriptRuntime smoke test\n------------------------\n";

    TestHost host;
    ScriptRuntime runtime (host);
    host.runtime = &runtime;
    juce::StringArray errors;
    runtime.setErrorLogger ([&errors] (const juce::String& line)
        { errors.add (line); std::cout << "  [error] " << line << "\n"; });
    int activityCount = 0;
    runtime.setActivityCallback ([&activityCount] { ++activityCount; });

   #if defined(CONSPIRE_NATIVE_HANDLERS) && defined(_WIN32)
    {
        CeValue payload {};
        CeValue result {};
        uint32_t faultCode = 0;
        const auto rc = ce_dispatch_guarded (raiseNativeHardwareFault, nullptr, {}, {},
                                             &payload, &result, &faultCode);
        check (rc != 0 && faultCode == 0xc0000005u,
               "Windows hardware faults are caught outside the C++ handler boundary");
    }
   #endif

    juce::Array<juce::var> scripts;
    scripts.add (makeScript ("lua1", "lua", "panel", "onValueChanged", "*",
        "function onValueChanged(value)\n  set(\"cutoff.value\", scale(value, 0, 127, 0, 100))\nend\n"));
    scripts.add (makeScript ("js1", "javascript", "panel", "onValueChanged", "*",
        "function onValueChanged(value) { log(\"js got \" + value) }"));
    scripts.add (makeScript ("lua2", "lua", "panel", "onPanelReady", "*",
        "function onPanelReady(info)\n  if info.firstTime then log(\"ready-first\") end\nend\n"));
    // TypeScript ships as the JS the editor transpiled (compiledJs). The host has no TS compiler:
    // it must run compiledJs through the JS engine, NOT the raw TS in `source` (which is unparseable).
    scripts.add (makeScript ("ts1", "typescript", "panel", "onValueChanged", "*",
        "function onValueChanged(value: number): void { log(\"ts \" + value); }",
        "function onValueChanged(value) { log(\"ts got \" + value); }"));
    // A TypeScript script with NO compiledJs is an editor/build error: it must be skipped, never
    // fed as raw TS to QuickJS (its handler must not run).
    scripts.add (makeScript ("ts2", "typescript", "panel", "onValueChanged", "*",
        "function onValueChanged(value: number): void { log(\"ts2 ran\"); }"));
    runtime.loadScripts (juce::var (scripts));

    // 1) event dispatch -> both Lua and JS handlers fire on the same event
    runtime.dispatchEvent ("onValueChanged", "panel", juce::var (64));
    check (activityCount == 1, "Activity callback runs once after a top-level event settles");

    const double cutoff = (double) host.values["cutoff.value"];
    check (cutoff > 50.0 && cutoff < 51.0, "Lua ran: set(cutoff.value) via scale() => ~50.4 (got " + juce::String (cutoff) + ")");
    check (host.logs.contains ("js got 64"), "JS ran: log(\"js got 64\")");
    check (host.logs.contains ("ts got 64"), "TS ran via compiledJs: log(\"ts got 64\")");
    check (! host.logs.contains ("ts2 ran"), "TS without compiledJs skipped (raw TS not fed to QuickJS)");

    // 2) lifecycle hook with firstTime
    runtime.onPanelReady (true);
    check (activityCount == 2, "Activity callback includes lifecycle events");
    check (host.logs.contains ("ready-first"), "Lifecycle: onPanelReady(firstTime) fired");

    // 3) firstTime=false should NOT re-log (guard works)
    host.logs.clear();
    runtime.onPanelReady (false);
    check (! host.logs.contains ("ready-first"), "Lifecycle: onPanelReady(firstTime=false) guarded");

    // 4) anti-flood / loop guards (redesign §7 keep-list) -----------------------------------
    juce::Array<juce::var> guardScripts;
    guardScripts.add (makeScript ("lualoop", "lua", "panel", "onRunaway", "*",
        "function onRunaway()\n  while true do end\nend\n"));
    guardScripts.add (makeScript ("jsloop", "javascript", "panel", "onRunawayJs", "*",
        "function onRunawayJs() { while (true) {} }"));
    guardScripts.add (makeScript ("luaping", "lua", "panel", "onPing", "*",
        "function onPing(v)\n  emit(\"onPing\", v)\nend\n"));
    runtime.loadScripts (juce::var (guardScripts));

    // A runaway Lua loop must be aborted by the instruction-count hook, not hang the host.
    errors.clear();
    runtime.dispatchEvent ("onRunaway", "panel", juce::var());
    check (errors.joinIntoString ("\n").contains ("instruction budget"),
           "Guard: runaway Lua loop aborted by the instruction budget");

    // A runaway JS loop must be aborted by the QuickJS execution-time limit (~2s).
    errors.clear();
    runtime.dispatchEvent ("onRunawayJs", "panel", juce::var());
    check (errors.joinIntoString ("\n").contains ("jsloop"),
           "Guard: runaway JS loop aborted by maximumExecutionTime");

    // An emit()->dispatch feedback loop must be cut off at the depth backstop.
    errors.clear();
    runtime.dispatchEvent ("onPing", "panel", juce::var (1));
    check (errors.joinIntoString ("\n").contains ("dispatch depth"),
           "Guard: emit/dispatch feedback loop cut off at max depth");

    // 5) run("owner.action") — cross-language, host-dispatched ------------------------------
    // run() used to be wired per-host, and the exported player wired it to a stub, so it was a
    // silent no-op in every shipped plugin. It belongs to the runtime, which owns the script set.
    juce::Array<juce::var> runScripts;
    runScripts.add (makeScript ("provider", "lua", "component", "onValueChanged", "filter",
        "function boost(amount)\n  log(\"boost \" .. tostring(amount))\n  return amount * 2\nend\n"
        "function onValueChanged(v) end\n"));
    // The caller is JavaScript and the callee Lua: run() has to cross the language boundary.
    runScripts.add (makeScript ("caller", "javascript", "panel", "onCallOut", "*",
        "function onCallOut() { log(\"got \" + run(\"filter.boost\", 21)); }"));
    runtime.loadScripts (juce::var (runScripts));

    host.logs.clear();
    errors.clear();
    runtime.dispatchEvent ("onCallOut", "panel", juce::var());
    check (host.logs.contains ("boost 21"), "run(): reached the Lua action from a JS script");
    check (host.logs.contains ("got 42"), "run(): the return value crossed back to the caller");

    // A bare action name matches any script; an unknown one reports instead of failing silently.
    host.logs.clear();
    errors.clear();
    runtime.runAction ("nosuch.action", juce::var());
    check (errors.joinIntoString ("\n").contains ("no script defining"),
           "run(): an unresolved action is reported, not swallowed");

    // 6) checksum() — declared in panelApi.js, previously implemented in no engine ------------
    juce::Array<juce::var> csScripts;
    csScripts.add (makeScript ("cslua", "lua", "device", "onSum", "*",
        "function onSum()\n"
        "  log(\"roland \" .. tostring(checksum(\"roland\", {1, 2, 3})))\n"
        "  log(\"xor \" .. tostring(checksum(\"xor\", {1, 2, 3})))\n"
        "  log(\"short \" .. tostring(checksum({1, 2, 3})))\n"
        "end\n"));
    csScripts.add (makeScript ("csjs", "javascript", "device", "onSumJs", "*",
        "function onSumJs() { log(\"roland \" + checksum(\"roland\", [1, 2, 3])); }"));
    runtime.loadScripts (juce::var (csScripts));

    host.logs.clear();
    runtime.dispatchEvent ("onSum", "", juce::var());
    check (host.logs.contains ("roland 122"), "checksum(): Lua two's-complement 7-bit");
    check (host.logs.contains ("xor 0"), "checksum(): the type argument selects the algorithm");
    check (host.logs.contains ("short 122"), "checksum(): the one-argument form defaults to roland");

    host.logs.clear();
    runtime.dispatchEvent ("onSumJs", "", juce::var());
    check (host.logs.contains ("roland 122"), "checksum(): JS agrees with Lua");

    // 7) timers reach the host from every engine ---------------------------------------------
    juce::Array<juce::var> timerScripts;
    timerScripts.add (makeScript ("tlua", "lua", "panel", "onArm", "*",
        "function onArm()\n  startTimer(\"blink\", 250)\n  stopTimer(\"blink\")\nend\n"));
    runtime.loadScripts (juce::var (timerScripts));
    host.timerOps.clear();
    runtime.dispatchEvent ("onArm", "panel", juce::var());
    check (host.timerOps.contains ("start:blink:250"), "startTimer() crossed to the host");
    check (host.timerOps.contains ("stop:blink"), "stopTimer() crossed to the host");

    // 8) panel verbs explain themselves rather than erroring ----------------------------------
    // The Zone Splitter and friends live in the panel view. Window-closed, the name must still
    // exist and say why it did nothing — an undefined global would abort the whole handler.
    juce::Array<juce::var> verbScripts;
    verbScripts.add (makeScript ("verblua", "lua", "panel", "onVerb", "*",
        "function onVerb()\n  setlistNext(\"Songs\")\n  log(\"still running\")\nend\n"));
    runtime.loadScripts (juce::var (verbScripts));
    host.logs.clear();
    errors.clear();
    runtime.dispatchEvent ("onVerb", "panel", juce::var());
    check (host.logs.joinIntoString ("\n").contains ("needs the panel window open"),
           "Panel verb: logged an explanation window-closed");
    check (host.logs.contains ("still running"), "Panel verb: the handler continued past the call");
    check (errors.isEmpty(), "Panel verb: no error raised");

    // 9) panic() expands to the CC sequence, in order -----------------------------------------
    juce::Array<juce::var> panicScripts;
    panicScripts.add (makeScript ("panic1", "lua", "device", "onPanic", "*",
        "function onPanic()\n  panic({ channel = 3 })\nend\n"));
    runtime.loadScripts (juce::var (panicScripts));
    host.ccSends.clear();
    runtime.dispatchEvent ("onPanic", "", juce::var());
    check (host.ccSends.size() == 3 && host.ccSends[0] == "3:120:0"
           && host.ccSends[1] == "3:123:0" && host.ccSends[2] == "3:121:0",
           "panic(): all-sound-off, then all-notes-off, then reset-all-controllers");

    // 10) off() — on() with no counterpart meant a listener lived until a full reload ------------
    juce::Array<juce::var> offScripts;
    offScripts.add (makeScript ("offlua", "lua", "panel", "onArmListener", "*",
        "function onArmListener()\n  on(\"*\", \"ping\", function(v) log(\"lua heard \" .. tostring(v)) end)\nend\n"
        "function onDropListener()\n  off(\"*\", \"ping\")\nend\n"));
    offScripts.add (makeScript ("offjs", "javascript", "panel", "onArmJs", "*",
        "function onArmJs() { on(\"*\", \"ping\", function (v) { log(\"js heard \" + v); }); }\n"
        "function onDropJs() { off(\"*\", \"ping\"); }"));
    runtime.loadScripts (juce::var (offScripts));

    runtime.dispatchEvent ("onArmListener", "panel", juce::var());
    runtime.dispatchEvent ("onArmJs", "panel", juce::var());
    host.logs.clear();
    runtime.dispatchEvent ("ping", "panel", juce::var (1));
    check (host.logs.contains ("lua heard 1"), "on(): the Lua listener fired");
    check (host.logs.contains ("js heard 1"), "on(): the JS listener fired");

    // runAction, not dispatchEvent: a script only receives the event it DECLARES, and these two
    // declare the arming event. run() calls a function by name, which is what a real script would
    // do to reach a helper that is not itself a handler.
    runtime.runAction ("onDropListener", juce::var());
    runtime.runAction ("onDropJs", juce::var());
    host.logs.clear();
    runtime.dispatchEvent ("ping", "panel", juce::var (2));
    check (! host.logs.contains ("lua heard 2"), "off(): the Lua listener stopped");
    check (! host.logs.contains ("js heard 2"), "off(): the JS listener stopped");

    // off() must only drop the CALLER's listeners — one script silently unsubscribing another's
    // handlers would be impossible to debug from the script that stopped working.
    juce::Array<juce::var> shareScripts;
    shareScripts.add (makeScript ("keeper", "lua", "panel", "onArmKeeper", "*",
        "function onArmKeeper()\n  on(\"*\", \"shared\", function() log(\"keeper heard\") end)\nend\n"));
    shareScripts.add (makeScript ("dropper", "lua", "panel", "onDropOther", "*",
        "function onDropOther()\n  off(\"*\", \"shared\")\nend\n"));
    runtime.loadScripts (juce::var (shareScripts));
    runtime.dispatchEvent ("onArmKeeper", "panel", juce::var());
    runtime.dispatchEvent ("onDropOther", "panel", juce::var());
    host.logs.clear();
    runtime.dispatchEvent ("shared", "panel", juce::var());
    check (host.logs.contains ("keeper heard"), "off(): only removes the calling script's listeners");

    // Mutating subscriptions from inside a callback must not invalidate the listener iteration.
    juce::Array<juce::var> mutatingScripts;
    mutatingScripts.add (makeScript ("mutating", "lua", "panel", "onArmMutating", "*",
        "function onArmMutating()\n"
        "  on(\"*\", \"mutate\", function()\n"
        "    log(\"original listener\")\n"
        "    off(\"*\", \"mutate\")\n"
        "    on(\"*\", \"mutate\", function() log(\"replacement listener\") end)\n"
        "  end)\n"
        "end\n"));
    runtime.loadScripts (juce::var (mutatingScripts));
    runtime.dispatchEvent ("onArmMutating", "panel", juce::var());
    host.logs.clear();
    runtime.dispatchEvent ("mutate", "panel", juce::var());
    check (host.logs.contains ("original listener") && ! host.logs.contains ("replacement listener"),
           "on/off during dispatch takes effect on the next event");
    host.logs.clear();
    runtime.dispatchEvent ("mutate", "panel", juce::var());
    check (host.logs.contains ("replacement listener"),
           "the replacement listener is present for the next event");

    // 11) the ce.* module namespace ------------------------------------------------------------
    // Generated into each prelude from panelApi.js by tools/scripts/gen-script-modules.mjs. Every
    // member keeps its flat name as an alias, so both spellings must reach the same function.
    juce::Array<juce::var> moduleScripts;
    moduleScripts.add (makeScript ("modlua", "lua", "panel", "onModules", "*",
        "function onModules()\n"
        "  log(\"same \" .. tostring(ce.midi.sendCC == sendCC))\n"
        "  log(\"clamp \" .. tostring(ce.math.clamp(5, 0, 3)))\n"
        "  log(\"sum \" .. tostring(ce.midi.checksum(\"roland\", {1, 2, 3})))\n"
        "  log(\"core \" .. type(ce.core.set))\n"
        "  log(\"verb \" .. type(ce.components.setlist.next))\n"
        "  ce.midi.sendCC(2, 11, 64)\n"
        "end\n"));
    moduleScripts.add (makeScript ("modjs", "javascript", "panel", "onModulesJs", "*",
        "function onModulesJs() {\n"
        "  log('js same ' + (ce.midi.sendCC === sendCC));\n"
        "  log('js clamp ' + ce.math.clamp(5, 0, 3));\n"
        "  ce.midi.sendCC(3, 12, 100);\n"
        "}"));
    runtime.loadScripts (juce::var (moduleScripts));

    host.logs.clear();
    host.ccSends.clear();
    errors.clear();
    runtime.dispatchEvent ("onModules", "panel", juce::var());
    check (host.logs.contains ("same true"), "ce.midi.sendCC is the same function as sendCC (Lua)");
    check (host.logs.contains ("clamp 3"),   "ce.math.clamp works through the namespace");
    check (host.logs.contains ("sum 122"),   "ce.midi.checksum works through the namespace");
    check (host.logs.contains ("core function"), "ce.core mirrors the global verbs");
    check (host.logs.contains ("verb function"), "ce.components.setlist.next is the panel-verb stub");
    check (host.ccSends.contains ("2:11:64"), "a namespaced call reaches the host (Lua)");

    host.logs.clear();
    host.ccSends.clear();
    runtime.dispatchEvent ("onModulesJs", "panel", juce::var());
    check (host.logs.contains ("js same true"), "ce.midi.sendCC is the same function as sendCC (JS)");
    check (host.logs.contains ("js clamp 3"),   "ce.math.clamp works through the namespace (JS)");
    check (host.ccSends.contains ("3:12:100"),  "a namespaced call reaches the host (JS)");
    check (errors.isEmpty(), "the generated namespace block loaded without error");

    // 12) ce.midi channel messages ---------------------------------------------------------------
    // A script could turn a knob but not make a sound until these landed. Assert the exact bytes:
    // a swapped pitch-bend lsb/msb or a wrong status nibble is silent until a synth misbehaves.
    juce::Array<juce::var> noteScripts;
    noteScripts.add (makeScript ("notes", "lua", "panel", "onNotes", "*",
        "function onNotes()\n"
        "  sendNote(1, 60, 100)\n"
        "  sendNote(2, \"C4\", 64)\n"        // a note NAME, not a number (middle C is C4)
        "  sendNoteOff(1, 60)\n"
        "  sendProgramChange(3, 5)\n"
        "  sendPitchBend(1, 8192)\n"
        "  sendPitchBend(1, 0)\n"
        "  sendAftertouch(1, 90)\n"
        "  sendAftertouch(1, 90, 64)\n"
        "  sendClock()\n"
        "  sendTransport(\"stop\")\n"
        "end\n"
        "function onBankChange()\n  sendProgramChange(1, 7, 2, 3)\nend\n"));
    noteScripts.add (makeScript ("notesjs", "javascript", "panel", "onNotesJs", "*",
        "function onNotesJs() { ce.midi.sendNote(1, 60, 100); ce.midi.sendPitchBend(1, 0); }"));
    runtime.loadScripts (juce::var (noteScripts));

    host.rawSends.clear();
    host.ccSends.clear();
    errors.clear();
    runtime.dispatchEvent ("onNotes", "panel", juce::var());
    check (host.rawSends[0] == "90 3C 64", "sendNote: note on, channel 1 (got " + host.rawSends[0] + ")");
    check (host.rawSends[1] == "91 3C 40", "sendNote: a note NAME resolves, channel 2 (got " + host.rawSends[1] + ")");
    check (host.rawSends[2] == "80 3C 00", "sendNoteOff: release velocity defaults to 0");
    check (host.rawSends[3] == "C2 05",    "sendProgramChange: status C2 for channel 3");
    check (host.rawSends[4] == "E0 00 40", "sendPitchBend: centre 8192 is lsb 0, msb 64");
    check (host.rawSends[5] == "E0 00 00", "sendPitchBend: 0 is fully down");
    check (host.rawSends[6] == "D0 5A",    "sendAftertouch: channel pressure");
    check (host.rawSends[7] == "A0 40 5A", "sendAftertouch: poly pressure when a note is given");
    check (host.rawSends[8] == "F8",       "sendClock");
    check (host.rawSends[9] == "FC",       "sendTransport(stop)");

    // Bank select must precede the program change — a device applies the bank in force when the PC
    // lands, so the other order selects from the previous bank.
    host.rawSends.clear();
    host.ccSends.clear();
    runtime.runAction ("onBankChange", juce::var());
    check (host.ccSends.size() == 2 && host.ccSends[0] == "1:0:2" && host.ccSends[1] == "1:32:3",
           "sendProgramChange: bank MSB then LSB, both before the program change");
    check (host.rawSends.size() == 1 && host.rawSends[0] == "C0 07", "…then the program change itself");

    host.rawSends.clear();
    runtime.dispatchEvent ("onNotesJs", "panel", juce::var());
    check (host.rawSends[0] == "90 3C 64", "ce.midi.sendNote assembles the same bytes in JS");
    check (host.rawSends[1] == "E0 00 00", "ce.midi.sendPitchBend agrees across engines");
    check (errors.isEmpty(), "no errors from the message verbs");

    // A note name the senders cannot read is refused, not sent as note 0. "c4" used to become 0 and
    // play C-1 with nothing to say why; a name is read in any case now, so "c4" is C4, and "H4" is
    // the example. The WebView runtime refuses it in the same words (scriptMusic.test.js).
    juce::Array<juce::var> badNoteScripts;
    badNoteScripts.add (makeScript ("badnotes", "lua", "panel", "onBadNotes", "*",
        "function onBadNotes()\n"
        "  sendNote(1, \"H4\", 100)\n"
        "  sendNoteOff(1, \"H4\")\n"
        "  sendAftertouch(1, 90, \"H4\")\n"
        "  sendNote(1, \"C-1\", 100)\n"       // note 0 by NAME is still a real note
        "end\n"));
    badNoteScripts.add (makeScript ("badnotesjs", "javascript", "panel", "onBadNotesJs", "*",
        "function onBadNotesJs() { ce.midi.sendNote(1, 'H4', 100); ce.midi.sendNoteOff(1, 'H4');"
        " ce.midi.sendAftertouch(1, 90, 'H4'); }"));
    runtime.loadScripts (juce::var (badNoteScripts));
    for (const auto* event : { "onBadNotes", "onBadNotesJs" })
    {
        const bool lua = juce::String (event) == "onBadNotes";
        host.rawSends.clear();
        host.levelled.clear();
        runtime.dispatchEvent (event, "panel", juce::var());
        const juce::String engine = lua ? " (Lua)" : " (JS)";
        check (host.rawSends.size() == (lua ? 1 : 0),
               "an unreadable note name sends nothing" + engine + " (got " + host.rawSends.joinIntoString (" | ") + ")");
        if (lua) check (host.rawSends[0] == "90 00 64", "C-1 by name is note 0 and still plays");
        check (host.levelled.size() == 3, "each refusal is an error line" + engine);
        for (const auto* verb : { "sendNote", "sendNoteOff", "sendAftertouch" })
            check (host.levelled.contains (juce::String ("error:") + verb + ": \"H4\" is not a note name, so nothing was sent. "
                                           "A name is a letter from A to G, then # or b if it has one, then the octave: "
                                           "\"C4\", \"Eb3\", \"F#-1\"."),
                   juce::String (verb) + " names the note it refused" + engine);
    }

    // 12b) ce.midi byte lists, through the real engines and their namespaced names. The helpers'
    // arithmetic and messages are compared across engines in scriptPreludeAgreement.test.js; this
    // proves the generated ce.midi table reaches them in the Lua and JS engines that ship.
    {
        juce::Array<juce::var> byteScripts;
        byteScripts.add (makeScript ("byteslua", "lua", "panel", "onBytesLua", "*",
            "function onBytesLua()\n"
            "  local msg = ce.midi.write({ 0xF0, 0, 0, 0xF7 }, 1, 2, 200)\n"
            "  log('lua ' .. ce.midi.toHex(msg) .. ' ' .. ce.midi.read(msg, 1, 2) .. ' ' .. ce.midi.getBits(0xB4, 4, 3)\n"
            "      .. ' ' .. ce.midi.find('F0 41 10 42', '10 42') .. ' ' .. ce.midi.toBase64(ce.midi.fromHex('F0 41 10 42')))\n"
            "  ce.midi.slice({ 1, 2 }, 1, 2)\n"
            "end\n"));
        byteScripts.add (makeScript ("bytesjs", "javascript", "panel", "onBytesJs", "*",
            "function onBytesJs() {\n"
            "  var msg = ce.midi.put([0xF0, 0xF7], 1, ce.midi.fromBase64('QRA='));\n"
            "  log('js ' + ce.midi.toHex(msg) + ' ' + ce.midi.setBits(0xB4, 4, 3, 5) + ' ' + ce.midi.slice(msg, 1, 2).length);\n"
            "}\n"));
        runtime.loadScripts (juce::var (byteScripts));
        host.logs.clear();
        host.levelled.clear();
        runtime.dispatchEvent ("onBytesLua", "panel", juce::var());
        runtime.dispatchEvent ("onBytesJs", "panel", juce::var());
        check (host.logs.contains ("lua F0 01 48 F7 200 3 2 8EEQQg=="), "ce.midi byte helpers answer in the Lua engine (got "
                   + host.logs.joinIntoString (" | ") + ")");
        // put overwrites, it does not insert: 41 10 written at offset 1 of F0 F7 replaces the F7.
        check (host.logs.contains ("js F0 41 10 212 2"), "ce.midi byte helpers answer in the JS engine");
        check (host.levelled.size() == 1 && host.levelled[0] == "error:ce.midi.slice: bytes 1 to 2 run past the end of 2 bytes, so there is no answer.",
               "and refuse in the WebView runtime's words (got " + host.levelled.joinIntoString (" | ") + ")");
    }

    // 12c) ce.math's colours and 0..1 amounts, and ce.anim's target, through the real engines. The
    // words are compared across engines in scriptPreludeAgreement.test.js; this proves the engines
    // that ship refuse rather than answer. Lightening by 40 was white, an alpha of 128 was solid,
    // "x5B9BD5" was read from its last six characters, and ce.anim.to("full") swept the value to 0.
    {
        juce::Array<juce::var> visualScripts;
        visualScripts.add (makeScript ("visuallua", "lua", "panel", "onVisualLua", "*",
            "function onVisualLua()\n"
            "  log('lua ' .. tostring(ce.math.lighten('#5B9BD5', 40)) .. ' ' .. ce.math.alpha('80336699', 0.5)\n"
            "      .. ' ' .. tostring(ce.math.rgb('x5B9BD5')))\n"
            "  ce.anim.to('cutoff', 'full', { duration = 10 })\n"
            "  log('lua running ' .. tostring(ce.anim.running('cutoff')))\n"
            "end\n"));
        visualScripts.add (makeScript ("visualjs", "javascript", "panel", "onVisualJs", "*",
            "function onVisualJs() {\n"
            "  log('js ' + ce.math.alpha('5B9BD5', 128) + ' ' + ce.math.darken('FFFFFF', '0.5'));\n"
            "  ce.anim.spring('cutoff', '100px');\n"
            "  log('js running ' + ce.anim.running('cutoff'));\n"
            "}\n"));
        runtime.loadScripts (juce::var (visualScripts));
        host.logs.clear();
        host.levelled.clear();
        runtime.dispatchEvent ("onVisualLua", "panel", juce::var());
        runtime.dispatchEvent ("onVisualJs", "panel", juce::var());
        const auto got = " (got " + host.logs.joinIntoString (" | ") + ")";
        check (host.logs.contains ("lua nil 80336699 nil"), "ce.math refuses in the Lua engine, and reads AARRGGBB" + got);
        check (host.logs.contains ("lua running false"), "ce.anim.to starts nothing for a target that is not a number (Lua)");
        check (host.logs.contains ("js undefined #808080"), "ce.math refuses in the JS engine, and reads text that is a number" + got);
        check (host.logs.contains ("js running false"), "ce.anim.spring starts nothing for a target that is not a number (JS)");
        for (const auto* line : {
                 "error:ce.math.lighten: the amount is a number from 0 to 1, and 40 is not, so there is no answer. "
                 "If you meant 40 out of 100, write 0.4.",
                 "error:ce.math.rgb: \"x5B9BD5\" is not a colour, so there is no answer. A colour is 6 hex digits "
                 "(RRGGBB) or 8 (AARRGGBB), with or without \"#\", or \"#RGB\", a CSS colour name, rgb() or hsl().",
                 "error:ce.anim.to: \"full\" is not a number, so nothing was started.",
                 "error:ce.math.alpha: the alpha is a number from 0 to 1, and 128 is not, so there is no answer.",
                 "error:ce.anim.spring: \"100px\" is not a number, so nothing was started." })
            check (host.levelled.contains (line), juce::String ("refused in the WebView runtime's words: ") + line);
        check (host.levelled.size() == 5, "and nothing else was refused (got " + host.levelled.joinIntoString (" | ") + ")");
    }

    // 12c, continued) a done that is not a function, through the real Lua and QuickJS engines: the
    // prelude passes it to the runtime as __badDone, the runtime says so once, and the move goes
    // ahead. It was dropped without a word.
    {
        juce::Array<juce::var> doneScripts;
        doneScripts.add (makeScript ("badDoneLua", "lua", "panel", "onBadDoneLua", "*",
            "function onBadDoneLua()\n"
            "  log('lua started ' .. tostring(ce.anim.to('cutoff', 50, { duration = 10, done = 'later' })))\n"
            "  log('lua shape ' .. tostring(ce.anim.envelope('cutoff', { {0, 0}, {1, 1} }, { duration = 10, from = 'abc' })))\n"
            "end\n"));
        doneScripts.add (makeScript ("badDoneJs", "javascript", "panel", "onBadDoneJs", "*",
            "function onBadDoneJs() {\n"
            "  log('js started ' + ce.anim.spring('cutoff', 50, { duration: 10, done: 5 }));\n"
            "  log('js shape ' + ce.anim.envelope('cutoff', [[0, 0], [1, 1]], { duration: 10, to: true }));\n"
            "}\n"));
        runtime.loadScripts (juce::var (doneScripts));
        host.logs.clear();
        host.levelled.clear();
        runtime.dispatchEvent ("onBadDoneLua", "panel", juce::var());
        runtime.dispatchEvent ("onBadDoneJs", "panel", juce::var());
        check (host.logs.contains ("lua started true") && host.logs.contains ("js started true")
                   && host.logs.contains ("lua shape true") && host.logs.contains ("js shape true"),
               "a done that is not a function, or an envelope's from or to, does not stop the move (got " + host.logs.joinIntoString (" | ") + ")");
        check (host.levelled.joinIntoString (" | ") == "warn:ce.anim.to: \"later\" is not a function, so nothing is called when the move ends. This is said only the first time. | "
                                                       "warn:ce.anim.envelope: \"abc\" is not a number, so y = 0 of the shape means 0, as it does when no from is given. This is said only the first time. | "
                                                       "warn:ce.anim.spring: 5 is not a function, so nothing is called when the move ends. This is said only the first time. | "
                                                       "warn:ce.anim.envelope: true is not a number, so y = 1 of the shape means 1, as it does when no to is given. This is said only the first time.",
               "...and each is said once per command, in the runtime's words (got " + host.levelled.joinIntoString (" | ") + ")");
    }

    // 12d) ce.math reads CSS's short forms as a colour property stores them, through the real Lua
    // and QuickJS engines: each prelude's own port of the WebView's reading, and the generated names
    // table. "red" was refused here while set() took it. The rounding is JavaScript's (30% of 255 is
    // 76.5, which is 77), the Kelvin sign is read as "k" as toLowerCase reads it, and what a property
    // refuses is refused, with the property's hint.
    {
        juce::Array<juce::var> cssScripts;
        cssScripts.add (makeScript ("csslua", "lua", "panel", "onCssLua", "*",
            "function onCssLua()\n"
            "  local rgb = ce.math.rgb('rgba(255, 0, 0, 0.5)')\n"
            "  log('lua ' .. ce.math.lighten('Red', 0.2) .. ' ' .. ce.math.alpha('#abc', 0.5) .. ' '\n"
            "      .. rgb.r .. ',' .. rgb.g .. ',' .. rgb.b .. ' ' .. ce.math.mix('hsl(0, 0%, 30%)', 'transparent', 0)\n"
            "      .. ' ' .. ce.math.darken('rgb(2.5 300 -4)', 1) .. ' ' .. tostring(ce.math.rgb(' red '))\n"
            "      .. ' ' .. tostring(ce.math.rgb('constructor')))\n"
            "end\n"));
        cssScripts.add (makeScript ("cssjs", "javascript", "panel", "onCssJs", "*",
            "function onCssJs() {\n"
            "  var rgb = ce.math.rgb('RGB(91 155 213 / 50%)');\n"
            "  var hsl = ce.math.hsl('hsl(-0.25turn, 100%, 50%)');\n"
            "  log('js ' + ce.math.lighten('SteelBlue', 0) + ' ' + ce.math.alpha('hsla(120, 100%, 50%, 0.25)', 1) + ' '\n"
            "      + rgb.r + ',' + rgb.g + ',' + rgb.b + ' ' + Math.round(hsl.h) + ' ' + ce.math.darken('rgb(30%, 30%, 30%)', 1)\n"
            "      + ' ' + ce.math.rgb('#abcd') + ' ' + ce.math.lighten('\\u212Ahaki', 0));\n"
            "}\n"));
        runtime.loadScripts (juce::var (cssScripts));
        host.logs.clear();
        host.levelled.clear();
        runtime.dispatchEvent ("onCssLua", "panel", juce::var());
        runtime.dispatchEvent ("onCssJs", "panel", juce::var());
        const auto got = " (got " + host.logs.joinIntoString (" | ") + ")";
        check (host.logs.contains ("lua #FF3333 80AABBCC 255,0,0 #4D4D4D #03FF00 nil nil"),
               "ce.math reads CSS's short forms in the Lua engine" + got);
        check (host.logs.contains ("js #4682B4 FF00FF00 91,155,213 270 #4D4D4D undefined #F0E68C"),
               "ce.math reads CSS's short forms in the JS engine" + got);
        const juce::String forms ("A colour is 6 hex digits (RRGGBB) or 8 (AARRGGBB), with or without \"#\", "
                                  "or \"#RGB\", a CSS colour name, rgb() or hsl().");
        for (const auto& line : {
                 "error:ce.math.rgb: \" red \" is not a colour, so there is no answer. " + forms + " Write \"#FF0000\".",
                 "error:ce.math.rgb: \"constructor\" is not a colour, so there is no answer. " + forms,
                 "error:ce.math.rgb: \"#abcd\" is not a colour, so there is no answer. " + forms + " Write \"DDAABBCC\"." })
            check (host.levelled.contains (line), "refused in the WebView runtime's words: " + line);
        check (host.levelled.size() == 3, "and nothing else was refused (got " + host.levelled.joinIntoString (" | ") + ")");
    }

    // 13) ce.storage ------------------------------------------------------------------------------
    juce::Array<juce::var> storeScripts;
    storeScripts.add (makeScript ("store", "lua", "panel", "onStore", "*",
        "function onStore()\n"
        "  state.count = (state.count or 0) + 1\n"
        "  log(\"count \" .. tostring(state.count))\n"
        "  saveSetting(\"lastPatch\", 42)\n"
        "  log(\"read \" .. tostring(loadSetting(\"lastPatch\")))\n"
        "  log(\"fallback \" .. tostring(loadSetting(\"never\", \"none\")))\n"
        // A scope in any case is the scope, as every word from a list is: "Script" was refused.
        "  saveSetting(\"mine\", 5, { scope = \"Script\" })\n"
        "  log(\"scoped \" .. tostring(loadSetting(\"mine\", nil, { scope = \" SCRIPT \" })))\n"
        "end\n"));
    runtime.loadScripts (juce::var (storeScripts));

    host.logs.clear();
    host.settings.clear();
    runtime.dispatchEvent ("onStore", "panel", juce::var());
    check (host.logs.contains ("count 1"), "state starts empty");
    check (host.logs.contains ("read 42"), "saveSetting/loadSetting round-trip through the host");
    check (host.logs.contains ("fallback none"), "loadSetting returns the fallback for an unknown key");
    check (host.logs.contains ("scoped 5"), "a scope in any case is the scope (got " + host.logs.joinIntoString (" | ") + ")");

    // state must SURVIVE the next dispatch — that is the whole point of it.
    host.logs.clear();
    runtime.dispatchEvent ("onStore", "panel", juce::var());
    check (host.logs.contains ("count 2"), "state persists between handler calls");

    // …and must NOT survive a reload, or a re-edited script inherits stale state.
    runtime.loadScripts (juce::var (storeScripts));
    host.logs.clear();
    runtime.dispatchEvent ("onStore", "panel", juce::var());
    check (host.logs.contains ("count 1"), "state is cleared when the script reloads");

    // 14) module opt-in (slice 3) -----------------------------------------------------------------
    // A panel declares the modules it uses. Members of a module it did not declare are STUBS that
    // name the module — not missing globals. Both spellings are gated together: the namespaced
    // ce.midi.sendCC and the flat alias sendCC are the same function object either way.
    {
        const char* gateSource =
            "function onGated()\n"
            "  sendCC(1, 74, 100)\n"                       // ce.midi — gated below
            "  ce.midi.sendNote(1, 60, 100)\n"             // same module, namespaced spelling
            "  log(\"clamped \" .. tostring(clamp(5, 0, 3)))\n"   // ce.math — declared, must work
            "  set(\"cutoff\", 10)\n"                      // ce.core — never gated
            "  log(\"has-midi \" .. tostring(ce.has(\"ce.midi\")))\n"
            "  log(\"has-math \" .. tostring(ce.has(\"ce.math\")))\n"
            "  log(\"modules \" .. tostring(#ce.modules))\n"
            "end\n";
        juce::Array<juce::var> gateScripts;
        gateScripts.add (makeScript ("gate", "lua", "panel", "onGated", "*", gateSource));

        // Declared: ce.math only. ce.core comes along because it is never gated.
        runtime.setEnabledModules ({ "ce.math" });
        runtime.loadScripts (juce::var (gateScripts));

        host.logs.clear(); host.ccSends.clear(); host.rawSends.clear();
        runtime.runAction ("onGated", juce::var());

        check (host.ccSends.isEmpty(), "a gated verb does not reach the host");
        check (host.rawSends.isEmpty(), "the namespaced spelling is gated with the flat one");
        const auto joined = host.logs.joinIntoString ("\n");
        check (joined.contains ("sendCC() needs the ce.midi module"),
               "the gated call explains itself and names the module");
        check (joined.contains ("Scripting Modules"), "…and says where to turn it on");
        check (host.logs.contains ("clamped 3"), "a declared module still works");
        check (host.logs.contains ("has-midi false"), "ce.has() reports a module the panel left off");
        check (host.logs.contains ("has-math true"), "ce.has() reports a module the panel declared");
        check (host.logs.contains ("modules 2"), "ce.modules lists only what is enabled (ce.core + ce.math)");

        // Turning the module back on restores the REAL function, not a second stub.
        runtime.setEnabledModules ({ "ce.math", "ce.midi" });
        host.logs.clear(); host.ccSends.clear();
        runtime.runAction ("onGated", juce::var());
        check (host.ccSends.size() == 1 && host.ccSends[0] == "1:74:100",
               "enabling the module restores the real implementation");
        check (host.logs.contains ("has-midi true"), "…and ce.has() agrees");

        // Declaring nothing is NOT declaring none: a panel written before modules existed, or one
        // whose list was never filled in, keeps the whole surface.
        runtime.setEnabledModules ({});
        host.logs.clear(); host.ccSends.clear();
        runtime.runAction ("onGated", juce::var());
        check (host.ccSends.size() == 1, "an empty declaration leaves every module on");

        // The same gate, in the other engine. JS gets one QuickJS engine per script, so this proves
        // the per-script application path rather than Lua's shared-state one.
        juce::Array<juce::var> jsGate;
        jsGate.add (makeScript ("gatejs", "javascript", "panel", "onGatedJs", "*",
            "function onGatedJs(){ sendCC(1, 74, 100); log('has-midi ' + ce.has('ce.midi')); }"));
        runtime.setEnabledModules ({ "ce.math" });
        runtime.loadScripts (juce::var (jsGate));
        host.logs.clear(); host.ccSends.clear();
        runtime.runAction ("onGatedJs", juce::var());
        check (host.ccSends.isEmpty(), "the JS engine gates an undeclared module too");
        check (host.logs.joinIntoString ("\n").contains ("needs the ce.midi module"),
               "…with the same sentence the Lua engine uses");
        check (host.logs.contains ("has-midi false"), "…and the same ce.has() answer");

        runtime.setEnabledModules ({});   // leave the runtime ungated for anything after this
    }

    // modulesFromPanel: the panel document is where the list comes from.
    {
        auto panel = juce::JSON::parse (R"({ "scripting": { "modules": ["ce.midi", "ce.time"] } })");
        const auto ids = ScriptRuntime::modulesFromPanel (panel);
        check (ids.size() == 2 && ids[0] == "ce.midi" && ids[1] == "ce.time",
               "modulesFromPanel reads scripting.modules");
        check (ScriptRuntime::modulesFromPanel (juce::JSON::parse (R"({ "scripting": {} })")).isEmpty(),
               "a panel with no module list reads as ungated, not as none");
        check (ScriptRuntime::modulesFromPanel (juce::var()).isEmpty(),
               "so does a panel that isn't an object at all");
    }

    // 15) third-party modules — ce.ext.* (design doc §8) ------------------------------------------
    // A module installs into the app and the exporter bakes a copy into the panel, so the shipped
    // plugin needs no install to read from. Here it arrives the way it arrives in the player: as
    // `scripting.extensions` on the panel document, handed to setExtensionModules.
    {
        auto ext = juce::JSON::parse (R"JSON([{
          "id": "ce.ext.roland_sysex",
          "version": "1.0",
          "runtime": "any",
          "requires": ["ce.core", "ce.midi"],
          "summary": "Roland address/checksum helpers.",
          "members": [
            { "id": "rolandAddress", "name": "address", "signature": "rolandAddress(a,b,c,d)" },
            { "id": "rolandPack",    "name": "pack",    "signature": "rolandPack(addr, data)" }
          ],
          "prelude": {
            "lua": "function rolandAddress(a,b,c,d) return {a,b,c,d} end\nfunction rolandPack(addr, data)\n  local body = {}\n  for i=1,#addr do body[#body+1] = addr[i] end\n  for i=1,#data do body[#body+1] = data[i] end\n  body[#body+1] = checksum(\"roland\", body)\n  return body\nend\n",
            "javascript": "function rolandAddress(a,b,c,d){ return [a,b,c,d]; }\nfunction rolandPack(addr, data){ var body = addr.concat(data); body.push(checksum('roland', body)); return body; }\n"
          }
        }])JSON");

        juce::Array<juce::var> extScripts;
        extScripts.add (makeScript ("ext", "lua", "panel", "onExt", "*",
            "function onExt()\n"
            "  local a = ce.ext.roland_sysex.address(0x19, 0x01, 0x00, 0x00)\n"
            "  log(\"addr \" .. tostring(#a) .. \" \" .. tostring(a[1]))\n"
            "  local body = rolandPack(a, {0x40})\n"
            "  log(\"packed \" .. tostring(#body) .. \" sum \" .. tostring(body[#body]))\n"
            "  log(\"has \" .. tostring(ce.has(\"ce.ext.roland_sysex\")))\n"
            "end\n"));

        runtime.setExtensionModules (ext);
        runtime.setEnabledModules ({});
        runtime.loadScripts (juce::var (extScripts));

        host.logs.clear();
        runtime.runAction ("onExt", juce::var());
        check (host.logs.contains ("addr 4 25"), "an installed module's members answer at ce.ext.<id>.<name>");
        // 0x19+0x01+0x00+0x00+0x40 = 0x5A; the Roland checksum is (128 - 90) % 128 = 38.
        check (host.logs.contains ("packed 6 sum 38"),
               "…and the flat spelling works too, and it can call a built-in (checksum) from ce.midi");
        check (host.logs.contains ("has true"), "ce.has() reports an installed module");

        // The gate applies to a third-party module exactly as it does to a built-in one.
        runtime.setEnabledModules ({ "ce.midi" });
        host.logs.clear();
        runtime.runAction ("onExt", juce::var());
        check (host.logs.joinIntoString ("\n").contains ("needs the ce.ext.roland_sysex module"),
               "a module the panel did not enable is gated like any other");

        runtime.setEnabledModules ({ "ce.midi", "ce.ext.roland_sysex" });
        host.logs.clear();
        runtime.runAction ("onExt", juce::var());
        check (host.logs.contains ("packed 6 sum 38"), "enabling it restores the real implementation");

        // The same module, in the other engine. Its JS prelude is separate source, so this is what
        // proves a module really is cross-runtime rather than Lua-shaped.
        juce::Array<juce::var> jsExt;
        jsExt.add (makeScript ("extjs", "javascript", "panel", "onExtJs", "*",
            "function onExtJs(){ var b = ce.ext.roland_sysex.pack([0x19,1,0,0],[0x40]); "
            "log('js ' + b.length + ' sum ' + b[b.length-1]); }"));
        runtime.setEnabledModules ({});
        runtime.loadScripts (juce::var (jsExt));
        host.logs.clear();
        runtime.runAction ("onExtJs", juce::var());
        check (host.logs.contains ("js 6 sum 38"), "the same module computes the same bytes in JS");

        // A module that ships no Python is SKIPPED there, not an error — and the engines that do
        // carry it are unaffected. (Python is not built into this test binary; the equivalent for
        // an engine with no source is asserted by the skip path being taken for it above.)
        auto luaOnly = juce::JSON::parse (R"JSON([{
          "id": "ce.ext.lua_only", "version": "1.0", "runtime": "any",
          "members": [ { "id": "luaOnlyThing", "name": "thing" } ],
          "prelude": { "lua": "function luaOnlyThing() return 7 end\n" }
        }])JSON");
        runtime.setExtensionModules (luaOnly);
        juce::Array<juce::var> mixed;
        mixed.add (makeScript ("m1", "lua", "panel", "onLua", "*",
            "function onLua() log(\"lua \" .. tostring(ce.ext.lua_only.thing())) end\n"));
        mixed.add (makeScript ("m2", "javascript", "panel", "onJs", "*",
            "function onJs(){ log('js ' + (typeof ce.ext === 'undefined' || !ce.ext.lua_only ? 'absent' : 'present')); }"));
        runtime.loadScripts (juce::var (mixed));
        host.logs.clear();
        runtime.runAction ("onLua", juce::var());
        runtime.runAction ("onJs", juce::var());
        check (host.logs.contains ("lua 7"), "a module runs in the language it ships");
        check (host.logs.contains ("js absent"), "…and is honestly absent from the one it does not");

        // A broken module is skipped, and does not take the rest of the prelude down with it.
        auto broken = juce::JSON::parse (R"JSON([{
          "id": "ce.ext.broken", "version": "1.0", "runtime": "any",
          "members": [ { "id": "brokenThing", "name": "thing" } ],
          "prelude": { "lua": "function brokenThing( -- unclosed\n" }
        }])JSON");
        runtime.setExtensionModules (broken);
        juce::Array<juce::var> after;
        after.add (makeScript ("a1", "lua", "panel", "onAfter", "*",
            "function onAfter() log(\"still \" .. tostring(clamp(9, 0, 3))) end\n"));
        runtime.loadScripts (juce::var (after));
        host.logs.clear();
        runtime.runAction ("onAfter", juce::var());
        check (host.logs.contains ("still 3"), "a module that will not parse is skipped, not fatal");

        runtime.setExtensionModules (juce::var());   // leave the runtime clean for anything after
    }

    // The SHIPPED reference module, loaded from the actual .cemodule file rather than a copy
    // pasted in here. CE/web/test/extensionModules.test.js runs the same file through the WebView
    // runtime and asserts the same bytes, so one artifact is checked in three of the four runtimes.
    // (__FILE__ resolves the repo layout without needing a build-system define.)
    {
        const auto moduleFile = juce::File (__FILE__).getParentDirectory()   // CE/tests
                                    .getParentDirectory()                     // CE
                                    .getChildFile ("profiles").getChildFile ("modules")
                                    .getChildFile ("ce.ext.roland_sysex.cemodule");
        if (! moduleFile.existsAsFile())
        {
            check (false, "the reference module is where the docs say it is ("
                          + moduleFile.getFullPathName() + ")");
        }
        else
        {
            juce::Array<juce::var> one;
            one.add (juce::JSON::parse (moduleFile.loadFileAsString()));
            runtime.setExtensionModules (juce::var (one));
            runtime.setEnabledModules ({});

            juce::Array<juce::var> refScripts;
            refScripts.add (makeScript ("ref", "lua", "panel", "onRef", "*",
                "function onRef()\n"
                "  local a = ce.ext.roland_sysex.address(0x19, 0x01, 0x00, 0x00)\n"
                "  local body = ce.ext.roland_sysex.pack(a, {0x40})\n"
                "  log(\"lua \" .. table.concat(body, \",\"))\n"
                "  local back = ce.ext.roland_sysex.unpack(body)\n"
                "  log(\"valid \" .. tostring(back.valid) .. \" data \" .. tostring(back.data[1]))\n"
                "end\n"));
            refScripts.add (makeScript ("refjs", "javascript", "panel", "onRefJs", "*",
                "function onRefJs(){ var b = ce.ext.roland_sysex.pack("
                "ce.ext.roland_sysex.address(0x19,1,0,0), [0x40]); log('js ' + b.join(',')); }"));
            runtime.loadScripts (juce::var (refScripts));

            host.logs.clear();
            runtime.runAction ("onRef", juce::var());
            runtime.runAction ("onRefJs", juce::var());
            // 0x19 + 0x01 + 0x40 = 90; the Roland checksum is (128 - 90) % 128 = 38.
            check (host.logs.contains ("lua 25,1,0,0,64,38"),
                   "the shipped ce.ext.roland_sysex packs the documented bytes in Lua");
            check (host.logs.contains ("js 25,1,0,0,64,38"),
                   "…and the identical bytes in JavaScript, from the same file");
            check (host.logs.contains ("valid true data 64"), "…and reads its own message back");

            runtime.setExtensionModules (juce::var());
        }
    }

    // 16) ce.device reads (design doc §6 phase 2) -------------------------------------------------
    // Four verbs over ONE host primitive, so the shape a script sees is assembled in the prelude
    // and no engine can invent a different parameter descriptor.
    {
        juce::Array<juce::var> devScripts;
        devScripts.add (makeScript ("dev", "lua", "panel", "onDev", "*",
            "function onDev()\n"
            "  local p = ce.device.profile()\n"
            "  log(\"profile \" .. tostring(p and p.name))\n"
            "  log(\"connected \" .. tostring(ce.device.connected()))\n"
            "  log(\"other \" .. tostring(ce.device.connected(\"aux\")))\n"
            "  local all = ce.device.parameters() or {}\n"
            "  log(\"count \" .. tostring(#all) .. \" first \" .. tostring(all[1] and all[1].id))\n"
            "  local filt = ce.device.parameters({ group = \"Filter\" }) or {}\n"
            "  log(\"filter \" .. tostring(#filt))\n"
            "  local one = ce.device.parameter(\"resonance\")\n"
            "  log(\"one \" .. tostring(one and one.name) .. \" max \" .. tostring(one and one.max))\n"
            "  log(\"absent \" .. tostring(ce.device.parameter(\"nope\") == nil))\n"
            "end\n"));
        devScripts.add (makeScript ("devjs", "javascript", "panel", "onDevJs", "*",
            "function onDevJs(){\n"
            "  var p = ce.device.profile();\n"
            "  log('js profile ' + (p ? p.name : 'nil'));\n"
            "  log('js count ' + ce.device.parameters().length);\n"
            "  log('js one ' + ce.device.parameter('cutoff').name);\n"
            "  log('js absent ' + (ce.device.parameter('nope') === null || ce.device.parameter('nope') === undefined));\n"
            "  log('js connected ' + ce.device.connected());\n"
            "}"));
        runtime.setEnabledModules ({});
        runtime.loadScripts (juce::var (devScripts));

        host.logs.clear(); host.deviceQueries.clear();
        runtime.runAction ("onDev", juce::var());
        check (host.logs.contains ("profile Test CC Synth"), "ce.device.profile() reads the mapped profile");
        check (host.logs.contains ("connected true"), "ce.device.connected() answers for the default role");
        check (host.logs.contains ("other false"), "…and for a role that is not ready");
        check (host.logs.contains ("count 3 first cutoff"), "ce.device.parameters() returns the descriptors");
        check (host.logs.contains ("filter 2"), "…and narrows by group");
        check (host.logs.contains ("one Filter Resonance max 127"), "ce.device.parameter() finds one by id");
        check (host.logs.contains ("absent true"), "…and returns nil for one the profile does not have");
        check (host.deviceQueries.contains ("profile:mainSynth"),
               "the role defaults to mainSynth rather than being left empty");

        host.logs.clear();
        runtime.runAction ("onDevJs", juce::var());
        check (host.logs.contains ("js profile Test CC Synth"), "the same reads in JavaScript");
        check (host.logs.contains ("js count 3"), "…returning the same descriptors");
        check (host.logs.contains ("js one Filter Cutoff"), "…and the same lookup");
        check (host.logs.contains ("js absent true"), "…and the same nil for an unknown id");
        check (host.logs.contains ("js connected true"), "…and the same connection answer");

        // No device host: the reads must degrade to nil / empty, NOT to a plausible-looking lie.
        host.deviceHost = false;
        host.logs.clear();
        runtime.runAction ("onDev", juce::var());
        check (host.logs.contains ("profile nil"), "with no device host, profile() is nil");
        check (host.logs.contains ("connected false"), "…connected() is false");
        check (host.logs.contains ("count 0 first nil"),
               "…and parameters() is an EMPTY LIST, so iterating it is still safe");
        host.deviceHost = true;

        // And they are gated like any other ce.device member. A gated call returns nil — the
        // module is off, so there is no answer to give, and the notice says which module to turn
        // on. (That is why the documented "returns an empty list" holds only while it is enabled.)
        juce::Array<juce::var> gatedDev;
        gatedDev.add (makeScript ("devgate", "lua", "panel", "onDevGate", "*",
            "function onDevGate()\n"
            "  log(\"gated \" .. tostring(ce.device.profile()))\n"
            "end\n"));
        runtime.setEnabledModules ({ "ce.midi" });
        runtime.loadScripts (juce::var (gatedDev));
        host.logs.clear();
        runtime.runAction ("onDevGate", juce::var());
        check (host.logs.contains ("gated nil"),
               "a gated read yields nil rather than no value at all — tostring() of it must not throw");
        check (host.logs.joinIntoString ("\n").contains ("deviceProfile() needs the ce.device module"),
               "…and says which module to enable");
        runtime.setEnabledModules ({});
    }

    // 17) ce.time (design doc §6 phase 3) ---------------------------------------------------------
    // Reads plus pure arithmetic on top of one transport snapshot. The conversions are the point:
    // beatsToMs is the delay-time calculation a synth panel needs most, and it has to give the same
    // number in every runtime or a panel exported from the editor drifts.
    {
        juce::Array<juce::var> timeScripts;
        timeScripts.add (makeScript ("time", "lua", "panel", "onTime", "*",
            "function onTime()\n"
            "  log(\"bpm \" .. tostring(tempo()))\n"
            "  log(\"playing \" .. tostring(isPlaying()))\n"
            "  local t = ce.time.transport()\n"
            "  log(\"bar \" .. tostring(t.bar) .. \" beat \" .. tostring(t.beat) .. \" of \" .. tostring(t.beatsPerBar))\n"
            "  log(\"valid \" .. tostring(t.valid) .. \" src \" .. tostring(t.source))\n"
            "  local function fmt(v) if v == nil then return \"nil\" end return string.format(\"%.3f\", v) end\n"
            "  log(\"dotted \" .. fmt(beatsToMs(0.75)))\n"
            "  log(\"back \" .. fmt(msToBeats(375)))\n"
            "  log(\"at90 \" .. fmt(beatsToMs(1, 90)))\n"
            "  ce.time.syncTimer(\"step\", 0.25)\n"
            "end\n"));
        timeScripts.add (makeScript ("timejs", "javascript", "panel", "onTimeJs", "*",
            "function onTimeJs(){\n"
            "  var t = ce.time.transport();\n"
            "  log('js bar ' + t.bar + ' beat ' + t.beat);\n"
            "  log('js dotted ' + beatsToMs(0.75).toFixed(3));\n"
            "  log('js bpm ' + tempo() + ' playing ' + isPlaying());\n"
            "}"));
        runtime.setEnabledModules ({});
        runtime.loadScripts (juce::var (timeScripts));

        // 120bpm, 4/4, sitting on beat 3 of bar 2 (beats counts quarter notes from the origin).
        host.transportBeats = 6.0;
        host.logs.clear(); host.timerOps.clear();
        runtime.runAction ("onTime", juce::var());
        check (host.logs.contains ("bpm 120"), "tempo() reads the reported BPM");
        check (host.logs.contains ("playing true"), "isPlaying() reads the transport");
        check (host.logs.contains ("bar 2 beat 3 of 4"),
               "transport() derives a 1-based bar and beat from the beat position");
        check (host.logs.contains ("valid true src host"), "…and reports where the position came from");
        // A dotted eighth at 120bpm is 0.75 * 500ms = 375ms. This is THE number a delay-time
        // control needs, and it has to be identical in every runtime.
        check (host.logs.contains ("dotted 375.000"), "beatsToMs: a dotted eighth at 120bpm is 375ms");
        check (host.logs.contains ("back 0.750"), "msToBeats is its exact inverse");
        check (host.logs.contains ("at90 666.667"), "…and an explicit bpm overrides the reported one");
        check (host.timerOps.contains ("start:step:125"),
               "syncTimer arms a real timer with the musical interval (a sixteenth at 120bpm = 125ms)");

        host.logs.clear();
        runtime.runAction ("onTimeJs", juce::var());
        check (host.logs.contains ("js bar 2 beat 3"), "the same derivation in JavaScript");
        check (host.logs.contains ("js dotted 375.000"),
               "…and the same delay time, to the millisecond (formatted identically on purpose: "
               "Lua renders a float as 375.0 and JS as 375, and it is the VALUE that has to agree)");
        check (host.logs.contains ("js bpm 120 playing true"), "…and the same reads");

        // NOTHING REPORTING A TRANSPORT. The panel must not be handed an invented 120bpm: tempo()
        // is nil, the conversions are nil, and syncTimer says why it did not arm.
        host.transportValid = false;
        host.logs.clear(); host.timerOps.clear();
        runtime.runAction ("onTime", juce::var());
        check (host.logs.contains ("bpm nil"), "with no transport, tempo() is nil rather than a guess");
        check (host.logs.contains ("playing false"), "…isPlaying() is false");
        check (host.logs.contains ("valid false src none"), "…and transport() says the position is not a measurement");
        check (host.logs.contains ("dotted nil"), "…the conversions are nil, not a number computed from nothing");
        check (host.timerOps.isEmpty(), "…and syncTimer arms nothing");
        check (host.logs.joinIntoString ("\n").contains ("no tempo is being reported"),
               "…having said so");
        host.transportValid = true;

        // A stopped transport still has a tempo and a position — stopped is not unknown.
        host.transportPlaying = false;
        host.logs.clear();
        runtime.runAction ("onTime", juce::var());
        check (host.logs.contains ("playing false") && host.logs.contains ("bpm 120"),
               "a stopped transport still reports its tempo");
        host.transportPlaying = true;

        // The time events are declared and dispatchable — the runtime routes them like any other.
        // One script per event: dispatchEvent routes by the script's DECLARED event, so a single
        // script declaring onBeat would never receive onBar however many functions it defines.
        juce::Array<juce::var> beatScripts;
        beatScripts.add (makeScript ("beat", "lua", "panel", "onBeat", "*",
            "function onBeat(t) log(\"beat \" .. tostring(t.bar) .. \":\" .. tostring(t.beat)) end\n"));
        beatScripts.add (makeScript ("bar", "lua", "panel", "onBar", "*",
            "function onBar(t) log(\"bar \" .. tostring(t.bar)) end\n"));
        beatScripts.add (makeScript ("tr", "lua", "panel", "onTransport", "*",
            "function onTransport(t) log(\"transport \" .. tostring(t.playing)) end\n"));
        runtime.loadScripts (juce::var (beatScripts));
        host.logs.clear();
        {
            // ONE var, reused. juce::DynamicObject is reference-counted and starts at zero, so each
            // temporary juce::var(o) would take the last reference with it and free the object —
            // the second dispatch would then read freed memory.
            auto* o = new juce::DynamicObject();
            o->setProperty ("bar", 3); o->setProperty ("beat", 1); o->setProperty ("playing", true);
            const juce::var payload (o);
            runtime.dispatchEvent ("onBeat", "panel", payload);
            runtime.dispatchEvent ("onBar", "panel", payload);
            runtime.dispatchEvent ("onTransport", "panel", payload);
        }
        check (host.logs.contains ("beat 3:1"), "onBeat reaches a handler that declares it");
        check (host.logs.contains ("bar 3"), "onBar too");
        check (host.logs.contains ("transport true"), "and onTransport");
    }

    // 18) ce.panel structure (design doc §6 phase 4) ----------------------------------------------
    // Panel view only, and not by choice: creating a control needs a renderer. Window-closed the
    // verbs must EXPLAIN that rather than being undefined globals, and onPanelBuild must never
    // fire here at all — a build phase that half-ran with no renderer is worse than one that
    // did not run.
    {
        juce::Array<juce::var> structScripts;
        structScripts.add (makeScript ("struct", "lua", "panel", "onStruct", "*",
            "function onStruct()\n"
            "  ce.panel.create(\"Knob\", { name = \"osc1\" })\n"
            "  log(\"created \" .. tostring(ce.panel.create(\"Knob\", { name = \"osc2\" })))\n"
            "  log(\"found \" .. tostring(ce.panel.find()))\n"
            "end\n"));
        structScripts.add (makeScript ("build", "lua", "panel", "onPanelBuild", "*",
            "function onPanelBuild() log(\"BUILD RAN\") end\n"));
        runtime.setEnabledModules ({});
        runtime.loadScripts (juce::var (structScripts));

        host.logs.clear();
        runtime.runAction ("onStruct", juce::var());
        const auto said = host.logs.joinIntoString ("\n");
        check (said.contains ("panel window open"),
               "a structure verb window-closed says it needs the panel view");
        check (said.contains ("created nil"),
               "…and returns nil, so a script that checks the result sees the truth");

        // onPanelBuild is declared webview-only, so the window-closed runtime must not have it in
        // its handler list at all — not fire-and-do-nothing, never fire.
        host.logs.clear();
        runtime.onPanelLoad();
        runtime.onPanelReady (true);
        check (! host.logs.contains ("BUILD RAN"),
               "onPanelBuild never fires window-closed — the lifecycle there has no build phase");
    }

    // 19) ce.draw (design doc §6 phase 5) ---------------------------------------------------------
    // Drawing needs a surface, and there is none with the window shut. Window-closed the verbs must
    // EXPLAIN that rather than being undefined globals, and onDraw must never fire here at all.
    {
        juce::Array<juce::var> drawScripts;
        drawScripts.add (makeScript ("draw", "lua", "component", "onDrawTest", "screen",
            "function onDrawTest()\n"
            "  ce.draw.clear()\n"
            "  ce.draw.stroke(\"#5B9BD5\", 2)\n"
            "  log(\"line \" .. tostring(ce.draw.line(0, 0, 100, 0)))\n"
            "end\n"));
        drawScripts.add (makeScript ("ondraw", "lua", "component", "onDraw", "screen",
            "function onDraw(info) log(\"DRAW RAN\") end\n"));
        runtime.setEnabledModules ({});
        runtime.loadScripts (juce::var (drawScripts));

        host.logs.clear();
        runtime.runAction ("onDrawTest", juce::var());
        const auto drew = host.logs.joinIntoString ("\n");
        check (drew.contains ("panel window open"),
               "a draw verb window-closed says it needs the panel view");
        check (host.logs.contains ("line nil"),
               "…and returns nil, so a script that checks the result sees the truth");

        // onDraw never fires window-closed. That guarantee is "no runtime RAISES it" — the
        // lifecycle does not, and no event source does — rather than "the dispatcher refuses it":
        // ScriptRuntime::dispatchEvent routes purely by a script's declared event and knows
        // nothing about which hooks are webview-only. So the thing to assert is that running the
        // whole window-closed lifecycle leaves the handler untouched.
        host.logs.clear();
        runtime.onPanelLoad();
        runtime.onPanelReady (true);
        runtime.onPanelClose();
        check (! host.logs.contains ("DRAW RAN"),
               "the window-closed lifecycle never raises onDraw — there is no surface to paint on");
    }

    // 20) ce.anim + ce.ui (design doc §6 phase 6) --------------------------------------------------
    // ce.anim is CROSS-RUNTIME: a sweep triggered by a note has to work with the panel shut. The
    // WebView runs the same two formulas, and the fixture below is the one both are pinned to —
    // CE/web/test/scriptAnim.test.js asserts these exact numbers.
    {
        // The formulas first, directly. If these drift from the JS pair, every animation drifts.
        check (std::abs (ScriptRuntime::animationEase (0.5, "linear") - 0.5) < 1e-9, "ease linear(0.5) = 0.5");
        check (std::abs (ScriptRuntime::animationEase (0.5, "exp") - 0.25) < 1e-9, "ease exp(0.5) = 0.25");
        check (std::abs (ScriptRuntime::animationEase (0.25, "log") - 0.5) < 1e-9, "ease log(0.25) = 0.5");
        check (std::abs (ScriptRuntime::animationEase (0.5, "s") - 0.5) < 1e-9, "ease s(0.5) = 0.5");
        check (std::abs (ScriptRuntime::animationEase (2.0, "linear") - 1.0) < 1e-9, "progress is clamped past the end");
        check (std::abs (ScriptRuntime::animationSpring (1.0, 6.0, 12.0) - 1.0) < 1e-12,
               "a spring lands EXACTLY on its target, never near it");

        juce::Array<juce::var> animScripts;
        animScripts.add (makeScript ("anim", "lua", "panel", "onSweep", "*",
            "function onSweep()\n"
            "  ce.anim.to(\"cutoff\", 100, { duration = 1000, curve = \"linear\", from = 0 })\n"
            "  log(\"running \" .. tostring(ce.anim.running(\"cutoff\")))\n"
            "  log(\"other \" .. tostring(ce.anim.running(\"resonance\")))\n"
            "end\n"
            "function onCancel() ce.anim.stop(\"cutoff\") end\n"));
        runtime.setEnabledModules ({});
        runtime.loadScripts (juce::var (animScripts));

        host.logs.clear();
        runtime.tickAnimations (0.0);          // establish the clock before anything starts
        runtime.runAction ("onSweep", juce::var());
        check (host.logs.contains ("running true"), "ce.anim.running() sees the animation it just started");
        check (host.logs.contains ("other false"), "…and only that one");

        // A linear 0 -> 100 over 1000ms. These are the numbers the WebView is pinned to as well.
        runtime.tickAnimations (250.0);
        check (std::abs ((double) host.values["cutoff"] - 25.0) < 1e-9, "linear ramp: 25% in, value is 25");
        runtime.tickAnimations (500.0);
        check (std::abs ((double) host.values["cutoff"] - 50.0) < 1e-9, "…50% in, value is 50");
        runtime.tickAnimations (1000.0);
        check (std::abs ((double) host.values["cutoff"] - 100.0) < 1e-9, "…and it ends exactly on the target");
        check (! runtime.animationRunning ("cutoff"), "a finished animation stops running");

        // Starting a second animation on the same path REPLACES the first — a value has one
        // destination, and two writers on one path is a fight nobody wins.
        runtime.tickAnimations (2000.0);
        runtime.startAnimation ("to", "cutoff", 0.0, juce::var());
        runtime.startAnimation ("to", "cutoff", 50.0, juce::var());
        runtime.tickAnimations (2000.0 + 300.0);   // 300ms is the default duration
        check (std::abs ((double) host.values["cutoff"] - 50.0) < 1e-9,
               "the second animation replaced the first rather than fighting it");

        // stop() leaves the value where it got to — it does not snap to the target or revert.
        runtime.tickAnimations (3000.0);
        host.values["cutoff"] = juce::var (0.0);
        runtime.startAnimation ("to", "cutoff", 100.0, juce::JSON::parse (R"JSON({"duration":1000,"from":0})JSON"));
        runtime.tickAnimations (3400.0);
        const double atStop = (double) host.values["cutoff"];
        runtime.runAction ("onCancel", juce::var());
        runtime.tickAnimations (3900.0);
        check (std::abs ((double) host.values["cutoff"] - atStop) < 1e-9,
               "stop() leaves the value where it got to");
        check (! runtime.animationRunning(), "…and nothing is running afterwards");

        // An envelope through the Lua and JavaScript preludes: the shape is sampled there, with
        // mapCurve(), and moved here. The samplers called map(), which no prelude defines, so both
        // stopped with an error and the move never started (Python's case is in its own tests).
        for (const auto& [language, source] : std::vector<std::pair<const char*, juce::String>> {
                 { "lua", "function onEnvelope()\n"
                          "  log('started ' .. tostring(ce.anim.envelope('cutoff',\n"
                          "    { { x = 0, y = 0 }, { x = 0.5, y = 1 }, { x = 1, y = 0 } },\n"
                          "    { duration = 1000, from = 0, to = 100 })))\n"
                          "end\n" },
                 { "javascript", "function onEnvelope() {\n"
                          "  log('started ' + ce.anim.envelope('cutoff',\n"
                          "    [{ x: 0, y: 0 }, { x: 0.5, y: 1 }, { x: 1, y: 0 }],\n"
                          "    { duration: 1000, from: 0, to: 100 }));\n"
                          "}\n" } })
        {
            juce::Array<juce::var> envelopeScripts;
            envelopeScripts.add (makeScript ("envelope", language, "panel", "onEnvelope", "*", source));
            runtime.loadScripts (juce::var (envelopeScripts));
            host.logs.clear();
            host.values["cutoff"] = juce::var (0.0);
            runtime.tickAnimations (10000.0);
            runtime.runAction ("onEnvelope", juce::var());
            check (host.logs.contains ("started true"),
                   juce::String (language) + ": ce.anim.envelope starts a move (got " + host.logs.joinIntoString (" | ") + ")");
            runtime.tickAnimations (10250.0);
            check (std::abs ((double) host.values["cutoff"] - 50.0) < 0.5,
                   juce::String (language) + ": the prelude samples the shape, so the value climbs: 50 a quarter of the way in");
            runtime.tickAnimations (10500.0);
            check (std::abs ((double) host.values["cutoff"] - 100.0) < 0.5, juce::String (language) + ": …peaks halfway");
            runtime.tickAnimations (11000.0);
            check (std::abs ((double) host.values["cutoff"]) < 0.5, juce::String (language) + ": …and comes back down to 0");
            runtime.stopAnimation();
        }

        // A point the sampler cannot place starts nothing, in the WebView runtime's words: one whose x
        // is written out of 100 was never reached, so the shape played was a sliver of the one
        // written, and one that is not a number was dropped. Both went without a word. The words are
        // held to the WebView's in scriptPreludeAgreement.test.js; these are the real engines.
        for (const auto& [language, source] : std::vector<std::pair<const char*, juce::String>> {
                 { "lua", "function onEnvelope()\n"
                          "  log('started ' .. tostring(ce.anim.envelope('cutoff', { { x = 0, y = 0 }, { x = 50, y = 1 } })))\n"
                          "  log('started ' .. tostring(ce.anim.envelope('cutoff', { { 0, 0 }, { 1, 'high' } })))\n"
                          "  log('started ' .. tostring(ce.anim.envelope('cutoff', { { x = 0, y = 0 } })))\n"
                          "end\n" },
                 { "javascript", "function onEnvelope() {\n"
                          "  log('started ' + ce.anim.envelope('cutoff', [{ x: 0, y: 0 }, { x: 50, y: 1 }]));\n"
                          "  log('started ' + ce.anim.envelope('cutoff', [[0, 0], [1, 'high']]));\n"
                          "  log('started ' + ce.anim.envelope('cutoff', [{ x: 0, y: 0 }]));\n"
                          "}\n" } })
        {
            juce::Array<juce::var> envelopeScripts;
            envelopeScripts.add (makeScript ("envelope", language, "panel", "onEnvelope", "*", source));
            runtime.loadScripts (juce::var (envelopeScripts));
            host.logs.clear();
            host.levelled.clear();
            runtime.runAction ("onEnvelope", juce::var());
            check (host.levelled.joinIntoString (" | ")
                       == "error:ce.anim.envelope: the x of point 2 of 2 is a number from 0 to 1, and 50 is not, so nothing was "
                          "started. If you meant 50 out of 100, write 0.5. | "
                          "error:ce.anim.envelope: the y of point 2 of 2 is a number, and \"high\" is not, so nothing was started."
                          // Too few points is an error too, as every rejection is (it was a plain line); the dash
                          // needs CharPointer_UTF8, as a plain literal is read as ASCII.
                          + juce::String (juce::CharPointer_UTF8 (" | error:ce.anim.envelope(path, points): needs at least two points, "
                                                                  "each { x, y } in 0..1 — nothing was started.")),
                   juce::String (language) + ": a point the sampler cannot place is refused in the WebView's words (got "
                       + host.levelled.joinIntoString (" | ") + ")");
            check (host.logs.contains ("ce.anim.envelope(path, points): needs at least two points, each { x, y } in 0..1 — nothing was started."),
                   juce::String (language) + ": too few points is a note, in the same words (got " + host.logs.joinIntoString (" | ") + ")");
            int answeredFalse = 0;
            for (const auto& line : host.logs) answeredFalse += line == "started false" ? 1 : 0;
            check (answeredFalse == 3 && ! host.logs.contains ("started true") && ! runtime.animationRunning ("cutoff"),
                   juce::String (language) + ": …and nothing was started, each call answering false (got "
                       + host.logs.joinIntoString (" | ") + ")");
        }

        // ce.ui is webview-only: window-closed the verbs must explain themselves.
        juce::Array<juce::var> uiScripts;
        uiScripts.add (makeScript ("ui", "lua", "panel", "onSay", "*",
            "function onSay() ce.ui.notify(\"hello\") ce.ui.status(\"busy\") end\n"));
        runtime.loadScripts (juce::var (uiScripts));
        host.logs.clear(); host.uiMessages.clear();
        runtime.runAction ("onSay", juce::var());
        check (host.uiMessages.isEmpty(), "ce.ui does nothing window-closed…");
        check (host.logs.joinIntoString ("\n").contains ("panel window open"),
               "…and says why rather than being an undefined global");
    }

    // 21) onError (design doc §6 phase 4) ---------------------------------------------------------
    // A panel reporting its own failures. Two rules that the tests below pin, because both are easy
    // to lose in a refactor: the LOG always happens (onError is in addition, never instead), and an
    // error raised inside onError is logged once and NOT re-dispatched.
    {
        juce::Array<juce::var> errScripts;
        errScripts.add (makeScript ("boom", "lua", "panel", "onBoom", "*",
            "function onBoom() error(\"kaboom\") end\n"));
        errScripts.add (makeScript ("watch", "lua", "panel", "onError", "*",
            "function onError(info)\n"
            "  log(\"CAUGHT \" .. info.script .. \"|\" .. info.scriptId .. \"|\" .. info.phase\n"
            "      .. \"|\" .. info.event .. \"|\" .. tostring(string.find(info.message, \"kaboom\") ~= nil))\n"
            "end\n"));
        runtime.loadScripts (juce::var (errScripts));

        host.logs.clear(); errors.clear();
        runtime.runAction ("onBoom", juce::var());
        const auto caught = host.logs.joinIntoString ("\n");
        check (caught.contains ("CAUGHT "), "onError reached a handler that declares it");
        check (caught.contains ("|boom|dispatch|"),
               "…carrying the failing script's id and the phase it failed in");
        check (caught.contains ("|onBoom|true"),
               "…the event it was raised from, and the message that was logged");
        check (errors.joinIntoString ("\n").contains ("kaboom"),
               "the error is STILL logged — onError is in addition to the log, never instead of it");

        // The re-entry guard. A reporter that throws is logged once and never re-dispatched: were
        // it re-dispatched, the second failure would call the same broken reporter, and so on.
        juce::Array<juce::var> loopScripts;
        loopScripts.add (makeScript ("boom", "lua", "panel", "onBoom", "*",
            "function onBoom() error(\"kaboom\") end\n"));
        loopScripts.add (makeScript ("bad", "lua", "panel", "onError", "*",
            "function onError(info) log(\"REPORTING\") error(\"reporter is broken\") end\n"));
        runtime.loadScripts (juce::var (loopScripts));

        host.logs.clear(); errors.clear();
        runtime.runAction ("onBoom", juce::var());
        int reported = 0;
        for (const auto& l : host.logs) if (l.contains ("REPORTING")) ++reported;
        check (reported == 1, "a broken onError runs ONCE — it is not re-entered by its own failure");
        check (errors.joinIntoString ("\n").contains ("(in onError)"),
               "…and its failure is logged, marked as having come from the reporter");

        // Load-time errors are DEFERRED. The script that fails to compile is listed first on
        // purpose: dispatched eagerly, it would be reported to an onError that does not exist yet.
        juce::Array<juce::var> loadScripts;
        loadScripts.add (makeScript ("brokenload", "lua", "panel", "onNever", "*",
            "function ( -- unclosed\n"));
        loadScripts.add (makeScript ("watch", "lua", "panel", "onError", "*",
            "function onError(info) log(\"LOADFAIL \" .. info.scriptId .. \"|\" .. info.phase) end\n"));
        host.logs.clear();
        runtime.loadScripts (juce::var (loadScripts));
        check (host.logs.joinIntoString ("\n").contains ("LOADFAIL brokenload|load"),
               "a load failure is held until every script is loaded, then reported with phase 'load'");

        // No onError anywhere is not an error: the log is the whole contract in that case.
        juce::Array<juce::var> quiet;
        quiet.add (makeScript ("boom", "lua", "panel", "onBoom", "*",
            "function onBoom() error(\"kaboom\") end\n"));
        runtime.loadScripts (juce::var (quiet));
        host.logs.clear(); errors.clear();
        runtime.runAction ("onBoom", juce::var());
        check (errors.joinIntoString ("\n").contains ("kaboom"),
               "with no onError declared anywhere, the failure is still logged");

        // The hook is not Lua's. It is dispatched by handler presence, so a JS script watching a
        // Lua script's failure — the mixed-language case a real panel actually has — must work.
        juce::Array<juce::var> mixed;
        mixed.add (makeScript ("boom", "lua", "panel", "onBoom", "*",
            "function onBoom() error(\"kaboom\") end\n"));
        mixed.add (makeScript ("watchjs", "javascript", "panel", "onError", "*",
            "function onError(info) { log(\"JSCAUGHT \" + info.scriptId + \"|\" + info.phase); }"));
        runtime.loadScripts (juce::var (mixed));
        host.logs.clear(); errors.clear();
        runtime.runAction ("onBoom", juce::var());
        check (host.logs.joinIntoString ("\n").contains ("JSCAUGHT boom|dispatch"),
               "a JavaScript onError sees a Lua script's failure — the hook is the runtime's, not one engine's");
    }

    // 22) onPanelDestroy (design doc §6 phase 4 lifecycle, §17) -----------------------------------
    // Phase 5, and the whole point is that it is NOT onPanelClose. Closing is the view going away
    // while the scripts keep running — a plugin with its window shut is still playing. Destroying
    // is the scripts themselves going away.
    {
        juce::Array<juce::var> teardown;
        teardown.add (makeScript ("bye", "lua", "panel", "onPanelDestroy", "*",
            "function onPanelDestroy() log(\"BYE\") sendCC(1, 7, 0) end\n"));
        teardown.add (makeScript ("shut", "lua", "panel", "onPanelClose", "*",
            "function onPanelClose() log(\"SHUT\") end\n"));
        runtime.loadScripts (juce::var (teardown));

        // Closing the window does NOT destroy: the scripts go on running afterwards.
        host.logs.clear();
        runtime.onPanelClose();
        check (host.logs.contains ("SHUT"), "onPanelClose still fires when the view goes away");
        check (! host.logs.contains ("BYE"),
               "…and does NOT raise onPanelDestroy — a plugin with its window shut is still playing");

        // Destroying does. Everything still works while it runs: the CC below has to reach the host.
        host.logs.clear(); host.ccSends.clear();
        runtime.onPanelDestroy();
        check (host.logs.contains ("BYE"), "onPanelDestroy reaches a handler that declares it");
        check (host.ccSends.contains ("1:7:0"), "…and the host is still there to receive what it sends");

        // Exactly once per loaded set. A host that calls it at shutdown after something already
        // destroyed the set must not tell the scripts they are going away a second time.
        host.logs.clear();
        runtime.onPanelDestroy();
        check (! host.logs.contains ("BYE"), "a second call is a no-op — a set is destroyed once");

        // A reload destroys the outgoing set before loading the new one, so a panel switch raises
        // it without every host having to remember the call.
        runtime.loadScripts (juce::var (teardown));
        host.logs.clear();
        runtime.loadScripts (juce::var (teardown));
        check (host.logs.contains ("BYE"), "loading a new set destroys the old one first");

        // …and the newly loaded set is armed again rather than being considered already destroyed.
        host.logs.clear();
        runtime.onPanelDestroy();
        check (host.logs.contains ("BYE"), "…leaving the incoming set armed, not pre-destroyed");

        // Never opening the window is not a reason to skip the teardown: something that was never
        // shown was still loaded, and still holds whatever it took at load time.
        juce::Array<juce::var> neverShown;
        neverShown.add (makeScript ("bye", "lua", "panel", "onPanelDestroy", "*",
            "function onPanelDestroy() log(\"BYE\") end\n"));
        runtime.loadScripts (juce::var (neverShown));
        host.logs.clear();
        runtime.onPanelDestroy();
        check (host.logs.contains ("BYE"), "a window that never opened never closed — but it is still destroyed");

        // Loading nothing has nothing to destroy: firing for an empty set would make
        // "exactly once per loaded set" a lie the first time a panel has no scripts.
        runtime.loadScripts (juce::var (juce::Array<juce::var>()));
        host.logs.clear();
        runtime.onPanelDestroy();
        check (host.logs.isEmpty(), "an empty script set raises nothing");

        // A throw in the teardown is reported and the teardown completes — a failing handler must
        // not be able to keep the old set alive.
        juce::Array<juce::var> badBye;
        badBye.add (makeScript ("throws", "lua", "panel", "onPanelDestroy", "*",
            "function onPanelDestroy() error(\"teardown blew up\") end\n"));
        badBye.add (makeScript ("bye", "lua", "panel", "onPanelDestroy", "*",
            "function onPanelDestroy() log(\"BYE\") end\n"));
        runtime.loadScripts (juce::var (badBye));
        host.logs.clear(); errors.clear();
        runtime.onPanelDestroy();
        check (errors.joinIntoString ("\n").contains ("teardown blew up"), "a throw in teardown is reported");
        check (host.logs.contains ("BYE"), "…and the other scripts are still told");
        host.logs.clear();
        runtime.onPanelDestroy();
        check (host.logs.isEmpty(), "…and the set is still marked destroyed, not left half-alive");
    }

    // 23) ce.ui.dialog (design doc §18) -----------------------------------------------------------
    // The one webview-only verb that owes its caller something. A script asks a question and waits
    // in the callback; a callback that never runs leaves it waiting forever. So window-closed the
    // verb answers the only honest answer there is — nobody is here — rather than going quiet.
    {
        juce::Array<juce::var> askScripts;
        askScripts.add (makeScript ("ask", "lua", "panel", "onAsk", "*",
            "function onAsk()\n"
            "  local shown = ce.ui.dialog({ title = \"Overwrite?\", buttons = { \"Yes\", \"No\" } }, function(choice)\n"
            "    log(\"ANSWER \" .. tostring(choice))\n"
            "  end)\n"
            "  log(\"SHOWN \" .. tostring(shown))\n"
            "end\n"));
        askScripts.add (makeScript ("askjs", "javascript", "panel", "onAskJs", "*",
            "function onAskJs() {\n"
            "  var shown = ce.ui.dialog({ title: 'Overwrite?' }, function (choice) {\n"
            "    log('JS ANSWER ' + (choice === undefined ? 'nil' : choice));\n"
            "  });\n"
            "  log('JS SHOWN ' + shown);\n"
            "}"));
        askScripts.add (makeScript ("asknone", "lua", "panel", "onAskNone", "*",
            "function onAskNone() log(\"RET \" .. tostring(ce.ui.dialog({ title = \"Hi\" }))) end\n"));
        runtime.loadScripts (juce::var (askScripts));

        host.logs.clear(); errors.clear();
        runtime.runAction ("onAsk", juce::var());
        check (host.logs.joinIntoString ("\n").contains ("panel window open"),
               "dialog() window-closed says why it did nothing");
        check (host.logs.contains ("ANSWER nil"),
               "…and STILL calls the callback, with no answer — a script waiting on one is not left waiting");
        check (host.logs.contains ("SHOWN false"),
               "…and returns false, so a script can tell 'nobody answered' from 'nobody was asked'");

        // The callback ordering matters: it runs before dialog() returns here, because there is
        // nothing to wait for. A script must not assume otherwise, which is why it is asserted.
        const auto order = host.logs.indexOf ("ANSWER nil") < host.logs.indexOf ("SHOWN false");
        check (order, "the callback runs before the call returns when there is nobody to ask");

        host.logs.clear();
        runtime.runAction ("onAskJs", juce::var());
        check (host.logs.contains ("JS ANSWER nil"), "the JavaScript engine answers the same way");
        check (host.logs.contains ("JS SHOWN false"), "…and returns the same false");

        // Omitting the callback entirely must not throw — it is optional.
        host.logs.clear(); errors.clear();
        runtime.runAction ("onAskNone", juce::var());
        check (host.logs.contains ("RET false"), "the callback is optional");
        check (errors.isEmpty(), "…and leaving it out raises nothing");
    }

    // 23b) ce.ui.prompt, choose and menu -----------------------------------------------------------
    // Questions as dialog() is, each with a callback somebody waits in. prompt() and choose() were
    // left to the general webview stub, which explains itself and answers nobody.
    {
        juce::Array<juce::var> askScripts;
        askScripts.add (makeScript ("askmore", "lua", "panel", "onAskMore", "*",
            "function onAskMore()\n"
            "  log(\"PROMPT \" .. tostring(ce.ui.prompt({ title = \"Name\" }, function(a) log(\"NAMED \" .. tostring(a)) end)))\n"
            "  log(\"CHOOSE \" .. tostring(ce.ui.choose({ title = \"Bank\", items = { \"A\", \"B\" } }, function(a) log(\"CHOSE \" .. tostring(a)) end)))\n"
            "  log(\"MENU \" .. tostring(ce.ui.menu({ items = { \"A\", \"B\" } }, function(a) log(\"PICKED \" .. tostring(a)) end)))\n"
            "  log(\"BARE \" .. tostring(ce.ui.prompt({ title = \"Name\" })) .. \" \" .. tostring(ce.ui.choose({ title = \"Bank\", items = { \"A\" } })))\n"
            "end\n"));
        askScripts.add (makeScript ("askmorejs", "javascript", "panel", "onAskMoreJs", "*",
            "function onAskMoreJs() {\n"
            "  log('JS PROMPT ' + ce.ui.prompt({ title: 'Name' }, function (a) { log('JS NAMED ' + (a === undefined ? 'nil' : a)); }));\n"
            "  log('JS CHOOSE ' + ce.ui.choose({ title: 'Bank', items: ['A', 'B'] }, function (a) { log('JS CHOSE ' + (a === undefined ? 'nil' : a)); }));\n"
            "  log('JS MENU ' + ce.ui.menu({ items: ['A', 'B'] }, function (a) { log('JS PICKED ' + (a === undefined ? 'nil' : a)); }));\n"
            "}"));
        runtime.loadScripts (juce::var (askScripts));

        host.logs.clear(); errors.clear();
        runtime.runAction ("onAskMore", juce::var());
        for (const auto* line : { "NAMED nil", "PROMPT false", "CHOSE nil", "CHOOSE false", "PICKED nil", "MENU false", "BARE false false" })
            check (host.logs.contains (line), juce::String ("window-closed, a question is answered with nothing and returns false: ") + line);
        check (errors.isEmpty(), "…and none of them raises");

        host.logs.clear(); errors.clear();
        runtime.runAction ("onAskMoreJs", juce::var());
        for (const auto* line : { "JS NAMED nil", "JS PROMPT false", "JS CHOSE nil", "JS CHOOSE false", "JS PICKED nil", "JS MENU false" })
            check (host.logs.contains (line), juce::String ("the JavaScript engine answers the same way: ") + line);
        check (errors.isEmpty(), "…and raises nothing either");
    }

    // 24) phase 7 — the other twenty-three component families (design doc §19) -------------------
    // 182 verbs, generated into every prelude from one spec. Window-closed they are stubs, like
    // every other component verb, and what matters here is that they EXIST and explain themselves:
    // a missing name is an undefined-global crash in one engine only, which is exactly the failure
    // a generated list is meant to make impossible.
    {
        juce::Array<juce::var> compScripts;
        compScripts.add (makeScript ("comp", "lua", "panel", "onComp", "*",
            "function onComp()\n"
            "  log(\"flat \" .. type(arpRate))\n"
            "  log(\"ns \" .. type(ce.components.arp.rate))\n"
            "  log(\"same \" .. tostring(ce.components.arp.rate == arpRate))\n"
            "  log(\"lcd \" .. type(ce.components.lcd.text))\n"
            "  log(\"matrix \" .. type(ce.components.matrix.cell))\n"
            "  log(\"ret \" .. tostring(ce.components.arp.rate(\"x\", 4)))\n"
            "end\n"));
        compScripts.add (makeScript ("compjs", "javascript", "panel", "onCompJs", "*",
            "function onCompJs() {\n"
            "  log('js flat ' + typeof arpRate);\n"
            "  log('js same ' + (ce.components.arp.rate === arpRate));\n"
            "  log('js orbit ' + typeof ce.components.orbit.nodeRadius);\n"
            "}"));
        runtime.loadScripts (juce::var (compScripts));

        host.logs.clear(); errors.clear();
        runtime.runAction ("onComp", juce::var());
        check (host.logs.contains ("flat function"), "a phase-7 verb exists as a flat global");
        check (host.logs.contains ("ns function"), "…and at ce.components.<family>.<verb>");
        check (host.logs.contains ("same true"), "…and the two spellings are the SAME function");
        check (host.logs.contains ("lcd function"), "so does a family whose section is not its name (lcd -> Display)");
        check (host.logs.contains ("matrix function"), "…and one with a grid verb");
        check (host.logs.contains ("ret nil"),
               "a stub returns nil, not zero values — tostring() of the result must not throw");
        check (host.logs.joinIntoString ("\n").contains ("panel window open"),
               "…having explained why it did nothing");

        host.logs.clear();
        runtime.runAction ("onCompJs", juce::var());
        check (host.logs.contains ("js flat function"), "the JavaScript engine defines them too");
        check (host.logs.contains ("js same true"), "…with the same identity");
        check (host.logs.contains ("js orbit function"), "…including the item-shaped verbs");
        check (errors.isEmpty(), "no engine raised an error defining 182 new stubs");

        // Gating still holds: a family the panel did not enable is a gate stub, not a name that
        // silently works. This is the phase-3 promise applied to twenty-three new modules at once.
        runtime.setEnabledModules ({ "ce.core", "ce.components.arp" });
        juce::Array<juce::var> gateScripts;
        gateScripts.add (makeScript ("gate", "lua", "panel", "onGate", "*",
            "function onGate()\n"
            "  local listed = {}\n"
            "  for _, m in ipairs(ce.modules) do listed[m.id] = true end\n"
            "  log(\"listed \" .. tostring(listed[\"ce.components.arp\"] == true))\n"
            "  log(\"unlisted \" .. tostring(listed[\"ce.components.orbit\"] == true))\n"
            "  log(\"has \" .. tostring(ce.has(\"ce.components.arp\")))\n"
            "  log(\"gated \" .. tostring(orbitRate(\"x\", 1)))\n"
            "end\n"));
        runtime.loadScripts (juce::var (gateScripts));
        host.logs.clear();
        runtime.runAction ("onGate", juce::var());
        check (host.logs.contains ("listed true"), "a declared family appears in ce.modules");
        check (host.logs.contains ("unlisted false"), "…and an undeclared one does not");
        // ce.has() answers "can I use this HERE", not "did the panel declare it". Every phase-7
        // family is panel-view only, so the honest answer window-closed is false even for one the
        // panel turned on — which is the whole reason ce.has exists rather than a list lookup.
        check (host.logs.contains ("has false"),
               "…while ce.has() still says no, because a component verb cannot work window-closed");
        check (host.logs.contains ("gated nil"), "a gated verb yields nil rather than no value at all");
        check (host.logs.joinIntoString ("\n").contains ("ce.components.orbit"),
               "…and the gate names the module to turn on");
        runtime.setEnabledModules ({});
    }

    // 25) ce.music — scales, chords, snap-to-key (design doc §20) ---------------------------------
    // Pure arithmetic over tables GENERATED into every prelude, so the numbers below are the same
    // fixtures CE/web/test/scriptMusic.test.js runs. If one engine disagrees, a panel quantises
    // differently with the window open and shut, which is the failure this pinning exists to catch.
    {
        juce::Array<juce::var> musicScripts;
        musicScripts.add (makeScript ("mus", "lua", "panel", "onMusic", "*",
            "local function j(t) if t == nil then return \"nil\" end\n"
            "  local s = \"\" for i, v in ipairs(t) do s = s .. (i > 1 and \",\" or \"\") .. tostring(v) end return s end\n"
            "function onMusic()\n"
            "  log(\"cmaj \" .. j(ce.music.scale(60)))\n"
            "  log(\"amin \" .. j(ce.music.scale(\"A3\", \"minor\")))\n"
            "  log(\"pent \" .. j(ce.music.scale(60, \"pentatonicMin\")))\n"
            "  log(\"dm7 \" .. j(ce.music.chord(62, \"min7\")))\n"
            "  log(\"add9 \" .. j(ce.music.chord(60, \"add9\")))\n"
            "  log(\"q61 \" .. tostring(ce.music.quantize(61, 60, \"major\")))\n"
            "  log(\"q63 \" .. tostring(ce.music.quantize(63, 60, \"major\")))\n"
            "  log(\"q73 \" .. tostring(ce.music.quantize(73, 60, \"major\")))\n"
            "  log(\"qblues \" .. tostring(ce.music.quantize(61, 60, \"blues\")))\n"
            "  log(\"bad \" .. tostring(ce.music.scale(60, \"lokrian\")))\n"
            "  log(\"badchord \" .. tostring(ce.music.chord(60, \"nope\")))\n"
            "  log(\"badq \" .. tostring(ce.music.quantize(61, 60, \"nope\")))\n"
            "end\n"));
        musicScripts.add (makeScript ("musjs", "javascript", "panel", "onMusicJs", "*",
            "function onMusicJs() {\n"
            "  log('js cmaj ' + ce.music.scale(60).join(','));\n"
            "  log('js amin ' + ce.music.scale('A3', 'minor').join(','));\n"
            "  log('js dm7 ' + ce.music.chord(62, 'min7').join(','));\n"
            "  log('js q61 ' + ce.music.quantize(61, 60, 'major'));\n"
            "  log('js q73 ' + ce.music.quantize(73, 60, 'major'));\n"
            "  log('js bad ' + (ce.music.scale(60, 'lokrian') === undefined));\n"
            "}"));
        runtime.loadScripts (juce::var (musicScripts));

        host.logs.clear(); errors.clear();
        runtime.runAction ("onMusic", juce::var());
        check (host.logs.contains ("cmaj 60,62,64,65,67,69,71"), "scale(): C major from middle C, root not repeated");
        check (host.logs.contains ("amin 57,59,60,62,64,65,67"), "…and it takes a note NAME for the root");
        check (host.logs.contains ("pent 60,63,65,67,70"), "…a pentatonic is five notes, not seven");
        check (host.logs.contains ("dm7 62,65,69,72"), "chord(): Dm7");
        check (host.logs.contains ("add9 60,64,67,74"), "…and add9 puts the 9th above the octave");
        // The tie rule. C# is one semitone from C and one from D; without a stated rule each engine
        // would pick its own and a panel would quantise differently window-open and window-closed.
        check (host.logs.contains ("q61 62"), "quantize(): a tie goes UP");
        check (host.logs.contains ("q63 64"), "…and otherwise it takes the nearer note");
        check (host.logs.contains ("q73 74"), "…keeping the octave it was given, not folding to one");
        check (host.logs.contains ("qblues 60"), "…and it moves DOWN when down is nearer");
        check (host.logs.contains ("bad nil"), "an unknown scale is nil, not a silent 'major'");
        check (host.logs.contains ("badchord nil"), "…so is an unknown chord");
        check (host.logs.contains ("badq nil"), "…and quantize does not pass the note through");
        check (errors.isEmpty(), "no errors from the music verbs");

        host.logs.clear();
        runtime.runAction ("onMusicJs", juce::var());
        check (host.logs.contains ("js cmaj 60,62,64,65,67,69,71"), "the JavaScript engine agrees, note for note");
        check (host.logs.contains ("js amin 57,59,60,62,64,65,67"), "…including the name-as-root form");
        check (host.logs.contains ("js dm7 62,65,69,72"), "…and the chords");
        check (host.logs.contains ("js q61 62"), "…and the tie rule");
        check (host.logs.contains ("js q73 74"), "…and the octave");
        check (host.logs.contains ("js bad true"), "…and an unknown name is undefined there too");
    }

    // 26) onNoteIn / onNoteOffIn --------------------------------------------------------------------
    // Declared cross-runtime, so a script can react to played notes in a DAW with the window shut.
    // The classification itself lives in PluginProcessor (it decodes the inbound MIDI); what is
    // asserted here is that the runtime raises the events at all, to a handler that declares them.
    {
        juce::Array<juce::var> noteScripts2;
        noteScripts2.add (makeScript ("noteon", "lua", "panel", "onNoteIn", "*",
            "function onNoteIn(n) log(\"ON \" .. n.channel .. \"/\" .. n.note .. \"/\" .. n.velocity) end\n"));
        noteScripts2.add (makeScript ("noteoff", "lua", "panel", "onNoteOffIn", "*",
            "function onNoteOffIn(n) log(\"OFF \" .. n.channel .. \"/\" .. n.note) end\n"));
        runtime.loadScripts (juce::var (noteScripts2));

        host.logs.clear();
        {
            auto* n = new juce::DynamicObject();
            n->setProperty ("channel", 6); n->setProperty ("note", 64); n->setProperty ("velocity", 96);
            runtime.dispatchEvent ("onNoteIn", "", juce::var (n));
        }
        {
            auto* n = new juce::DynamicObject();
            n->setProperty ("channel", 6); n->setProperty ("note", 64); n->setProperty ("velocity", 0);
            runtime.dispatchEvent ("onNoteOffIn", "", juce::var (n));
        }
        check (host.logs.contains ("ON 6/64/96"), "onNoteIn reaches a handler that declares it");
        check (host.logs.contains ("OFF 6/64"), "…and so does onNoteOffIn");

        // The channel is 1-16, matching sendNote, so the obvious thing to do with the event works.
        juce::Array<juce::var> echoScripts;
        echoScripts.add (makeScript ("echo", "lua", "panel", "onNoteIn", "*",
            "function onNoteIn(n) sendNote(n.channel, n.note, n.velocity) end\n"));
        runtime.loadScripts (juce::var (echoScripts));
        host.rawSends.clear();
        {
            auto* n = new juce::DynamicObject();
            n->setProperty ("channel", 6); n->setProperty ("note", 64); n->setProperty ("velocity", 96);
            runtime.dispatchEvent ("onNoteIn", "", juce::var (n));
        }
        // 0x95 = note-on, channel nibble 5 = channel 6. If the event reported 0-based like onCcIn
        // does, this would come back as 0x94 and every echo panel would be off by one.
        check (host.rawSends.contains ("95 40 60"),
               "echoing onNoteIn straight back through sendNote lands on the SAME channel");
    }

    // 27) ce.time.after — a one-shot delay (design doc §21) ---------------------------------------
    // Built on startTimer, so the host's timer machinery drives it and stopTimer cancels it. The
    // TestHost records timer calls rather than running a real clock, so the tick is delivered by
    // hand below — which is also the only way to assert the ORDER inside it.
    {
        juce::Array<juce::var> afterScripts;
        afterScripts.add (makeScript ("aft", "lua", "panel", "onArm", "*",
            "ARMED = nil\n"
            "function onArm() ARMED = after(40, function() log(\"FIRED\") end) log(\"id \" .. tostring(ARMED)) end\n"
            "function onArmBad() log(\"bad \" .. tostring(after(40))) end\n"
            "function onArmChain()\n"
            "  after(10, function() log(\"ONE\") after(10, function() log(\"TWO\") end) end)\n"
            "end\n"
            "function onArmThrow() after(10, function() log(\"RAN\") error(\"boom in the delay\") end) end\n"));
        runtime.loadScripts (juce::var (afterScripts));

        host.logs.clear(); host.timerStarts.clear(); errors.clear();
        runtime.runAction ("onArm", juce::var());
        check (host.timerStarts.size() == 1, "after() arms exactly one host timer");
        const auto armedId = host.timerStarts[0];
        check (armedId.startsWith ("__after:"), "…under an id of its own, not one the panel could collide with");
        check (host.logs.contains ("id " + armedId), "…and hands that id back, so stopTimer can cancel it");

        // The tick. A one-shot must fire its callback and NOT surface as onTimer — a one-shot is
        // not a timer the panel declared, and every onTimer handler would have to filter it out.
        host.logs.clear(); host.timerStops.clear();
        {
            auto* info = new juce::DynamicObject();
            info->setProperty ("id", armedId);
            runtime.dispatchEvent ("onTimer", "", juce::var (info));
        }
        check (host.logs.contains ("FIRED"), "the tick runs the callback");
        check (host.timerStops.contains (armedId), "…and stops the timer, so it does not repeat");

        // Ticking the same id again does nothing: the entry was removed before the callback ran.
        host.logs.clear();
        {
            auto* info = new juce::DynamicObject();
            info->setProperty ("id", armedId);
            runtime.dispatchEvent ("onTimer", "", juce::var (info));
        }
        check (! host.logs.contains ("FIRED"), "a second tick for the same id fires nothing");

        // Chaining: a callback scheduling the next one. This only works because the entry is
        // cleared BEFORE the callback runs — otherwise the inner after() would be cancelled by the
        // outer one's own stop. It is what a settle-then-send sequence looks like.
        host.logs.clear(); host.timerStarts.clear();
        runtime.runAction ("onArmChain", juce::var());
        const auto first = host.timerStarts[0];
        {
            auto* info = new juce::DynamicObject();
            info->setProperty ("id", first);
            runtime.dispatchEvent ("onTimer", "", juce::var (info));
        }
        check (host.logs.contains ("ONE"), "the first one-shot ran");
        check (host.timerStarts.size() == 2 && host.timerStarts[1] != first,
               "…and scheduled a SECOND, under a new id");
        {
            auto* info = new juce::DynamicObject();
            info->setProperty ("id", host.timerStarts[1]);
            runtime.dispatchEvent ("onTimer", "", juce::var (info));
        }
        check (host.logs.contains ("TWO"), "…which fires in its turn");

        // A callback that throws must not leave the one-shot repeating — the exact failure mode of
        // the hand-rolled self-cancelling timer this verb exists to replace.
        host.logs.clear(); host.timerStarts.clear(); host.timerStops.clear(); errors.clear();
        runtime.runAction ("onArmThrow", juce::var());
        const auto boomId = host.timerStarts[0];
        {
            auto* info = new juce::DynamicObject();
            info->setProperty ("id", boomId);
            runtime.dispatchEvent ("onTimer", "", juce::var (info));
        }
        check (host.logs.contains ("RAN"), "the throwing callback ran");
        check (host.timerStops.contains (boomId), "…and the timer was stopped BEFORE it threw");
        check (errors.joinIntoString ("\n").contains ("boom in the delay"), "…and the throw is reported");
        host.logs.clear();
        {
            auto* info = new juce::DynamicObject();
            info->setProperty ("id", boomId);
            runtime.dispatchEvent ("onTimer", "", juce::var (info));
        }
        check (! host.logs.contains ("RAN"), "…and it is gone, not left armed forever");

        // No function, nothing scheduled — and it says so rather than failing silently.
        host.logs.clear(); host.timerStarts.clear();
        runtime.runAction ("onArmBad", juce::var());
        check (host.timerStarts.isEmpty(), "after() with no function schedules nothing");
        check (host.logs.contains ("bad nil"), "…and returns nil");
        check (host.levelled.contains ("error:ce.time.after: fn is nothing, not a function, so nothing was scheduled."),
               "…having explained why, as an error in the call's own name");

        // The JavaScript engine has no setTimeout either — same construction, same behaviour.
        juce::Array<juce::var> afterJs;
        afterJs.add (makeScript ("aftjs", "javascript", "panel", "onArmJs", "*",
            "function onArmJs() { log('jsid ' + after(40, function () { log('JSFIRED'); })); }"));
        runtime.loadScripts (juce::var (afterJs));
        host.logs.clear(); host.timerStarts.clear();
        runtime.runAction ("onArmJs", juce::var());
        check (host.timerStarts.size() == 1, "the JavaScript engine arms a timer too");
        {
            auto* info = new juce::DynamicObject();
            info->setProperty ("id", host.timerStarts[0]);
            runtime.dispatchEvent ("onTimer", "", juce::var (info));
        }
        check (host.logs.contains ("JSFIRED"), "…and fires the callback on the tick");
    }

    // 28) ce.panel.snapshot / restore (design doc §22) ---------------------------------------------
    // The only two ce.panel verbs that reach window-closed. They are built on one host primitive —
    // panelQuery("controls") — plus get/set, so what a snapshot can see is exactly what a script
    // could already address by name.
    {
        // A minimal panel document, with one control nested inside a container. The nesting is the
        // point: most real panels group their controls, and a snapshot that stopped at the top
        // level would silently miss most of one.
        auto panelDoc = juce::JSON::parse (R"JSON({
          "controls": [
            { "_children": { "Core": { "name": "Cutoff" }, "Value": { "value": 40 } } },
            { "_children": { "Core": { "name": "Label1" } } },
            { "_children": { "Core": { "name": "Osc1" },
                             "Children": { "_children": {
                               "k1": { "_children": { "Core": { "name": "Deep" }, "Value": { "value": 77 } } } } } } }
          ]
        })JSON");
        conspire::PanelValueModel model;
        model.load (panelDoc);

        check (model.controlNames().size() == 4, "controlNames lists every control, containers included");
        check (model.controlNames().contains ("Deep"), "…including one nested inside a container");
        check (model.getValue ("Deep.value").isDouble() || model.getValue ("Deep.value").isInt(),
               "…and a nested control is READABLE by name, so listing it is not a lie");

        // The host answers panelQuery("controls") from that model; get/set go through it too.
        TestHost snapHost;
        snapHost.model = &model;
        ScriptRuntime snapRuntime (snapHost);
        snapRuntime.setErrorLogger ([] (const juce::String& line) { std::cout << "  [error] " << line << "\n"; });

        juce::Array<juce::var> snapScripts;
        snapScripts.add (makeScript ("snap", "lua", "panel", "onSnap", "*",
            "SAVED = nil\n"
            "function onSnap()\n"
            "  SAVED = ce.panel.snapshot()\n"
            "  local n = 0 for _ in pairs(SAVED) do n = n + 1 end\n"
            "  log(\"count \" .. n)\n"
            "  log(\"cutoff \" .. tostring(SAVED[\"Cutoff\"]))\n"
            "  log(\"deep \" .. tostring(SAVED[\"Deep\"]))\n"
            "  log(\"label \" .. tostring(SAVED[\"Label1\"]))\n"
            "end\n"
            "function onWreck() set(\"Cutoff.value\", 99) set(\"Deep.value\", 1) end\n"
            "function onPut() log(\"put \" .. tostring(ce.panel.restore(SAVED))) end\n"
            "function onStale() log(\"stale \" .. tostring(ce.panel.restore({ Cutoff = 5, Ghost = 1 }))) end\n"
            "function onJunk() log(\"junk \" .. tostring(ce.panel.restore(\"nope\"))) end\n"));
        snapRuntime.loadScripts (juce::var (snapScripts));

        snapHost.logs.clear();
        snapRuntime.runAction ("onSnap", juce::var());
        check (snapHost.logs.contains ("count 2"), "snapshot captures the controls that have a value");
        check (snapHost.logs.contains ("cutoff 40"), "…keyed by name");
        check (snapHost.logs.contains ("deep 77"), "…including the one inside the container");
        // Left OUT, not recorded as nothing: otherwise a restore could blank a Label with nil.
        check (snapHost.logs.contains ("label nil"), "…and a control with no value is left out entirely");

        snapRuntime.runAction ("onWreck", juce::var());
        check ((int) model.getValue ("Cutoff.value") == 99, "…(the panel really did move)");
        snapHost.logs.clear();
        snapRuntime.runAction ("onPut", juce::var());
        check (snapHost.logs.contains ("put 2"), "restore reports how many values landed");
        check ((int) model.getValue ("Cutoff.value") == 40, "…and puts them back");
        check ((int) model.getValue ("Deep.value") == 77, "…nested ones included");

        snapHost.logs.clear();
        snapRuntime.runAction ("onStale", juce::var());
        check (snapHost.logs.contains ("stale 1"),
               "a name the panel no longer has is skipped, not fatal — a stale snapshot is still worth most of itself");
        check ((int) model.getValue ("Cutoff.value") == 5, "…and the names that DO exist still land");

        snapHost.logs.clear();
        snapRuntime.runAction ("onJunk", juce::var());
        check (snapHost.logs.contains ("junk 0"), "restoring something that is not a table changes nothing");

        // With no panel host at all, snapshot is an EMPTY TABLE — iterating it must still be safe.
        TestHost bare;
        ScriptRuntime bareRuntime (bare);
        juce::Array<juce::var> bareScripts;
        bareScripts.add (makeScript ("bare", "lua", "panel", "onBare", "*",
            "function onBare()\n"
            "  local s = ce.panel.snapshot()\n"
            "  local n = 0 for _ in pairs(s) do n = n + 1 end\n"
            "  log(\"bare \" .. type(s) .. \" \" .. n)\n"
            "end\n"));
        bareRuntime.loadScripts (juce::var (bareScripts));
        bare.logs.clear();
        bareRuntime.runAction ("onBare", juce::var());
        check (bare.logs.contains ("bare table 0"),
               "with no panel host, snapshot is an empty TABLE — never nil, so iterating it is safe");
    }

    // 29) ce.device.read / write (design doc §23) --------------------------------------------------
    // parameters() said WHAT the synth has; there was then no way to touch one unless a control
    // happened to be bound to it. read is the LAST KNOWN value; write encodes through the profile.
    {
        host.deviceHost = true;
        host.deviceValues.clear(); host.deviceWrites.clear();
        host.deviceValues["mainSynth/cutoff"] = juce::var (64);
        host.deviceValues["mainSynth/reso"] = juce::var (0);   // a REAL zero, not "never reported"

        juce::Array<juce::var> devScripts;
        devScripts.add (makeScript ("dev", "lua", "panel", "onDev", "*",
            "function onDev()\n"
            "  log(\"cutoff \" .. tostring(ce.device.read(\"cutoff\")))\n"
            "  log(\"reso \" .. tostring(ce.device.read(\"reso\")))\n"
            "  log(\"never \" .. tostring(ce.device.read(\"nosuch\")))\n"
            "  log(\"wrote \" .. tostring(ce.device.write(\"cutoff\", 100)))\n"
            "  log(\"after \" .. tostring(ce.device.read(\"cutoff\")))\n"
            "end\n"));
        devScripts.add (makeScript ("devjs", "javascript", "panel", "onDevJs", "*",
            "function onDevJs() {\n"
            "  log('js read ' + ce.device.read('reso'));\n"
            "  log('js wrote ' + ce.device.write('reso', 12));\n"
            "  log('js role ' + ce.device.write('cutoff', 1, 'secondSynth'));\n"
            "}"));
        runtime.loadScripts (juce::var (devScripts));

        host.logs.clear(); errors.clear();
        runtime.runAction ("onDev", juce::var());
        check (host.logs.contains ("cutoff 64"), "read() returns the last known value");
        // A parameter reported as 0 must NOT read as "never reported" — a script deciding whether
        // to initialise something would get it exactly backwards.
        check (host.logs.contains ("reso 0"), "…and a real zero is a value, not an absence");
        check (host.logs.contains ("never nil"), "…while one never reported is nil");
        check (host.logs.contains ("wrote true"), "write() reports that the message was dispatched");
        check (host.deviceWrites.contains ("mainSynth/cutoff=100"), "…and it reached the device host");
        check (host.logs.contains ("after 100"), "…and a following read sees it");
        check (errors.isEmpty(), "no errors from the device verbs");

        host.logs.clear();
        runtime.runAction ("onDevJs", juce::var());
        check (host.logs.contains ("js read 0"), "the JavaScript engine reads the same way");
        check (host.logs.contains ("js wrote true"), "…and writes the same way");
        check (host.deviceWrites.contains ("secondSynth/cutoff=1"),
               "…and an explicit role reaches the host as given, rather than defaulting to mainSynth");

        // The role defaults to mainSynth rather than being left empty — the same rule the other
        // device reads follow, so one omitted argument does not mean a different device.
        check (host.deviceWrites.contains ("mainSynth/reso=12"), "an omitted role is mainSynth");

        // Without a device host BOTH must report themselves rather than lie. read has nothing to
        // return; write must not claim it sent something.
        host.deviceHost = false;
        host.logs.clear(); host.deviceWrites.clear();
        runtime.runAction ("onDev", juce::var());
        check (host.logs.contains ("cutoff nil"), "with no device host, read() is nil");
        check (host.logs.contains ("wrote false"), "…and write() says false rather than claiming a send");
        check (host.deviceWrites.isEmpty(), "…and nothing went out");
        host.deviceHost = true;
    }

    // 30) The last of the list (design doc §24) ---------------------------------------------------
    // ce.math.random/seed, ce.midi.sendRPN/sendSongPosition, ce.core.warn/error, ce.panel.each.
    {
        juce::Array<juce::var> lastScripts;
        lastScripts.add (makeScript ("last", "lua", "panel", "onLast", "*",
            "function onLast()\n"
            "  ce.math.seed(12345)\n"
            "  local a = {} for i = 1, 4 do a[i] = ce.math.random(1, 6) end\n"
            "  ce.math.seed(12345)\n"
            "  local b = {} for i = 1, 4 do b[i] = ce.math.random(1, 6) end\n"
            "  local same = true for i = 1, 4 do if a[i] ~= b[i] then same = false end end\n"
            "  log(\"repeat \" .. tostring(same))\n"
            "  log(\"seq \" .. a[1] .. \",\" .. a[2] .. \",\" .. a[3] .. \",\" .. a[4])\n"
            "  local inRange = true for i = 1, 4 do if a[i] < 1 or a[i] > 6 then inRange = false end end\n"
            "  log(\"range \" .. tostring(inRange))\n"
            "  local f = ce.math.random()\n"
            "  log(\"float \" .. tostring(f >= 0 and f < 1))\n"
            "  ce.math.seed(0)\n"
            "  log(\"zeroseed \" .. tostring(ce.math.random() > 0))\n"
            "end\n"
            "function onMidi2()\n"
            "  ce.midi.sendRPN(1, 0, 0, 2)\n"
            "  ce.midi.sendSongPosition(16)\n"
            "end\n"
            "function onSay() ce.core.warn(\"careful\") ce.core.error(\"nope\") log(\"after\") end\n"));
        lastScripts.add (makeScript ("lastjs", "javascript", "panel", "onLastJs", "*",
            "function onLastJs() {\n"
            "  ce.math.seed(12345);\n"
            "  log('js seq ' + [ce.math.random(1,6), ce.math.random(1,6), ce.math.random(1,6), ce.math.random(1,6)].join(','));\n"
            "}"));
        runtime.loadScripts (juce::var (lastScripts));

        host.logs.clear(); errors.clear();
        runtime.runAction ("onLast", juce::var());
        check (host.logs.contains ("repeat true"),
               "the same seed replays the same sequence — which is what makes a random patch reproducible");
        check (host.logs.contains ("range true"), "…two arguments give a whole number in [lo, hi]");
        check (host.logs.contains ("float true"), "…and no arguments give a float in [0, 1)");
        // 0 is a DEAD state for xorshift: seeded with it the generator would return zero forever.
        check (host.logs.contains ("zeroseed true"), "seeding with 0 falls back to the default, not to a dead generator");

        // The sequence itself is pinned, because "the same in every runtime" is the whole promise
        // and only comparing the actual numbers can catch a masking slip in one language.
        juce::String luaSeq;
        for (const auto& l : host.logs) if (l.startsWith ("seq ")) luaSeq = l.substring (4);
        check (luaSeq.isNotEmpty(), "…the sequence was recorded");
        host.logs.clear();
        runtime.runAction ("onLastJs", juce::var());
        check (host.logs.contains ("js seq " + luaSeq),
               "…and JavaScript produces the IDENTICAL sequence from the identical seed");

        host.rawSends.clear();
        runtime.runAction ("onMidi2", juce::var());
        // RPN is CC 101/100 (0x65/0x64), where NRPN is 99/98 — a pitch-bend range of 2 semitones.
        check (host.rawSends.contains ("B0 65 00 B0 64 00 B0 06 00 B0 26 02"),
               "sendRPN uses CC 101/100, and splits the value into msb/lsb");
        // Song position is LSB FIRST — the one place in MIDI where it is, and an easy thing to
        // reverse. 16 beats = 0x10 lsb, 0x00 msb.
        check (host.rawSends.contains ("F2 10 00"), "sendSongPosition is lsb first, then msb");

        host.logs.clear(); host.levelled.clear();
        runtime.runAction ("onSay", juce::var());
        check (host.levelled.contains ("warn:careful"), "warn() reaches the host at warning level");
        check (host.levelled.contains ("error:nope"), "…and error() at error level");
        // error() PRINTS. It does not throw — a script wanting to stop uses its own language's.
        check (host.logs.contains ("after"), "…and error() does not stop the handler; it prints");

        // each(): one call per control, in document order, over the same panelQuery the snapshot
        // walks — so what it iterates is exactly what a script could already address by name.
        auto eachDoc = juce::JSON::parse (R"JSON({
          "controls": [
            { "_children": { "Core": { "name": "A" } } },
            { "_children": { "Core": { "name": "Grp" },
                             "Children": { "_children": {
                               "k": { "_children": { "Core": { "name": "B" } } } } } } }
          ]
        })JSON");
        conspire::PanelValueModel eachModel;
        eachModel.load (eachDoc);
        TestHost eachHost;
        eachHost.model = &eachModel;
        ScriptRuntime eachRuntime (eachHost);
        juce::Array<juce::var> eachScripts;
        eachScripts.add (makeScript ("each", "lua", "panel", "onEach", "*",
            "function onEach()\n"
            "  local seen = \"\"\n"
            "  local n = ce.panel.each(function(name) seen = seen .. name .. \" \" end)\n"
            "  log(\"each \" .. n .. \" | \" .. seen)\n"
            "  log(\"bad \" .. tostring(ce.panel.each(nil)))\n"
            "end\n"));
        eachRuntime.loadScripts (juce::var (eachScripts));
        eachHost.logs.clear();
        eachRuntime.runAction ("onEach", juce::var());
        check (eachHost.logs.contains ("each 3 | A Grp B "),
               "each() visits every control, containers included, in document order");
        check (eachHost.logs.contains ("bad 0"), "…and calling it without a function walks nothing");
    }

    // 31) ce.storage.settings / forget, and ce.draw.arc (design doc §24) --------------------------
    {
        juce::Array<juce::var> storeScripts;
        storeScripts.add (makeScript ("store", "lua", "panel", "onStore", "*",
            "function onStore()\n"
            "  saveSetting(\"a\", 1) saveSetting(\"b\", 2)\n"
            "  local k = ce.storage.settings()\n"
            "  log(\"keys \" .. #k .. \" \" .. table.concat(k, \",\"))\n"
            "  log(\"gone \" .. tostring(ce.storage.forget(\"a\")))\n"
            "  log(\"again \" .. tostring(ce.storage.forget(\"a\")))\n"
            "  log(\"left \" .. #ce.storage.settings())\n"
            "  log(\"read \" .. tostring(loadSetting(\"a\", \"none\")))\n"
            "end\n"
            "function onArc() log(\"arc \" .. tostring(ce.draw.arc(10, 10, 8, 135, 405))) end\n"));
        runtime.loadScripts (juce::var (storeScripts));

        host.settings.clear(); host.logs.clear(); errors.clear();
        runtime.runAction ("onStore", juce::var());
        check (host.logs.contains ("keys 2 a,b"), "settings() lists every saved key");
        check (host.logs.contains ("gone true"), "forget() says there WAS one to delete");
        // The distinction is the point: "cleaned up" has to read differently from "nothing there".
        check (host.logs.contains ("again false"), "…and false the second time");
        check (host.logs.contains ("left 1"), "…and the key is really gone");
        check (host.logs.contains ("read none"), "…so loading it falls back");
        check (errors.isEmpty(), "no errors from the storage verbs");

        // arc is panel-view only, like the rest of ce.draw — the stub must explain itself and
        // return nil rather than zero values, so tostring() of the result cannot throw.
        host.logs.clear();
        runtime.runAction ("onArc", juce::var());
        check (host.logs.contains ("arc nil"), "ce.draw.arc window-closed yields nil, not no value");
        check (host.logs.joinIntoString ("\n").contains ("panel window open"), "…having said why");
    }

    // 32) The reactive core: watch / compute / intercept / defineAction (design doc §27) ---------
    // The four verbs that do what setting a property cannot. A property is a CONSTANT chosen at
    // design time; each of these is a RULE the runtime keeps applying. They are the first verbs
    // whose whole behaviour is in WHEN they run, so the checks are about ordering and settling.
    {
        juce::Array<juce::var> rx;
        rx.add (makeScript ("rx", "lua", "panel", "onRules", "*",
            "function onRules()\n"
            "  compute(\"b.value\", function() return (get(\"a.value\") or 0) * 2 end)\n"
            "  intercept(\"c.value\", function(v) if v > 100 then return false end return v + 1 end)\n"
            "  watch(\"a.value\", function(v, prev) log(\"watched \" .. tostring(v) .. \" from \" .. tostring(prev)) end)\n"
            "  defineAction(\"initPatch\", function(args) log(\"init \" .. tostring(args)) return \"ok\" end)\n"
            "end\n"
            "function onMove() set(\"a.value\", 5) end\n"
            "function onFilter() set(\"c.value\", 10) set(\"c.value\", 999) end\n"));
        runtime.loadScripts (juce::var (rx));

        host.logs.clear(); errors.clear();
        runtime.runAction ("onRules", juce::var());

        // defineAction: run() reaches it by name, and its return value crosses back.
        check (runtime.runAction ("initPatch", juce::var ("go")).toString() == "ok",
               "defineAction: run() reaches the registered action and its result returns");

        // compute: the formula is re-applied by the runtime, not by the script remembering to.
        host.logs.clear();
        runtime.dispatchEvent ("onMove", "*", juce::var());
        runtime.runAction ("onMove", juce::var());
        runtime.dispatchEvent ("onValueChanged", "a", juce::var (5));
        check (host.values["b.value"].equals (juce::var (10)),
               "compute: b followed a without the script ever writing b");

        // watch: reports movement, and carries the previous value with the new one.
        check (host.logs.joinIntoString ("\n").contains ("watched 5"),
               "watch: fired for the path that moved");

        // intercept: sits in front of the write — transforms, and rejects outright.
        host.logs.clear();
        runtime.runAction ("onFilter", juce::var());
        check (host.values["c.value"].equals (juce::var (11)),
               "intercept: the filter rewrote the value on its way in");
        check (! host.values["c.value"].equals (juce::var (999)),
               "intercept: returning false rejected the write outright");

        // The message names what IS registered — far more use than only what is not.
        errors.clear();
        runtime.runAction ("initPtch", juce::var());
        check (errors.joinIntoString ("\n").contains ("Registered actions: initPatch"),
               "an unknown action names the ones that do exist");
    }

    // 33) ce.midi expanded: wire filters, injection, routing, note duration (design doc §28) ------
    {
        juce::Array<juce::var> wire;
        wire.add (makeScript ("wire", "lua", "panel", "onWire", "*",
            "function onWire()\n"
            "  interceptMidiOut(function(b) if b[1] == 0xB0 then return false end b[3] = 127 return b end)\n"
            "  interceptMidiIn(function(b) b[2] = b[2] + 12 return b end)\n"
            "end\n"
            "function onSendNote() sendNote(1, 60, 20) end\n"
            "function onSendCC() sendCC(1, 74, 40) end\n"
            "function onRouted() routeMidi(\"aux\", function() sendCC(1, 74, 40) end) end\n"
            "function onFed() feedMidi({0x90, 60, 100}) end\n"));
        runtime.loadScripts (juce::var (wire));
        runtime.runAction ("onWire", juce::var());

        // interceptOut rewrites: velocity forced to 127 on the way out.
        juce::var note = juce::var (juce::Array<juce::var> { 0x90, 60, 20 });
        check (runtime.filterMidi (false, note), "interceptOut: a note is not swallowed");
        check ((int) (*note.getArray())[2] == 127, "interceptOut: the filter rewrote the outgoing byte");

        // …and swallows: CC blocked outright.
        juce::var cc = juce::var (juce::Array<juce::var> { 0xB0, 74, 40 });
        check (! runtime.filterMidi (false, cc), "interceptOut: returning false swallowed the message");

        // interceptIn is a separate chain — transposing what arrives, before any binding sees it.
        juce::var in = juce::var (juce::Array<juce::var> { 0x90, 60, 100 });
        check (runtime.filterMidi (true, in), "interceptIn: passed through");
        check ((int) (*in.getArray())[1] == 72, "interceptIn: transposed the incoming note");

        // routeMidi: the block's sends carry the role, and it is put back afterwards.
        host.routes.clear();
        runtime.runAction ("onRouted", juce::var());
        check (host.routes.contains ("aux"), "routeMidi: the block sent to the named role");
        check (host.routes.contains ("<end>"), "routeMidi: and the override was lifted at the end");

        // feedMidi: reaches the host's injection point, not the send path.
        host.fed.clear();
        runtime.runAction ("onFed", juce::var());
        check (host.fed.size() == 1, "feedMidi: injected exactly one message");

        // sendNote(ch, note, vel, ms) schedules the note off rather than leaving a hung voice.
        host.rawSends.clear();
        runtime.runAction ("onSendNote", juce::var());
        check (host.rawSends.size() == 1, "sendNote without a duration sends one message");
        check (host.rawSends[0] == "90 3C 14", "…and it is the note on, unfiltered at this level");
    }

    // 34) ce.device declared: parameters, dump layouts, ports and the dump callback (design doc §29)
    //
    // The point of the whole section is a synth the app has NO profile for, so every check below is
    // written against a parameter or a layout that exists nowhere but in the script.
    {
        // -- the registry, directly. Encoding is where a wrong answer is invisible until a synth
        // ignores a message, so the bytes are asserted rather than the return value.
        auto spec = [] (const char* json) { return juce::JSON::parse (json); };

        check (runtime.defineDeviceParameter ("mainSynth", "cutoff",
                   spec (R"({ "name": "Cutoff", "group": "Filter", "min": 0, "max": 100, "cc": 74, "channel": 3 })")),
               "defineParameter accepts a CC parameter");
        const auto ccBytes = runtime.encodeDeviceParameter ("mainSynth", "cutoff", 900);
        check (ccBytes.getArray() != nullptr && ccBytes.getArray()->size() == 3
                   && (int) (*ccBytes.getArray())[0] == 0xB2
                   && (int) (*ccBytes.getArray())[1] == 74
                   && (int) (*ccBytes.getArray())[2] == 100,
               "…on its own channel, clamped to the parameter's own maximum, not the encoding's");

        // A descriptor with no wire enumerates fine and sends nothing, so the panel LOOKS built.
        // Refusing is the point.
        check (! runtime.defineDeviceParameter ("mainSynth", "dead", spec (R"({ "name": "Dead", "max": 127 })")),
               "a parameter with no wire format is refused");
        check (! runtime.hasDeviceParameter ("mainSynth", "dead"), "…and is not registered");

        // The Roland case: the checksum covers the ADDRESS AND DATA, and $checksumStart is what
        // says where that starts. Summing the manufacturer header too is the classic silent failure.
        check (runtime.defineDeviceParameter ("mainSynth", "sy", spec (
                   R"({ "sysex": ["41","$deviceId","42","12","$checksumStart","03","00","01","00","$value","$checksum"],)"
                   R"( "variables": { "deviceId": 16 }, "min": 0, "max": 127 })")),
               "defineParameter accepts a sysex template");
        const auto sy = runtime.encodeDeviceParameter ("mainSynth", "sy", 0x20);
        const int sum = (0x03 + 0x00 + 0x01 + 0x00 + 0x20) % 128;
        check (sy.getArray() != nullptr && sy.getArray()->size() == 12
                   && (int) (*sy.getArray())[0] == 0xF0
                   && (int) (*sy.getArray())[10] == (128 - sum) % 128
                   && (int) (*sy.getArray())[11] == 0xF7,
               "$checksumStart makes the Roland checksum right rather than nearly right");

        // Without the marker the definition stands, the checksum covers the header (27 where 4C is
        // right, for this message at 64), and a warning says so in deviceDefinitions.js's words.
        const juce::String rolandWarning = "warn:defineParameter(\"lvl\"): this is a Roland template (41 after F0) "
            "with $checksum and no $checksumStart, so the checksum includes the header, and a Roland synth ignores "
            "the message. Put $checksumStart where the address begins.";
        host.levelled.clear();
        check (runtime.defineDeviceParameter ("mainSynth", "lvl", spec (
                   R"({ "sysex": ["F0","41","10","42","12","40","01","33","$value","$checksum","F7"], "min": 0, "max": 127 })")),
               "a Roland template without $checksumStart is still defined");
        check (host.levelled.size() == 1 && host.levelled[0] == rolandWarning,
               "…with a warning that names the missing marker (got " + host.levelled.joinIntoString (" | ") + ")");
        const auto lvl = runtime.encodeDeviceParameter ("mainSynth", "lvl", 64);
        check (lvl.getArray() != nullptr && lvl.getArray()->size() == 11 && (int) (*lvl.getArray())[9] == 0x27,
               "…and the warning is about something real: the header is in the sum");
        host.levelled.clear();
        check (runtime.defineDeviceParameter ("mainSynth", "lvl", spec (
                   R"({ "sysex": ["F0","41","10","42","12","$checksumStart","40","01","33","$value","$checksum","F7"], "min": 0, "max": 127 })"))
                   && host.levelled.isEmpty(),
               "with the marker there is nothing to warn about");
        check (runtime.defineDeviceParameter ("mainSynth", "yam", spec (R"({ "sysex": ["F0","43","10","$value","$checksum","F7"] })"))
                   && host.levelled.isEmpty(),
               "a template that is not Roland's gets no Roland warning");

        check (! runtime.encodeDeviceParameter ("mainSynth", "notMine", 1).isArray(),
               "encoding an undeclared parameter is void, so the caller falls through to the profile");

        // -- dump layouts.
        check (! runtime.defineDeviceDump ("mainSynth", "patch", spec (R"({ "fields": [{ "parameter": "nope" }] })")),
               "a layout naming an undefined parameter is refused");
        check (runtime.defineDeviceDump ("mainSynth", "patch", spec (
                   R"({ "request": "f0 7d 00 f7", "match": { "prefix": ["f0","7d","01"], "suffix": ["f7"] },)"
                   R"( "offset": 3, "fields": [{ "parameter": "cutoff", "offset": 0 }] })")),
               "…and one naming a declared parameter is accepted");

        const juce::var arriving (juce::Array<juce::var> { 0xF0, 0x7D, 0x01, 0x40, 0xF7 });
        const auto decoded = runtime.matchDeviceDump ("mainSynth", arriving);
        auto* decodedObj = decoded.getDynamicObject();
        check (decodedObj != nullptr && decodedObj->getProperty ("kind").toString() == "patch",
               "a declared layout matches an arriving dump");
        if (decodedObj != nullptr)
            if (auto* vals = decodedObj->getProperty ("values").getDynamicObject())
                check ((int) vals->getProperty ("cutoff") == 0x40, "…and decodes the value at its offset");

        const juce::var other (juce::Array<juce::var> { 0xF0, 0x7D, 0x02, 0x40, 0xF7 });
        check (! runtime.matchDeviceDump ("mainSynth", other).isObject(),
               "a message matching no declared layout is left alone");
        check (! runtime.matchDeviceDump ("secondSynth", arriving).isObject(),
               "declarations are per role — another role has none, so nothing matches");

        // A dump that matches a layout and then turns out malformed. The decoder returns void, and it
        // used to leave its half-built values object behind on every such path: LeakSanitizer
        // reported it (docs/design/checkers-run-2026-10-02.md). Run under the sanitizer build, this
        // case is what shows the leak; in a plain build it pins that the dump is refused.
        check (runtime.defineDeviceParameter ("mainSynth", "patchName",
                   spec (R"({ "type": "text", "length": 4, "cc": 20 })")),
               "a text parameter is declared");
        check (runtime.defineDeviceDump ("mainSynth", "named", spec (
                   R"({ "request": "f0 7d 09 f7", "match": { "prefix": ["f0","7d","09"], "suffix": ["f7"] },)"
                   R"( "offset": 3, "fields": [{ "parameter": "patchName", "offset": 0 }] })")),
               "…and a layout carrying it as a name");
        const juce::var garbled (juce::Array<juce::var> { 0xF0, 0x7D, 0x09, 0x41, 0x01, 0x42, 0x43, 0xF7 });
        check (! runtime.matchDeviceDump ("mainSynth", garbled).isObject(),
               "a name holding a control character is refused rather than decoded");
        const juce::var named (juce::Array<juce::var> { 0xF0, 0x7D, 0x09, 0x50, 0x61, 0x64, 0x20, 0xF7 });
        const auto namedDecoded = runtime.matchDeviceDump ("mainSynth", named);
        auto* namedValues = namedDecoded.getDynamicObject() != nullptr
                                ? namedDecoded.getDynamicObject()->getProperty ("values").getDynamicObject() : nullptr;
        check (namedValues != nullptr && namedValues->getProperty ("patchName").toString() == "Pad",
               "…while a clean one decodes, trimmed");

        // -- the cases deviceDefinitions.test.js runs through the editor's codec, from the same file
        // (CE/web/test/fixtures/deviceCodecCases.json). Every refusal must be the editor's sentence
        // word for word, every write the editor's bytes, every dump the editor's values. Each case
        // gets a role of its own, so none can see another's declarations.
        {
            const auto fixture = juce::File (__FILE__).getParentDirectory()   // CE/tests
                                     .getParentDirectory()                     // CE
                                     .getChildFile ("web/test/fixtures/deviceCodecCases.json");
            const auto cases = juce::JSON::parse (fixture.loadFileAsString());
            check (cases.isObject(), "the shared device codec cases are where deviceDefinitions.test.js reads them ("
                                         + fixture.getFullPathName() + ")");

            auto hexOf = [] (const juce::var& bytes)
            {
                juce::StringArray hex;
                if (auto* arr = bytes.getArray())
                    for (const auto& b : *arr) hex.add (juce::String::toHexString ((int) b).paddedLeft ('0', 2).toUpperCase());
                return hex.joinIntoString (" ");
            };
            auto bytesOf = [] (const juce::String& hex)
            {
                juce::Array<juce::var> out;
                for (const auto& token : juce::StringArray::fromTokens (hex, " ", "")) out.add (token.getHexValue32());
                return juce::var (out);
            };
            auto lastError = [&errors] { return errors.isEmpty() ? juce::String() : errors[errors.size() - 1]; };
            auto warnings = [&host]
            {
                juce::StringArray out;
                for (const auto& line : host.levelled) if (line.startsWith ("warn:")) out.add (line.substring (5));
                return out;
            };

            int index = 0;
            if (auto* parameters = cases["parameters"].getArray())
                for (const auto& c : *parameters)
                {
                    const auto role = "codecCase" + juce::String (++index);
                    const auto name = "parameter case agrees with the editor: " + c["case"].toString();
                    errors.clear();
                    host.levelled.clear();
                    const bool defined = runtime.defineDeviceParameter (role, "p", c["spec"]);
                    if (c.hasProperty ("error"))
                    {
                        check (! defined && lastError() == "[script runtime] " + c["error"].toString()
                                   && ! runtime.hasDeviceParameter (role, "p"),
                               name + " (got " + lastError() + ")");
                        continue;
                    }
                    check (defined, name + " — it is defined (got " + lastError() + ")");
                    const auto warned = warnings();
                    check (c.hasProperty ("warning") ? (warned.size() == 1 && warned[0] == c["warning"].toString()) : warned.isEmpty(),
                           name + " — the warning (got " + warned.joinIntoString (" | ") + ")");
                    if (c.hasProperty ("max"))
                        check ((double) runtime.declaredDeviceParameter (role, "p")["max"] == (double) c["max"],
                               name + " — the range it reports");
                    if (auto* writes = c["writes"].getArray())
                        for (const auto& w : *writes)
                        {
                            host.levelled.clear();
                            const auto bytes = runtime.encodeDeviceParameter (role, "p", w["value"]);
                            const auto what = name + " — writing " + juce::JSON::toString (w["value"], true);
                            if (w.hasProperty ("error"))
                                check (bytes.isVoid() && host.levelled.size() == 1
                                           && host.levelled[0] == "error:" + w["error"].toString(),
                                       what + " is refused alike (got " + host.levelled.joinIntoString (" | ") + ")");
                            else
                                check (hexOf (bytes) == w["bytes"].toString() && host.levelled.isEmpty(),
                                       what + " sends " + w["bytes"].toString() + " (got " + hexOf (bytes) + ")");
                        }
                }

            if (auto* dumps = cases["dumps"].getArray())
                for (const auto& c : *dumps)
                {
                    const auto role = "codecCase" + juce::String (++index);
                    const auto name = "dump case agrees with the editor: " + c["case"].toString();
                    if (auto* own = c["parameters"].getDynamicObject())
                        for (const auto& entry : own->getProperties())
                            runtime.defineDeviceParameter (role, entry.name.toString(), entry.value);
                    else
                        runtime.defineDeviceParameter (role, "cutoff", spec (R"({ "cc": 74 })"));
                    errors.clear();
                    const bool defined = runtime.defineDeviceDump (role, "d", c["spec"]);
                    if (c.hasProperty ("error"))
                    {
                        check (! defined && lastError() == "[script runtime] " + c["error"].toString()
                                   && ! runtime.hasDeviceDump (role, "d"),
                               name + " (got " + lastError() + ")");
                        continue;
                    }
                    check (defined, name + " — it is defined (got " + lastError() + ")");
                    if (c.hasProperty ("request"))
                        check (hexOf (runtime.deviceDumpRequest (role, "d")) == c["request"].toString(),
                               name + " — the request (got " + hexOf (runtime.deviceDumpRequest (role, "d")) + ")");
                    if (auto* decodes = c["decodes"].getArray())
                        for (const auto& d : *decodes)
                        {
                            const auto decoded = runtime.matchDeviceDump (role, bytesOf (d["hex"].toString()));
                            const auto what = name + " — " + d["hex"].toString();
                            auto* expected = d["values"].getDynamicObject();
                            if (expected == nullptr)
                            {
                                check (decoded.isVoid(), what + " matches nothing (got " + juce::JSON::toString (decoded, true) + ")");
                                continue;
                            }
                            auto* values = decoded["values"].getDynamicObject();
                            bool same = values != nullptr && values->getProperties().size() == expected->getProperties().size();
                            for (const auto& entry : expected->getProperties())
                            {
                                const auto got = values != nullptr ? values->getProperty (entry.name) : juce::var();
                                same = same && (entry.value.isString() ? got.isString() && got.toString() == entry.value.toString()
                                                                       : ! got.isString() && (double) got == (double) entry.value);
                            }
                            check (same, what + " decodes to " + juce::JSON::toString (d["values"], true)
                                             + " (got " + juce::JSON::toString (decoded, true) + ")");
                        }
                }
        }

        // -- the same, driven from a script, in both always-on engines.
        for (const char* lang : { "lua", "javascript" })
        {
            const bool isLua = juce::String (lang) == "lua";
            juce::Array<juce::var> scripts;
            scripts.add (makeScript ("dev", lang, "panel", "onBuild", "*", isLua
                ? "function onBuild()\n"
                  "  ce.device.defineParameter(\"vcf\", { name = \"VCF\", min = 0, max = 127, cc = 74 })\n"
                  "  ce.device.defineDump(\"patch\", { request = { \"f0\", \"7d\", \"00\", \"f7\" },\n"
                  "    match = { prefix = { \"f0\", \"7d\" } },\n"
                  "    offset = 2, fields = { { parameter = \"vcf\", offset = 0 } } })\n"
                  "end\n"
                  "function onDrive() ce.device.write(\"vcf\", 64) end\n"
                  "function onAsk() requestDump(\"patch\") end\n"
                  "function onPorts() log(\"ports \" .. tostring(#ce.device.ports())) end\n"
                  "function onWait()\n"
                  "  requestDump(\"patch\", function(values, info)\n"
                  "    log(\"back \" .. tostring(info.ok) .. \" \" .. tostring(values.vcf))\n"
                  "  end)\n"
                  "end\n"
                : "function onBuild() {\n"
                  "  ce.device.defineParameter(\"vcf\", { name: \"VCF\", min: 0, max: 127, cc: 74 });\n"
                  "  ce.device.defineDump(\"patch\", { request: [\"f0\", \"7d\", \"00\", \"f7\"],\n"
                  "    match: { prefix: [\"f0\", \"7d\"] },\n"
                  "    offset: 2, fields: [{ parameter: \"vcf\", offset: 0 }] });\n"
                  "}\n"
                  "function onDrive() { ce.device.write(\"vcf\", 64); }\n"
                  "function onAsk() { requestDump(\"patch\"); }\n"
                  "function onPorts() { log(\"ports \" + ce.device.ports().length); }\n"
                  "function onWait() {\n"
                  "  requestDump(\"patch\", function(values, info) {\n"
                  "    log(\"back \" + info.ok + \" \" + values.vcf);\n"
                  "  });\n"
                  "}\n"));
            runtime.loadScripts (juce::var (scripts));      // also clears the declarations above
            runtime.runAction ("onBuild", juce::var());
            check (runtime.hasDeviceParameter ("mainSynth", "vcf"),
                   juce::String (lang) + ": a script declared a parameter");
            check (runtime.hasDeviceDump ("mainSynth", "patch"),
                   juce::String (lang) + ": …and a dump layout");

            // write() on a declared parameter goes out as raw bytes — no profile involved.
            host.rawSends.clear();
            host.deviceWrites.clear();
            runtime.runAction ("onDrive", juce::var());
            check (host.rawSends.size() == 1 && host.rawSends[0] == "B0 4A 40",
                   juce::String (lang) + ": writing a declared parameter sends its own bytes");
            check (host.deviceWrites.isEmpty(),
                   juce::String (lang) + ": …and never reaches the profile's encoder");

            // requestDump on a declared layout sends the layout's own request bytes.
            host.rawSends.clear();
            host.dumpRequests.clear();
            runtime.runAction ("onAsk", juce::var());
            check (host.rawSends.size() == 1 && host.rawSends[0] == "F0 7D 00 F7",
                   juce::String (lang) + ": requestDump sends the declared request");
            check (host.dumpRequests.isEmpty(),
                   juce::String (lang) + ": …rather than falling through to the profile's sync");

            // ports() reaches the host as a query kind, so one primitive still backs every read.
            host.deviceQueries.clear();
            runtime.runAction ("onPorts", juce::var());
            check (host.deviceQueries.contains ("ports:"), juce::String (lang) + ": ports() is a deviceQuery kind");

            // The callback: fire-and-forget was the odd one out, and this is the loop closing.
            host.logs.clear();
            runtime.runAction ("onWait", juce::var());
            auto* values = new juce::DynamicObject();
            values->setProperty ("vcf", 42);
            auto* payload = new juce::DynamicObject();
            payload->setProperty ("values", juce::var (values));
            payload->setProperty ("kind", "patch");
            payload->setProperty ("role", "mainSynth");
            // ONE owning var, reused below. Wrapping the raw pointer twice would free the object
            // when the first temporary died and hand the second dispatch a dangling pointer.
            const juce::var dumpPayload (payload);
            runtime.dispatchEvent ("onDumpReceived", "", dumpPayload);
            check (host.logs.contains ("back true 42"),
                   juce::String (lang) + ": requestDump's callback got the dump it asked for");

            // …once. A waiter that fired again on the next dump is the failure this ordering rule
            // exists to prevent, and it only shows up on the SECOND dump.
            host.logs.clear();
            runtime.dispatchEvent ("onDumpReceived", "", dumpPayload);
            check (host.logs.isEmpty(), juce::String (lang) + ": …and is not armed for the next one");
        }

        // -- what the shared cases cannot carry: numbers as each engine hands them over (a template's
        // 0x41 was read back as hex 65), a Lua table with a hole, and a refused write from a script.
        for (const char* lang : { "lua", "javascript" })
        {
            const bool isLua = juce::String (lang) == "lua";
            juce::Array<juce::var> scripts;
            scripts.add (makeScript ("codec", lang, "panel", "onDefs", "*", isLua
                ? "function onDefs()\n"
                  "  ce.device.defineParameter(\"num\", { sysex = { 0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x01, 0x33, \"$value\", \"$checksum\", 0xF7 } })\n"
                  "  ce.device.defineParameter(\"hole\", { sysex = { 0xF0, nil, 0x41 } })\n"
                  "  ce.device.defineParameter(\"sw\", { type = \"boolean\", cc = 65, trueValue = 127 })\n"
                  "end\n"
                  "function onNum() ce.device.write(\"num\", 64) end\n"
                  "function onSw() ce.device.write(\"sw\", \"enabled\") end\n"
                : "function onDefs() {\n"
                  "  ce.device.defineParameter(\"num\", { sysex: [0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x01, 0x33, \"$value\", \"$checksum\", 0xF7] });\n"
                  "  ce.device.defineParameter(\"hole\", { sysex: [0xF0, null, 0x41] });\n"
                  "  ce.device.defineParameter(\"sw\", { type: \"boolean\", cc: 65, trueValue: 127 });\n"
                  "}\n"
                  "function onNum() { ce.device.write(\"num\", 64); }\n"
                  "function onSw() { ce.device.write(\"sw\", \"enabled\"); }\n"));
            runtime.loadScripts (juce::var (scripts));
            errors.clear();
            host.levelled.clear();
            runtime.runAction ("onDefs", juce::var());
            const auto engine = juce::String (" (") + lang + ")";
            check (host.levelled.size() == 1 && host.levelled[0].startsWith ("warn:defineParameter(\"num\"): this is a Roland template"),
                   "a Roland template written as numbers gets the Roland warning" + engine
                       + " (got " + host.levelled.joinIntoString (" | ") + ")");
            check (errors.contains ("[script runtime] defineParameter(\"hole\"): in the sysex template, nothing at position 1 "
                                    "is not a byte, so the parameter was not defined."),
                   "a hole in a template is nothing, at the position the editor names" + engine
                       + " (got " + errors.joinIntoString (" | ") + ")");

            host.rawSends.clear();
            runtime.runAction ("onNum", juce::var());
            check (host.rawSends.size() == 1 && host.rawSends[0] == "F0 41 10 42 12 40 01 33 40 27 F7",
                   "numbers in a template are the bytes they say" + engine
                       + " (got " + host.rawSends.joinIntoString (" | ") + ")");

            host.rawSends.clear();
            host.levelled.clear();
            runtime.runAction ("onSw", juce::var());
            check (host.rawSends.isEmpty() && host.levelled.contains (
                       "error:deviceWrite(\"sw\"): \"enabled\" is not on or off, so nothing was sent. Write true or false, a "
                       "number (0 is off, any other number is on), or \"on\", \"off\", \"true\" or \"false\"."),
                   "a switch written as a word it does not know sends nothing, and says so" + engine
                       + " (got " + host.levelled.joinIntoString (" | ") + ")");
        }

        // Reloading the script set drops the declarations with it: a parameter declared by the
        // panel being torn down must not answer for the panel replacing it.
        check (! runtime.hasDeviceParameter ("mainSynth", "cutoff"),
               "loadScripts cleared the declarations the previous set made");
    }

    // 35) ce.math expanded: wrap, map, quantize, choice, decibels (design doc §30) ---------------
    //
    // Every value here is also asserted by CE/web/test/scriptMath.test.js. That is the whole point
    // of the section: these are the numbers a panel gets in the editor, and they have to be the
    // numbers it gets in the shipped plugin.
    for (const char* lang : { "lua", "javascript" })
    {
        const bool isLua = juce::String (lang) == "lua";
        juce::Array<juce::var> scripts;
        scripts.add (makeScript ("m", lang, "panel", "onMath", "*", isLua
            ? "function onMath()\n"
              // wrap: the reason the verb exists. Lua's % is FLOORED and JavaScript's is TRUNCATED,
              // so (-1) % 12 already differs between these two engines. wrap() must not.
              "  log(\"w \" .. tostring(wrap(-1, 0, 12)) .. \" \" .. tostring(wrap(12, 0, 12))\n"
              "      .. \" \" .. tostring(wrap(-65, -64, 64)) .. \" \" .. tostring(wrap(5, 3, 3)))\n"
              "  local knee = { {0, 0}, {0.5, 0.9}, {1, 1} }\n"
              "  log(\"m \" .. tostring(mapCurve(0.25, knee)) .. \" \" .. tostring(mapCurve(5, knee)))\n"
              "  local step = { {0, 0}, {0.5, 0.2}, {0.5, 0.8}, {1, 1} }\n"
              "  log(\"s \" .. tostring(mapCurve(0.5, step)))\n"
              "  log(\"q \" .. tostring(quantizeTo(9, {0, 8, 16})) .. \" \" .. tostring(quantizeTo(4, {0, 8})))\n"
              "  log(\"d \" .. tostring(dbToGain(0)) .. \" \" .. tostring(gainToDb(0)))\n"
              "  randomSeed(11)\n"
              "  randomChoice({\"a\", \"b\"}, {1, 3})\n"
              "  local afterWeighted = random()\n"
              "  randomSeed(11)\n"
              "  randomChoice({\"a\", \"b\"})\n"
              "  log(\"draws \" .. tostring(random() == afterWeighted))\n"
              "  randomSeed(3)\n"
              "  log(\"zero \" .. tostring(randomChoice({\"never\", \"always\"}, {0, 1})))\n"
              "  curve(0.5, \"sine\")\n"
              "end\n"
            : "function onMath() {\n"
              "  log(\"w \" + wrap(-1, 0, 12) + \" \" + wrap(12, 0, 12)\n"
              "      + \" \" + wrap(-65, -64, 64) + \" \" + wrap(5, 3, 3));\n"
              "  var knee = [[0, 0], [0.5, 0.9], [1, 1]];\n"
              "  log(\"m \" + mapCurve(0.25, knee) + \" \" + mapCurve(5, knee));\n"
              "  var step = [[0, 0], [0.5, 0.2], [0.5, 0.8], [1, 1]];\n"
              "  log(\"s \" + mapCurve(0.5, step));\n"
              "  log(\"q \" + quantizeTo(9, [0, 8, 16]) + \" \" + quantizeTo(4, [0, 8]));\n"
              "  log(\"d \" + dbToGain(0) + \" \" + gainToDb(0));\n"
              "  randomSeed(11);\n"
              "  randomChoice([\"a\", \"b\"], [1, 3]);\n"
              "  var afterWeighted = random();\n"
              "  randomSeed(11);\n"
              "  randomChoice([\"a\", \"b\"]);\n"
              "  log(\"draws \" + (random() === afterWeighted));\n"
              "  randomSeed(3);\n"
              "  log(\"zero \" + randomChoice([\"never\", \"always\"], [0, 1]));\n"
              "  curve(0.5, \"sine\");\n"
              "}\n"));
        runtime.loadScripts (juce::var (scripts));
        host.logs.clear();
        runtime.runAction ("onMath", juce::var());

        const auto line = [&host] (const juce::String& prefix) -> juce::String
        {
            for (const auto& l : host.logs) if (l.startsWith (prefix)) return l;
            return {};
        };
        const juce::String tag (lang);

        // The numbers, not "it returned something". Lua prints 11.0 for a float-valued 11, so each
        // check compares the leading number rather than the whole spelling.
        const auto w = juce::StringArray::fromTokens (line ("w ").fromFirstOccurrenceOf ("w ", false, false), " ", "");
        check (w.size() == 4 && w[0].getDoubleValue() == 11.0, tag + ": wrap(-1, 0, 12) is 11, not the language's -1");
        check (w.size() == 4 && w[1].getDoubleValue() == 0.0, tag + ": wrap is half-open, so wrap(12, 0, 12) is 0");
        check (w.size() == 4 && w[2].getDoubleValue() == 63.0, tag + ": wrap works off a range that does not start at zero");
        check (w.size() == 4 && w[3].getDoubleValue() == 3.0, tag + ": an empty range has one answer, not NaN");

        const auto m = juce::StringArray::fromTokens (line ("m ").fromFirstOccurrenceOf ("m ", false, false), " ", "");
        check (m.size() == 2 && std::abs (m[0].getDoubleValue() - 0.45) < 1e-9, tag + ": map interpolates within a segment");
        check (m.size() == 2 && std::abs (m[1].getDoubleValue() - 1.0) < 1e-9, tag + ": …and holds past the last point rather than extrapolating");
        check (std::abs (line ("s ").fromFirstOccurrenceOf ("s ", false, false).getDoubleValue() - 0.8) < 1e-9,
               tag + ": a step's breakpoint belongs to the value it steps to");

        const auto q = juce::StringArray::fromTokens (line ("q ").fromFirstOccurrenceOf ("q ", false, false), " ", "");
        check (q.size() == 2 && q[0].getDoubleValue() == 8.0, tag + ": quantizeTo picks the nearest of a list");
        check (q.size() == 2 && q[1].getDoubleValue() == 0.0, tag + ": …and a tie goes to the lower value");

        const auto d = juce::StringArray::fromTokens (line ("d ").fromFirstOccurrenceOf ("d ", false, false), " ", "");
        check (d.size() == 2 && std::abs (d[0].getDoubleValue() - 1.0) < 1e-9, tag + ": 0 dB is a gain of 1");
        check (d.size() == 2 && d[1].getDoubleValue() == -144.0, tag + ": silence is the noise floor, not -inf");

        // The draw count, not the distribution: a weighted pick consuming a different amount of the
        // sequence would change everything after it, and only this notices.
        check (line ("draws ").contains ("true"), tag + ": a weighted choice draws exactly one number, as an even one does");
        check (line ("zero ").contains ("always"), tag + ": a weight of zero is never picked");

        // curve() used to return the input in silence for a name it did not know, which reads as a
        // curve that does nothing rather than as a name that was never applied.
        bool reported = false;
        for (const auto& l : host.logs) if (l.contains ("unknown shape")) reported = true;
        check (reported, tag + ": curve reports a shape it does not know");
    }

    // 36) ce.math completed: range, shaping, lists, randomness, geometry (design doc §32) --------
    //
    // The numbers are the ones CE/web/test/scriptMath.test.js asserts, and they were produced by
    // executing the JS and Python prelude sources side by side. A panel doing this arithmetic in
    // the editor has to get the same answer in the shipped plugin — including the seeded shuffle,
    // which is the check that proves the generator has not diverged.
    for (const char* lang : { "lua", "javascript" })
    {
        const bool isLua = juce::String (lang) == "lua";
        juce::Array<juce::var> scripts;
        scripts.add (makeScript ("m2", lang, "panel", "onMath2", "*", isLua
            ? "function onMath2()\n"
              "  log(\"r \" .. tostring(norm(150, 0, 100)) .. \" \" .. tostring(denorm(0.25, 0, 200))\n"
              "      .. \" \" .. tostring(bipolar(0.5)) .. \" \" .. tostring(unipolar(-1)))\n"
              "  log(\"f \" .. tostring(fold(13, 0, 12)) .. \" \" .. tostring(fold(-1, 0, 12))\n"
              "      .. \" \" .. tostring(indexOfRange(1, 8)))\n"
              "  log(\"x \" .. tostring(crossfade(0, 1, 0.5, \"equalPower\"))\n"
              "      .. \" \" .. tostring(approach(0, 10, 3)) .. \" \" .. tostring(roundTo(1.23456, 2)))\n"
              "  log(\"a \" .. tostring(almost(0.1 + 0.2, 0.3)))\n"
              "  log(\"l \" .. tostring(minOf({3,1,2})) .. \" \" .. tostring(maxOf({3,1,2}))\n"
              "      .. \" \" .. tostring(sumOf({1,2,3})) .. \" \" .. tostring(meanOf({1,2,3})))\n"
              "  local bl = blend({0,10}, {10,20,30}, 0.5)\n"
              "  log(\"b \" .. tostring(#bl) .. \" \" .. tostring(bl[1]) .. \" \" .. tostring(bl[2]))\n"
              "  randomSeed(9)\n"
              "  local sh = shuffle({1,2,3,4,5})\n"
              "  log(\"s \" .. table.concat(sh, \",\"))\n"
              "  randomSeed(21) randomGaussian()\n"
              "  local afterG = random()\n"
              "  randomSeed(21) random() random()\n"
              "  log(\"g \" .. tostring(random() == afterG))\n"
              "  log(\"d \" .. tostring(angleOf(0,0,0,-1)) .. \" \" .. tostring(angleOf(0,0,1,0))\n"
              "      .. \" \" .. tostring(angleOf(0,0,-1,0)) .. \" \" .. tostring(distance(0,0,3,4)))\n"
              "end\n"
            : "function onMath2() {\n"
              "  log(\"r \" + norm(150, 0, 100) + \" \" + denorm(0.25, 0, 200)\n"
              "      + \" \" + bipolar(0.5) + \" \" + unipolar(-1));\n"
              "  log(\"f \" + fold(13, 0, 12) + \" \" + fold(-1, 0, 12) + \" \" + indexOfRange(1, 8));\n"
              "  log(\"x \" + crossfade(0, 1, 0.5, \"equalPower\")\n"
              "      + \" \" + approach(0, 10, 3) + \" \" + roundTo(1.23456, 2));\n"
              "  log(\"a \" + almost(0.1 + 0.2, 0.3));\n"
              "  log(\"l \" + minOf([3,1,2]) + \" \" + maxOf([3,1,2])\n"
              "      + \" \" + sumOf([1,2,3]) + \" \" + meanOf([1,2,3]));\n"
              "  var bl = blend([0,10], [10,20,30], 0.5);\n"
              "  log(\"b \" + bl.length + \" \" + bl[0] + \" \" + bl[1]);\n"
              "  randomSeed(9);\n"
              "  log(\"s \" + shuffle([1,2,3,4,5]).join(\",\"));\n"
              "  randomSeed(21); randomGaussian();\n"
              "  var afterG = random();\n"
              "  randomSeed(21); random(); random();\n"
              "  log(\"g \" + (random() === afterG));\n"
              "  log(\"d \" + angleOf(0,0,0,-1) + \" \" + angleOf(0,0,1,0)\n"
              "      + \" \" + angleOf(0,0,-1,0) + \" \" + distance(0,0,3,4));\n"
              "}\n"));
        runtime.loadScripts (juce::var (scripts));
        host.logs.clear();
        runtime.runAction ("onMath2", juce::var());

        const auto line = [&host] (const juce::String& prefix) -> juce::String
        {
            for (const auto& l : host.logs) if (l.startsWith (prefix)) return l;
            return {};
        };
        const auto fields = [&line] (const char* prefix)
        {
            const juce::String p (prefix);
            return juce::StringArray::fromTokens (line (p).fromFirstOccurrenceOf (p, false, false), " ", "");
        };
        const juce::String tag (lang);
        const auto near = [] (const juce::String& s, double want) { return std::abs (s.getDoubleValue() - want) < 1e-9; };

        const auto r = fields ("r ");
        check (r.size() == 4 && near (r[0], 1.0), tag + ": norm CLAMPS, which scale does not");
        check (r.size() == 4 && near (r[1], 50.0), tag + ": denorm maps a 0-1 position back");
        check (r.size() == 4 && near (r[2], 0.0) && near (r[3], 0.0), tag + ": bipolar / unipolar are inverses");

        const auto f = fields ("f ");
        check (f.size() == 3 && near (f[0], 11.0), tag + ": fold reflects where wrap jumps");
        check (f.size() == 3 && near (f[1], 1.0), tag + ": …below the range too");
        check (f.size() == 3 && near (f[2], 7.0), tag + ": index never returns one past the end");

        const auto x = fields ("x ");
        check (x.size() == 3 && near (x[0], 0.7071067811865475), tag + ": the equal-power law does not dip");
        check (x.size() == 3 && near (x[1], 3.0), tag + ": approach moves by one step");
        check (x.size() == 3 && near (x[2], 1.23), tag + ": roundTo returns a NUMBER");
        check (line ("a ").contains ("true"), tag + ": almost is what == is assumed to mean");

        const auto l = fields ("l ");
        check (l.size() == 4 && near (l[0], 1.0) && near (l[1], 3.0), tag + ": min/max over a LIST");
        check (l.size() == 4 && near (l[2], 6.0) && near (l[3], 2.0), tag + ": sum/mean over a list");

        const auto b = fields ("b ");
        check (b.size() == 3 && b[0].getIntValue() == 2, tag + ": blend takes the SHORTER length");
        check (b.size() == 3 && near (b[1], 5.0) && near (b[2], 15.0), tag + ": …and interpolates each element");

        // The seeded permutation, byte for byte. If a generator or a Fisher-Yates index ever
        // diverges, a shuffled pattern stops replaying and nothing else would notice.
        check (line ("s ").contains ("3,2,4,5,1"), tag + ": the same seed shuffles the same way (got " + line ("s ") + ")");
        // Box-Muller must consume exactly two draws — caching the second value, as the textbook
        // version does, would make what follows a gaussian alternate.
        check (line ("g ").contains ("true"), tag + ": a gaussian draws exactly twice");

        const auto d = fields ("d ");
        // ce.draw's convention: degrees, 0 at twelve o'clock, clockwise. Left is 270, not -90.
        check (d.size() == 4 && near (d[0], 0.0) && near (d[1], 90.0), tag + ": angleOf puts 0 at twelve o'clock");
        check (d.size() == 4 && near (d[2], 270.0), tag + ": …and wraps left to 270 rather than -90");
        check (d.size() == 4 && near (d[3], 5.0), tag + ": distance is a plain hypotenuse");
    }

    // 37) ce.music in a key: spelling, degree, diatonic chords, voicing, arp walk (design doc §37)
    //
    // The fixtures CE/web/test/scriptMusic.test.js pins against the Chord Pad's, the Harmoniser's
    // and the Arpeggiator's OWN functions. Here they are pinned per engine, because the failure
    // this guards against is not "the maths is wrong" — the web suite catches that — but "one
    // engine spells it differently", which produces a panel that labels a pad E♭m in the editor
    // and D♯m in the shipped plugin.
    for (const char* lang : { "lua", "javascript" })
    {
        const bool isLua = juce::String (lang) == "lua";
        juce::Array<juce::var> scripts;
        scripts.add (makeScript ("mk", lang, "panel", "onKey", "*", isLua
            ? "local function j(t) local s = \"\" for i, v in ipairs(t) do s = s .. (i > 1 and \",\" or \"\") .. tostring(v) end return s end\n"
              "function onKey()\n"
              "  log(\"n \" .. tostring(ce.music.number(\"Eb4\")) .. \" \" .. tostring(ce.music.number(\"E\\u{266D}4\"))\n"
              "      .. \" \" .. tostring(ce.music.number(\"Cb4\")) .. \" \" .. tostring(ce.music.number(\"nonsense\")))\n"
              "  log(\"sp \" .. ce.music.name(63, true) .. \" \" .. ce.music.name(61, false) .. \" \" .. ce.music.name(61)\n"
              "      .. \" \" .. tostring(ce.music.spelling(60, \"minor\")) .. \" \" .. tostring(ce.music.spelling(60, \"major\")))\n"
              "  log(\"dg \" .. tostring(ce.music.inScale(62, 60, \"major\")) .. \" \" .. tostring(ce.music.degree(67, 60, \"major\"))\n"
              "      .. \" \" .. tostring(ce.music.degree(61, 60, \"major\")))\n"
              "  local v = ce.music.degreeChord(60, \"major\", 5)\n"
              "  log(\"dc \" .. v.name .. \" \" .. v.roman .. \" \" .. j(v.notes))\n"
              "  local b = ce.music.degreeChord(60, \"minor\", 3)\n"
              "  log(\"db \" .. b.name .. \" \" .. b.roman .. \" \" .. j(b.notes))\n"
              "  local t = ce.music.degreeChord(60, \"major\", 2, 4)\n"
              "  log(\"dt \" .. t.name .. \" \" .. t.roman .. \" \" .. j(t.notes))\n"
              "  log(\"q \" .. ce.music.quality({60,63,70}) .. \" \" .. ce.music.quality({60,63,66,69}))\n"
              "  log(\"vl \" .. j(ce.music.lead({65,69,72}, {60,64,67})))\n"
              "  log(\"oc \" .. j(ce.music.octaves({60,64,67}, 2)))\n"
              "  local a = ce.music.arp({60,64,67}, \"updown\")\n"
              "  local flat = {} for i = 1, #a do flat[i] = a[i][1] end\n"
              "  log(\"ar \" .. tostring(#a) .. \" \" .. j(flat))\n"
              "end\n"
            : "function onKey() {\n"
              "  log(\"n \" + noteNumber(\"Eb4\") + \" \" + noteNumber(\"E\\u266D4\")\n"
              "      + \" \" + noteNumber(\"Cb4\") + \" \" + noteNumber(\"nonsense\"));\n"
              "  log(\"sp \" + noteName(63, true) + \" \" + noteName(61, false) + \" \" + noteName(61)\n"
              "      + \" \" + noteSpelling(60, \"minor\") + \" \" + noteSpelling(60, \"major\"));\n"
              "  log(\"dg \" + inScale(62, 60, \"major\") + \" \" + scaleDegree(67, 60, \"major\")\n"
              "      + \" \" + scaleDegree(61, 60, \"major\"));\n"
              "  var v = degreeChord(60, \"major\", 5);\n"
              "  log(\"dc \" + v.name + \" \" + v.roman + \" \" + v.notes.join(\",\"));\n"
              "  var b = degreeChord(60, \"minor\", 3);\n"
              "  log(\"db \" + b.name + \" \" + b.roman + \" \" + b.notes.join(\",\"));\n"
              "  var t = degreeChord(60, \"major\", 2, 4);\n"
              "  log(\"dt \" + t.name + \" \" + t.roman + \" \" + t.notes.join(\",\"));\n"
              "  log(\"q \" + chordQuality([60,63,70]) + \" \" + chordQuality([60,63,66,69]));\n"
              "  log(\"vl \" + voiceLead([65,69,72], [60,64,67]).join(\",\"));\n"
              "  log(\"oc \" + expandOctaves([60,64,67], 2).join(\",\"));\n"
              "  var a = arpOrder([60,64,67], \"updown\");\n"
              "  log(\"ar \" + a.length + \" \" + a.map(function (s) { return s[0]; }).join(\",\"));\n"
              "}\n"));
        runtime.loadScripts (juce::var (scripts));
        host.logs.clear();
        runtime.runAction ("onKey", juce::var());

        const auto line = [&host] (const juce::String& prefix) -> juce::String
        {
            for (const auto& l : host.logs) if (l.startsWith (prefix)) return l;
            return {};
        };
        const juce::String tag (lang);

        // Both accidental spellings read back to the same note, and a name the parser cannot read
        // is NOTHING rather than 0 — "nil" in Lua, "undefined" in JavaScript, but never "0".
        const auto n = line ("n ");
        check (n.contains ("63 63 59"), tag + ": Eb4, E♭4 and Cb4 (got " + n + ")");
        check (! n.fromFirstOccurrenceOf ("59 ", false, false).startsWith ("0"),
               tag + ": an unreadable name must not read as note 0 (got " + n + ")");

        // The spelling tables are the panel's, so these are the exact characters a Chord Pad draws.
        const auto sp = line ("sp ");
        check (sp.contains ("E♭4"), tag + ": the flat spelling is the panel's ♭ (got " + sp + ")");
        check (sp.contains ("C♯4"), tag + ": …and the sharp spelling its ♯");
        check (sp.contains ("C#4"), tag + ": while the no-argument form stays plain ASCII");
        check (sp.contains ("true") && sp.contains ("false"),
               tag + ": C minor spells flats, C major does not");

        const auto dg = line ("dg ");
        check (dg.contains ("true 5"), tag + ": degrees are 1-based, so the dominant is 5 (got " + dg + ")");
        check (! dg.fromFirstOccurrenceOf ("true 5 ", false, false).startsWith ("0"),
               tag + ": a note outside the key has NO degree, not degree 0");

        check (line ("dc ").contains ("G V 67,71,74"), tag + ": the V of C major (got " + line ("dc ") + ")");
        check (line ("db ").contains ("E♭ ♭III 63,67,70"),
               tag + ": a borrowed degree reads ♭III and spells E♭ (got " + line ("db ") + ")");
        check (line ("dt ").contains ("Dm7 ii 62,65,69,72"),
               tag + ": a seventh on the second degree (got " + line ("dt ") + ")");
        check (line ("q ").contains ("min7 dim7"), tag + ": quality names a chord from its notes");
        check (line ("vl ").contains ("60,65,69"),
               tag + ": voice leading picks the inversion that moves least (got " + line ("vl ") + ")");
        check (line ("oc ").contains ("60,64,67,72,76,79"), tag + ": the octave expansion");
        check (line ("ar ").contains ("4 60,64,67,64"),
               tag + ": updown does not repeat the endpoints (got " + line ("ar ") + ")");
    }

    // 38) ce.time's grid: divisions, position, steps, swing, cycles, loops, tap (design doc §38)
    //
    // The fixtures CE/web/test/scriptTime.test.js pins against utils/transportLayout.js — the
    // master clock every synced component runs on. Here they are pinned per engine, because the
    // failure this guards against is one engine stepping a sequence at a different third of a beat
    // from the Arpeggiator drawn beside it, which nothing fails on.
    for (const char* lang : { "lua", "javascript" })
    {
        const bool isLua = juce::String (lang) == "lua";
        juce::Array<juce::var> scripts;
        scripts.add (makeScript ("tm", lang, "panel", "onGrid", "*", isLua
            ? "local function j(t) local s = \"\" for i, v in ipairs(t) do s = s .. (i > 1 and \",\" or \"\") .. tostring(v) end return s end\n"
              "function onGrid()\n"
              "  log(\"d \" .. tostring(ce.time.division(\"1/16\")) .. \" \" .. tostring(ce.time.division(\"1/8T\"))\n"
              "      .. \" \" .. tostring(ce.time.division(\"1/4D\")) .. \" \" .. tostring(ce.time.division(\"1/3\")))\n"
              "  log(\"dn \" .. tostring(#ce.time.divisions()) .. \" \" .. ce.time.divisions()[1].id .. \" \" .. ce.time.divisions()[1].label)\n"
              "  log(\"p \" .. ce.time.position(4.5).text .. \" \" .. ce.time.position(4.5, 3).text .. \" \" .. ce.time.position(0).text)\n"
              "  log(\"s \" .. tostring(ce.time.step(2.5, \"1/16\")) .. \" \" .. tostring(ce.time.step(2.5, \"1/8T\")))\n"
              "  local a = ce.time.steps(0, 1, \"1/16\")\n"
              "  local b = ce.time.steps(0, 100, \"1/16\", 4)\n"
              "  log(\"cs \" .. j(a.steps) .. \" \" .. tostring(a.dropped) .. \" \" .. j(b.steps) .. \" \" .. tostring(b.dropped))\n"
              "  log(\"sw \" .. tostring(ce.time.swing(0, 1, \"1/16\")) .. \" \" .. tostring(ce.time.swing(1, 1, \"1/16\"))\n"
              "      .. \" \" .. tostring(ce.time.swing(1, 0.5, \"1/16\")))\n"
              "  local c = ce.time.cycle(6, 1, 4)\n"
              "  log(\"cy \" .. tostring(c.phase) .. \" \" .. tostring(c.count) .. \" \" .. tostring(c.length))\n"
              "  local l1, l2 = ce.time.looped(0, 4, 8), ce.time.looped(13, 4, 8)\n"
              "  log(\"lp \" .. tostring(l1.beats) .. \" \" .. tostring(l1.pass) .. \" \" .. tostring(l2.beats) .. \" \" .. tostring(l2.pass))\n"
              "  log(\"tp \" .. tostring(ce.time.tap({1000,1500,2000,2500})) .. \" \" .. tostring(ce.time.tap({1000,1500,6000,6500})))\n"
              "  log(\"ck \" .. tostring(math.floor(ce.time.clockTempo({20.8333,20.8333,20.8333}) + 0.5)))\n"
              "  local t0 = ce.time.now()\n"
              "  log(\"nw \" .. tostring(type(t0) == \"number\" and ce.time.now() >= t0))\n"
              "  startTimer(\"grid\", 1000) startTimer(\"other\", 1000)\n"
              "  log(\"tm \" .. j(ce.time.timers()))\n"
              "  stopTimer(\"grid\") stopTimer(\"other\")\n"
              "  log(\"tm2 \" .. tostring(#ce.time.timers()))\n"
              "end\n"
            : "function onGrid() {\n"
              "  log(\"d \" + beatsPerDivision(\"1/16\") + \" \" + beatsPerDivision(\"1/8T\")\n"
              "      + \" \" + beatsPerDivision(\"1/4D\") + \" \" + beatsPerDivision(\"1/3\"));\n"
              "  log(\"dn \" + divisionNames().length + \" \" + divisionNames()[0].id + \" \" + divisionNames()[0].label);\n"
              "  log(\"p \" + barBeatAt(4.5).text + \" \" + barBeatAt(4.5, 3).text + \" \" + barBeatAt(0).text);\n"
              "  log(\"s \" + stepAt(2.5, \"1/16\") + \" \" + stepAt(2.5, \"1/8T\"));\n"
              "  var a = stepsBetween(0, 1, \"1/16\"), b = stepsBetween(0, 100, \"1/16\", 4);\n"
              "  log(\"cs \" + a.steps.join(\",\") + \" \" + a.dropped + \" \" + b.steps.join(\",\") + \" \" + b.dropped);\n"
              "  log(\"sw \" + swingOffset(0, 1, \"1/16\") + \" \" + swingOffset(1, 1, \"1/16\")\n"
              "      + \" \" + swingOffset(1, 0.5, \"1/16\"));\n"
              "  var c = cycleAt(6, 1, 4);\n"
              "  log(\"cy \" + c.phase + \" \" + c.count + \" \" + c.length);\n"
              "  var l1 = loopedBeats(0, 4, 8), l2 = loopedBeats(13, 4, 8);\n"
              "  log(\"lp \" + l1.beats + \" \" + l1.pass + \" \" + l2.beats + \" \" + l2.pass);\n"
              "  log(\"tp \" + tapTempo([1000,1500,2000,2500]) + \" \" + tapTempo([1000,1500,6000,6500]));\n"
              "  log(\"ck \" + Math.floor(clockTempo([20.8333,20.8333,20.8333]) + 0.5));\n"
              "  var t0 = nowMs();\n"
              "  log(\"nw \" + (typeof t0 === \"number\" && nowMs() >= t0));\n"
              "  startTimer(\"grid\", 1000); startTimer(\"other\", 1000);\n"
              "  log(\"tm \" + runningTimers().join(\",\"));\n"
              "  stopTimer(\"grid\"); stopTimer(\"other\");\n"
              "  log(\"tm2 \" + runningTimers().length);\n"
              "}\n"));
        runtime.loadScripts (juce::var (scripts));
        host.logs.clear();
        runtime.runAction ("onGrid", juce::var());

        const auto line = [&host] (const juce::String& prefix) -> juce::String
        {
            for (const auto& l : host.logs) if (l.startsWith (prefix)) return l;
            return {};
        };
        const auto fields = [&line] (const char* prefix)
        {
            const juce::String p (prefix);
            return juce::StringArray::fromTokens (line (p).fromFirstOccurrenceOf (p, false, false), " ", "");
        };
        const juce::String tag (lang);
        const auto near = [] (const juce::String& s, double want) { return std::abs (s.getDoubleValue() - want) < 1e-9; };

        const auto d = fields ("d ");
        check (d.size() == 4 && near (d[0], 0.25) && near (d[1], 1.0 / 3.0) && near (d[2], 1.5),
               tag + ": the division table (got " + line ("d ") + ")");
        // An unknown division is NOTHING, not the component's 1/16 fallback — "nil" in Lua,
        // "undefined" in JavaScript, but never 0.25.
        check (d.size() == 4 && ! near (d[3], 0.25), tag + ": an unknown division must not fall back");

        check (line ("dn ").contains ("14 1/1 Whole"), tag + ": divisions lists them in picker order");
        check (line ("p ").contains ("2.1.12 2.2.12 1.1.00"),
               tag + ": the bar.beat.tick readout (got " + line ("p ") + ")");
        check (line ("s ").contains ("10 7"), tag + ": step index (got " + line ("s ") + ")");
        check (line ("cs ").contains ("1,2,3,4 0 397,398,399,400 396"),
               tag + ": crossed steps keep the most RECENT and report the drop (got " + line ("cs ") + ")");

        const auto sw = fields ("sw ");
        check (sw.size() == 3 && near (sw[0], 0.0), tag + ": the downbeat never swings");
        check (sw.size() == 3 && near (sw[1], 0.125) && near (sw[2], 0.0625),
               tag + ": …and an odd step by up to half a step (got " + line ("sw ") + ")");

        const auto cy = fields ("cy ");
        check (cy.size() == 3 && near (cy[0], 0.5) && near (cy[1], 1.0) && near (cy[2], 4.0),
               tag + ": cycle phase, count and length (got " + line ("cy ") + ")");

        const auto lp = fields ("lp ");
        check (lp.size() == 4 && near (lp[0], 0.0) && near (lp[1], -1.0),
               tag + ": before the loop the position is untouched and the pass is -1");
        check (lp.size() == 4 && near (lp[2], 5.0) && near (lp[3], 1.0),
               tag + ": …and inside it folds (got " + line ("lp ") + ")");

        const auto tp = fields ("tp ");
        check (tp.size() == 2 && near (tp[0], 120.0), tag + ": four taps half a second apart is 120");
        check (tp.size() == 2 && near (tp[1], 120.0),
               tag + ": a PAUSE starts a new measurement rather than poisoning the average");
        check (line ("ck ").contains ("120"), tag + ": clock pulses at 24 PPQN (got " + line ("ck ") + ")");
        check (line ("nw ").contains ("true"), tag + ": now() is a number and does not go backwards");

        check (line ("tm ").contains ("grid,other"),
               tag + ": timers lists what was started by name, sorted (got " + line ("tm ") + ")");
        check (line ("tm2 ").contains ("0"), tag + ": …and forgets them when they are stopped");
    }

    // 39) ce.anim: the panel's easings, envelopes, repeat, and the four verbs stop() is not
    //     (design doc §39)
    //
    // ce.anim's engine is NOT in the preludes — it lives HERE, in ScriptRuntime — so the
    // cross-runtime pair is this file and the WebView runtime, and scriptPreludeAgreement.test.js
    // cannot see it. These are the same fixtures CE/web/test/scriptAnim.test.js asserts.
    {
        // The named easings are the Properties panel's cubic-beziers, evaluated numerically. The
        // numbers below came from the WebView solver: if the two ever disagree, an author who set
        // outCubic in the Animations section and wrote curve = "outCubic" in a script would get two
        // different motions with nothing to tell them apart.
        check (std::abs (ScriptRuntime::animationEase (0.25, "outCubic") - 0.6003000532022035) < 1e-9,
               "outCubic is the panel's bezier, not a lookalike cubic");
        check (std::abs (ScriptRuntime::animationEase (0.5, "outQuad") - 0.7713235622464706) < 1e-9,
               "outQuad is the panel's bezier — 1-(1-t)^2 would be 0.75");
        check (std::abs (ScriptRuntime::animationEase (0.5, "inQuad") - 0.25599323438193494) < 1e-9,
               "inQuad likewise — t^2 would be 0.25");
        check (std::abs (ScriptRuntime::animationEase (0.5, "inOutQuad") - 0.5147843674574845) < 1e-9,
               "inOutQuad");
        // The five the animation overhaul added reach this engine through the generated table. The
        // "back" curves leave [0, 1] on purpose, so they are the ones worth pinning: a solver that
        // clamped y, or a sign lost in generation, would still pass every curve above.
        check (std::abs (ScriptRuntime::animationEase (0.5, "outBack") - 1.0675526850696229) < 1e-9,
               "outBack overshoots past 1, as the panel's bezier does");
        check (std::abs (ScriptRuntime::animationEase (0.25, "inBack") - (-0.08694641804551471)) < 1e-9,
               "inBack dips below 0 first");
        check (std::abs (ScriptRuntime::animationEase (0.3, "inOutCubic") - 0.13150465517007115) < 1e-9,
               "inOutCubic");
        // ce.math.curve's four are unchanged and deliberately NOT merged with the panel's: exp is
        // t^2, inQuad is a bezier that looks like t^2, and calling them one thing would be a claim
        // about the numbers that is not true.
        check (std::abs (ScriptRuntime::animationEase (0.5, "exp") - 0.25) < 1e-12, "exp is still t^2");
        check (std::abs (ScriptRuntime::animationEase (0.25, "log") - 0.5) < 1e-12, "log is still sqrt");
        check (std::abs (ScriptRuntime::animationEase (0.5, "s") - 0.5) < 1e-12, "s is still smoothstep");
        // An unknown curve is REPORTED, not silently linear. "outCubic" used to land here.
        bool known = true;
        ScriptRuntime::animationEase (0.5, "easeInOutBack", &known);
        check (! known, "an unknown curve says so rather than animating linear in silence");
        ScriptRuntime::animationEase (0.5, "outCubic", &known);
        check (known, "…and the panel's own names are known");

        check (std::abs (ScriptRuntime::cubicBezierEase (0.5, 0.0, 0.0, 1.0, 1.0) - 0.5) < 1e-12,
               "the identity bezier is a straight line");
        check (ScriptRuntime::cubicBezierEase (0.0, 0.25, 0.46, 0.45, 0.94) == 0.0
                && ScriptRuntime::cubicBezierEase (1.0, 0.25, 0.46, 0.45, 0.94) == 1.0,
               "and every curve is exact at both ends");
    }

    {
        // The Animation tab's other two easings. "spring" is ce.anim.spring's formula at its
        // default feel; a drawn curve is the tab's four bezier numbers. Same fixtures as the
        // "Animation tab's other two curves" tests in scriptAnim.test.js.
        check (std::abs (ScriptRuntime::animationEase (0.5, "spring") - 0.9521959362937467) < 1e-9,
               "curve = \"spring\" is ce.anim.spring at damping 6, frequency 12");
        check (ScriptRuntime::animationEase (1.0, "spring") == 1.0, "…and it lands exactly");
        bool known = false;
        ScriptRuntime::animationEase (0.5, "custom", &known);
        check (! known, "\"custom\" is not a name: a drawn curve is passed as its numbers");

        std::array<double, 4> points {};
        juce::Array<juce::var> list { 0.3, -0.5, 0.7, 1.6 };
        check (ScriptRuntime::drawnCurve (juce::var (list), points)
                && points == std::array<double, 4> { 0.3, -0.5, 0.7, 1.6 },
               "a drawn curve is four numbers, and y may overshoot");
        auto* named = new juce::DynamicObject();
        named->setProperty ("y2", 1.6); named->setProperty ("x1", 0.3);
        named->setProperty ("x2", 0.7); named->setProperty ("y1", -0.5);
        check (ScriptRuntime::drawnCurve (juce::var (named), points)
                && points == std::array<double, 4> { 0.3, -0.5, 0.7, 1.6 },
               "…or named, read by name and not by order");
        const auto refused = [&points] (juce::Array<juce::var> values)
        {
            return ! ScriptRuntime::drawnCurve (juce::var (values), points);
        };
        check (refused ({ 0.2, 0.0, 0.0 }), "three numbers are not a curve");
        check (refused ({ 1.2, 0.0, 0.0, 1.0 }) && refused ({ 0.2, 0.0, -0.1, 1.0 }),
               "time cannot run backwards: x stays within 0..1");
        check (refused ({ 0.2, 4.0, 0.0, 1.0 }), "y is held to -2..3");
        check (refused ({ 0.2, "0", 0.0, 1.0 }), "a number written as text is refused, not read");
        check (! ScriptRuntime::drawnCurve (juce::var ("outBack"), points), "and a name is not a drawing");

        TestHost curveHost;
        ScriptRuntime curves (curveHost);
        curves.tickAnimations (0.0);
        auto opts = [] (std::initializer_list<std::pair<const char*, juce::var>> pairs)
        {
            auto* o = new juce::DynamicObject();
            for (const auto& p : pairs) o->setProperty (p.first, p.second);
            return juce::var (o);
        };
        curves.startAnimation ("to", juce::var ("s"), 100.0,
                               opts ({ { "duration", 1000.0 }, { "from", 0.0 }, { "curve", "spring" } }));
        curves.startAnimation ("spring", juce::var ("t"), 100.0, opts ({ { "duration", 1000.0 }, { "from", 0.0 } }));
        curves.startAnimation ("to", juce::var ("u"), 100.0,
                               opts ({ { "duration", 1000.0 }, { "from", 0.0 }, { "curve", "spring" },
                                       { "damping", 3.0 }, { "frequency", 20.0 } }));
        curves.startAnimation ("to", juce::var ("d"), 100.0,
                               opts ({ { "duration", 1000.0 }, { "from", 0.0 }, { "curve", juce::var (list) } }));
        curves.startAnimation ("to", juce::var ("bad"), 100.0,
                               opts ({ { "duration", 1000.0 }, { "from", 0.0 },
                                       { "curve", juce::var (juce::Array<juce::var> { 1.5, 0.0, 0.0, 1.0 }) } }));
        curves.tickAnimations (300.0);
        check (std::abs ((double) curveHost.values["s"] - 114.82331692233851) < 1e-9,
               "ce.anim.to with curve = \"spring\" overshoots as the WebView's does");
        check ((double) curveHost.values["s"] == (double) curveHost.values["t"],
               "…and is the same motion as ce.anim.spring");
        check (std::abs ((double) curveHost.values["u"] - 60.96238932635272) < 1e-9,
               "its feel comes from the same damping and frequency");
        check (std::abs ((double) curveHost.values["d"] - 12.340561441188532) < 1e-9,
               "a drawn curve traces that bezier, to the WebView's number");
        check (std::abs ((double) curveHost.values["bad"] - 30.0) < 1e-9,
               "a drawing that is not a curve animates linear…");
        check (curveHost.logs.joinIntoString ("\n").contains ("a drawn curve is four numbers"), "…and says so");
    }

    {
        // A move's timing is read as the WebView's animTiming and animBeats read it: a number, or
        // text that is one. What cannot be read is said once per command, in the WebView's words
        // (scriptValues.test.js holds the editor's), and the move goes ahead as it always did.
        // A duration of "1/4" was read here by String::getDoubleValue as 1, a 1 ms jump, where the
        // WebView moved it in its default 300.
        TestHost timingHost;
        ScriptRuntime timing (timingHost);
        timing.tickAnimations (0.0);
        auto opts = [] (std::initializer_list<std::pair<const char*, juce::var>> pairs)
        {
            auto* o = new juce::DynamicObject();
            for (const auto& p : pairs) o->setProperty (p.first, p.second);
            return juce::var (o);
        };
        auto said = [&timingHost]
        {
            const auto out = timingHost.levelled.joinIntoString ("\n");
            timingHost.levelled.clear();
            return out;
        };
        const juce::String once = " This is said only the first time.";

        timing.startAnimation ("to", juce::var ("a"), 100.0, opts ({ { "duration", "1/4" }, { "from", 0.0 } }));
        check (said() == "warn:ce.anim.to: \"1/4\" is not a number of milliseconds, so the move takes 300 ms, as it does "
                         "when no duration is given. For a length in beats, give beats, a number." + once,
               "a duration that is not a number is said, with the beats it may have meant");
        timing.tickAnimations (150.0);
        const double halfway = (double) timingHost.values["a"];
        check (halfway > 0.0 && halfway < 100.0, "…and the move takes its default 300 ms, not the 1 ms \"1/4\" read as");
        timing.startAnimation ("to", juce::var ("b"), 100.0, opts ({ { "duration", -5.0 } }));
        check (said().isEmpty(), "a second duration that cannot be used is not said again by the same command");
        timing.startAnimation ("spring", juce::var ("c"), 100.0, opts ({ { "duration", -5.0 } }));
        check (said() == "warn:ce.anim.spring: a duration of -5 is less than 0, so the move takes 1 ms: it jumps." + once,
               "a duration below 0 is a jump, and said by spring for itself");
        timing.startAnimation ("to", juce::var ("d"), 100.0, opts ({ { "delay", "soon" } }));
        check (said() == "warn:ce.anim.to: \"soon\" is not a number of milliseconds, so the move starts at once, as it does "
                         "when no delay is given." + once, "a delay that is not a number starts at once, and says so");
        timing.startAnimation ("spring", juce::var ("e"), 100.0, opts ({ { "delay", -100.0 } }));
        check (said() == "warn:ce.anim.spring: a delay of -100 is less than 0, so the move starts at once." + once,
               "a delay below 0 starts at once, and says so");
        timing.startAnimation ("to", juce::var ("f"), 100.0, opts ({ { "beats", "1/4" } }));
        check (said() == "warn:ce.anim.to: \"1/4\" is not a number of beats, so the move's length is its duration." + once,
               "beats that are not a number leave the length to the duration, and say so");
        timing.startAnimation ("spring", juce::var ("g"), 100.0, opts ({ { "beats", 0.0 } }));
        check (said() == "warn:ce.anim.spring: 0 beats is not more than 0, so the move's length is its duration." + once,
               "beats of 0 or less do too");
        timing.startAnimation ("to", juce::var ("h"), 100.0, opts ({ { "duration", "250" }, { "delay", "0" }, { "beats", "0.5" } }));
        check (said().isEmpty(), "text that is a number is read as one, and nothing is said");
        timing.startAnimation ("to", juce::var (juce::Array<juce::var> { "i", "j" }), 100.0, opts ({ { "delay", true } }));
        check (said().isEmpty(), "a list's delay is the same option: said already by this command, so quiet");
        timing.startAnimation ("to", juce::var (juce::Array<juce::var> { "l", "m" }), 100.0, opts ({ { "stagger", "lots" } }));
        check (said() == "warn:ce.anim.to: \"lots\" is not a number of milliseconds, so the moves start together, as they do "
                         "when no stagger is given." + once, "a list's stagger that is not a number starts them together, and says so");
        timing.startAnimation ("spring", juce::var ("n"), 100.0, opts ({ { "damping", "soft" }, { "frequency", true } }));
        check (said() == "warn:ce.anim.spring: \"soft\" is not a number, so the spring's damping is 6, as it is when none is given." + once
                       + "\nwarn:ce.anim.spring: true is not a number, so the spring's frequency is 12, as it is when none is given." + once,
               "a spring's damping and frequency that are not numbers are their defaults, and say so");
        // "to", because spring's damping was said already, by "n" above.
        timing.startAnimation ("to", juce::var ("o"), 100.0, opts ({ { "curve", "spring" }, { "damping", -2.0 }, { "frequency", "8" } }));
        {
            const auto got = said();
            check (got == "warn:ce.anim.to: a damping of -2 is less than 0, so the spring would grow instead of settling: "
                          "its damping is 6, as it is when none is given." + once,
                   "a damping below 0 would grow instead of settling, so it is the default, and said; text that is a number is used (got " + got + ")");
        }
        timing.loadScripts (juce::var (juce::Array<juce::var>()));
        said();
        timing.startAnimation ("to", juce::var ("k"), 100.0, opts ({ { "duration", -1.0 } }));
        check (said() == "warn:ce.anim.to: a duration of -1 is less than 0, so the move takes 1 ms: it jumps." + once,
               "a script set loaded afresh is told again");
        // A curve's name is read in any case, as every word from a list is: "OutCubic" and "EXP"
        // were not curves this build knew, and the move was linear.
        timing.startAnimation ("to", juce::var ("p1"), 100.0, opts ({ { "curve", " OutCubic " } }));
        timing.startAnimation ("to", juce::var ("p2"), 100.0, opts ({ { "curve", "EXP" } }));
        check (said().isEmpty(), "a curve's name in any case is the curve, and nothing is said");
        // A curve that cannot be used is said once per command too. It was a line on every call,
        // and a curve that was neither a name nor numbers was linear without a word.
        timing.startAnimation ("to", juce::var ("p"), 100.0, opts ({ { "curve", "outBak" } }));
        {
            const auto got = said();
            // CharPointer_UTF8: a plain literal is read as ASCII, and the dash is not.
            check (got == juce::String (juce::CharPointer_UTF8 ("warn:ce.anim.to: \"outBak\" is not a curve this build knows — animating linear.")) + once,
                   "an unknown curve is said once, as every other option is (got " + got + ")");
        }
        timing.startAnimation ("to", juce::var ("q"), 100.0,
                               opts ({ { "curve", juce::var (juce::Array<juce::var> { 1.5, 0.0, 0.0, 1.0 }) } }));
        timing.startAnimation ("to", juce::var ("r"), 100.0, opts ({ { "curve", 5.0 } }));
        check (said().isEmpty(), "…and not again by the same command, whatever the curve was");
        timing.loadScripts (juce::var (juce::Array<juce::var>()));
        said();
        timing.startAnimation ("to", juce::var ("s"), 100.0, opts ({ { "curve", true } }));
        {
            const auto got = said();
            check (got == juce::String (juce::CharPointer_UTF8 ("warn:ce.anim.to: true is not a curve: a name, or four numbers, x1, y1, x2, y2 — animating linear.")) + once,
                   "a curve that is neither a name nor numbers is said, where it was linear in silence (got " + got + ")");
        }
        // from, stagger, repeat and a done that is not a function (passed on by a prelude as
        // __badDone): each was silent, and each is said once, as the WebView says it.
        timing.loadScripts (juce::var (juce::Array<juce::var>()));
        said();
        timing.startAnimation ("to", juce::var ("t"), 100.0, opts ({ { "from", "abc" } }));
        check (said() == "warn:ce.anim.to: \"abc\" is not a number, so the move starts from the value as it is now, as it does when no from is given." + once,
               "a from that is not a number is where the value is now, and said");
        timing.startAnimation ("to", juce::var (juce::Array<juce::var> { "u", "v" }), 100.0, opts ({ { "from", 0.0 }, { "stagger", -100.0 } }));
        check (said() == "warn:ce.anim.to: a stagger of -100 is less than 0, so the moves start together, as they do when no stagger is given." + once,
               "a stagger below 0 starts the moves together, and is said as a stagger, not as the delay each path got");
        timing.startAnimation ("to", juce::var ("w"), 100.0, opts ({ { "repeat", "x" } }));
        check (said() == "warn:ce.anim.to: \"x\" is not a number of runs, so the move runs once, as it does when no repeat is given." + once,
               "a repeat that is not a number runs once, and is said");
        timing.startAnimation ("to", juce::var ("x"), 100.0, opts ({ { "__badDone", "x" } }));
        check (said() == "warn:ce.anim.to: \"x\" is not a function, so nothing is called when the move ends." + once,
               "a done that is not a function is said, and the move goes ahead");
    }

    {
        TestHost animHost;
        ScriptRuntime anim (animHost);
        anim.tickAnimations (0.0);

        auto opts = [] (std::initializer_list<std::pair<const char*, juce::var>> pairs)
        {
            auto* o = new juce::DynamicObject();
            for (const auto& p : pairs) o->setProperty (p.first, p.second);
            return juce::var (o);
        };

        // A plain move, eased by the panel's own curve.
        anim.startAnimation ("to", juce::var ("a"), 100.0,
                             opts ({ { "duration", 1000.0 }, { "from", 0.0 }, { "curve", "outCubic" } }));
        anim.tickAnimations (250.0);
        check (std::abs ((double) animHost.values["a"] - 60.03000532022035) < 1e-9,
               "the host engine animates along the same bezier the WebView does");

        // value(): running() answers whether, this answers how far.
        const auto v = anim.animationValue ("a");
        check (v.getDynamicObject() != nullptr, "animationValue describes a running animation");
        check (std::abs ((double) v.getProperty ("progress", {}) - 0.25) < 1e-9, "…including its progress");
        check (std::abs ((double) v.getProperty ("remaining", {}) - 750.0) < 1e-9, "…and what is left");
        check (! anim.animationValue ("nothing").getDynamicObject(),
               "and nothing at all for a path that is not animating");

        // pause holds; resume carries on rather than restarting.
        check (anim.animationPause ("a"), "pause holds a running animation");
        anim.tickAnimations (900.0);
        check (std::abs ((double) animHost.values["a"] - 60.03000532022035) < 1e-9,
               "time passing does not move a paused animation");
        check (! anim.animationPause ("a"), "…and a paused one is not paused twice");
        check (anim.animationResume ("a"), "resume picks it up");
        anim.tickAnimations (1150.0);
        check (std::abs ((double) animHost.values["a"] - 60.03000532022035) > 1e-9,
               "…and it carries on from where it was rather than restarting");

        // finish lands exactly and completes; stop leaves the value where it got to.
        check (anim.animationFinish ("a"), "finish lands on the target");
        check (std::abs ((double) animHost.values["a"] - 100.0) < 1e-9, "…exactly on it");
        check (! anim.animationRunning ("a"), "…and the animation is over");
        check (! anim.animationFinish ("a"), "finishing nothing refuses honestly");

        // repeat + pingpong: the continuous modulator, without a second verb that means the same.
        anim.stopAnimation();
        anim.tickAnimations (0.0);
        anim.startAnimation ("to", juce::var ("r"), 10.0,
                             opts ({ { "duration", 100.0 }, { "from", 0.0 },
                                     { "repeat", 2.0 }, { "pingpong", true } }));
        anim.tickAnimations (100.0);
        check (std::abs ((double) animHost.values["r"] - 10.0) < 1e-9, "the first cycle arrives");
        anim.tickAnimations (200.0);
        check (std::abs ((double) animHost.values["r"] - 0.0) < 1e-9, "…and ping-pong brings it back");
        anim.tickAnimations (300.0);
        check (! anim.animationRunning ("r"), "three cycles in all: the first plus two repeats");

        // A list of paths is one call; stagger offsets each in turn.
        anim.stopAnimation();
        anim.tickAnimations (0.0);
        juce::Array<juce::var> paths { juce::var ("x"), juce::var ("y"), juce::var ("z") };
        anim.startAnimation ("to", juce::var (paths), 10.0,
                             opts ({ { "duration", 100.0 }, { "from", 0.0 }, { "stagger", 100.0 } }));
        check (anim.animationList().getArray() != nullptr
                && anim.animationList().getArray()->size() == 3, "one call, three animations");
        anim.tickAnimations (100.0);
        check (! anim.animationRunning ("x"), "the first has landed");
        check (anim.animationRunning ("z"), "…and the last has not begun");

        // An envelope goes UP before it comes down — the thing `to` cannot express at all. The
        // shape arrives pre-sampled, because mapCurve()'s per-point curves live in the preludes.
        anim.stopAnimation();
        anim.tickAnimations (0.0);
        juce::Array<juce::var> samples;
        for (int i = 0; i <= 1024; ++i)
        {
            const double t = (double) i / 1024.0;
            samples.add (t < 0.25 ? t / 0.25 : (1.0 - (t - 0.25) / 0.75));
        }
        anim.startAnimation ("envelope", juce::var ("e"), 100.0,
                             opts ({ { "duration", 1000.0 }, { "from", 0.0 },
                                     { "samples", juce::var (samples) } }));
        anim.tickAnimations (250.0);
        check (std::abs ((double) animHost.values["e"] - 100.0) < 0.2, "the peak is a quarter of the way in");
        anim.tickAnimations (625.0);
        check (std::abs ((double) animHost.values["e"] - 50.0) < 0.2, "…and it falls back through the middle");
        anim.stopAnimation();
    }

    // 39b) ce.anim's `repeat` is the runs in all, and done(completed) gets one boolean --------------
    // What the contract always said, and what no runtime did: repeat = 1 ran twice, repeat = 0 once,
    // and done was handed a table ({ path, completed } or { paths, completed }), which is always
    // true, so `if completed then` read a cancelled move as a finished one. The same fixtures as
    // CE/web/test/apiContractRuntimes.test.js.
    {
        // How many 100 ms runs a move makes before it ends; -1 when it is still going after 12.
        auto runsOf = [] (std::function<void (juce::DynamicObject&)> setRepeat)
        {
            TestHost countHost;
            ScriptRuntime count (countHost);
            count.tickAnimations (0.0);
            auto* o = new juce::DynamicObject();
            o->setProperty ("duration", 100.0);
            o->setProperty ("from", 0.0);
            setRepeat (*o);
            count.startAnimation ("to", juce::var ("count"), 100.0, juce::var (o));
            for (int i = 1; i <= 12; ++i)
            {
                count.tickAnimations (i * 100.0);
                if (! count.animationRunning ("count")) return i;
            }
            count.stopAnimation ("count");
            return count.animationRunning ("count") ? -2 : -1;   // until stopped, and stop() stops it
        };
        auto repeatOf = [] (juce::var v) { return [v] (juce::DynamicObject& o) { o.setProperty ("repeat", v); }; };

        check (runsOf ([] (juce::DynamicObject&) {}) == 1, "repeat left out: once");
        check (runsOf (repeatOf (1)) == 1, "repeat = 1: once, not twice");
        check (runsOf (repeatOf (3)) == 3, "repeat = 3: three times, not four");
        check (runsOf (repeatOf (0)) == -1, "repeat = 0: until stopped, not once");
        check (runsOf (repeatOf (-1)) == -1, "a negative number: until stopped");
        check (runsOf (repeatOf (2.6)) == 3 && runsOf (repeatOf (2.5)) == 3, "a fraction is rounded, a half up");
        check (runsOf (repeatOf (0.4)) == -1, "…so 0.4 is 0, which is until stopped");
        check (runsOf (repeatOf ("3")) == 3 && runsOf (repeatOf (" -1 ")) == -1, "text that is a number is read as one");
        check (runsOf (repeatOf ("three")) == 1 && runsOf (repeatOf ("")) == 1 && runsOf (repeatOf ("0x3")) == 1
                   && runsOf (repeatOf (juce::var())) == 1 && runsOf (repeatOf (false)) == 1
                   && runsOf (repeatOf (true)) == 1,
               "anything else runs once, as before: a plain cast would read most of it as 0, which is now until stopped");

        // pingpong under the same count: repeat = 2 is there and back, and no more.
        TestHost ppHost;
        ScriptRuntime pp (ppHost);
        pp.tickAnimations (0.0);
        pp.startAnimation ("to", juce::var ("pp"), 10.0,
                           juce::JSON::parse (R"JSON({"duration":100,"from":0,"repeat":2,"pingpong":true})JSON"));
        pp.tickAnimations (100.0);
        check (std::abs ((double) ppHost.values["pp"] - 10.0) < 1e-9, "pingpong, repeat = 2: the first run arrives…");
        pp.tickAnimations (150.0);
        check (std::abs ((double) ppHost.values["pp"] - 5.0) < 1e-9, "…the second comes back…");
        pp.tickAnimations (200.0);
        check (! pp.animationRunning ("pp") && std::abs ((double) ppHost.values["pp"]) < 1e-9, "…and that is all");

        // done, through the Lua and JavaScript preludes: one argument, exactly true or false, for a
        // single path and for a list, with stagger and repeat counted the same way. The same moves in
        // each language, each in a runtime of its own; what is logged at each step must be the same.
        auto doneSteps = [] (const char* language, const juce::String& source)
        {
            TestHost h;
            ScriptRuntime r (h);
            h.runtime = &r;
            juce::StringArray errors;
            r.setErrorLogger ([&errors] (const juce::String& line)
                { errors.add (line); std::cout << "  [error] " << line << "\n"; });
            juce::Array<juce::var> list;
            list.add (makeScript ("done", language, "panel", "onDone", "*", source));
            r.loadScripts (juce::var (list));
            juce::StringArray steps;
            auto step = [&] { steps.add (h.logs.joinIntoString (" | ")); h.logs.clear(); };
            r.tickAnimations (0.0);
            r.runAction ("onDone", juce::var());
            step();                                                      // 0: at the start
            r.tickAnimations (100.0); step();                            // 1
            r.tickAnimations (150.0); r.tickAnimations (200.0);
            steps.add (juce::String (r.animationRunning ("d") ? "d running" : "d over") + ", "
                       + (r.animationRunning ("e") ? "e running" : "e over") + ", "
                       + (r.animationRunning ("h") ? "h running" : "h over"));
            step();                                                      // 2, 3
            r.tickAnimations (250.0); r.tickAnimations (300.0); step();  // 4
            r.tickAnimations (1300.0);
            steps.add (r.animationRunning ("i") ? "i running" : "i over");
            r.stopAnimation(); step();                                   // 5, 6
            steps.add (errors.isEmpty() ? "no errors" : errors.joinIntoString (" / "));
            return steps;
        };
        const auto lua = doneSteps ("lua",
            "local function say(name) return function(...)\n"
            "  local c = ...\n"
            "  log(name .. ' ' .. select('#', ...) .. ' ' .. type(c) .. ' ' .. tostring(c))\n"
            "end end\n"
            "function onDone()\n"
            "  ce.anim.to('a', 1, { duration = 100, from = 0, done = say('a') })\n"
            "  ce.anim.to('b', 1, { duration = 100, from = 0, done = say('b') })\n"
            "  ce.anim.to('c', 1, { duration = 100, from = 0, done = say('c') })\n"
            "  ce.anim.to({ 'd', 'e' }, 1, { duration = 100, from = 0, stagger = 50, ['repeat'] = 2, done = say('d,e') })\n"
            "  ce.anim.to({ 'f', 'g' }, 1, { duration = 100, from = 0, done = say('f,g') })\n"
            "  ce.anim.to('h', 1, { duration = 100, from = 0, ['repeat'] = 3, done = say('h') })\n"
            "  ce.anim.to('i', 1, { duration = 100, from = 0, ['repeat'] = 0, done = say('i') })\n"
            "  ce.anim.to('j', 1, { duration = 100, from = 0, done = say('j') })\n"
            "  ce.anim.stop('b')\n"
            "  ce.anim.finish('c')\n"
            "  ce.anim.stop('f')\n"
            "  ce.anim.to('j', 5, { duration = 100 })\n"
            "end\n");
        const auto js = doneSteps ("javascript",
            "function say(name) { return function (c) {\n"
            "  log(name + ' ' + arguments.length + ' ' + typeof c + ' ' + c);\n"
            "}; }\n"
            "function onDone() {\n"
            "  ce.anim.to('a', 1, { duration: 100, from: 0, done: say('a') });\n"
            "  ce.anim.to('b', 1, { duration: 100, from: 0, done: say('b') });\n"
            "  ce.anim.to('c', 1, { duration: 100, from: 0, done: say('c') });\n"
            "  ce.anim.to(['d', 'e'], 1, { duration: 100, from: 0, stagger: 50, repeat: 2, done: say('d,e') });\n"
            "  ce.anim.to(['f', 'g'], 1, { duration: 100, from: 0, done: say('f,g') });\n"
            "  ce.anim.to('h', 1, { duration: 100, from: 0, repeat: 3, done: say('h') });\n"
            "  ce.anim.to('i', 1, { duration: 100, from: 0, repeat: 0, done: say('i') });\n"
            "  ce.anim.to('j', 1, { duration: 100, from: 0, done: say('j') });\n"
            "  ce.anim.stop('b');\n"
            "  ce.anim.finish('c');\n"
            "  ce.anim.stop('f');\n"
            "  ce.anim.to('j', 5, { duration: 100 });\n"
            "}\n");
        const juce::StringArray expected {
            "b 1 boolean false | c 1 boolean true | j 1 boolean false",   // stopped, finished, replaced
            "a 1 boolean true | f,g 1 boolean false",                      // arrived; a list with one stopped
            "d over, e running, h running",                                // at 200, d's two runs are over, e's
            "",                                                            // (staggered by 50) are not: no done yet
            "d,e 1 boolean true | h 1 boolean true",                       // the list, once at 250; repeat = 3 at 300
            "i running",                                                   // repeat = 0: until stopped
            "i 1 boolean false",
            "no errors",
        };
        for (const auto& [name, got] : { std::pair { "Lua", lua }, std::pair { "JavaScript", js } })
            for (int i = 0; i < expected.size(); ++i)
                check (i < got.size() && got[i] == expected[i],
                       juce::String (name) + " step " + juce::String (i) + ": done(completed) is one boolean, repeat the runs in all (want \""
                           + expected[i] + "\", got \"" + (i < got.size() ? got[i] : juce::String ("nothing")) + "\")");
    }

    // 39c) Each move's done reaches its own function, whoever started it -----------------------------
    // The preludes stored a done under its path, or for a list under a number they counted while
    // the host counted its own. So a path replaced by a move with a done of its own called the NEW
    // function for the old move, and the old one never ran; two scripts, or a Lua and a JavaScript
    // one, that each started a list got each other's done, or none; and a reload, which starts every
    // prelude counting again, left the host's numbers pointing at nothing. Each move with a done now
    // has a token of its own, and a move that outlives the set that started it calls nothing.
    {
        TestHost mixHost;
        ScriptRuntime mix (mixHost);
        mixHost.runtime = &mix;
        juce::StringArray mixErrors;
        mix.setErrorLogger ([&mixErrors] (const juce::String& line)
            { mixErrors.add (line); std::cout << "  [error] " << line << "\n"; });
        juce::Array<juce::var> set1;
        set1.add (makeScript ("mixLua", "lua", "panel", "onGo", "*",
            "function onGo()\n"
            "  ce.anim.to({ 'p', 'q' }, 1, { duration = 100, from = 0, done = function(c) log('lua list ' .. tostring(c)) end })\n"
            "  ce.anim.to('x', 1, { duration = 100, from = 0, done = function(c) log('lua x ' .. tostring(c)) end })\n"
            "  ce.anim.to('z', 1, { duration = 1000, from = 0, done = function(c) log('lua z ' .. tostring(c)) end })\n"
            "end\n"));
        set1.add (makeScript ("mixJsA", "javascript", "panel", "onGo", "*",
            "function onGo() {\n"
            "  ce.anim.to(['r', 's'], 1, { duration: 100, from: 0, done: function (c) { log('jsA list ' + c); } });\n"
            "  ce.anim.to('x', 2, { duration: 100, from: 0, done: function (c) { log('jsA x ' + c); } });\n"
            "}\n"));
        set1.add (makeScript ("mixJsB", "javascript", "panel", "onGo", "*",
            "function onGo() {\n"
            "  ce.anim.to(['t', 'u'], 1, { duration: 200, from: 0, done: function (c) { log('jsB list ' + c); } });\n"
            "  ce.anim.to('y', 1, { duration: 100, from: 0, done: function (c) { log('jsB y1 ' + c); } });\n"
            "  ce.anim.to('y', 2, { duration: 100, from: 0, done: function (c) { log('jsB y2 ' + c); } });\n"
            "}\n"));
        mix.loadScripts (juce::var (set1));
        mix.tickAnimations (0.0);
        mix.dispatchEvent ("onGo", "panel", juce::var());
        const auto mixed = [&mixHost] { const auto line = mixHost.logs.joinIntoString (" | "); mixHost.logs.clear(); return line; };
        const auto atStart = mixed();
        check (atStart == "lua x false | jsB y1 false",
               "a replaced move's own done gets false, from another script or the same one (got " + atStart + ")");
        mix.tickAnimations (100.0);
        const auto at100 = mixed();
        check (at100 == "lua list true | jsA list true | jsA x true | jsB y2 true",
               "each list's done, and each replacing move's, is its own (got " + at100 + ")");
        mix.tickAnimations (200.0);
        const auto at200 = mixed();
        check (at200 == "jsB list true", "…and a second script's list is not ended by the first's (got " + at200 + ")");

        // Reload while 'z' is still going. The new set's prelude counts from 1 again, so its third
        // token, 'w''s, is the one 'z' carries; and the host's list count does not start again.
        juce::Array<juce::var> set2;
        set2.add (makeScript ("mixLua2", "lua", "panel", "onGo", "*",
            "function onGo()\n"
            "  ce.anim.to('a', 1, { duration = 100, from = 0, done = function(c) log('new a ' .. tostring(c)) end })\n"
            "  ce.anim.to('b', 1, { duration = 100, from = 0, done = function(c) log('new b ' .. tostring(c)) end })\n"
            "  ce.anim.to('w', 1, { duration = 2000, from = 0, done = function(c) log('new w ' .. tostring(c)) end })\n"
            "  ce.anim.to({ 'c', 'd' }, 1, { duration = 100, from = 0, done = function(c) log('new list ' .. tostring(c)) end })\n"
            "end\n"));
        mix.loadScripts (juce::var (set2));
        mix.dispatchEvent ("onGo", "panel", juce::var());
        mix.tickAnimations (300.0);
        mix.tickAnimations (1000.0);
        const auto afterReload = mixed();
        check (afterReload == "new a true | new b true | new list true",
               "a move that outlives its script set calls nothing in the next one (got " + afterReload + ")");
        check (! mix.animationRunning ("z") && mix.animationRunning ("w"), "…though it still ran to its end");
        mix.tickAnimations (2200.0);
        const auto atEnd = mixed();
        check (atEnd == "new w true", "…and the new set's move gets its own done when it ends (got " + atEnd + ")");
        check (mixErrors.isEmpty(), "and no script raised doing any of it");
    }

    // extensionsFromPanel: the panel document is where the copies come from.
    {
        auto panel = juce::JSON::parse (R"JSON({ "scripting": { "extensions": [ { "id": "ce.ext.x" } ] } })JSON");
        check (ScriptRuntime::extensionsFromPanel (panel).size() == 1,
               "extensionsFromPanel reads scripting.extensions");
        check (! ScriptRuntime::extensionsFromPanel (juce::JSON::parse (R"({ "scripting": {} })")).isArray(),
               "a panel carrying no modules reads as none");
    }

    // 40) One JavaScript engine for the whole panel --------------------------------------------------
    // Every JavaScript script used to get an engine of its own, and that was what kept their handlers,
    // globals, `state` and `self` apart. It also cost 650 KB a script. The engine is shared now
    // (JsScriptEngine.cpp, the top of the prelude), so each check here is something the separate
    // engines guaranteed, asked of the shared one.
    {
        TestHost shareHost;
        ScriptRuntime share (shareHost);
        shareHost.runtime = &share;
        juce::StringArray shareErrors;
        share.setErrorLogger ([&shareErrors] (const juce::String& line)
            { shareErrors.add (line); std::cout << "  [error] " << line << "\n"; });

        juce::Array<juce::var> iso;
        iso.add (makeScript ("isoA", "javascript", "panel", "onPing", "*",
            "var count = 0;\n"
            "self.tag = 'A';\n"
            "function onPing() { count++; state.mine = 'A'; log('A ' + count + ' ' + state.mine); }\n"
            "function onSeeA() { log('A sees ' + state.mine + ' ' + (ce.storage.state === state)); }\n"
            "on('*', 'onShout', function () { log('A heard'); });\n"
            "defineAction('fromA', function (n) { count += 10; return 'A' + count + ':' + state.mine; });"));
        iso.add (makeScript ("isoB", "javascript", "panel", "onPing", "*",
            "var count = 100;\n"
            "function onPing() { count++; log('B ' + count + ' ' + state.mine); }\n"
            "function onCallA() { log('B got ' + run('fromA', 1) + ' then ' + count + ' ' + state.mine); }\n"
            "function onProbe() { log('B sees ' + typeof onSeeA + ' ' + self.tag); }\n"
            "const onConst = function () { log('B const'); };\n"
            "off('*', 'onShout');"));
        // A component script: its `self` is its own control, not the panel the others are on.
        iso.add (makeScript ("isoC", "javascript", "component", "onSelfJs", "knob",
            "function onSelfJs() { self.set('value', 7); }"));
        iso.add (makeScript ("isoBad", "javascript", "panel", "onPing", "*",
            "function onPing() { log('BAD ran'); }\nthrow new Error('top level fails');"));
        // after() in two scripts: each needs its own copy of the listener the prelude registers.
        iso.add (makeScript ("isoT1", "javascript", "panel", "onArmT", "*",
            "function onArmT() { after(10, function () { log('T1 fired'); }); }"));
        iso.add (makeScript ("isoT2", "javascript", "panel", "onArmT", "*",
            "function onArmT() { after(10, function () { log('T2 fired'); }); }"));
        share.loadScripts (juce::var (iso));

        share.dispatchEvent ("onPing", "panel", juce::var());
        share.dispatchEvent ("onPing", "panel", juce::var());
        check (shareHost.logs.contains ("A 2 A"), "two scripts both define onPing, and each runs its own");
        check (shareHost.logs.contains ("B 102 undefined"),
               "…with its own top-level `count`, and a `state` the other script's writes do not reach");
        check (! shareHost.logs.contains ("BAD ran"), "a script whose top level throws is not loaded");
        check (shareErrors.joinIntoString ("\n").contains ("isoBad")
                   && shareErrors.joinIntoString ("\n").contains ("load error"),
               "…and says so, under its own id");

        shareHost.logs.clear();
        share.runAction ("onSeeA", juce::var());
        check (shareHost.logs.contains ("A sees A true"), "ce.storage.state is the running script's `state`");
        share.runAction ("onProbe", juce::var());
        check (shareHost.logs.contains ("B sees undefined undefined"),
               "one script cannot see another's functions, nor what it put on its `self`");
        share.runAction ("onConst", juce::var());
        check (shareHost.logs.contains ("B const"), "a handler held in a top-level const is found by name");

        // run() from one script into another re-enters the shared engine. The action has to run as
        // the script that defined it, and the caller has to be itself again afterwards.
        share.runAction ("onCallA", juce::var());
        check (shareHost.logs.contains ("B got A12:A then 102 undefined"),
               "run() across scripts runs the action in its own script, and hands the caller back intact");

        shareHost.logs.clear();
        share.dispatchEvent ("onShout", "panel", juce::var());
        check (shareHost.logs.size() == 1 && shareHost.logs[0] == "A heard",
               "off() in one script leaves another script's listener alone");

        share.runAction ("onSelfJs", juce::var());
        check (shareHost.values.count ("knob.value") == 1 && (int) shareHost.values["knob.value"] == 7,
               "a component script's `self` is its own control");

        shareHost.logs.clear(); shareHost.timerStarts.clear();
        share.dispatchEvent ("onArmT", "panel", juce::var());
        check (shareHost.timerStarts.size() == 2, "after() in two scripts arms two timers");
        juce::StringArray ids (shareHost.timerStarts);
        ids.removeDuplicates (false);
        for (const auto& id : ids)
        {
            auto* info = new juce::DynamicObject();
            info->setProperty ("id", id);
            share.dispatchEvent ("onTimer", "", juce::var (info));
        }
        check (shareHost.logs.contains ("T1 fired") && shareHost.logs.contains ("T2 fired"),
               "…and both fire: each script starts with its own copy of the prelude's listeners");
    }

    // 40b) A name a script assigns without declaring it is the script's own --------------------------
    // In an engine of its own it became a global only that script could see, and in the WebView,
    // where each script has a context of its own, it still does. In the shared engine it used to land
    // on the one global every script sees. The prelude now keeps it in the script's context.
    {
        TestHost impHost;
        ScriptRuntime imp (impHost);
        impHost.runtime = &imp;
        juce::StringArray impErrors;
        imp.setErrorLogger ([&impErrors] (const juce::String& line)
            { impErrors.add (line); std::cout << "  [error] " << line << "\n"; });

        juce::Array<juce::var> scripts;
        scripts.add (makeScript ("impA", "javascript", "panel", "onImp", "*",
            "tally = 5;\n"
            "function onImp() { tally++; log('A tally ' + tally); }\n"
            "function onArmLater() { after(10, function () { tally += 100; log('A later ' + tally); }); }"));
        scripts.add (makeScript ("impB", "javascript", "panel", "onImp", "*",
            "function onImp() { log('B sees ' + typeof tally); }\n"
            "function onReadTally() { log('B read ' + tally); }\n"
            "function onTakeOwn() { tally = 1; log('B own ' + tally); }"));
        // A new name put on the global object by name is the script's own as well: in the WebView each
        // script's global is its own, so a write there was never one another script could read.
        scripts.add (makeScript ("impD", "javascript", "panel", "onImp", "*",
            "globalThis.viaGlobal = 'D1'; this.viaThis = 'D2';\n"
            "function onImp() { log('D has ' + viaGlobal + ' ' + globalThis.viaThis); }\n"
            "function onProbeGlobal() { log('D sees ' + typeof viaGlobal); }"));
        scripts.add (makeScript ("impE", "javascript", "panel", "onImp", "*",
            "function onImp() { log('E sees ' + typeof viaGlobal + ' ' + typeof viaThis + ' ' + typeof globalThis.viaGlobal); }"));
        // The way such names are usually used: made the first time through, by asking typeof.
        scripts.add (makeScript ("impC", "javascript", "panel", "onImp", "*",
            "if (typeof seen === 'undefined') seen = 0;\n"
            "function onImp() { seen++; log('C seen ' + seen); }"));
        imp.loadScripts (juce::var (scripts));

        imp.dispatchEvent ("onImp", "panel", juce::var());
        check (impHost.logs.contains ("A tally 6"), "a script's undeclared name works for that script");
        check (impHost.logs.contains ("B sees undefined"), "…and another script's typeof says it is not there");
        check (impHost.logs.contains ("D has D1 D2"), "a script reads back what it put on globalThis or this");
        check (impHost.logs.contains ("E sees undefined undefined undefined"),
               "…and another script finds neither, as in the WebView where each global is a script's own");

        impHost.logs.clear(); impErrors.clear();
        imp.runAction ("onReadTally", juce::var());
        check (! impHost.logs.contains ("B read 6") && impErrors.joinIntoString ("\n").contains ("tally"),
               "reading another script's undeclared name fails as a name that is not defined, not with its value");

        impHost.logs.clear();
        imp.runAction ("onTakeOwn", juce::var());
        imp.dispatchEvent ("onImp", "panel", juce::var());
        check (impHost.logs.contains ("B own 1") && impHost.logs.contains ("A tally 7")
                   && impHost.logs.contains ("B sees number"),
               "two scripts assigning the same undeclared name each keep their own");
        check (impHost.logs.contains ("C seen 2"), "typeof on a name not yet made says 'undefined', so it can be made once");

        // A callback runs later, from a timer, and has to find its own script's name then too.
        impHost.logs.clear(); impHost.timerStarts.clear();
        imp.runAction ("onArmLater", juce::var());
        for (const auto& id : impHost.timerStarts)
        {
            auto* info = new juce::DynamicObject();
            info->setProperty ("id", id);
            imp.dispatchEvent ("onTimer", "", juce::var (info));
        }
        check (impHost.logs.contains ("A later 107"), "…including in a callback that runs later, from a timer");
    }

    // ---- Intervals and storage option keys a script got wrong, in the real engines --------------
    // startTimer(id, "fast"), startTimer(id) and startTimer(id, -100) reached the host as 0 ms (its
    // 5 ms floor, a flood), after("1s", fn) ran at once, and saveSetting(k, v, { scop = "script" })
    // saved into the shared panel store. Each is refused now, in the words the WebView runtime and
    // the three preludes share (scriptPreludeAgreement.test.js), and nothing reaches the host. What
    // is right still does: a 250 ms timer, after(0, fn), and a division as a sync timer's length.
    for (const char* lang : { "lua", "javascript" })
    {
        TestHost host;
        ScriptRuntime runtime (host);
        host.runtime = &runtime;
        const bool isLua = juce::String (lang) == "lua";
        juce::Array<juce::var> scripts;
        scripts.add (makeScript ("bad", lang, "panel", "onBad", "*", isLua
            ? "function onBad()\n"
              "  startTimer(\"t\", \"fast\")\n  startTimer(\"u\", -100)\n  startTimer(\"v\")\n"
              "  after(\"1s\", function() end)\n  syncTimer(\"s\", 0)\n"
              "  saveSetting(\"k\", 1, { scop = \"script\" })\n"
              "  startTimer(\"ok\", 250)\n  after(0, function() end)\n"
              "end\n"
            : "function onBad() {\n"
              "  startTimer(\"t\", \"fast\"); startTimer(\"u\", -100); startTimer(\"v\");\n"
              "  after(\"1s\", function () {}); syncTimer(\"s\", 0);\n"
              "  saveSetting(\"k\", 1, { scop: \"script\" });\n"
              "  startTimer(\"ok\", 250); after(0, function () {});\n"
              "}\n"));
        runtime.loadScripts (juce::var (scripts));
        host.timerOps.clear();
        host.timerStarts.clear();
        host.levelled.clear();
        runtime.runAction ("onBad", juce::var());
        const juce::String tag (lang);
        check (host.timerStarts.size() == 2 && host.timerStarts[0] == "ok" && host.timerStarts[1].startsWith ("__after:"),
               tag + ": only the 250 ms timer and the after(0) reach the host (got " + host.timerOps.joinIntoString (", ") + ")");
        check (host.settings.empty(), tag + ": a misspelled scope key saves nothing, in no store");
        for (const char* line : {
                 "error:ce.time.startTimer(\"t\"): \"fast\" is not a number of milliseconds, so no timer was started.",
                 "error:ce.time.startTimer(\"u\"): -100 is not more than 0 milliseconds, so no timer was started.",
                 "error:ce.time.startTimer(\"v\"): no interval was given, so no timer was started.",
                 "error:ce.time.after: \"1s\" is not a number of milliseconds, so nothing was scheduled.",
                 "error:ce.time.syncTimer(\"s\"): 0 is not more than 0 beats, so no timer was started.",
                 "error:ce.storage.saveSetting: \"scop\" is not one of its options, so nothing was done. Its only option is scope." })
            check (host.levelled.contains (line), tag + ": " + juce::String (line).fromFirstOccurrenceOf (":", false, false));
    }

    // ---- An option key a call does not take refuses it, in the real engines ----------------------
    // ce.anim.to("K.value", 100, { easing = "outBack" }) moved in a straight line, a parameter
    // declared with a misspelled key was defined without it, and set() with a key it does not take
    // wrote anyway. Each is refused now, before the host or the runtime sees it, by the check
    // gen-script-modules.mjs writes into each prelude from panelApi.js, in the WebView runtime's
    // words (scriptPreludeAgreement.test.js): nothing is done, and the call answers what the member
    // answers for any other refusal. The runtime's own animation and definition code is never
    // reached, which is what this pins; the same calls with the keys spelled right still work.
    for (const char* lang : { "lua", "javascript" })
    {
        TestHost host;
        ScriptRuntime runtime (host);
        host.runtime = &runtime;
        const bool isLua = juce::String (lang) == "lua";
        juce::Array<juce::var> scripts;
        scripts.add (makeScript ("opts", lang, "panel", "onOpts", "*", isLua
            ? "function onOpts()\n"
              "  log(\"to \" .. tostring(animateTo(\"K.value\", 100, { easing = \"outBack\" })))\n"
              "  log(\"spring \" .. tostring(ce.anim.spring(\"K.value\", 100, { curve = \"outBack\" })))\n"
              "  log(\"running \" .. tostring(animateRunning(\"K.value\")))\n"
              "  log(\"define \" .. tostring(ce.device.defineParameter(\"cut\", { cc = 74, nmae = \"Cutoff\", nrpn = { mbs = 1 } })))\n"
              "  log(\"dump \" .. tostring(ce.device.defineDump(\"patch\", { header = \"F0\", match = { prefix = \"F0 7D\" }, fields = {} })))\n"
              "  set(\"K.refused\", 5, { transmit = false, quiet = true })\n"
              "  log(\"recall \" .. tostring(recallPreset(0, { rol = \"mainSynth\" }).ok))\n"
              "  log(\"params \" .. #ce.device.parameters({ grp = \"Filter\" }))\n"
              "  syncTimer(\"s\", 1, { folow = false })\n"
              "  log(\"read \" .. tostring(ce.midi.read({ 1, 2 }, 0, 2, { ordr = \"lsb\" })))\n"
              "  set(\"K.good\", 7, { transmit = false })\n"
              "  log(\"good \" .. tostring(ce.device.defineParameter(\"res\", { cc = 71, name = \"Resonance\", nrpn = nil })))\n"
              "  log(\"goodRead \" .. tostring(ce.midi.read({ 1, 2 }, 0, 2, { order = \"lsb\" })))\n"
              "  log(\"write \" .. tostring(ce.midi.write({ 1, 2 }, 0, 2, 300, { bit = 8 })))\n"
              "  log(\"goodWrite \" .. table.concat(ce.midi.write({ 0, 0 }, 0, 2, 300, { bits = 8 }), \" \"))\n"
              "  animateTo(\"K.value\", 50, { duration = 500 })\n"
              "end\n"
            : "function onOpts() {\n"
              "  log(\"to \" + animateTo(\"K.value\", 100, { easing: \"outBack\" }));\n"
              "  log(\"spring \" + ce.anim.spring(\"K.value\", 100, { curve: \"outBack\" }));\n"
              "  log(\"running \" + animateRunning(\"K.value\"));\n"
              "  log(\"define \" + ce.device.defineParameter(\"cut\", { cc: 74, nmae: \"Cutoff\", nrpn: { mbs: 1 } }));\n"
              "  log(\"dump \" + ce.device.defineDump(\"patch\", { header: \"F0\", match: { prefix: \"F0 7D\" }, fields: [] }));\n"
              "  set(\"K.refused\", 5, { transmit: false, quiet: true });\n"
              "  log(\"recall \" + recallPreset(0, { rol: \"mainSynth\" }).ok);\n"
              "  log(\"params \" + ce.device.parameters({ grp: \"Filter\" }).length);\n"
              "  syncTimer(\"s\", 1, { folow: false });\n"
              "  log(\"read \" + (ce.midi.read([1, 2], 0, 2, { ordr: \"lsb\" }) === undefined ? \"nil\" : \"a number\"));\n"
              "  set(\"K.good\", 7, { transmit: false });\n"
              "  log(\"good \" + ce.device.defineParameter(\"res\", { cc: 71, name: \"Resonance\" }));\n"
              "  log(\"goodRead \" + ce.midi.read([1, 2], 0, 2, { order: \"lsb\" }));\n"
              "  log(\"write \" + (ce.midi.write([1, 2], 0, 2, 300, { bit: 8 }) === undefined ? \"nil\" : \"a list\"));\n"
              "  log(\"goodWrite \" + ce.midi.write([0, 0], 0, 2, 300, { bits: 8 }).join(\" \"));\n"
              "  animateTo(\"K.value\", 50, { duration: 500 });\n"
              "}\n"));
        runtime.loadScripts (juce::var (scripts));
        host.logs.clear();
        host.levelled.clear();
        host.timerStarts.clear();
        host.deviceQueries.clear();
        runtime.runAction ("onOpts", juce::var());
        const juce::String tag (lang);
        const auto logged = host.logs.joinIntoString (" | ");
        for (const char* line : { "to false", "spring false", "running false", "define false", "dump false",
                                  "recall false", "params 0", "read nil", "good true", "goodRead 257",
                                  "write nil", "goodWrite 1 44" })
            check (host.logs.contains (line), tag + ": logs " + line + " (got " + logged + ")");
        check (host.values.find ("K.refused") == host.values.end() && (int) host.values["K.good"] == 7,
               tag + ": the refused set() writes nothing, and the right one writes");
        check (! runtime.hasDeviceParameter ("mainSynth", "cut") && runtime.hasDeviceParameter ("mainSynth", "res"),
               tag + ": the refused definition defines nothing, and the right one defines");
        check (! runtime.hasDeviceDump ("mainSynth", "patch"), tag + ": the refused dump layout is not declared");
        check (! host.timerStarts.contains ("s"), tag + ": the refused sync timer is not started");
        check (host.deviceQueries.isEmpty(), tag + ": neither refused device read reaches the host (got "
                   + host.deviceQueries.joinIntoString (", ") + ")");
        check (runtime.animationRunning ("K.value"), tag + ": the move with the right options runs");
        for (const char* line : {
                 "error:ce.anim.to: \"easing\" is not one of its options, so nothing was done. Its options are: duration, "
                     "beats, sync, curve, damping, frequency, from, delay, stagger, repeat, pingpong, done.",
                 "error:ce.anim.spring: \"curve\" is not one of its options, so nothing was done. Its options are: duration, "
                     "damping, frequency, from, beats, sync, delay, stagger, repeat, pingpong, done.",
                 "error:ce.device.defineParameter: \"nmae\" is not one of its options, so nothing was done. Its options are: "
                     "name, group, type, min, max, access, choices, trueValue, falseValue, cc, nrpn, sysex, channel, encoding, "
                     "nibbles, checksum, variables, length, pad.",
                 "error:ce.device.defineParameter: \"nrpn.mbs\" is not one of its options, so nothing was done. The options "
                     "of nrpn are: msb, lsb.",
                 "error:ce.device.defineDump: \"header\" is not one of its options, so nothing was done. Its options are: "
                     "name, request, match, prefix, suffix, offset, size, checksum, fields.",
                 "error:set: \"quiet\" is not one of its options, so nothing was done. Its only option is transmit.",
                 "error:ce.device.recallPreset: \"rol\" is not one of its options, so nothing was done. Its only option is role.",
                 "error:ce.device.parameters: \"grp\" is not one of its options, so nothing was done. Its options are: "
                     "role, query, group, type, access, limit.",
                 "error:ce.time.syncTimer: \"folow\" is not one of its options, so nothing was done. Its only option is follow.",
                 "error:ce.midi.read: \"ordr\" is not one of its options, so nothing was done. Its options are: bits, order.",
                 "error:ce.midi.write: \"bit\" is not one of its options, so nothing was done. Its options are: bits, order." })
            check (host.levelled.contains (line), tag + ": " + juce::String (line).fromFirstOccurrenceOf (":", false, false));
        check (host.levelled.size() == 11, tag + ": one line per refusal and nothing else (got "
                   + host.levelled.joinIntoString (" | ") + ")");
        runtime.stopAnimation ({});
    }

    // ---- Two instances in one process ------------------------------------------------------------
    // Each ScriptRuntime is one plug-in instance (one standalone window). Two copies of one panel,
    // in one DAW, must keep their own variables in Lua and in JavaScript — a global JavaScript
    // assigns without declaring included — and each copy's scripts must reach its own host.
    {
        TestHost hostA, hostB;
        ScriptRuntime a (hostA), b (hostB);
        hostA.runtime = &a; hostB.runtime = &b;
        juce::Array<juce::var> panel;
        panel.add (makeScript ("luaCount", "lua", "panel", "onTick", "*",
            "count = 0\nfunction onTick(v)\n  count = count + 1\n  set(\"lua.count\", count)\nend\n"));
        panel.add (makeScript ("jsCount", "javascript", "panel", "onTick", "*",
            "var count = 0; total = 0;\n"
            "function onTick(v) { count += 1; total += 1; set(\"js.count\", count); set(\"js.total\", total); }"));
        a.loadScripts (juce::var (panel));
        b.loadScripts (juce::var (panel));
        a.dispatchEvent ("onTick", "panel", juce::var());
        a.dispatchEvent ("onTick", "panel", juce::var());
        b.dispatchEvent ("onTick", "panel", juce::var());
        check ((int) hostA.values["lua.count"] == 2 && (int) hostB.values["lua.count"] == 1,
               "Two copies of one panel: Lua globals count apart (A 2, B 1)");
        check ((int) hostA.values["js.count"] == 2 && (int) hostB.values["js.count"] == 1
                   && (int) hostA.values["js.total"] == 2 && (int) hostB.values["js.total"] == 1,
               "Two copies of one panel: JavaScript variables count apart, declared or not");
    }

    std::cout << "------------------------\n"
              << (failures == 0 ? "ALL PASS" : juce::String (failures) + " FAILURE(S)").toStdString() << "\n";
    return failures == 0 ? 0 : 1;
}
