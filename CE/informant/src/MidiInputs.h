// MidiInputs.h — the MIDI input ports, on libremidi.
//
// One MIDI system ("API") at a time: WinMM on Windows, ALSA on Linux (JACK too when built with
// INFORMANT_JACK), CoreMIDI on macOS. Changing it closes every port.
//
// The person chooses ports by ticking them; INFOrmant remembers the ticked ones ("wanted") and
// opens each whenever it is present, so a synth switched off and on again comes back by itself.
// Which live port a name means, when two share it, is PortSelection.h's.
// libremidi's observer says when a port appears or goes; that arrives on a thread of its own and
// is passed on as portsChanged, which the app turns into reconcile() on the message thread.
//
// Every method but the constructor's callbacks runs on the message thread.

#pragma once

#include "MessageQueue.h"
#include "PortSelection.h"
#include "Settings.h"

#include <functional>
#include <map>
#include <set>
#include <span>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace libremidi { class observer; class midi_in; }

namespace informant
{

struct ApiInfo
{
    std::string name;           // libremidi's name, kept in settings
    std::string displayName;    // what the person sees
};

struct PortState
{
    std::string displayName, portName, deviceName;
    std::string label;      // what the page shows: displayName, with its owner's name where that is missing
    std::string handle;     // while listed: which port exactly, for the page to send back with a tick
    bool present = false;   // the MIDI system lists it now
    bool wanted = false;    // ticked by the person
    bool open = false;      // and opened
    int id = 0;             // while open: the id its messages carry
    std::string error;      // why it could not be opened, or why it was not, in plain words
};

class MidiInputs
{
public:
    /** Every message received goes to the queue for the page, and then to `forward` if there is one
        (MIDI thru: MidiOutputs::forward). Both are called on a MIDI thread. */
    using Forward = std::function<void (int inputId, std::span<const uint8_t>)>;
    MidiInputs (MessageQueue&, std::function<void()> portsChanged, Forward forward = {});

    /** How long after a change the app reconciles a second time (Main.cpp). */
    static constexpr int settleMillis = 500;
    ~MidiInputs();

    std::vector<ApiInfo> availableApis() const;
    std::string currentApiName() const;

    /** Switches the MIDI system, closing every port. An empty or unknown name means the default.
        Returns an empty string, or why the system cannot be used. */
    std::string setApi (const std::string& apiName);

    /** Why the current MIDI system cannot be used, or empty. */
    const std::string& systemProblem() const    { return problem; }

    /** Quieter than a problem: that the system asked for was not there and another was taken,
        and the last thing the MIDI system itself said ("No sound cards found"). */
    std::string systemNote() const;

    void setWanted (const std::vector<PortName>&);
    std::vector<PortName> getWanted() const;

    /** Tick or untick a port. `handle` is the live port the person clicked (PortState::handle);
        empty means "whichever port has these names", which opens nothing if two have.
        Returns the port's error, if it could not be opened. */
    std::string setPortWanted (const PortName&, bool wanted, const std::string& handle = {});

    /** Opens what is wanted and present, closes what has gone. */
    void reconcile();

    std::vector<PortState> ports() const;

    /** JACK names a port "client:port" and libremidi's display name is only "port", which says
        nothing ("out"); ALSA gives the port's own name and its client apart. Either way the label
        is "client: port", unless the port's name already holds the client's. */
    static std::string labelFor (const PortName&);

    /** The words shown when a remembered input names more than one port. */
    static std::string describeAmbiguous (const std::string& label);

    /** The words shown when the port picked has gone and a namesake is still listed. */
    static std::string describeHeld (const std::string& label);

    /** The words returned when a tick names a port that is no longer listed. */
    static std::string describeStaleTick (const std::string& label);

    /** The words shown when a port cannot be opened. Public so the tests can read them. */
    static std::string describeOpenFailure (const std::string& apiName, const std::string& portName,
                                            const std::string& detail);

private:
    struct Open;
    std::vector<LivePort> livePorts() const;
    std::string openPort (const LivePort&);
    void closePort (const std::string& handle);
    void closeAll();
    std::map<std::string, std::string> openedIdentities() const;

    MessageQueue& queue;
    std::function<void()> portsChanged;
    Forward forward;   // set once, before any port opens
    std::unique_ptr<libremidi::observer> observer;
    int apiValue = 0;
    std::string problem;
    std::vector<PortName> wanted;
    std::map<std::string, std::unique_ptr<Open>> open;      // by live handle
    std::map<std::string, std::string> openErrors;           // by live handle: why it did not open
    std::map<std::string, std::string> ambiguous;            // by identity: names more than one port
    std::set<std::string> held;                              // by identity: its port went, a namesake stays shut
    int nextId = 1;

    std::string fallbackNote;
    mutable std::mutex errorTextLock;
    std::string lastErrorText;   // what libremidi's on_error said during the current call
    std::string observerText;    // the last thing the observer's MIDI system said, at any time
};

} // namespace informant
