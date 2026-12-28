// A bulk dump send: a dry run cuts the dump into chunks and sends nothing; a real one sends each
// chunk, as poll() finds it due.
#include "DeviceService.h"
#include <cm/TestMidiSystem.h>
#include <cv/Json.h>
#include <cstdlib>
#include <iostream>
#include <map>

int main()
{
    auto world = cm::test::TestMidiWorld::make();
    auto output = world->addDestination ({"Synth", "Out", "Test"});
    std::string error;
    auto midi = world->factory() (0, "Test", {}, error);
    std::map<std::string, cv::Value> replies;
    conspire::device::DeviceService service (*midi, [&] (auto& name, auto& value) { replies[name] = value; });
    service.addProfile (cv::parse (R"({"id":"bulk-test","name":"Bulk test"})"));
    service.handle ("listMidiDestinations", {});
    cv::Object mapping;
    mapping.set ("profileId", "bulk-test");
    for (const auto& port : replies.at ("midiDestinationsListed").find ("destinations")->asArray())
        if (port.find ("type")->asString() == "hardwareOutput") mapping.set ("midiDestination", port);
    service.handle ("setDeviceRoleMapping", mapping);

    const auto check = [] (bool ok, const char* what) { if (! ok) { std::cerr << what << '\n'; std::exit (1); } };
    service.handle ("startBulkDumpSend", cv::parse (R"({"bulkSendId":"a","hex":"F0 41 10 00 11 22 33 F7","chunkSizeBytes":4})"));
    const auto& preview = replies.at ("bulkDumpSendStarted");
    check (preview.find ("status")->asString() == "preview" && preview.find ("totalChunks")->asInt() == 2, "dry run previews two chunks");
    check (preview.find ("chunks")->asArray().at (1).find ("hex")->asString() == "11 22 33 F7", "second chunk");
    service.poll();
    check (world->heard (output).empty(), "a dry run sends nothing");

    service.handle ("startBulkDumpSend", cv::parse (R"({"bulkSendId":"b","hex":"F0 41 10 00 11 22 33 F7","chunkSizeBytes":4,"chunkDelayMs":0,"dryRun":false})"));
    check (replies.at ("bulkDumpSendStarted").find ("status")->asString() == "running", "a real send runs");
    service.poll();
    service.poll();
    const auto heard = world->heard (output);
    check (heard.size() == 2 && heard[0] == std::vector<uint8_t> {0xf0, 0x41, 0x10, 0x00}
           && heard[1] == std::vector<uint8_t> {0x11, 0x22, 0x33, 0xf7}, "both chunks sent");
    check (replies.at ("bulkDumpSendUpdated").find ("status")->asString() == "complete", "send complete");
    service.handle ("getBulkDumpSends", {});
    check (replies.at ("bulkDumpSends").asArray().size() == 2, "both sends listed");
}
