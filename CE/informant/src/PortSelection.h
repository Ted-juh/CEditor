// PortSelection.h — which MIDI input is meant, when names are not enough to tell.
//
// A port is remembered by three names (PortName): the client that owns it, the system's name for
// it and the name shown. ALSA gives two programs' ports called "out" the same port and display
// names, and only the client tells them apart; two identical synths can share even that. So:
//   - A tick in the page carries the port's live handle (libremidi's port handle, as text): the
//     exact input the person clicked is opened, never a namesake.
//   - At start, and when ports come and go, a remembered input is opened only if exactly one live
//     port has its names. Two or more is "ambiguous": nothing is guessed, the page says so, and
//     the person ticks the one they mean.
// Pure functions, no MIDI system: the cases above are unit tested without hardware.

#pragma once

#include "Settings.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace informant
{

struct LivePort
{
    std::string handle;     // unique among the ports listed now
    PortName name;
};

inline std::string identityOf (const PortName& p)
{
    return p.deviceName + '\n' + p.portName + '\n' + p.displayName;
}

inline std::vector<const LivePort*> livePortsNamed (const std::vector<LivePort>& live, const PortName& name)
{
    std::vector<const LivePort*> found;
    const auto identity = identityOf (name);
    for (auto& p : live)
        if (identityOf (p.name) == identity)
            found.push_back (&p);
    return found;
}

struct PortChoice
{
    const LivePort* port = nullptr;   // the one to open, or none
    bool ambiguous = false;           // none, because more than one has these names
};

/** The live port a tick means: the handle it carries if that port still has these names, else the
    only port with these names. */
inline PortChoice choosePort (const std::vector<LivePort>& live, const PortName& name, const std::string& handle)
{
    if (! handle.empty())
        for (auto& p : live)
            if (p.handle == handle && identityOf (p.name) == identityOf (name))
                return { &p, false };

    auto named = livePortsNamed (live, name);
    if (named.size() == 1)
        return { named.front(), false };
    return { nullptr, named.size() > 1 };
}

struct ReconcilePlan
{
    std::vector<std::string> close;           // handles of open ports to close
    std::vector<const LivePort*> open;        // ports to open
    std::vector<std::string> ambiguous;       // identities of wanted inputs that name more than one port
};

/** What to open and close, given the ports listed now, the inputs the person wants, and the ports
    open now (handle -> identity). An open port stays open while it is listed with the same names
    and still wanted; a wanted input with no port open is opened if it names exactly one port. */
inline ReconcilePlan planReconcile (const std::vector<LivePort>& live, const std::vector<PortName>& wanted,
                                    const std::map<std::string, std::string>& opened)
{
    ReconcilePlan plan;
    auto isWanted = [&] (const std::string& identity)
    {
        return std::any_of (wanted.begin(), wanted.end(), [&] (auto& w) { return identityOf (w) == identity; });
    };

    for (auto& [handle, identity] : opened)
    {
        const bool listed = std::any_of (live.begin(), live.end(),
                                         [&] (auto& p) { return p.handle == handle && identityOf (p.name) == identity; });
        if (! listed || ! isWanted (identity))
            plan.close.push_back (handle);
    }

    auto staysOpen = [&] (const std::string& handle)
    {
        return opened.count (handle) != 0 && std::find (plan.close.begin(), plan.close.end(), handle) == plan.close.end();
    };

    for (auto& w : wanted)
    {
        auto named = livePortsNamed (live, w);
        if (named.empty() || std::any_of (named.begin(), named.end(), [&] (auto* p) { return staysOpen (p->handle); }))
            continue;
        if (named.size() == 1)
            plan.open.push_back (named.front());
        else
            plan.ambiguous.push_back (identityOf (w));
    }
    return plan;
}

} // namespace informant
