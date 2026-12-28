#pragma once
#include "cm/MidiSystem.h"
#include <stdexcept>
#include <utility>

namespace cm::nativeMidi
{
// HoSTage saves handles across runs. Keep the saved identity separate from
// the OS address that is valid only for the current enumeration.
struct Endpoint
{
    LivePort live;
    uint32_t address;
};
using Ports = std::vector<Endpoint>;
using Id = uint32_t;
using Input = MidiSystem::Input;
using Output = MidiSystem::Output;
using Report = decltype (MidiSystem::Callbacks::said);
using Receive = MidiSystem::OnMessage;

inline Endpoint port (Id address, PortName name, uint64_t identity)
{
    return { { handleFor (identity, name.portName), std::move (name) }, address };
}

inline Endpoint alsaPort (uint32_t client, uint32_t number, PortName name)
{
    return port ((client << 8) | number, std::move (name), (uint64_t (number) << 32) | client);
}

inline Endpoint corePort (Id address, int32_t uid, PortName name)
{
    return port (address, std::move (name), static_cast<uint32_t> (uid));
}

inline std::vector<LivePort> publicPorts (Ports ports)
{
    std::vector<LivePort> result;
    result.reserve (ports.size());
    for (auto& p : ports) result.push_back (std::move (p.live));
    return result;
}

inline void update (Ports& old, Ports now, const std::function<void()>& notify)
{
    if (std::equal (old.begin(), old.end(), now.begin(), now.end(),
                    [] (auto& a, auto& b) { return a.address == b.address && a.live.handle == b.live.handle
                                                 && a.live.name == b.live.name; }))
        return;
    old = std::move (now);
    if (notify) notify();
}

class System : public MidiSystem
{
public:
    std::vector<LivePort> inputs() const final { return publicPorts (scan (true)); }
    std::vector<LivePort> outputs() const final { return publicPorts (scan (false)); }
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

// DeviceService schedules fragments separately, sometimes even the final F7.
// Preserve that pacing and let independent real-time messages pass between them.
struct SysExSend
{
    bool active = false;

    bool fragment (std::span<const uint8_t> bytes)
    {
        if (bytes.empty() || bytes.front() >= 0xf8) return false;
        if (bytes.front() >= 0x80 && bytes.front() != 0xf7)
            active = bytes.front() == 0xf0;
        if (! active) return false;
        active = bytes.back() != 0xf7;
        return true;
    }
};

// Device buffers can split SysEx or carry several messages. Real-time bytes
// interrupt any message without cancelling running status.
class Stream
{
public:
    explicit Stream (Receive fn, Report report = {}) : receive (std::move (fn)), said (std::move (report)) {}
    void reset() { pending.clear(); running = 0; }
    void feed (std::span<const uint8_t> bytes)
    {
        for (auto b : bytes)
        {
            if (b >= 0xf8) { receive ({ b }); continue; }
            if (pending.size() >= 4 * 1024 * 1024 - 1 && b < 0x80)
            {
                reset();
                if (said && ! warned)
                {
                    warned = true;
                    said ("Dropped MIDI SysEx exceeding 4 MiB");
                }
                continue;
            }
            if (b == 0xf7 && (pending.empty() || pending.front() != 0xf0)) { reset(); continue; }
            if (b == 0xf7)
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
    Report said;
    bool warned = false;
    std::vector<uint8_t> pending;
    uint8_t running = 0;
};
}
