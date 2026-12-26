// JackLoopTest.cpp — MIDI through a real MIDI system, end to end, with no hardware.
//
// Starts a JACK server of its own on the dummy driver (no sound card needed), makes a JACK MIDI
// output port with libremidi, and has INFOrmant's MidiInputs find it, open it when ticked, and
// receive what is sent into its MessageQueue: a note, a controller, a SysEx, a clock (filtered),
// then a port that goes away and comes back and is reopened by itself.
//
// Linux only; built with INFORMANT_JACK=ON. Returns 77 (ctest: skipped) when jackd is not there.

#include "MessageQueue.h"
#include "MidiInputs.h"

#include "Program.h"

#include <libremidi/libremidi.hpp>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <optional>
#include <thread>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

const moshell::Program& moshell::program()
{
    static const moshell::Program p { "INFOrmant", "INFORMANT", "informantReceive" };
    return p;
}


using namespace moshell;
using namespace std::chrono_literals;

static int failures = 0;

#define CHECK(condition) \
    do { if (! (condition)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition); } } while (false)

struct JackServer
{
    pid_t pid = -1;

    explicit JackServer (const std::string& name)
    {
        pid = fork();
        if (pid == 0)
        {
            if (std::freopen ("/dev/null", "w", stdout) == nullptr || std::freopen ("/dev/null", "w", stderr) == nullptr)
                _exit (126);
            execlp ("jackd", "jackd", "--no-realtime", "-n", name.c_str(),
                    "-d", "dummy", "-r", "48000", "-p", "256", (char*) nullptr);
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
    for (int attempt = 0; attempt < 50 && ! sender; ++attempt)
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
    MidiInputs inputs (queue, [&] { ++changes; });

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

    std::this_thread::sleep_for (200ms);   // JACK connects on its next cycles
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

    std::this_thread::sleep_for (200ms);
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

        std::this_thread::sleep_for (200ms);
        sender->send_message (0x90, 0x30, 0x01);
        other->send_message (0x90, 0x31, 0x02);
        auto both = collect (queue, 2, 3s);
        CHECK (both.size() == 2);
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

    other.reset();
    sender.reset();
    std::printf (failures == 0 ? "JACK loop: all checks passed\n" : "JACK loop: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
