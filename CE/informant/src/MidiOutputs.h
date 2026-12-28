// MidiOutputs.h — one MIDI output, on the native MIDI backend: where INFOrmant sends (Modus Operandi plan, step 8,
// "next": MIDI thru, and the Stash button sending a patch back).
//
// The person picks one output. INFOrmant remembers it by its names and opens it whenever it is
// present, as it does a ticked input. Two things use it:
//   - thru: what arrives on the inputs the person marked is sent on to the output as it arrives, on
//     the MIDI thread, so INFOrmant can sit between a DAW and a synth (a virtual cable such as
//     loopMIDI in, the synth out);
//   - send(): one message from the page, a SysEx patch from the Stash for instance. It is queued
//     with thru and sent by the same thread, so the window never waits for a driver (a 100 KB
//     SysEx takes half a minute over a 5-pin cable), and the answer comes back by `pageSendDone`.
// Both send whole messages, one at a time, so a message is never interleaved with another.
//
// Thru never calls the MIDI system from the input's callback. WinMM calls that callback from its
// driver and asks that it make no multimedia calls there (midiOutLongMsg waits for a long message
// to go out), so a slow output would stall every input. forward() only puts the message on a
// bounded queue, under a lock nothing slow ever holds; a sender thread of the output's own sends
// it. A full queue drops the message and counts it. Changing the output, or closing it, drops what
// is still queued for the old one, so nothing meant for one synth reaches the next.
//
// The MIDI system ("API") is the inputs' one (MidiInputs::currentApiName); changing it closes the
// output and reopens it on the new system. Every method but forward() runs on the message thread.

#pragma once

#include "MidiSystem.h"
#include "PortSelection.h"
#include "Settings.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace informant
{

struct OutputState
{
    std::string displayName, portName, deviceName;
    std::string label;      // as MidiInputs::labelFor
    std::string handle;     // while listed: which port exactly
    bool present = false;   // the MIDI system lists it now
    bool chosen = false;    // the output the person picked
    bool open = false;      // and opened
    std::string error;      // why it could not be opened, in plain words
};

class MidiOutputs
{
public:
    /** `pageSendDone` is called on the sender thread when a message from send() has gone, with why
        it did not, or an empty string. */
    explicit MidiOutputs (std::function<void()> portsChanged, std::function<void (std::string)> pageSendDone = {},
                          MidiSystem::Factory = MidiSystem::native());
    ~MidiOutputs();

    /** Uses this MIDI system, closing the output and reopening it there. Returns why it cannot be
        used, or an empty string. */
    std::string setApi (const std::string& apiName);

    /** Picks the output (`handle` as listed; empty means whichever port has these names), or none.
        Returns why it could not be opened, or an empty string. */
    std::string choose (const std::optional<PortName>&, const std::string& handle = {});
    std::optional<PortName> getChosen() const     { return chosen; }

    /** Opens the chosen output if it is present, closes it if it has gone. */
    void reconcile();

    std::vector<OutputState> ports() const;

    /** Which inputs, by the id their messages carry (PortState::id), go on to the output. */
    void setThruInputs (std::set<int> inputIds);
    std::set<int> getThruInputs() const;

    /** Queues one message for the output. Returns at once: why it cannot be sent, or an empty string
        when it is on its way (pageSendDone says how it went). */
    using SendTime = std::chrono::steady_clock::time_point;
    using Completion = std::function<void (std::string, SendTime)>;
    // An individual completion replaces pageSendDone for this one queued message.
    std::string send (std::span<const uint8_t>, Completion = {});

    /** Play middle C. Complete after its release, including when the output closes early. */
    std::string testNote (Completion);

    /** At most this many bytes from the page wait to go out; more is refused until they have. */
    static constexpr std::size_t pageQueueBytes = 4 << 20;
    static std::string describeStillSending();

    /** Called with each incoming message, on the MIDI thread: sent on if its input is marked. */
    void forward (int inputId, std::span<const uint8_t>);

    /** How many messages thru has sent, how many the output refused, and how many were dropped
        because the queue was full; for the page and the tests. */
    struct Counts { uint64_t sent = 0, failed = 0, dropped = 0; };
    Counts thruCounts() const;

    /** At most this many messages, or this many bytes, wait to be passed on. */
    static constexpr std::size_t queueMessages = 4096, queueBytes = 1 << 20;

    /** For the tests: an output that is not a MIDI port. `sink` is called on the sender thread (and
        by send()) with each message, and answers why it was not taken, or nothing. */
    using Sink = std::function<std::string (std::span<const uint8_t>)>;
    void openForTests (Sink sink);

    /** For the tests: called on the sender thread between taking a message off the queue and
        taking the output to send it, the moment an output can change under it. */
    void pauseAfterTakeForTests (std::function<void()> pause)   { pauseAfterTake = std::move (pause); }

    static std::string describeNothingChosen();
    static std::string describeNotOpen (const std::string& label);
    static std::string describeHeld (const std::string& label);

private:
    std::vector<LivePort> livePorts() const;
    std::string openPort (const LivePort&);
    void close();
    void install (std::unique_ptr<MidiSystem::Output>, Sink);
    std::string sendNow (std::span<const uint8_t>);   // with outLock held
    void runSender();
    std::string enqueue (std::span<const uint8_t>, Completion, bool test);
    void releaseTestNote();

    std::function<void()> portsChanged;
    std::function<void (std::string)> pageSendDone;
    MidiSystem::Factory factory;
    std::unique_ptr<MidiSystem> system;
    std::string apiName, problem;
    std::optional<PortName> chosen;
    std::string chosenHandle;     // the live port picked; empty once it has gone
    std::string openHandle;       // the live port open now, or empty
    std::string openError;        // why the chosen output did not open
    bool held = false;            // the port picked went, and a namesake stays shut until picked

    // The queue's lock: held only to look at or change what is below it, never across a call
    // into the MIDI system, because the inputs' callbacks take it.
    mutable std::mutex queueLock;
    std::condition_variable queueChanged;
    struct Queued { uint64_t generation; std::vector<uint8_t> bytes; bool fromPage = false; Completion done {}; bool test = false; };
    std::deque<Queued> queue;
    std::size_t queuedBytes = 0;  // passed on by thru
    std::size_t pageBytes = 0;    // sent by the page
    std::set<int> thruIds;
    Counts counts;
    uint64_t generation = 0;      // one more each time the output changes; older messages are dropped
    bool outputOpen = false;      // whether there is somewhere to send to
    bool stopping = false;

    // The output itself: the sender thread and send() take this lock to send, close() to close.
    mutable std::mutex outLock;
    std::unique_ptr<MidiSystem::Output> out;   // closed when destroyed
    Sink sink;                    // set instead of `out` by openForTests

    Completion sounding;           // under outLock, only after a successful test note-on
    SendTime noteStarted {};

    std::function<void()> pauseAfterTake;   // set before anything is forwarded

    std::thread sender;           // last: started once everything above exists, joined first
};

} // namespace informant
