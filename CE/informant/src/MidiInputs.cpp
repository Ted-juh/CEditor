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
};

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

MidiInputs::MidiInputs (MessageQueue& q, std::function<void()> changed)
    : queue (q), portsChanged (std::move (changed))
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
    errors.clear();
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

std::string MidiInputs::openPort (const PortName& name)
{
    if (! observer)
        return problem;

    const auto key = keyOf (name);
    if (open.count (key) != 0)
        return {};

    // The same port, as the MIDI system lists it now: by its system name first, since two ports
    // can share a display name ("USB MIDI Interface" twice), then by what the person saw.
    auto available = observer->get_input_ports();
    auto found = std::find_if (available.begin(), available.end(),
                               [&] (auto& p) { return p.port_name == name.portName && p.display_name == name.displayName; });
    if (found == available.end())
        found = std::find_if (available.begin(), available.end(),
                              [&] (auto& p) { return p.display_name == name.displayName; });
    if (found == available.end())
        return {};   // not present now; reopened when it comes back

    auto entry = std::make_unique<Open>();
    entry->id = nextId++;

    libremidi::input_configuration config;
    config.on_message = [&q = queue, id = entry->id] (libremidi::message&& m)
    {
        q.push (id, std::span<const uint8_t> (m.bytes.data(), m.bytes.size()));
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
        auto message = describeOpenFailure (currentApiName(), name.displayName, detail);
        errors[key] = message;
        return message;
    }

    errors.erase (key);
    open[key] = std::move (entry);
    return {};
}

std::string MidiInputs::setPortWanted (const PortName& name, bool shouldBeWanted)
{
    const auto key = keyOf (name);
    auto it = std::find_if (wanted.begin(), wanted.end(), [&] (auto& p) { return keyOf (p) == key; });

    if (shouldBeWanted)
    {
        if (it == wanted.end())
            wanted.push_back (name);
        return openPort (name);
    }

    if (it != wanted.end())
        wanted.erase (it);
    errors.erase (key);
    if (auto o = open.find (key); o != open.end())
    {
        o->second->in->close_port();
        open.erase (o);
    }
    return {};
}

void MidiInputs::reconcile()
{
    if (! observer)
        return;

    auto available = observer->get_input_ports();
    auto isPresent = [&] (const std::string& key)
    {
        return std::any_of (available.begin(), available.end(),
                            [&] (auto& p) { return keyOf ({ p.display_name, p.port_name }) == key; });
    };

    // Close what has gone. Its "wanted" stays, so it opens again when it comes back.
    for (auto it = open.begin(); it != open.end();)
    {
        if (! isPresent (it->first))
        {
            it->second->in->close_port();
            it = open.erase (it);
        }
        else
        {
            ++it;
        }
    }

    for (auto& w : wanted)
        if (open.count (keyOf (w)) == 0 && isPresent (keyOf (w)))
            openPort (w);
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

std::string MidiInputs::labelFor (const std::string& displayName, const std::string& portName)
{
    const auto suffix = ":" + displayName;
    if (! displayName.empty() && portName.size() > suffix.size()
         && portName.compare (portName.size() - suffix.size(), suffix.size(), suffix) == 0)
        return portName.substr (0, portName.size() - suffix.size()) + ": " + displayName;
    return displayName;
}

std::vector<PortState> MidiInputs::ports() const
{
    std::vector<PortState> result;
    if (observer)
    {
        for (auto& p : observer->get_input_ports())
        {
            PortState s;
            s.displayName = p.display_name;
            s.portName = p.port_name;
            s.present = true;
            result.push_back (std::move (s));
        }
    }

    // Wanted ports that are not here now are listed too, so the person sees they are waiting for them.
    for (auto& w : wanted)
        if (std::none_of (result.begin(), result.end(), [&] (auto& s) { return keyOf ({ s.displayName, s.portName }) == keyOf (w); }))
        {
            PortState waiting;
            waiting.displayName = w.displayName;
            waiting.portName = w.portName;
            result.push_back (std::move (waiting));
        }

    for (auto& s : result)
    {
        const auto key = keyOf ({ s.displayName, s.portName });
        s.label = labelFor (s.displayName, s.portName);
        s.wanted = std::any_of (wanted.begin(), wanted.end(), [&] (auto& w) { return keyOf (w) == key; });
        if (auto o = open.find (key); o != open.end())
        {
            s.open = true;
            s.id = o->second->id;
        }
        if (auto e = errors.find (key); e != errors.end())
            s.error = e->second;
    }
    return result;
}

void MidiInputs::closeAll()
{
    for (auto& [key, entry] : open)
        if (entry->in)
            entry->in->close_port();
    open.clear();
}

} // namespace informant
