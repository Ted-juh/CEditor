// The rack works: two parts, each with a test instrument (a sine per note), notes in, audio out at
// the levels and pan the strips set; a mute silences its part; a send carries a part into a return
// bus, which joins the master; edits made while the audio thread plays are picked up without a
// lock; the session JSON reads back as it was written.

#include <cr/RackHost.h>

#include <cv/Json.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <utility>
#include <vector>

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

/** 0.5 on every sample, or one that is not a number when told to; counts the note-ons and
    note-offs it is sent. */
struct SteadyInstrument final : cr::Processor
{
    void prepare (double, int) override {}
    int inputChannels() const override { return 0; }
    void process (cr::AudioBlock& audio, cr::MidiEvents& midi) override
    {
        for (const auto event : midi)
            if (event.isNoteOn()) ++held;
            else if (event.isNoteOff() || event.isController (123)) held = 0;
        for (int c = 0; c < audio.channels(); ++c)
            std::fill (audio.channel (c), audio.channel (c) + audio.frames(), spoiled ? std::nanf ("") : 0.5f);
    }
    bool spoiled = false;
    int held = 0;
};

/** Passes its input through, or gives samples that are not numbers when told to. */
struct SpoilingEffect final : cr::Processor
{
    void prepare (double, int) override {}
    void process (cr::AudioBlock& audio, cr::MidiEvents&) override
    {
        if (! spoiled) return;
        for (int c = 0; c < audio.channels(); ++c)
            std::fill (audio.channel (c), audio.channel (c) + audio.frames(), std::nanf (""));
    }
    bool spoiled = false;
};

/** Passes its input through and reports whatever latency it is given. */
struct LatentEffect final : cr::Processor
{
    void prepare (double, int) override {}
    void process (cr::AudioBlock&, cr::MidiEvents&) override {}
    int latency() const override { return samples.load(); }
    std::atomic<int> samples { 512 };
};

/** Holds its state as bytes, and refuses a state when told to (as a plug-in may). */
struct StateProcessor final : cr::Processor
{
    explicit StateProcessor (int ins) : inputs (ins) {}
    void prepare (double, int) override {}
    void process (cr::AudioBlock&, cr::MidiEvents&) override {}
    int inputChannels() const override { return inputs; }
    std::vector<std::uint8_t> getState() override { return state; }
    void setState (const std::uint8_t* data, std::size_t size) override { trySetState (data, size); }
    bool trySetState (const std::uint8_t* data, std::size_t size) override
    {
        ++setCalls;
        if (refuse) return false;
        state.assign (data, data + size);
        return true;
    }
    int inputs = 0, setCalls = 0;
    bool refuse = false;
    std::vector<std::uint8_t> state;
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

    // A document that keeps a plug-in where it is, as the same class, restores it in place
    // (loadModel's keepLive); one with no state for it, or one it refuses, reloads it.
    {
        const auto bytes = [] (const char* text) { return std::vector<std::uint8_t> (text, text + std::strlen (text)); };
        struct Loaded { std::string a, b, fxA, fxB; StateProcessor *instA, *instB, *effA, *effB; };
        const auto build = [&] (cr::RackHost& r)
        {
            Loaded l;
            l.a = r.addPart();
            l.b = r.addPart();
            r.prepare (48000, blockSize, 0);
            const auto instrument = [&] (const std::string& id)
            {
                auto made = std::make_unique<StateProcessor> (0);
                auto* raw = made.get();
                r.commitLoad (id, r.beginLoad (id), std::move (made), { "test.state", "", "State", "Test" });
                return raw;
            };
            const auto effect = [&] (const std::string& id)
            {
                auto made = std::make_unique<StateProcessor> (2);
                auto* raw = made.get();
                r.commitEffectLoad (id, r.beginEffectLoad (id), std::move (made), { "test.fx", "", "Fx", "Test" });
                return raw;
            };
            l.instA = instrument (l.a);
            l.instB = instrument (l.b);
            l.fxA = r.addEffectSlot (l.a);
            l.fxB = r.addEffectSlot (l.b);
            l.effA = effect (l.fxA);
            l.effB = effect (l.fxB);
            l.instA->state = bytes ("a1"); l.instB->state = bytes ("b1");
            l.effA->state = bytes ("e1");  l.effB->state = bytes ("f1");
            return l;
        };
        int removed = 0;
        const auto ids = [] (std::vector<cr::RackHost::UnresolvedPart> parts)
        { std::vector<std::string> out; for (const auto& p : parts) out.push_back (p.partId); return out; };
        const auto has = [] (const std::vector<std::string>& list, const std::string& id)
        { return std::find (list.begin(), list.end(), id) != list.end(); };

        cr::RackHost kept;
        auto l = build (kept);
        kept.onInstrumentWillBeRemoved = [&] (const std::string&, cr::Processor&) { ++removed; };
        const auto start = kept.captureState();
        l.instA->state = bytes ("a2"); l.effA->state = bytes ("e2");
        std::vector<std::string> keep;
        auto unresolved = ids (kept.loadModel (start, false, &keep));
        check (keep.size() == 4 && unresolved.empty() && removed == 0
               && kept.getInstrument (l.a) == l.instA && kept.getEffect (l.fxA) == l.effA
               && l.instA->state == bytes ("a1") && l.effA->state == bytes ("e1"),
               "the same rack restores in place: every plug-in kept, its starting state back", (double) keep.size(), 4);

        cr::RackHost empty;
        l = build (empty);
        empty.onInstrumentWillBeRemoved = [&] (const std::string&, cr::Processor&) { ++removed; };
        auto noState = empty.captureState();
        noState.findPart (l.a)->stateBlobBase64.clear();
        noState.findEffect (l.fxA)->stateBlobBase64.clear();
        keep.clear();
        removed = 0;
        unresolved = ids (empty.loadModel (noState, false, &keep));
        check (keep.size() == 2 && has (keep, l.b) && has (keep, l.fxB) && unresolved == std::vector<std::string> { l.a }
               && empty.getInstrument (l.a) == nullptr && empty.getEffect (l.fxA) == nullptr && removed == 2,
               "an instrument and an effect with an empty state are reloaded, not kept as they sound", (double) keep.size(), 2);

        cr::RackHost refusing;
        l = build (refusing);
        refusing.onInstrumentWillBeRemoved = [&] (const std::string&, cr::Processor&) { ++removed; };
        const auto refusedStart = refusing.captureState();
        l.instB->refuse = true;
        l.effB->refuse = true;
        keep.clear();
        removed = 0;
        unresolved = ids (refusing.loadModel (refusedStart, false, &keep));
        check (keep.size() == 2 && has (keep, l.a) && has (keep, l.fxA) && unresolved == std::vector<std::string> { l.b }
               && refusing.getInstrument (l.b) == nullptr && refusing.getEffect (l.fxB) == nullptr && removed == 2,
               "an instrument and an effect that refuse their state are reloaded", (double) keep.size(), 2);

        cr::RackHost rebuilt;
        l = build (rebuilt);
        rebuilt.onInstrumentWillBeRemoved = [&] (const std::string&, cr::Processor&) { ++removed; };
        removed = 0;
        unresolved = ids (rebuilt.loadModel (rebuilt.captureState()));
        check (unresolved.size() == 2 && removed == 4 && rebuilt.getEffect (l.fxA) == nullptr,
               "without keepLive every plug-in is replaced, as before", (double) removed, 4);
    }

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
    // What a plug-in gets wrong must not outlast it, and edits must not be heard on other parts.
    {
        cr::RackHost r;
        const auto a = r.addPart();
        const auto b = r.addPart();
        r.prepare (48000, blockSize, 0);
        const auto steady = [&] (const std::string& id)
        {
            auto made = std::make_unique<SteadyInstrument>();
            auto* raw = made.get();
            r.commitLoad (id, r.beginLoad (id), std::move (made), { "test.steady", "", "Steady", "Test" });
            return raw;
        };
        auto* instA = steady (a);
        auto* instB = steady (b);
        play (r, {}, 64);

        // True when every sample of the next blocks is `want`: a number, on both sides.
        const auto every = [&] (int blocks, double want)
        {
            float left[blockSize], right[blockSize];
            float* outs[] { left, right };
            cr::MidiEvents none (1, 3);
            bool all = true;
            for (int n = 0; n < blocks; ++n)
            {
                r.process (nullptr, 0, outs, 2, none, blockSize);
                for (int i = 0; i < blockSize; ++i)
                    all = all && std::abs (left[i] - want) < 0.01 && std::abs (right[i] - want) < 0.01;
            }
            r.collectGarbage();
            return all;
        };

        // With the master EQ off, only the unit's own guard stands between a plug-in's block
        // that is not a number and the output: that part is silent for the block, the other
        // part plays through it, and both are back with the next good block.
        instA->spoiled = true;
        check (every (2, 0.5), "an instrument's block that is not a number is silence, and the other part plays on");
        instA->spoiled = false;
        check (every (2, 1.0), "and the instrument is back with its next block");

        // The same for an insert effect: its part is silent while it gives no numbers.
        {
            const auto slot = r.addEffectSlot (b);
            auto made = std::make_unique<SpoilingEffect>();
            auto* effect = made.get();
            r.commitEffectLoad (slot, r.beginEffectLoad (slot), std::move (made), { "test.spoiling", "", "Spoiling", "Test" });
            play (r, {}, 16);
            check (every (2, 1.0), "an insert that passes its input leaves both parts as they were");
            effect->spoiled = true;
            check (every (2, 0.5), "an effect's block that is not a number is silence, and the other part plays on");
            effect->spoiled = false;
            play (r, {}, 16);
            check (every (2, 1.0), "and the effect's part is back when it gives numbers again");
            r.removeEffectSlot (slot);
            play (r, {}, 16);
        }

        // The master EQ alone, given what the units now keep from it: a band that took in a
        // sample that was not a number starts again, and the next good block comes out.
        {
            cr::MasterEqSettings settings;
            settings.enabled = true;
            settings.gain[1] = 6;
            cr::MasterEqDsp dsp;
            dsp.set (settings);
            dsp.prepare (48000);
            cr::AudioBuffer buffer (2, blockSize);
            const auto run = [&] (float value, int blocks)
            {
                bool finite = true;
                for (int n = 0; n < blocks; ++n)
                {
                    for (int c = 0; c < 2; ++c)
                        std::fill (buffer.channel (c), buffer.channel (c) + blockSize, value);
                    dsp.process (buffer.block());
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < blockSize; ++i)
                            finite = finite && std::abs (buffer.channel (c)[i]) < 100.0f;
                }
                return finite;
            };
            run (0.5f, 64);
            run (std::nanf (""), 1);
            check (run (0.5f, 64), "the master EQ gives numbers again after a block that was not one");
            near (buffer.channel (0)[blockSize - 1], 0.5, "and settles where it was");
        }

        auto eq = r.captureState().masterEq;
        eq.enabled = true;
        eq.gain[1] = 6;
        r.setMasterEq (eq.toVar());
        play (r, {}, 64);   // the EQ settles on the steady level

        // Every sample out, the first block after `edit` included.
        const auto lowest = [&] (int blocks)
        {
            float left[blockSize], right[blockSize];
            float* outs[] { left, right };
            cr::MidiEvents none (1, 3);
            double low = 10;
            for (int n = 0; n < blocks; ++n)
            {
                r.process (nullptr, 0, outs, 2, none, blockSize);
                for (int i = 0; i < blockSize; ++i) low = std::min (low, (double) std::min (left[i], right[i]));
            }
            r.collectGarbage();
            return low;
        };

        instA->spoiled = true;
        play (r, {}, 2);
        instA->spoiled = false;
        auto p = play (r, {}, 64);
        near (p.left, 1.0, "after a block that was not a number, the output is back: left");

        // B's wire into the sum waits 512 samples for A's insert; an edit elsewhere keeps what
        // is in that wait.
        const auto fx = r.addEffectSlot (a);
        auto made = std::make_unique<LatentEffect>();
        auto* latent = made.get();
        r.commitEffectLoad (fx, r.beginEffectLoad (fx), std::move (made), { "test.latent", "", "Latent", "Test" });
        check (r.graphLatencySamples() == 512, "an insert's latency is the rack's", r.graphLatencySamples(), 512);
        eq.enabled = false;
        r.setMasterEq (eq.toVar());
        play (r, {}, 64);
        near (lowest (4), 1.0, "two steady parts, one behind a latent insert");
        r.addReturn ("Edit");
        near (lowest (4), 1.0, "a routing edit drops nothing from a delayed wire");

        latent->samples = 256;
        r.refreshLatency();
        check (r.graphLatencySamples() == 256, "a latency the plug-in changed later is read again", r.graphLatencySamples(), 256);

        // B plays what A's MIDI chain sends; back on the keyboard, the note A held in it is let go.
        r.setPartMidiSource (b, a);
        play (r, notes ({ { 60, true } }), 2);
        check (instB->held == 1, "a part plays another part's MIDI", instB->held, 1);
        r.setPartMidiSource (b, {});
        play (r, {}, 2);
        check (instB->held == 0, "a part taken off its MIDI source lets go of what it held", instB->held, 0);

        // A note-off stamped past the block's end is played at its end, not lost.
        cr::MidiEvents late (4, 12);
        late.noteOff (blockSize + 40, 1, 60);
        play (r, notes ({ { 60, false }, { 60, true } }), 2);
        check (instA->held == 1, "a note is held", instA->held, 1);
        play (r, late, 2);
        check (instA->held == 0, "a note-off stamped past the block still arrives", instA->held, 0);

        // A level that is not a number is refused, and the part plays on as it was.
        check (! r.setVolume (a, std::nanf ("")) && ! r.setPan (a, std::nanf ("")) && ! r.setMasterLevel (std::nanf (""))
               && r.captureState().findPart (a)->volume == 1.0f, "a level or pan that is not a number is refused");

        // A part on an output pair that is taken away goes to the main pair.
        r.setOutputPairs (2);
        r.setPartOutputPair (a, 1);
        r.setOutputPairs (1);
        check (r.captureState().findPart (a)->outputPair == 0, "a part on a removed output pair falls back to the main pair",
               r.captureState().findPart (a)->outputPair, 0);

        // MIDI for a part that its list has no room for is reported, not dropped in silence.
        std::vector<std::uint8_t> dump (20000, 0x01);
        dump.front() = 0xf0;
        dump.back() = 0xf7;
        cr::MidiEvents big (1, (int) dump.size());
        big.add (0, dump.data(), (int) dump.size());
        check (! r.sendPartMidi (a, big), "a SysEx too long for a part's list is reported");
        // All or nothing: a note in the same list as that SysEx is not sent on its own.
        cr::MidiEvents mixed (2, (int) dump.size() + 3);
        mixed.noteOn (0, 1, 72, 100);
        mixed.add (0, dump.data(), (int) dump.size());
        const auto heldBefore = instA->held;
        const bool refused = ! r.sendPartMidi (a, mixed);
        play (r, {}, 2);
        check (refused && instA->held == heldBefore, "a list that does not all fit sends none of it", instA->held, heldBefore);
        check (r.sendPartMidi (a, notes ({ { 60, true } })), "MIDI that fits is sent");
    }

    // A data byte with its top bit set reads as seven bits: tables of 128 are indexed by it.
    {
        const std::uint8_t bytes[] { 0x90, 0xc8, 0xe4 };
        const cr::MidiEvent event { 0, bytes, 3 };
        check (event.note() == 0x48 && event.velocity() == 0x64, "a data byte is read as seven bits", event.note(), 0x48);
    }

    // The audio thread finds the sender's flag taken by the main thread (here: from inside the
    // sink, while sendNow holds it). Its block waits for the next one; nothing in it is lost.
    {
        cr::MidiSend send;
        cr::MidiEvents fromAudio (4, 12), fromMain (4, 12), none (1, 3);
        fromAudio.noteOn (0, 1, 60, 100);
        fromAudio.noteOff (10, 1, 60);
        fromMain.controller (0, 1, 7, 100);
        int notesOn = 0, notesOff = 0;
        bool inside = false;
        send.setSink ([&] (const cr::MidiEvents& sent)
        {
            for (const auto event : sent)
            {
                if (event.isNoteOn()) ++notesOn;
                else if (event.isNoteOff()) ++notesOff;
            }
            if (std::exchange (inside, true)) return;
            send.process (fromAudio);      // the flag is taken: this block has to wait
            inside = false;
        });
        send.sendNow (fromMain);
        check (notesOn == 0 && notesOff == 0, "a block that finds the sender busy is not sent then", notesOn, 0);
        inside = true;                     // from here the sink only counts
        send.process (none);
        check (notesOn == 1 && notesOff == 1, "and is sent whole with the next block", notesOn + notesOff, 2);
    }
    // The release owed for lost MIDI goes before the block that waited, not after it (after, it
    // would end the waiting block's own note); and a note-on that has waited more than one block
    // is not played late: it goes, with its note-off, and the rest of what waited is kept.
    {
        cr::MidiSend send (cr::MidiSend::Mode::asSent);
        cr::MidiEvents held (4, 12), afterLoss (4, 12), second (4, 12), fromMain (4, 12), none (1, 3);
        held.noteOn (0, 1, 60, 100);
        afterLoss.noteOn (0, 1, 64, 100);
        afterLoss.markLost();
        second.noteOff (0, 1, 64);
        second.noteOn (5, 1, 67, 100);
        second.controller (6, 1, 7, 90);
        fromMain.controller (0, 1, 7, 100);
        std::vector<int> order;            // +note for a note-on, -note for a note-off
        int volumes = 0, busyBlocks = 0;
        bool inside = false;
        send.setSink ([&] (const cr::MidiEvents& sent)
        {
            for (const auto event : sent)
            {
                if (event.isNoteOn()) order.push_back (event.note());
                else if (event.isNoteOff()) order.push_back (-event.note());
                else if (event.isController (7) && event.controllerValue() == 90) ++volumes;
            }
            if (busyBlocks == 0 || std::exchange (inside, true)) return;
            send.process (afterLoss);      // the flag is taken: these wait
            if (busyBlocks == 2) send.process (second);
            inside = false;
        });
        send.process (held);
        busyBlocks = 1;
        send.sendNow (fromMain);
        busyBlocks = 0;
        send.process (none);
        check (order == std::vector<int> { 60, -60, 64 }, "what was held is let go before the block that waited",
               (double) order.size(), 3);
        send.process (none);
        check (order.size() == 3, "and the note that waited is left sounding", (double) order.size(), 3);

        order.clear();
        busyBlocks = 2;
        send.sendNow (fromMain);
        busyBlocks = 0;
        send.process (none);
        check (order == std::vector<int> { -64, 67 } && volumes == 1,
               "a note-on that waited two blocks is not played; the rest of what waited is", (double) order.size(), 2);
    }

    // A note-on whose velocity has its top bit set and no other is a note-off to every reader.
    {
        const std::uint8_t bytes[] { 0x90, 0x3c, 0x80 };
        const cr::MidiEvent event { 0, bytes, 3 };
        const std::uint8_t pedal[] { 0xb0, 0xc0, 0x7f };     // controller 64 with its top bit set
        check (! event.isNoteOn() && event.isNoteOff() && cr::MidiEvent { 0, pedal, 3 }.isController (64),
               "the kind of a message is read from seven-bit data too");
    }
    std::printf (failures == 0 ? "rack: all passed\n" : "rack: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
