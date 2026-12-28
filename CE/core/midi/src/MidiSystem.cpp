// MidiSystem.cpp — MidiSystem on libremidi: what MidiInputs.cpp and MidiOutputs.cpp did with it
// themselves before, moved here. Two differences: a port's open failure is told in its own words
// (its error, else what it said), never in the observer's; and a system that cannot start is told by
// the first error it gave, not the last. What the observer says later is still a note (systemNote).

#include "cm/MidiSystem.h"

#include <libremidi/libremidi.hpp>

#include <algorithm>
#include <mutex>
#include <variant>

namespace cm
{

namespace
{

PortName namesOf (const libremidi::port_information& p)
{
    return { p.display_name, p.port_name, p.device_name };
}

std::string handleOf (const libremidi::port_information& p)
{
    return handleFor (static_cast<unsigned long long> (p.port), p.port_name);
}

// Other programs (a patchbay, aconnect, a DAW) show the client's name; libremidi's own default is
// "libremidi client". Only some MIDI systems have a client name, hence the check.
template <typename Variant>
Variant withClientName (Variant config, const std::string& name)
{
    std::visit ([&] (auto& c)
    {
        if constexpr (requires { c.client_name = std::string(); })
            c.client_name = name;
    }, config);
    return config;
}

std::string errorText (const stdx::error& e)
{
    auto message = e.message();
    return { message.data(), message.size() };
}

// What the port's object said through on_error, kept for as long as the object lives.
struct Said
{
    std::mutex lock;
    std::string text;
    void set (std::string_view t)   { std::lock_guard g (lock); text = std::string (t); }
    std::string get()               { std::lock_guard g (lock); return text; }
};

// Why an open did not work: libremidi's own error, else what it said, else a plain sentence.
template <typename Port>
std::string whyNotOpen (const stdx::error& err, const Port& port, Said& said)
{
    std::string detail;
    if (err.is_set())
        detail = errorText (err);
    else if (! port.is_port_open())
        detail = "the MIDI system did not open it";
    if (detail == "the MIDI system did not open it")
        if (auto s = said.get(); ! s.empty())
            detail = s;
    return detail;
}

class LibremidiInput : public MidiSystem::Input
{
public:
    std::shared_ptr<Said> said = std::make_shared<Said>();
    std::unique_ptr<libremidi::midi_in> in;
    ~LibremidiInput() override
    {
        if (in)
            in->close_port();
    }
};

class LibremidiOutput : public MidiSystem::Output
{
public:
    std::shared_ptr<Said> said = std::make_shared<Said>();
    std::unique_ptr<libremidi::midi_out> out;
    ~LibremidiOutput() override
    {
        if (out)
            out->close_port();
    }
    std::string send (std::span<const uint8_t> bytes) override
    {
        if (! out || ! out->is_port_open())
            return "not open";
        if (auto err = out->send_message (bytes.data(), bytes.size()); err.is_set())
            return errorText (err);
        return {};
    }
};

class LibremidiSystem : public MidiSystem
{
public:
    LibremidiSystem (std::string client) : clientName (std::move (client)) {}

    std::string clientName;
    std::unique_ptr<libremidi::observer> observer;

    std::vector<LivePort> inputs() const override
    {
        std::vector<LivePort> live;
        for (auto& p : observer->get_input_ports())
            live.push_back ({ handleOf (p), namesOf (p) });
        return live;
    }

    std::vector<LivePort> outputs() const override
    {
        std::vector<LivePort> live;
        for (auto& p : observer->get_output_ports())
            live.push_back ({ handleOf (p), namesOf (p) });
        return live;
    }

    template <typename Ports>
    static auto find (const Ports& available, const LivePort& port)
    {
        return std::find_if (available.begin(), available.end(), [&] (auto& p)
        {
            return handleOf (p) == port.handle && identityOf (namesOf (p)) == identityOf (port.name);
        });
    }

    std::unique_ptr<Input> openInput (const LivePort& port, OnMessage onMessage, std::string& detail) override
    {
        detail.clear();
        // libremidi opens an input_port, so take the one listed now with this handle and these names.
        auto available = observer->get_input_ports();
        auto found = find (available, port);
        if (found == available.end())
            return {};   // gone since it was listed

        auto result = std::make_unique<LibremidiInput>();
        libremidi::input_configuration config;
        config.on_message = [onMessage = std::move (onMessage)] (libremidi::message&& m)
        {
            onMessage (std::move (m.bytes));
        };
        config.on_error = [said = result->said] (std::string_view text, const libremidi::source_location&) { said->set (text); };
        config.ignore_sysex = false;
        config.ignore_timing = false;    // MessageQueue filters Clock, so the switch can bring it back
        config.ignore_sensing = false;   // and Active Sensing

        try
        {
            result->in = std::make_unique<libremidi::midi_in> (config, withClientName (libremidi::midi_in_configuration_for (*observer), clientName));
            detail = whyNotOpen (result->in->open_port (*found, clientName), *result->in, *result->said);
        }
        catch (const std::exception& e)
        {
            detail = e.what();
        }
        if (! detail.empty() || ! result->in || ! result->in->is_port_open())
        {
            if (detail.empty())
                detail = "the MIDI system did not open it";
            return {};
        }
        return result;
    }

    std::unique_ptr<Output> openOutput (const LivePort& port, std::string& detail) override
    {
        detail.clear();
        auto available = observer->get_output_ports();
        auto found = find (available, port);
        if (found == available.end())
            return {};   // gone since it was listed

        auto result = std::make_unique<LibremidiOutput>();
        libremidi::output_configuration config;
        config.on_error = [said = result->said] (std::string_view text, const libremidi::source_location&) { said->set (text); };
        try
        {
            result->out = std::make_unique<libremidi::midi_out> (config, withClientName (libremidi::midi_out_configuration_for (*observer), clientName));
            detail = whyNotOpen (result->out->open_port (*found, clientName), *result->out, *result->said);
        }
        catch (const std::exception& e)
        {
            detail = e.what();
        }
        if (! detail.empty() || ! result->out || ! result->out->is_port_open())
        {
            if (detail.empty())
                detail = "the MIDI system did not open it";
            return {};
        }
        return result;
    }
};

} // namespace

int MidiSystem::defaultApi()
{
    return static_cast<int> (libremidi::midi1::default_api());
}

MidiSystem::Factory MidiSystem::libremidi()
{
    return [] (int apiValue, const std::string& clientName, Callbacks callbacks, std::string& problem) -> std::unique_ptr<MidiSystem>
    {
        problem.clear();
        auto system = std::make_unique<LibremidiSystem> (clientName);

        // What the observer says while it is made is why it cannot be used; afterwards, a note.
        auto firstError = std::make_shared<Said>();
        libremidi::observer_configuration config;
        config.on_error = [firstError, said = callbacks.said] (std::string_view text, const libremidi::source_location&)
        {
            if (firstError->get().empty())
                firstError->set (text);
            if (said)
                said (std::string (text));
        };
        config.on_warning = [said = callbacks.said] (std::string_view text, const libremidi::source_location&)
        {
            if (said)
                said (std::string (text));
        };
        config.track_hardware = true;
        config.track_virtual = true;     // loopMIDI and other virtual cables are what people test with
        config.notify_in_constructor = false;
        config.input_added    = [c = callbacks.inputsChanged]  (const libremidi::input_port&)  { if (c) c(); };
        config.input_removed  = [c = callbacks.inputsChanged]  (const libremidi::input_port&)  { if (c) c(); };
        config.output_added   = [c = callbacks.outputsChanged] (const libremidi::output_port&) { if (c) c(); };
        config.output_removed = [c = callbacks.outputsChanged] (const libremidi::output_port&) { if (c) c(); };

        try
        {
            system->observer = std::make_unique<libremidi::observer> (
                config, withClientName (libremidi::observer_configuration_for (static_cast<libremidi::API> (apiValue)), clientName));
        }
        catch (const std::exception& e)
        {
            problem = e.what();
            return {};
        }
        if (auto said = firstError->get(); ! said.empty())
        {
            problem = said;
            return {};
        }
        return system;
    };
}

} // namespace cm
