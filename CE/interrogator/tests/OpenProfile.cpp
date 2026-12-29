// A saved profile, put in a user profiles folder, is listed by the device service CONspire uses
// without a restart, and the simulated synth answers for it: the identity request, and for a profile
// that writes by address, a request read back from the defaults it holds.
//
//   InterrogatorOpenProfile <file.mo-device.json>

#include "DeviceService.h"
#include "../src/ProfileMidi.h"
#include <cv/Json.h>
#include <fstream>
#include <iostream>
#include <filesystem>

namespace fs = std::filesystem;

int main (int argc, char** argv)
{
    if (argc != 2) return 1;
    std::ifstream in (argv[1], std::ios::binary);
    auto profile = cv::parse (std::string {std::istreambuf_iterator<char> (in), {}});
    const auto id = profile.find ("id")->asString();

    std::string error;
    auto midi = interrogator::profileMidi ([] (int, const std::string&, cm::MidiSystem::Callbacks, std::string& problem)
    {
        problem = "No MIDI driver";
        return std::unique_ptr<cm::MidiSystem> {};
    }, error);
    if (! midi || error != "No MIDI driver" || ! midi->inputs().empty() || ! midi->outputs().empty()) return 12;
    std::vector<std::pair<std::string, cv::Value>> heard;
    conspire::device::DeviceService service (*midi, [&] (auto& name, auto& value) { heard.emplace_back (name, value); });

    // Started with the folder empty, as a program that was open before the save.
    auto folder = fs::temp_directory_path() / ("interrogator-open-" + std::to_string (std::hash<std::string> {} (argv[1])));
    fs::remove_all (folder);
    fs::create_directories (folder);
    service.setUserProfilesFolder (folder);
    service.loadProfiles (folder);
    fs::copy_file (argv[1], folder / (id + ".mo-device.json"));

    auto listed = [&]
    {
        heard.clear();
        service.handle ("listDeviceProfiles", {});
        for (auto& entry : heard.back().second.find ("profiles")->asArray())
            if (entry.find ("id")->asString() == id) return true;
        return false;
    };
    if (! listed()) { std::cerr << "not listed: " << id << '\n'; return 2; }

    // Advanced shows the engine's count and a pass/fail row for each test vector.
    if (const auto* tests = profile.find ("tests"))
    {
        cv::Object request;
        request.set ("profileId", id);
        service.handle ("runDeviceProfileTests", request);
        const auto& [event, report] = heard.back();
        const auto& vectors = tests->asArray();
        if (event != "deviceProfileTestsFinished" || !report.find ("total") || !report.find ("results")
            || report.find ("total")->asInt() != static_cast<int> (vectors.size())
            || report.find ("results")->asArray().size() != vectors.size())
        {
            std::cerr << "Missing profile test counts or results: " << cv::write (report) << '\n';
            return 10;
        }
        int passed = 0;
        for (std::size_t i = 0; i < vectors.size(); ++i)
        {
            const auto& row = report.find ("results")->asArray()[i];
            if (!row.find ("passed") || !row.find ("kind") || !row.find ("name")) return 11;
            if (row.find ("passed")->asBool()) ++passed;
        }
        if (report.find ("passed")->asInt() != passed) return 12;
        std::cout << passed << "/" << vectors.size() << " profile tests passed\n";
    }

    service.handle ("setDeviceRoleMapping", cv::parse (R"({"role":"mainSynth","profileId":")" + id
        + R"(","midiDestination":{"type":"simulatedDevice","id":"simulatedDevice"},"midiInput":{"type":"none"}})"));
    auto ask = [&] (const std::string& hex)
    {
        heard.clear();
        service.handle ("triggerRawMidiAction", cv::parse (R"({"deviceRole":"mainSynth","actionId":"check","dryRun":false,"message":")" + hex + "\"}"));
        service.poll();
        std::string replies;
        for (auto& [name, value] : heard)
        {
            if (auto* problem = value.find ("error"); problem && problem->isString()) std::cerr << name << ": " << problem->asString() << '\n';
            if (name == "midiInputMessage") replies += value.find ("hex")->asString() + '\n';
        }
        return replies;
    };

    auto identity = ask ("F0 7E 7F 06 01 F7");
    std::cout << "identity: " << identity;
    if (profile.find ("identity") && identity.find ("F0 7E") != 0) return 3;

    // GAIA: RQ1 for the patch name, twelve bytes at 10 00 00 00, holds its default "INIT PATCH  ".
    if (id == "roland-gaia-sh01")
    {
        auto name = ask ("F0 41 10 00 00 41 11 10 00 00 00 00 00 00 0C 64 F7");
        std::cout << "patch name: " << name;
        if (name.find ("49 4E 49 54 20 50 41 54 43 48") == std::string::npos) return 4;
    }
    fs::remove_all (folder);
    std::cout << "opened " << id << '\n';
    return 0;
}
