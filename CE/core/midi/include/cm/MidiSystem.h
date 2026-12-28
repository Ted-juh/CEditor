// MidiSystem.h — the one place a program of ours meets a MIDI system (INFOrmant, CONspire).
//
// MidiInputs and MidiOutputs list ports, hear when ports come and go, open an input that calls back
// with each message, and open an output to send to. That is all they ask of a MIDI system, and it is
// all this interface has. MidiSystem.cpp fills it with native code (WinMM, ALSA, CoreMIDI);
// cm/TestMidiSystem.h fills it with ports of our own in the same process, so the tests can make
// ports appear, go and come back, and carry MIDI both ways, on any machine and without timing luck.

#pragma once

#include "cm/PortSelection.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace cm
{

class MidiSystem
{
public:
    /** What the system reports while it is open; each may be called on a thread of the system's. */
    struct Callbacks
    {
        std::function<void()> inputsChanged;                // an input appeared or went
        std::function<void()> outputsChanged;               // an output appeared or went
        std::function<void (const std::string&)> said;      // a warning or error, in the system's words
    };

    /** An open input: closed when destroyed. */
    class Input
    {
    public:
        virtual ~Input() = default;
    };

    /** An open output: closed when destroyed. send() returns why the message was not taken, or nothing. */
    class Output
    {
    public:
        virtual ~Output() = default;
        virtual std::string send (std::span<const uint8_t>) = 0;
        // For callers already on a dedicated send thread that need the driver result.
        virtual std::string sendAndWait (std::span<const uint8_t> bytes) { return send (bytes); }
        virtual void cancelSend() {}
    };

    using OnMessage = std::function<void (std::vector<uint8_t>&&)>;     // on a MIDI thread; the bytes are the callee's

    virtual ~MidiSystem() = default;

    virtual std::vector<LivePort> inputs() const = 0;
    virtual std::vector<LivePort> outputs() const = 0;

    /** Opens the port listed now with this handle and these names. Returns nothing when it is not
        listed any more (`detail` left empty), or when it could not be opened (`detail` says why). */
    virtual std::unique_ptr<Input> openInput (const LivePort&, OnMessage, std::string& detail) = 0;
    virtual std::unique_ptr<Output> openOutput (const LivePort&, std::string& detail) = 0;

    /** Opens a MIDI system by its API number. `clientName` is what other programs see.
        Returns nothing, and `problem` says why, when the system cannot be used. */
    using Factory = std::function<std::unique_ptr<MidiSystem> (int api, const std::string& clientName,
                                                               Callbacks, std::string& problem)>;

    static Factory native();
    static std::unique_ptr<MidiSystem> offline();
    static std::string apiName();
    static std::string apiDisplayName();

    /** The API a program opens when the person has chosen none: the system's usual one. */
    static int defaultApi();
};

} // namespace cm
