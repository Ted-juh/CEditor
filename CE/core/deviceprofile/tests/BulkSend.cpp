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

    service.handle ("startBulkDumpSend", cv::parse (R"({"bulkSendId":"b","hex":"F0 41 10 00 11 22 33 F7","chunkSizeBytes":4,"chunkDelayMs":0,"dryRun":false,"nakHex":"F0 41 15 F7","retries":1})"));
    check (replies.at ("bulkDumpSendStarted").find ("status")->asString() == "running", "a real send runs");
    service.poll();
    service.poll();
    const auto heard = world->heard (output);
    check (heard.size() == 2 && heard[0] == std::vector<uint8_t> {0xf0, 0x41, 0x10, 0x00}
           && heard[1] == std::vector<uint8_t> {0x11, 0x22, 0x33, 0xf7}, "both chunks sent");
    check (replies.at ("bulkDumpSendUpdated").find ("status")->asString() == "complete", "send complete");
    service.handle ("getBulkDumpSends", {});
    check (replies.at ("bulkDumpSends").asArray().size() == 2, "both sends listed");

    // While a send is between the chunks of a SysEx nothing else goes to its role: not a second send,
    // and not a parameter, which would land inside the dump.
    service.handle ("startBulkDumpSend", cv::parse (R"({"bulkSendId":"c","hex":"F0 41 10 00 11 22 33 F7","chunkSizeBytes":4,"chunkDelayMs":0,"dryRun":false,"nakHex":"F0 41 15 F7","retries":1})"));
    service.poll();
    service.handle ("startBulkDumpSend", cv::parse (R"({"bulkSendId":"d","hex":"F0 41 10 00 F7","dryRun":false})"));
    check (replies.at ("bulkDumpSendStarted").find ("ok")->asBool() == false, "one send at a time to a role");
    service.handle ("triggerRawMidiAction", cv::parse (R"({"profileId":"bulk-test","message":"B0 07 7F","dryRun":false})"));
    check (replies.at ("rawMidiActionTriggered").find ("ok")->asBool() == false, "nothing is sent inside an open SysEx");
    service.poll();
    check (world->heard (output).size() == 2, "the send's own two chunks and nothing between them");

    // A NAK is for the send that is waiting for its answer: send "b", finished and never answered,
    // would take it too and has a retry left, but is not sent again.
    service.handle ("ingestIncomingMidiMessage", cv::parse (R"({"hex":"F0 41 15 F7"})"));
    service.handle ("getBulkDumpSends", {});
    for (const auto& job : replies.at ("bulkDumpSends").asArray())
        check ((job.find ("status")->asString() == "running") == (job.find ("bulkSendId")->asString() == "c"), "only the waiting send is retried");

    // And once another send has gone to the role, "c" waits no longer: what looks like a NAK then
    // is not its answer, and does not fail it.
    service.poll();
    service.poll();
    service.handle ("startBulkDumpSend", cv::parse (R"({"bulkSendId":"e","hex":"F0 41 10 00 F7","chunkDelayMs":0,"dryRun":false})"));
    service.poll();
    service.handle ("ingestIncomingMidiMessage", cv::parse (R"({"hex":"F0 41 15 F7"})"));
    service.handle ("getBulkDumpSends", {});
    for (const auto& job : replies.at ("bulkDumpSends").asArray())
        if (job.find ("bulkSendId")->asString() == "c")
            check (job.find ("status")->asString() == "complete" && job.find ("ackStatus")->asString() == "retrying",
                   "a finished send stops waiting when a newer one has been sent");

    // The monitor goes out as what is new, and keeps only the start of a long message.
    service.handle ("getMidiMonitorEvents", {});
    check (replies.at ("midiMonitorEvents").find ("full")->asBool(), "a page that asks is sent the whole monitor");
    std::string dump = "F0";
    for (int i = 0; i < 1000; ++i) dump += " 01";
    replies.erase ("midiMonitorEvents");
    service.handle ("ingestIncomingMidiMessage", cv::parse ("{\"hex\":\"" + dump + " F7\"}"));
    const auto& news = replies.at ("midiMonitorEvents");
    check (! news.find ("full")->asBool() && news.find ("events")->asArray().size() == 1, "then only what is new");
    check (news.find ("events")->asArray().at (0).find ("hex")->asString().size() < 1000, "a long message is cut short in the monitor");
}
