// MidiInputs.h — the MIDI input ports, on libremidi.
//
// One MIDI system ("API") at a time: WinMM on Windows, ALSA on Linux (JACK too when built with
// INFORMANT_JACK), CoreMIDI on macOS. Changing it closes every port.
//
// The person chooses ports by ticking them; INFOrmant remembers the ticked ones ("wanted") and
// opens each whenever it is present, so a synth switched off and on again comes back by itself.
// libremidi's observer says when a port appears or goes; that arrives on a thread of its own and
// is passed on as portsChanged, which the app turns into reconcile() on the message thread.
//
// Every method but the constructor's callbacks runs on the message thread.

#pragma once

#include "MessageQueue.h"
#include "Settings.h"

#include <functional>
#include <map>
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
    std::string displayName, portName;
    std::string label;      // what the page shows: displayName, with its owner's name where that is missing
    bool present = false;   // the MIDI system lists it now
    bool wanted = false;    // ticked by the person
    bool open = false;      // and opened
    int id = 0;             // while open: the id its messages carry
    std::string error;      // why it could not be opened, in plain words
};

class MidiInputs
{
public:
    MidiInputs (MessageQueue&, std::function<void()> portsChanged);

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

    /** Tick or untick a port. Returns the port's error, if it could not be opened. */
    std::string setPortWanted (const PortName&, bool wanted);

    /** Opens what is wanted and present, closes what has gone. */
    void reconcile();

    std::vector<PortState> ports() const;

    /** JACK names a port "client:port" and libremidi's display name is only "port", which says
        nothing ("out"). Then the label is "client: port". Other systems' names are kept. */
    static std::string labelFor (const std::string& displayName, const std::string& portName);

    /** The words shown when a port cannot be opened. Public so the tests can read them. */
    static std::string describeOpenFailure (const std::string& apiName, const std::string& portName,
                                            const std::string& detail);

private:
    struct Open;
    std::string openPort (const PortName&);
    void closeAll();
    static std::string keyOf (const PortName& p)    { return p.portName + '\n' + p.displayName; }

    MessageQueue& queue;
    std::function<void()> portsChanged;
    std::unique_ptr<libremidi::observer> observer;
    int apiValue = 0;
    std::string problem;
    std::vector<PortName> wanted;
    std::map<std::string, std::unique_ptr<Open>> open;
    std::map<std::string, std::string> errors;
    int nextId = 1;

    std::string fallbackNote;
    mutable std::mutex errorTextLock;
    std::string lastErrorText;   // what libremidi's on_error said during the current call
    std::string observerText;    // the last thing the observer's MIDI system said, at any time
};

} // namespace informant
