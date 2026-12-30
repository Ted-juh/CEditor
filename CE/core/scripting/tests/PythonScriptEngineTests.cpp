// PythonScriptEngineTests — smoke test for the REAL embedded CPython engine (CONSPIRE_PYTHON).
//
// Verifies the native interpreter actually runs window-closed Python through the same ScriptEngine
// path as Lua/JS:
//   • a python script loads + executes, log()/set() cross to the host
//   • the shared helpers work (scale)
//   • event dispatch routes by language to the python handler
//   • THE FULL-STDLIB CLAIM: `import json` / `import re` work (this is the whole point of native CPython)
//   • per-script namespace isolation (two scripts, same handler name, no clash)
//   • per-INSTANCE isolation: two runtimes (two copies of a panel, or two panels, in one process)
//     share no module, no builtin and no host — each has an interpreter of its own
//
// The port of CE/tests/PythonScriptEngineTests.cpp to CE/core/scripting. Built when that project is
// configured with -DCONSPIRE_PYTHON=ON, as CONspirePythonScriptCoreTests.
// Requires the bundled/installed stdlib to be discoverable (env CONSPIRE_PYTHONHOME or a dev install).

// Match the engine's use of the standard CPython import library in MSVC debug builds.
#if defined(_MSC_VER) && defined(_DEBUG)
 #pragma push_macro("_DEBUG")
 #undef _DEBUG
 #include <Python.h>
 #pragma pop_macro("_DEBUG")
#else
 #include <Python.h>
#endif
#include "ScriptRuntime.h"
#include "BridgeScriptHost.h"
#include <algorithm>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string_view>
#include <thread>

using namespace conspire::scripting;
namespace txt = conspire::txt;

class TestHost : public ScriptHostApi
{
public:
    std::map<std::string, cv::Value> values;
    StringList logs;

    std::function<void (const std::string&)> onSet;   // lets a test reach into another instance mid-call

    cv::Value getValue (const std::string& path, const std::string&) override
    { auto it = values.find (path); return it != values.end() ? it->second : cv::Value(); }
    void setValue (const std::string& path, const cv::Value& value, const cv::Value&) override
    { values[path] = value; if (onSet) onSet (path); }
    StringList ccSends;    // sendCC, as "1 7 65"
    void sendCC (int ch, int cc, const cv::Value& v) override { ccSends.push_back (txt::of (ch) + " " + txt::of (cc) + " " + textOf (v)); }
    void sendNRPN (int, int, int, const cv::Value&) override {}
    void sendSysex (const cv::Value&) override {}
    void requestDump (const std::string&) override {}
    void applyDump (const cv::Value&) override {}
    void sendDump (const std::string&) override {}
    cv::Value buildDump (const std::string&) override { return {}; }
    cv::Value runAction (const std::string&, const cv::Value&) override { return {}; }
    void emitEvent (const std::string&, const cv::Value&) override {}
    void log (const std::string& message, const cv::Value&) override { logs.push_back (message); }

    // A host that can say why a read found nothing, the way BridgeScriptHost asks the app.
    std::string whyNoValue (const std::string& path, const std::string&) override
    { return txt::startsWith (path, "ghost") ? "get: control \"ghost\" not found on the active panel, so there is no answer." : std::string(); }

    StringList timerStarts;
    void startTimer (const std::string& id, int) override { timerStarts.push_back (id); }

    StringList rawSends;   // sendMidi, as "90 3C 64"
    void sendMidi (const cv::Value& bytes) override
    {
        StringList hex;
        if (auto* arr = arrayOf (bytes))
            for (const auto& b : *arr) hex.push_back (txt::toUpperCase (txt::paddedLeft (txt::toHexString (intOf (b)), '0', 2)));
        rawSends.push_back (txt::join (hex, " "));
    }
};

// ce.anim through the Python prelude: the host forwards to the runtime, the way BridgeScriptHost
// does, and an emitted event comes back into it, so a move's done() reaches the script.
class AnimHost : public TestHost
{
public:
    ScriptRuntime* runtime = nullptr;
    bool startAnimation (const std::string& kind, const cv::Value& path, double target, const cv::Value& opts) override
    { return runtime != nullptr && runtime->startAnimation (kind, path, target, opts); }
    void stopAnimation (const std::string& path) override { if (runtime != nullptr) runtime->stopAnimation (path); }
    bool animationRunning (const std::string& path) override { return runtime != nullptr && runtime->animationRunning (path); }
    bool animationFinish (const std::string& path) override { return runtime != nullptr && runtime->animationFinish (path); }
    void emitEvent (const std::string& name, const cv::Value& data) override
    { if (runtime != nullptr) runtime->dispatchEvent (name, "panel", data); }
    // A stand-in for the panel model's question: here a path ending in ".colour" is a colour.
    bool isColourProperty (const std::string& path) override { return txt::endsWithIgnoreCase (path, ".colour"); }
    // …and here a control called "nosuch" is the one the panel does not have.
    bool namesMissingControl (const std::string& path) override
    { return txt::equalsIgnoreCase (txt::upToFirstOccurrenceOf (path, ".", false, false), "nosuch"); }
};

static int failures = 0;
static void check (bool ok, const std::string& name)
{
    std::cout << (ok ? "  PASS  " : "  FAIL  ") << name << "\n";
    if (! ok) ++failures;
}

static cv::Value makeScript (const char* id, const char* event, const char* target, const std::string& source)
{
    cv::Object o;
    o.set ("id", id);
    o.set ("name", id);
    o.set ("language", "python");
    o.set ("scope", "panel");
    o.set ("event", event);
    o.set ("target", target);
    o.set ("source", source);
    o.set ("enabled", true);
    return cv::Value (std::move (o));
}

// A host's own audit hook, there before the engine's. While `hostRefusesHooks` is set it does what
// such a hook may: lets no new hook in (CPython then tells whoever added one that all went well),
// and stops the engine's question from reaching the engine's hook.
static bool hostRefusesHooks = false;
static int hostHook (const char* event, PyObject*, void*)
{
    const std::string_view name (event);
    if (! hostRefusesHooks || (name != "sys.addaudithook" && name.substr (0, 15) != "conspire.guard."))
        return 0;
    PyErr_SetString (PyExc_RuntimeError, "this host takes no more hooks");
    return -1;
}

int main()
{
    PySys_AddAuditHook (hostHook, nullptr);   // before Python starts, so before the engine's

    std::cout << "PythonScriptEngine smoke test\n-----------------------------\n";

    TestHost host;
    ScriptRuntime runtime (host);
    runtime.setErrorLogger ([] (const std::string& line) { std::cout << "  [error] " << line << "\n"; });

    cv::Array scripts;
    scripts.push_back (makeScript ("py1", "onValueChanged", "*",
        "def onValueChanged(value):\n"
        "    set(\"cutoff.value\", scale(value, 0, 127, 0, 100))\n"
        "    log(\"py got \" + str(value))\n"));
    scripts.push_back (makeScript ("pyStd", "onPanelReady", "*",
        "import json, re\n"
        "def onPanelReady(info):\n"
        "    data = json.loads('{\"ok\": 7}')\n"
        "    m = re.match(r'(\\d+)', '42abc')\n"
        "    log(\"stdlib \" + str(data['ok']) + \" \" + m.group(1))\n"));
    // Same handler name as py1 — must not clash (separate namespace).
    scripts.push_back (makeScript ("py2", "onValueChanged", "*",
        "def onValueChanged(value):\n"
        "    log(\"second \" + str(value * 2))\n"));
    // round() is a superset of the prelude's 1-arg helper: 1-arg = half-up int (Lua/JS parity),
    // 2-arg = Python's builtin (ported code calling round(x, 2) must not raise TypeError).
    scripts.push_back (makeScript ("pyRound", "onValueChanged", "*",
        "def onValueChanged(value):\n"
        "    set(\"r1\", round(2.5))\n"
        "    set(\"r2\", round(3.14159, 2))\n"));
    runtime.loadScripts (cv::Value (scripts));

    // An LV2 instance can alternate between its closed-editor worker and the UI.
    bool restoredBinding = false;
    std::thread worker ([&] {
        auto* before = PyGILState_GetThisThreadState();
        runtime.adoptCallingThread();
        runtime.dispatchEvent ("onValueChanged", "panel", cv::Value (32));
        restoredBinding = PyGILState_GetThisThreadState() == before;
    });
    worker.join();
    check (restoredBinding, "Worker left with its original Python binding");
    runtime.adoptCallingThread();
    check (txt::contains (host.logs, "py got 32"), "Python ran on the temporary owner thread");

    runtime.dispatchEvent ("onValueChanged", "panel", cv::Value (64));

    const double cutoff = doubleOf (host.values["cutoff.value"]);
    check (cutoff > 50.0 && cutoff < 51.0, "Python ran: set(cutoff.value) via scale() => ~50.4 (got " + txt::of (cutoff) + ")");
    check (txt::contains (host.logs, "py got 64"), "Python ran: log(\"py got 64\")");
    check (txt::contains (host.logs, "second 128"), "Isolation: py2.onValueChanged fired independently (second 128)");
    check (intOf (host.values["r1"]) == 3, "round(2.5) -> 3 (1-arg half-up int, Lua/JS parity)");
    { const double r2 = doubleOf (host.values["r2"]); check (r2 > 3.13 && r2 < 3.15, "round(3.14159, 2) -> ~3.14 (2-arg builtin, no TypeError)"); }

    runtime.onPanelReady (true);
    check (txt::contains (host.logs, "stdlib 7 42"), "FULL STDLIB: import json + re worked window-closed");

    // Anti-flood guard: a runaway Python loop must be aborted by the watchdog (it raises
    // conspire.TimeLimit in the instance's interpreter) instead of hanging the host.
    StringList errors;
    runtime.setErrorLogger ([&errors] (const std::string& line)
        { errors.push_back (line); std::cout << "  [error] " << line << "\n"; });
    cv::Array guardScripts;
    guardScripts.push_back (makeScript ("pyloop", "onRunaway", "*",
        "def onRunaway(value):\n"
        "    while True:\n"
        "        pass\n"));
    guardScripts.push_back (makeScript ("pyAfter", "onAfter", "*",
        "def onAfter(value):\n"
        "    log(\"after ok\")\n"));
    runtime.loadScripts (cv::Value (guardScripts));

    runtime.dispatchEvent ("onRunaway", "panel", cv::Value());
    check (txt::contains (txt::join (errors, "\n"), "pyloop"),
           "Guard: runaway Python loop aborted by the execution watchdog");

    // The interrupt must not leak into the next, well-behaved dispatch.
    host.logs.clear();
    runtime.dispatchEvent ("onAfter", "panel", cv::Value());
    check (txt::contains (host.logs, "after ok"), "Guard: next dispatch runs clean after a watchdog trip");

    // The time limit also stops a loop in the __str__ of a value the host is handed, inside a dict
    // with more to convert: the rest is not converted and the call fails as stopped.
    {
        errors.clear();
        host.logs.clear();
        cv::Array slow;
        slow.push_back (makeScript ("pySlowStr", "onSlow", "*",
            "class Slow:\n"
            "    def __str__(self):\n"
            "        while True:\n"
            "            pass\n"
            "class Counted:\n"
            "    def __str__(self): log(\"converted on\"); return \"counted\"\n"
            "def onSlow(value):\n"
            "    try:\n"
            "        set(\"slow\", {\"a\": Slow(), \"b\": Counted(), \"c\": [Counted()]})\n"
            "    except Exception as caught:\n"
            "        log(\"caught \" + type(caught).__name__)\n"
            "    log(\"went on\")\n"));
        runtime.loadScripts (cv::Value (slow));
        runtime.dispatchEvent ("onSlow", "panel", cv::Value());
        const auto said = txt::join (errors, "\n");
        const auto logged = txt::join (host.logs, " | ");
        check (txt::contains (said, "pySlowStr") && txt::contains (said, "script stopped") && host.logs.empty(),
               "Guard: a loop in a value's __str__ inside a dict is stopped, and the script with it (got "
                   + said + " / " + logged + ")");
    }

    // A script's top-level statements are on the clock too, so a runaway one is stopped as it loads.
    // The app's prelude before them is not (loadScript says why), so it cannot use up their time.
    {
        errors.clear();
        cv::Array topLevel;
        topLevel.push_back (makeScript ("pyTop", "onTop", "*", "while True:\n    pass\n"));
        runtime.loadScripts (cv::Value (topLevel));
        const auto said = txt::join (errors, "\n");
        check (txt::contains (said, "pyTop") && txt::contains (said, "load error") && txt::contains (said, "script stopped"),
               "Guard: a runaway top-level loop is stopped as the script loads, as a load error");
        runtime.loadScripts (cv::Value (guardScripts));
    }

    // ce.ui's questions window-closed: each answers its callback with nothing and returns False.
    // prompt() and choose() were left to the general webview stub, which answers nobody.
    {
        errors.clear();
        cv::Array ask;
        ask.push_back (makeScript ("pyAsk", "onAsk", "*",
            "def onAsk(value):\n"
            "    log(\"DIALOG \" + str(ce.ui.dialog({\"title\": \"Q\"}, lambda a: log(\"ANSWER \" + str(a)))))\n"
            "    log(\"PROMPT \" + str(ce.ui.prompt({\"title\": \"Name\"}, lambda a: log(\"NAMED \" + str(a)))))\n"
            "    log(\"CHOOSE \" + str(ce.ui.choose({\"title\": \"Bank\", \"items\": [\"A\"]}, lambda a: log(\"CHOSE \" + str(a)))))\n"
            "    log(\"MENU \" + str(ce.ui.menu({\"items\": [\"A\"]}, lambda a: log(\"PICKED \" + str(a)))))\n"
            "    log(\"BARE \" + str(ce.ui.prompt({\"title\": \"Name\"})) + \" \" + str(ce.ui.choose({\"title\": \"Bank\", \"items\": [\"A\"]})))\n"));
        runtime.loadScripts (cv::Value (ask));
        host.logs.clear();
        runtime.dispatchEvent ("onAsk", "panel", cv::Value());
        for (const auto* line : { "ANSWER None", "DIALOG False", "NAMED None", "PROMPT False", "CHOSE None", "CHOOSE False",
                                  "PICKED None", "MENU False", "BARE False False" })
            check (txt::contains (host.logs, line), txt::of ("ce.ui window-closed: ") + line);
        check (errors.empty(), "ce.ui window-closed: none of the questions raises");
        runtime.loadScripts (cv::Value (guardScripts));
    }

    // A note name the senders cannot read is refused, not sent as note 0 (C-1). The Lua and JS
    // preludes and the WebView runtime refuse it in the same words.
    {
        cv::Array noteScripts;
        noteScripts.push_back (makeScript ("pyNotes", "onPanelReady", "*",
            "def onPanelReady(info):\n"
            "    sendNote(1, 'H4', 100)\n"
            "    sendNoteOff(1, 'H4')\n"
            "    sendAftertouch(1, 90, 'H4')\n"
            "    sendNote(1, 'C-1', 100)\n"));
        runtime.loadScripts (cv::Value (noteScripts));
        host.rawSends.clear();
        host.logs.clear();
        runtime.onPanelReady (true);
        check (host.rawSends.size() == 1 && host.rawSends[0] == "90 00 64",
               "Notes: an unreadable name sends nothing; C-1 by name still plays (got "
                   + txt::join (host.rawSends, " | ") + ")");
        for (const auto* verb : { "sendNote", "sendNoteOff", "sendAftertouch" })
            check (txt::contains (host.logs, txt::of (verb) + ": \"H4\" is not a note name, so nothing was sent. "
                                       "A name is a letter from A to G, then # or b if it has one, then the octave: "
                                       "\"C4\", \"Eb3\", \"F#-1\"."),
                   txt::of ("Notes: ") + verb + " names the note it refused");
    }

    // self.set and self.get, a script's own get() of something that is not there, and the intervals
    // and storage option keys a script got wrong.
    //  - self's methods called out through `__api`, which a class body MANGLES to `_Self__api`, so
    //    both raised NameError on every call in the exported plug-in.
    //  - get() asks the host why it found nothing, as every engine's does; watch() does not.
    //  - startTimer(id, "fast") reached the host as 0 ms, and saveSetting(k, v, {"scop": "script"})
    //    saved into the shared store. Both are refused in the words the other engines use.
    {
        cv::Array mistakeScripts;
        mistakeScripts.push_back (makeScript ("pyMistakes", "onPanelReady", "*",
            "def onPanelReady(info):\n"
            "    self.set('selfPath', 5)\n"
            "    log('self ' + str(self.get('selfPath')))\n"
            "    watch('ghost.value', lambda v, p: None)\n"
            "    log('ghost ' + str(get('ghost.value')))\n"
            "    startTimer('t', 'fast')\n"
            "    startTimer('t', True)\n"
            "    saveSetting('k', 1, {'scop': 'script'})\n"
            "    after(-5, lambda: None)\n"
            "    startTimer('ok', 250)\n"));
        runtime.loadScripts (cv::Value (mistakeScripts));
        host.logs.clear();
        host.timerStarts.clear();
        runtime.onPanelReady (true);
        const auto logged = txt::join (host.logs, " | ");
        check (txt::contains (host.logs, "self 5"), "self.set and self.get work (they raised NameError before; got " + logged + ")");
        check (txt::contains (host.logs, "ghost None")
                   && txt::indexOf (host.logs, "get: control \"ghost\" not found on the active panel, so there is no answer.")
                          == txt::indexOf (host.logs, "ghost None") - 1,
               "get() of a missing control says so once, and the watch on it says nothing (got " + logged + ")");
        check (host.timerStarts.size() == 1 && host.timerStarts[0] == "ok",
               "only the 250 ms timer reaches the host (got " + txt::join (host.timerStarts, ", ") + ")");
        for (const auto* line : {
                 "ce.time.startTimer(\"t\"): \"fast\" is not a number of milliseconds, so no timer was started.",
                 "ce.time.startTimer(\"t\"): the interval is not a number of milliseconds, so no timer was started.",
                 "ce.storage.saveSetting: \"scop\" is not one of its options, so nothing was done. Its only option is scope.",
                 "ce.time.after: -5 is less than 0 milliseconds, so nothing was scheduled." })
            check (txt::contains (host.logs, line), txt::of ("refused in Python: ") + line);
    }

    // An option key a call does not take refuses it, before the host sees anything, by the check
    // gen-script-modules.mjs writes into the prelude, in the words of the other engines; the call
    // answers what the member answers for any other refusal. In Python the options can be passed by
    // the parameter's name too, and are checked there as well.
    {
        cv::Array optionScripts;
        optionScripts.push_back (makeScript ("pyOptions", "onPanelReady", "*",
            "def onPanelReady(info):\n"
            "    set('refused', 5, {'transmit': False, 'quiet': True})\n"
            "    set('byName', 6, opts={'quiet': True})\n"
            "    syncTimer('s', 1, {'folow': False})\n"
            "    log('to ' + str(ce.anim.to('K.value', 1, {'easing': 'outBack'})))\n"
            "    log('define ' + str(ce.device.defineParameter('cut', {'cc': 74, 'nrpn': {'mbs': 1}})))\n"
            "    log('recall ' + str(recallPreset(0, {'rol': 'mainSynth'})['ok']))\n"
            "    log('params ' + str(ce.device.parameters({'grp': 'Filter'})))\n"
            "    log('read ' + str(ce.midi.read([1, 2], 0, 2, {'ordr': 'lsb', 1: 'a list entry'})))\n"
            "    log('goodRead ' + str(ce.midi.read([1, 2], 0, 2, {'order': 'lsb'})))\n"
            "    log('write ' + str(ce.midi.write([1, 2], 0, 2, 300, {'bit': 8})))\n"
            "    log('byName ' + str(ce.midi.write([1, 2], 0, 2, 300, opts={'bit': 8})))\n"
            "    log('goodWrite ' + str(ce.midi.write([0, 0], 0, 2, 300, {'bits': 8})))\n"
            "    set('good', 7, {'transmit': False})\n"));
        runtime.loadScripts (cv::Value (optionScripts));
        host.logs.clear();
        host.timerStarts.clear();
        runtime.onPanelReady (true);
        const auto logged = txt::join (host.logs, " | ");
        check (host.values.find ("refused") == host.values.end() && host.values.find ("byName") == host.values.end()
                   && intOf (host.values["good"]) == 7,
               "Options: a refused set() writes nothing, by position or by name, and the right one writes");
        check (! txt::contains (host.timerStarts, "s"), "Options: the refused sync timer is not started");
        for (const auto* line : { "to False", "define False", "recall False", "params []", "read None", "goodRead 257",
                                  "write None", "byName None", "goodWrite [1, 44]" })
            check (txt::contains (host.logs, line), txt::of ("Options: logs ") + line + " (got " + logged + ")");
        for (const auto* line : {
                 "set: \"quiet\" is not one of its options, so nothing was done. Its only option is transmit.",
                 "ce.time.syncTimer: \"folow\" is not one of its options, so nothing was done. Its only option is follow.",
                 "ce.anim.to: \"easing\" is not one of its options, so nothing was done. Its options are: duration, beats, "
                     "sync, curve, damping, frequency, from, delay, stagger, repeat, pingpong, done.",
                 "ce.device.defineParameter: \"nrpn.mbs\" is not one of its options, so nothing was done. The options of "
                     "nrpn are: msb, lsb.",
                 "ce.device.recallPreset: \"rol\" is not one of its options, so nothing was done. Its only option is role.",
                 "ce.device.parameters: \"grp\" is not one of its options, so nothing was done. Its options are: role, "
                     "query, group, type, access, limit.",
                 "ce.midi.read: \"ordr\" is not one of its options, so nothing was done. Its options are: bits, order.",
                 "ce.midi.write: \"bit\" is not one of its options, so nothing was done. Its options are: bits, order." })
            check (txt::contains (host.logs, line), txt::of ("Options, refused in Python: ") + line);
        const auto writeRefusals = std::count (host.logs.begin(), host.logs.end(),
            txt::of ("ce.midi.write: \"bit\" is not one of its options, so nothing was done. Its options are: bits, order."));
        check (writeRefusals == 2, "Options: ce.midi.write by the parameter's name is refused as well (got " + logged + ")");
        const auto setRefusals = std::count (host.logs.begin(), host.logs.end(),
            txt::of ("set: \"quiet\" is not one of its options, so nothing was done. Its only option is transmit."));
        check (setRefusals == 2, "Options: set() by the parameter's name is refused as well (got " + logged + ")");
    }

    // get(path, form) and set(path, value, form) through BridgeScriptHost, the exported plug-in's
    // host: a form that is not one refuses the call in the WebView runtime's words
    // (scriptGetReports.test.js), naming the form meant, and nothing reaches the app; a right one
    // reaches it with its form. Python's set always handed text on; it is the host that now reads it.
    {
        StringList formLogs, reached;
        BridgeScriptHost::Callbacks fcb;
        fcb.getValue = [&] (const std::string& path, const std::string& form)
            { reached.push_back ("get " + path + " " + form); return cv::Value (0.5); };
        fcb.setValue = [&] (const std::string& path, const cv::Value& v, bool, const std::string& form)
            { reached.push_back ("set " + path + " " + textOf (v) + " " + form); };
        fcb.log = [&] (const std::string& m, const cv::Value&) { formLogs.push_back (m); };
        BridgeScriptHost formHost (std::move (fcb));
        ScriptRuntime formRuntime (formHost);
        formHost.attachRuntime (&formRuntime);
        formRuntime.setErrorLogger ([] (const std::string& line) { std::cout << "  [error] " << line << "\n"; });
        auto formScript = makeScript ("pyForms", "onPanelReady", "*",
            "def onPanelReady(info):\n"
            "    log('a ' + str(get('cutoff', 'normalisedValue')))\n"
            "    set('cutoff', 0.5, 'normalisedValue')\n"
            "    self.set('value', 1, 'Normalized')\n"
            "    log('b ' + str(self.get('value', '.normalizedValue')))\n"
            "    log('c ' + str(get('cutoff', 'normalizedValue')))\n"
            "    set('cutoff', 0.25, 'normalizedValue')\n"
            "    set('cutoff', 120, {'transmit': False})\n");
        objectOf (formScript)->set ("owner", "cutoff");   // self is the control
        cv::Array formScripts;
        formScripts.push_back (formScript);
        formRuntime.loadScripts (cv::Value (formScripts));
        formRuntime.onPanelReady (true);

        const std::string forms = " The forms are value, normalizedValue and midiValue.";
        const StringList expectedLogs {
            "get(\"cutoff\"): \"normalisedValue\" is not a value form, so there is no answer." + forms + " Write normalizedValue.",
            "a None",
            "set(\"cutoff\"): \"normalisedValue\" is not a value form, so nothing was set." + forms + " Write normalizedValue.",
            "set(\"cutoff.value\"): \"Normalized\" is not a value form, so nothing was set." + forms,
            "get(\"cutoff.value\"): \".normalizedValue\" is not a value form, so there is no answer." + forms + " Write normalizedValue.",
            "b None",
            "c 0.5",
        };
        check (formLogs == expectedLogs,
               "Forms: a form that is not one refuses get and set in Python, in the WebView's words (got "
                   + txt::join (formLogs, " | ") + ")");
        check (reached == StringList { "get cutoff normalizedValue", "set cutoff 0.25 normalizedValue", "set cutoff 120 value" },
               "Forms: nothing refused reaches the app, and a right form, or set's options, does (got "
                   + txt::join (reached, " | ") + ")");
    }

    // ce.midi byte lists in the embedded interpreter, with Python's own bytes and bytearray read as
    // lists (scriptPreludeAgreement.test.js compares the arithmetic across engines).
    {
        cv::Array byteScripts;
        byteScripts.push_back (makeScript ("pyBytes", "onPanelReady", "*",
            "def onPanelReady(info):\n"
            "    msg = ce.midi.write(bytearray([0xF0, 0, 0, 0xF7]), 1, 2, 200)\n"
            "    log('py ' + ce.midi.toHex(msg) + ' ' + str(ce.midi.getBits(b'\\x00\\xb4', 12, 3)) + ' ' + ce.midi.toBase64(b'\\xf0\\x41\\x10\\x42'))\n"));
        runtime.loadScripts (cv::Value (byteScripts));
        host.logs.clear();
        runtime.onPanelReady (true);
        check (txt::contains (host.logs, "py F0 01 48 F7 3 8EEQQg=="), "Bytes: ce.midi byte helpers answer in Python, reading bytes and bytearray (got "
                   + txt::join (host.logs, " | ") + ")");
    }

    // Channel messages are checked in the prelude before they reach the host: an address outside its
    // range is refused (CC 200 used to be CC 127), a fraction rounds half up as in the editor (this
    // floored it), and a left-out argument is refused where Python raised a TypeError.
    {
        cv::Array sendScripts;
        sendScripts.push_back (makeScript ("pySends", "onPanelReady", "*",
            "def onPanelReady(info):\n"
            "    sendCC(1, 200, 5)\n"
            "    sendCC(1, 7, 64.5)\n"
            "    sendNote(1, 60)\n"
            "    sendNote(1)\n"
            "    sendTransport('pause')\n"
            "    ce.midi.put([1, 2], 1)\n"
            "    log('py ' + str(ce.midi.toHex([300])))\n"));
        runtime.loadScripts (cv::Value (sendScripts));
        host.logs.clear();
        host.ccSends.clear();
        host.rawSends.clear();
        runtime.onPanelReady (true);
        check (txt::join (host.ccSends, " | ") == "1 7 65" && host.rawSends.empty(),
               "Sends: only the valid CC reaches the host, rounded half up (got " + txt::join (host.ccSends, " | ")
                   + " / " + txt::join (host.rawSends, " | ") + ")");
        check (txt::join (host.logs, " | ") ==
                   "sendCC: 200 is not a controller number, so nothing was sent. A controller number is a whole number from 0 to 127. | "
                   "sendNote: no velocity given, so nothing was sent. | "
                   "sendNote: no note was given, so nothing was sent. A note is a MIDI number or a name, such as 60 or \"C4\". | "
                   "sendTransport: \"pause\" is not a transport action, so nothing was sent. The actions are \"start\", \"continue\" and \"stop\". | "
                   "ce.midi.put: no bytes given, so there is no answer. | "
                   "ce.midi.toHex: 300 at position 0 is not a byte, so there is no answer. A byte is a whole number from 0 to 255, "
                   "or one or two hex digits such as \"F7\". | "
                   "py None",
               "Sends: the rest are refused in the WebView runtime's words, a left-out argument included (got "
                   + txt::join (host.logs, " | ") + ")");
    }

    // ce.math's colours and amounts, and ce.anim's target, in the embedded interpreter. An alpha left
    // out raised TypeError here, a target of "100px" raised ValueError, and "#000" was refused with
    // no word; scriptPreludeAgreement.test.js compares the words across engines. CSS's short forms
    // are read as a colour property stores them ("#000" is "#000000" now, as it is for set()), by the
    // prelude's own port with the generated names table: the rounding is JavaScript's half up (30% of
    // 255 is 76.5, which is 77, where round() gives 76), and what a property refuses is refused.
    {
        cv::Array visualScripts;
        visualScripts.push_back (makeScript ("pyVisual", "onPanelReady", "*",
            "def onPanelReady(info):\n"
            "    log('py ' + str(ce.math.hsl('#0008')) + ' ' + ce.math.lighten('336699', '0.5') + ' ' + str(ce.math.alpha('336699')))\n"
            "    log('py css ' + ce.math.lighten('Red', 0.2) + ' ' + ce.math.alpha('#abc', 0.5) + ' '\n"
            "        + str(ce.math.rgb('rgba(255, 0, 0, 0.5)')['r']) + ' ' + ce.math.mix('hsl(0, 0%, 30%)', 'transparent', 0)\n"
            "        + ' ' + ce.math.darken('rgb(2.5 300 -4)', 1) + ' ' + str(ce.math.hsl('#000')['l']) + ' ' + str(ce.math.rgb(' red ')))\n"
            "    ce.anim.to('cutoff', '100px')\n"
            "    log('py done')\n"));
        runtime.loadScripts (cv::Value (visualScripts));
        host.logs.clear();
        runtime.onPanelReady (true);
        const auto got = " (got " + txt::join (host.logs, " | ") + ")";
        check (txt::contains (host.logs, "py None #99B3CC None"), "Colours: ce.math refuses in Python, and reads text that is a number" + got);
        check (txt::contains (host.logs, "py css #FF3333 80AABBCC 255 #4D4D4D #03FF00 0.0 None"),
               "Colours: ce.math reads CSS's short forms in Python" + got);
        check (txt::contains (host.logs, "py done"), "Colours: a refusal is a message, not an exception" + got);
        for (const auto* line : {
                 "ce.math.hsl: \"#0008\" is not a colour, so there is no answer. A colour is 6 hex digits (RRGGBB) "
                 "or 8 (AARRGGBB), with or without \"#\", or \"#RGB\", a CSS colour name, rgb() or hsl(). Write \"88000000\".",
                 "ce.math.rgb: \" red \" is not a colour, so there is no answer. A colour is 6 hex digits (RRGGBB) "
                 "or 8 (AARRGGBB), with or without \"#\", or \"#RGB\", a CSS colour name, rgb() or hsl(). Write \"#FF0000\".",
                 "ce.math.alpha: the alpha is a number from 0 to 1, and none was given, so there is no answer.",
                 "ce.anim.to: \"100px\" is not a number, so nothing was started." })
            check (txt::contains (host.logs, line), txt::of ("Colours: refused in the WebView runtime's words: ") + line);
    }

    // ce.anim's `repeat` is the runs in all, and done(completed) gets one argument, True or False:
    // the same moves as ScriptRuntimeTests.cpp §39b runs through the Lua and JavaScript preludes.
    // done was handed a dict, { "path", "completed" } or { "paths", "completed" }, and a dict that is
    // not empty is always true, so `if completed:` read a cancelled move as a finished one.
    {
        AnimHost animHost;
        ScriptRuntime anim (animHost);
        animHost.runtime = &anim;
        StringList animErrors;
        anim.setErrorLogger ([&animErrors] (const std::string& line)
            { animErrors.push_back (line); std::cout << "  [error] " << line << "\n"; });
        cv::Array animScripts;
        animScripts.push_back (makeScript ("pyDone", "onDone", "*",
            "def say(name):\n"
            "    def done(*args):\n"
            "        log(name + ' ' + str(len(args)) + ' ' + type(args[0]).__name__ + ' ' + str(args[0]))\n"
            "    return done\n"
            "def onDone(value=None):\n"
            "    ce.anim.to('a', 1, { 'duration': 100, 'from': 0, 'done': say('a') })\n"
            "    ce.anim.to('b', 1, { 'duration': 100, 'from': 0, 'done': say('b') })\n"
            "    ce.anim.to('c', 1, { 'duration': 100, 'from': 0, 'done': say('c') })\n"
            "    ce.anim.to(['d', 'e'], 1, { 'duration': 100, 'from': 0, 'stagger': 50, 'repeat': 2, 'done': say('d,e') })\n"
            "    ce.anim.to(['f', 'g'], 1, { 'duration': 100, 'from': 0, 'done': say('f,g') })\n"
            "    ce.anim.to('h', 1, { 'duration': 100, 'from': 0, 'repeat': 3, 'done': say('h') })\n"
            "    ce.anim.to('i', 1, { 'duration': 100, 'from': 0, 'repeat': 0, 'done': say('i') })\n"
            "    ce.anim.to('j', 1, { 'duration': 100, 'from': 0, 'done': say('j') })\n"
            "    ce.anim.stop('b')\n"
            "    ce.anim.finish('c')\n"
            "    ce.anim.stop('f')\n"
            "    ce.anim.to('j', 5, { 'duration': 100 })\n"));
        anim.loadScripts (cv::Value (animScripts));
        auto steps = [&animHost] { const auto line = txt::join (animHost.logs, " | "); animHost.logs.clear(); return line; };
        anim.tickAnimations (0.0);
        animHost.logs.clear();
        anim.dispatchEvent ("onDone", "panel", cv::Value());
        const auto atStart = steps();
        check (atStart == "b 1 bool False | c 1 bool True | j 1 bool False",
               "ce.anim: stopped is done(False), finished done(True), replaced done(False), one argument each (got " + atStart + ")");
        anim.tickAnimations (100.0);
        const auto at100 = steps();
        check (at100 == "a 1 bool True | f,g 1 bool False",
               "ce.anim: arrived is done(True); a list with one stopped is done(False) once, after the last (got " + at100 + ")");
        anim.tickAnimations (150.0);
        anim.tickAnimations (200.0);
        const auto at200 = steps();
        check (at200.empty() && ! anim.animationRunning ("d") && anim.animationRunning ("e") && anim.animationRunning ("h"),
               "ce.anim: repeat = 2 is two runs; the staggered one is still on its second, so no done yet (got " + at200 + ")");
        anim.tickAnimations (250.0);
        anim.tickAnimations (300.0);
        const auto at300 = steps();
        check (at300 == "d,e 1 bool True | h 1 bool True",
               "ce.anim: the list's done comes once; repeat = 3 ends on the third (got " + at300 + ")");
        anim.tickAnimations (1300.0);
        check (anim.animationRunning ("i"), "ce.anim: repeat = 0 runs until it is stopped");
        anim.stopAnimation();
        const auto atStop = steps();
        check (atStop == "i 1 bool False", "ce.anim: ...and stopping it is done(False) (got " + atStop + ")");
        check (animErrors.empty(), "ce.anim: no script raised doing any of it");

        // Two Python scripts each run this prelude in a namespace of their own, so each counted its
        // lists from 1 and the host counted its own: the first list's end called both dones, and the
        // second's called none. And a path replaced by a move with its own done called the new one.
        cv::Array twoScripts;
        twoScripts.push_back (makeScript ("pyA", "onGo", "*",
            "def onGo(value=None):\n"
            "    ce.anim.to(['p', 'q'], 1, { 'duration': 100, 'from': 0, 'done': lambda c: log('A list ' + str(c)) })\n"
            "    ce.anim.to('x', 1, { 'duration': 100, 'from': 0, 'done': lambda c: log('A x ' + str(c)) })\n"));
        twoScripts.push_back (makeScript ("pyB", "onGo", "*",
            "def onGo(value=None):\n"
            "    ce.anim.to(['r', 's'], 1, { 'duration': 200, 'from': 0, 'done': lambda c: log('B list ' + str(c)) })\n"
            "    ce.anim.to('x', 2, { 'duration': 100, 'from': 0, 'done': lambda c: log('B x ' + str(c)) })\n"));
        anim.loadScripts (cv::Value (twoScripts));
        anim.tickAnimations (2000.0);
        animHost.logs.clear();
        anim.dispatchEvent ("onGo", "panel", cv::Value());
        const auto twoStart = steps();
        check (twoStart == "A x False", "ce.anim: the replaced move's own done gets False (got " + twoStart + ")");
        anim.tickAnimations (2100.0);
        const auto two100 = steps();
        check (two100 == "A list True | B x True", "ce.anim: one script's list ends its own done only (got " + two100 + ")");
        anim.tickAnimations (2200.0);
        const auto two200 = steps();
        check (two200 == "B list True", "ce.anim: …and the other's ends its (got " + two200 + ")");
        check (animErrors.empty(), "ce.anim: no script raised doing that either");

        // An envelope's shape is sampled in the prelude with mapCurve(). The sampler called map(),
        // which here is Python's own: float() of a map object raised, the guard read it as 0, and
        // every sample was 0, so the value sat at `from` for the whole move without a word.
        cv::Array envelopeScripts;
        envelopeScripts.push_back (makeScript ("pyEnvelope", "onEnvelope", "*",
            "def onEnvelope(value=None):\n"
            "    ok = ce.anim.envelope('e', [{ 'x': 0, 'y': 0 }, { 'x': 0.5, 'y': 1 }, { 'x': 1, 'y': 0 }],\n"
            "                          { 'duration': 1000, 'from': 0, 'to': 100 })\n"
            "    log('started ' + str(ok))\n"));
        anim.loadScripts (cv::Value (envelopeScripts));
        anim.tickAnimations (3000.0);
        animHost.logs.clear();
        anim.dispatchEvent ("onEnvelope", "panel", cv::Value());
        const auto envelopeStart = steps();
        check (envelopeStart == "started True", "ce.anim.envelope starts a move (got " + envelopeStart + ")");
        anim.tickAnimations (3250.0);
        check (std::abs (doubleOf (animHost.values["e"]) - 50.0) < 0.5,
               "ce.anim.envelope: the prelude samples the shape, so the value climbs: 50 a quarter of the way in (got "
                   + textOf (animHost.values["e"]) + ")");
        anim.tickAnimations (3500.0);
        check (std::abs (doubleOf (animHost.values["e"]) - 100.0) < 0.5, "ce.anim.envelope: …peaks halfway");
        anim.tickAnimations (4000.0);
        check (std::abs (doubleOf (animHost.values["e"])) < 0.5, "ce.anim.envelope: …and comes back down to 0");
        check (animErrors.empty(), "ce.anim.envelope: no script raised");

        // A point the sampler cannot place starts nothing, in the WebView runtime's words: an x
        // written out of 100 was never reached, and a y that is not a number was dropped, both
        // without a word. Too few points is the note it always was, in those words too.
        cv::Array refusedScripts;
        refusedScripts.push_back (makeScript ("pyEnvelopeRefused", "onRefused", "*",
            "def onRefused(value=None):\n"
            "    a = ce.anim.envelope('e', [{ 'x': 0, 'y': 0 }, { 'x': 50, 'y': 1 }])\n"
            "    b = ce.anim.envelope('e', [(0, 0), (1, 'high')])\n"
            "    c = ce.anim.envelope('e', [(0, 0)])\n"
            "    log('answers ' + str(a) + ' ' + str(b) + ' ' + str(c))\n"));
        anim.loadScripts (cv::Value (refusedScripts));
        animHost.logs.clear();
        anim.dispatchEvent ("onRefused", "panel", cv::Value());
        const auto refused = steps();
        check (refused == "ce.anim.envelope: the x of point 2 of 2 is a number from 0 to 1, and 50 is not, so nothing was started. "
                          "If you meant 50 out of 100, write 0.5. | "
                          "ce.anim.envelope: the y of point 2 of 2 is a number, and \"high\" is not, so nothing was started. | "
                          "ce.anim.envelope(path, points): needs at least two points, each { x, y } in 0..1 — nothing was started. | "
                          "answers False False False",
               "ce.anim.envelope: a point it cannot place is refused in the WebView's words (got " + refused + ")");
        check (! anim.animationRunning ("e") && animErrors.empty(), "ce.anim.envelope: …nothing started, and nothing raised");

        // A list with a colour property in it is refused whole, in every verb: each colour named in
        // the words one path is refused in, nothing started, the list's done never called, and the
        // call answers False, as it does for a target that is not a number. The colour alone was
        // refused and the rest moved, and the list's done waited for a path that never started.
        cv::Array listScripts;
        listScripts.push_back (makeScript ("pyList", "onList", "*",
            "def onList(value=None):\n"
            "    a = ce.anim.to(['m', 'lbl.colour', 'n', 'top.colour'], 1, { 'duration': 100, 'from': 0, 'done': lambda c: log('to done ' + str(c)) })\n"
            "    b = ce.anim.spring(['m', 'lbl.colour'], 1, { 'duration': 100, 'from': 0, 'done': lambda c: log('spring done ' + str(c)) })\n"
            "    c = ce.anim.envelope(['m', 'lbl.colour'], [{ 'x': 0, 'y': 0 }, { 'x': 1, 'y': 1 }], { 'duration': 100, 'done': lambda c: log('envelope done ' + str(c)) })\n"
            "    d = ce.anim.to('m', 'wide')\n"
            "    e = ce.anim.to(['m', 'n'], 1, { 'duration': 100, 'from': 0, 'done': lambda c: log('numbers done ' + str(c)) })\n"
            "    log('answers ' + str(a) + ' ' + str(b) + ' ' + str(c) + ' ' + str(d) + ' ' + str(e))\n"));
        anim.loadScripts (cv::Value (listScripts));
        anim.tickAnimations (5000.0);
        animHost.logs.clear();
        anim.dispatchEvent ("onList", "panel", cv::Value());
        const auto listStart = steps();
        check (listStart == "ce.anim.to: \"lbl.colour\" is a colour, and ce.anim moves numbers, so nothing was started. | "
                            "ce.anim.to: \"top.colour\" is a colour, and ce.anim moves numbers, so nothing was started. | "
                            "ce.anim.spring: \"lbl.colour\" is a colour, and ce.anim moves numbers, so nothing was started. | "
                            "ce.anim.envelope: \"lbl.colour\" is a colour, and ce.anim moves numbers, so nothing was started. | "
                            "ce.anim.to: \"wide\" is not a number, so nothing was started. | "
                            "answers False False False False True",
               "ce.anim: a list with a colour in it is refused whole, each colour named, and answers False (got " + listStart + ")");
        anim.tickAnimations (5100.0);
        const auto listEnd = steps();
        check (listEnd == "numbers done True",
               "ce.anim: only the list that started calls its done (got " + listEnd + ")");
        check (animErrors.empty(), "ce.anim: no script raised refusing a list");

        // A control the panel does not have used to start a move that wrote a refused set() on
        // every tick and called done with True; an empty path answered False without a word, and a
        // missing one reached the host as the text "None". Each is rejected with an error now, a
        // list with a missing control in it whole, and nothing starts, as in the WebView.
        cv::Array missingScripts;
        missingScripts.push_back (makeScript ("pyMissing", "onMissing", "*",
            "def onMissing(value=None):\n"
            "    a = ce.anim.to('nosuch', 1, { 'duration': 100, 'done': lambda c: log('missing done ' + str(c)) })\n"
            "    b = ce.anim.spring(['m', 'nosuch.value'], 1, { 'duration': 100, 'done': lambda c: log('list done ' + str(c)) })\n"
            "    c = ce.anim.to('', 1)\n"
            "    d = ce.anim.to(None, 1)\n"
            "    e = ce.anim.envelope([], [(0, 0), (1, 1)])\n"
            "    log('answers ' + str(a) + ' ' + str(b) + ' ' + str(c) + ' ' + str(d) + ' ' + str(e))\n"));
        anim.loadScripts (cv::Value (missingScripts));
        anim.tickAnimations (6000.0);
        animHost.logs.clear();
        anim.dispatchEvent ("onMissing", "panel", cv::Value());
        const auto missing = steps();
        check (missing == "ce.anim.to: control \"nosuch\" not found on the active panel, so nothing was started. | "
                          "ce.anim.spring: control \"nosuch\" not found on the active panel, so nothing was started. | "
                          "ce.anim.to: no path was given, so nothing was started. | "
                          "ce.anim.to: no path was given, so nothing was started. | "
                          "ce.anim.envelope: the list has no paths, so nothing was started. | "
                          "answers False False False False False",
               "ce.anim: a missing control, an empty path and an empty list are rejected with an error (got " + missing + ")");
        anim.tickAnimations (6200.0);
        check (steps().empty() && ! anim.animationRunning ("m"), "ce.anim: …nothing started, so no done is called");
        check (animErrors.empty(), "ce.anim: no script raised on a missing path");

        // A done that is not a function: the prelude passes it on as __badDone, the runtime says so
        // once, and the move goes ahead. It was dropped without a word.
        cv::Array badDoneScripts;
        badDoneScripts.push_back (makeScript ("pyBadDone", "onBadDone", "*",
            "def onBadDone(value=None):\n"
            "    log('started ' + str(ce.anim.to('m', 1, { 'duration': 100, 'from': 0, 'done': 'x' })))\n"
            "    log('shape ' + str(ce.anim.envelope('n', [(0, 0), (1, 1)], { 'duration': 100, 'from': 'abc', 'to': 'x' })))\n"));
        anim.loadScripts (cv::Value (badDoneScripts));
        anim.tickAnimations (7000.0);
        animHost.logs.clear();
        anim.dispatchEvent ("onBadDone", "panel", cv::Value());
        const auto badDone = steps();
        check (badDone == "ce.anim.to: \"x\" is not a function, so nothing is called when the move ends. This is said only the first time. | started True | "
                          "ce.anim.envelope: \"abc\" is not a number, so y = 0 of the shape means 0, as it does when no from is given. This is said only the first time. | "
                          "ce.anim.envelope: \"x\" is not a number, so y = 1 of the shape means 1, as it does when no to is given. This is said only the first time. | shape True",
               "ce.anim: a done that is not a function, and an envelope's from and to that are not numbers, are said, and the move goes ahead (got " + badDone + ")");
        check (animErrors.empty(), "ce.anim: no script raised on a done that is not a function, or a from that float() would have");
    }

    // ---- Two instances in one process ------------------------------------------------------------
    // What the user asked for: every instance of a panel is on its own, even two copies of the same
    // panel. Each runtime is one instance (one plug-in, one standalone window).
    {
        TestHost hostA, hostB;
        StringList errorsA, errorsB;
        auto runtimeA = std::make_unique<ScriptRuntime> (hostA);
        auto runtimeB = std::make_unique<ScriptRuntime> (hostB);
        runtimeA->setErrorLogger ([&errorsA] (const std::string& line) { errorsA.push_back (line); std::cout << "  [A error] " << line << "\n"; });
        runtimeB->setErrorLogger ([&errorsB] (const std::string& line) { errorsB.push_back (line); std::cout << "  [B error] " << line << "\n"; });

        // The same panel twice: identical scripts, identical ids.
        const auto samePanel = [] (const char* extra)
        {
            cv::Array list;
            list.push_back (makeScript ("counter", "onTick", "*",
                "count = 0\n"
                "def onTick(value):\n"
                "    global count\n"
                "    count += 1\n"
                "    set(\"count\", count)\n"));
            list.push_back (makeScript ("modules", "onCheck", "*", extra));
            list.push_back (makeScript ("poker", "onPoke", "*",
                "def onPoke(value):\n"
                "    set(\"poke\", 1)\n"
                "    set(\"after\", \"mine\")\n"));
            list.push_back (makeScript ("threads", "onThread", "*",
                "import threading\n"
                "def onThread(value):\n"
                "    threading.Thread(target=lambda: None).start()\n"));
            return cv::Value (list);
        };
        // A changes a module and a builtin at load; B, the same panel, looks for the change.
        runtimeA->loadScripts (samePanel (
            "import json, builtins\n"
            "json.tag = 'set by A'\n"
            "builtins.leak = 1\n"
            "def onCheck(value):\n"
            "    pass\n"));
        runtimeB->loadScripts (samePanel (
            "import json, builtins\n"
            "def onCheck(value):\n"
            "    set(\"tag\", str(getattr(json, 'tag', None)))\n"
            "    set(\"leak\", hasattr(builtins, 'leak'))\n"));

        runtimeA->dispatchEvent ("onTick", "panel", cv::Value());
        runtimeA->dispatchEvent ("onTick", "panel", cv::Value());
        runtimeB->dispatchEvent ("onTick", "panel", cv::Value());
        check (intOf (hostA.values["count"]) == 2 && intOf (hostB.values["count"]) == 1,
               "Two copies of one panel keep their own variables (A counted 2, B 1)");

        runtimeB->dispatchEvent ("onCheck", "panel", cv::Value());
        check (textOf (hostB.values["tag"]) == "None",
               "A module one instance changes is not changed for the other (got " + textOf (hostB.values["tag"]) + ")");
        check (hostB.values.count ("leak") == 1 && ! boolOf (hostB.values["leak"]),
               "A builtin one instance adds is not there for the other");

        // A's script, mid-call, causes B's script to run (through A's host), then carries on: its
        // next call must still reach A's host. With one process-wide host pointer it reached B's.
        hostA.onSet = [&] (const std::string& path) { if (path == "poke") runtimeB->dispatchEvent ("onPoke", "panel", cv::Value()); };
        runtimeA->dispatchEvent ("onPoke", "panel", cv::Value());
        hostA.onSet = nullptr;
        check (textOf (hostA.values["after"]) == "mine" && textOf (hostB.values["after"]) == "mine",
               "Each instance's script reaches its own host, even with the other's call inside its own");

        runtimeA->dispatchEvent ("onThread", "panel", cv::Value());
        check (txt::contains (txt::join (errorsA, "\n"), "thread"),
               "A script cannot start a thread, which would outlive its instance (as in Pyodide)");

        // A runaway loop in A is stopped in A; B is not touched.
        cv::Array loop;
        loop.push_back (makeScript ("spin", "onSpin", "*", "def onSpin(value):\n    while True:\n        pass\n"));
        cv::Array bye;
        bye.push_back (makeScript ("bye", "onTick", "*",
            "import atexit\n"
            "atexit.register(lambda: set(\"bye\", 1))\n"
            "def onTick(value):\n"
            "    set(\"ticked\", 1)\n"));
        runtimeB->loadScripts (cv::Value (bye));
        runtimeA->loadScripts (cv::Value (loop));
        errorsA.clear();
        runtimeA->dispatchEvent ("onSpin", "panel", cv::Value());
        runtimeB->dispatchEvent ("onTick", "panel", cv::Value());
        check (txt::contains (txt::join (errorsA, "\n"), "spin") && intOf (hostB.values["ticked"]) == 1 && errorsB.empty(),
               "A runaway loop in one instance is stopped there, and the other runs on");

        // Closing B ends its interpreter: what runs as it ends reaches no host, and A carries on.
        runtimeB.reset();
        check (hostB.values.count ("bye") == 0, "A closed instance's last code reaches no host");
        cv::Array after;
        after.push_back (makeScript ("still", "onTick", "*", "def onTick(value):\n    set(\"still\", 1)\n"));
        runtimeA->loadScripts (cv::Value (after));
        runtimeA->dispatchEvent ("onTick", "panel", cv::Value());
        check (intOf (hostA.values["still"]) == 1, "The other instance runs on after one is closed");

        // A list or a dict that holds itself used to be converted until the stack was gone.
        cv::Array self;
        self.push_back (makeScript ("self", "onTick", "*",
            "def onTick(value):\n"
            "    a = [1]\n"
            "    a.append(a)\n"
            "    d = {\"n\": 1}\n"
            "    d[\"me\"] = d\n"
            "    deep = []\n"
            "    for i in range(5000):\n"
            "        deep = [deep]\n"
            "    set(\"selfList\", a)\n"
            "    set(\"selfDict\", d)\n"
            "    set(\"deep\", deep)\n"));
        runtimeA->loadScripts (cv::Value (self));
        runtimeA->dispatchEvent ("onTick", "panel", cv::Value());
        check (toJson (hostA.values["selfList"]) == "[1,null]" && toJson (hostA.values["selfDict"]) == "{\"n\":1,\"me\":null}",
               "A list or dict that holds itself converts, the inner copy as nothing (got "
                   + toJson (hostA.values["selfList"]) + " " + toJson (hostA.values["selfDict"]) + ")");
        check (hostA.values["deep"].isArray(), "A list 5000 deep converts, cut off, without overflowing the stack");
    }

    // What a panel script may not do: each try is refused as a PermissionError, and the script
    // carries on. The library itself still imports, and a database in memory still opens.
    {
        TestHost host;
        auto runtime = std::make_unique<ScriptRuntime> (host);
        cv::Array scripts;
        scripts.push_back (makeScript ("guard", "onTick", "*",
            "def attempt(name, what):\n"
            "    try:\n"
            "        what()\n"
            "        set(name, \"done\")\n"
            "    except PermissionError:\n"
            "        set(name, \"refused\")\n"
            "    except Exception as other:\n"
            "        set(name, type(other).__name__ + \": \" + str(other))\n"
            "def onTick(value):\n"
            "    import os, sys, json, sqlite3, socket, enum, sysconfig\n"
            "    def run(): import subprocess; subprocess.run([\"true\"])\n"
            "    def low(): import _posixsubprocess; _posixsubprocess.fork_exec()\n"
            "    def again():\n"
            "        import sys\n"
            "        del sys.modules[\"_posixsubprocess\"]\n"
            "        import _posixsubprocess\n"
            "    def native(): import ctypes\n"
            "    def connect(): socket.socket().connect((\"127.0.0.1\", 9))\n"
            "    def write(): open(\"conspire-guard.txt\", \"w\")\n"
            "    def lowWrite(): os.open(\"conspire-guard.txt\", os.O_WRONLY | os.O_CREAT)\n"
            "    def read(): open(\"conspire-guard.txt\", \"rb\")\n"
            "    def remove(): os.remove(\"conspire-guard.txt\")\n"
            "    def database(): sqlite3.connect(\"conspire-guard.db\")\n"
            "    def uri(): sqlite3.connect(\"file::memory:?cache=shared\")\n"
            "    def beside(): open(os.path.join(sys.base_prefix, \"conspire-guard.txt\"), \"rb\")\n"
            "    def passwords(): open(\"/etc/passwd\" if os.name != \"nt\" else \"C:/Windows/win.ini\", \"rb\")\n"
            "    def zoneWrite(): open(\"/usr/share/zoneinfo/conspire-guard\", \"ab\")\n"
            "    def under(*names): return lambda: open(os.path.join(sysconfig.get_path(\"stdlib\"), *names), \"rb\")\n"
            "    def folder():\n"
            "        import tempfile\n"
            "        try:\n"
            "            set(\"folderSaid\", \"named \" + str(tempfile.gettempdir()))\n"
            "        except PermissionError as said:\n"
            "            set(\"folderSaid\", str(said))\n"
            "    def late():\n"
            "        import importlib\n"
            "        late = importlib.import_module(\"tempfile\")\n"
            "        try:\n"
            "            late.mkdtemp()\n"
            "        except PermissionError as said:\n"
            "            set(\"lateSaid\", str(said))\n"
            "            raise\n"
            "    def temporary():\n"
            "        import tempfile\n"
            "        try:\n"
            "            tempfile.TemporaryFile()\n"
            "        except PermissionError as said:\n"
            "            set(\"temporarySaid\", str(said))\n"
            "            raise\n"
            "    def spooled():\n"
            "        import tempfile\n"
            "        with tempfile.SpooledTemporaryFile() as kept: kept.write(b\"abc\")\n"
            "    def zones():\n"
            "        import zoneinfo\n"
            "        if os.path.exists(\"/usr/share/zoneinfo/Europe/Amsterdam\"): zoneinfo.ZoneInfo(\"Europe/Amsterdam\")\n"
            "    def types():\n"
            "        import mimetypes\n"
            "        mimetypes.init()\n"
            "        for known in mimetypes.knownfiles:\n"
            "            if os.path.isfile(known): open(known, \"rb\").close()\n"
            "    def system():\n"
            "        for known in (\"/etc/os-release\", \"/usr/lib/os-release\", \"/etc/localtime\",\n"
            "                      \"/System/Library/CoreServices/SystemVersion.plist\"):\n"
            "            if os.name != \"nt\" and os.path.isfile(known): open(known, \"rb\").close()\n"
            "    def keys():\n"
            "        class Odd:\n"
            "            def __init__(self, held): self.held = held\n"
            "            def __str__(self): self.held.clear(); return \"odd\"\n"
            "            __hash__ = object.__hash__\n"
            "        class Text(str):\n"
            "            def __str__(self): raise RuntimeError(\"a key's own __str__ was run\")\n"
            "            __repr__ = __str__\n"
            "        class Whole(int):\n"
            "            def __str__(self): raise RuntimeError(\"a key's own __str__ was run\")\n"
            "            __repr__ = __str__\n"
            "        class Colour(enum.IntEnum): RED = 7\n"
            "        held = {\"a\": 1}\n"
            "        held[\"v\"] = Odd(held)\n"
            "        held.update({2: \"two\", 2.5: 3, True: 4})\n"
            "        held[Odd(held)] = 5; held[Text(\"sub\")] = 6; held[(1, 2)] = 7; held[b\"raw\"] = 8\n"
            "        held[Whole(9)] = 9; held[Colour.RED] = 10; held[None] = 11\n"
            "        row = [1]\n"
            "        row += [Odd(row), 3, 4]\n"
            "        set(\"keys\", held)\n"
            "        set(\"row\", row)\n"
            "    attempt(\"system\", lambda: os.system(\"true\"))\n"
            "    attempt(\"run\", run)\n"
            "    attempt(\"low\", low)\n"
            "    attempt(\"again\", again)\n"
            "    attempt(\"native\", native)\n"
            "    attempt(\"connect\", connect)\n"
            "    attempt(\"write\", write)\n"
            "    attempt(\"lowWrite\", lowWrite)\n"
            "    attempt(\"read\", read)\n"
            "    attempt(\"remove\", remove)\n"
            "    attempt(\"database\", database)\n"
            "    attempt(\"uri\", uri)\n"
            "    attempt(\"beside\", beside)\n"
            "    attempt(\"passwords\", passwords)\n"
            "    attempt(\"zoneWrite\", zoneWrite)\n"
            "    attempt(\"temporary\", temporary)\n"
            "    attempt(\"late\", late)\n"
            "    attempt(\"folder\", folder)\n"
            "    attempt(\"packages\", under(\"site-packages\", \"conspire-guard.py\"))\n"
            "    attempt(\"packagesDeep\", under(\"site-packages\", \"some\", \"conspire-guard.so\"))\n"
            "    attempt(\"packagesCase\", under(\"Site-Packages\", \"conspire-guard.py\"))\n"
            "    attempt(\"distPackages\", under(\"dist-packages\", \"conspire-guard.py\"))\n"
            "    attempt(\"packagesAlike\", under(\"site-packages-not\", \"conspire-guard.py\"))\n"
            "    attempt(\"libraryFile\", under(\"json\", \"__init__.py\"))\n"
            "    attempt(\"spooled\", spooled)\n"
            "    attempt(\"zones\", zones)\n"
            "    attempt(\"types\", types)\n"
            "    attempt(\"systemFiles\", system)\n"
            "    attempt(\"unnamed\", lambda: sqlite3.connect(\"\"))\n"
            "    attempt(\"keysWalk\", keys)\n"
            "    attempt(\"memory\", lambda: sqlite3.connect(\":memory:\"))\n"
            "    attempt(\"library\", lambda: json.dumps([1]))\n"));
        runtime->loadScripts (cv::Value (scripts));
        runtime->dispatchEvent ("onTick", "panel", cv::Value());
        // beside: a file in Python's folder that is not of its library (all of /usr, where Python
        // is the system's). zoneWrite: the system's files that may be read may not be written.
        for (const char* refused : { "system", "run", "low", "again", "native", "connect", "write", "lowWrite", "read", "remove",
                                     "database", "uri", "beside", "passwords", "zoneWrite", "temporary", "late",
                                     "packages", "packagesDeep", "packagesCase", "distPackages" })
            check (toJson (host.values[refused]) == "\"refused\"",
                   txt::of ("A panel script is refused: ") + refused + " (got " + toJson (host.values[refused]) + ")");
        // zones, types, systemFiles: what zoneinfo, mimetypes and platform read of the system.
        // spooled: a temporary file that stays in memory. unnamed: SQLite's own private database.
        for (const char* allowed : { "memory", "library", "zones", "types", "systemFiles", "unnamed", "spooled", "keysWalk" })
            check (toJson (host.values[allowed]) == "\"done\"",
                   txt::of ("A panel script still has: ") + allowed + " (got " + toJson (host.values[allowed]) + ")");
        check (txt::contains (toJson (host.values["temporarySaid"]), "may not make a temporary file"),
               "A temporary file is refused in words that say so (got " + toJson (host.values["temporarySaid"]) + ")");
        // late: tempfile brought in by importlib, which the hook hears no import of, is told the
        // same. folder: asked where temporary files go, it names no folder a script could use.
        check (txt::contains (toJson (host.values["lateSaid"]), "may not make a temporary file")
                   && txt::contains (toJson (host.values["folderSaid"]), "may not make a temporary file"),
               "tempfile brought in by importlib refuses in the same words, and names no folder (got "
                   + toJson (host.values["lateSaid"]) + " " + toJson (host.values["folderSaid"]) + ")");
        // packages…: what is installed in a folder inside the library's own is not the library.
        // The hook answers before the file is looked for, so none has to be there. A folder whose
        // name only begins the same is the library's, and a file missing from it is just missing.
        check (txt::startsWith (textOf (host.values["packagesAlike"]), "FileNotFoundError")
                   && toJson (host.values["libraryFile"]) == "\"done\"",
               "The library's own files are still read beside its site-packages (got "
                   + toJson (host.values["packagesAlike"]) + " " + toJson (host.values["libraryFile"]) + ")");
        // A dict's keys are named when their name can be read without the script's code: text, a
        // number, a bool, None, and subclasses of text and whole numbers (an IntEnum's members),
        // whose own __str__ is not asked. A tuple, bytes or an object as a key is left out with its
        // value, and the script is told once. A value's __str__ that empties the dict being read
        // ("v") loses none of the keys after it, and one that empties a list ends the list there.
        check (toJson (host.values["keys"]) == "{\"a\":1,\"v\":\"odd\",\"2\":\"two\",\"2.5\":3,\"True\":4,\"sub\":6,\"9\":9,\"7\":10,\"None\":11}",
               "A dict's keys are named without running the script's code (got " + toJson (host.values["keys"]) + ")");
        {
            int told = 0;
            for (const auto& line : host.logs) if (txt::contains (line, "a key of type Odd was left out")) ++told;
            check (told == 1, "Keys left out of a dict are told of once (got " + txt::join (host.logs, " | ") + ")");
        }
        check (toJson (host.values["row"]) == "[1,\"odd\"]",
               "A list emptied by an item's own __str__ while it is read ends there (got " + toJson (host.values["row"]) + ")");
    }

    // Where the hook that holds a script to those rules is not heard, there is no interpreter: the
    // script says why it did not run, and runs again in an instance made once the hook is heard.
    {
        cv::Array scripts;
        scripts.push_back (makeScript ("held", "onTick", "*", "def onTick(value):\n    set(\"ran\", 1)\n"));
        for (const bool refused : { true, false })
        {
            hostRefusesHooks = refused;
            TestHost host;
            auto runtime = std::make_unique<ScriptRuntime> (host);
            StringList errors;
            runtime->setErrorLogger ([&errors] (const std::string& line) { errors.push_back (line); });
            runtime->loadScripts (cv::Value (scripts));
            runtime->dispatchEvent ("onTick", "panel", cv::Value());
            const auto said = txt::join (errors, "\n");
            if (refused)
                check (host.values.count ("ran") == 0 && txt::contains (said, "Python scripts are switched off here"),
                       "With its hook refused, a Python script does not run and says why (got " + said + ")");
            else
                check (host.values.count ("ran") == 1 && errors.empty(),
                       "With its hook heard again, a Python script runs (got " + said + ")");
            runtime.reset();
            hostRefusesHooks = false;
        }
    }

    std::cout << "-----------------------------\n"
              << (failures == 0 ? "ALL PASS" : txt::of (failures) + " FAILURE(S)") << "\n";
    return failures == 0 ? 0 : 1;
}
