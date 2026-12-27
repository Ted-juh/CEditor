// MidiLoopTest.cpp — INFOrmant's inputs and output, end to end, on a MIDI system of our own.
//
// What the JACK loop test did, without JACK (dropped 2026-12-27: JACK2 itself raced when a port
// closed, and its server lost and doubled messages under load). TestMidiSystem.h stands in for the
// computer's MIDI system, so every case is the same on every run and every machine:
//   - an input found, ticked, opened, and carrying a note, a controller, a SysEx and a clock
//     (filtered); unticked, it carries nothing;
//   - a synth that goes away and comes back, reopened without a click;
//   - two synths whose ports share a name, told apart, opened and closed on their own;
//   - two identical synths: nothing guessed, the one ticked opened, its namesake held when it goes;
//   - a port another program holds, and a MIDI system that cannot be used, said in plain words;
//   - the output: chosen, sent to, passing a synth on (thru), a receiver that goes away and comes
//     back, and one another program held, each reopened without a click;
//   - nothing left open once INFOrmant's inputs and output are gone.
// The real MIDI systems (WinMM, ALSA, CoreMIDI) are checked by hand with a synth: README.md.

#include "MessageQueue.h"
#include "MidiInputs.h"
#include "MidiOutputs.h"
#include "TestMidiSystem.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace informant;
using namespace informant::test;
using namespace std::chrono_literals;

static int failures = 0;

#define CHECK(condition) \
    do { if (! (condition)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition); } } while (false)

using Bytes = std::vector<uint8_t>;

// A copy, not a pointer: the list it searches is usually a temporary (inputs.ports()).
template <typename State>
static std::optional<State> find (const std::vector<State>& ports, const std::string& handle)
{
    for (auto& p : ports)
        if (p.handle == handle)
            return p;
    return std::nullopt;
}

template <typename State>
static int countNamed (const std::vector<State>& ports, const std::string& label)
{
    int n = 0;
    for (auto& p : ports)
        if (p.label == label)
            ++n;
    return n;
}

static std::vector<ReceivedMessage> taken (MessageQueue& q)
{
    return q.takeBatch().messages;
}

// The output's sender is a thread of its own: wait (briefly) for what it sends.
static std::vector<Bytes> heardWithin (TestMidiWorld& world, unsigned long long destination, std::size_t atLeast,
                                       std::chrono::milliseconds within = 2s)
{
    std::vector<Bytes> all;
    const auto until = std::chrono::steady_clock::now() + within;
    for (;;)
    {
        for (auto& b : world.heard (destination))
            all.push_back (std::move (b));
        if (all.size() >= atLeast || std::chrono::steady_clock::now() >= until)
            return all;
        std::this_thread::sleep_for (2ms);
    }
}

// The sender counts a message after the receiver has it: wait (briefly) for the count to catch up.
static MidiOutputs::Counts countsOnceSettled (const MidiOutputs& outputs, uint64_t atLeast,
                                              std::chrono::milliseconds within = 2s)
{
    const auto until = std::chrono::steady_clock::now() + within;
    for (;;)
    {
        auto c = outputs.thruCounts();
        if (c.sent + c.failed >= atLeast || std::chrono::steady_clock::now() >= until)
            return c;
        std::this_thread::sleep_for (2ms);
    }
}

static std::string handleOf (unsigned long long number, const PortName& name)
{
    return handleFor (number, name.portName);
}

int main()
{
    auto world = TestMidiWorld::make();

    // ALSA names: the port's own name, and the program (client) that owns it.
    const PortName synthName { "MIDI Out", "Test Synth:MIDI Out 20:0", "Test Synth" };
    auto synth = world->addSource (synthName);

    MessageQueue queue;
    std::atomic<int> changes { 0 };
    std::atomic<MidiOutputs*> thruTo { nullptr };   // set once the output is made (MIDI thru, below)
    std::optional<MidiInputs> inputs;
    inputs.emplace (queue, [&] { ++changes; },
                    [&] (int id, std::span<const uint8_t> b) { if (auto* o = thruTo.load()) o->forward (id, b); },
                    world->factory());

    CHECK (inputs->setApi ("").empty());
    CHECK (inputs->systemProblem().empty());

    // Found, ticked as the page ticks it, opened.
    auto state = find (inputs->ports(), handleOf (synth, synthName));
    CHECK (state && state->present && ! state->open && state->label == "Test Synth: MIDI Out");
    CHECK (inputs->setPortWanted (synthName, true, handleOf (synth, synthName)).empty());
    state = find (inputs->ports(), handleOf (synth, synthName));
    CHECK (state && state->open && state->wanted && state->id > 0);
    const int id = state ? state->id : 0;

    // What a synth sends arrives, in order, with its port's id; a clock is not shown unless asked.
    CHECK (world->play (synth, { 0x90, 0x3C, 0x64 }) == 1);
    world->play (synth, { 0xB0, 0x4A, 0x40 });
    world->play (synth, { 0xF0, 0x41, 0x10, 0x42, 0x12, 0xF7 });
    world->play (synth, { 0xF8 });
    world->play (synth, { 0x80, 0x3C, 0x00 });
    auto received = taken (queue);
    CHECK (received.size() == 4);
    if (received.size() == 4)
    {
        CHECK (received[0].bytes == Bytes ({ 0x90, 0x3C, 0x64 }));
        CHECK (received[1].bytes == Bytes ({ 0xB0, 0x4A, 0x40 }));
        CHECK (received[2].bytes == Bytes ({ 0xF0, 0x41, 0x10, 0x42, 0x12, 0xF7 }));
        CHECK (received[3].bytes == Bytes ({ 0x80, 0x3C, 0x00 }));
        for (auto& m : received)
            CHECK (m.portId == id);
    }

    // Unticked: closed, and nothing more arrives.
    CHECK (inputs->setPortWanted (synthName, false, handleOf (synth, synthName)).empty());
    CHECK (world->play (synth, { 0x90, 0x40, 0x64 }) == 0);
    CHECK (taken (queue).empty());
    CHECK (world->openCount() == 0);

    // Ticked again, then the synth goes away and comes back: reopened without a click. This does
    // what the app does: reconcile when the system says something changed (Main.cpp).
    CHECK (inputs->setPortWanted (synthName, true, handleOf (synth, synthName)).empty());
    int before = changes.load();
    world->removeSource (synth);
    CHECK (changes.load() > before);
    inputs->reconcile();
    {
        auto ports = inputs->ports();
        CHECK (ports.size() == 1 && ports[0].wanted && ! ports[0].present && ! ports[0].open);
    }
    CHECK (world->openCount() == 0);

    before = changes.load();
    synth = world->addSource (synthName);
    CHECK (changes.load() > before);
    inputs->reconcile();
    state = find (inputs->ports(), handleOf (synth, synthName));
    CHECK (state && state->open && state->wanted);
    const int reopenedId = state ? state->id : 0;
    CHECK (reopenedId != id);
    world->play (synth, { 0x90, 0x41, 0x50 });
    received = taken (queue);
    CHECK (received.size() == 1 && received[0].bytes == Bytes ({ 0x90, 0x41, 0x50 }) && received[0].portId == reopenedId);

    // A second program with a port of the same name, as ALSA lists two programs' "MIDI Out":
    // told apart by their owners, ticked and unticked on their own.
    const PortName otherName { "MIDI Out", "Other Synth:MIDI Out 24:0", "Other Synth" };
    auto other = world->addSource (otherName);
    inputs->reconcile();
    CHECK (countNamed (inputs->ports(), "Other Synth: MIDI Out") == 1);
    CHECK (inputs->setPortWanted (otherName, true, handleOf (other, otherName)).empty());
    auto second = find (inputs->ports(), handleOf (other, otherName));
    state = find (inputs->ports(), handleOf (synth, synthName));
    CHECK (second && second->open && state && state->open && second->id != state->id);
    if (second && state)
    {
        world->play (synth, { 0x90, 0x30, 0x01 });
        world->play (other, { 0x90, 0x31, 0x02 });
        received = taken (queue);
        CHECK (received.size() == 2);
        for (auto& m : received)
            CHECK (m.portId == (m.bytes[1] == 0x30 ? state->id : second->id));

        // Unticking one leaves the other listening.
        CHECK (inputs->setPortWanted (otherName, false, handleOf (other, otherName)).empty());
        CHECK (! find (inputs->ports(), handleOf (other, otherName))->open);
        CHECK (find (inputs->ports(), handleOf (synth, synthName))->open);
        CHECK (world->play (other, { 0x90, 0x32, 0x03 }) == 0);
        world->play (synth, { 0x90, 0x33, 0x04 });
        received = taken (queue);
        CHECK (received.size() == 1 && received[0].bytes[1] == 0x33 && received[0].portId == state->id);
    }

    // Two identical synths: every name the same. A remembered input that names both is opened on
    // neither, and the page says why; the one ticked is opened; when it goes, its namesake is held.
    const PortName twinName { "Twin", "Twin:Twin 28:0", "Twin" };
    auto twinA = world->addSource (twinName);
    auto twinB = world->addSource (twinName);
    inputs->reconcile();
    CHECK (inputs->setPortWanted (twinName, true) == MidiInputs::describeAmbiguous ("Twin"));
    CHECK (! find (inputs->ports(), handleOf (twinA, twinName))->open);
    CHECK (! find (inputs->ports(), handleOf (twinB, twinName))->open);
    CHECK (inputs->setPortWanted (twinName, true, handleOf (twinA, twinName)).empty());
    CHECK (find (inputs->ports(), handleOf (twinA, twinName))->open);
    CHECK (! find (inputs->ports(), handleOf (twinB, twinName))->open);
    world->play (twinB, { 0x90, 0x50, 0x01 });
    CHECK (taken (queue).empty());

    world->removeSource (twinA);
    inputs->reconcile();
    {
        auto b = find (inputs->ports(), handleOf (twinB, twinName));
        CHECK (b && ! b->open && ! b->wanted && b->error == MidiInputs::describeHeld ("Twin"));
    }
    world->play (twinB, { 0x90, 0x51, 0x01 });
    CHECK (taken (queue).empty());
    CHECK (inputs->setPortWanted (twinName, false).empty());
    world->removeSource (twinB);

    // A port another program holds: not opened, and the page says so in plain words.
    const PortName busyName { "Busy", "Busy:Busy 32:0", "Busy" };
    auto busy = world->addSource (busyName);
    world->setBusy (busy, true);
    inputs->reconcile();
    const auto busyError = inputs->setPortWanted (busyName, true, handleOf (busy, busyName));
    CHECK (busyError.find ("Could not open \"Busy\"") == 0);
    CHECK (busyError.find ("in use by another program") != std::string::npos);
    CHECK (find (inputs->ports(), handleOf (busy, busyName))->error == busyError);
    world->setBusy (busy, false);
    inputs->reconcile();   // let go by the other program: opened, and the error gone
    CHECK (find (inputs->ports(), handleOf (busy, busyName))->open);
    CHECK (find (inputs->ports(), handleOf (busy, busyName))->error.empty());
    CHECK (inputs->setPortWanted (busyName, false, handleOf (busy, busyName)).empty());
    world->removeSource (busy);

    // The output, as a synth's or a DAW's input.
    const PortName receiverName { "MIDI In", "Test Receiver:MIDI In 36:0", "Test Receiver" };
    auto receiver = world->addDestination (receiverName);

    std::atomic<int> outputChanges { 0 };
    std::optional<MidiOutputs> outputs;
    outputs.emplace ([&] { ++outputChanges; }, std::function<void (std::string)> {}, world->factory());
    CHECK (outputs->setApi (inputs->currentApiName()).empty());
    CHECK (outputs->send (Bytes { 0x90, 0x45, 0x30 }) == MidiOutputs::describeNothingChosen());

    CHECK (outputs->choose (receiverName, handleOf (receiver, receiverName)).empty());
    {
        auto o = find (outputs->ports(), handleOf (receiver, receiverName));
        CHECK (o && o->chosen && o->open && o->label == "Test Receiver: MIDI In");
    }

    // Send: a note and a SysEx patch, as the page's Send does, in order.
    const Bytes note { 0x90, 0x45, 0x30 }, patch { 0xF0, 0x41, 0x10, 0x00, 0x11, 0xF7 };
    CHECK (outputs->send (note).empty());
    CHECK (outputs->send (patch).empty());
    auto got = heardWithin (*world, receiver, 2);
    CHECK (got.size() == 2 && got[0] == note && got[1] == patch);

    // Thru: the synth's input marked, what it sends reaches the receiver, and the monitor still
    // shows it; unmarked, it does not go on.
    thruTo = &*outputs;
    outputs->setThruInputs ({ reopenedId });
    world->play (synth, { 0xB0, 0x07, 0x64 });
    world->play (synth, { 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 });
    got = heardWithin (*world, receiver, 2);
    CHECK (got.size() == 2);
    if (got.size() == 2)
    {
        CHECK (got[0] == Bytes ({ 0xB0, 0x07, 0x64 }));
        CHECK (got[1] == Bytes ({ 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 }));
    }
    {
        const auto c = countsOnceSettled (*outputs, 2);
        CHECK (c.sent == 2 && c.failed == 0 && c.dropped == 0);
    }
    CHECK (taken (queue).size() == 2);

    world->play (other, { 0xB0, 0x07, 0x20 });   // a port that is not open: nothing to pass on
    outputs->setThruInputs ({});
    world->play (synth, { 0xB0, 0x07, 0x10 });
    CHECK (heardWithin (*world, receiver, 1, 200ms).empty());
    taken (queue);

    // The receiver goes away: the output says so; it comes back: reopened without a click.
    before = outputChanges.load();
    world->removeDestination (receiver);
    CHECK (outputChanges.load() > before);
    outputs->reconcile();
    CHECK (outputs->send (note) == MidiOutputs::describeNotOpen (MidiInputs::labelFor (receiverName)));
    receiver = world->addDestination (receiverName);
    outputs->reconcile();
    {
        auto o = find (outputs->ports(), handleOf (receiver, receiverName));
        CHECK (o && o->chosen && o->open);
    }
    CHECK (outputs->send (note).empty());
    got = heardWithin (*world, receiver, 1);
    CHECK (got.size() == 1 && got[0] == note);

    // Held by another program when chosen: the output says why; let go, it is opened by reconcile,
    // the same port (same handle) and no click.
    outputs->choose (std::nullopt);
    world->setBusy (receiver, true);
    {
        const auto error = outputs->choose (receiverName, handleOf (receiver, receiverName));
        CHECK (error.find ("Could not open \"Test Receiver: MIDI In\"") == 0);
        auto o = find (outputs->ports(), handleOf (receiver, receiverName));
        CHECK (o && o->chosen && ! o->open && o->error == error);
    }
    world->setBusy (receiver, false);
    outputs->reconcile();
    {
        auto o = find (outputs->ports(), handleOf (receiver, receiverName));
        CHECK (o && o->chosen && o->open && o->error.empty());
    }
    CHECK (outputs->send (note).empty());
    CHECK (heardWithin (*world, receiver, 1).size() == 1);

    // The inputs' and the output's systems are their own: changing one leaves the other working.
    CHECK (inputs->setApi (inputs->currentApiName()).empty());
    CHECK (outputs->send (note).empty());
    CHECK (heardWithin (*world, receiver, 1).size() == 1);

    // Both systems started again, and the output chosen by its names alone, as at start-up from
    // the settings: the one port so named is opened.
    CHECK (outputs->setApi (inputs->currentApiName()).empty());
    CHECK (outputs->choose (receiverName).empty());
    {
        auto o = find (outputs->ports(), handleOf (receiver, receiverName));
        CHECK (o && o->chosen && o->open);
    }
    CHECK (outputs->send (note).empty());
    CHECK (heardWithin (*world, receiver, 1).size() == 1);

    // Everything closes with INFOrmant's inputs and output.
    thruTo = nullptr;
    outputs.reset();
    inputs.reset();
    CHECK (world->openCount() == 0);

    // A MIDI system that cannot be used: said in plain words, and nothing listed.
    {
        MessageQueue q;
        MidiInputs broken (q, {}, {}, world->factory ("No sound cards found"));
        const auto problem = broken.setApi ("");
        CHECK (problem.find ("cannot be used on this computer: No sound cards found") != std::string::npos);
        CHECK (broken.systemProblem() == problem);
        CHECK (broken.ports().empty());

        MidiOutputs brokenOut ({}, {}, world->factory ("No sound cards found"));
        CHECK (brokenOut.setApi ("").find ("cannot be used for the output: No sound cards found") != std::string::npos);
        CHECK (brokenOut.ports().empty());
    }

    if (failures == 0)
        std::printf ("MidiLoopTest: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
