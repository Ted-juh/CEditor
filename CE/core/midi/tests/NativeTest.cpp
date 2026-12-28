#include "../src/Native.h"
#include <iostream>
#include <thread>

int main (int argc, char**)
{
    using namespace cm;
    using Bytes = std::vector<uint8_t>;
    std::vector<Bytes> got;
    nativeMidi::Stream stream ([&] (Bytes&& data) { got.push_back (std::move (data)); });
    stream.feed (Bytes { 1, 0x90, 60, 0xf8, 64, 61, 0, 0xf0, 0x7d });
    stream.feed (Bytes { 1, 0xfa, 2, 0xf7, 3, 4, 0xc0, 8, 9, 0xf2, 1, 2, 3, 4 });
    stream.feed (Bytes { 0xf0, 0, 0x80, 60, 0, 0xf6 });
    if (got != std::vector<Bytes> { { 0xf8 }, { 0x90, 60, 64 }, { 0x90, 61, 0 },
                                    { 0xfa }, { 0xf0, 0x7d, 1, 2, 0xf7 }, { 0xc0, 8 },
                                    { 0xc0, 9 }, { 0xf2, 1, 2 }, { 0x80, 60, 0 }, { 0xf6 } })
        return 1;

    Bytes dump (65538, 0x42);
    dump.front() = 0xf0;
    dump.back() = 0xf7;
    auto blocks = std::span<const uint8_t> (dump);
    got.clear();
    while (! blocks.empty())
    {
        auto n = std::min<size_t> (1024, blocks.size());
        stream.feed (blocks.first (n));
        blocks = blocks.subspan (n);
    }
    if (got.size() != 1 || got.front() != dump) return 6;

    nativeMidi::Ports last;
    int changes = 0;
    auto notify = [&] { ++changes; };
    auto endpoint = nativeMidi::alsaPort (128, 3, { "out", "out", "first" });
    if (endpoint.live.handle != "12884902016\nout" || endpoint.address != 0x8003) return 8;
    nativeMidi::update (last, { endpoint }, notify);
    nativeMidi::update (last, { endpoint }, notify);
    endpoint.live.name.deviceName = "second";
    nativeMidi::update (last, { endpoint }, notify);
    nativeMidi::update (last, {}, notify);
    if (changes != 3 || ! last.empty()) return 7;

    struct Fake : nativeMidi::System
    {
        uint32_t address = 2;
        nativeMidi::Ports scan (bool) const override
        {
            return { nativeMidi::corePort (address, -2, { "a", "b", "c" }) };
        }
        std::unique_ptr<Output> connect (uint32_t id) override
        {
            throw std::runtime_error (id == address ? "busy" : "stale address");
        }
    } fake;
    auto port = fake.outputs().front();
    if (port.handle != "4294967294\nb") return 9;
    fake.address = 77; // CoreMIDI reassigned the endpoint since we listed it.
    std::string problem;
    if (fake.openOutput (port, problem) || problem != "busy") return 2;
    port.name.deviceName = "changed";
    if (fake.openOutput (port, problem) || ! problem.empty()) return 3;

    // Opt-in smoke test. Never open or transmit to a user's device.
    if (argc > 1)
    {
        auto midi = MidiSystem::native() (MidiSystem::defaultApi(), "MIDI check", { []{}, []{}, {} }, problem);
        std::cout << MidiSystem::apiName() << " " << MidiSystem::apiDisplayName() << " ";
        if (! midi)
        {
            std::cout << problem << '\n';
            return problem.empty() ? 4 : 5;
        }
        std::cout << midi->inputs().size() << " inputs, " << midi->outputs().size() << " outputs\n";
        std::this_thread::sleep_for (std::chrono::milliseconds (600));
    }
}
