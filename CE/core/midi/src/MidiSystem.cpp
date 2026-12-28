#include "Native.h"

namespace cm
{
namespace nativeMidi
{
template<class Open>
static auto checked (const LivePort& wanted, const Ports& live, std::string& detail, Open open)
    -> decltype (open (Id{}))
{
    detail.clear();
    for (auto& p : live)
        if (wanted.handle == p.handle && wanted.name == p.name)
        {
            try { return open (static_cast<Id> (std::stoul (p.handle))); }
            catch (const std::exception& e) { detail = e.what(); }
            break;
        }
    return {};
}

std::unique_ptr<Input> System::openInput (const LivePort& p, Receive fn, std::string& detail)
{
    return checked (p, inputs(), detail, [&] (Id id) { return listen (id, std::move (fn)); });
}

std::unique_ptr<Output> System::openOutput (const LivePort& p, std::string& detail)
{
    return checked (p, outputs(), detail, [&] (Id id) { return connect (id); });
}
}

MidiSystem::Factory MidiSystem::native()
{
    return [] (int api, const std::string& name, Callbacks callbacks, std::string& problem)
        -> std::unique_ptr<MidiSystem>
    {
        problem.clear();
        if (api != defaultApi()) problem = "Unsupported MIDI API";
        else
            try { return nativeMidi::start (name, std::move (callbacks)); }
            catch (const std::exception& e) { problem = e.what(); }
        return {};
    };
}

int MidiSystem::defaultApi() { return 1; }

std::unique_ptr<MidiSystem> MidiSystem::offline()
{
    return std::make_unique<nativeMidi::System>();
}
}
