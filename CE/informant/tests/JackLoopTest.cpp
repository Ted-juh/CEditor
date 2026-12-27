// JackLoopTest.cpp — MIDI through a real MIDI system, end to end, with no hardware.
//
// Starts a JACK server of its own on the dummy driver (no sound card needed), makes a JACK MIDI
// output port with libremidi, and has INFOrmant's MidiInputs find it, open it when ticked, and
// receive what is sent into its MessageQueue: a note, a controller, a SysEx, a clock (filtered),
// then a port that goes away and comes back and is reopened by itself. Then MIDI out: INFOrmant's
// MidiOutputs opens another program's JACK input, sends to it, and passes the synth on to it (thru).
//
// Linux only; built with INFORMANT_JACK=ON. Returns 77 (ctest: skipped) when jackd is not there.

#include "MessageQueue.h"
#include "MidiInputs.h"
#include "MidiOutputs.h"

#include <libremidi/libremidi.hpp>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <optional>
#include <thread>
#include <vector>

#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace informant;
using namespace std::chrono_literals;

static int failures = 0;

#define CHECK(condition) \
    do { if (! (condition)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition); } } while (false)

struct JackServer
{
    pid_t pid = -1;

    // A 21 ms cycle (1024 frames) and a 10 s client timeout: nothing here needs low latency, and with
    // every core busy a 5 ms cycle and JACK's default timeout made the server drop its clients (and the
    // test abort). The server dies with the test (PR_SET_PDEATHSIG), even when the test is killed or
    // aborts, so a failed run never leaves a server behind to trouble the next one.
    explicit JackServer (const std::string& name)
    {
        const pid_t parent = getpid();
        pid = fork();
        if (pid == 0)
        {
            if (prctl (PR_SET_PDEATHSIG, SIGTERM) != 0 || getppid() != parent)
                _exit (125);
            if (std::freopen ("/dev/null", "w", stdout) == nullptr || std::freopen ("/dev/null", "w", stderr) == nullptr)
                _exit (126);
            execlp ("jackd", "jackd", "--no-realtime", "-t", "10000", "-n", name.c_str(),
                    "-d", "dummy", "-r", "48000", "-p", "1024", (char*) nullptr);
            _exit (127);
        }
    }

    ~JackServer()
    {
        if (pid > 0)
        {
            kill (pid, SIGTERM);
            waitpid (pid, nullptr, 0);
        }
    }
};

static std::vector<ReceivedMessage> collect (MessageQueue& q, std::size_t atLeast, std::chrono::milliseconds within)
{
    std::vector<ReceivedMessage> all;
    auto until = std::chrono::steady_clock::now() + within;
    while (all.size() < atLeast && std::chrono::steady_clock::now() < until)
    {
        for (auto& m : q.takeBatch().messages)
            all.push_back (std::move (m));
        std::this_thread::sleep_for (10ms);
    }
    for (auto& m : q.takeBatch().messages)
        all.push_back (std::move (m));
    return all;
}

// A copy, not a pointer: the list it searches is usually a temporary (inputs.ports()).
static std::optional<PortState> find (const std::vector<PortState>& ports, const std::string& part)
{
    for (auto& p : ports)
        if (p.displayName.find (part) != std::string::npos || p.portName.find (part) != std::string::npos)
            return p;
    return std::nullopt;
}

int main()
{
    if (std::system ("command -v jackd > /dev/null 2>&1") != 0)
    {
        std::printf ("SKIP: jackd is not installed (apt-get install jackd2)\n");
        return 77;
    }

    const auto serverName = "informant-test-" + std::to_string (getpid());
    setenv ("JACK_DEFAULT_SERVER", serverName.c_str(), 1);
    setenv ("JACK_NO_START_SERVER", "1", 1);
    setenv ("JACK_NO_AUDIO_RESERVATION", "1", 1);

    JackServer server (serverName);

    // The sender: a JACK MIDI output, as a synth's port would be. Retried until the server is up.
    libremidi::output_configuration outConfig;
    std::unique_ptr<libremidi::midi_out> sender;
    for (int attempt = 0; attempt < 150 && ! sender; ++attempt)   // up to 15 s on a busy machine
    {
        std::this_thread::sleep_for (100ms);
        libremidi::jack_output_configuration jack;
        jack.client_name = "Test Synth";
        auto out = std::make_unique<libremidi::midi_out> (outConfig, jack);
        if (! out->open_virtual_port ("MIDI Out").is_set() && out->is_port_open())
            sender = std::move (out);
    }
    if (! sender)
    {
        std::printf ("FAIL: the JACK server did not start, or no port could be made on it\n");
        return 1;
    }

    MessageQueue queue;
    std::atomic<int> changes { 0 };
    std::atomic<MidiOutputs*> thruTo { nullptr };   // set once the output is made (MIDI thru, below)
    MidiInputs inputs (queue, [&] { ++changes; },
                       [&] (int id, std::span<const uint8_t> b) { if (auto* o = thruTo.load()) o->forward (id, b); });

    CHECK (inputs.setApi ("jack").empty());
    CHECK (inputs.currentApiName() == "jack");

    auto ports = inputs.ports();
    auto synth = find (ports, "Test Synth");
    CHECK (synth.has_value());
    if (! synth.has_value())
    {
        for (auto& p : ports) std::printf ("  listed: %s (%s)\n", p.displayName.c_str(), p.portName.c_str());
        return 1;
    }
    CHECK (synth->present && ! synth->open);

    const PortName synthName { synth->displayName, synth->portName, synth->deviceName };
    CHECK (! synth->handle.empty());
    CHECK (inputs.setPortWanted (synthName, true, synth->handle).empty());   // as the page ticks it
    synth = find (inputs.ports(), "Test Synth");
    CHECK (synth.has_value() && synth->open && synth->id > 0);
    const int id = synth ? synth->id : 0;

    // A JACK connection made a moment ago may not carry a message yet: one sent before it does is
    // lost, and how long that takes depends on the machine's load (a fixed 200 ms pause failed one
    // run in about twelve with every core busy). So rather than wait a fixed time, send a controller
    // (CC 127) until one arrives from the port, then let any stragglers in and drop them.
    auto inputCarries = [&] (libremidi::midi_out& from, int portId)
    {
        for (int i = 0; i < 100; ++i)
        {
            from.send_message (0xB0, 0x7F, 0x00);
            for (auto& m : collect (queue, 1, 100ms))
                if (m.portId == portId)
                {
                    collect (queue, 1000, 300ms);
                    return true;
                }
        }
        return false;
    };

    CHECK (inputCarries (*sender, id));
    sender->send_message (0x90, 0x3C, 0x64);
    sender->send_message (0xB0, 0x4A, 0x40);
    sender->send_message (std::vector<unsigned char> { 0xF0, 0x41, 0x10, 0x42, 0x12, 0xF7 });
    sender->send_message (0xF8);   // a clock: not shown unless asked
    sender->send_message (0x80, 0x3C, 0x00);

    auto received = collect (queue, 4, 3s);
    CHECK (received.size() == 4);
    if (received.size() == 4)
    {
        CHECK (received[0].bytes == std::vector<uint8_t> ({ 0x90, 0x3C, 0x64 }));
        CHECK (received[1].bytes == std::vector<uint8_t> ({ 0xB0, 0x4A, 0x40 }));
        CHECK (received[2].bytes == std::vector<uint8_t> ({ 0xF0, 0x41, 0x10, 0x42, 0x12, 0xF7 }));
        CHECK (received[3].bytes == std::vector<uint8_t> ({ 0x80, 0x3C, 0x00 }));
        CHECK (received[0].portId == id);
    }
    for (auto& m : received)
        std::printf ("  received from port %d: %zu bytes\n", m.portId, m.totalBytes);

    // Unticked: nothing more arrives.
    inputs.setPortWanted (synthName, false);
    sender->send_message (0x90, 0x40, 0x64);
    CHECK (collect (queue, 1, 500ms).empty());

    // Ticked again, then the synth goes away and comes back: it is reopened without a click.
    // This does what the app does: reconcile the moment the observer says something changed
    // (when the port may still be listed), and once more a little later (Main.cpp).
    auto waitForChange = [&] (int before)
    {
        for (int i = 0; i < 300 && changes.load() == before; ++i)
            std::this_thread::sleep_for (10ms);
        return changes.load() != before;
    };

    inputs.setPortWanted (synthName, true);
    int before = changes.load();
    sender.reset();
    CHECK (waitForChange (before));
    inputs.reconcile();
    std::this_thread::sleep_for (MidiInputs::settleMillis * 1ms);
    inputs.reconcile();
    synth = find (inputs.ports(), "Test Synth");
    CHECK (synth.has_value() && synth->wanted && ! synth->present && ! synth->open);

    before = changes.load();
    {
        libremidi::jack_output_configuration jack;
        jack.client_name = "Test Synth";
        sender = std::make_unique<libremidi::midi_out> (outConfig, jack);
        CHECK (! sender->open_virtual_port ("MIDI Out").is_set());
    }
    CHECK (waitForChange (before));
    inputs.reconcile();
    std::this_thread::sleep_for (MidiInputs::settleMillis * 1ms);
    inputs.reconcile();
    synth = find (inputs.ports(), "Test Synth");
    CHECK (synth.has_value() && synth->open);

    CHECK (synth.has_value() && inputCarries (*sender, synth->id));
    sender->send_message (0x90, 0x41, 0x50);
    auto after = collect (queue, 1, 3s);
    CHECK (after.size() == 1 && after[0].bytes == std::vector<uint8_t> ({ 0x90, 0x41, 0x50 }));

    // A second program with an output of the same name. JACK numbers every port 0 and names it
    // "client:port", so each must still be told apart, ticked and unticked on its own.
    std::unique_ptr<libremidi::midi_out> other;
    {
        libremidi::jack_output_configuration jack;
        jack.client_name = "Other Synth";
        other = std::make_unique<libremidi::midi_out> (outConfig, jack);
        CHECK (! other->open_virtual_port ("MIDI Out").is_set());
    }
    std::this_thread::sleep_for (MidiInputs::settleMillis * 1ms);
    inputs.reconcile();
    auto second = find (inputs.ports(), "Other Synth");
    synth = find (inputs.ports(), "Test Synth");
    CHECK (second.has_value() && synth.has_value());
    if (second && synth)
    {
        CHECK (second->handle != synth->handle);
        CHECK (inputs.setPortWanted ({ second->displayName, second->portName, second->deviceName }, true,
                                     second->handle).empty());
        second = find (inputs.ports(), "Other Synth");
        synth = find (inputs.ports(), "Test Synth");
        CHECK (second && second->open && synth && synth->open && second->id != synth->id);

        // Both, after the graph changed: Other Synth's connection is new, and Test Synth's was seen
        // to drop a message sent just after another port was opened (Codex, 1 run in 4).
        CHECK (inputCarries (*other, second->id));
        CHECK (inputCarries (*sender, synth->id));
        sender->send_message (0x90, 0x30, 0x01);
        other->send_message (0x90, 0x31, 0x02);
        auto both = collect (queue, 2, 3s);
        CHECK (both.size() == 2);
        if (both.size() != 2)
            for (auto& m : both)
                std::printf ("  both: from port %d (Test Synth %d, Other Synth %d), %zu bytes, note %d\n",
                             m.portId, synth->id, second->id, m.totalBytes, m.bytes.size() > 1 ? m.bytes[1] : -1);
        for (auto& m : both)
            CHECK (m.portId == (m.bytes[1] == 0x30 ? synth->id : second->id));

        // Unticking one leaves the other listening.
        inputs.setPortWanted ({ second->displayName, second->portName, second->deviceName }, false, second->handle);
        CHECK (! find (inputs.ports(), "Other Synth")->open && find (inputs.ports(), "Test Synth")->open);
        std::this_thread::sleep_for (200ms);
        other->send_message (0x90, 0x32, 0x03);
        sender->send_message (0x90, 0x33, 0x04);
        auto one = collect (queue, 2, 1s);   // waits the whole second: a second message would be wrong
        CHECK (one.size() == 1 && one[0].bytes[1] == 0x33 && one[0].portId == synth->id);
    }

    // MIDI out and thru. A second program with a JACK MIDI input, as a synth's or a DAW's would be.
    std::mutex heardLock;
    std::vector<std::vector<uint8_t>> heard;
    std::unique_ptr<libremidi::midi_in> receiver;
    {
        libremidi::input_configuration inConfig;
        inConfig.ignore_sysex = false;
        inConfig.on_message = [&] (libremidi::message&& m)
        {
            std::lock_guard g (heardLock);
            heard.emplace_back (m.bytes.begin(), m.bytes.end());
        };
        libremidi::jack_input_configuration jack;
        jack.client_name = "Test Receiver";
        receiver = std::make_unique<libremidi::midi_in> (inConfig, jack);
        CHECK (! receiver->open_virtual_port ("MIDI In").is_set());
    }
    auto heardWithin = [&] (std::size_t atLeast, std::chrono::milliseconds within)
    {
        auto until = std::chrono::steady_clock::now() + within;
        while (std::chrono::steady_clock::now() < until)
        {
            {
                std::lock_guard g (heardLock);
                if (heard.size() >= atLeast)
                    break;
            }
            std::this_thread::sleep_for (10ms);
        }
        std::lock_guard g (heardLock);
        auto copy = heard;
        heard.clear();
        return copy;
    };

    std::atomic<int> outputChanges { 0 };
    MidiOutputs outputs ([&] { ++outputChanges; });

    // The same for the output: until the receiver hears a probe, the connection is not there yet.
    // An output the observer has not seen come back is reconciled and tried again.
    auto outputCarries = [&]
    {
        const std::vector<uint8_t> probe { 0xB0, 0x7F, 0x00 };
        for (int i = 0; i < 100; ++i)
        {
            if (! outputs.send (probe).empty())
            {
                std::this_thread::sleep_for (100ms);
                outputs.reconcile();
                continue;
            }
            if (! heardWithin (1, 100ms).empty())
            {
                heardWithin (1000, 300ms);
                return true;
            }
        }
        return false;
    };
    CHECK (outputs.setApi ("jack").empty());
    std::optional<OutputState> target;
    for (auto& o : outputs.ports())
        if (o.displayName.find ("Test Receiver") != std::string::npos || o.portName.find ("Test Receiver") != std::string::npos)
            target = o;
    CHECK (target.has_value());
    if (target)
    {
        const PortName targetName { target->displayName, target->portName, target->deviceName };
        CHECK (outputs.choose (targetName, target->handle).empty());
        for (auto& o : outputs.ports())
            if (o.handle == target->handle)
                CHECK (o.chosen && o.open);
        CHECK (outputCarries());

        // Send: a note and a SysEx patch, as the page's Send does.
        const std::vector<uint8_t> note { 0x90, 0x45, 0x30 }, patch { 0xF0, 0x41, 0x10, 0x00, 0x11, 0xF7 };
        CHECK (outputs.send (note).empty());
        CHECK (outputs.send (patch).empty());
        auto got = heardWithin (2, 3s);
        CHECK (got.size() == 2 && got[0] == note && got[1] == patch);

        // Thru: the synth's input marked, its messages reach the receiver; unmarked, they do not.
        // INFOrmant's inputs and output side by side, both on JACK, as in the program.
        thruTo = &outputs;
        CHECK (inputs.systemProblem().empty());
        collect (queue, 100, 200ms);   // what came before
        auto from = find (inputs.ports(), "Test Synth");
        CHECK (from.has_value());
        if (from)
        {
            CHECK (from->open);
            outputs.setThruInputs ({ from->id });
            std::this_thread::sleep_for (200ms);
            sender->send_message (0xB0, 0x07, 0x64);
            sender->send_message (std::vector<unsigned char> { 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 });
            auto through = heardWithin (2, 3s);
            CHECK (through.size() == 2);
            if (through.size() != 2)
            {
                const auto c = outputs.thruCounts();
                std::printf ("  thru: %zu arrived; sent %llu, failed %llu, dropped %llu; input id %d\n", through.size(),
                             (unsigned long long) c.sent, (unsigned long long) c.failed, (unsigned long long) c.dropped, from->id);
                for (auto& b : through)
                    std::printf ("  thru: %zu bytes, first %02X\n", b.size(), b.empty() ? 0 : b[0]);
            }
            if (through.size() == 2)
            {
                CHECK (through[0] == std::vector<uint8_t> ({ 0xB0, 0x07, 0x64 }));
                CHECK (through[1] == std::vector<uint8_t> ({ 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 }));
            }
            CHECK (outputs.thruCounts().sent == 2 && outputs.thruCounts().failed == 0);
            CHECK (collect (queue, 2, 1s).size() == 2);   // and the monitor still shows them

            outputs.setThruInputs ({});
            sender->send_message (0xB0, 0x07, 0x10);
            CHECK (heardWithin (1, 500ms).empty());
        }

        // Switching the inputs' MIDI system with the output open: the output's own JACK client does
        // not stop the inputs' one (it did, when both were called "INFOrmant").
        CHECK (inputs.setApi ("jack").empty());
        CHECK (outputs.setApi ("jack").empty());
        CHECK (outputs.choose (targetName).empty());

        // The receiver goes away: the output says so; it comes back: reopened without a click.
        int before = outputChanges.load();
        receiver.reset();
        for (int i = 0; i < 300 && outputChanges.load() == before; ++i)
            std::this_thread::sleep_for (10ms);
        std::this_thread::sleep_for (MidiInputs::settleMillis * 1ms);
        outputs.reconcile();
        CHECK (outputs.send (note) == MidiOutputs::describeNotOpen (MidiInputs::labelFor (targetName)));
        {
            libremidi::input_configuration inConfig;
            inConfig.on_message = [&] (libremidi::message&& m)
            {
                std::lock_guard g (heardLock);
                heard.emplace_back (m.bytes.begin(), m.bytes.end());
            };
            libremidi::jack_input_configuration jack;
            jack.client_name = "Test Receiver";
            receiver = std::make_unique<libremidi::midi_in> (inConfig, jack);
            CHECK (! receiver->open_virtual_port ("MIDI In").is_set());
        }
        std::this_thread::sleep_for (MidiInputs::settleMillis * 1ms);
        outputs.reconcile();
        CHECK (outputCarries());   // reopened without a click, and carrying
        CHECK (outputs.send (note).empty());
        got = heardWithin (1, 3s);
        CHECK (got.size() == 1 && got[0] == note);
    }

    // libremidi's JACK port, closed and opened again on the same object (the vendored patch closes
    // an owned client with its port, so the second open must open a client again).
    if (sender)
    {
        std::atomic<int> got { 0 };
        libremidi::input_configuration inConfig;
        inConfig.on_message = [&] (libremidi::message&&) { ++got; };
        libremidi::jack_input_configuration jack;
        jack.client_name = "Reopen Check";
        libremidi::midi_in again (inConfig, jack);
        libremidi::observer_configuration obsConfig;
        libremidi::jack_observer_configuration obsJack;
        obsJack.client_name = "Reopen Observer";
        libremidi::observer seen (obsConfig, obsJack);
        std::optional<libremidi::input_port> source;
        for (auto& p : seen.get_input_ports())
            if (p.port_name.find ("Test Synth") != std::string::npos)
                source = p;
        CHECK (source.has_value());
        if (source)
        {
            for (int round = 0; round < 2; ++round)
            {
                CHECK (! again.open_port (*source, "in").is_set());
                const int before = got.load();
                bool carried = false;
                for (int i = 0; i < 100 && ! carried; ++i)
                {
                    sender->send_message (0xB0, 0x7F, 0x00);
                    std::this_thread::sleep_for (20ms);
                    carried = got.load() > before;
                }
                CHECK (carried);
                CHECK (! again.close_port().is_set());
            }
        }
    }

    thruTo = nullptr;
    receiver.reset();
    other.reset();
    sender.reset();
    std::printf (failures == 0 ? "JACK loop: all checks passed\n" : "JACK loop: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
