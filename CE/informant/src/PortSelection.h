// PortSelection.h — which MIDI input is meant, when names are not enough to tell.
//
// A port is remembered by three names (PortName): the client that owns it, the system's name for
// it and the name shown. ALSA gives two programs' ports called "out" the same port and display
// names, and only the client tells them apart; two identical synths can share even that. So:
//   - A tick in the page carries the port's live handle (libremidi's port handle, as text): the
//     exact input the person clicked is opened, never a namesake. A handle that is no longer
//     listed with those names opens nothing; the page gets the list afresh.
//   - At start, and when ports come and go, a remembered input is opened only if exactly one live
//     port has its names. Two or more is "ambiguous": nothing is guessed, the page says so, and
//     the person ticks the one they mean.
//   - When the port the person picked goes away and a namesake is still listed, that input is
//     "held": the namesake is not opened, on this scan or any later one, until the person ticks
//     it or every port with those names has gone.
// Pure functions, no MIDI system: the cases above are unit tested without hardware.

#pragma once

#include "Settings.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace informant
{

struct LivePort
{
    std::string handle;     // unique among the ports listed now
    PortName name;
};

/** A live port's handle. libremidi's port number alone is not unique: JACK gives every port 0, and
    names it uniquely instead ("client:port"); ALSA's number holds client and port; WinMM's is its
    index. Number and system name together are unique on every one of them. */
inline std::string handleFor (unsigned long long portNumber, const std::string& portName)
{
    return std::to_string (portNumber) + '\n' + portName;
}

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

/** The live port a tick means. With a handle: that port, if it is still listed with these names,
    and otherwise none (the page's list was stale). Without one: the only port with these names. */
inline PortChoice choosePort (const std::vector<LivePort>& live, const PortName& name, const std::string& handle)
{
    if (! handle.empty())
    {
        for (auto& p : live)
            if (p.handle == handle && identityOf (p.name) == identityOf (name))
                return { &p, false };
        return {};
    }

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
    std::set<std::string> held;               // identities held from now on (see the top of this file)
};

/** What to open and close, given the ports listed now, the inputs the person wants, the ports
    open now (handle -> identity) and the inputs held so far. An open port stays open while it is
    listed with the same names and still wanted; a wanted input with no port open is opened if it
    names exactly one port and is not held. */
inline ReconcilePlan planReconcile (const std::vector<LivePort>& live, const std::vector<PortName>& wanted,
                                    const std::map<std::string, std::string>& opened,
                                    const std::set<std::string>& heldBefore = {})
{
    ReconcilePlan plan;
    // Held stays held while a port with those names is listed; once none is, the input is free again.
    for (auto& identity : heldBefore)
        if (std::any_of (live.begin(), live.end(), [&] (auto& p) { return identityOf (p.name) == identity; }))
            plan.held.insert (identity);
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

        // The port picked has gone and a namesake is still here: don't switch to it.
        if (! listed && isWanted (identity)
             && std::any_of (live.begin(), live.end(), [&] (auto& p) { return identityOf (p.name) == identity; }))
            plan.held.insert (identity);
    }

    auto staysOpen = [&] (const std::string& handle)
    {
        return opened.count (handle) != 0 && std::find (plan.close.begin(), plan.close.end(), handle) == plan.close.end();
    };

    for (auto& w : wanted)
    {
        auto named = livePortsNamed (live, w);
        if (named.empty() || plan.held.count (identityOf (w)) != 0
             || std::any_of (named.begin(), named.end(), [&] (auto* p) { return staysOpen (p->handle); }))
            continue;
        if (named.size() == 1)
            plan.open.push_back (named.front());
        else
            plan.ambiguous.push_back (identityOf (w));
    }
    return plan;
}

} // namespace informant
