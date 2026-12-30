// The performance system works: a pattern compiled and played through the engine gives its notes
// at their sample times; a part's MIDI through its PartMidiStage with an arpeggiator on comes out
// arpeggiated on the engine's grid.

#include <cp/CompiledPattern.h>
#include <cp/PerformanceEngine.h>
#include <cp/RackStages.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace conspire::perf;

namespace
{
int failures = 0;

void check (bool ok, const char* what, long long got = 0, long long want = 0)
{
    std::printf ("%s %s (got %lld, want %lld)\n", ok ? "ok  " : "FAIL", what, got, want);
    if (! ok) ++failures;
}

struct Note { long long at; int pitch; };

constexpr double rate = 48000.0;
constexpr int blockSize = 512;   // 120 bpm: a sixteenth is 6000 samples, a beat 24000

std::unique_ptr<CompiledSong> oneLaneSong()
{
    Pattern pattern;
    pattern.patternId = "pat";
    Lane lane;
    lane.laneId = "lane";
    lane.targetPartId = "part";
    lane.stepCount = 16;
    lane.stepsPerBeat = 4;
    lane.resizeSteps();
    for (auto [step, pitch] : { std::pair { 0, 60 }, { 4, 64 }, { 10, 67 } })
    {
        auto& s = lane.steps[(size_t) step];
        s.active = true;
        s.note = pitch;
        s.velocity = 100;
    }
    pattern.lanes.push_back (lane);
    Clip clip;
    clip.clipId = "clip";
    clip.patternId = "pat";
    clip.launchQuantize = Quantize::immediate;
    CompileContext context;
    context.partIndexFor = [] (const std::string& id) { return id == "part" ? 0 : -1; };
    return compileSong ({ pattern }, { clip }, context);
}
}

int main()
{
    for (const bool glide : { false, true })
    {
        auto song = oneLaneSong();
        auto& lane = song->patterns.front().lanes.front();
        lane.type = LaneType::parameter;
        lane.glide = glide;
        lane.targetIndex = 0;
        for (auto& event : lane.events)
        {
            event.type = CompiledEventType::parameter;
            event.value = 0.375f;
        }
        auto block = std::make_shared<TimedParameterBlock>();
        block->prepare (1);
        auto& target = song->parameterTargets.emplace_back();
        target.timed = block;
        target.parameter = 0;
        auto engine = std::make_shared<PerformanceEngine>();
        EngineHook hook (engine);
        hook.prepare (rate, blockSize);
        engine->setSong (std::move (song), 1);
        engine->getTransport().start();
        engine->launchClip (0);
        cr::MidiEvents keyboard;
        hook.process (blockSize, keyboard);
        check (! block->finish().empty(), "lane emits its first point");
        hook.process (blockSize, keyboard);
        check (block->finish().empty(), "unchanged lane normally remains quiet");
        block->requestRefresh (0);
        hook.process (blockSize, keyboard);
        const auto points = block->finish();
        check (points.size() == 1 && points.front().value == 0.375f,
               glide ? "flat glide resumes immediately" : "step resumes before its next event");
        hook.process (blockSize, keyboard);
        check (block->finish().empty(), "resuming a stationary lane only writes once");
    }

    // -- a pattern through the engine --------------------------------------------------------------
    {
        auto engine = std::make_shared<PerformanceEngine>();
        EngineHook hook (engine);
        hook.prepare (rate, blockSize);
        engine->setSong (oneLaneSong(), 1);
        engine->getTransport().setTempo (120.0);
        engine->getTransport().start();
        engine->launchClip (0);

        std::vector<Note> notes;
        cr::MidiEvents keyboard;
        keyboard.reserve (4096, 12288);
        for (int b = 0; b < 200; ++b)   // 102400 samples: the bar, and the loop coming round
        {
            keyboard.clear();
            hook.process (blockSize, keyboard);
            for (const auto event : engine->stagingFor (0))
                if (event.getMessage().isNoteOn())
                    notes.push_back ({ (long long) b * blockSize + event.samplePosition, event.getMessage().getNoteNumber() });
        }
        check (notes.size() >= 4, "the pattern's notes, and its loop", (long long) notes.size(), 4);
        const long long wantAt[] { 0, 24000, 60000, 96000 };
        const int wantPitch[] { 60, 64, 67, 60 };
        for (size_t i = 0; i < notes.size() && i < 4; ++i)
        {
            check (notes[i].pitch == wantPitch[i], "pitch in order", notes[i].pitch, wantPitch[i]);
            // A step's sample is its musical position truncated, as the old engine had it: within one.
            check (std::llabs (notes[i].at - wantAt[i]) <= 1, "at its step's sample", notes[i].at, wantAt[i]);
        }
    }

    // -- a part's MIDI through its stage, with an arpeggiator --------------------------------------
    {
        auto engine = std::make_shared<PerformanceEngine>();
        EngineHook hook (engine);
        hook.prepare (rate, blockSize);
        engine->getTransport().setTempo (120.0);
        engine->getTransport().start();

        PartStage stage (engine.get());
        stage.setPartIndex (0);
        stage.prepare (rate, blockSize);
        auto slot = MidiSlot::create ("arp", "arp1");
        slot.arp.enabled = true;
        slot.arp.mode = ArpSettings::Mode::up;
        slot.arp.stepsPerBeat = 4;
        slot.arp.gate = 0.5f;
        slot.arp.octaves = 1;
        stage.setMidiChain ({ slot }, false);

        std::vector<Note> notes;
        cr::MidiEvents keyboard, part;
        keyboard.reserve (4096, 12288);
        part.reserve (4096, 12288);
        for (int b = 0; b < 60; ++b)   // 30720 samples: five sixteenths
        {
            keyboard.clear();
            hook.process (blockSize, keyboard);
            part.clear();
            if (b == 0)
                for (int pitch : { 64, 60, 67 }) part.noteOn (0, 1, pitch, 100);   // a chord, held
            stage.processInput (part, blockSize);
            stage.process (part, blockSize);
            for (const auto event : part)
                if (event.isNoteOn())
                    notes.push_back ({ (long long) b * blockSize + event.time, event.data[1] });
        }
        check (notes.size() >= 5, "the held chord arpeggiated", (long long) notes.size(), 5);
        const int wantPitch[] { 60, 64, 67, 60, 64 };
        for (size_t i = 0; i < notes.size() && i < 5; ++i)
        {
            check (notes[i].pitch == wantPitch[i], "up, one note at a time", notes[i].pitch, wantPitch[i]);
            // The grid is found by truncating a musical position to a sample, as the old engine did,
            // so a sixteenth can land one sample early.
            check (std::llabs (notes[i].at - (long long) i * 6000) <= 1, "on the sixteenth", notes[i].at, (long long) i * 6000);
        }
    }

    // -- the note modules: nothing is left sounding -------------------------------------------------
    // A tap, then Play: the transport's position replaces the count the modules kept while it was
    // parked, and every end a module had queued is a beat of that count. Each must end what it
    // started in the block the position jumps, not when the old beat comes round (or never).
    {
        const auto perSample = 120.0 / 60.0 / rate;
        auto parked = [&]
        {
            Transport::BlockTime block;
            block.ppqPerSample = perSample;
            return block;
        };
        auto rolling = [&] (int index)
        {
            Transport::BlockTime block;
            block.ppqPerSample = perSample;
            block.playing = true;
            block.justStarted = index == 0;
            block.startPpq = perSample * blockSize * index;
            block.endPpq = perSample * blockSize * (index + 1);
            return block;
        };
        // How many notes a stream leaves sounding: an off for a note that is not on ends nothing.
        struct Sounding
        {
            int on[128] {};
            void hear (const MidiBuffer& events)
            {
                for (const auto event : events)
                {
                    const auto message = event.getMessage();
                    if (message.isNoteOn()) ++on[message.getNoteNumber()];
                    else if (message.isNoteOff() && on[message.getNoteNumber()] > 0) --on[message.getNoteNumber()];
                }
            }
            int total() const
            {
                int sum = 0;
                for (const auto count : on) sum += count;
                return sum;
            }
        };

        auto tapThenPlay = [&] (auto& engine, const char* what)
        {
            MidiBuffer in, out;
            in.ensureSize (1024);
            out.ensureSize (4096);
            Sounding sounding;
            for (int b = 0; b < 100; ++b)      // parked for two beats: the count moves on
            {
                engine.process (in, out, parked(), blockSize);
                sounding.hear (out);
            }
            in.addEvent (MidiMessage::noteOn (1, 60, (std::uint8_t) 100), 0);
            engine.process (in, out, parked(), blockSize);
            sounding.hear (out);
            in.clear();
            in.addEvent (MidiMessage::noteOff (1, 60), 400);
            engine.process (in, out, parked(), blockSize);
            sounding.hear (out);
            in.clear();
            engine.process (in, out, rolling (0), blockSize);      // Play, from the top
            sounding.hear (out);
            check (sounding.total() == 0, what, sounding.total(), 0);
            auto later = 0;
            for (int b = 1; b < 300; ++b)      // two and a half beats: past every old time
            {
                engine.process (in, out, rolling (b), blockSize);
                sounding.hear (out);
                for (const auto event : out)
                    if (event.getMessage().isNoteOn()) ++later;
            }
            check (later == 0 && sounding.total() == 0, "and nothing queued before Play starts after it",
                   later, 0);
        };

        NoteModuleSettings settings;
        settings.echoRepeats = 1;
        settings.echoStepBeats = 0.03125;      // the repeat starts in the block after the tap
        NoteEchoEngine echo;
        echo.setSettings (settings);
        tapThenPlay (echo, "Play ends an echo that was sounding");

        settings = {};
        settings.lengthBeats = 1.0;
        NoteLengthEngine length;
        length.setSettings (settings);
        tapThenPlay (length, "Play ends a note with a fixed length still to run");

        settings = {};
        settings.humanizeLayBackBeats = 0.03;
        HumanizeEngine humanize;
        humanize.setSettings (settings);
        tapThenPlay (humanize, "Play ends a delayed note whose release was still waiting");

        settings = {};
        settings.strumBeats = 0.125;
        StrumEngine strum;
        strum.setSettings (settings);
        tapThenPlay (strum, "Play deals out and ends a chord that was being gathered");

        // A key held across the jump: its note was the player's, still waiting to start. It
        // sounds from the jump, stays until its key comes up, and ends once.
        auto heldAcrossPlay = [&] (auto& engine, int keys, const char* what)
        {
            MidiBuffer in, out;
            in.ensureSize (1024);
            out.ensureSize (4096);
            Sounding sounding;
            int ons = 0, offs = 0;
            auto run = [&] (const Transport::BlockTime& block)
            {
                engine.process (in, out, block, blockSize);
                sounding.hear (out);
                for (const auto event : out)
                {
                    if (event.getMessage().isNoteOn()) ++ons;
                    else if (event.getMessage().isNoteOff()) ++offs;
                }
                in.clear();
            };
            for (int k = 0; k < keys; ++k)
                in.addEvent (MidiMessage::noteOn (1, 60 + 4 * k, (std::uint8_t) 100), 0);
            for (int b = 0; b < 4; ++b) run (parked());
            check (ons < keys, "a note is still waiting when Play comes", ons, keys - 1);
            run (rolling (0));
            check (sounding.total() == keys && ons == keys, what, sounding.total(), keys);
            for (int b = 1; b < 100; ++b) run (rolling (b));
            check (sounding.total() == keys && ons == keys && offs == 0, "and is still sounding a beat later",
                   sounding.total(), keys);
            for (int k = 0; k < keys; ++k)
                in.addEvent (MidiMessage::noteOff (1, 60 + 4 * k), 0);
            for (int b = 100; b < 200; ++b) run (rolling (b));
            check (sounding.total() == 0 && offs == keys, "and ends once, at its key-up", offs, keys);
        };

        settings = {};
        settings.humanizeLayBackBeats = 0.125;      // 3000 samples: still waiting four blocks on
        HumanizeEngine heldHumanize;
        heldHumanize.setSettings (settings);
        heldAcrossPlay (heldHumanize, 1, "Play starts a delayed note whose key is still down");

        settings = {};
        settings.strumBeats = 0.5;                  // the second and third strings are still to come
        StrumEngine heldStrum;
        heldStrum.setSettings (settings);
        heldAcrossPlay (heldStrum, 3, "Play starts the strings of a held chord not yet struck");

        // A host playing at 400 bpm, where the transport's own tempo stops at 300: each block
        // starts a third of a block past where the last one's slope pointed. That is not a
        // jump, and neither is the block after one of no samples (run as one sample long).
        // Echo drops its repeats on a jump, so both repeats sounding says there was none.
        {
            settings = {};
            settings.echoRepeats = 2;
            settings.echoStepBeats = 0.25;
            NoteEchoEngine steady;
            steady.setSettings (settings);
            MidiBuffer in, out;
            in.ensureSize (1024);
            out.ensureSize (4096);
            const auto slope = 300.0 / 60.0 / rate, hostSpan = 400.0 / 60.0 / rate * blockSize;
            auto position = 0.0;
            int ons = 0;
            for (int b = 0; b < 120; ++b)
            {
                const bool empty = b == 6;
                Transport::BlockTime block;
                block.ppqPerSample = slope;
                block.playing = true;
                block.startPpq = position;
                block.endPpq = position + (empty ? 0.0 : slope * blockSize);
                if (b == 3)
                    in.addEvent (MidiMessage::noteOn (1, 60, (std::uint8_t) 100), 0);
                steady.process (in, out, block, empty ? 1 : blockSize);
                in.clear();
                for (const auto event : out)
                    if (event.getMessage().isNoteOn()) ++ons;
                if (! empty) position += hostSpan;
            }
            check (ons == 3, "a host tempo past the transport's range, and an empty block, are not jumps", ons, 3);

            // And the transport itself: its blocks take the host's slope, so each ends where
            // the host starts the next, and a tempo that ramps is not a locate.
            Transport transport;
            transport.setHostSyncEnabled (true);
            auto hostAt = 0.0, tempo = 400.0;
            int jumps = 0;
            auto worst = 0.0;
            for (int b = 0; b < 200; ++b)
            {
                transport.applyHostPosition (tempo, 4, 4, hostAt, true);
                const auto block = transport.advance (blockSize, rate);
                if (transport.consumeJumped()) ++jumps;
                const auto next = tempo + (b >= 100 ? 1.0 : 0.0);      // then a ramp, a bpm a block
                hostAt += (tempo + next) * 0.5 / 60.0 / rate * blockSize;
                if (b < 100) worst = std::max (worst, std::abs (block.endPpq - hostAt));
                tempo = next;
            }
            check (jumps == 0 && worst < 1.0e-9, "host blocks at 400 bpm and through a tempo ramp are not locates",
                   jumps, 0);
            transport.applyHostPosition (tempo, 4, 4, hostAt + 8.0, true);
            transport.advance (blockSize, rate);
            check (transport.consumeJumped(), "and a locate still is one");
        }

        // A change in how Length ends notes lets go of what the old way was holding.
        {
            MidiBuffer in, out;
            in.ensureSize (1024);
            out.ensureSize (4096);
            Sounding sounding;
            settings = {};
            settings.legato = true;
            NoteLengthEngine legato;
            legato.setSettings (settings);
            in.addEvent (MidiMessage::noteOn (1, 60, (std::uint8_t) 100), 0);
            in.addEvent (MidiMessage::noteOff (1, 60), 200);
            legato.process (in, out, parked(), blockSize);
            sounding.hear (out);
            check (sounding.total() == 1, "legato holds a note past its key", sounding.total(), 1);
            settings.legato = false;
            legato.setSettings (settings);
            in.clear();
            legato.process (in, out, parked(), blockSize);
            sounding.hear (out);
            check (sounding.total() == 0, "and legato switched off lets it go", sounding.total(), 0);
        }

        // Chance keeps a bit for each of the 128 notes: a dropped note 36 must not take the
        // note-off of note 100, which was played.
        {
            MidiBuffer in, out;
            in.ensureSize (1024);
            out.ensureSize (4096);
            Sounding sounding;
            settings = {};
            settings.chance = 0.0f;
            ChanceEngine chance;
            chance.setSettings (settings);
            in.addEvent (MidiMessage::noteOn (1, 36, (std::uint8_t) 100), 0);
            chance.process (in, out, parked(), blockSize);
            sounding.hear (out);
            settings.chance = 1.0f;
            chance.setSettings (settings);
            in.clear();
            in.addEvent (MidiMessage::noteOn (1, 100, (std::uint8_t) 100), 0);
            in.addEvent (MidiMessage::noteOff (1, 100), 300);
            chance.process (in, out, parked(), blockSize);
            sounding.hear (out);
            check (sounding.total() == 0, "a dropped note does not swallow the off of the note 64 above",
                   sounding.total(), 0);
        }
    }

    std::printf (failures == 0 ? "all good\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
