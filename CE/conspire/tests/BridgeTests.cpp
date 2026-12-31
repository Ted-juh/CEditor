// The bridge and the session events, with no web view: scripts the bridge would run are kept and
// read back as events, and file events go to a folder of the test's own.

#include "Bridge.h"
#include "Licence.h"
#include "Session.h"
#include "cl/Rsa.h"
#include "cm/TestMidiSystem.h"

#include "cb/Files.h"
#include "cv/Json.h"

#include "co/Udp.h"

#include <chrono>
#include <cstdio>
#include <exception>
#include <thread>
#include <deque>
#include <mutex>
#include <string>

namespace
{
int failures = 0, checks = 0;
void check (bool ok, const std::string& what)
{
    ++checks;
    if (! ok) { ++failures; std::printf ("FAIL %s\n", what.c_str()); }
}

// Reads back what deliveryScript wrote: _deliver(<name>,<json text>).
struct Sent { std::string name; cv::Value payload; };
Sent decode (const std::string& script)
{
    const auto open = script.find ("_deliver(");
    const auto args = cv::parse ("[" + script.substr (open + 9, script.rfind (");") - open - 9) + "]");
    return { args.asArray()[0].asString(), cv::parse (args.asArray()[1].asString()) };
}

struct Fixture
{
    std::deque<Sent> sent;
    conspire::Bridge bridge { [this] (const std::string& s) { sent.push_back (decode (s)); } };
    std::deque<std::function<void()>> scheduled;
    std::deque<std::vector<std::filesystem::path>> answers; // what the next dialogs return
    std::vector<conspire::DialogRequest> asked;
    std::vector<std::filesystem::path> revealed;
    double zoom = 0;
    int quits = 0;
    std::deque<bool> yesNo; // what the next questions are answered
    std::vector<std::string> questions;
    std::mutex postedLock;
    std::deque<std::function<void()>> posted; // work for the main thread, from other threads
    std::filesystem::path folder;
    std::unique_ptr<conspire::Session> session;

    std::shared_ptr<cm::test::TestMidiWorld> midiWorld = cm::test::TestMidiWorld::make();

    explicit Fixture (std::filesystem::path f, bool withMidi = false) : folder (std::move (f))
    {
        bridge.pageReady();
        session = std::make_unique<conspire::Session> (bridge, folder, conspire::Session::Host {
            [this] { ++quits; },
            [this] (int, std::function<void()> work) { scheduled.push_back (std::move (work)); },
            [this] (const conspire::DialogRequest& r)
            {
                asked.push_back (r);
                if (answers.empty()) return std::vector<std::filesystem::path> {};
                auto a = answers.front();
                answers.pop_front();
                return a;
            },
            [this] (const std::filesystem::path& file) { revealed.push_back (file); },
            [this] (double f) { zoom = f; },
            [this] (const std::string&, const std::string& question, const std::string&, const std::string&, std::function<void (bool)> answer)
            {
                questions.push_back (question);
                const bool yes = ! yesNo.empty() && yesNo.front();
                if (! yesNo.empty()) yesNo.pop_front();
                answer (yes);
            },
            [this] (std::function<void()> work) { std::scoped_lock hold (postedLock); posted.push_back (std::move (work)); },
            withMidi ? midiWorld->factory() : cm::MidiSystem::Factory {},
            {} });
    }

    // Runs what other threads posted, until `done` or a second has gone.
    template <typename Done> void pumpUntil (Done done)
    {
        for (int i = 0; i < 200 && ! done(); ++i)
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (5));
            std::deque<std::function<void()>> now;
            { std::scoped_lock hold (postedLock); now.swap (posted); }
            for (auto& w : now) w();
        }
    }

    void send (const std::string& name, const cv::Value& payload) { bridge.receive (name, cv::write (payload)); }
    Sent take()
    {
        if (sent.empty()) return { "(nothing)", {} };
        auto s = sent.front();
        sent.pop_front();
        return s;
    }
};
}

int run();

int main()
{
    // Each line goes out as it is printed: a crash must not take the lines before it with it.
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    try
    {
        return run();
    }
    catch (const std::exception& e)
    {
        std::printf ("FAIL uncaught exception after %d checks: %s\n", checks, e.what());
    }
    catch (...)
    {
        std::printf ("FAIL uncaught exception after %d checks\n", checks);
    }
    return 1;
}

int run()
{
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / cb::pathFromUtf8 ("conspire-bridge-tests \xE2\x99\xAF");
    fs::remove_all (root);

    // The delivery script carries anything, and runs once the page is ready.
    {
        std::vector<std::string> run;
        conspire::Bridge b { [&] (const std::string& s) { run.push_back (s); } };
        const cv::Value tricky (cv::Object { { "text", "a\"b\\c'\n</script>\xE2\x80\xA8" }, { "n", 1.5 } });
        b.emit ("first", tricky);
        b.emit ("second", cv::Value (2));
        check (run.empty(), "nothing goes before the page is ready");
        b.pageReady();
        check (run.size() == 2, "waiting events go once ready");
        check (decode (run[0]).name == "first" && decode (run[0]).payload == tricky, "payload arrives intact");
        check (decode (run[1]).payload == cv::Value (2), "order kept");
        check (run[0].find ("\n") == std::string::npos, "no raw newline in the script");
    }

    // Unknown events and bad payloads are reported, not thrown.
    {
        conspire::Bridge b { [] (const std::string&) {} };
        std::vector<std::string> logged;
        b.log = [&] (const std::string& l) { logged.push_back (l); };
        b.receive ("nobody", "{}");
        b.receive ("bad", "{not json");
        check (b.unhandledEvents().size() == 1 && b.unhandledEvents()[0] == "nobody", "unhandled event recorded");
        check (logged.size() == 2, "both logged");
    }

    // Work posted for a bridge that has gone since is dropped, not run on it.
    {
        std::vector<std::function<void()>> queued;
        int ran = 0;
        {
            conspire::Bridge b { [&] (const std::string&) { ++ran; }, [&] (std::function<void()> work) { queued.push_back (std::move (work)); } };
            b.on ("event", [&] (const cv::Value&) { ++ran; });
            b.pageReady();
            b.emit ("out", {});
            b.receive ("event", "{}");
        }
        for (auto& work : queued) work();
        check (queued.size() == 2 && ran == 0, "posted work outlives its bridge without running");
    }

    // Settings and open documents persist across a restart.
    {
        Fixture f (root / "data");
        f.send ("loadAppSettings", {});
        auto s = f.take();
        check (s.name == "appSettingsLoaded" && s.payload.isObject() && s.payload.asObject().empty(), "empty settings at first");
        f.send ("updateAppSettings", cv::Value (cv::Object { { "theme", "dark" }, { "zoom", 110 } }));
        // Only a document the person chose stays in the list: every path in it is granted at the
        // next start, so the page cannot add one of its own.
        const auto panel = cb::utf8FromPath (root / cb::pathFromUtf8 ("Synth \xC3\xA9.conspire"));
        const auto unchosen = cb::utf8FromPath (root / "unchosen.conspire");
        f.answers.push_back ({ cb::pathFromUtf8 (panel) });
        f.send ("savePanelAs", cv::Value (cv::Object { { "panelId", "p" }, { "data", "{}" } }));
        f.send ("updateOpenPanels", cv::Value (cv::Array { panel, 7, unchosen }));

        // The file manager shows what the page may read, and nothing else.
        f.send ("revealFile", cv::Value (cv::Object { { "filePath", unchosen } }));
        check (f.revealed.empty(), "a file the page may not read is not revealed");
        f.send ("revealFile", cv::Value (cv::Object { { "filePath", panel } }));
        check (f.revealed.size() == 1, "a document the person chose is revealed");
    }
    {
        Fixture f (root / "data");
        f.send ("loadAppSettings", {});
        auto s = f.take();
        check (s.payload.find ("theme") && s.payload.find ("theme")->asString() == "dark", "settings kept");
        f.send ("loadOpenPanels", {});
        s = f.take();
        check (s.name == "openPanelPaths" && s.payload.asArray().size() == 1, "open panels kept, non-text and unchosen paths dropped");

        // A panel that was open last time may be saved again; any other path may not.
        const auto panel = root / cb::pathFromUtf8 ("Synth \xC3\xA9.conspire");
        f.send ("savePanel", cv::Value (cv::Object { { "panelId", "p1" }, { "filePath", cb::utf8FromPath (panel) }, { "data", "{\"a\":1}" } }));
        s = f.take();
        check (s.name == "panelSaved" && s.payload.find ("ok")->asBool(), "save to a granted path");
        check (cb::readFile (panel) == std::string ("{\"a\":1}"), "saved text on disk");

        const auto other = root / "other.conspire";
        f.send ("savePanel", cv::Value (cv::Object { { "panelId", "p2" }, { "filePath", cb::utf8FromPath (other) }, { "data", "x" } }));
        s = f.take();
        check (! s.payload.find ("ok")->asBool() && ! fs::exists (other), "save to an ungranted path refused");

        f.send ("savePanel", cv::Value (cv::Object { { "panelId", "p3" }, { "filePath", "relative.conspire" }, { "data", "x" } }));
        s = f.take();
        check (s.name == "panelSaved" && ! s.payload.find ("ok")->asBool() && f.sent.empty() && ! fs::exists ("relative.conspire"),
               "a relative path is refused, and the page is told");

        f.send ("openPanelFile", cv::Value (cv::Object { { "filePath", cb::utf8FromPath (panel) } }));
        s = f.take();
        check (s.name == "panelOpened" && s.payload.find ("byteSize")->asInt() == 7
               && s.payload.find ("name")->asString() == "Synth \xC3\xA9" && s.payload.find ("deferredData")->asBool(),
               "panelOpened describes the file");

        f.send ("requestFileData", cv::Value (cv::Object { { "requestId", "r1" }, { "filePath", cb::utf8FromPath (panel) } }));
        s = f.take();
        check (s.payload.find ("data")->asString() == "data:application/json;base64," + cb::toBase64 ("{\"a\":1}"), "file data as base64");

        // A picture beside the panel may be read; one elsewhere, or a text file beside it, may not.
        cb::writeFileAtomically (root / "knob.png", "PNG");
        cb::writeFileAtomically (root / "notes.txt", "secret");
        f.send ("requestFileData", cv::Value (cv::Object { { "requestId", "r2" }, { "filePath", cb::utf8FromPath (root / "knob.png") } }));
        s = f.take();
        check (s.payload.find ("mimeType") && s.payload.find ("mimeType")->asString() == "image/png", "asset beside a document readable");
        f.send ("requestFileData", cv::Value (cv::Object { { "requestId", "r3" }, { "filePath", cb::utf8FromPath (root / "notes.txt") } }));
        s = f.take();
        check (s.payload.find ("error") != nullptr, "non-asset beside a document refused");

        f.send ("requestFileInfo", cv::Value (cv::Object { { "filePath", cb::utf8FromPath (panel) } }));
        s = f.take();
        check (s.name == "fileInfo" && s.payload.find ("size")->asInt() == 7 && s.payload.find ("modified")->asString().size() == 24, "file info");
    }

    // Dialogs: what the person chooses becomes theirs to read and write, with the right suffix.
    {
        Fixture f (root / "dialogs");
        const auto chosen = root / "Bass";
        f.answers.push_back ({ chosen });
        f.send ("savePanelAs", cv::Value (cv::Object { { "panelId", "p" }, { "data", "{}" } }));
        auto s = f.take();
        check (s.name == "panelSaved" && s.payload.find ("ok")->asBool() && s.payload.find ("name")->asString() == "Bass",
               "save as adds .conspire");
        check (f.asked.back().save && f.asked.back().filters.front().suffixes.front() == ".conspire", "asked for a panel");
        check (cb::readFile (root / "Bass.conspire") == std::string ("{}"), "save as wrote it");
        f.send ("savePanel", cv::Value (cv::Object { { "panelId", "p" }, { "filePath", cb::utf8FromPath (root / "Bass.conspire") }, { "data", "{\"v\":2}" } }));
        check (f.take().payload.find ("ok")->asBool(), "and may save there again");

        f.send ("savePanelAs", cv::Value (cv::Object { { "panelId", "p" }, { "data", "{}" } }));
        check (f.sent.empty(), "cancel says nothing");

        f.answers.push_back ({ root / "Lead.json" });
        f.send ("saveTypedDocumentAs", cv::Value (cv::Object { { "requestId", "t1" }, { "kind", "ctrl49Screen" }, { "data", "[1]" } }));
        s = f.take();
        check (s.name == "typedDocumentResult" && s.payload.find ("name")->asString() == "Lead.assignment.json"
               && s.payload.find ("ok")->asBool(), "typed suffix: Lead.json becomes Lead.assignment.json");
        f.send ("saveTypedDocumentAs", cv::Value (cv::Object { { "requestId", "t2" }, { "kind", "nonsense" }, { "data", "x" } }));
        s = f.take();
        check (! s.payload.find ("ok")->asBool() && ! s.payload.find ("cancelled")->asBool(), "unknown kind refused");
        f.send ("openTypedDocument", cv::Value (cv::Object { { "requestId", "t3" }, { "kind", "scenePreset" } }));
        s = f.take();
        check (s.payload.find ("cancelled")->asBool(), "cancelled open says so");

        cb::writeFileAtomically (root / "Keys.cescript.json", "{\"w\":1}");
        f.answers.push_back ({ root / "Keys.cescript.json" });
        f.send ("openScriptWorkspace", {});
        s = f.take();
        check (s.name == "scriptWorkspaceOpened" && s.payload.find ("name")->asString() == "Keys"
               && s.payload.find ("data")->asString() == "{\"w\":1}", "script workspace opened with its text");

        f.answers.push_back ({ root / "shot" });
        f.send ("savePictureAs", cv::Value (cv::Object { { "suggestedName", "a/b" }, { "data", "data:image/png;base64," + cb::toBase64 ("PNGDATA") } }));
        s = f.take();
        check (s.payload.find ("ok")->asBool() && cb::readFile (root / "shot.png") == std::string ("PNGDATA"), "picture saved as bytes");
        check (f.asked.back().suggestedName == "a_b" && f.asked.back().startIn == conspire::StartFolder::pictures, "safe name, pictures folder");

        f.answers.push_back ({ root / "knob.svg" });
        f.send ("browseImage", cv::Value (cv::Object { { "requestId", "i1" }, { "patterns", "*.svg;*.png;../evil;*.p\\ng" } }));
        s = f.take();
        check (f.asked.back().filters.front().suffixes == std::vector<std::string> { ".svg", ".png" }, "only plain patterns kept");
        check (s.name == "imageBrowsed" && s.payload.find ("requestId")->asString() == "i1", "image browsed");

        cb::writeFileAtomically (root / "Inter-Variable.ttf", "F");
        cb::writeFileAtomically (root / "Plain.otf", "F");
        f.answers.push_back ({ root / "Inter-Variable.ttf", root / "Plain.otf", root / "gone.ttf" });
        f.send ("importFonts", {});
        s = f.take();
        check (s.payload.asArray().size() == 2 && s.payload.asArray()[0].find ("supportsWeight")->asBool()
               && ! s.payload.asArray()[1].find ("supportsWeight")->asBool(), "two fonts, one variable");
        f.send ("requestFileData", cv::Value (cv::Object { { "requestId", "r" }, { "filePath", cb::utf8FromPath (root / "Plain.otf") } }));
        check (f.take().payload.find ("mimeType")->asString() == "font/otf", "an imported font is readable");

        f.send ("setInterfaceZoom", cv::Value (cv::Object { { "factor", 5 } }));
        check (f.zoom == 2.0, "zoom held to 2");
    }

    // ce.osc: the page's command is answered under its requestId; a message sent to the panel's own
    // port arrives as "oscMessage"; the network is asked about once, and the answer is kept.
    {
        Fixture f (root / "osc");
        f.send ("oscCommand", cv::parse (R"({"requestId":7,"op":"status"})"));
        auto answered = f.take();
        check (answered.name == "oscCommandAnswered", "an OSC command is answered");
        check (answered.payload.find ("requestId") && answered.payload.find ("requestId")->asInt() == 7, "  under the page's requestId");
        check (answered.payload.find ("answer") && answered.payload.find ("answer")->find ("listening")
                   && ! answered.payload.find ("answer")->find ("listening")->asBool(), "  nothing is listening yet");

        int port = 47510;
        for (; port < 47700; ++port) { co::UdpSocket probe; if (probe.bind (port, false)) break; }
        const auto ps = std::to_string (port);
        f.send ("oscCommand", cv::parse (R"({"requestId":8,"op":"listen","port":)" + ps + "}"));
        auto listened = f.take();
        check (listened.payload.find ("answer")->find ("ok")->asBool(), "listening on this computer, unasked");
        f.send ("oscCommand", cv::parse (R"({"requestId":9,"op":"send","to":"127.0.0.1:)" + ps + R"(","address":"/knob/1","args":[0.25],"types":"f"})"));
        f.take();
        Sent heard { "(nothing)", {} };
        f.pumpUntil ([&] { for (auto& s2 : f.sent) if (s2.name == "oscMessage") { heard = s2; return true; } return false; });
        check (heard.name == "oscMessage", "what was sent to the panel's port arrives as oscMessage");
        check (heard.name == "oscMessage" && heard.payload.find ("address")->asString() == "/knob/1", "  with its address");
        f.sent.clear();

        f.yesNo.push_back (true);
        f.send ("oscCommand", cv::parse (R"({"requestId":10,"op":"listen","port":)" + ps + R"(,"network":true,"panel":"gaia"})"));
        f.take();
        check (f.questions.size() == 1 && f.questions[0].find ("from your network") != std::string::npos, "the network is asked about");
        f.send ("oscCommand", cv::parse (R"({"requestId":11,"op":"status"})"));
        auto status = f.take();
        check (status.payload.find ("answer")->find ("network")->asBool(), "  and a yes listens on the network");
        check (cb::readFile (root / "osc" / "osc-grants.json").value_or ("").find ("gaia|listen") != std::string::npos,
               "  and the yes is kept beside the settings");
    }

    // ce.file: a file comes only from the dialog, and the page gets an id for it, never the path.
    // Script modules: installed, listed and removed in the data folder.
    {
        Fixture f (root / "cefile");
        fs::create_directories (root / "cefile");
        const auto syx = root / "cefile" / "dump.syx";
        cb::writeFileAtomically (syx, std::string ("\xF0\x41\xF7", 3));
        f.answers.push_back ({ syx });
        f.send ("scriptFile", cv::parse (R"({"requestId":"r1","op":"open","types":["syx"]})"));
        auto opened = f.take();
        auto* files = opened.payload.find ("files");
        check (opened.name == "scriptFileResult" && opened.payload.find ("requestId")->asString() == "r1", "ce.file answers under its requestId");
        check (files != nullptr && files->asArray().size() == 1 && files->asArray()[0].find ("data")->asString() == "8EH3",
               "  the file chosen in the dialog, its bytes as base64");
        // The path as it would appear inside the JSON the page gets: Windows' backslashes escaped.
        const auto rootInJson = cv::write (cv::Value (cb::utf8FromPath (root)));
        check (files != nullptr && cv::write (opened.payload).find (rootInJson.substr (1, rootInJson.size() - 2)) == std::string::npos,
               "  and never its path");
        const auto id = files != nullptr ? files->asArray()[0].find ("id")->asString() : std::string();
        f.send ("scriptFile", cv::Value (cv::Object { { "requestId", "r2" }, { "op", "write" }, { "id", id }, { "data", "AA==" } }));
        check (! f.take().payload.find ("ok")->asBool(), "  a file opened without writable is not written");
        f.send ("scriptFile", cv::parse (R"({"requestId":"r3","op":"read","id":"0123456789abcdef0123456789abcdef"})"));
        check (! f.take().payload.find ("ok")->asBool(), "  an id it never gave is refused");

        f.send ("installScriptModule", cv::parse (R"({"manifest":{"id":"ext.demo","name":"Demo"}})"));
        auto listed = f.take();
        auto* modules = listed.payload.find ("modules");
        check (listed.name == "scriptModulesListed" && modules && modules->asArray().size() == 1
                   && modules->asArray()[0].find ("manifest")->find ("name")->asString() == "Demo", "a module installs and is listed");
        f.send ("removeScriptModule", cv::parse (R"({"id":"ext.demo"})"));
        check (f.take().payload.find ("modules")->asArray().empty(), "  and removed");
    }

    // MIDI and device profiles through the test MIDI system: the service answers the page.
    {
        Fixture f (root / "devices", true);
        f.send ("listMidiInputs", cv::Value (cv::Object {}));
        f.session->poll();
        bool listed = false;
        for (auto& e : f.sent) if (e.name.find ("idi") != std::string::npos) listed = true;
        check (listed, "the device service answers listMidiInputs");
    }

    // The toolchain status runs languages.mjs as a child process and answers with what it printed;
    // without node or the script, it says so at once.
    {
        Fixture f (root / "toolchains");
        f.send ("toolchainStatus", cv::Value (cv::Object {}));
        bool answered = false;
        for (int i = 0; i < 3000 && ! answered; ++i)
        {
            f.session->poll();
            for (auto& e : f.sent) if (e.name == "toolchainStatus") answered = true;
            if (! answered) std::this_thread::sleep_for (std::chrono::milliseconds (10));
        }
        check (answered, "toolchainStatus answers");
    }

    // An installed CONspire (templates/ and tools/scripts/export-panel-template.mjs beside it)
    // exports from the templates, and buildComplete carries the path EXPORT-RESULT named.
    if (! cb::findOnPath ("node").empty())
    {
        const auto install = cb::programFolder();
        std::error_code e;
        const bool hadTemplates = fs::exists (install / "templates", e), hadTools = fs::exists (install / "tools", e);
        fs::create_directories (install / "templates", e);
        fs::create_directories (install / "tools" / "scripts", e);
        cb::writeFileAtomically (install / "tools" / "scripts" / "export-panel-template.mjs",
            "const a = process.argv.slice(2);\n"
            "const t = a[a.indexOf('--templates') + 1], o = a[a.indexOf('--out') + 1];\n"
            "console.log('templates ' + t);\n"
            "console.log('EXPORT-RESULT ' + JSON.stringify({ ok: true, outDir: o, clap: o + '/Panel.clap' }));\n");
        Fixture f (root / "export");
        f.send ("buildVst3", cv::Value (cv::Object { { "data", "{}" }, { "guid", "0123456789abcdef0123456789abcdef" }, { "productName", "Probe" } }));
        cv::Value done;
        bool sawTemplates = false;
        for (int i = 0; i < 3000 && done.isNull(); ++i)
        {
            f.session->poll();
            for (auto& ev : f.sent)
            {
                if (ev.name == "buildComplete") done = ev.payload;
                if (ev.name == "buildProgress" && cv::write (ev.payload).find ("templates ") != std::string::npos) sawTemplates = true;
            }
            if (done.isNull()) std::this_thread::sleep_for (std::chrono::milliseconds (10));
        }
        check (! done.isNull() && done.find ("ok") != nullptr && done.find ("ok")->asBool(), "an installed export completes");
        check (sawTemplates, "it ran the template exporter with --templates");
        const auto* path = done.isNull() ? nullptr : done.find ("path");
        check (path != nullptr && path->isString() && path->asString().find ("Panel.clap") != std::string::npos, "buildComplete names the exported plug-in");
        if (! hadTools) fs::remove_all (install / "tools", e);
        if (! hadTemplates) fs::remove_all (install / "templates", e);
    }

    // Quitting asks the page; silence quits, "asking" waits, "stay" stays, "quit" quits.
    {
        Fixture f (root / "quit");
        f.session->requestQuit();
        check (f.take().name == "quitRequested", "page asked");
        f.scheduled.front()();
        check (f.quits == 0 && f.questions.size() == 1, "no answer: the person is asked, and waiting is not a quit");
        f.session->requestQuit();
        check (f.take().name == "quitRequested", "the close button asks the page afresh");
        f.yesNo.push_back (true);
        f.scheduled.back()();
        check (f.quits == 1, "no answer again, and the person says quit");

        Fixture g (root / "quit2");
        g.session->requestQuit();
        g.take();
        g.send ("quitAnswer", cv::Value (cv::Object { { "answer", "asking" } }));
        g.scheduled.front()();
        check (g.quits == 0, "asking stops the clock");
        g.send ("quitAnswer", cv::Value (cv::Object { { "answer", "stay" } }));
        check (g.quits == 0, "stay stays");
        g.session->requestQuit();
        g.take();
        g.send ("quitAnswer", cv::Value (cv::Object { { "answer", "quit" } }));
        check (g.quits == 1, "quit quits");
    }

    // The licence: a build with no key is Pro and stamps exports so; with a key it is Free until a
    // Pro code is installed, and then stamps the code's order number.
    {
        std::vector<Sent> out;
        conspire::Bridge b { [&] (const std::string& text) { out.push_back (decode (text)); } };
        b.pageReady();
        conspire::Licence open (b, root / "licence-none", {});
        check (! open.required() && open.pro() && open.exportStamp().find ("edition")->asString() == "pro"
                   && open.exportStamp().find ("order") == nullptr,
               "licence: a build with no key is Pro, and stamps no order");

        const auto keys = cl::generateKeyPair (1024);
        conspire::Bridge b2 { [&] (const std::string& text) { out.push_back (decode (text)); } };
        b2.pageReady();
        conspire::Licence keyed (b2, root / "licence", keys.publicKey);
        check (keyed.required() && ! keyed.pro() && keyed.exportStamp().find ("edition")->asString() == "free",
               "licence: with a key and no code, Free");

        cl::LicenceDocument d;
        d.productId = conspire::conspireProductId;
        d.licensee = "A Customer";
        d.orderId = "ORD-7";
        d.edition = cl::Edition::pro;
        d.issuedAt = "2026-12-29T00:00:00.000Z";
        out.clear();
        b2.receive ("installLicence", cv::write (cv::Value (cv::Object { { "code", cl::issueCode (d, keys.privateKey) } })));
        check (! out.empty() && out.back().name == "licenceStatus" && out.back().payload.find ("edition")->asString() == "pro"
                   && out.back().payload.find ("error") == nullptr,
               "licence: a Pro code installs");
        check (keyed.pro() && keyed.exportStamp().find ("order")->asString() == "ORD-7", "licence: Pro exports carry the order number");

        d.productId = "another-product";
        out.clear();
        b2.receive ("installLicence", cv::write (cv::Value (cv::Object { { "code", cl::issueCode (d, keys.privateKey) } })));
        check (! out.empty() && out.back().payload.find ("error") != nullptr && keyed.pro(),
               "licence: a code for another product is refused, and the good one stays");

        out.clear();
        b2.receive ("removeLicence", "{}");
        check (! keyed.pro() && ! out.empty() && out.back().payload.find ("edition")->asString() == "free",
               "licence: removed, Free again");
    }

    fs::remove_all (root);
    std::printf ("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
