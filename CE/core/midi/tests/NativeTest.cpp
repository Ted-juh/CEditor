#include "../src/QueuedOutput.h"
#ifdef __linux__
#include "../src/AlsaWrite.h"
#endif
#include <iostream>
#include <thread>

int main (int argc, char**)
{
    using namespace cm;
#ifdef __linux__
    // A temporary full queue must neither skip a fragment nor resend the prefix.
    std::atomic<bool> cancelled { false };
    std::vector<int> attempts;
    for (int part : { 1, 2, 3 })
    {
        int rc = nativeMidi::writeAlsaEvent (cancelled, [&]
        {
            attempts.push_back (part);
            return part == 2 && attempts.size() < 4 ? -EAGAIN : 1;
        });
        if (rc != 1) return 16;
    }
    if (attempts != std::vector<int> { 1, 2, 2, 2, 3 }) return 17;
    int calls = 0;
    if (nativeMidi::writeAlsaEvent (cancelled, [&] { ++calls; return -ENODEV; }) != -ENODEV
        || calls != 1) return 18;
    if (nativeMidi::writeAlsaEvent (cancelled, [] { return -EAGAIN; },
                                    std::chrono::milliseconds (0)) != -ETIMEDOUT) return 19;
    if (nativeMidi::writeAlsaEvent (cancelled, [&] { ++calls; cancelled = true; return -EAGAIN; })
        != -ECANCELED || calls != 2) return 20;
#endif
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

    nativeMidi::SysExSend send;
    if (! send.fragment (Bytes { 0xf0, 0x41, 0x10, 0 })
        || send.fragment (Bytes { 0xf8 })
        || ! send.fragment (Bytes { 0x11, 0x22, 0x33 })
        || ! send.fragment (Bytes { 0xf7 }) || send.active
        || ! send.fragment (Bytes { 0xf0, 0x7d, 0xf7 }) || send.active
        || send.fragment (Bytes { 0x90, 60, 100 })) return 10;

    int warnings = 0;
    got.clear();
    nativeMidi::Stream bounded ([&] (Bytes&& data) { got.push_back (std::move (data)); },
                                [&] (const std::string&) { ++warnings; });
    Bytes oversized (4 * 1024 * 1024 + 1, 0);
    oversized.front() = 0xf0;
    oversized.back() = 0xf7;
    bounded.feed (oversized);
    bounded.feed (oversized);
    bounded.feed (Bytes { 0x90, 60, 1 });
    if (warnings != 1 || got != std::vector<Bytes> { { 0x90, 60, 1 } }) return 11;
    got.clear();
    oversized.pop_back();
    oversized.back() = 0xf7;
    bounded.feed (oversized);
    if (got.size() != 1 || got.front() != oversized) return 12;

    struct Slow : MidiSystem::Output
    {
        std::promise<void> started, release;
        std::string send (std::span<const uint8_t> data) override
        {
            if (data.size() == 1) return "driver error";
            started.set_value();
            release.get_future().wait();
            return {};
        }
    };
    {
        auto slow = std::make_unique<Slow>();
        auto* driver = slow.get();
        nativeMidi::QueuedOutput queue (std::move (slow), {});
        auto accepted = queue.send (Bytes (8 * 1024 * 1024, 1));
        if (! accepted.empty()) return 13;
        auto status = driver->started.get_future().wait_for (std::chrono::seconds (3));
        auto busy = queue.send (Bytes { 0xf8 });
        driver->release.set_value();
        if (status != std::future_status::ready || busy != "output busy") return 14;
        // Wait for the first message to leave the byte budget.
        auto until = std::chrono::steady_clock::now() + std::chrono::seconds (3);
        std::string result;
        do
        {
            result = queue.sendAndWait (Bytes { 0xf8 });
            std::this_thread::yield();
        } while (result == "output busy" && std::chrono::steady_clock::now() < until);
        if (result != "driver error") return 15;
    }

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
