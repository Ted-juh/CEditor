// MidiOutput.h — one MIDI output port, on libremidi (Modus Operandi plan, step 9: Interrogator asks
// the synth questions on it).
//
// The person picks one output; the program remembers it and opens it whenever it is present, as
// MidiInputs does for inputs, with the same rules for namesakes (PortSelection.h). The MIDI system
// is the one the inputs use: setApi closes the port and lists the new system's outputs.
//
// Every method but the constructor's callback runs on the message thread.

#pragma once

#include "PortSelection.h"
#include "Settings.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace libremidi { class observer; class midi_out; }

namespace moshell
{

struct OutputState
{
    std::string displayName, portName, deviceName;
    std::string label;      // what the page shows (MidiInputs::labelFor)
    std::string handle;     // while listed: which port exactly
    bool chosen = false;    // the one the person picked
    bool open = false;
};

class MidiOutput
{
public:
    explicit MidiOutput (std::function<void()> portsChanged);
    ~MidiOutput();

    /** Switches the MIDI system, closing the port. Uses libremidi's name, as MidiInputs::currentApiName. */
    void setApi (const std::string& apiName);

    /** Picks the output (an empty PortName picks none) and opens it if it is listed. `handle` is the
        live port clicked; empty means whichever single port has these names. Returns why it could
        not be opened, or empty. */
    std::string choose (const PortName&, const std::string& handle = {});
    const PortName& chosen() const    { return wanted; }

    /** Opens the chosen port if it is listed and shut; closes it if it has gone. */
    void reconcile();

    std::vector<OutputState> ports() const;
    bool isOpen() const;
    const std::string& error() const  { return problem; }

    /** Sends one message. Returns an empty string, or why it was not sent. */
    std::string send (const std::vector<std::uint8_t>& bytes);

    /** "F0 41 10 ... F7", "b0 07 64" or "B00764": bytes, or an error in `error`. A message must
        start with a status byte, and a SysEx must end with F7. */
    static std::vector<std::uint8_t> bytesFromHex (const std::string& hex, std::string& error);

private:
    std::vector<LivePort> livePorts() const;
    std::string openPort (const LivePort&);
    void closePort();

    std::function<void()> portsChanged;
    std::unique_ptr<libremidi::observer> observer;
    std::unique_ptr<libremidi::midi_out> out;
    std::string openHandle, openIdentity;
    PortName wanted;
    std::set<std::string> held;
    std::string problem;
    std::string apiName;    // libremidi's, for the Windows advice in an open failure
};

} // namespace moshell
