#include "MidiInputs.h"

#include <libremidi/libremidi.hpp>

#include <algorithm>
#include <variant>

namespace informant
{

struct MidiInputs::Open
{
    std::unique_ptr<MidiSystem::Input> in;   // closed when destroyed
    int id = 0;
    std::string identity;   // identityOf the names it had when opened
};

MidiInputs::MidiInputs (MessageQueue& q, std::function<void()> changed, Forward f, MidiSystem::Factory makeSystem)
    : queue (q), portsChanged (std::move (changed)), forward (std::move (f)), factory (std::move (makeSystem))
{
}

MidiInputs::~MidiInputs()
{
    closeAll();
    system.reset();
}

std::vector<ApiInfo> MidiInputs::availableApis() const
{
    std::vector<ApiInfo> result;
    for (auto api : libremidi::available_apis())
        if (api != libremidi::API::DUMMY)
            result.push_back ({ std::string (libremidi::get_api_name (api)),
                                std::string (libremidi::get_api_display_name (api)) });
    return result;
}

std::string MidiInputs::currentApiName() const
{
    return std::string (libremidi::get_api_name (static_cast<libremidi::API> (apiValue)));
}

std::string MidiInputs::setApi (const std::string& apiName)
{
    closeAll();
    system.reset();
    openErrors.clear();
    ambiguous.clear();
    held.clear();
    problem.clear();

    // The one asked for if it is built in; else the system's usual one; else the first there is.
    const auto compiled = libremidi::available_apis();
    auto isCompiled = [&] (libremidi::API a) { return std::find (compiled.begin(), compiled.end(), a) != compiled.end(); };
    auto api = libremidi::API::UNSPECIFIED;
    if (! apiName.empty())
        api = libremidi::get_compiled_api_by_name (apiName);
    if (! isCompiled (api))
        api = libremidi::midi1::default_api();
    if (! isCompiled (api) && ! compiled.empty())
        api = compiled.front();
    apiValue = static_cast<int> (api);

    fallbackNote.clear();
    if (! apiName.empty() && apiName != currentApiName())
        fallbackNote = "The MIDI system \"" + apiName + "\" is not available on this computer now, so INFOrmant uses "
                     + std::string (libremidi::get_api_display_name (api)) + ".";

    {
        std::lock_guard lock (errorTextLock);
        observerText.clear();
    }

    MidiSystem::Callbacks callbacks;
    callbacks.inputsChanged = [this] { if (portsChanged) portsChanged(); };
    callbacks.said = [this] (const std::string& text)
    {
        std::lock_guard lock (errorTextLock);
        observerText = text;
    };
    system = factory (apiValue, "INFOrmant", std::move (callbacks), problem);
    if (! system && problem.empty())
        problem = "it did not start";

    if (! problem.empty())
    {
        auto display = std::string (libremidi::get_api_display_name (api));
        problem = "The MIDI system \"" + display + "\" cannot be used on this computer: " + problem;
        return problem;
    }

    reconcile();
    return {};
}

void MidiInputs::setWanted (const std::vector<PortName>& ports)
{
    wanted = ports;
}

std::vector<PortName> MidiInputs::getWanted() const
{
    return wanted;
}

std::string MidiInputs::describeOpenFailure (const std::string& apiName, const std::string& portName,
                                             const std::string& detail)
{
    std::string text = "Could not open \"" + portName + "\". Another program may be using it.";

    if (apiName == "winmm")
        text += " On Windows a MIDI port can often be used by only one program at a time:"
                " close the other program, then tick the port again."
                " Windows 11 with Windows MIDI Services lets programs share a port.";
    else
        text += " Close the other program, then tick the port again.";

    if (! detail.empty())
        text += " (" + detail + ")";

    return text;
}

std::string MidiInputs::describeAmbiguous (const std::string& label)
{
    return "More than one input is called \"" + label + "\", so INFOrmant did not guess which one you meant."
           " Tick the one you want.";
}

std::string MidiInputs::describeHeld (const std::string& label)
{
    return "The \"" + label + "\" you picked has gone. INFOrmant did not switch to another input with the same name;"
           " tick this one if you want it.";
}

std::string MidiInputs::describeStaleTick (const std::string& label)
{
    return "\"" + label + "\" is no longer there, so nothing was opened. The list now shows what is there.";
}

std::vector<LivePort> MidiInputs::livePorts() const
{
    return system ? system->inputs() : std::vector<LivePort> {};
}

std::map<std::string, std::string> MidiInputs::openedIdentities() const
{
    std::map<std::string, std::string> opened;
    for (auto& [handle, entry] : open)
        opened[handle] = entry->identity;
    return opened;
}

std::string MidiInputs::openPort (const LivePort& port)
{
    if (! system)
        return problem;
    if (open.count (port.handle) != 0)
        return {};

    auto entry = std::make_unique<Open>();
    entry->id = nextId++;
    entry->identity = identityOf (port.name);

    std::string detail;
    entry->in = system->openInput (port, [&q = queue, &f = forward, id = entry->id] (std::vector<uint8_t>&& bytes)
    {
        if (f)
            f (id, bytes);
        q.push (id, std::move (bytes));   // the monitor keeps the bytes themselves, not a copy
    }, detail);

    if (! entry->in)
    {
        if (detail.empty())
            return {};   // gone since it was listed; reopened when it comes back
        auto message = describeOpenFailure (currentApiName(), labelFor (port.name), detail);
        openErrors[port.handle] = message;
        return message;
    }

    openErrors.erase (port.handle);
    ambiguous.erase (entry->identity);
    open[port.handle] = std::move (entry);
    return {};
}

void MidiInputs::closePort (const std::string& handle)
{
    if (auto o = open.find (handle); o != open.end())
        open.erase (o);   // its input closes as it goes
}

std::string MidiInputs::setPortWanted (const PortName& name, bool shouldBeWanted, const std::string& handle)
{
    const auto identity = identityOf (name);
    auto it = std::find_if (wanted.begin(), wanted.end(), [&] (auto& p) { return identityOf (p) == identity; });

    if (shouldBeWanted)
    {
        const auto live = livePorts();
        auto choice = choosePort (live, name, handle);

        // The page's list was stale: the port clicked has gone. Nothing changes; the answer carries
        // the list as it is now.
        if (! handle.empty() && choice.port == nullptr)
            return describeStaleTick (labelFor (name));

        if (it == wanted.end())
            wanted.push_back (name);
        held.erase (identity);   // the person has picked again

        if (choice.ambiguous)
        {
            auto message = describeAmbiguous (labelFor (name));
            ambiguous[identity] = message;
            return message;
        }
        if (choice.port == nullptr)
            return {};   // not present now; opened when it comes back
        return openPort (*choice.port);
    }

    // Unticked: that port closes. The input stays wanted only while a namesake is still open.
    openErrors.erase (handle);
    if (! handle.empty())
        closePort (handle);
    else
        for (auto& [h, identityOfOpen] : openedIdentities())
            if (identityOfOpen == identity)
                closePort (h);

    const auto opened = openedIdentities();
    const bool namesakeOpen = std::any_of (opened.begin(), opened.end(), [&] (auto& o) { return o.second == identity; });
    if (! namesakeOpen && it != wanted.end())
    {
        wanted.erase (it);
        ambiguous.erase (identity);
        held.erase (identity);
    }
    return {};
}

void MidiInputs::reconcile()
{
    if (! system)
        return;

    const auto live = livePorts();
    const auto plan = planReconcile (live, wanted, openedIdentities(), held);
    held = plan.held;

    for (auto& handle : plan.close)
        closePort (handle);

    // An error belongs to a port listed now; a handle that has gone takes its error with it.
    for (auto it = openErrors.begin(); it != openErrors.end();)
    {
        const bool listed = std::any_of (live.begin(), live.end(), [&] (auto& p) { return p.handle == it->first; });
        it = listed ? std::next (it) : openErrors.erase (it);
    }

    ambiguous.clear();
    for (auto& identity : plan.ambiguous)
        for (auto& w : wanted)
            if (identityOf (w) == identity)
                ambiguous[identity] = describeAmbiguous (labelFor (w));

    for (auto* port : plan.open)
        openPort (*port);
}

std::string MidiInputs::systemNote() const
{
    std::string said;
    {
        std::lock_guard lock (errorTextLock);
        said = observerText;
    }
    std::string note = fallbackNote;
    if (! said.empty() && problem.find (said) == std::string::npos)
        note += (note.empty() ? "" : " ") + std::string ("The MIDI system says: ") + said;
    return note;
}

std::string MidiInputs::labelFor (const PortName& name)
{
    const auto& displayName = name.displayName;
    const auto& portName = name.portName;
    const auto suffix = ":" + displayName;
    if (! displayName.empty() && portName.size() > suffix.size()
         && portName.compare (portName.size() - suffix.size(), suffix.size(), suffix) == 0)
        return portName.substr (0, portName.size() - suffix.size()) + ": " + displayName;   // JACK

    if (! name.deviceName.empty() && displayName.find (name.deviceName) == std::string::npos)
        return name.deviceName + ": " + displayName;   // ALSA's "out" of a program called "Sequencer"

    return displayName;
}

std::vector<PortState> MidiInputs::ports() const
{
    std::vector<PortState> result;
    const auto live = livePorts();

    for (auto& p : live)
    {
        PortState s;
        s.displayName = p.name.displayName;
        s.portName = p.name.portName;
        s.deviceName = p.name.deviceName;
        s.handle = p.handle;
        s.present = true;

        const auto identity = identityOf (p.name);
        const bool identityWanted = std::any_of (wanted.begin(), wanted.end(),
                                                 [&] (auto& w) { return identityOf (w) == identity; });
        const auto namesakes = livePortsNamed (live, p.name).size();

        if (auto o = open.find (p.handle); o != open.end())
        {
            s.open = true;
            s.id = o->second->id;
        }
        // A namesake's tick shows only on the port that is open, or on the only port so named.
        // A held input's namesake shows unticked: it is not what the person picked.
        const bool isHeld = held.count (identity) != 0;
        s.wanted = s.open || (identityWanted && namesakes == 1 && ! isHeld);

        if (auto e = openErrors.find (p.handle); e != openErrors.end())
            s.error = e->second;
        else if (isHeld && ! s.open)
            s.error = describeHeld (labelFor (p.name));
        else if (auto a = ambiguous.find (identity); a != ambiguous.end() && ! s.open)
            s.error = a->second;

        result.push_back (std::move (s));
    }

    // Wanted inputs that are not here now are listed too, so the person sees they are waiting for them.
    for (auto& w : wanted)
        if (livePortsNamed (live, w).empty())
        {
            PortState waiting;
            waiting.displayName = w.displayName;
            waiting.portName = w.portName;
            waiting.deviceName = w.deviceName;
            waiting.wanted = true;
            result.push_back (std::move (waiting));
        }

    for (auto& s : result)
        s.label = labelFor ({ s.displayName, s.portName, s.deviceName });
    return result;
}

void MidiInputs::closeAll()
{
    open.clear();   // each input closes as it goes
}

} // namespace informant
