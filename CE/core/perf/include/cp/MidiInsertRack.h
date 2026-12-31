#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <memory>
#include <vector>

#include "ArpEngine.h"
#include "NoteModules.h"
#include "MpeTransformer.h"
#include "MidiFxChain.h"
#include "MidiModuleTrace.h"
#include <cr/PatternModel.h>

// MidiInsertRack — a part's MIDI modules, in the order the player put them.
//
// What this replaces was welded: zone filter, then one MidiFxChain doing transpose, scale,
// chord and velocity in that fixed order, then one ArpEngine. Chord-before-arp was a
// decision the code had made for every rig. Here the modules are a list — any order,
// several of a kind, each bypassable — which is what makes "arp into chorder" and "chorder
// into arp" both reachable, and they are genuinely different instruments.
//
// EVERY MODULE IS A PROVEN ENGINE. A note-shaping slot is a MidiFxChain configured to do
// exactly one job (transpose sets only transpose; chord only the chorder), and an arp slot
// is an ArpEngine. Nothing here re-implements note transformation, which matters because of
// the invariant below.
//
// THE NOTE-OFF INVARIANT, composed. Each stage can change which note leaves for a note that
// arrived, and the rules can change while a key is held; each engine already tracks what it
// actually emitted and releases exactly that. A chain does not weaken this — every stage
// keeps its own table, and the stage downstream sees the stage upstream's output as if it
// came from a keyboard. What a chain adds is the moment the CHAIN ITSELF changes under a
// held chord: the modules that were holding notes are about to be destroyed, so their
// releases are collected first and emitted by the new chain on its next block. That is why
// rebuilding is not just a swap.
//
// THREADING. setSlots() is the message thread; process() is the audio thread. The new
// module list is built outside the lock and swapped inside it, and the old one is destroyed
// outside it again — the audio thread is never blocked for longer than a vector swap, and
// nothing is allocated or freed while it holds the lock.

namespace conspire::perf
{

class MidiInsertRack
{
public:
    static constexpr int maxSlots = 8;

    MidiInsertRack();
    ~MidiInsertRack();

    MidiInsertRack (const MidiInsertRack&) = delete;
    MidiInsertRack& operator= (const MidiInsertRack&) = delete;

    /** Message thread: rebuilds the module list to match `slots`. Modules whose slot id and
        type are unchanged keep their live state (and their held notes) — retyping or
        removing a slot releases what it was holding through the pending flush. */
    bool appendAudition(MidiInsertRack& source,const MidiSlot& slot);
    void setSlots (const std::vector<MidiSlot>& slots);

    /** Sizes the internal buffers; call from prepareToPlay. */
    void prepare (int maximumExpectedSamplesPerBlock);

    /** Audio thread: runs `in` through every enabled module in order into `out`. */
    void process (const MidiBuffer& in, MidiBuffer& out,
                  const Transport::BlockTime& block, int numSamples);

    /** Releases everything every module is holding — the panic path reaches all of them. */
    void allNotesOff (MidiBuffer& out, int position);

    /** The first arpeggiator's live pattern step, for the UI playhead; -1 when none. */
    ArpEngine::WalkSnapshot arpWalk (const std::string& slotId) const;
    MidiModuleTrace::Snapshot trace (const std::string& slotId, double sampleRate);
    int lastResponse (const std::string& slotId, bool expression) const;
    int arpPatternStep(const std::string& slotId = {}) const noexcept;
    /** The first arp's notes (ArpEngine::takeNotes); none without an arp. */
    std::array<std::uint64_t, 2> arpNotes(const std::string& slotId = {}) const noexcept;

    // -- the Chords module's triggers and readout -----------------------------------------
    // `slotId` names a module; empty means the first Chords module in the chain.

    /** Message thread: a Pads-layer pad (bank * 8 + pad), velocity 0 = release. */
    bool triggerChordPad (const std::string& slotId, int pad, int velocity);
    /** Message thread: steps the progression by `value`, or to step `value` when absolute. */
    bool moveChordProgression (const std::string& slotId, int value, bool absolute);

    /** How many blocks each module has changed something in, by slot id: the module's light. */
    struct ModuleActivity { std::string slotId; std::uint32_t count = 0; };
    int moduleActivity (std::array<ModuleActivity, maxSlots>& out) const;

    struct ChordsLive
    {
        bool present = false;
        int likelyNext = -1;
        int lastChord = -1;         // set index last played from the set
        int step = 0;               // the progression step that plays next
        std::uint32_t pads = 0;      // bit N = pad N sounding
        int padChords[MidiFxSettings::maxPads] {};   // set chord per pad, -1 empty
    };
    ChordsLive chordsLive (const std::string& slotId = {}) const;

private:
    struct Module
    {
        std::string slotId;
        std::string type;
        bool bypassed = false;
        MidiModuleTrace trace;
        bool traceExpression = false;
        std::unique_ptr<MidiFxChain> fx;    // transpose / scale / chord / velocity / fx
        std::unique_ptr<ArpEngine> arp;     // "arp"
        // The later modules. One pointer each rather than a variant: each is a small
        // object, only one is ever non-null, and a short chain of ifs beats a visitor here.
        std::unique_ptr<NoteEchoEngine> echo;
        std::unique_ptr<StrumEngine> strum;
        std::unique_ptr<HumanizeEngine> humanize;
        std::unique_ptr<ChanceEngine> chance;
        std::unique_ptr<NoteLengthEngine> length;
        std::unique_ptr<LatchEngine> latch;
        std::unique_ptr<MpeTransformerEngine> mpe;
        std::atomic<std::uint32_t> activity { 0 };
    };

    static bool sameEvents (const MidiBuffer& a, const MidiBuffer& b) noexcept;

    static void releaseNoteModules (Module& module, MidiBuffer& out, int position);
    static std::unique_ptr<Module> build (const MidiSlot& slot);
    static void configure (Module& module, const MidiSlot& slot);
    /** What configure copies out of a slot, made before the lock is taken (it allocates);
        apply only stores it into the engines. */
    struct SlotSettings { MidiFxSettings fx; NoteModuleSettings mod; };
    static SlotSettings settingsOf (const MidiSlot& slot);
    static void apply (Module& module, const MidiSlot& slot, const SlotSettings& settings);

    mutable SpinLock lock;
    std::vector<std::unique_ptr<Module>> modules;   // guarded by `lock`
    MidiBuffer pendingFlush;                  // guarded by `lock`
    std::array<std::array<unsigned, 128>, 16> sounding {};
    bool hasPendingFlush = false;                   // guarded by `lock`

    int64_t sampleClock = 0;
    MidiBuffer front, back;   // audio thread only: the ping-pong between stages
};

} // namespace conspire::perf
