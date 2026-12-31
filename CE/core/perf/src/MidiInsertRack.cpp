#include "cp/MidiInsertRack.h"

namespace conspire::perf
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
void MidiInsertRack::releaseNoteModules (Module& module, MidiBuffer& out, int position)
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
    apply (module, slot, settingsOf (slot));
}

MidiInsertRack::SlotSettings MidiInsertRack::settingsOf (const MidiSlot& slot)
{
    SlotSettings settings;
    if (slot.usesArpEngine() || slot.type == "articulation")
        return settings;
    if (slot.type != "echo" && slot.type != "strum" && slot.type != "humanize" && slot.type != "chance"
        && slot.type != "length" && slot.type != "latch" && slot.type != "mpe")
    {
        settings.fx = settingsFor (slot);
        return settings;
    }

    // The Amount scales the module's main effect here, on the way to the engine; the
    // slot keeps the values that were set.
    auto& mod = settings.mod;
    mod = slot.mod;
    const auto a = clampTo (0.0f, 1.0f, slot.amount);
    if (a < 1.0f)
    {
        mod.strumBeats *= (double) a;
        mod.humanizeTimingBeats *= (double) a;
        mod.humanizeVelocity = roundToInt ((float) mod.humanizeVelocity * a);
        mod.humanizeGatePercent = roundToInt ((float) mod.humanizeGatePercent * a);
        mod.humanizeLayBackBeats *= (double) a;
        mod.humanizeSwing *= a;
        mod.echoRepeats = roundToInt ((float) mod.echoRepeats * a);
        mod.chance = 1.0f - (1.0f - mod.chance) * a;
    }
    return settings;
}

void MidiInsertRack::apply (Module& module, const MidiSlot& slot, const SlotSettings& settings)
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
        module.fx->setSettings (settings.fx);
    }
    else
    {
        const auto& mod = settings.mod;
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
    const SpinLock::ScopedLockType destinationLock(lock),sourceLock(source.lock);
    if(modules.size()>=maxSlots || source.modules.size()!=1 || source.modules[0]->type!=slot.type) return false;
    source.modules[0]->slotId=slot.slotId;
    modules.push_back(std::move(source.modules[0]));
    sounding = source.sounding;
    source.modules.clear();
    return true;
}

void MidiInsertRack::setSlots (const std::vector<MidiSlot>& slots)
{
    const int count = std::min (maxSlots, (int) slots.size());
    // Only this thread changes the module list, so it can be read here without the lock, and
    // the settings copied (strings, lists: memory) before the lock is taken. The audio thread
    // spins on that lock, and must not spin through an allocation.
    bool sameRoute = count == (int) modules.size();
    for (int i = 0; sameRoute && i < count; ++i)
        sameRoute = modules[i]->slotId == slots[i].slotId && modules[i]->type == slots[i].type
                 && modules[i]->bypassed == slots[i].bypassed;
    if (sameRoute)
    {
        std::vector<SlotSettings> settings;
        settings.reserve ((size_t) count);
        for (int i = 0; i < count; ++i)
            settings.push_back (settingsOf (slots[i]));
        const SpinLock::ScopedLockType guard (lock);
        for (int i = 0; i < count; ++i)
            apply (*modules[i], slots[i], settings[(size_t) i]);
        return;
    }

    std::vector<std::unique_ptr<Module>> replacement;
    for (int i = 0; i < count; ++i)
        replacement.push_back (build (slots[i]));
    const SpinLock::ScopedLockType guard (lock);
    // A changed route invalidates intermediate note mappings. Release the notes
    // the instrument actually received, before the new route plays its first block.
    for (int ch = 0; ch < 16; ++ch)
        for (int key = 0; key < 128; ++key)
            while (sounding[ch][key] > 0)
            {
                pendingFlush.addEvent (MidiMessage::noteOff (ch + 1, key), 0);
                --sounding[ch][key];
            }
    hasPendingFlush = ! pendingFlush.empty();
    modules.swap (replacement);
}

void MidiInsertRack::prepare (int maximumExpectedSamplesPerBlock)
{
    const auto size = (std::size_t) std::max (256, maximumExpectedSamplesPerBlock * 4);
    front.ensureSize (size);
    back.ensureSize (size);
    const SpinLock::ScopedLockType sl (lock);
    pendingFlush.ensureSize (size);
}

void MidiInsertRack::process (const MidiBuffer& in, MidiBuffer& out,
                              const Transport::BlockTime& block, int numSamples)
{
    const SpinLock::ScopedLockType sl (lock);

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
            module->arp->process (front, back, block, std::max (1, numSamples));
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
            module->echo->process (front, back, block, std::max (1, numSamples));
        else if (module->strum != nullptr)
            module->strum->process (front, back, block, std::max (1, numSamples));
        else if (module->humanize != nullptr)
            module->humanize->process (front, back, block, std::max (1, numSamples));
        else if (module->length != nullptr)
            module->length->process (front, back, block, std::max (1, numSamples));
        else if (module->chance != nullptr)
            module->chance->process (front, back, block, std::max (1, numSamples));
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
    if (hasPendingFlush)
    {
        out.addEvents (pendingFlush, 0, -1, 0);
        pendingFlush.clear();
        hasPendingFlush = false;
    }
    out.addEvents (front, 0, -1, 0);
    for (const auto event : front)
    {
        const auto msg = event.getMessage();
        if (msg.isNoteOnOrOff())
        {
            auto& count = sounding[msg.getChannel()-1][msg.getNoteNumber()];
            if (msg.isNoteOn()) ++count;
            else if (count > 0) --count;
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            sounding[msg.getChannel()-1].fill (0);
    }
    sampleClock += numSamples;
}

void MidiInsertRack::allNotesOff (MidiBuffer& out, int position)
{
    const SpinLock::ScopedLockType sl (lock);
    for (auto& module : modules)
    {
        if (module == nullptr)
            continue;
        if (module->fx != nullptr)  module->fx->allNotesOff (out, position);
        if (module->arp != nullptr) module->arp->allNotesOff (out, position);
        releaseNoteModules (*module, out, position);
    }

    sounding = {};
    for (const auto metadata : pendingFlush)
        out.addEvent (metadata.getMessage(), position);
    pendingFlush.clear();
    hasPendingFlush = false;
}

namespace
{
    template <typename Modules>
    auto* findChords (const Modules& modules, const std::string& slotId)
    {
        for (const auto& module : modules)
            if (module != nullptr && module->fx != nullptr
                && (! slotId.empty() ? module->slotId == slotId : module->type == "chord"))
                return module.get();
        return static_cast<decltype (modules.front().get())> (nullptr);
    }
}

bool MidiInsertRack::triggerChordPad (const std::string& slotId, int pad, int velocity)
{
    const SpinLock::ScopedLockType sl (lock);
    auto* module = findChords (modules, slotId);
    return module != nullptr && ! module->bypassed && module->fx->triggerPad (pad, velocity);
}

bool MidiInsertRack::moveChordProgression (const std::string& slotId, int value, bool absolute)
{
    const SpinLock::ScopedLockType sl (lock);
    auto* module = findChords (modules, slotId);
    return module != nullptr && module->fx->moveProgression (value, absolute);
}

MidiInsertRack::ChordsLive MidiInsertRack::chordsLive (const std::string& slotId) const
{
    ChordsLive live;
    const SpinLock::ScopedLockType sl (lock);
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

bool MidiInsertRack::sameEvents (const MidiBuffer& a, const MidiBuffer& b) noexcept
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
    const SpinLock::ScopedLockType sl (lock);
    int count = 0;
    for (const auto& module : modules)
        if (module != nullptr && count < maxSlots)
            out[(size_t) count++] = { module->slotId, module->activity.load (std::memory_order_relaxed) };
    return count;
}

ArpEngine::WalkSnapshot MidiInsertRack::arpWalk (const std::string& slotId) const
{
    const SpinLock::ScopedLockType sl (lock);
    for (const auto& module : modules)
        if (module && module->arp && module->slotId == slotId)
            return module->arp->walkSnapshot();
    return {};
}

MidiModuleTrace::Snapshot MidiInsertRack::trace (const std::string& slotId, double sampleRate)
{
    const SpinLock::ScopedLockType sl (lock);
    for (auto& module : modules)
        if (module && !module->bypassed && module->slotId == slotId)
        {
            auto snapshot = module->trace.read (sampleClock, static_cast<int64_t> (2 * std::max (1.0, sampleRate)));
            if (module->latch) snapshot.held = module->latch->heldNotes();
            return snapshot;
        }
    return {};
}

int MidiInsertRack::lastResponse (const std::string& slotId, bool expression) const
{
    const SpinLock::ScopedLockType sl (lock);
    for (const auto& module : modules)
        if (module && module->slotId == slotId && !module->bypassed && module->fx)
            return module->fx->lastResponse (expression);
    return -1;
}

int MidiInsertRack::arpPatternStep(const std::string& slotId) const noexcept
{
    const SpinLock::ScopedLockType sl (lock);
    for (const auto& module : modules)
        if (module != nullptr && module->arp != nullptr && (slotId.empty() || module->slotId==slotId))
            return module->arp->patternStep();
    return -1;
}

} // namespace conspire::perf

namespace conspire::perf
{

std::array<std::uint64_t, 2> MidiInsertRack::arpNotes(const std::string& slotId) const noexcept
{
    const SpinLock::ScopedLockType sl (lock);
    for (const auto& module : modules)
        if (module != nullptr && module->arp != nullptr && (slotId.empty() || module->slotId==slotId))
            return module->arp->takeNotes();
    return {};
}

} // namespace conspire::perf
