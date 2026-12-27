// MidiOutputs.h — one MIDI output, on libremidi: where INFOrmant sends (Modus Operandi plan, step 8,
// "next": MIDI thru, and the Stash button sending a patch back).
//
// The person picks one output. INFOrmant remembers it by its names and opens it whenever it is
// present, as it does a ticked input. Two things use it:
//   - thru: what arrives on the inputs the person marked is sent on to the output as it arrives, on
//     the MIDI thread, so INFOrmant can sit between a DAW and a synth (a virtual cable such as
//     loopMIDI in, the synth out);
//   - send(): one message from the page, a SysEx patch from the Stash for instance.
// Both go through one lock, so a message is never interleaved with another.
//
// The MIDI system ("API") is the inputs' one (MidiInputs::currentApiName); changing it closes the
// output and reopens it on the new system. Every method but send() and forward() runs on the
// message thread.

#pragma once

#include "PortSelection.h"
#include "Settings.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace libremidi { class observer; class midi_out; }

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
    explicit MidiOutputs (std::function<void()> portsChanged);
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

    /** One message to the output. Any thread. Returns why it was not sent, or an empty string. */
    std::string send (std::span<const uint8_t>);

    /** Called with each incoming message, on the MIDI thread: sent on if its input is marked. */
    void forward (int inputId, std::span<const uint8_t>);

    /** How many messages thru has sent, and how many it could not; for the page and the tests. */
    struct Counts { uint64_t sent = 0, failed = 0; };
    Counts thruCounts() const;

    static std::string describeNothingChosen();
    static std::string describeNotOpen (const std::string& label);
    static std::string describeHeld (const std::string& label);

private:
    std::vector<LivePort> livePorts() const;
    std::string openPort (const LivePort&);
    void close();

    std::function<void()> portsChanged;
    std::unique_ptr<libremidi::observer> observer;
    std::string apiName, problem;
    std::optional<PortName> chosen;
    std::string chosenHandle;     // the live port picked; empty once it has gone
    std::string openHandle;       // the live port open now, or empty
    std::string openError;        // why the chosen output did not open
    bool held = false;            // the port picked went, and a namesake stays shut until picked

    mutable std::mutex lock;      // out, thruIds and the counts: the MIDI thread reads them
    std::unique_ptr<libremidi::midi_out> out;
    std::set<int> thruIds;
    Counts counts;
};

} // namespace informant
