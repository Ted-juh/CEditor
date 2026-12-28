// cp/RackStages.h — the performance system plugged into the rack.
//
// ported: the old rack ran the engine as a graph node (PerformanceEngineProcessor) ahead of every
// part, and gave every part a MIDI filter node (PartMidiFilterProcessor) and a fader that read the
// engine's gate and duck lanes (GainPanProcessor's duckEngine). The rack of conspire (cr) has no
// graph of processors; it asks for these three things by interface, and here they are:
//
//   EngineHook   cr::PerformanceHook: the engine's block (with replay and audition entering the
//                keyboard MIDI the parts see) and the MIDI clock it sends.
//   PartStage    cr::PartMidiStage: one part's articulations (before its key zone), steering-only
//                parts, the engine's staging for it, its MIDI insert chain with the module
//                preview, show transpose and MIDI backing; and (processAudio) the gate and duck
//                lanes in its fader.
//   attachToRack sets both on a RackHost.

#pragma once

#include "ArticulationManager.h"
#include "MidiBacking.h"
#include "MidiClockOutput.h"
#include "MidiInsertRack.h"
#include "PerformanceEngine.h"

#include <cr/MidiFilter.h>
#include <cr/RackHost.h>

#include <array>
#include <atomic>
#include <memory>

namespace conspire::perf
{

/** The engine's share of each block (was PerformanceEngineProcessor). */
class EngineHook final : public cr::PerformanceHook
{
public:
    explicit EngineHook (std::shared_ptr<PerformanceEngine> engineToRun);

    void prepare (double sampleRate, int maxFrames) override;
    void process (int frames, cr::MidiEvents& keyboard) noexcept override;

    PerformanceEngine& getEngine() noexcept           { return *engine; }
    MidiClockOutput& clockOutput() noexcept           { return clock; }
    /** Main thread: the clock goes where the rack's clock output says (RackHost::setClockOutput);
        call again when that changes. */
    void sendClockTo (const cr::RackHost& rack);

private:
    std::shared_ptr<PerformanceEngine> engine;
    MidiClockOutput clock;
    MidiBuffer combined;
};

/** One part's performance MIDI (was PartMidiFilterProcessor, less the key zone and the queued
    messages, which the rack's own part MIDI unit does). */
class PartStage final : public cr::PartMidiStage
{
public:
    /** `engineToRead` may be null: a part with no engine behind it. */
    explicit PartStage (PerformanceEngine* engineToRead = nullptr);

    MidiBackingPlayer backing;
    MidiInsertRack& getMidiInserts() noexcept                { return inserts; }
    ArticulationManagerEngine& getArticulations() noexcept   { return articulations; }

    void prepare (double sampleRate, int maxFrames) override;
    void processInput (cr::MidiEvents& events, int frames) noexcept override;
    void process (cr::MidiEvents& events, int frames) noexcept override;
    void processAudio (const cr::AudioBlock& audio) noexcept override;

    void setPartIndex (int index) override                  { partIndex.store (index); }
    void setPartEnabled (bool enabled) override;
    void setPartInputChannel (int channel) override         { articulations.setPartInputChannel (channel); }

    void setMidiChain (const std::vector<MidiSlot>& slots, bool commitAudition) override;
    void previewModule (const std::vector<MidiSlot>& slots) override;
    void setShowTranspose (int semitones) override;
    void requestPanic() override;
    cv::Value arpWalk (const std::string& slotId) const override;
    int arpPatternStep (const std::string& slotId) const override;
    std::array<std::uint64_t, 2> arpNotes (const std::string& slotId) const override;
    void selectArticulation (const std::string& slotId, const std::string& entry) override;
    bool isArticulationSelected (const std::string& slotId, const std::string& entry) const override;
    cv::Value moduleTrace (const std::string& slotId) const override;
    int lastModuleResponse (const std::string& slotId, bool expression) const override;
    bool triggerChordPad (const std::string& slotId, int pad, int velocity) override;
    bool moveChordProgression (const std::string& slotId, int value, bool absolute) override;
    cv::Value chordsLive (const std::string& slotId) const override;
    cv::Value moduleActivity() const override;

private:
    using Notes = std::array<std::array<std::uint8_t, 128>, 16>;
    static void trackNotes (Notes& notes, const MidiBuffer& events);
    void processPreview (const Transport::BlockTime& block, int samples, bool panic);
    int engineSlot() const noexcept;

    PerformanceEngine* engine = nullptr;
    std::atomic<int> partIndex { -1 };
    std::atomic<bool> partEnabled { true };
    std::atomic<bool> eventChainPanicRequested { false };
    double backingRate = 44100;

    // ported: the graph's callback lock, which the old node's processBlock ran under and its
    // chain setters took: the chain, the preview and their bookkeeping.
    mutable SpinLock callbackLock;
    ArticulationManagerEngine articulations;
    mutable MidiInsertRack inserts;
    cr::PartMidiFilter showPitch;

    Notes previewHeld {}, previewSounding {};
    MidiBuffer previewIn, previewOut;
    std::unique_ptr<MidiInsertRack> preview;
    std::atomic<int> previewBlockSize { 512 };
    bool previewChanged = false;

    MidiBuffer input, articulationInput, articulationActions, articulationStaging, stagingActions;
    MidiBuffer scratch, merged, afterFx, panicEvents, pitched, backingEvents;

    // The fader's gate and duck state (was GainPanProcessor's).
    double measurementRate = 44100;
    float gateTarget = 1.f, gateLevel = 1.f;
    float duckGain = 1.f, duckTarget = 1.f, duckAttack = 0.f, duckRelease = 0.f;
    int attackSamples = 0, holdSamples = 0;
};

/** Gives the rack its engine (with an EngineHook) and every part a PartStage reading it. Main
    thread, at start-up. Returns the hook (its clock output is set from the rack's). */
std::shared_ptr<EngineHook> attachToRack (cr::RackHost& rack, std::shared_ptr<PerformanceEngine> engine);

} // namespace conspire::perf
