#include "DeviceService.h"
#include <cm/TestMidiSystem.h>
#include <cv/Json.h>
#include <fstream>
#include <iostream>
#include <map>

int main (int argc, char** argv)
{
    if (argc != 2) return 1;
    auto world = cm::test::TestMidiWorld::make();
    auto input = world->addSource ({"Synth", "In", "Test"});
    auto output = world->addDestination ({"Synth", "Out", "Test"});
    std::string error;
    auto midi = world->factory() (0, "Test", {}, error);
    std::map<std::string, cv::Value> replies;
    conspire::device::DeviceService service (*midi, [&] (auto& name, auto& value)
    {
        if (auto* problem = value.find ("error")) throw std::runtime_error (problem->asString());
        replies[name] = value;
    });
    std::ifstream in (argv[1]);
    service.addProfile (cv::parse (std::string {std::istreambuf_iterator<char> (in), {}}));
    service.handle ("listMidiInputs", {});
    service.handle ("listMidiDestinations", {});
    cv::Object mapping;
    mapping.set ("profileId", "test-sysex-synth");
    mapping.set ("midiInput", replies.at ("midiInputsListed").find ("inputs")->asArray().at (1));
    for (const auto& port : replies.at ("midiDestinationsListed").find ("destinations")->asArray())   // the test port, not the simulated synth
        if (port.find ("type") != nullptr && port.find ("type")->asString() == "hardwareOutput") mapping.set ("midiDestination", port);
    service.handle ("setDeviceRoleMapping", mapping);
    service.handle ("setDeviceParameter", cv::parse (R"({"parameterId":"filter.cutoff","value":64,"dryRun":false})"));
    if (world->heard (output).at (0) != std::vector<uint8_t>{0xf0,0x7d,0x10,0x20,0x40,0x60,0xf7}) return 2;
    world->play (input, {0xf0,0x7d,0x10,1,0x40,2,0x43,0xf7});
    service.poll();
    auto& runtime = replies.at ("deviceRuntimeState");
    std::cout << cv::write (runtime) << '\n';
    if (runtime.find ("mainSynth")->find ("osc.waveform")->asString() != "triangle") return 3;

    // Remapping the role keeps the ports it already has open: with the output now refusing a second
    // open (as a driver that lets one program hold a port does), the same mapping must still send.
    const int openBefore = world->openCount();
    world->setBusy (output, true);
    service.handle ("setDeviceRoleMapping", mapping);
    if (world->openCount() != openBefore) return 4;
    service.handle ("setDeviceParameter", cv::parse (R"({"parameterId":"filter.cutoff","value":65,"dryRun":false})"));
    if (world->heard (output).empty()) return 5;

    // A remap whose input has gone fails and leaves the role as it was: the output still sends.
    world->removeSource (input);
    try { service.handle ("setDeviceRoleMapping", mapping); return 6; } catch (const std::exception&) {}
    service.handle ("setDeviceParameter", cv::parse (R"({"parameterId":"filter.cutoff","value":66,"dryRun":false})"));
    if (world->heard (output).empty()) return 7;
    return 0;
}
