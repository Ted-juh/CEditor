// MIDI-CI in CONspire's device service, held to what the old program sent and raised. The bytes below
// were captured from the old program's own MIDI-CI tests (its session against a responder over a
// loopback): its Discovery inquiry from MUID 5A 7B 4F 75, and the responder's reply to it.

#include "DeviceService.h"
#include "MidiCi.h"

#include <cm/TestMidiSystem.h>
#include <cv/Json.h>

#include <iostream>
#include <map>
#include <cstdio>

using Bytes = std::vector<std::uint8_t>;

int main()
{
    int failures = 0;
    const auto check = [&failures] (bool ok, const std::string& what, const std::string& got = {})
    {
        std::cout << (ok ? "[PASS] " : "[FAIL] ") << what << (ok || got.empty() ? "" : " (got " + got + ")") << "\n";
        if (! ok) ++failures;
    };
    const auto hex = [] (const Bytes& bytes)
    {
        std::string out;
        for (auto b : bytes) { char s[4]; std::snprintf (s, sizeof s, "%02X ", b); out += s; }
        return out;
    };

    // The old Discovery inquiry: from 5A 7B 4F 75 to everyone, version 2, us as 7D 00 00 with family,
    // model and revision zero, property exchange only, 512-byte SysEx, output path 0.
    const std::uint32_t oldMuid = 0x5a | 0x7b << 7 | 0x4f << 14 | 0x75 << 21;
    const Bytes oldInquiry { 0xf0, 0x7e, 0x7f, 0x0d, 0x70, 0x02, 0x5a, 0x7b, 0x4f, 0x75, 0x7f, 0x7f, 0x7f, 0x7f,
                             0x7d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                             0x08, 0x00, 0x04, 0x00, 0x00, 0x00, 0xf7 };
    const auto inquiry = conspire::device::MidiCiSession::discoveryInquiry (oldMuid);
    check (inquiry == oldInquiry, "a Discovery inquiry is the old one, byte for byte", hex (inquiry));

    // Through the service, as the page asks: a role mapped to a port each way, a Discovery, a reply.
    auto world = cm::test::TestMidiWorld::make();
    auto input = world->addSource ({ "Synth", "In", "Test" });
    auto output = world->addDestination ({ "Synth", "Out", "Test" });
    std::string error;
    auto midi = world->factory() (0, "Test", {}, error);
    std::map<std::string, std::vector<cv::Value>> heard;
    conspire::device::DeviceService service (*midi, [&heard] (const std::string& name, const cv::Value& value) { heard[name].push_back (value); });
    service.handle ("listMidiInputs", {});
    service.handle ("listMidiDestinations", {});
    cv::Object mapping;
    mapping.set ("midiInput", heard.at ("midiInputsListed").back().find ("inputs")->asArray().at (1));
    // The test world's port, not the simulated synth the list also offers.
    for (const auto& port : heard.at ("midiDestinationsListed").back().find ("destinations")->asArray())
        if (port.find ("type") != nullptr && port.find ("type")->asString() == "hardwareOutput")
            mapping.set ("midiDestination", port);
    service.handle ("setDeviceRoleMapping", mapping);
    service.handle ("requestMidiCiDiscovery", cv::Object { { "deviceRole", "mainSynth" } });
    const auto& started = heard.at ("midiCiDiscoveryStarted").back();
    const auto muid = std::uint32_t (started.find ("muid")->asInt());
    const auto sent = world->heard (output);
    check (! sent.empty() && sent.back() == conspire::device::MidiCiSession::discoveryInquiry (muid), "the service broadcasts it on the role's output",
           sent.empty() ? "nothing" : hex (sent.back()));

    // The responder's reply from the old test (manufacturer 42, family 01 00, model 02 00, revision
    // 01 00 00 00), sent to our MUID, saying it has profiles and no property exchange.
    Bytes reply { 0xf0, 0x7e, 0x7f, 0x0d, 0x71, 0x02, 0x6d, 0x11, 0x46, 0x31 };
    for (int i = 0; i < 4; ++i) reply.push_back (std::uint8_t ((muid >> (7 * i)) & 0x7f));
    for (int b : { 0x42, 0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x04, 0x00, 0x04, 0x00, 0x00, 0x00, 0x7f, 0xf7 })
        reply.push_back (std::uint8_t (b));
    world->play (input, reply);
    service.poll();
    const std::uint32_t device = 0x6d | 0x11 << 7 | 0x46 << 14 | 0x31 << 21;
    const auto expected = R"({"muid":)" + std::to_string (device)
        + R"(,"manufacturer":"42","family":"01 00","model":"02 00","version":"01 00 00 00","propertyExchange":false,)"
          R"("profiles":true,"role":"mainSynth","matchesProfile":false})";
    const auto found = heard.contains ("ciDiscovered") ? cv::write (heard.at ("ciDiscovered").back()) : std::string ("nothing");
    check (found == expected, "the reply is read into the ciDiscovered the old program raised", found);
    return failures;
}
