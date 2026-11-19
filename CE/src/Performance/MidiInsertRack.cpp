#include "MidiInsertRack.h"

namespace ceditor::perf
{

namespace
{
    /** The settings one module runs with: a note-shaping slot does exactly its own job, so
        a "transpose" slot cannot quietly also constrain a scale because the block it shares
        with the other types happens to carry one. "fx" is the migrated combined block and
        keeps every field, which is what makes a pre-chain session sound unchanged. */
    MidiFxSettings settingsFor (const MidiSlot& slot)
    {
        MidiFxSettings out;
        if (slot.type == "fx")
            return slot.fx;

        if (slot.type == "drumMap") out.drumNotes=slot.fx.drumNotes;
        if (slot.type == "key")
        {
            // Transpose and scale, the two halves of "what key am I playing in".
            out.transpose = slot.fx.transpose;
            out.transposeMode = slot.fx.transposeMode;
            out.constrainToScale = slot.fx.constrainToScale;
            out.scaleFold = slot.fx.scaleFold;
            out.scaleType = slot.fx.scaleType;
            out.scaleRoot = slot.fx.scaleRoot;
        }
        else if (slot.type == "chord")
        {
            out.chord = slot.fx.chord;
            out.chordFollow = slot.fx.chordFollow;
            out.chordFollowLow = slot.fx.chordFollowLow;
            out.chordFollowHigh = slot.fx.chordFollowHigh;
            out.chordInversion = slot.fx.chordInversion;
            out.chordVoicing = slot.fx.chordVoicing;
            out.chordVoiceLeading = slot.fx.chordVoiceLeading;
            out.chordBass = slot.fx.chordBass;
            out.chordTopAccent = slot.fx.chordTopAccent;
            out.chordKeyMap = slot.fx.chordKeyMap;
            out.chordSet = slot.fx.chordSet;
            out.keyMap = slot.fx.keyMap;
            out.chordPads = slot.fx.chordPads;
            out.padMap = slot.fx.padMap;
            out.chordProgression = slot.fx.chordProgression;
            out.progression = slot.fx.progression;
            out.progressionAdvance = slot.fx.progressionAdvance;
            out.progressionLow = slot.fx.progressionLow;
            out.progressionHigh = slot.fx.progressionHigh;
            // Diatonic chords are chosen per scale degree, so the chorder reads the scale
            // even when it is not folding anything into it.
            out.scaleType = slot.fx.scaleType;
            out.scaleRoot = slot.fx.scaleRoot;
        }
        else if (slot.type == "velocity")
        {
            out.velocityFixed = slot.fx.velocityFixed;
            out.velocityScale = slot.fx.velocityScale;
            out.responseProfileName = slot.fx.responseProfileName;
            out.velocityCurve = slot.fx.velocityCurve;
            out.velocityInputMin = slot.fx.velocityInputMin;
            out.velocityInputMax = slot.fx.velocityInputMax;
            out.velocityOutputMin = slot.fx.velocityOutputMin;
            out.velocityOutputMax = slot.fx.velocityOutputMax;
            out.velocityCurveValues = slot.fx.velocityCurveValues;
            out.expressionEnabled = slot.fx.expressionEnabled;
            out.expressionSource = slot.fx.expressionSource;
            out.expressionCc = slot.fx.expressionCc;
            out.expressionCurve = slot.fx.expressionCurve;
            out.expressionInputMin = slot.fx.expressionInputMin;
            out.expressionInputMax = slot.fx.expressionInputMax;
            out.expressionOutputMin = slot.fx.expressionOutputMin;
            out.expressionOutputMax = slot.fx.expressionOutputMax;
            out.expressionCurveValues = slot.fx.expressionCurveValues;
        }

        return out;
    }
} // namespace

MidiInsertRack::MidiInsertRack() = default;
MidiInsertRack::~MidiInsertRack() = default;

/** Every later module lets go, whichever one this is. Written once because there are two
    paths that must reach all of them — panic, and a slot being retyped or removed — and a
    module missed by either leaves a note sounding with nothing left to end it. */
void MidiInsertRack::releaseNoteModules (Module& module, juce::MidiBuffer& out, int position)
{
    if (module.echo != nullptr)     module.echo->allNotesOff (out, position);
    if (module.strum != nullptr)    module.strum->allNotesOff (out, position);
    if (module.humanize != nullptr) module.humanize->allNotesOff (out, position);
    if (module.chance != nullptr)   module.chance->allNotesOff (out, position);
    if (module.length != nullptr)   module.length->allNotesOff (out, position);
    if (module.latch != nullptr)    module.latch->allNotesOff (out, position);
    if (module.mpe != nullptr)      module.mpe->allNotesOff (out, position);
}

std::unique_ptr<MidiInsertRack::Module> MidiInsertRack::build (const MidiSlot& slot)
{
    auto module = std::make_unique<Module>();
    module->slotId = slot.slotId;
    module->type = slot.type;
    module->traceExpression = slot.type == "mpe";

    if (slot.usesArpEngine())            module->arp      = std::make_unique<ArpEngine>();
    else if (slot.type == "echo")      module->echo     = std::make_unique<NoteEchoEngine>();
    else if (slot.type == "strum")     module->strum    = std::make_unique<StrumEngine>();
    else if (slot.type == "humanize")  module->humanize = std::make_unique<HumanizeEngine>();
    else if (slot.type == "chance")    module->chance   = std::make_unique<ChanceEngine>();
    else if (slot.type == "length")    module->length   = std::make_unique<NoteLengthEngine>();
    else if (slot.type == "latch")     module->latch    = std::make_unique<LatchEngine>();
    else if (slot.type == "mpe")       module->mpe      = std::make_unique<MpeTransformerEngine>();
    else if (slot.type == "articulation") {} // the part wrapper owns this control stage
    else                               module->fx       = std::make_unique<MidiFxChain>();

    configure (*module, slot);
    return module;
}

void MidiInsertRack::configure (Module& module, const MidiSlot& slot)
{
    module.bypassed = slot.bypassed;

    if (module.arp != nullptr)
    {
        module.arp->setSettings (slot.arp);
        module.arp->setScaleMask (scaleMask (slot.fx.scaleType, slot.fx.scaleRoot));
        module.arp->setConstrainToScale (slot.arp.constrainToScale);
    }
    else if (module.fx != nullptr)
    {
        module.fx->setSettings (settingsFor (slot));
    }
    else
    {
        // The Amount scales the module's main effect here, on the way to the engine; the
        // slot keeps the values that were set.
        auto mod = slot.mod;
        const auto a = juce::jlimit (0.0f, 1.0f, slot.amount);
        if (a < 1.0f)
        {
            mod.strumBeats *= (double) a;
            mod.humanizeTimingBeats *= (double) a;
            mod.humanizeVelocity = juce::roundToInt ((float) mod.humanizeVelocity * a);
            mod.humanizeGatePercent = juce::roundToInt ((float) mod.humanizeGatePercent * a);
            mod.humanizeLayBackBeats *= (double) a;
            mod.humanizeSwing *= a;
            mod.echoRepeats = juce::roundToInt ((float) mod.echoRepeats * a);
            mod.chance = 1.0f - (1.0f - mod.chance) * a;
        }
        if (module.echo != nullptr)
        {
            module.echo->setSettings (mod);
            module.echo->setScaleMask (scaleMask (slot.fx.scaleType, slot.fx.scaleRoot));
        }
        if (module.strum != nullptr)    module.strum->setSettings (mod);
        if (module.humanize != nullptr) module.humanize->setSettings (mod);
        if (module.chance != nullptr)   module.chance->setSettings (mod);
        if (module.length != nullptr)   module.length->setSettings (slot.mod);
        if (module.latch != nullptr)    module.latch->setSettings (slot.mod);
        if (module.mpe != nullptr)      module.mpe->setSettings (slot.mod);
    }
}

bool MidiInsertRack::appendAudition(MidiInsertRack& source,const MidiSlot& slot)
{
    // Called by the part with its callback suspended. Keeping the processor transfers
    // outstanding strums, delays and held notes along with the setting the player heard.
    const juce::SpinLock::ScopedLockType destinationLock(lock),sourceLock(source.lock);
    if(modules.size()>=maxSlots || source.modules.size()!=1 || source.modules[0]->type!=slot.type) return false;
    source.modules[0]->slotId=slot.slotId;
    modules.push_back(std::move(source.modules[0]));
    source.modules.clear();
    return true;
}

void MidiInsertRack::setSlots (const juce::Array<MidiSlot>& slots)
{
    // Built outside the lock: allocation is the message thread's business, never the audio
    // thread's. A slot that kept its id AND its type keeps its live module, so editing a
    // knob mid-performance never restarts an arpeggio or strands a held note.
    std::vector<std::unique_ptr<Module>> rebuilt;
    std::vector<std::unique_ptr<Module>> retired;
    juce::MidiBuffer stranded;

    {
        const juce::SpinLock::ScopedLockType sl (lock);
        rebuilt.reserve ((std::size_t) juce::jmin (maxSlots, slots.size()));

        for (int i = 0; i < slots.size() && i < maxSlots; ++i)
        {
            const auto& slot = slots.getReference (i);

            auto existing = std::find_if (modules.begin(), modules.end(),
                                          [&slot] (const std::unique_ptr<Module>& candidate)
                                          {
                                              return candidate != nullptr
                                                  && candidate->slotId == slot.slotId
                                                  && candidate->type == slot.type;
                                          });

            if (existing != modules.end())
            {
                if (! (**existing).bypassed && slot.bypassed)
                {
                    if ((**existing).fx != nullptr)  (**existing).fx->allNotesOff (stranded, 0);
                    if ((**existing).arp != nullptr) (**existing).arp->allNotesOff (stranded, 0);
                    releaseNoteModules (**existing, stranded, 0);
                }
                configure (**existing, slot);
                rebuilt.push_back (std::move (*existing));
            }
            else
            {
                rebuilt.push_back (nullptr);   // filled outside the lock, below
            }
        }

        // Whatever survived here is leaving the chain — retyped, removed or reordered out.
        // It may be holding notes, and it is about to be destroyed, so collect its releases
        // now: the new chain emits them on its next block and nothing is left sounding.
        for (auto& module : modules)
        {
            if (module == nullptr)
                continue;
            if (module->fx != nullptr)  module->fx->allNotesOff (stranded, 0);
            if (module->arp != nullptr) module->arp->allNotesOff (stranded, 0);
            releaseNoteModules (*module, stranded, 0);
            retired.push_back (std::move (module));
        }
        modules.clear();
    }

    // The genuinely new modules are constructed here, off the lock.
    for (int i = 0; i < (int) rebuilt.size(); ++i)
        if (rebuilt[(std::size_t) i] == nullptr)
            rebuilt[(std::size_t) i] = build (slots.getReference (i));

    {
        const juce::SpinLock::ScopedLockType sl (lock);
        modules.swap (rebuilt);
        for (const auto metadata : stranded)
            pendingFlush.addEvent (metadata.getMessage(), 0);
        hasPendingFlush = hasPendingFlush || ! stranded.isEmpty();
    }

    // `retired` and the leftovers in `rebuilt` free here, outside the lock.
}

void MidiInsertRack::prepare (int maximumExpectedSamplesPerBlock)
{
    const auto size = (std::size_t) juce::jmax (256, maximumExpectedSamplesPerBlock * 4);
    front.ensureSize (size);
    back.ensureSize (size);
    const juce::SpinLock::ScopedLockType sl (lock);
    pendingFlush.ensureSize (size);
}

void MidiInsertRack::process (const juce::MidiBuffer& in, juce::MidiBuffer& out,
                              const Transport::BlockTime& block, int numSamples)
{
    const juce::SpinLock::ScopedLockType sl (lock);

    front.clear();
    front.addEvents (in, 0, -1, 0);

    for (const auto& module : modules)
    {
        if (module == nullptr || module->bypassed)
            continue;

        if (module->arp != nullptr)
        {
            // A disabled arp is a straight copy inside the engine itself, so it stays in
            // the chain rather than being skipped — that is what keeps its own note
            // bookkeeping honest across an enable/disable while keys are down.
            module->arp->process (front, back, block, juce::jmax (1, numSamples));
        }
        else if (module->fx != nullptr)
        {
            // Even a currently transparent stage must see note-offs. It may have emitted a
            // transformed note before its settings changed, and only its tracking table knows
            // which pitch must be released.
            module->fx->process (front, back);
        }
        // The later modules. Every one of them stays in the chain even when it is doing
        // nothing, for the arp's reason: each owns notes it emitted or note-offs it swallowed,
        // and a module skipped mid-phrase is a module that never gets to let go.
        else if (module->echo != nullptr)
            module->echo->process (front, back, block, juce::jmax (1, numSamples));
        else if (module->strum != nullptr)
            module->strum->process (front, back, block, juce::jmax (1, numSamples));
        else if (module->humanize != nullptr)
            module->humanize->process (front, back, block, juce::jmax (1, numSamples));
        else if (module->length != nullptr)
            module->length->process (front, back, block, juce::jmax (1, numSamples));
        else if (module->chance != nullptr)
            module->chance->process (front, back, block, juce::jmax (1, numSamples));
        else if (module->latch != nullptr)
            module->latch->process (front, back);
        else if (module->mpe != nullptr)
            module->mpe->process (front, back);
        else
        {
            continue;
        }

        // The module's light: did it change anything this block?
        if (! sameEvents (front, back))
            module->activity.fetch_add (1, std::memory_order_relaxed);

        module->trace.capture (sampleClock, front, back, module->traceExpression);
        front.swapWith (back);
    }

    out.clear();
    out.addEvents (front, 0, -1, 0);
    sampleClock += numSamples;

    // Releases owed by modules that left the chain mid-note: emitted by whoever is here
    // now, at the top of the block, so a rebuild under a held chord ends in silence rather
    // than a stuck note.
    if (hasPendingFlush)
    {
        for (const auto metadata : pendingFlush)
            out.addEvent (metadata.getMessage(), 0);
        pendingFlush.clear();
        hasPendingFlush = false;
    }
}

void MidiInsertRack::allNotesOff (juce::MidiBuffer& out, int position)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    for (auto& module : modules)
    {
        if (module == nullptr)
            continue;
        if (module->fx != nullptr)  module->fx->allNotesOff (out, position);
        if (module->arp != nullptr) module->arp->allNotesOff (out, position);
        releaseNoteModules (*module, out, position);
    }

    for (const auto metadata : pendingFlush)
        out.addEvent (metadata.getMessage(), position);
    pendingFlush.clear();
    hasPendingFlush = false;
}

namespace
{
    template <typename Modules>
    auto* findChords (const Modules& modules, const juce::String& slotId)
    {
        for (const auto& module : modules)
            if (module != nullptr && module->fx != nullptr
                && (slotId.isNotEmpty() ? module->slotId == slotId : module->type == "chord"))
                return module.get();
        return static_cast<decltype (modules.front().get())> (nullptr);
    }
}

bool MidiInsertRack::triggerChordPad (const juce::String& slotId, int pad, int velocity)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto* module = findChords (modules, slotId);
    return module != nullptr && ! module->bypassed && module->fx->triggerPad (pad, velocity);
}

bool MidiInsertRack::moveChordProgression (const juce::String& slotId, int value, bool absolute)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    auto* module = findChords (modules, slotId);
    return module != nullptr && module->fx->moveProgression (value, absolute);
}

MidiInsertRack::ChordsLive MidiInsertRack::chordsLive (const juce::String& slotId) const
{
    ChordsLive live;
    const juce::SpinLock::ScopedLockType sl (lock);
    const auto* module = findChords (modules, slotId);
    if (module == nullptr)
        return live;
    live.present = true;
    live.lastChord = module->fx->lastSetChord();
    live.likelyNext = module->fx->likelyNextChord();
    live.step = module->fx->progressionStep();
    live.pads = module->fx->soundingPads();
    for (int pad = 0; pad < MidiFxSettings::maxPads; ++pad)
        live.padChords[pad] = module->fx->padSetChord (pad);
    return live;
}

bool MidiInsertRack::sameEvents (const juce::MidiBuffer& a, const juce::MidiBuffer& b) noexcept
{
    if (a.getNumEvents() != b.getNumEvents())
        return false;
    auto i = a.begin();
    auto j = b.begin();
    for (; i != a.end() && j != b.end(); ++i, ++j)
    {
        const auto x = *i;
        const auto y = *j;
        if (x.samplePosition != y.samplePosition || x.numBytes != y.numBytes
            || std::memcmp (x.data, y.data, (size_t) x.numBytes) != 0)
            return false;
    }
    return true;
}

int MidiInsertRack::moduleActivity (std::array<ModuleActivity, maxSlots>& out) const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    int count = 0;
    for (const auto& module : modules)
        if (module != nullptr && count < maxSlots)
            out[(size_t) count++] = { module->slotId, module->activity.load (std::memory_order_relaxed) };
    return count;
}

ArpEngine::WalkSnapshot MidiInsertRack::arpWalk (const juce::String& slotId) const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    for (const auto& module : modules)
        if (module && module->arp && module->slotId == slotId)
            return module->arp->walkSnapshot();
    return {};
}

MidiModuleTrace::Snapshot MidiInsertRack::trace (const juce::String& slotId, double sampleRate)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    for (auto& module : modules)
        if (module && !module->bypassed && module->slotId == slotId)
        {
            auto snapshot = module->trace.read (sampleClock, static_cast<int64_t> (2 * juce::jmax (1.0, sampleRate)));
            if (module->latch) snapshot.held = module->latch->heldNotes();
            return snapshot;
        }
    return {};
}

int MidiInsertRack::lastResponse (const juce::String& slotId, bool expression) const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    for (const auto& module : modules)
        if (module && module->slotId == slotId && !module->bypassed && module->fx)
            return module->fx->lastResponse (expression);
    return -1;
}

int MidiInsertRack::arpPatternStep(const juce::String& slotId) const noexcept
{
    const juce::SpinLock::ScopedLockType sl (lock);
    for (const auto& module : modules)
        if (module != nullptr && module->arp != nullptr && (slotId.isEmpty() || module->slotId==slotId))
            return module->arp->patternStep();
    return -1;
}

} // namespace ceditor::perf

namespace ceditor::perf
{

std::array<std::uint64_t, 2> MidiInsertRack::arpNotes(const juce::String& slotId) const noexcept
{
    const juce::SpinLock::ScopedLockType sl (lock);
    for (const auto& module : modules)
        if (module != nullptr && module->arp != nullptr && (slotId.isEmpty() || module->slotId==slotId))
            return module->arp->takeNotes();
    return {};
}

} // namespace ceditor::perf
