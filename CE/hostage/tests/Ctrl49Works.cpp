// The CTRL49 port, once: the page and graphics our own embed wrote are whole, byte for byte the
// files in tools/, and (once the whole service links) a broker whose discovery finds no keyboard
// keeps drawing the on-screen controls while searching.
#include "Ctrl49EmbeddedAssets.h"

#if HOSTAGE_CTRL49_BROKER_TEST
 #include "Ctrl49SurfaceBroker.h"
 #include "HostService.h"
 #include <cb/Values.h>
 #include "PlayerCreator.h" // the service's Options holds a player template
 #include <chrono>
 #include <filesystem>
 #include <thread>
#endif

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <memory>

namespace assets = conspire::ctrl49::assets;

namespace
{
int failures = 0;

void expect (bool ok, const std::string& what)
{
    if (! ok)
    {
        std::printf ("FAIL: %s\n", what.c_str());
        ++failures;
    }
}

void sameAsFile (const unsigned char* bytes, unsigned int size, const char* relative)
{
    const std::string path = std::string (HOSTAGE_CTRL49_ASSET_DIR) + "/" + relative;
    std::ifstream in (path, std::ios::binary);
    const std::vector<char> file ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>());
    expect (! file.empty() && file.size() == size, std::string (relative) + " has its size embedded");
    expect (file.size() == size && std::memcmp (file.data(), bytes, size) == 0,
            std::string (relative) + " is embedded byte for byte");
}
}

int main()
{
    // The sizes the old build's binary data had, and the files themselves.
    expect (assets::kHostagePageLuaSize == 122656, "page Lua size");
    expect (assets::kKnobStripPngSize == 7219, "knob strip size");
    expect (assets::kLiveKnobsPngSize == 149392, "live knobs size");
    expect (assets::kLiveNeonPngSize == 42389, "live neon size");
    expect (assets::kHostageLogoPngSize == 7029, "logo size");
    sameAsFile (assets::kHostagePageLua, assets::kHostagePageLuaSize, "ctrl49/Hostage_MultiKnob.lua");
    sameAsFile (assets::kKnobStripPng, assets::kKnobStripPngSize, "ctrl49/knob_strip.png");
    sameAsFile (assets::kLiveKnobsPng, assets::kLiveKnobsPngSize, "ctrl49/live_knobs.png");
    sameAsFile (assets::kLiveNeonPng, assets::kLiveNeonPngSize, "ctrl49/live_neon.png");
    sameAsFile (assets::kHostageLogoPng, assets::kHostageLogoPngSize, "ctrl49/hostage_logo.png");
    sameAsFile (assets::kHostageIconSvg, assets::kHostageIconSvgSize, "installer/hostage.svg");

#if HOSTAGE_CTRL49_BROKER_TEST
    {
        namespace host = conspire::host;
        namespace ctrl49 = conspire::ctrl49;
        const auto data = std::filesystem::temp_directory_path() / "hostage-ctrl49-test";
        std::filesystem::remove_all (data);
        host::InstrumentHostService::Options serviceOptions;
        serviceOptions.dataDirectory = data;
        serviceOptions.auditionOutOfProcess = false;
        host::InstrumentHostService service (serviceOptions);

        int looked = 0;
        double clock = 0.0;
        ctrl49::Ctrl49SurfaceBroker::Options options;
        options.discover = [&] { ++looked; return std::unique_ptr<ctrl49::Ctrl49SurfaceEndpoints>(); };
        bool painted = false;
        options.emit = [&] (const std::string& event, const cv::Value&)
        {
            if (event == "instrumentHostSurfaceScreen") painted = true;
        };
        options.now = [&] { return clock; };
        ctrl49::Ctrl49SurfaceBroker broker (service, options);
        for (int i = 0; i < 90; ++i)
        {
            broker.tick();
            clock += 1000.0 / 30.0;
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        }
        expect (broker.state() == ctrl49::Ctrl49SurfaceBroker::State::searching, "no keyboard: searching");
        expect (painted, "no keyboard: the app still receives a screen");
        expect (looked >= 1, "no keyboard: it looked");
        std::filesystem::remove_all (data);

        // HoSTage's own effect opens on its own page, a knob turns its setting and pad 1 switches it off.
        {
            using namespace conspire::values;
            host::InstrumentHostService::Options withEffects;
            withEffects.dataDirectory = data;
            withEffects.auditionOutOfProcess = false;
            withEffects.instantiate = [] (const std::string&, double, int, auto done) { done (nullptr, "no plug-ins here"); };
            host::InstrumentHostService rig (withEffects);
            std::string call;
            ctrl49::Ctrl49SurfaceBroker::Options shown = options;
            shown.emit = [&] (const std::string& event, const cv::Value& screen)
            {
                if (event == "instrumentHostSurfaceScreen") call = textOf (prop (screen, "call"));
            };
            ctrl49::Ctrl49SurfaceBroker keyboard (rig, shown);
            const auto send = [&] (std::vector<std::pair<const char*, cv::Value>> fields)
            {
                cv::Object command;
                for (const auto& [key, value] : fields) command.set (key, value);
                rig.handleCommand (cv::Value (command));
            };
            const auto wait = [&] { for (int i = 0; i < 30; ++i) { keyboard.tick(); clock += 1000.0 / 30.0; } };
            send ({ { "cmd", "addPart" } });
            const auto part = rig.getRackHost().getPerformance().parts.back().partId;
            send ({ { "cmd", "addEffect" }, { "chainId", part }, { "ceId", "hostage.builtin.eq" } });
            std::string effect;
            for (const auto& block : rig.chainBlocks (part))
                if (rig.getRackHost().getPerformance().findEffect (block)) effect = block;
            send ({ { "cmd", "showSurfaceStagePage" }, { "kind", "chain" }, { "partId", part }, { "slotId", effect } });
            wait();
            expect (call == "set_effect", "HoSTage's own effect has its own page");
            const auto before = rig.builtInSetting (effect, "lowdb");
            send ({ { "cmd", "surfaceInput" }, { "data", cv::Array { 0xB0, 12, 5 } } });
            wait();
            const auto after = rig.builtInSetting (effect, "lowdb");
            expect (before && after && after->real > before->real, "knob 2 turns the EQ's low end up");
        }

        // A reply damaged on the wire (a length byte with its high bit set) is not an ack, and
        // reading it must not throw: nothing catches where replies are read.
        const ctrl49::Bytes damaged { 0xF0, 0x00, 0x01, 0x05, 0x31, 0x08, 0x02, 0x3D, 0x80, 0x04,
                                      0x00, 0x00, 0x3C, 0x00, 0xF7 };
        bool threw = false;
        try { expect (! ctrl49::parseAck (damaged), "a damaged reply is not an ack"); }
        catch (const std::exception&) { threw = true; }
        expect (! threw, "a damaged reply does not throw");

        // An encoder turned back fast sends its steps as seven-bit two's complement: 0x7E is -2.
        ctrl49::Ctrl49Reducer reducer;
        const std::uint8_t fastBack[] { 0xB0, 11, 0x7E }, forward[] { 0xB0, 11, 0x03 };
        const auto back = reducer.process (fastBack, 3);
        expect (back && back->encoderMoved && back->encoderDelta == -2, "a fast turn back is -2");
        const auto on = reducer.process (forward, 3);
        expect (on && on->encoderDelta == 3, "a fast turn forward is +3");
    }
#endif

    if (failures == 0)
        std::printf ("Ctrl49Works: all good\n");
    return failures == 0 ? 0 : 1;
}
