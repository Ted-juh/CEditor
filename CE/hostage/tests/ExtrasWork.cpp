// The helpers beside the service, once each: they compile beside HostService.h (whose forward
// declarations they define), and each group does its one main thing.
#include "HostService.h"
#include "ParameterModel.h"
#include "HostedParameterGroups.h"
#include "SetlistSoundcheck.h"
#include "StandaloneAudioContinuity.h"
#include "InputSignalProbe.h"
#include "AudioLoopbackProbe.h"
#include "SnapshotStore.h"
#include "AudioFile.h"
#include "OneShotSampler.h"
#include "FeedbackFinder.h"
#include "HostShow.h"
#include "HostageManifest.h"
#include "PlayerCreator.h"
#include "ProductBuilder.h"

#include <cstdio>
#include <fstream>
#include <chrono>
#include <cmath>
#include <set>
#include <vector>

using namespace conspire::host;
namespace player = conspire::player;
namespace product = conspire::product;
namespace txt = conspire::txt;

namespace
{
struct FakeParameter : cr::Parameter, HostedParameter, HostedParameterGroup, HiddenParameter
{
    FakeParameter (std::string idToUse, std::string nameToUse, std::string groupToUse)
        : id (std::move (idToUse)), shownName (std::move (nameToUse)), group (std::move (groupToUse)) {}
    float getValue() const override { return value; }
    void setValue (float v) override { value = v; }
    std::string getName (int) const override { return shownName; }
    std::string getParameterID() const override { return id; }
    std::string groupPath() const override { return group; }
    bool isHidden() const override { return hidden; }
    std::string id, shownName, group;
    float value = 0;
    bool hidden = false;
};

/** A worker plug-in as its proxy presents it: parameters in the order this build lists them. */
struct OrderedSynth : cr::Processor, cr::ParameterOwner
{
    void prepare (double, int) override {}
    void process (cr::AudioBlock&, cr::MidiEvents&) override {}
    std::vector<cr::Parameter*> getParameters() override
    {
        std::vector<cr::Parameter*> list;
        for (auto& p : parameters) list.push_back (&p);
        return list;
    }
    std::vector<FakeParameter> parameters;
};

struct FakeSynth : cr::Processor, cr::ParameterOwner, ListenableProcessor
{
    FakeSynth()
    {
        parameters.emplace_back ("cutoff", "Cutoff", "Filter");
        parameters.emplace_back ("reso", "Resonance", "Filter");
        parameters.emplace_back ("", "Meter", "");
        for (int i = 0; i < 3; ++i) parameters[(size_t) i].index = i;
    }
    void prepare (double, int) override {}
    void process (cr::AudioBlock&, cr::MidiEvents&) override {}
    std::vector<cr::Parameter*> getParameters() override { return { &parameters[0], &parameters[1], &parameters[2] }; }
    void addListener (ProcessorListener* l) override { listener = l; }
    void removeListener (ProcessorListener* l) override { if (listener == l) listener = nullptr; }
    std::vector<FakeParameter> parameters;
    ProcessorListener* listener = nullptr;
};

void touch (const fs::path& file, const std::string& text = "x")
{
    fs::create_directories (file.parent_path());
    std::ofstream (file, std::ios::binary) << text;
}
}

int main()
{
    int failures = 0;
    const auto check = [&] (bool ok, const char* what) { if (! ok) { std::printf ("FAILED: %s\n", what); ++failures; } };

    // -- the parameter model -------------------------------------------------------------------
    {
        FakeSynth synth;
        const auto inventory = describeParameters (synth);
        check (inventory.descriptors.size() == 3 && inventory.descriptors[0].definitionId == "cutoff"
               && inventory.descriptors[0].group == "Filter" && inventory.descriptors[2].definitionId == "#2",
               "descriptors carry the plug-in's id and group, and #index without one");
        const auto pages = generateControlPages ("part1", "ce.fake", "Fake", inventory);
        check (pages.size() == 1 && pages[0].name == "Filter" && pages[0].slots[0].binding.parameterId == "cutoff"
               && pages[0].slots[1].binding.parameterId == "reso" && pages[0].slots[2].binding.isEmpty(),
               "a generated page holds the named parameters and leaves out the #index one");
        ParameterDescriptor freq; freq.name = "Freq";
        check (suggestSwapParameter (freq, inventory).kind == SwapMatchKind::alias, "Freq is offered Cutoff by alias");

        // A hidden MIDI-mapping row before a visible parameter, then an update that lists them the
        // other way round: the binding saved by ID still finds the visible one, at its new index,
        // and an old "#<index>" address binds nothing.
        OrderedSynth before;
        before.parameters.emplace_back ("1000", "CC 1 channel 1", "");
        before.parameters.back().hidden = true;
        before.parameters.emplace_back ("0", "Cutoff", "Filter");
        for (int i = 0; i < 2; ++i) before.parameters[(size_t) i].index = i;
        const auto first = describeParameters (before);
        const auto firstPages = generateControlPages ("part1", "ce.fake", "Fake", first);
        check (first.descriptors.size() == 1 && first.descriptors[0].definitionId == "0" && first.descriptors[0].index == 1
               && firstPages.size() == 1 && firstPages[0].slots[0].binding.parameterId == "0",
               "a hidden row is left out, and ID 0 is a real ID a generated page binds");
        OrderedSynth after;
        after.parameters.emplace_back ("0", "Cutoff", "Filter");
        after.parameters.emplace_back ("1000", "CC 1 channel 1", "");
        after.parameters.back().hidden = true;
        for (int i = 0; i < 2; ++i) after.parameters[(size_t) i].index = i;
        const auto second = describeParameters (after);
        const auto* found = second.find (firstPages[0].slots[0].binding.parameterId);
        check (found != nullptr && found->index == 0 && second.find ("#1") == nullptr,
               "a binding by ID survives a reorder, and an old #index binds nothing");

        PartParameterSync sync ("part1", synth);
        synth.listener->processorParameterChanged (&synth, 1, 0.5f);
        synth.listener->processorParameterChangeGestureBegin (&synth, 0);
        std::set<int> changed; std::vector<PartParameterSync::Gesture> gestures;
        check (sync.drain (changed, gestures) && changed == std::set<int> { 1 } && gestures.size() == 1 && gestures[0].begin,
               "a change and a gesture reach the controlling thread");
    }

    const auto folder = fs::temp_directory_path() / ("hostage-extras-" + cb::uuidHex());
    fs::create_directories (folder);

    // -- the audio side ------------------------------------------------------------------------
    {
        constexpr double pi = 3.14159265358979323846;
        std::vector<float> left (48000), right (48000);
        for (size_t i = 0; i < left.size(); ++i) left[i] = right[i] = 0.5f * (float) std::sin (2 * pi * 440 * (double) i / 48000);
        const float* channels[] { left.data(), right.data() };
        check (audiofile::writeWav16 (folder / "kick.wav", channels, 2, 48000, 48000), "a WAV is written");

        OneShotSampler pads (folder);
        check (pads.load (0, "kick.wav", "Kick").wasOk(), "a pad loads our own WAV");
        pads.prepare (48000, 512);
        cr::AudioBuffer out (2, 512);
        auto block = out.block();
        cr::MidiEvents midi (16, 64);
        midi.noteOn (0, 1, 36, 127);
        pads.process (block, midi);
        float peak = 0;
        for (int i = 0; i < 512; ++i) peak = std::max (peak, std::abs (out.channel (0)[i]));
        check (peak > 0.3f, "the pad sounds on its note");
        const auto state = pads.getState();
        OneShotSampler again (folder);
        again.setState (state.data(), state.size());
        check (textOf (prop (itemOf (again.settings(), 0), "asset")) == "kick.wav", "the kit comes back from its state");

        SnapshotStore store (folder / "snapshots");
        cr::AudioBuffer render (2, 96000);
        for (int i = 0; i < 96000; ++i) render.channel (0)[i] = render.channel (1)[i] = 0.5f * (float) std::sin (2 * pi * 440 * i / 48000.0);
        check (store.put ("fp:1/2", render, 48000), "a snapshot is stored");
        const auto back = store.get ("fp:1/2");
        float backPeak = 0;
        for (int i = 0; i < back.frames(); ++i) backPeak = std::max (backPeak, std::abs (back.channel (0)[i]));
        check (back.channels() == 1 && back.frames() == 32000 && std::abs (backPeak - 0.5f) < 0.02f && store.count() == 1,
               "it reads back as two seconds of 16 kHz mono");

        FeedbackTap tap;
        tap.listen (true);
        tap.prepare (48000);
        cr::AudioBuffer feed (2, 4096);
        long long n = 0;
        for (int w = 0; w < 7; ++w)
        {
            for (int i = 0; i < 4096; ++i, ++n) feed.channel (0)[i] = feed.channel (1)[i] = 0.3f * (float) std::sin (2 * pi * 1000 * (double) n / 48000);
            tap.process (feed.block());
        }
        FeedbackFinder finder;
        const auto nowMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now().time_since_epoch()).count();
        const int hz = finder.poll (tap, nowMs);
        check (std::abs (hz - 1000) <= 2, "a steady 1 kHz tone is found");
    }

    // -- products and shows --------------------------------------------------------------------
    {
        check (show::fileNameFor ("Friday: Paradiso") == "Friday Paradiso.hostageshow" && show::fileNameFor ("../..").empty(),
               "a show's file name");

        const auto install = folder / "install";
        player::Template from;
        from.standalone = install / "HoSTage";
        from.companions = { install / "HoSTagePluginScanner", install / "HoSTagePluginWorker" };
        from.vst3Bundle = install / "HoSTage.vst3";
        touch (from.standalone); touch (from.companions[0]); touch (from.companions[1]);
        touch (from.vst3Bundle / "Contents" / "x86_64-linux" / "HoSTage.so");
        touch (from.vst3Bundle / "Contents" / "Resources" / "shows" / "Theirs.hostageshow");
        from.webRoot = install / "web" / "dist";
        touch (from.webRoot / "host.html", "<html></html>");
        touch (folder / "Gig.hostageshow", "{}");
        fs::create_directories (folder / "out");

        player::Request request;
        request.name = "Stage: Left";
        request.appId = "8f3a0000-0000-4000-8000-000000000001";
        request.shows = { folder / "Gig.hostageshow" };
        request.destination = folder / "out";
        const auto made = player::plan (from, request);
        fs::path actual;
        const auto result = player::execute (made, &actual);
        const auto manifest = readHostageManifestBeside (actual / "Standalone");
        check (result.wasOk() && made.notes.empty() && manifest.player && manifest.appId == "8F3A0000-0000-4000-8000-000000000001"
               && manifest.showFileName == "Gig.hostageshow"
               && fs::is_regular_file (actual / "Standalone" / "Stage Left")
               && fs::is_regular_file (actual / "Standalone" / "web" / "dist" / "host.html")
               && fs::is_regular_file (actual / "VST3" / "HoSTage.vst3" / "Contents" / "web" / "dist" / "host.html")
               && fs::is_regular_file (actual / "VST3" / "HoSTage.vst3" / "Contents" / "x86_64-linux" / "HoSTagePluginWorker")
               && ! fs::exists (actual / "VST3" / "HoSTage.vst3" / "Contents" / "Resources" / "shows" / "Theirs.hostageshow")
               && fs::is_regular_file (actual / "VST3" / "HoSTage.vst3" / "Contents" / "Resources" / "shows" / "Gig.hostageshow"),
               "a player is made: programs, helpers, manifest and show, and not the template's own show");

        product::Request build;
        build.project = product::Project::fromVar (fromJson (R"({"productName":"Super Rack!","version":"1.0","appId":")"
                                                             + std::string (hostageOwnAppId) + "\"}"));
        build.show = folder / "Gig.hostageshow";
        build.destination = folder / "out";
        const auto problems = product::problemsWith (from, build, true);
        check (problems.size() == 1 && txt::contains (problems[0], "HoSTage's own")
               && product::setupFileName (build.project) == "SuperRack-Setup-1.0.exe",
               "a product may not take HoSTage's own identity");
    }

    std::error_code ignored;
    fs::remove_all (folder, ignored);
    if (failures == 0) std::printf ("all extras checks passed\n");
    return failures == 0 ? 0 : 1;
}
