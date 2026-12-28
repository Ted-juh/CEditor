#include "DeviceService.h"
#include <cm/TestMidiSystem.h>
#include <cv/Json.h>
#include <fstream>
#include <iostream>
#include <stdexcept>

int main (int argc, char** argv)
try
{
    if (argc != 2) return 1;
    auto world = cm::test::TestMidiWorld::make();
    auto input = world->addSource ({"GAIA", "In", "Test"});
    std::string error;
    auto midi = world->factory() (0, "Test", {}, error);
    cv::Value inputs, runtime, reply;
    conspire::device::DeviceService service (*midi, [&] (auto& name, auto& value)
    {
        if (name == "midiInputsListed") inputs = value;
        if (name == "deviceRuntimeState") runtime = value;
        if (name == "incomingMidiIngested") reply = value;
    });
    std::ifstream in (argv[1]);
    service.addProfile (cv::parse (std::string {std::istreambuf_iterator<char> (in), {}}));
    service.handle ("listMidiInputs", {});
    cv::Object mapping;
    mapping.set ("profileId", "roland-gaia-sh01");
    mapping.set ("midiInput", inputs.find ("inputs")->asArray().at (1));
    service.handle ("setDeviceRoleMapping", mapping);

    const auto send = [&] (std::vector<std::uint8_t> bytes, bool success)
    {
        reply = {};
        world->play (input, bytes);
        service.poll();
        if (!reply.find ("ok") || reply.find ("ok")->asBool() != success)
            throw std::runtime_error (cv::write (reply));
        if (success && !reply.find ("dumpId")->asString().empty())
            throw std::runtime_error ("Partial DT1 reported a complete dump");
    };
    const auto check = [&] (const char* key, int expected)
    {
        auto* role = runtime.find ("mainSynth");
        if (!role || !role->find (key) || role->find (key)->asInt() != expected)
            throw std::runtime_error (cv::write (runtime));
    };

    send ({0xf0,0x41,0x10,0,0,0x41,0x12,0x10,0,1,12,50,49,0xf7}, true);
    check ("tone1.filter.cutoff", 50);
    send ({0xf0,0x41,0x10,0,0,0x41,0x12,0x10,0,1,12,60,20,19,0xf7}, true);
    check ("tone1.filter.cutoff", 60);
    check ("tone1.filter.cutoffKeyfollow", 20);
    send ({0xf0,0x41,0x10,0,0,0x41,0x12,0x10,0,1,12,51,49,0xf7}, false); // bad checksum
    send ({0xf0,0x41,0x10,0,0,0x16,0x12,0x10,0,1,12,50,49,0xf7}, false); // wrong model
    send ({0xf0,0x41,0x10,0,0,0x41,0x12,0x10,0,1,62,50,127,0xf7}, false); // beyond tone
    send ({0xf0,0x41,0x10,0,0,0x41,0x12,1,0,0,4,1,122,0xf7}, false); // truncated master tune
    check ("tone1.filter.cutoff", 60);
}
catch (const std::exception& e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
