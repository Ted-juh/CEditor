// TestMidiSystem.h — a MIDI system of INFOrmant's own, for the tests (MidiSystem.h).
//
// A TestMidiWorld is what a computer's MIDI system would be: the ports other programs and synths
// have, which the test adds and removes, plays into, and listens on. Each MidiSystem made by its
// factory sees that world, as MidiInputs and MidiOutputs each open the real system for themselves.
//
//   - play() is a synth sending: every input opened on that port gets the message, on the test's
//     thread, as a MIDI thread would call it.
//   - heard() is what a synth's or a DAW's input received from INFOrmant's output.
//   - Adding or removing a port calls every system's callback at once, as an observer would.
//
// No timing is involved: a message reaches an open input before play() returns, and a closed input
// gets nothing more once it is destroyed. That is what MidiSystem promises, and what libremidi's
// backends give; the JACK loop test this replaces could only hope for it.

#pragma once

#include "MidiSystem.h"

#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace informant::test
{

class TestMidiWorld : public std::enable_shared_from_this<TestMidiWorld>
{
public:
    static std::shared_ptr<TestMidiWorld> make()   { return std::shared_ptr<TestMidiWorld> (new TestMidiWorld()); }

    /** A port a synth offers (an input for INFOrmant), or listens on (an output for INFOrmant).
        Returns its number: a port that comes back gets a new one, as on ALSA. */
    unsigned long long addSource (const PortName& name)        { return add (sources, name); }
    unsigned long long addDestination (const PortName& name)   { return add (destinations, name); }
    void removeSource (unsigned long long number)              { remove (sources, number); }
    void removeDestination (unsigned long long number)         { remove (destinations, number); }

    /** Another program holds it: opening it fails, as WinMM's would. */
    void setBusy (unsigned long long number, bool busy)
    {
        std::lock_guard g (lock);
        if (busy) busyPorts.insert (number); else busyPorts.erase (number);
    }

    /** The synth on this source sends a message. Returns how many inputs it reached. */
    int play (unsigned long long source, std::vector<uint8_t> bytes)
    {
        std::lock_guard g (lock);   // held while delivering, so an input being closed waits for it
        int reached = 0;
        for (auto& [id, listener] : listeners)
            if (listener.source == source)
            {
                listener.onMessage (std::vector<uint8_t> (bytes));   // each input its own copy, as from a driver
                ++reached;
            }
        return reached;
    }

    /** What this destination received, taken. */
    std::vector<std::vector<uint8_t>> heard (unsigned long long destination)
    {
        std::lock_guard g (lock);
        auto taken = std::move (received[destination]);
        received.erase (destination);
        return taken;
    }

    /** How many inputs and outputs are open now, over every system. */
    int openCount()
    {
        std::lock_guard g (lock);
        return static_cast<int> (listeners.size() + openOutputs.size());
    }

    /** A factory for MidiInputs and MidiOutputs. `problem`, if set, is why the system cannot be used. */
    MidiSystem::Factory factory (std::string problem = {})
    {
        return [world = shared_from_this(), problem] (int, const std::string&, MidiSystem::Callbacks callbacks,
                                                      std::string& why) -> std::unique_ptr<MidiSystem>
        {
            why = problem;
            if (! problem.empty())
                return {};
            return std::make_unique<System> (world, std::move (callbacks));
        };
    }

private:
    TestMidiWorld() = default;

    struct Port { unsigned long long number; PortName name; };
    struct Listener { unsigned long long source; MidiSystem::OnMessage onMessage; };

    class System;

    std::mutex lock;
    unsigned long long nextNumber = 1;
    std::vector<Port> sources, destinations;
    std::set<unsigned long long> busyPorts;
    std::map<int, Listener> listeners;   // open inputs, by an id of their own
    std::set<int> openOutputs;
    int nextOpen = 1;
    std::map<unsigned long long, std::vector<std::vector<uint8_t>>> received;
    std::set<System*> systems;

    unsigned long long add (std::vector<Port>& ports, const PortName& name)
    {
        unsigned long long number;
        {
            std::lock_guard g (lock);
            number = nextNumber++;
            ports.push_back ({ number, name });
        }
        notify (&ports == &sources);
        return number;
    }

    void remove (std::vector<Port>& ports, unsigned long long number)
    {
        {
            std::lock_guard g (lock);
            std::erase_if (ports, [&] (const Port& p) { return p.number == number; });
            // An input on a port that has gone hears nothing more; an output to it fails.
            std::erase_if (listeners, [&] (const auto& l) { return l.second.source == number; });
        }
        notify (&ports == &sources);
    }

    static std::vector<LivePort> list (const std::vector<Port>& ports)
    {
        std::vector<LivePort> live;
        for (auto& p : ports)
            live.push_back ({ handleFor (p.number, p.name.portName), p.name });
        return live;
    }

    const Port* findLocked (const std::vector<Port>& ports, const LivePort& wanted) const
    {
        for (auto& p : ports)
            if (handleFor (p.number, p.name.portName) == wanted.handle && identityOf (p.name) == identityOf (wanted.name))
                return &p;
        return nullptr;
    }

    void notify (bool inputs);

    class Input : public MidiSystem::Input
    {
    public:
        Input (std::shared_ptr<TestMidiWorld> w, int i) : world (std::move (w)), id (i) {}
        ~Input() override
        {
            std::lock_guard g (world->lock);
            world->listeners.erase (id);
        }
    private:
        std::shared_ptr<TestMidiWorld> world;
        int id;
    };

    class Output : public MidiSystem::Output
    {
    public:
        Output (std::shared_ptr<TestMidiWorld> w, int i, unsigned long long d) : world (std::move (w)), id (i), destination (d) {}
        ~Output() override
        {
            std::lock_guard g (world->lock);
            world->openOutputs.erase (id);
        }
        std::string send (std::span<const uint8_t> bytes) override
        {
            std::lock_guard g (world->lock);
            const bool there = std::any_of (world->destinations.begin(), world->destinations.end(),
                                            [&] (const Port& p) { return p.number == destination; });
            if (! there)
                return "the port has gone";
            world->received[destination].emplace_back (bytes.begin(), bytes.end());
            return {};
        }
    private:
        std::shared_ptr<TestMidiWorld> world;
        int id;
        unsigned long long destination;
    };

    class System : public MidiSystem
    {
    public:
        System (std::shared_ptr<TestMidiWorld> w, Callbacks c) : world (std::move (w)), callbacks (std::move (c))
        {
            std::lock_guard g (world->lock);
            world->systems.insert (this);
        }
        ~System() override
        {
            std::lock_guard g (world->lock);
            world->systems.erase (this);
        }

        std::vector<LivePort> inputs() const override
        {
            std::lock_guard g (world->lock);
            return list (world->sources);
        }
        std::vector<LivePort> outputs() const override
        {
            std::lock_guard g (world->lock);
            return list (world->destinations);
        }

        std::unique_ptr<MidiSystem::Input> openInput (const LivePort& port, OnMessage onMessage, std::string& detail) override
        {
            detail.clear();
            std::lock_guard g (world->lock);
            auto* p = world->findLocked (world->sources, port);
            if (p == nullptr)
                return {};
            if (world->busyPorts.count (p->number) != 0)
            {
                detail = "in use by another program";
                return {};
            }
            const int id = world->nextOpen++;
            world->listeners[id] = { p->number, std::move (onMessage) };
            return std::make_unique<TestMidiWorld::Input> (world, id);
        }

        std::unique_ptr<MidiSystem::Output> openOutput (const LivePort& port, std::string& detail) override
        {
            detail.clear();
            std::lock_guard g (world->lock);
            auto* p = world->findLocked (world->destinations, port);
            if (p == nullptr)
                return {};
            if (world->busyPorts.count (p->number) != 0)
            {
                detail = "in use by another program";
                return {};
            }
            const int id = world->nextOpen++;
            world->openOutputs.insert (id);
            return std::make_unique<TestMidiWorld::Output> (world, id, p->number);
        }

        std::shared_ptr<TestMidiWorld> world;
        Callbacks callbacks;
    };
};

inline void TestMidiWorld::notify (bool inputs)
{
    std::vector<std::function<void()>> calls;
    {
        std::lock_guard g (lock);
        for (auto* s : systems)
            if (auto& c = inputs ? s->callbacks.inputsChanged : s->callbacks.outputsChanged; c)
                calls.push_back (c);
    }
    for (auto& c : calls)   // outside the lock, as an observer's thread would call them
        c();
}

} // namespace informant::test
