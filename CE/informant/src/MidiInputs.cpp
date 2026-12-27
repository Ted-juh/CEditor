#include "MidiInputs.h"

#include <libremidi/libremidi.hpp>

#include <algorithm>
#include <variant>

namespace informant
{

struct MidiInputs::Open
{
    std::unique_ptr<libremidi::midi_in> in;
    int id = 0;
    std::string identity;   // identityOf the names it had when opened
};

static PortName namesOf (const libremidi::input_port& p)
{
    return { p.display_name, p.port_name, p.device_name };
}

static std::string handleOf (const libremidi::input_port& p)
{
    return handleFor (static_cast<unsigned long long> (p.port), p.port_name);
}

// Other programs (a patchbay, aconnect, a DAW) show the client's name; libremidi's own default is
// "libremidi client". Only some MIDI systems have a client name, hence the check.
template <typename Variant>
static Variant withClientName (Variant config)
{
    std::visit ([] (auto& c)
    {
        if constexpr (requires { c.client_name = std::string(); })
            c.client_name = "INFOrmant";
    }, config);
    return config;
}

static std::string errorText (const stdx::error& e)
{
    auto message = e.message();
    return { message.data(), message.size() };
}

MidiInputs::MidiInputs (MessageQueue& q, std::function<void()> changed, Forward f)
    : queue (q), portsChanged (std::move (changed)), forward (std::move (f))
{
}

MidiInputs::~MidiInputs()
{
    closeAll();
    observer.reset();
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
    observer.reset();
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
        lastErrorText.clear();
        observerText.clear();
    }

    libremidi::observer_configuration config;
    config.on_error = [this] (std::string_view text, const libremidi::source_location&)
    {
        std::lock_guard lock (errorTextLock);
        lastErrorText = std::string (text);
        observerText = std::string (text);
    };
    config.on_warning = [this] (std::string_view text, const libremidi::source_location&)
    {
        std::lock_guard lock (errorTextLock);
        observerText = std::string (text);
    };
    config.track_hardware = true;
    config.track_virtual = true;     // loopMIDI and other virtual cables are what people test with
    config.notify_in_constructor = false;
    config.input_added   = [this] (const libremidi::input_port&) { if (portsChanged) portsChanged(); };
    config.input_removed = [this] (const libremidi::input_port&) { if (portsChanged) portsChanged(); };

    try
    {
        observer = std::make_unique<libremidi::observer> (config, withClientName (libremidi::observer_configuration_for (api)));
    }
    catch (const std::exception& e)
    {
        observer.reset();
        problem = e.what();
    }

    {
        std::lock_guard lock (errorTextLock);
        if (! lastErrorText.empty() && problem.empty())
            problem = lastErrorText;
    }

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
    std::vector<LivePort> live;
    if (observer)
        for (auto& p : observer->get_input_ports())
            live.push_back ({ handleOf (p), namesOf (p) });
    return live;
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
    if (! observer)
        return problem;
    if (open.count (port.handle) != 0)
        return {};

    // libremidi opens an input_port, so take the one listed now with this handle and these names.
    auto available = observer->get_input_ports();
    auto found = std::find_if (available.begin(), available.end(), [&] (auto& p)
    {
        return handleOf (p) == port.handle && identityOf (namesOf (p)) == identityOf (port.name);
    });
    if (found == available.end())
        return {};   // gone since it was listed; reopened when it comes back

    auto entry = std::make_unique<Open>();
    entry->id = nextId++;
    entry->identity = identityOf (port.name);

    libremidi::input_configuration config;
    config.on_message = [&q = queue, &f = forward, id = entry->id] (libremidi::message&& m)
    {
        const std::span<const uint8_t> bytes (m.bytes.data(), m.bytes.size());
        if (f)
            f (id, bytes);
        q.push (id, std::move (m.bytes));
    };
    config.on_error = [this] (std::string_view text, const libremidi::source_location&)
    {
        std::lock_guard lock (errorTextLock);
        lastErrorText = std::string (text);
    };
    config.ignore_sysex = false;
    config.ignore_timing = false;    // MessageQueue filters Clock, so the switch can bring it back
    config.ignore_sensing = false;   // and Active Sensing

    {
        std::lock_guard lock (errorTextLock);
        lastErrorText.clear();
    }

    std::string detail;
    try
    {
        entry->in = std::make_unique<libremidi::midi_in> (config, withClientName (libremidi::midi_in_configuration_for (*observer)));
        if (auto err = entry->in->open_port (*found, "INFOrmant"); err.is_set())
            detail = errorText (err);
        else if (! entry->in->is_port_open())
            detail = "the MIDI system did not open it";
    }
    catch (const std::exception& e)
    {
        detail = e.what();
    }

    if (! detail.empty() || ! entry->in || ! entry->in->is_port_open())
    {
        {
            std::lock_guard lock (errorTextLock);
            if (detail.empty() || detail == "the MIDI system did not open it")
                if (! lastErrorText.empty())
                    detail = lastErrorText;
        }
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
    {
        if (o->second->in)
            o->second->in->close_port();
        open.erase (o);
    }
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
    if (! observer)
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
    for (auto& [handle, entry] : open)
        if (entry->in)
            entry->in->close_port();
    open.clear();
}

} // namespace informant
