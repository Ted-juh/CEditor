// InformantTests.cpp — INFOrmant's unit tests: the message queue, its JSON, the settings file,
// the words shown when a port cannot be opened, and MidiInputs and MidiOutputs where no MIDI
// system works.
// No framework: each check prints what it expected, and the program returns the failure count.

#include "MessageQueue.h"
#include "MidiInputs.h"
#include "MidiOutputs.h"
#include "PageDelivery.h"
#include "PortSelection.h"
#include "Settings.h"
#include "Stash.h"

#include "Json.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <thread>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>
#include <optional>
#include <span>

using namespace informant;
namespace fs = std::filesystem;

static int failures = 0, checks = 0;

#define CHECK(condition) \
    do { ++checks; if (! (condition)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition); } } while (false)

static std::string contents (const fs::path& file)
{
    std::ifstream in (file, std::ios::binary);
    return { std::istreambuf_iterator<char> (in), {} };
}

static fs::path freshFolder (const char* name)
{
    std::random_device random;
    auto folder = fs::temp_directory_path() / ("informant-tests-" + std::to_string (random())) / name;
    fs::create_directories (folder);
    return folder;
}

static void push (MessageQueue& q, int port, std::vector<uint8_t> bytes)
{
    q.push (port, std::span<const uint8_t> (bytes.data(), bytes.size()));
}

static void queueFiltersClockAndSensingUntilAsked()
{
    MessageQueue q;
    push (q, 1, { 0xF8 });
    push (q, 1, { 0xFE });
    push (q, 1, { 0x90, 0x3C, 0x64 });
    auto batch = q.takeBatch();
    CHECK (batch.messages.size() == 1);
    CHECK (batch.messages[0].bytes == std::vector<uint8_t> ({ 0x90, 0x3C, 0x64 }));

    q.setShowClock (true);
    push (q, 1, { 0xF8 });
    push (q, 1, { 0xFE });
    CHECK (q.takeBatch().messages.size() == 1);

    q.setShowActiveSensing (true);
    push (q, 1, { 0xFE });
    CHECK (q.takeBatch().messages.size() == 1);

    // Only the one-byte real-time message is filtered, not a SysEx that happens to contain F8.
    q.setShowClock (false);
    push (q, 2, { 0xF0, 0x41, 0xF8, 0xF7 });
    CHECK (q.takeBatch().messages.size() == 1);

    push (q, 2, {});
    CHECK (q.takeBatch().empty());
}

static void queueCapsAndCountsDrops()
{
    MessageQueue q;
    for (std::size_t i = 0; i < MessageQueue::maxWaiting + 5; ++i)
        push (q, 1, { 0xB0, 1, static_cast<uint8_t> (i & 0x7F) });

    auto batch = q.takeBatch();
    CHECK (batch.messages.size() == MessageQueue::maxWaiting);
    CHECK (batch.dropped == 5);

    auto next = q.takeBatch();
    CHECK (next.empty());   // the count starts again
}

static void queueKeepsTheStartOfALongSysEx()
{
    MessageQueue q;
    std::vector<uint8_t> dump (5000, 0x11);
    dump.front() = 0xF0;
    dump.back() = 0xF7;
    push (q, 3, dump);

    auto batch = q.takeBatch();
    CHECK (batch.messages.size() == 1);
    CHECK (batch.messages[0].bytes.size() == MessageQueue::maxBytesKept);
    CHECK (batch.messages[0].totalBytes == 5000);
    CHECK (batch.messages[0].portId == 3);
}

static void stashRoundTrip()
{
    MessageQueue queue;
    const auto root = freshFolder ("stash");
    auto call = [&] (const std::string& command, const std::string& args)
    {
        return handleStash (command, cv::parse (args), root, queue).value();
    };
    CHECK (! handleStash ("send", {}, root, queue).has_value());
    CHECK (json::member (call ("stashList", "{}"), "names").asArray().empty());
    CHECK (! fs::exists (root / "Stash"));
    const auto patch = root / "Stash/Bass 1.syx";
    CHECK (json::flag (call ("stashSave", R"({"name":"Bass 1","bytes":[240,65,0,127,247]})"), "ok"));
    CHECK (json::member (call ("stashSave", R"({"name":"Bass 1","bytes":[240,2,247]})"), "error").isString());
    CHECK (contents (patch) == std::string ("\xf0\x41\x00\x7f\xf7", 5));
    CHECK (json::member (call ("stashList", "{}"), "names").asArray().at (0) == cv::Value ("Bass 1"));
    for (auto bad : { "../bad", "CON", "x.syx", "x/y", "Nul", "lpt1", " ", "x:" })
        CHECK (json::member (call ("stashSave", std::string (R"({"bytes":[240,1,247],"name":")") + bad + "\"}"), "error").isString());
    for (auto bad : { "[240,1]", "[1,2,247]", "[240,128,247]", "[240,1.5,247]", "[240,256,247]", "[]" })
        CHECK (json::member (call ("stashSave", std::string (R"({"name":"Bad","bytes":)") + bad + "}"), "error").isString());
    CHECK (json::flag (call ("stashDelete", R"({"name":"Bass 1"})"), "ok"));
    CHECK (! fs::exists (patch));
    CHECK (json::member (call ("stashRead", R"({"name":"Bass 1"})"), "error").isString());
   #if ! defined(_WIN32)
    std::ofstream (root / "outside") << "keep";
    fs::create_symlink (root / "outside", patch);
    CHECK (json::member (call ("stashDelete", R"({"name":"Bass 1"})"), "error").isString());
    CHECK (json::member (call ("stashSave", R"({"name":"Bass 1","bytes":[240,1,247]})"), "error").isString());
    CHECK (contents (root / "outside") == "keep");
    fs::remove (patch);
   #endif
    std::ofstream (patch) << "incomplete";
    CHECK (json::member (call ("stashRead", R"({"name":"Bass 1"})"), "error").isString());

    std::vector<uint8_t> dump (5000, 0x12);
    dump[0] = 0xf0;
    dump.back() = 0xf7;
    auto owned = dump;
    queue.push (3, std::move (owned));
    auto batch = queue.takeBatch();
    CHECK (MessageQueue::toJSON (batch).find ("\"capture\":1") != std::string::npos);
    CHECK (json::flag (call ("stashSave", R"({"name":"Pad","capture":1})"), "ok"));
    const auto read = call ("stashRead", R"({"name":"Pad"})");
    const auto& bytes = json::member (read, "bytes").asArray();
    CHECK (bytes.size() == dump.size());
    bool equal = bytes.size() == dump.size();
    for (std::size_t i = 0; equal && i < bytes.size(); ++i)
        equal = json::whole (bytes[i], -1) == dump[i];
    CHECK (equal);
    std::vector<uint8_t> sent;
    const auto send = [&] (std::span<const uint8_t> b)
    {
        sent.assign (b.begin(), b.end());
        return std::string();
    };
    auto pad = cv::parse (R"({"name":"Pad"})");
    auto queued = handleStash ("stashSend", pad, root, queue, send).value();
    CHECK (json::flag (queued, "ok") && queued.find ("bytes") == nullptr);
    CHECK (sent == dump);
    auto failed = handleStash ("stashSend", pad, root, queue, [] (auto) { return "Output closed"; }).value();
    CHECK (json::text (failed, "error") == "Output closed");
    sent.clear();
    auto broken = cv::parse (R"({"name":"Bass 1"})");
    CHECK (json::member (handleStash ("stashSend", broken, root, queue, send).value(), "error").isString());
    CHECK (sent.empty());
    for (int n = 0; n < 128; ++n) push (queue, 3, dump);
    CHECK (json::member (call ("stashSave", R"({"name":"Stale","capture":1})"), "error").isString());
    CHECK (! fs::exists (root / "Stash/Stale.syx"));
    fs::remove_all (root.parent_path());
}

static void batchJSONIsWhatThePageReads()
{
    MessageQueue::Batch batch;
    batch.messages.push_back ({ 7, 12.34, { 0x90, 0x3C, 0x0A }, 3 });
    batch.messages.push_back ({ 2, 1000.0, { 0xF0, 0x7E, 0xF7 }, 9000 });
    batch.dropped = 4;

    auto text = MessageQueue::toJSON (batch);
    CHECK (text == "{\"messages\":[{\"port\":7,\"t\":12.3,\"hex\":\"90 3C 0A\",\"length\":3},"
                   "{\"port\":2,\"t\":1000.0,\"hex\":\"F0 7E F7\",\"length\":9000}],\"dropped\":4}");

    auto parsed = cv::parse (text);
    CHECK (json::member (parsed, "messages").asArray().size() == 2);
    CHECK (json::whole (parsed, "dropped", 0) == 4);
    // A number outside int64's range, or at its open upper end, gives the fallback, not an undefined cast.
    CHECK (json::whole (cv::parse ("1e100"), -1) == -1);
    CHECK (json::whole (cv::parse ("-1e100"), -1) == -1);
    CHECK (json::whole (cv::parse ("9223372036854775808.0"), -1) == -1);
    CHECK (json::whole (cv::parse ("-9223372036854775808.0"), -1) == INT64_MIN);
    CHECK (json::whole (cv::parse ("42.75"), -1) == 42);

    CHECK (MessageQueue::toJSON ({}) == "{\"messages\":[],\"dropped\":0}");
}

static void queueTimesGoForward()
{
    MessageQueue q;
    push (q, 1, { 0x80, 1, 0 });
    push (q, 1, { 0x80, 2, 0 });
    auto batch = q.takeBatch();
    CHECK (batch.messages.size() == 2);
    CHECK (batch.messages[0].millis >= 0.0);
    CHECK (batch.messages[1].millis >= batch.messages[0].millis);
}

static void settingsSurviveARoundTrip()
{
    Settings s;
    s.api = "alsa_seq";
    s.openInputs = { { "Fantom-6 MIDI 1", "Fantom-6:Fantom-6 MIDI 1 24:0", "Fantom-6" },
                     { "Synthé « Ü » 音", "port:0", "" } };   // not ASCII: the name must come back as written
    s.showClock = true;
    s.windowWidth = 1200;
    s.windowHeight = 700;

    auto back = settingsFromJSON (settingsToJSON (s));
    CHECK (back.api == "alsa_seq");
    CHECK (back.openInputs.size() == 2);
    CHECK (back.openInputs[1].displayName == "Synthé « Ü » 音");
    CHECK (back.openInputs[0].portName == "Fantom-6:Fantom-6 MIDI 1 24:0");
    CHECK (back.openInputs[0].deviceName == "Fantom-6");
    CHECK (back.openInputs[1].deviceName.empty());
    CHECK (back.showClock);
    CHECK (! back.showActiveSensing);
    CHECK (back.windowWidth == 1200 && back.windowHeight == 700);
}

static void theOutputAndThruSurviveARoundTrip()
{
    Settings s;
    s.hasOutput = true;
    s.output = { "Synthé Out", "Synthé:out 20:0", "Synthé" };
    s.thruInputs = { { "loopMIDI Port", "loopMIDI Port", "" } };
    auto back = settingsFromJSON (settingsToJSON (s));
    CHECK (back.hasOutput && back.output == s.output);
    CHECK (back.thruInputs.size() == 1 && back.thruInputs[0] == s.thruInputs[0]);

    // No output chosen: none comes back, and an older file without these keys reads as before.
    auto none = settingsFromJSON (settingsToJSON (Settings()));
    CHECK (! none.hasOutput && none.thruInputs.empty());
    auto old = settingsFromJSON (R"({"api":"alsa_seq","openInputs":[]})");
    CHECK (! old.hasOutput && old.thruInputs.empty());
}

static void midiOutputsNeverThrowWhateverTheSystem()
{
    // As for the inputs: no MIDI system may be here. Sending with nothing chosen, or with a chosen
    // output that is not here, says why in plain words; thru with no output does nothing.
    MidiOutputs outputs ({});
    const std::vector<uint8_t> note { 0x90, 0x3C, 0x64 };
    CHECK (outputs.send (note) == MidiOutputs::describeNothingChosen());
    CHECK (! outputs.send ({}).empty());

    MessageQueue q;
    MidiInputs inputs (q, {});
    for (auto& api : inputs.availableApis())
    {
        outputs.setApi (api.name);
        PortName absent { "INFOrmant test output that is not here", "nowhere:0" };
        CHECK (outputs.choose (absent).empty());
        CHECK (outputs.getChosen() == absent);
        bool listed = false;
        for (auto& o : outputs.ports())
            if (o.displayName == absent.displayName)
                listed = o.chosen && ! o.present && ! o.open;
        CHECK (listed);
        CHECK (outputs.send (note) == MidiOutputs::describeNotOpen (absent.displayName));

        outputs.setThruInputs ({ 1 });
        outputs.forward (1, note);
        CHECK (outputs.thruCounts().sent == 0 && outputs.thruCounts().failed == 0);

        CHECK (outputs.choose (std::nullopt).empty());
        CHECK (! outputs.getChosen());
    }
}

static void thruNeverWaitsForASlowOutput()
{
    // The output hangs on the first message, as a driver might (WinMM's midiOutLongMsg waits for a
    // long SysEx to go out). The input's callback must not wait with it; a full queue drops and
    // counts; picking another output drops what was queued for this one, and nothing of it is sent.
    using namespace std::chrono_literals;
    std::mutex m;
    std::condition_variable cv;
    bool release = false;
    std::vector<std::vector<uint8_t>> sunk;
    std::atomic<bool> blocked { false };

    MidiOutputs outputs ({});
    outputs.openForTests ([&] (std::span<const uint8_t> b)
    {
        std::unique_lock g (m);
        sunk.emplace_back (b.begin(), b.end());
        blocked = true;
        cv.wait (g, [&] { return release; });
        return std::string();
    });
    outputs.setThruInputs ({ 1 });

    const std::vector<uint8_t> first { 0x90, 0x3C, 0x64 }, later { 0x80, 0x3C, 0x00 };
    outputs.forward (2, first);   // not marked for thru: nothing
    outputs.forward (1, first);
    for (int i = 0; i < 200 && ! blocked; ++i)
        std::this_thread::sleep_for (5ms);
    CHECK (blocked.load());

    // From another thread, as an input's callback: it returns at once, however many arrive.
    auto started = std::chrono::steady_clock::now();
    std::thread input ([&]
    {
        for (std::size_t i = 0; i < MidiOutputs::queueMessages + 10; ++i)
            outputs.forward (1, later);
    });
    input.join();
    CHECK (std::chrono::steady_clock::now() - started < 2s);
    CHECK (outputs.thruCounts().dropped == 10);

    // The person picks no output while the driver is stuck: it waits for the message in flight,
    // then nothing queued for the old output is sent.
    std::thread change ([&] { outputs.choose (std::nullopt); });
    std::this_thread::sleep_for (50ms);
    {
        std::lock_guard g (m);
        release = true;
    }
    cv.notify_all();
    change.join();
    std::this_thread::sleep_for (100ms);
    {
        std::lock_guard g (m);
        CHECK (sunk.size() == 1 && sunk[0] == first);
    }
    outputs.forward (1, later);   // no output: dropped quietly, not counted as full
    CHECK (outputs.thruCounts().dropped == 10);
    CHECK (outputs.send (later) == MidiOutputs::describeNothingChosen());
}

static void aMessageTakenForOneOutputNeverReachesTheNext()
{
    // Codex's case: the sender has taken a SysEx for output A off the queue and is held up before
    // it takes the output; meanwhile the person picks output B. When the sender goes on, the SysEx
    // must not go to B. Only what was passed on after the change does.
    using namespace std::chrono_literals;
    std::mutex m;
    std::condition_variable cv;
    bool paused = false, resume = false;
    std::vector<std::string> sentTo;

    MidiOutputs outputs ({});
    int pauses = 0;
    outputs.pauseAfterTakeForTests ([&]
    {
        if (pauses++ != 0)
            return;
        std::unique_lock g (m);
        paused = true;
        cv.notify_all();
        cv.wait (g, [&] { return resume; });
    });
    auto sinkNamed = [&] (std::string name)
    {
        return [&, name] (std::span<const uint8_t> b)
        {
            std::lock_guard g (m);
            sentTo.push_back (name + ":" + std::to_string (b[1]));
            return std::string();
        };
    };

    outputs.openForTests (sinkNamed ("A"));
    outputs.setThruInputs ({ 1 });
    const std::vector<uint8_t> forA { 0xF0, 0x0A, 0xF7 }, marker { 0x90, 0x0B, 0x40 };
    outputs.forward (1, forA);
    {
        std::unique_lock g (m);
        CHECK (cv.wait_for (g, 2s, [&] { return paused; }));
    }

    outputs.openForTests (sinkNamed ("B"));   // the output changes while the sender is held up
    outputs.forward (1, marker);
    {
        std::lock_guard g (m);
        resume = true;
    }
    cv.notify_all();

    for (int i = 0; i < 200; ++i)
    {
        {
            std::lock_guard g (m);
            if (! sentTo.empty())
                break;
        }
        std::this_thread::sleep_for (5ms);
    }
    std::this_thread::sleep_for (50ms);
    std::lock_guard g (m);
    CHECK (sentTo == std::vector<std::string> ({ "B:11" }));
}

static void testNoteStaysOnItsOutput()
{
    using namespace std::chrono_literals;
    std::mutex lock;
    std::condition_variable changed;
    std::vector<std::vector<uint8_t>> a, b;
    std::vector<std::string> answers;
    auto record = [&] (auto& messages)
    {
        return [&] (std::span<const uint8_t> bytes)
        {
            std::lock_guard guard (lock);
            messages.emplace_back (bytes.begin(), bytes.end());
            changed.notify_all();
            return std::string();
        };
    };
    auto done = [&] (std::string error, MidiOutputs::SendTime)
    {
        std::lock_guard guard (lock);
        answers.push_back (error);
        changed.notify_all();
    };
    const std::vector<std::vector<uint8_t>> pair { { 0x90, 60, 100 }, { 0x80, 60, 0 } };
    MidiOutputs outputs ({});
    outputs.openForTests (record (a));
    CHECK (outputs.testNote (done).empty());
    {
        std::unique_lock guard (lock);
        CHECK (changed.wait_for (guard, 2s, [&] { return ! a.empty(); }));
    }
    outputs.openForTests (record (b));
    {
        std::lock_guard guard (lock);
        CHECK (a == pair && b.empty());
        CHECK (answers.size() == 1 && answers.front().empty());
    }
    // The previous deadline must not release a second note early on the new output.
    auto start = std::chrono::steady_clock::now();
    CHECK (outputs.testNote (done).empty());
    {
        std::unique_lock guard (lock);
        CHECK (changed.wait_for (guard, 2s, [&] { return answers.size() == 2; }));
        CHECK (std::chrono::steady_clock::now() - start >= 300ms);
        CHECK (a == pair && b == pair && answers.size() == 2 && answers.back().empty());
    }
    outputs.openForTests ([] (std::span<const uint8_t>) { return std::string ("refused"); });
    CHECK (outputs.testNote (done).empty());
    std::unique_lock guard (lock);
    CHECK (changed.wait_for (guard, 2s, [&] { return answers.size() == 3; }));
    CHECK (! answers.empty() && answers.back().find ("refused") != std::string::npos);
}

static void aSendFromThePageNeverWaitsForTheDriver()
{
    // A Stash patch over a 5-pin cable takes seconds; the window must not wait. send() returns at
    // once, the answer comes by pageSendDone, a refusal is said, a message still queued when the
    // output changes is answered as not sent, and a page that sends too much is told to wait.
    using namespace std::chrono_literals;
    std::mutex m;
    std::condition_variable cv;
    bool release = false, blocked = false;
    std::vector<std::string> answers;

    MidiOutputs outputs ({}, [&] (std::string error)
    {
        std::lock_guard g (m);
        answers.push_back (error);
        cv.notify_all();
    });
    outputs.openForTests ([&] (std::span<const uint8_t> b)
    {
        std::unique_lock g (m);
        blocked = true;
        cv.notify_all();
        cv.wait (g, [&] { return release; });
        return b[1] == 0x7F ? std::string ("refused") : std::string();
    });

    const std::vector<uint8_t> patch (100 * 1024, 0x10), refused { 0xF0, 0x7F, 0xF7 };
    auto started = std::chrono::steady_clock::now();
    CHECK (outputs.send (patch).empty());
    MidiOutputs::SendTime sentAt {};
    auto tracked = [&] (std::string error, MidiOutputs::SendTime when)
    {
        std::lock_guard g (m);
        sentAt = when;
        answers.push_back ("tracked: " + error);
        cv.notify_all();
    };
    CHECK (outputs.send (refused, tracked).empty());
    {
        std::unique_lock g (m);
        CHECK (cv.wait_for (g, 2s, [&] { return blocked; }));
    }
    CHECK (std::chrono::steady_clock::now() - started < 1s);

    // Too much waiting: refused at once, with words for the page.
    const std::vector<uint8_t> huge (MidiOutputs::pageQueueBytes, 0x10);
    CHECK (outputs.send (huge) == MidiOutputs::describeStillSending());
    const auto beforeRelease = std::chrono::steady_clock::now();

    {
        std::lock_guard g (m);
        release = true;
    }
    cv.notify_all();
    {
        std::unique_lock g (m);
        CHECK (cv.wait_for (g, 2s, [&] { return answers.size() == 2; }));
        CHECK (sentAt >= beforeRelease);
        CHECK (answers.size() == 2 && answers[0].empty()
               && answers[1] == "tracked: The output did not take the message: refused");
    }

    // Queued, then the output goes before it is sent: answered, and not sent anywhere.
    {
        std::lock_guard g (m);
        release = false;
        blocked = false;
        answers.clear();
    }
    CHECK (outputs.send (patch).empty());
    {
        std::unique_lock g (m);
        CHECK (cv.wait_for (g, 2s, [&] { return blocked; }));
    }
    CHECK (outputs.send (patch, tracked).empty());   // waits behind the first
    std::thread change ([&] { outputs.choose (std::nullopt); });
    std::this_thread::sleep_for (50ms);
    {
        std::lock_guard g (m);
        release = true;
    }
    cv.notify_all();
    change.join();
    {
        std::unique_lock g (m);
        CHECK (cv.wait_for (g, 2s, [&] { return answers.size() == 2; }));
        CHECK (sentAt == MidiOutputs::SendTime {});
        CHECK (answers.size() == 2 && answers[0].empty()
               && answers[1] == "tracked: The output changed before the message went, so it was not sent.");
    }
}

static void thruPassesMessagesOnInOrder()
{
    using namespace std::chrono_literals;
    std::mutex m;
    std::vector<uint8_t> seen;
    MidiOutputs outputs ({});
    outputs.openForTests ([&] (std::span<const uint8_t> b)
    {
        std::lock_guard g (m);
        seen.push_back (b[1]);
        return b[1] == 99 ? std::string ("refused") : std::string();
    });
    outputs.setThruInputs ({ 3 });
    for (uint8_t n = 0; n < 100; ++n)
    {
        const std::vector<uint8_t> note { 0x90, n, 0x40 };
        outputs.forward (3, note);
    }
    for (int i = 0; i < 200 && outputs.thruCounts().sent + outputs.thruCounts().failed < 100; ++i)
        std::this_thread::sleep_for (5ms);
    CHECK (outputs.thruCounts().sent == 99 && outputs.thruCounts().failed == 1);
    std::lock_guard g (m);
    bool inOrder = seen.size() == 100;
    for (std::size_t i = 0; inOrder && i < seen.size(); ++i)
        inOrder = seen[i] == i;
    CHECK (inOrder);
}

static void settingsRefuseAWindowNoOneCouldUse()
{
    auto s = settingsFromJSON (R"({"window":{"width":20,"height":99999}})");
    CHECK (s.windowWidth == Settings().windowWidth);
    CHECK (s.windowHeight == Settings().windowHeight);

    auto t = settingsFromJSON (R"({"openInputs":[1,"two",{"displayName":"A"}],"showClock":"yes"})");
    CHECK (t.openInputs.size() == 1);
    CHECK (t.openInputs[0].displayName == "A");
    CHECK (! t.showClock);
}

static void profilesFollowThePort()
{
    auto folder = freshFolder ("profiles");
    PortName first { "Keys", "In", "A" }, second { "Keys", "In", "B" };
    Settings s;
    s.openInputs = { first, second };
    s.showClock = true;
    std::string text, problem;
    for (auto name : { "../x", "con.json", "LPT1.foo.json", "a\\b", "D:x", "a.", "a.tmp", "a " })
    {
        CHECK (! setPortProfile (folder, s, first, name, "{}").empty());
        CHECK (! readProfile (folder, name, text).empty());
    }
    CHECK (s.portProfiles.empty());
    CHECK (setPortProfile (folder, s, first, "keys.json", "{}").empty());
    CHECK (profileFor (s, second).empty());
    CHECK (setPortProfile (folder, s, second, "keys.json", "{}").empty());
    auto file = folder / "profiles" / "keys.json";
    CHECK (! fs::exists (folder / "profiles" / "keys.json.tmp"));
    CHECK (! setPortProfile (folder, s, second, "keys.json", "different").empty());
    CHECK (readProfile (folder, "keys.json", text).empty() && text == "{}");
    s = loadSettings (folder, problem);
    CHECK (problem.empty() && s.portProfiles.size() == 2);
    CHECK (profileFor (s, first) == "keys.json" && profileFor (s, second) == "keys.json");
    CHECK (setPortProfile (folder, s, first, "", "").empty());
    CHECK (profileFor (s, first).empty() && fs::exists (file));
    CHECK (setPortProfile (folder, s, second, "keys.json", "").empty());
    CHECK (! fs::exists (file));
    CHECK (loadSettings (folder, problem).portProfiles.empty());
    CHECK (setPortProfile (folder, s, first, "keys.json", "{}").empty());
    CHECK (setPortProfile (folder, s, second, "other.json", "{}").empty());
    fs::resize_file (file, 64 * 1024 * 1024 + 1);
    CHECK (! readProfile (folder, "keys.json", text).empty() && text.empty());
    fs::remove (file);
    auto restored = loadSettings (folder, problem);
    CHECK (problem.find ("keys.json") != std::string::npos);
    CHECK (profileFor (restored, first).empty() && profileFor (restored, second) == "other.json");
    CHECK (restored.openInputs == s.openInputs && restored.showClock);
    fs::remove_all (folder.parent_path());
}

static void settingsAreWrittenAndReadBack()
{
    auto folder = freshFolder ("save") / "Modus Operandi" / "INFOrmant";   // not there yet: save makes it

    Settings s;
    s.openInputs = { { "Port A", "a" } };
    CHECK (saveSettings (folder, s).empty());
    CHECK (fs::exists (folder / "settings.json"));
    CHECK (! fs::exists (folder / "settings.json.tmp"));

    s.openInputs.push_back ({ "Port B", "b" });
    CHECK (saveSettings (folder, s).empty());   // replaces the first

    std::string problem = "not cleared";
    auto back = loadSettings (folder, problem);
    CHECK (problem.empty());
    CHECK (back.openInputs.size() == 2);

    fs::remove_all (folder.parent_path().parent_path());
}

static void aBrokenSettingsFileIsSetAsideAndTheProgramStarts()
{
    auto folder = freshFolder ("broken");
    { std::ofstream (folder / "settings.json") << "{ \"api\": \"alsa_seq\", "; }

    std::string problem;
    auto s = loadSettings (folder, problem);
    CHECK (! problem.empty());
    CHECK (s.api.empty());
    CHECK (! fs::exists (folder / "settings.json"));
    CHECK (contents (folder / "settings.unreadable.json") == "{ \"api\": \"alsa_seq\", ");

    std::string none;
    auto missing = loadSettings (freshFolder ("missing"), none);
    CHECK (none.empty());
    CHECK (missing.openInputs.empty());

    fs::remove_all (folder.parent_path());
}

static void theDataFolderIsINFOrmantsOwn()
{
    auto folder = pathToUTF8 (defaultDataFolder());
    if (std::getenv ("INFORMANT_DATA_DIR") == nullptr)
    {
        CHECK (folder.find ("Modus Operandi") != std::string::npos);
        CHECK (folder.find ("INFOrmant") != std::string::npos);
        CHECK (folder.find ("CONspire") == std::string::npos);
    }
}

static void aPortInUseIsExplainedInPlainWords()
{
    auto windows = MidiInputs::describeOpenFailure ("winmm", "Fantom-6", "MMSYSERR_ALLOCATED");
    CHECK (windows.find ("Could not open \"Fantom-6\"") == 0);
    CHECK (windows.find ("Another program may be using it") != std::string::npos);
    CHECK (windows.find ("one program at a time") != std::string::npos);
    CHECK (windows.find ("Windows MIDI Services") != std::string::npos);
    CHECK (windows.find ("(MMSYSERR_ALLOCATED)") != std::string::npos);

    auto elsewhere = MidiInputs::describeOpenFailure ("alsa_seq", "Fantom-6", "");
    CHECK (elsewhere.find ("Windows") == std::string::npos);
    CHECK (elsewhere.find ("()") == std::string::npos);
}

static void aJackPortIsLabelledWithItsOwner()
{
    // JACK: the client is in the port's system name, and the saved client field is INFOrmant's own.
    CHECK (MidiInputs::labelFor ({ "out", "Sequencer:out", "INFOrmant" }) == "Sequencer: out");
    // ALSA: the client is apart; a port name that already holds it is left alone.
    CHECK (MidiInputs::labelFor ({ "out", "out", "Sequencer" }) == "Sequencer: out");
    CHECK (MidiInputs::labelFor ({ "Fantom-6 MIDI 1", "Fantom-6 MIDI 1", "Fantom-6" }) == "Fantom-6 MIDI 1");
    // WinMM: no client at all.
    CHECK (MidiInputs::labelFor ({ "loopMIDI Port", "loopMIDI Port", "" }) == "loopMIDI Port");
    CHECK (MidiInputs::labelFor ({ "", ":", "" }) == "");
}

// Two ALSA programs, each with an input called "out": the same port name and display name, told
// apart only by the client. And two identical synths, which share even that.
static const PortName sequencerOut { "out", "out", "Sequencer" };
static const PortName arpOut { "out", "out", "Arpeggiator" };
static const PortName fantom { "Fantom-6 MIDI 1", "Fantom-6 MIDI 1", "Fantom-6" };

static void aTickOpensThePortClickedNotANamesake()
{
    std::vector<LivePort> live { { "10", arpOut }, { "20", sequencerOut } };

    // The client tells them apart, with or without a handle.
    CHECK (choosePort (live, sequencerOut, "").port == &live[1]);
    CHECK (choosePort (live, arpOut, "").port == &live[0]);
    CHECK (identityOf (sequencerOut) != identityOf (arpOut));

    // Two identical synths: the handle the page sends picks the one clicked.
    std::vector<LivePort> twins { { "30", fantom }, { "31", fantom } };
    CHECK (choosePort (twins, fantom, "31").port == &twins[1]);
    CHECK (choosePort (twins, fantom, "30").port == &twins[0]);

    // No handle and two match: nothing is guessed.
    auto guess = choosePort (twins, fantom, "");
    CHECK (guess.port == nullptr && guess.ambiguous);

    // A stale click: 31 was clicked, but it has gone and only 30 is left. 30 is not opened instead.
    std::vector<LivePort> onlyThirty { { "30", fantom } };
    auto stale = choosePort (onlyThirty, fantom, "31");
    CHECK (stale.port == nullptr && ! stale.ambiguous);
    CHECK (choosePort (twins, fantom, "99").port == nullptr);

    // A handle that now belongs to a port with other names opens nothing, not its namesake.
    CHECK (choosePort (live, sequencerOut, "10").port == nullptr);
}

static void aRememberedInputIsNotGuessedAmongNamesakes()
{
    std::vector<LivePort> live { { "10", arpOut }, { "20", sequencerOut } };
    auto plan = planReconcile (live, { sequencerOut }, {});
    CHECK (plan.open.size() == 1 && plan.open[0]->handle == "20");
    CHECK (plan.ambiguous.empty() && plan.close.empty());

    std::vector<LivePort> twins { { "30", fantom }, { "31", fantom } };
    auto ambiguous = planReconcile (twins, { fantom }, {});
    CHECK (ambiguous.open.empty());
    CHECK (ambiguous.ambiguous.size() == 1 && ambiguous.ambiguous[0] == identityOf (fantom));

    // One of the twins was opened by a tick: it stays, and the other is not opened as well.
    auto oneOpen = planReconcile (twins, { fantom }, { { "31", identityOf (fantom) } });
    CHECK (oneOpen.open.empty() && oneOpen.close.empty() && oneOpen.ambiguous.empty());

    // 31 was picked and is unplugged; its twin 30 remains. 31 is closed, and 30 is not opened.
    std::vector<LivePort> oneLeft { { "30", fantom } };
    auto unplugged = planReconcile (oneLeft, { fantom }, { { "31", identityOf (fantom) } });
    CHECK (unplugged.close.size() == 1 && unplugged.close[0] == "31");
    CHECK (unplugged.open.empty());
    CHECK (unplugged.held.count (identityOf (fantom)) == 1);

    // The next scan, and the one after, still leave 30 shut.
    auto nextScan = planReconcile (oneLeft, { fantom }, {}, unplugged.held);
    CHECK (nextScan.open.empty() && nextScan.held.count (identityOf (fantom)) == 1);
    auto scanAfter = planReconcile (oneLeft, { fantom }, {}, nextScan.held);
    CHECK (scanAfter.open.empty());

    // 31 comes back beside 30: two again, so nothing is guessed, and it stays held.
    auto bothBack = planReconcile (twins, { fantom }, {}, scanAfter.held);
    CHECK (bothBack.open.empty() && bothBack.held.count (identityOf (fantom)) == 1);

    // Every port with those names gone: free again, and the first to come back alone is opened.
    auto allGone = planReconcile ({}, { fantom }, {}, bothBack.held);
    CHECK (allGone.held.empty());
    auto oneReturns = planReconcile (oneLeft, { fantom }, {}, allGone.held);
    CHECK (oneReturns.open.size() == 1 && oneReturns.open[0]->handle == "30");

    // A port with no namesake that is unplugged is not held: it reopens when it comes back.
    auto alone = planReconcile ({ { "10", arpOut } }, { sequencerOut }, { { "20", identityOf (sequencerOut) } });
    CHECK (alone.held.empty());
    auto back = planReconcile (live, { sequencerOut }, {}, alone.held);
    CHECK (back.open.size() == 1 && back.open[0]->handle == "20");

    // A handle reused by a port with other names is closed, and the wanted input waits.
    auto reused = planReconcile ({ { "20", arpOut } }, { sequencerOut }, { { "20", identityOf (sequencerOut) } });
    CHECK (reused.close.size() == 1 && reused.open.empty());

    // Unticked: closed.
    auto unwanted = planReconcile (live, {}, { { "20", identityOf (sequencerOut) } });
    CHECK (unwanted.close.size() == 1);
}

static void everyPortHasAHandleOfItsOwn()
{
    // JACK numbers every port 0 and names each "client:port"; ALSA twins differ by number.
    CHECK (handleFor (0, "Test Synth:MIDI Out") != handleFor (0, "Other Synth:MIDI Out"));
    CHECK (handleFor (30, "Fantom-6 MIDI 1") != handleFor (31, "Fantom-6 MIDI 1"));
    CHECK (handleFor (7, "loopMIDI Port") == handleFor (7, "loopMIDI Port"));
}

static void aTickedInputThatDidNotOpenIsTriedAgainOnEveryLook()
{
    // Another program held the port, so it did not open: nothing changes on the system when that
    // program lets go. "Look again" reconciles, and a wanted input with no port open is opened.
    std::vector<LivePort> live { { "20", sequencerOut } };
    for (int look = 0; look < 3; ++look)
    {
        auto plan = planReconcile (live, { sequencerOut }, {});
        CHECK (plan.open.size() == 1 && plan.open[0]->handle == "20");
    }
}

static void aNoteBeforeThePageListensIsKeptForIt()
{
    MessageQueue q;
    PageDelivery delivery (q);
    push (q, 1, { 0x90, 0x3C, 0x64 });   // played while the page is still loading

    CHECK (delivery.takeScript().empty());
    CHECK (delivery.takeScript().empty());   // a second tick of the timer takes nothing either

    delivery.pageConnected();
    auto script = delivery.takeScript();
    CHECK (script.find ("window.informantReceive(") == 0);
    CHECK (script.find ("\"hex\":\"90 3C 64\"") != std::string::npos);
    CHECK (script.find ("\"dropped\":0") != std::string::npos);
    CHECK (delivery.takeScript().empty());   // taken once
}

static void midiInputsNeverThrowWhateverTheSystem()
{
    // This runs where there may be no MIDI system at all (a container has no /dev/snd). Every
    // compiled-in system must either work or say why not, and a wanted port that is not present
    // must wait for it rather than fail.
    MessageQueue q;
    MidiInputs inputs (q, {});

    CHECK (! inputs.availableApis().empty());

    for (auto& api : inputs.availableApis())
    {
        auto problem = inputs.setApi (api.name);
        CHECK (problem == inputs.systemProblem());
        CHECK (inputs.currentApiName() == api.name);

        PortName absent { "INFOrmant test port that is not here", "nowhere:0" };
        CHECK (inputs.setPortWanted (absent, true).empty() || ! problem.empty());
        auto ports = inputs.ports();
        bool listed = false;
        for (auto& p : ports)
            if (p.displayName == absent.displayName)
                listed = p.wanted && ! p.present && ! p.open;
        CHECK (listed);

        inputs.setPortWanted (absent, false);
        CHECK (inputs.getWanted().empty());
    }

    // An unknown name means another system, not a crash, and the page is told.
    inputs.setApi ("no-such-midi-system");
    CHECK (! inputs.currentApiName().empty());
    CHECK (inputs.systemNote().find ("\"no-such-midi-system\" is not available") != std::string::npos);

    inputs.setApi (inputs.availableApis().front().name);
    CHECK (inputs.systemNote().find ("not available") == std::string::npos);
}

int main()
{
    queueFiltersClockAndSensingUntilAsked();
    queueCapsAndCountsDrops();
    queueKeepsTheStartOfALongSysEx();
    stashRoundTrip();
    batchJSONIsWhatThePageReads();
    queueTimesGoForward();
    settingsSurviveARoundTrip();
    theOutputAndThruSurviveARoundTrip();
    settingsRefuseAWindowNoOneCouldUse();
    profilesFollowThePort();
    settingsAreWrittenAndReadBack();
    aBrokenSettingsFileIsSetAsideAndTheProgramStarts();
    theDataFolderIsINFOrmantsOwn();
    aPortInUseIsExplainedInPlainWords();
    aJackPortIsLabelledWithItsOwner();
    aTickOpensThePortClickedNotANamesake();
    aRememberedInputIsNotGuessedAmongNamesakes();
    aNoteBeforeThePageListensIsKeptForIt();
    everyPortHasAHandleOfItsOwn();
    aTickedInputThatDidNotOpenIsTriedAgainOnEveryLook();
    midiInputsNeverThrowWhateverTheSystem();
    midiOutputsNeverThrowWhateverTheSystem();
    thruNeverWaitsForASlowOutput();
    thruPassesMessagesOnInOrder();
    aMessageTakenForOneOutputNeverReachesTheNext();
    testNoteStaysOnItsOutput();
    aSendFromThePageNeverWaitsForTheDriver();

    std::printf ("%d of %d checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
