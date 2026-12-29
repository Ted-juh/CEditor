// The rack works: two parts, each with a test instrument (a sine per note), notes in, audio out at
// the levels and pan the strips set; a mute silences its part; a send carries a part into a return
// bus, which joins the master; edits made while the audio thread plays are picked up without a
// lock; the session JSON reads back as it was written.

#include <cr/RackHost.h>

#include <cv/Json.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>

namespace
{
int failures = 0;

void check (bool ok, const char* what, double got = 0, double want = 0)
{
    std::printf ("%s %s (got %.4f, want %.4f)\n", ok ? "ok  " : "FAIL", what, got, want);
    if (! ok) ++failures;
}

void near (double got, double want, const char* what) { check (std::abs (got - want) < 0.01, what, got, want); }

/** One sine at 0.5 for whichever note is held; the last note-on wins. */
struct SineInstrument final : cr::Processor
{
    bool broken = false;
    int consumed = 0;
    bool processFailed() const noexcept override { return broken; }
    void prepare (double sampleRate, int) override { rate = sampleRate; }
    int inputChannels() const override { return 0; }
    std::string name() const override { return "Sine"; }

    void process (cr::AudioBlock& audio, cr::MidiEvents& midi) override
    {
        int next = 0;
        for (int i = 0; i < audio.frames(); ++i)
        {
            for (; next < midi.size() && midi.at (next).time <= i; ++next)
            {
                const auto event = midi.at (next);
                if (event.isNoteOn()) { note = event.note(); phase = 0; }
                else if (event.isNoteOff() && event.note() == note) note = -1;
                else if (event.isController (123)) note = -1;
            }
            float sample = 0;
            if (note >= 0)
            {
                sample = 0.5f * (float) std::sin (phase);
                phase += 2 * 3.141592653589793 * 440.0 * std::pow (2.0, (note - 69) / 12.0) / rate;
            }
            for (int c = 0; c < audio.channels(); ++c) audio.channel (c)[i] = sample;
        }
    }

    double rate = 48000, phase = 0;
    int note = -1;
};

constexpr int blockSize = 256;

struct Peaks { double left = 0, right = 0; };

/** Plays `blocks` blocks with `midi` in the first, and returns the peaks of the last half. */
Peaks play (cr::RackHost& rack, const cr::MidiEvents& midi, int blocks = 16)
{
    float left[blockSize], right[blockSize];
    float* outs[] { left, right };
    cr::MidiEvents none (1, 3);
    Peaks peaks;
    for (int b = 0; b < blocks; ++b)
    {
        rack.process (nullptr, 0, outs, 2, b == 0 ? midi : none, blockSize);
        if (b < blocks / 2) continue;
        for (int i = 0; i < blockSize; ++i)
        {
            peaks.left = std::max (peaks.left, (double) std::abs (left[i]));
            peaks.right = std::max (peaks.right, (double) std::abs (right[i]));
        }
    }
    rack.collectGarbage();
    return peaks;
}

cr::MidiEvents notes (std::initializer_list<std::pair<int, bool>> list)
{
    cr::MidiEvents midi (16, 48);
    for (const auto& [note, on] : list)
        if (on) midi.noteOn (0, 1, note, 100);
        else midi.noteOff (0, 1, note);
    return midi;
}

void load (cr::RackHost& rack, const std::string& partId)
{
    const int ticket = rack.beginLoad (partId);
    check (rack.commitLoad (partId, ticket, std::make_unique<SineInstrument>(), { "test.sine", "", "Sine", "Test" }),
           "an instrument loads into its part");
}
}

int main()
{
    cr::RackHost rack;
    const auto a = rack.addPart();
    const auto b = rack.addPart();
    cr::PartMidiRules low, high;
    low.keyHigh = 74;
    high.keyLow = 75;
    rack.setMidiRules (a, low);
    rack.setMidiRules (b, high);
    rack.prepare (48000, blockSize, 0);
    load (rack, a);
    load (rack, b);
    rack.setVolume (a, 0.5f);   // both sides at 0.5 x 0.5
    rack.setPan (b, 0.5f);      // left 1 x min (1, 0.5), right 1 x min (1, 1.5)

    auto p = play (rack, notes ({ { 69, true } }));
    near (p.left, 0.25, "part A, its zone only, volume 0.5: left");
    near (p.right, 0.25, "part A: right");

    p = play (rack, notes ({ { 69, false }, { 81, true } }));
    near (p.left, 0.25, "part B, panned right by half: left");
    near (p.right, 0.5, "part B: right");

    rack.setMute (b, true);
    p = play (rack, {});
    near (p.left + p.right, 0.0, "part B muted: silence");
    rack.setMute (b, false);

    const auto verb = rack.addReturn ("Verb");
    rack.setSendLevel (b, verb, 0.5f);
    p = play (rack, {});
    near (p.left, 0.375, "a post-fader send at 0.5 into a return that joins the master: left");
    near (p.right, 0.75, "the send and return: right");

    rack.setGroupSwitch (verb, false, true);
    p = play (rack, {});
    near (p.right, 0.5, "the return muted: the dry part alone");
    rack.setGroupSwitch (verb, false, false);

    // Edits from this thread while another plays the rack: plans are swapped, never locked.
    {
        std::atomic<bool> running { true };
        std::atomic<long> blocks { 0 };
        std::thread audio ([&]
        {
            float left[blockSize], right[blockSize];
            float* outs[] { left, right };
            cr::MidiEvents none (1, 3);
            while (running.load())
            {
                rack.process (nullptr, 0, outs, 2, none, blockSize);
                ++blocks;
            }
        });
        for (int i = 0; i < 300; ++i)
        {
            const auto bus = rack.addBus ("Group");
            rack.setPartDestination (a, bus);
            rack.setVolume (b, (float) (i % 3) * 0.5f);
            rack.removeBus (bus);
            while (blocks.load() < i) std::this_thread::yield();
        }
        running = false;
        audio.join();
        rack.collectGarbage();
        check (blocks.load() >= 300, "the audio thread played on through 300 routing changes", (double) blocks.load(), 300);
    }
    rack.setVolume (b, 1.0f);
    p = play (rack, {});
    near (p.right, 0.75, "after them, the rack plays as before: right");

    // The document reads back as it was written, the performance system and the modulation
    // sources included.
    auto state = rack.captureState();
    {
        auto pattern = conspire::perf::Pattern::create ("Verse");
        conspire::perf::Clip clip;
        clip.clipId = cr::makeId();
        clip.name = "Verse clip";
        clip.patternId = pattern.patternId;
        conspire::perf::Scene scene;
        scene.sceneId = cr::makeId();
        scene.name = "Intro";
        scene.clipIds.push_back (clip.clipId);
        state.patterns.push_back (pattern);
        state.clips.push_back (clip);
        state.scenes.push_back (scene);
        cr::MidiLfo lfo;
        lfo.lfoId = cr::makeId();
        lfo.name = "Wobble";
        state.midiLfos.push_back (lfo);
        cr::ModulationRoute route;
        route.routeId = cr::makeId();
        route.sourceType = "lfo";
        route.sourceId = lfo.lfoId;
        route.targetId = state.parts.front().partId;
        route.parameterId = "@volume";
        state.modulationRoutes.push_back (route);
        state.parts.front().midiChain.push_back (conspire::perf::MidiSlot::create ("echo", cr::makeId()));
    }
    const auto first = cv::write (state.toVar());
    cr::Performance read;
    check (cr::Performance::fromVar (cv::parse (first), read), "the session JSON reads back");
    check (cv::write (read.toVar()) == first, "and writes the same JSON again");
    check (read.patterns.size() == 1 && read.clips.size() == 1 && read.scenes.size() == 1
           && read.midiLfos.size() == 1 && read.modulationRoutes.size() == 1
           && read.parts.front().midiChain.size() == 3 && ! read.grooves.empty(),
           "patterns, clips, scenes, LFOs, routes and the MIDI chain read back typed");

    {
        cr::RackHost failing;
        const auto id = failing.addPart();
        failing.prepare (48000, blockSize, 0);
        load (failing, id);
        auto& synth = static_cast<SineInstrument&> (*failing.getInstrument (id));
        synth.broken = true;
        play (failing, notes ({ { 60, true } }));
        auto reap = [] (cr::Processor& p) noexcept { ++static_cast<SineInstrument&> (p).consumed; };
        check (failing.getInstrument (id) == nullptr && failing.takeProcessorFailures (reap).size() == 1
               && failing.takeProcessorFailures (reap).empty() && synth.consumed == 1,
               "failure drain reaches the disabled processor once");
    }
    std::printf (failures == 0 ? "rack: all passed\n" : "rack: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
