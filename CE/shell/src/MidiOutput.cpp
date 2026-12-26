#include "MidiOutput.h"
#include "MidiInputs.h"
#include "Program.h"

#include <libremidi/libremidi.hpp>

#include <cctype>
#include <variant>

namespace moshell
{

static PortName namesOf (const libremidi::output_port& p)
{
    return { p.display_name, p.port_name, p.device_name };
}

static std::string handleOf (const libremidi::output_port& p)
{
    return handleFor (static_cast<unsigned long long> (p.port), p.port_name);
}

template <typename Variant>
static Variant withClientName (Variant config)
{
    std::visit ([] (auto& c)
    {
        if constexpr (requires { c.client_name = std::string(); })
            c.client_name = program().name;
    }, config);
    return config;
}

static std::string errorText (const stdx::error& e)
{
    auto message = e.message();
    return { message.data(), message.size() };
}

MidiOutput::MidiOutput (std::function<void()> changed) : portsChanged (std::move (changed)) {}

MidiOutput::~MidiOutput()
{
    closePort();
    observer.reset();
}

void MidiOutput::setApi (const std::string& apiName)
{
    closePort();
    observer.reset();
    held.clear();
    problem.clear();

    const auto compiled = libremidi::available_apis();
    auto api = libremidi::get_compiled_api_by_name (apiName);
    if (std::find (compiled.begin(), compiled.end(), api) == compiled.end())
        api = libremidi::midi1::default_api();
    this->apiName = std::string (libremidi::get_api_name (api));

    libremidi::observer_configuration config;
    config.track_hardware = true;
    config.track_virtual = true;
    config.notify_in_constructor = false;
    config.output_added   = [this] (const libremidi::output_port&) { if (portsChanged) portsChanged(); };
    config.output_removed = [this] (const libremidi::output_port&) { if (portsChanged) portsChanged(); };
    try
    {
        observer = std::make_unique<libremidi::observer> (config, withClientName (libremidi::observer_configuration_for (api)));
    }
    catch (const std::exception& e)
    {
        problem = "The outputs of this MIDI system cannot be listed (" + std::string (e.what()) + ").";
        return;
    }
    reconcile();
}

std::vector<LivePort> MidiOutput::livePorts() const
{
    std::vector<LivePort> live;
    if (observer)
        for (auto& p : observer->get_output_ports())
            live.push_back ({ handleOf (p), namesOf (p) });
    return live;
}

std::string MidiOutput::choose (const PortName& name, const std::string& handle)
{
    closePort();
    held.clear();
    wanted = name;
    problem.clear();
    if (name.portName.empty() && name.displayName.empty())
        return {};

    const auto live = livePorts();
    auto choice = choosePort (live, name, handle);
    if (choice.ambiguous)
        problem = MidiInputs::describeAmbiguous (MidiInputs::labelFor (name));
    else if (choice.port == nullptr)
        problem = "\"" + MidiInputs::labelFor (name) + "\" is not listed now. It opens when it comes back.";
    else
        problem = openPort (*choice.port);
    return problem;
}

void MidiOutput::reconcile()
{
    if (wanted.portName.empty() && wanted.displayName.empty())
        return;

    std::map<std::string, std::string> opened;
    if (out)
        opened[openHandle] = openIdentity;

    const auto live = livePorts();
    auto plan = planReconcile (live, { wanted }, opened, held);
    held = plan.held;
    if (! plan.close.empty())
        closePort();
    for (auto* port : plan.open)
        problem = openPort (*port);
    if (! plan.ambiguous.empty())
        problem = MidiInputs::describeAmbiguous (MidiInputs::labelFor (wanted));
    else if (! out && plan.held.count (identityOf (wanted)) != 0)
        problem = MidiInputs::describeHeld (MidiInputs::labelFor (wanted));
    else if (! out && livePortsNamed (live, wanted).empty())
        problem = "\"" + MidiInputs::labelFor (wanted) + "\" is not listed now. It opens when it comes back.";
}

std::string MidiOutput::openPort (const LivePort& live)
{
    closePort();
    if (! observer)
        return "No MIDI system is open.";
    for (auto& p : observer->get_output_ports())
    {
        if (handleOf (p) != live.handle)
            continue;
        try
        {
            libremidi::output_configuration config;
            auto port = std::make_unique<libremidi::midi_out> (config, withClientName (libremidi::midi_out_configuration_for (*observer)));
            if (auto err = port->open_port (p, program().name); err.is_set())
                return MidiInputs::describeOpenFailure (apiName, MidiInputs::labelFor (live.name), errorText (err));
            out = std::move (port);
            openHandle = live.handle;
            openIdentity = identityOf (live.name);
            return {};
        }
        catch (const std::exception& e)
        {
            return MidiInputs::describeOpenFailure (apiName, MidiInputs::labelFor (live.name), e.what());
        }
    }
    return "\"" + MidiInputs::labelFor (live.name) + "\" is not listed now.";
}

void MidiOutput::closePort()
{
    out.reset();
    openHandle.clear();
    openIdentity.clear();
}

bool MidiOutput::isOpen() const { return out != nullptr && out->is_port_open(); }

std::vector<OutputState> MidiOutput::ports() const
{
    std::vector<OutputState> result;
    const auto wantedIdentity = identityOf (wanted);
    for (auto& p : livePorts())
    {
        OutputState s;
        s.displayName = p.name.displayName;
        s.portName = p.name.portName;
        s.deviceName = p.name.deviceName;
        s.label = MidiInputs::labelFor (p.name);
        s.handle = p.handle;
        s.open = out != nullptr && p.handle == openHandle;
        s.chosen = s.open || ((! wanted.portName.empty() || ! wanted.displayName.empty()) && identityOf (p.name) == wantedIdentity && ! out);
        result.push_back (s);
    }
    return result;
}

std::string MidiOutput::send (const std::vector<std::uint8_t>& bytes)
{
    if (bytes.empty())
        return "There is nothing to send.";
    if (! isOpen())
        return problem.empty() ? std::string ("No MIDI output is open. Pick one first.") : problem;
    if (auto err = out->send_message (bytes.data(), bytes.size()); err.is_set())
        return "The message was not sent: " + errorText (err);
    return {};
}

std::vector<std::uint8_t> MidiOutput::bytesFromHex (const std::string& hex, std::string& error)
{
    error.clear();
    std::vector<std::uint8_t> bytes;
    std::string digits;
    for (char c : hex)
    {
        if (std::isspace (static_cast<unsigned char> (c)) || c == ',')
            continue;
        if (! std::isxdigit (static_cast<unsigned char> (c)))
        {
            error = "\"" + std::string (1, c) + "\" is not a hex digit.";
            return {};
        }
        digits += c;
    }
    if (digits.size() % 2 != 0)
    {
        error = "The hex has an odd number of digits.";
        return {};
    }
    for (size_t i = 0; i < digits.size(); i += 2)
        bytes.push_back (static_cast<std::uint8_t> (std::stoi (digits.substr (i, 2), nullptr, 16)));
    if (bytes.empty())
    {
        error = "There is nothing to send.";
        return {};
    }
    if (bytes.front() < 0x80)
    {
        error = "A message starts with a status byte (80 to FF).";
        return {};
    }
    if (bytes.front() == 0xF0 && bytes.back() != 0xF7)
    {
        error = "A SysEx message ends with F7.";
        return {};
    }
    if (bytes.size() > 65536)
    {
        error = "The message is longer than 64 KB.";
        return {};
    }
    return bytes;
}

} // namespace moshell
