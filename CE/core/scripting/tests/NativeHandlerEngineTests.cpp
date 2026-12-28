// NativeHandlerEngineTests — the native-handler loader, through a real module beside this program.
//
// The checks are tools/scripts/nativeHandlers/cpp/verify-host.mjs's, which drove the old loader:
// a module is found beside the program, loaded and dispatched into; the two value-carrying slots
// reach the host with their values; and two engines, as two plug-in instances in one process, each
// reach their own host and keep their own copy of the module's variables, and one going leaves the
// other working. CMake builds tests/native/HandlerModule.cpp as the module (ce_handlers_cpp).

#include "ScriptRuntime.h"

#include <iostream>
#include <map>

using namespace conspire::scripting;

namespace
{

int failures = 0;
int passes = 0;
void check (bool ok, const std::string& name)
{
    std::cout << (ok ? "  PASS  " : "  FAIL  ") << name << "\n";
    if (ok) ++passes; else ++failures;
}

struct TestHost : ScriptHostApi
{
    std::map<std::string, double> vals;
    std::string lastLog;
    cv::Value logValue;
    cv::Array sysex;

    cv::Value getValue (const std::string&, const std::string&) override { return {}; }
    void setValue (const std::string& p, const cv::Value& v, const cv::Value&) override { vals[p] = doubleOf (v); }
    void sendCC (int, int, const cv::Value&) override {}
    void sendNRPN (int, int, int, const cv::Value&) override {}
    void sendSysex (const cv::Value& b) override { sysex.push_back (b); }
    void requestDump (const std::string&) override {}
    void applyDump (const cv::Value&) override {}
    void sendDump (const std::string&) override {}
    cv::Value buildDump (const std::string&) override { return {}; }
    cv::Value runAction (const std::string&, const cv::Value&) override { return {}; }
    void emitEvent (const std::string&, const cv::Value&) override {}
    void log (const std::string& m, const cv::Value& v) override { lastLog = m; logValue = v; }
};

} // namespace

int main()
{
    std::cout << "Native handler loader\n---------------------\n";
    std::string errors;
    const ScriptErrorSink onErr = [&errors] (const std::string& id, const std::string& m)
    {
        errors += "[" + id + "] " + m + "\n";
        std::cout << "  [error] [" << id << "] " << m << "\n";
    };

    TestHost host;
    auto eng = createNativeHandlerEngine();
    eng->installApi (host);
    ScriptDefinition d;
    d.id = "knob1"; d.name = "Cutoff"; d.language = "cpp"; d.event = "onValueChanged"; d.scope = "component";
    check (eng->loadScript (d, onErr), "the module beside the program loads");
    check (eng->hasHandler ("knob1", "onValueChanged"), "…and says it has the handler");
    check (! eng->hasHandler ("knob1", "onClick"), "…and not one it lacks");
    eng->dispatch ("knob1", "onValueChanged", cv::Value (10.0), onErr);
    check (host.vals["out"] == 21.0, "set() reaches the host with the handler's value");
    check (host.lastLog == "ran", "log() reaches the host");

    ScriptDefinition d2 = d; d2.id = "knob2"; d2.name = "Values";
    eng->loadScript (d2, onErr);
    eng->dispatch ("knob2", "onValueChanged", cv::Value (10.0), onErr);
    check (host.lastLog == "v" && host.logValue.isDouble() && host.logValue.asDouble() == 1.5,
           "log(message, value) hands the value over as it is");
    check (host.sysex.size() == 2 && sizeOf (host.sysex[0]) == 3 && intOf (itemOf (host.sysex[0], 0)) == 0xF0
               && intOf (itemOf (host.sysex[0], 1)) == 0x7F && intOf (itemOf (host.sysex[0], 2)) == 0xF7,
           "sendSysex(list) reaches the host as the list");
    check (host.sysex.size() == 2 && textOf (host.sysex[1]) == "F0 7E F7", "…and sendSysex(text) as the text");

    // Two instances of the same panel in one process, as two plug-ins in one DAW.
    {
        TestHost hostA, hostB;
        auto a = createNativeHandlerEngine(); a->installApi (hostA);
        auto b = createNativeHandlerEngine(); b->installApi (hostB);
        ScriptDefinition c = d; c.id = "counter"; c.name = "Counter";
        a->loadScript (c, onErr);
        b->loadScript (c, onErr);
        a->dispatch ("counter", "onValueChanged", cv::Value (1.0), onErr);
        a->dispatch ("counter", "onValueChanged", cv::Value (1.0), onErr);
        b->dispatch ("counter", "onValueChanged", cv::Value (1.0), onErr);
        check (hostA.vals["count"] == 2.0 && hostB.vals["count"] == 1.0,
               "two instances each reach their own host and keep their own count");
        b.reset();
        a->dispatch ("counter", "onValueChanged", cv::Value (1.0), onErr);
        check (hostA.vals["count"] == 3.0, "…and removing one leaves the other working");
    }

    // A language with no module beside the program is refused, and says where it looked.
    {
        TestHost other;
        auto e = createNativeHandlerEngine(); e->installApi (other);
        ScriptDefinition j = d; j.id = "j"; j.language = "java";
        errors.clear();
        check (! e->loadScript (j, onErr) && errors.find ("handler module not found:") != std::string::npos
                   && errors.find ("ce_handlers_java") != std::string::npos,
               "a module that is not there is refused, by name");
    }

    // Through the runtime, as the player runs it.
    {
        TestHost runtimeHost;
        ScriptRuntime runtime (runtimeHost);
        runtime.setErrorLogger ([] (const std::string& line) { std::cout << "  [error] " << line << "\n"; });
        cv::Object s;
        s.set ("id", "knob1"); s.set ("name", "Cutoff"); s.set ("language", "cpp"); s.set ("scope", "component");
        s.set ("event", "onValueChanged"); s.set ("target", "Cutoff"); s.set ("enabled", true); s.set ("source", "");
        cv::Array list;
        list.push_back (cv::Value (std::move (s)));
        runtime.loadScripts (cv::Value (std::move (list)));
        runtime.dispatchEvent ("onValueChanged", "Cutoff", cv::Value (4));
        check (runtimeHost.vals["out"] == 9.0, "the runtime routes a cpp script's event to the module");
    }

    std::cout << "\n" << passes << " passed, " << failures << " failed\n";
    return failures == 0 ? 0 : 1;
}
