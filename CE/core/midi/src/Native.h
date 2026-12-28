#pragma once
#include "cm/MidiSystem.h"
#include <stdexcept>
#include <utility>

namespace cm::nativeMidi
{
using Ports = std::vector<LivePort>;
using Id = uint32_t;
using Input = MidiSystem::Input;
using Output = MidiSystem::Output;
using Receive = MidiSystem::OnMessage;

inline LivePort port (Id id, PortName name)
{
    return { handleFor (id, name.portName), std::move (name) };
}

inline void update (Ports& old, Ports now, const std::function<void()>& notify)
{
    if (std::equal (old.begin(), old.end(), now.begin(), now.end(),
                    [] (auto& a, auto& b) { return a.handle == b.handle && a.name == b.name; }))
        return;
    old = std::move (now);
    if (notify) notify();
}

class System : public MidiSystem
{
public:
    Ports inputs() const final { return scan (true); }
    Ports outputs() const final { return scan (false); }
    std::unique_ptr<Input> openInput (const LivePort&, Receive, std::string&) final;
    std::unique_ptr<Output> openOutput (const LivePort&, std::string&) final;

private:
    virtual Ports scan (bool) const { return {}; }
    virtual std::unique_ptr<Input> listen (Id, Receive) { return {}; }
    virtual std::unique_ptr<Output> connect (Id) { return {}; }
};

std::unique_ptr<System> start (const std::string&, MidiSystem::Callbacks);

inline size_t length (uint8_t status)
{
    if (status < 0x80 || status == 0xf0) return 0;
    if (status < 0xf0) return (status & 0xe0) == 0xc0 ? 2 : 3;
    if (status == 0xf2) return 3;
    return status == 0xf1 || status == 0xf3 ? 2 : 1;
}

// Device buffers can split SysEx or carry several messages. Real-time bytes
// interrupt any message without cancelling running status.
class Stream
{
public:
    explicit Stream (Receive fn) : receive (std::move (fn)) {}
    void reset() { pending.clear(); running = 0; }
    void feed (std::span<const uint8_t> bytes)
    {
        for (auto b : bytes)
        {
            if (b >= 0xf8) { receive ({ b }); continue; }
            if (b == 0xf7 && ! pending.empty() && pending.front() == 0xf0)
            {
                pending.push_back (b);
                deliver();
                continue;
            }
            if (b >= 0x80)
            {
                pending.clear();
                running = b < 0xf0 ? b : 0;
            }
            else if (pending.empty())
            {
                if (! running) continue;
                pending.push_back (running);
            }
            pending.push_back (b);
            if (pending.size() == length (pending.front())) deliver();
        }
    }
private:
    void deliver() { receive (std::exchange (pending, {})); }
    Receive receive;
    std::vector<uint8_t> pending;
    uint8_t running = 0;
};
}
