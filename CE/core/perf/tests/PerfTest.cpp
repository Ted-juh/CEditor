// The performance system works: a pattern compiled and played through the engine gives its notes
// at their sample times; a part's MIDI through its PartMidiStage with an arpeggiator on comes out
// arpeggiated on the engine's grid.

#include <cp/CompiledPattern.h>
#include <cp/PerformanceEngine.h>
#include <cp/RackStages.h>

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

    std::printf (failures == 0 ? "all good\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
