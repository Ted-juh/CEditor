// The rack's document: editing, and reading and writing the session JSON the old rack wrote.

#include "Compat.h"
#include "Read.h"

#include <cr/RackModel.h>

#include <cb/Text.h>

#include <cstdio>
#include <random>
#include <set>

namespace cr
{
namespace txt = conspire::txt;

// -- identities and digests ----------------------------------------------------------------------

std::string makeId()
{
    static thread_local std::mt19937_64 generator { [] {
        std::random_device device;
        return (std::uint64_t (device()) << 32) ^ device();
    }() };
    std::uint8_t bytes[16];
    for (int i = 0; i < 16; i += 8)
    {
        const auto r = generator();
        for (int j = 0; j < 8; ++j) bytes[i + j] = (std::uint8_t) (r >> (8 * j));
    }
    bytes[6] = (std::uint8_t) ((bytes[6] & 0x0f) | 0x40);   // version 4
    bytes[8] = (std::uint8_t) ((bytes[8] & 0x3f) | 0x80);   // RFC 4122 variant
    char text[37];
    std::snprintf (text, sizeof (text),
                   "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                   bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7],
                   bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);
    return text;
}

std::string stateHash (const std::string& base64State)
{
    if (base64State.empty()) return {};
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto c : base64State)
    {
        hash ^= static_cast<std::uint8_t> (c);
        hash *= 1099511628211ull;
    }
    return txt::toHexString (static_cast<long long> (hash)) + "-" + std::to_string (base64State.size());
}

bool stateHashMatches (const std::string& base64State, const std::string& storedHash)
{
    return storedHash.empty() || storedHash == stateHash (base64State);
}

// -- pages ---------------------------------------------------------------------------------------

ControlPage ControlPage::create (const std::string& name, int numSlots)
{
    ControlPage page;
    page.pageId = makeId();
    page.name = name;
    for (int i = 1; i <= std::max (1, numSlots); ++i)
    {
        ControlSlot slot;
        slot.slotId = "s" + std::to_string (i);
        slot.kind = "encoder";
        slot.index = i - 1;
        page.slots.push_back (std::move (slot));
    }
    return page;
}

ControlSlot* ControlPage::findSlot (const std::string& slotId)
{
    for (auto& slot : slots)
        if (slot.slotId == slotId) return &slot;
    return nullptr;
}

const ControlSlot* ControlPage::findSlot (const std::string& slotId) const
{
    return const_cast<ControlPage*> (this)->findSlot (slotId);
}

ControlSlot* ControlPage::findSurfaceSlot (const std::string& kind, int index, int layer)
{
    if (index < 0) return nullptr;
    for (auto& slot : slots)
        if (slot.kind == kind && slot.index == index && slot.layer == layer) return &slot;
    return nullptr;
}

const ControlSlot* ControlPage::findSurfaceSlot (const std::string& kind, int index, int layer) const
{
    return const_cast<ControlPage*> (this)->findSurfaceSlot (kind, index, layer);
}

int padLayerColour (int layer)
{
    switch (layer)
    {
        case 0:  return 0xFFA500;
        case 1:  return 0x00C8FF;
        case 2:  return 0xE040FF;
        default: return 0x40FF60;
    }
}

int ControlPage::padLayerCount (int padIndex) const
{
    const auto found = padLayers.find (padIndex);
    return found != padLayers.end() ? found->second.count : 1;
}

int ControlPage::activePadLayer (int padIndex) const
{
    const auto found = padLayers.find (padIndex);
    return found != padLayers.end() ? found->second.active : 0;
}

void ControlPage::setPadLayerCount (int padIndex, int count)
{
    auto& layers = padLayers[padIndex];
    layers.count = std::clamp (count, 1, maxPadLayers);
    if (layers.active >= layers.count) layers.active = 0;
    if (layers.count == 1 && layers.active == 0) padLayers.erase (padIndex);
}

bool ControlPage::setActivePadLayer (int padIndex, int layer)
{
    if (layer < 0 || layer >= padLayerCount (padIndex)) return false;
    if (layer == 0 && padLayerCount (padIndex) == 1) return true;
    padLayers[padIndex].active = layer;
    return true;
}

int ControlPage::cyclePadLayer (int padIndex)
{
    const auto count = padLayerCount (padIndex);
    if (count <= 1) return 0;
    auto& layers = padLayers[padIndex];
    layers.active = (layers.active + 1) % count;
    return layers.active;
}

void ControlPage::setFaderLayerCount (int count)
{
    faderLayers.count = std::clamp (count, 1, maxPadLayers);
    if (faderLayers.active >= faderLayers.count) faderLayers.active = 0;
}

bool ControlPage::setActiveFaderLayer (int layer)
{
    if (layer < 0 || layer >= faderLayers.count) return false;
    faderLayers.active = layer;
    return true;
}

int ControlPage::stepFaderLayer (int delta)
{
    const auto count = faderLayers.count;
    faderLayers.active = ((faderLayers.active + delta) % count + count) % count;
    return faderLayers.active;
}

bool ControlPage::isLive (const ControlSlot& slot) const
{
    if (slot.kind == "pad") return slot.layer == activePadLayer (slot.index);
    if (slot.kind == "fader") return slot.layer == faderLayers.active;
    return true;
}

// -- the performance -------------------------------------------------------------------------------

Performance Performance::create()
{
    Performance p;
    p.performanceId = makeId();
    p.grooves = perf::GrooveTemplate::factoryTemplates();
    p.gestureShapes = perf::GestureShape::factoryShapes();
    return p;
}

std::string Performance::addPart()
{
    RackPart part;
    part.partId = makeId();
    // A new part starts with the two modules a migrated one gets, both idle: the chain is what
    // a person edits, so it never starts as an empty mystery.
    part.midiChain = perf::migrateLegacyEventChain (part.midiFx, part.arp);
    parts.push_back (part);
    if (focusedPartId.empty()) focusedPartId = part.partId;
    return part.partId;
}

std::vector<int> Performance::controlShortcuts() const
{
    std::vector<int> slots (pages.size(), -2);
    if (controllerNavigation.isArray())
        for (const auto& row : controllerNavigation.asArray())
            for (size_t i = 0; i < pages.size(); ++i)
                if (pages[i].pageId == read::text (row, "id"))
                    slots[i] = read::integer (row, "shortcut", 0, -1, 999);
    for (size_t i = 0; i < pages.size(); ++i)
    {
        if (slots[i] != -2) continue;
        int key = (int) i;
        while (key < 1000)
        {
            bool reserved = false;
            for (const auto& bank : shortcutBanks)
                if (bank.index == key / 5) { reserved = true; break; }
            if (! reserved && std::find (slots.begin(), slots.end(), key) == slots.end()) break;
            ++key;
        }
        slots[i] = key < 1000 ? key : -1;
    }
    return slots;
}

void Performance::ensurePartBank (const RackPart& part)
{
    if (part.hardware || part.pluginCeId.empty()) return;
    bool occupied[200] {};
    for (const auto& bank : shortcutBanks)
    {
        if (bank.partId == part.partId) return;
        if (bank.index >= 0 && bank.index < 200) occupied[bank.index] = true;
    }
    for (int slot : controlShortcuts())
        if (slot >= 0 && slot / 5 < 200) occupied[slot / 5] = true;
    for (int i = 0; i < 200; ++i)
        if (! occupied[i]) { shortcutBanks.push_back ({ i, part.partId, {} }); return; }
}

std::string Performance::bankName (const ShortcutBank& bank) const
{
    if (! bank.customName.empty()) return bank.customName;
    if (const auto* part = findPart (bank.partId)) return part->pluginName;
    return {};
}

cv::Value Performance::bankState() const
{
    cv::Array result;
    for (const auto& bank : shortcutBanks)
        result.emplace_back (cv::Object { { "index", bank.index }, { "partId", bank.partId },
                                          { "customName", bank.customName }, { "name", bankName (bank) } });
    return result;
}

bool Performance::removePart (const std::string& partId)
{
    const auto index = indexOfPart (partId);
    if (index < 0) return false;

    const auto shortcuts = controlShortcuts();
    for (int i = (int) shortcutBanks.size(); --i >= 0;)
    {
        auto& bank = shortcutBanks[(size_t) i];
        if (bank.partId != partId) continue;
        bool used = false;
        for (int slot : shortcuts)
            if (slot >= 0 && slot / 5 == bank.index) used = true;
        if (used) { bank.customName = bankName (bank); bank.partId.clear(); }
        else shortcutBanks.erase (shortcutBanks.begin() + i);
    }
    parts.erase (parts.begin() + index);

    // A layer cannot keep a destination that is gone; a one-member group is no longer a
    // routing decision, so it dissolves and its part goes back to the keyboard path.
    for (int g = (int) layerGroups.size(); --g >= 0;)
    {
        auto& members = layerGroups[(size_t) g].members;
        std::erase_if (members, [&] (const LayerMember& m) { return m.partId == partId; });
        if (members.size() < 2) layerGroups.erase (layerGroups.begin() + g);
    }

    if (focusedPartId == partId)
        focusedPartId = parts.empty() ? std::string() : parts.front().partId;
    return true;
}

bool Performance::movePart (const std::string& partId, int newIndex)
{
    const auto index = indexOfPart (partId);
    if (index < 0) return false;
    auto part = std::move (parts[(size_t) index]);
    parts.erase (parts.begin() + index);
    const auto to = std::clamp (newIndex, 0, (int) parts.size());
    parts.insert (parts.begin() + to, std::move (part));
    return true;
}

std::string Performance::focusedMidiPart() const
{
    const auto* focused = findPart (focusedPartId);
    if (focused != nullptr && ! focused->liveInput) return focusedPartId;
    for (const auto& part : parts)
        if (! part.liveInput) return part.partId;
    return {};
}

RackPart* Performance::findPart (const std::string& partId)
{
    for (auto& part : parts)
        if (part.partId == partId) return &part;
    return nullptr;
}

const RackPart* Performance::findPart (const std::string& partId) const
{
    return const_cast<Performance*> (this)->findPart (partId);
}

int Performance::indexOfPart (const std::string& partId) const
{
    for (size_t i = 0; i < parts.size(); ++i)
        if (parts[i].partId == partId) return (int) i;
    return -1;
}

ControlPage* Performance::findPage (const std::string& pageId)
{
    for (auto& page : pages)
        if (page.pageId == pageId) return &page;
    return nullptr;
}

const ControlPage* Performance::findPage (const std::string& pageId) const
{
    return const_cast<Performance*> (this)->findPage (pageId);
}

Macro* Performance::findMacro (const std::string& macroId)
{
    for (auto& macro : macros)
        if (macro.macroId == macroId) return &macro;
    return nullptr;
}

const Macro* Performance::findMacro (const std::string& macroId) const
{
    return const_cast<Performance*> (this)->findMacro (macroId);
}

ReturnChain* Performance::findReturn (const std::string& returnId)
{
    for (auto& chain : returns)
        if (chain.returnId == returnId) return &chain;
    return nullptr;
}

const ReturnChain* Performance::findReturn (const std::string& returnId) const
{
    return const_cast<Performance*> (this)->findReturn (returnId);
}

BusChain* Performance::findBus (const std::string& busId)
{
    for (auto& bus : buses)
        if (bus.busId == busId) return &bus;
    return nullptr;
}

const BusChain* Performance::findBus (const std::string& busId) const
{
    return const_cast<Performance*> (this)->findBus (busId);
}

bool Performance::busRoutingWouldLoop (const std::string& busId, const std::string& destinationId) const
{
    if (destinationId.empty()) return false;
    if (destinationId == busId) return true;
    auto at = destinationId;
    for (size_t hops = 0; hops <= buses.size(); ++hops)
    {
        const auto* bus = findBus (at);
        if (bus == nullptr) return false;
        if (bus->destinationBusId == busId) return true;
        at = bus->destinationBusId;
        if (at.empty()) return false;
    }
    return true;
}

bool Performance::midiRoutingWouldLoop (const std::string& partId, const std::string& sourcePartId) const
{
    if (sourcePartId.empty()) return false;
    if (sourcePartId == partId) return true;
    auto at = sourcePartId;
    for (size_t hops = 0; hops <= parts.size(); ++hops)
    {
        const auto* part = findPart (at);
        if (part == nullptr) return false;
        if (part->midiSourcePartId == partId) return true;
        at = part->midiSourcePartId;
        if (at.empty()) return false;
    }
    return true;
}

namespace
{
    template <typename List, typename Id>
    auto* findIn (List& list, const std::string& id, Id idOf)
    {
        for (auto& item : list)
            if (idOf (item) == id) return &item;
        return static_cast<decltype (&list.front())> (nullptr);
    }
}

MidiLfo* Performance::findMidiLfo (const std::string& id) { return findIn (midiLfos, id, [] (auto& x) -> auto& { return x.lfoId; }); }
const MidiLfo* Performance::findMidiLfo (const std::string& id) const { return findIn (midiLfos, id, [] (auto& x) -> auto& { return x.lfoId; }); }
EnvelopeGenerator* Performance::findEnvelope (const std::string& id) { return findIn (envelopes, id, [] (auto& x) -> auto& { return x.envelopeId; }); }
const EnvelopeGenerator* Performance::findEnvelope (const std::string& id) const { return findIn (envelopes, id, [] (auto& x) -> auto& { return x.envelopeId; }); }
MsegGenerator* Performance::findMseg (const std::string& id) { return findIn (msegs, id, [] (auto& x) -> auto& { return x.msegId; }); }
const MsegGenerator* Performance::findMseg (const std::string& id) const { return findIn (msegs, id, [] (auto& x) -> auto& { return x.msegId; }); }
RandomModulator* Performance::findRandomModulator (const std::string& id) { return findIn (randomModulators, id, [] (auto& x) -> auto& { return x.randomId; }); }
const RandomModulator* Performance::findRandomModulator (const std::string& id) const { return findIn (randomModulators, id, [] (auto& x) -> auto& { return x.randomId; }); }
perf::Pattern* Performance::findPattern (const std::string& id) { return findIn (patterns, id, [] (auto& x) -> auto& { return x.patternId; }); }
const perf::Pattern* Performance::findPattern (const std::string& id) const { return findIn (patterns, id, [] (auto& x) -> auto& { return x.patternId; }); }
perf::Clip* Performance::findClip (const std::string& id) { return findIn (clips, id, [] (auto& x) -> auto& { return x.clipId; }); }
const perf::Clip* Performance::findClip (const std::string& id) const { return findIn (clips, id, [] (auto& x) -> auto& { return x.clipId; }); }
perf::Scene* Performance::findScene (const std::string& id) { return findIn (scenes, id, [] (auto& x) -> auto& { return x.sceneId; }); }
const perf::Scene* Performance::findScene (const std::string& id) const { return findIn (scenes, id, [] (auto& x) -> auto& { return x.sceneId; }); }

int Performance::indexOfClip (const std::string& clipId) const
{
    for (size_t i = 0; i < clips.size(); ++i)
        if (clips[i].clipId == clipId) return (int) i;
    return -1;
}

EffectSlot* Performance::findEffect (const std::string& effectId, std::string* chainIdOut)
{
    const auto search = [&] (std::vector<EffectSlot>& chain, const std::string& owner) -> EffectSlot*
    {
        for (auto& slot : chain)
            if (slot.effectId == effectId)
            {
                if (chainIdOut != nullptr) *chainIdOut = owner;
                return &slot;
            }
        return nullptr;
    };
    for (auto& part : parts)
        if (auto* found = search (part.effects, part.partId)) return found;
    if (auto* found = search (masterEffects, "master")) return found;
    for (auto& chain : returns)
        if (auto* found = search (chain.effects, chain.returnId)) return found;
    for (auto& bus : buses)
        if (auto* found = search (bus.effects, bus.busId)) return found;
    return nullptr;
}

const EffectSlot* Performance::findEffect (const std::string& effectId, std::string* chainIdOut) const
{
    return const_cast<Performance*> (this)->findEffect (effectId, chainIdOut);
}

// -- writing ---------------------------------------------------------------------------------------

namespace
{
    cv::Value effectsToVar (const std::vector<EffectSlot>& effects)
    {
        cv::Array out;
        for (const auto& slot : effects)
            out.emplace_back (cv::Object {
                { "effectId", slot.effectId },
                { "pluginCeId", slot.pluginCeId },
                { "pluginModulePath", slot.pluginModulePath },
                { "pluginName", slot.pluginName },
                { "pluginVendor", slot.pluginVendor },
                { "stateBlob", slot.stateBlobBase64 },
                { "stateBlobHash", stateHash (slot.stateBlobBase64) },
                { "failSilent", slot.failSilent },
                { "laneB", slot.laneB },
                { "mix", (double) slot.mix },
                { "bypassed", slot.bypassed },
            });
        return out;
    }

    cv::Value partToVar (const RackPart& part)
    {
        cv::Object p;
        p.set ("partId", part.partId);
        p.set ("pluginCeId", part.pluginCeId);
        p.set ("pluginModulePath", part.pluginModulePath);
        p.set ("pluginName", part.pluginName);
        p.set ("pluginVendor", part.pluginVendor);
        p.set ("stateBlob", part.stateBlobBase64);
        p.set ("stateBlobHash", stateHash (part.stateBlobBase64));
        if (! part.pluginMidiOutputId.empty() || ! part.pluginMidiOutputName.empty())
        {
            p.set ("pluginMidiOutputId", part.pluginMidiOutputId);
            p.set ("pluginMidiOutputName", part.pluginMidiOutputName);
        }
        p.set ("channel", part.midi.channel);
        p.set ("keyLow", part.midi.keyLow);
        p.set ("keyHigh", part.midi.keyHigh);
        p.set ("velocityLow", part.midi.velocityLow);
        p.set ("velocityHigh", part.midi.velocityHigh);
        p.set ("transpose", part.midi.transpose);
        p.set ("enabled", part.enabled);
        p.set ("mute", part.mute);
        p.set ("volume", (double) part.volume);
        if (! part.duckSourcePartId.empty()) p.set ("duckSourcePartId", part.duckSourcePartId);
        p.set ("duckDepthDb", (double) part.duckDepthDb);
        p.set ("insertBlend", (double) part.insertBlend);
        p.set ("pan", (double) part.pan);
        p.set ("editorOpen", part.editorOpen);
        p.set ("destinationBusId", part.destinationBusId);
        p.set ("midiSourcePartId", part.midiSourcePartId);
        p.set ("lastPresetRecordId", part.lastPresetRecordId);
        p.set ("lastPresetName", part.lastPresetName);
        if (part.hasMorph())
        {
            p.set ("morphRecordIdA", part.morphRecordIdA);
            p.set ("morphNameA", part.morphNameA);
            p.set ("morphRecordIdB", part.morphRecordIdB);
            p.set ("morphNameB", part.morphNameB);
            p.set ("morphAmount", (double) part.morphAmount);
        }
        p.set ("microtuningEnabled", part.microtuningEnabled);
        p.set ("keyRoot", part.keyRoot);
        p.set ("keyScale", part.keyScale);
        p.set ("outputPair", part.outputPair);
        p.set ("effects", effectsToVar (part.effects));
        // The legacy blocks are mirrors, not the source of truth: they carry the first slot of
        // each family so a build older than the chain still opens the file.
        {
            auto legacyFx = part.midiFx;
            auto legacyArp = part.arp;
            for (const auto& slot : part.midiChain)
            {
                if (slot.usesArpEngine()) legacyArp = slot.arp;
                else                      legacyFx = slot.fx;
            }
            p.set ("midiFx", perf::midiFxToVar (legacyFx));
            p.set ("arp", perf::arpToVar (legacyArp));
        }
        {
            cv::Array chain;
            for (const auto& slot : part.midiChain) chain.push_back (perf::midiSlotToVar (slot));
            p.set ("midiChain", std::move (chain));
        }

        if (! part.sends.empty())
        {
            cv::Array sends;
            for (const auto& send : part.sends)
                sends.emplace_back (cv::Object { { "preFader", send.preFader }, { "pan", (double) send.pan },
                                                 { "returnId", send.returnId }, { "level", (double) send.level } });
            p.set ("sends", std::move (sends));
        }

        if (! part.extraOuts.empty())
        {
            cv::Array outs;
            for (const auto& extra : part.extraOuts)
                outs.emplace_back (cv::Object {
                    { "destinationBusId", extra.destinationBusId }, { "pairIndex", extra.pairIndex },
                    { "gain", (double) extra.gain }, { "pan", (double) extra.pan },
                    { "sendLevel", (double) extra.sendLevel }, { "sendReturn", extra.sendReturn },
                    { "label", extra.label } });
            p.set ("extraOuts", std::move (outs));
        }

        if (part.liveInput)
        {
            p.set ("kind", "input");
            if (! part.inputConnection.empty()) p.set ("inputConnection", part.inputConnection);
            else p.set ("audioReturnChannel", part.audioReturnChannel);
            p.set ("audioReturnStereo", part.audioReturnStereo);
            p.set ("inputTrimDb", (double) part.inputTrimDb);
            p.set ("channelStrip", part.channelStrip.toVar());
        }
        else if (part.hardware)
        {
            p.set ("hardware", true);
            if (! part.midiConnection.empty()) p.set ("midiConnection", part.midiConnection);
            else
            {
                p.set ("midiOutputId", part.midiOutputId);
                p.set ("midiOutputName", part.midiOutputName);
            }
            p.set ("midiOutChannel", part.midiOutChannel);
            if (! part.inputConnection.empty()) p.set ("inputConnection", part.inputConnection);
            else p.set ("audioReturnChannel", part.audioReturnChannel);
            p.set ("audioReturnStereo", part.audioReturnStereo);
            p.set ("programBank", part.programBank);
            p.set ("programNumber", part.programNumber);
            if (! part.panelDocument.empty())
            {
                p.set ("panelName", part.panelName);
                p.set ("panelDocument", part.panelDocument);
            }
            if (part.profileControlValues.isObject()) p.set ("profileControlValues", part.profileControlValues);
            if (! part.panelProfileDocument.empty())
            {
                p.set ("panelProfileName", part.panelProfileName);
                p.set ("panelProfileDocument", part.panelProfileDocument);
            }
            p.set ("deviceProfileId", part.deviceProfileId);
            p.set ("hardwarePatch", part.hardwarePatchBase64);
            p.set ("hardwarePatchName", part.hardwarePatchName);
            p.set ("hardwareRestore", part.hardwareRestore);
            if (! part.hardwareHandshake.isAuto()) p.set ("hardwareHandshake", part.hardwareHandshake.toVar());
        }
        return p;
    }

    cv::Value pageToVar (const ControlPage& page)
    {
        cv::Array slots;
        for (const auto& slot : page.slots)
        {
            cv::Object s;
            s.set ("slotId", slot.slotId);
            s.set ("partId", slot.binding.partId);
            s.set ("pluginCeId", slot.binding.pluginCeId);
            s.set ("parameterId", slot.binding.parameterId);
            s.set ("label", slot.binding.label);
            s.set ("rangeMin", (double) slot.binding.rangeMin);
            s.set ("rangeMax", (double) slot.binding.rangeMax);
            s.set ("inverted", slot.binding.inverted);
            s.set ("bipolar", slot.binding.bipolar);
            s.set ("toggle", slot.binding.toggle);
            if (slot.binding.steps >= 2) s.set ("steps", slot.binding.steps);
            if (slot.commandSteps.isArray()) s.set ("commandSteps", slot.commandSteps);
            s.set ("kind", slot.kind);
            s.set ("index", slot.index);
            s.set ("midiCc", slot.midiCc);
            s.set ("midiChannel", slot.midiChannel);
            s.set ("midiNote", slot.midiNote);
            s.set ("midiPickup", slot.midiPickup);
            s.set ("midiRelative", slot.midiRelative);
            if (slot.midiRelativeFormat != 0) s.set ("midiRelativeFormat", slot.midiRelativeFormat);
            s.set ("latched", slot.latched);
            if (slot.layer != 0) s.set ("layer", slot.layer);
            if (slot.colour >= 0) s.set ("colour", slot.colour);
            slots.emplace_back (std::move (s));
        }

        cv::Array padLayers;
        for (const auto& [padIndex, layers] : page.padLayers)
            padLayers.emplace_back (cv::Object { { "index", padIndex }, { "count", layers.count }, { "active", layers.active } });

        cv::Object pg;
        pg.set ("pageId", page.pageId);
        pg.set ("name", page.name);
        pg.set ("surfaceNameVersion", 1);
        pg.set ("generated", page.generated);
        pg.set ("fromTouches", page.fromTouches);
        pg.set ("generatedForPartId", page.generatedForPartId);
        if (page.panelLayout.isObject())
        {
            pg.set ("panelLayout", page.panelLayout);
            pg.set ("panelBindings", page.panelBindings);
        }
        if (page.envelopeLayout) pg.set ("envelopeLayout", true);
        if (page.screenLayout.isObject()) pg.set ("screenLayout", page.screenLayout);
        if (! page.presetRecordId.empty())
        {
            pg.set ("presetRecordId", page.presetRecordId);
            pg.set ("presetName", page.presetName);
        }
        pg.set ("slots", std::move (slots));
        if (! padLayers.empty()) pg.set ("padLayers", std::move (padLayers));
        if (page.faderLayers.count > 1)
            pg.set ("faderLayers", cv::Object { { "count", page.faderLayers.count }, { "active", page.faderLayers.active } });
        return pg;
    }
}

// -- the typed document: modulation, the performance system, the settings ---------------------------

namespace doc
{
using namespace conspire::compat;

int intOf (const cv::Value& parent, const char* key, int def, int lo, int hi)
{
    return std::clamp ((int) getProp (parent, key, def), lo, hi);
}

float floatOf (const cv::Value& parent, const char* key, float def, float lo, float hi)
{
    return std::clamp ((float) (double) getProp (parent, key, def), lo, hi);
}

bool approximatelyEqual (double a, double b) { return std::abs (a - b) <= 1.0e-9 * std::max (1.0, std::max (std::abs (a), std::abs (b))); }

cv::Value routesToVar (const std::vector<ModulationRoute>& modulationRoutes)
{
    std::vector<cv::Value> modulationVars;
    for (const auto& route : modulationRoutes)
    {
        auto* r = new Obj();
        r->setProperty ("routeId",       route.routeId);
        r->setProperty ("sourceType",    route.sourceType);
        r->setProperty ("sourceId",      route.sourceId);
        r->setProperty ("sourceChannel", route.sourceChannel);
        r->setProperty ("sourceNumber",  route.sourceNumber);
        r->setProperty ("targetId",      route.targetId);
        r->setProperty ("targetCeId",    route.targetCeId);
        r->setProperty ("parameterId",   route.parameterId);
        r->setProperty ("amount",        route.amount);
        r->setProperty ("baseValue",     route.baseValue);
        r->setProperty ("enabled",       route.enabled);
        modulationVars.push_back (toValue (r));
    }
    return modulationVars;
}

void writeModulators (const Performance& performance, cv::Object& root)
{
    const auto& midiLfos = performance.midiLfos;
    const auto& envelopes = performance.envelopes;
    const auto& msegs = performance.msegs;
    const auto& randomModulators = performance.randomModulators;
    std::vector<cv::Value> lfoVars;
    for (const auto& lfo : midiLfos)
    {
        std::vector<cv::Value> outputVars;
        for (const auto& output : lfo.outputs)
        {
            auto* o = new Obj();
            o->setProperty ("outputId",      output.outputId);
            o->setProperty ("type",          output.type);
            o->setProperty ("targetPartId",  output.targetPartId);
            o->setProperty ("channel",       output.channel);
            o->setProperty ("number",        output.number);
            o->setProperty ("sysexTemplate", output.sysexTemplate);
            o->setProperty ("enabled",       output.enabled);
            outputVars.push_back (toValue (o));
        }

        auto* l = new Obj();
        l->setProperty ("lfoId",       lfo.lfoId);
        l->setProperty ("name",        lfo.name);
        l->setProperty ("shape",       lfo.shape);
        l->setProperty ("enabled",     lfo.enabled);
        l->setProperty ("sync",        lfo.sync);
        l->setProperty ("rateHz",      lfo.rateHz);
        l->setProperty ("syncBeats",   lfo.syncBeats);
        l->setProperty ("phaseOffset", lfo.phaseOffset);
        l->setProperty ("minimum",     lfo.minimum);
        l->setProperty ("maximum",     lfo.maximum);
        l->setProperty ("outputs",     outputVars);
        lfoVars.push_back (toValue (l));
    }

    std::vector<cv::Value> envelopeVars;
    for (const auto& envelope : envelopes)
    {
        auto* e = new Obj();
        e->setProperty ("envelopeId",    envelope.envelopeId);
        e->setProperty ("name",          envelope.name);
        e->setProperty ("enabled",       envelope.enabled);
        e->setProperty ("channel",       envelope.channel);
        e->setProperty ("noteLow",       envelope.noteLow);
        e->setProperty ("noteHigh",      envelope.noteHigh);
        e->setProperty ("retrigger",     envelope.retrigger);
        e->setProperty ("attackMs",      envelope.attackMs);
        e->setProperty ("decayMs",       envelope.decayMs);
        e->setProperty ("sustain",       envelope.sustain);
        e->setProperty ("releaseMs",     envelope.releaseMs);
        e->setProperty ("curve",         envelope.curve);
        e->setProperty ("velocityAmount", envelope.velocityAmount);
        envelopeVars.push_back (toValue (e));
    }

    std::vector<cv::Value> msegVars;
    for (const auto& mseg : msegs)
    {
        std::vector<cv::Value> pointVars;
        for (const auto& point : mseg.points)
        {
            auto* p = new Obj();
            p->setProperty ("pointId",  point.pointId);
            p->setProperty ("position", point.position);
            p->setProperty ("value",    point.value);
            p->setProperty ("curve",    point.curve);
            pointVars.push_back (toValue (p));
        }
        auto* m = new Obj();
        m->setProperty ("msegId",      mseg.msegId);
        m->setProperty ("name",        mseg.name);
        m->setProperty ("enabled",     mseg.enabled);
        m->setProperty ("sync",        mseg.sync);
        m->setProperty ("rateHz",      mseg.rateHz);
        m->setProperty ("syncBeats",   mseg.syncBeats);
        m->setProperty ("phaseOffset", mseg.phaseOffset);
        m->setProperty ("points",      pointVars);
        msegVars.push_back (toValue (m));
    }

    std::vector<cv::Value> randomVars;
    for (const auto& random : randomModulators)
    {
        auto* r = new Obj();
        r->setProperty ("randomId",    random.randomId);
        r->setProperty ("name",        random.name);
        r->setProperty ("mode",        random.mode);
        r->setProperty ("enabled",     random.enabled);
        r->setProperty ("sync",        random.sync);
        r->setProperty ("rateHz",      random.rateHz);
        r->setProperty ("syncBeats",   random.syncBeats);
        r->setProperty ("seed",        random.seed);
        r->setProperty ("probability", random.probability);
        r->setProperty ("smoothing",   random.smoothing);
        r->setProperty ("stepSize",    random.stepSize);
        r->setProperty ("chaos",       random.chaos);
        r->setProperty ("minimum",     random.minimum);
        r->setProperty ("maximum",     random.maximum);
        randomVars.push_back (toValue (r));
    }

    root.set ("midiLfos", lfoVars);
    root.set ("envelopes", envelopeVars);
    root.set ("msegs", msegVars);
    root.set ("randomModulators", randomVars);
}

void writePerformanceSystem (const Performance& performance, cv::Object& rootObject)
{
    const auto& patterns = performance.patterns;
    const auto& grooves = performance.grooves;
    const auto& gestureShapes = performance.gestureShapes;
    const auto& clips = performance.clips;
    const auto& scenes = performance.scenes;
    const auto& performanceTakes = performance.performanceTakes;
    const auto& microtuning = performance.microtuning;
    const auto& presetAudition = performance.presetAudition;
    const auto& automaticFailover = performance.automaticFailover;
    std::vector<cv::Value> patternVars;
    for (const auto& pattern : patterns)
        patternVars.push_back (perf::patternToVar (pattern));

    std::vector<cv::Value> grooveVars;
    for (const auto& groove : grooves)
        grooveVars.push_back (perf::grooveTemplateToVar (groove));

    std::vector<cv::Value> gestureVars;
    for (const auto& gesture : gestureShapes)
        gestureVars.push_back (perf::gestureShapeToVar (gesture));

    std::vector<cv::Value> clipVars;
    for (const auto& clip : clips)
        clipVars.push_back (perf::clipToVar (clip));

    std::vector<cv::Value> sceneVars;
    for (const auto& scene : scenes)
        sceneVars.push_back (perf::sceneToVar (scene));

    std::vector<cv::Value> performanceTakeVars;
    for (const auto& take : performanceTakes)
    {
        std::vector<cv::Value> actionVars;
        for (const auto& action : take.actions)
        {
            auto* a = new Obj();
            a->setProperty ("sampleOffset", action.sampleOffset);
            a->setProperty ("commandJson", action.commandJson);
            actionVars.push_back (toValue (a));
        }

        auto* t = new Obj();
        t->setProperty ("takeId", take.takeId);
        t->setProperty ("name", take.name);
        t->setProperty("rehearsal",take.rehearsal);
        t->setProperty ("createdAt", take.createdAt);
        t->setProperty ("sampleRate", take.sampleRate);
        t->setProperty ("durationSamples", take.durationSamples);
        t->setProperty ("startPositionPpq", take.startPositionPpq);
        t->setProperty ("transportWasPlaying", take.transportWasPlaying);
        t->setProperty ("initialStateJson", take.initialStateJson);
        t->setProperty ("midiData", take.midiDataBase64);
        t->setProperty ("midiEventCount", take.midiEventCount);
        t->setProperty ("actions", actionVars);
        t->setProperty ("truncated", take.truncated);
        performanceTakeVars.push_back (toValue (t));
    }

    // Written last of the lists so the prune below can see every live id. A position whose
    // node has gone is dropped rather than kept: a stale entry is invisible until the id is

    std::vector<cv::Value> tuningDegrees;
    for (const auto cents : microtuning.degreesCents)
        tuningDegrees.push_back (cents);
    auto* tuning = new Obj();
    tuning->setProperty ("enabled",            microtuning.enabled);
    tuning->setProperty ("name",               microtuning.name);
    tuning->setProperty ("sourceName",         microtuning.sourceName);
    tuning->setProperty ("rootMidiNote",       microtuning.rootMidiNote);
    tuning->setProperty ("referenceMidiNote",  microtuning.referenceMidiNote);
    tuning->setProperty ("referenceFrequency", microtuning.referenceFrequency);
    tuning->setProperty ("mtsDeviceId",        microtuning.mtsDeviceId);
    tuning->setProperty ("mtsProgram",         microtuning.mtsProgram);
    tuning->setProperty ("degreesCents",       tuningDegrees);

    auto* root = new Obj();
    root->setProperty ("transport",     perf::transportSettingsToVar (performance.transport));
    root->setProperty ("grooves",       grooveVars);
    root->setProperty ("gestureShapes", gestureVars);
    root->setProperty ("patterns",      patternVars);
    root->setProperty ("clips",         clipVars);
    root->setProperty ("scenes",        sceneVars);
    root->setProperty ("setlist",       perf::setlistToVar (performance.setlist));
    root->setProperty ("arrangement",   perf::arrangementToVar (performance.arrangement));
    root->setProperty ("performanceTakes", performanceTakeVars);
    root->setProperty ("microtuning",   toValue (tuning));
    {
        auto* audition = new Obj();
        audition->setProperty ("enabled",      presetAudition.enabled);
        audition->setProperty ("phrase",       presetAudition.phrase);
        audition->setProperty ("rootNote",     presetAudition.rootNote);
        audition->setProperty ("velocity",     presetAudition.velocity);
        audition->setProperty ("noteLengthMs", presetAudition.noteLengthMs);
        audition->setProperty ("gapMs",        presetAudition.gapMs);
        root->setProperty ("presetAudition", toValue (audition));
    }
    {
        auto* failover = new Obj();
        failover->setProperty ("enabled", automaticFailover.enabled);
        failover->setProperty ("maxAttempts", automaticFailover.maxAttempts);
        failover->setProperty ("retryDelayMs", automaticFailover.retryDelayMs);
        root->setProperty ("automaticFailover", toValue (failover));
    }
    for (auto& [key, value] : root->members) rootObject.set (key, std::move (value));
    delete root;
}

/** The preset audition, the failover policy and the microtuning table. */
void readSettings (const cv::Value& stored, Performance& parsed)
{
    if (const auto audition = getProp (stored, "presetAudition", {}); audition.isObject())
    {
        static const std::vector<std::string> phrases { "single", "chord", "scale", "riff" };
        parsed.presetAudition.enabled = (bool) getProp (audition, "enabled", false);
        const auto phrase = getProp (audition, "phrase", "chord").toString();
        parsed.presetAudition.phrase = containsOf (phrases, phrase) ? std::string (phrase) : std::string ("chord");
        parsed.presetAudition.rootNote = intOf (audition, "rootNote", 60, 0, 127);
        parsed.presetAudition.velocity = intOf (audition, "velocity", 100, 1, 127);
        parsed.presetAudition.noteLengthMs = intOf (audition, "noteLengthMs", 360, 40, 4000);
        parsed.presetAudition.gapMs = intOf (audition, "gapMs", 90, 0, 2000);
    }

    if (const auto failover = getProp (stored, "automaticFailover", {}); failover.isObject())
    {
        parsed.automaticFailover.enabled = (bool) getProp (failover, "enabled", true);
        parsed.automaticFailover.maxAttempts = intOf (failover, "maxAttempts", 3, 1, 5);
        parsed.automaticFailover.retryDelayMs = intOf (failover, "retryDelayMs", 500, 100, 10000);
    }

    if (const auto tuning = getProp (stored, "microtuning", {}); tuning.isObject())
    {
        auto candidate = perf::Microtuning::equalTemperament();
        candidate.enabled = (bool) getProp (tuning, "enabled", false);
        candidate.name = getProp (tuning, "name", candidate.name).toString().substring (0, 80);
        candidate.sourceName = getProp (tuning, "sourceName", {}).toString().substring (0, 260);
        candidate.rootMidiNote = intOf (tuning, "rootMidiNote", 60, 0, 127);
        candidate.referenceMidiNote = intOf (tuning, "referenceMidiNote", 69, 0, 127);
        candidate.referenceFrequency = (double) floatOf (tuning, "referenceFrequency",
                                                          440.0f, 1.0f, 40000.0f);
        candidate.mtsDeviceId = intOf (tuning, "mtsDeviceId", 127, 0, 127);
        candidate.mtsProgram = intOf (tuning, "mtsProgram", 0, 0, 127);

        if (const auto* degrees = getProp (tuning, "degreesCents", {}).getArray())
        {
            std::vector<double> parsedDegrees;
            auto valid = degrees->size() >= 2 && degrees->size() <= 129;
            auto previous = -1.0;
            for (const auto& degree : *degrees)
            {
                const auto cents = doubleOf (degree);
                valid = valid && std::isfinite (cents) && cents >= 0.0
                     && cents > previous && cents <= 19200.0;
                if (parsedDegrees.empty())
                    valid = valid && approximatelyEqual (cents, 0.0);
                parsedDegrees.push_back (cents);
                previous = cents;
            }
            if (valid)
                candidate.degreesCents = std::move (parsedDegrees);
            else
                candidate.enabled = false;
        }
        parsed.microtuning = std::move (candidate);
    }
}

/** A part's MIDI event chain, migrated from the two legacy blocks when the session has none. */
void readEventChain (const cv::Value& p, RackPart& part)
{
        perf::midiFxFromVar (getProp (p, "midiFx", {}), part.midiFx);
        perf::arpFromVar    (getProp (p, "arp", {}), part.arp);

        if (const auto* chain = getProp (p, "midiChain", {}).getArray())
        {
            for (const auto& stored : *chain)
            {
                if (part.midiChain.size() >= 8)
                    break;
                perf::MidiSlot slot;
                perf::midiSlotFromVar (stored, slot);
                if (slot.slotId.empty())
                    slot.slotId = cb::uuid();
                part.midiChain.push_back (std::move (slot));
            }
        }
        else
        {
            // MIGRATION, and the rule is that it is inaudible: a pre-chain session becomes
            // the two slots its old settings describe, in the order the old code ran them —
            // the combined note-shaping block first, the arpeggiator after it.
            part.midiChain = perf::migrateLegacyEventChain (part.midiFx, part.arp);
        }
}

/** The modulation routes and sources. False on identity damage (an empty or repeated id). */
bool readModulation (const cv::Value& stored, Performance& parsed)
{
    if (const auto* routeArray = getProp (stored, "modulationRoutes", {}).getArray())
    {
        std::vector<std::string> seenRouteIds;
        for (const auto& r : *routeArray)
        {
            ModulationRoute route;
            route.routeId = getProp (r, "routeId", {}).toString();
            if (route.routeId.empty() || containsOf (seenRouteIds, route.routeId))
                return false;
            seenRouteIds.push_back (route.routeId);

            route.sourceType    = getProp (r, "sourceType", {}).toString();
            route.sourceId      = getProp (r, "sourceId", {}).toString();
            route.sourceChannel = intOf (r, "sourceChannel", 0, 0, 16);
            route.sourceNumber  = intOf (r, "sourceNumber", 0, 0, 127);
            route.targetId      = getProp (r, "targetId", {}).toString();
            route.targetCeId    = getProp (r, "targetCeId", {}).toString();
            route.parameterId   = getProp (r, "parameterId", {}).toString();
            route.amount        = floatOf (r, "amount", 0.25f, -1.0f, 1.0f);
            route.baseValue     = floatOf (r, "baseValue", 0.0f, 0.0f, 1.0f);
            route.enabled       = (bool) getProp (r, "enabled", true);
            if (route.sourceType == "macro" || route.sourceType == "lfo"
                || route.sourceType == "envelope" || route.sourceType == "mseg"
                || route.sourceType == "random")
            {
                route.sourceChannel = 0;
                route.sourceNumber = 0;
            }

            // Broken cables remain visible and repairable, just like stale control-page and
            // macro bindings. Only malformed source names are omitted: there is no useful
            // way to present or evaluate a cable whose source vocabulary is unknown.
            static const std::vector<std::string> sourceTypes {
                "velocity", "modWheel", "expression", "channelPressure",
                "polyAftertouch", "pitchBend", "midiCc", "macro", "lfo", "envelope", "mseg",
                "random"
            };
            if (containsOf (sourceTypes, route.sourceType)
                && ! route.targetId.empty() && ! route.parameterId.empty())
                parsed.modulationRoutes.push_back (std::move (route));
        }
    }

    if (const auto* lfoArray = getProp (stored, "midiLfos", {}).getArray())
    {
        std::vector<std::string> seenLfoIds;
        static const std::vector<std::string> shapes {
            "sine", "triangle", "sawUp", "sawDown", "square", "sampleHold"
        };
        static const std::vector<std::string> outputTypes { "cc", "nrpn", "sysex" };

        for (const auto& l : *lfoArray)
        {
            if (parsed.midiLfos.size() >= 32)
                break;

            MidiLfo lfo;
            lfo.lfoId = getProp (l, "lfoId", {}).toString();
            if (lfo.lfoId.empty() || containsOf (seenLfoIds, lfo.lfoId))
                return false;
            seenLfoIds.push_back (lfo.lfoId);

            lfo.name = getProp (l, "name", {}).toString().trim();
            lfo.shape = getProp (l, "shape", "sine").toString();
            if (! containsOf (shapes, lfo.shape))
                lfo.shape = "sine";
            lfo.enabled = (bool) getProp (l, "enabled", true);
            lfo.sync = (bool) getProp (l, "sync", true);
            lfo.rateHz = (double) floatOf (l, "rateHz", 1.0f, 0.01f, 40.0f);
            lfo.syncBeats = (double) floatOf (l, "syncBeats", 1.0f, 0.03125f, 64.0f);
            lfo.phaseOffset = floatOf (l, "phaseOffset", 0.0f, 0.0f, 1.0f);
            lfo.minimum = floatOf (l, "minimum", 0.0f, 0.0f, 1.0f);
            lfo.maximum = floatOf (l, "maximum", 1.0f, 0.0f, 1.0f);
            if (lfo.minimum > lfo.maximum)
                std::swap (lfo.minimum, lfo.maximum);

            if (const auto* outputs = getProp (l, "outputs", {}).getArray())
            {
                std::vector<std::string> seenOutputIds;
                for (const auto& o : *outputs)
                {
                    if (lfo.outputs.size() >= 32)
                        break;

                    MidiLfoOutput output;
                    output.outputId = getProp (o, "outputId", {}).toString();
                    if (output.outputId.empty() || containsOf (seenOutputIds, output.outputId))
                        return false;
                    seenOutputIds.push_back (output.outputId);

                    output.type = getProp (o, "type", "cc").toString();
                    if (! containsOf (outputTypes, output.type))
                        continue;
                    output.targetPartId = getProp (o, "targetPartId", {}).toString();
                    output.channel = intOf (o, "channel", 1, 1, 16);
                    output.number = intOf (o, "number", 1, 0,
                                           output.type == "nrpn" ? 16383 : 127);
                    output.sysexTemplate = getProp (o, "sysexTemplate",
                                                          "F0 7D {value7} F7").toString();
                    output.enabled = (bool) getProp (o, "enabled", false);
                    lfo.outputs.push_back (std::move (output));
                }
            }

            parsed.midiLfos.push_back (std::move (lfo));
        }
    }

    if (const auto* envelopeArray = getProp (stored, "envelopes", {}).getArray())
    {
        std::vector<std::string> seenEnvelopeIds;
        for (const auto& e : *envelopeArray)
        {
            if (parsed.envelopes.size() >= 32)
                break;

            EnvelopeGenerator envelope;
            envelope.envelopeId = getProp (e, "envelopeId", {}).toString();
            if (envelope.envelopeId.empty()
                || containsOf (seenEnvelopeIds, envelope.envelopeId))
                return false;
            seenEnvelopeIds.push_back (envelope.envelopeId);

            envelope.name = getProp (e, "name", {}).toString().trim();
            envelope.enabled = (bool) getProp (e, "enabled", true);
            envelope.channel = intOf (e, "channel", 0, 0, 16);
            envelope.noteLow = intOf (e, "noteLow", 0, 0, 127);
            envelope.noteHigh = intOf (e, "noteHigh", 127, 0, 127);
            if (envelope.noteLow > envelope.noteHigh)
                std::swap (envelope.noteLow, envelope.noteHigh);
            envelope.retrigger = (bool) getProp (e, "retrigger", true);
            envelope.attackMs = (double) floatOf (e, "attackMs", 20.0f, 0.0f, 60000.0f);
            envelope.decayMs = (double) floatOf (e, "decayMs", 180.0f, 0.0f, 60000.0f);
            envelope.sustain = floatOf (e, "sustain", 0.65f, 0.0f, 1.0f);
            envelope.releaseMs = (double) floatOf (e, "releaseMs", 350.0f, 0.0f, 60000.0f);
            envelope.curve = floatOf (e, "curve", 0.0f, -1.0f, 1.0f);
            envelope.velocityAmount = floatOf (e, "velocityAmount", 0.0f, 0.0f, 1.0f);
            parsed.envelopes.push_back (std::move (envelope));
        }
    }

    if (const auto* msegArray = getProp (stored, "msegs", {}).getArray())
    {
        std::vector<std::string> seenMsegIds;
        for (const auto& m : *msegArray)
        {
            if (parsed.msegs.size() >= 32)
                break;

            MsegGenerator mseg;
            mseg.msegId = getProp (m, "msegId", {}).toString();
            if (mseg.msegId.empty() || containsOf (seenMsegIds, mseg.msegId))
                return false;
            seenMsegIds.push_back (mseg.msegId);
            mseg.name = getProp (m, "name", {}).toString().trim();
            mseg.enabled = (bool) getProp (m, "enabled", true);
            mseg.sync = (bool) getProp (m, "sync", true);
            mseg.rateHz = (double) floatOf (m, "rateHz", 0.5f, 0.01f, 40.0f);
            mseg.syncBeats = (double) floatOf (m, "syncBeats", 4.0f, 0.03125f, 64.0f);
            mseg.phaseOffset = floatOf (m, "phaseOffset", 0.0f, 0.0f, 1.0f);

            const auto* points = getProp (m, "points", {}).getArray();
            if (points == nullptr || points->size() < 2)
                return false;
            std::vector<std::string> seenPointIds;
            for (const auto& p : *points)
            {
                if (mseg.points.size() >= 64)
                    break;
                MsegPoint point;
                point.pointId = getProp (p, "pointId", {}).toString();
                if (point.pointId.empty() || containsOf (seenPointIds, point.pointId))
                    return false;
                seenPointIds.push_back (point.pointId);
                point.position = floatOf (p, "position", 0.0f, 0.0f, 1.0f);
                point.value = floatOf (p, "value", 0.0f, 0.0f, 1.0f);
                point.curve = floatOf (p, "curve", 0.0f, -1.0f, 1.0f);
                mseg.points.push_back (std::move (point));
            }
            std::sort (mseg.points.begin(), mseg.points.end(),
                       [] (const MsegPoint& a, const MsegPoint& b)
                       { return a.position < b.position; });
            mseg.points[0].position = 0.0f;
            mseg.points.back().position = 1.0f;
            parsed.msegs.push_back (std::move (mseg));
        }
    }

    if (const auto* randomArray = getProp (stored, "randomModulators", {}).getArray())
    {
        std::vector<std::string> seenRandomIds;
        static const std::vector<std::string> modes {
            "sampleHold", "smoothRandom", "chaos", "randomWalk"
        };
        for (const auto& r : *randomArray)
        {
            if (parsed.randomModulators.size() >= 32)
                break;

            RandomModulator random;
            random.randomId = getProp (r, "randomId", {}).toString();
            if (random.randomId.empty() || containsOf (seenRandomIds, random.randomId))
                return false;
            seenRandomIds.push_back (random.randomId);
            random.name = getProp (r, "name", {}).toString().trim();
            random.mode = getProp (r, "mode", "sampleHold").toString();
            if (! containsOf (modes, random.mode))
                random.mode = "sampleHold";
            random.enabled = (bool) getProp (r, "enabled", true);
            random.sync = (bool) getProp (r, "sync", true);
            random.rateHz = (double) floatOf (r, "rateHz", 2.0f, 0.01f, 40.0f);
            random.syncBeats = (double) floatOf (r, "syncBeats", 0.5f, 0.03125f, 64.0f);
            random.seed = intOf (r, "seed", 1, 1, 0x7fffffff);
            random.probability = floatOf (r, "probability", 1.0f, 0.0f, 1.0f);
            random.smoothing = floatOf (r, "smoothing", 1.0f, 0.0f, 1.0f);
            random.stepSize = floatOf (r, "stepSize", 0.2f, 0.0f, 1.0f);
            random.chaos = floatOf (r, "chaos", 0.85f, 0.0f, 1.0f);
            random.minimum = floatOf (r, "minimum", 0.0f, 0.0f, 1.0f);
            random.maximum = floatOf (r, "maximum", 1.0f, 0.0f, 1.0f);
            if (random.minimum > random.maximum)
                std::swap (random.minimum, random.maximum);
            parsed.randomModulators.push_back (std::move (random));
        }
    }

    return true;
}

/** The performance system and the takes. False on identity damage. */
bool readPerformanceSystem (const cv::Value& stored, Performance& parsed)
{

    // The Stage 6 performance system. Identity damage fails the load the way it does for
    // parts and pages; an absent array is a pre-Stage-6 document and loads clean.
    perf::transportSettingsFromVar (getProp (stored, "transport", {}), parsed.transport);

    if (const auto* grooveArray = getProp (stored, "grooves", {}).getArray())
    {
        parsed.grooves.clear();
        std::vector<std::string> seenGrooveIds;
        for (const auto& g : *grooveArray)
        {
            perf::GrooveTemplate groove;
            if (! perf::grooveTemplateFromVar (g, groove)
                || containsOf (seenGrooveIds, groove.grooveId))
                return false;
            seenGrooveIds.push_back (groove.grooveId);
            parsed.grooves.push_back (std::move (groove));
        }
    }

    // Absent on every document written before the gesture library existed, and those keep the
    // factory shapes `create()` seeded rather than opening with an empty drawer.
    if (const auto* gestureArray = getProp (stored, "gestureShapes", {}).getArray())
    {
        parsed.gestureShapes.clear();
        std::vector<std::string> seenGestureIds;
        for (const auto& g : *gestureArray)
        {
            perf::GestureShape gesture;
            if (! perf::gestureShapeFromVar (g, gesture)
                || containsOf (seenGestureIds, gesture.gestureId))
                return false;
            seenGestureIds.push_back (gesture.gestureId);
            parsed.gestureShapes.push_back (std::move (gesture));
        }
    }

    if (const auto* patternArray = getProp (stored, "patterns", {}).getArray())
    {
        std::vector<std::string> seenPatternIds;
        for (const auto& p : *patternArray)
        {
            perf::Pattern pattern;
            if (! perf::patternFromVar (p, pattern) || containsOf (seenPatternIds, pattern.patternId))
                return false;
            seenPatternIds.push_back (pattern.patternId);
            parsed.patterns.push_back (std::move (pattern));
        }
    }

    if (const auto* clipArray = getProp (stored, "clips", {}).getArray())
    {
        std::vector<std::string> seenClipIds;
        for (const auto& c : *clipArray)
        {
            perf::Clip clip;
            if (! perf::clipFromVar (c, clip) || containsOf (seenClipIds, clip.clipId))
                return false;
            seenClipIds.push_back (clip.clipId);
            parsed.clips.push_back (std::move (clip));
        }
    }

    if (const auto* sceneArray = getProp (stored, "scenes", {}).getArray())
    {
        std::vector<std::string> seenSceneIds;
        for (const auto& s : *sceneArray)
        {
            perf::Scene scene;
            if (! perf::sceneFromVar (s, scene) || containsOf (seenSceneIds, scene.sceneId))
                return false;
            seenSceneIds.push_back (scene.sceneId);
            parsed.scenes.push_back (std::move (scene));
        }
    }

    if (! perf::setlistFromVar (getProp (stored, "setlist", {}), parsed.setlist))
        return false;
    if (! perf::arrangementFromVar (getProp (stored, "arrangement", {}), parsed.arrangement))
        return false;

    // Songs own their sections now. A show-wide arrangement from before that belongs to the
    // first song, if no song has sections of its own yet; with no songs it stays show-wide.
    if (! parsed.arrangement.items.empty() && ! parsed.setlist.items.empty())
    {
        bool anySections = false;
        for (const auto& song : parsed.setlist.items)
            anySections = anySections || ! song.sections.items.empty();
        if (! anySections)
        {
            parsed.setlist.items[0].sections = parsed.arrangement;
            parsed.arrangement = {};
        }
    }

    if (const auto* takeArray = getProp (stored, "performanceTakes", {}).getArray())
    {
        std::vector<std::string> seenTakeIds;
        for (const auto& t : *takeArray)
        {
            if (parsed.performanceTakes.size() >= 32 || ! t.isObject())
                break;

            PerformanceTake take;
            take.takeId = getProp (t, "takeId", {}).toString();
            if (take.takeId.empty() || containsOf (seenTakeIds, take.takeId))
                return false;
            seenTakeIds.push_back (take.takeId);
            take.rehearsal=(bool)getProp (t, "rehearsal",false);
            take.name = getProp (t, "name", "Performance take").toString().trim().substring (0, 80);
            take.createdAt = getProp (t, "createdAt", {}).toString().substring (0, 80);
            take.sampleRate = clampTo (8000.0, 768000.0,
                                            (double) getProp (t, "sampleRate", 44100.0));
            take.durationSamples = std::max ((std::int64_t) 0,
                (std::int64_t) getProp (t, "durationSamples", (std::int64_t) 0));
            take.startPositionPpq = std::max (0.0,
                (double) getProp (t, "startPositionPpq", 0.0));
            take.transportWasPlaying = (bool) getProp (t, "transportWasPlaying", false);
            take.initialStateJson = getProp (t, "initialStateJson", {}).toString();
            take.midiDataBase64 = getProp (t, "midiData", {}).toString();
            take.midiEventCount = clampTo (0, 500000,
                (int) getProp (t, "midiEventCount", 0));
            take.truncated = (bool) getProp (t, "truncated", false);

            if (const auto* actions = getProp (t, "actions", {}).getArray())
                for (const auto& a : *actions)
                {
                    if (take.actions.size() >= 100000 || ! a.isObject())
                    {
                        take.truncated = true;
                        break;
                    }
                    PerformanceTakeAction action;
                    action.sampleOffset = clampTo ((std::int64_t) 0, take.durationSamples,
                        (std::int64_t) getProp (a, "sampleOffset", (std::int64_t) 0));
                    action.commandJson = getProp (a, "commandJson", {}).toString();
                    if (! action.commandJson.empty())
                        take.actions.push_back (std::move (action));
                }

            parsed.performanceTakes.push_back (std::move (take));
        }
    }
    return true;
}
} // namespace doc

cv::Value Performance::toVar() const
{
    cv::Object root;
    root.set ("performanceId", performanceId);
    root.set ("name", name);
    root.set ("rackRecordId", rackRecordId);
    root.set ("rackBaseline", rackBaseline);
    root.set ("rackTouched", rackTouched);
    {
        cv::Object saved;
        for (const auto& [id, as] : savedAs) saved.set (id, cv::Object { { "kind", as.kind }, { "name", as.name }, { "digest", as.digest } });
        root.set ("savedAs", std::move (saved));
    }
    root.set ("focusedPartId", focusedPartId);

    // A position whose node has gone is dropped: kept, it would land on whatever reuses the id.
    {
        std::set<std::string> live { "@master" };
        for (const auto& part : parts) live.insert (part.partId);
        for (const auto& bus : buses) live.insert (bus.busId);
        for (const auto& chain : returns) live.insert (chain.returnId);
        cv::Array positions;
        for (const auto& position : canvasPositions)
            if (live.count (position.nodeId) != 0)
                positions.emplace_back (cv::Object { { "nodeId", position.nodeId }, { "x", position.x }, { "y", position.y } });
        root.set ("canvasPositions", std::move (positions));
    }
    root.set ("schemaVersion", currentSchemaVersion);
    {
        cv::Array levels;
        for (auto level : outputLevels) levels.emplace_back ((double) level);
        root.set ("outputLevels", std::move (levels));
    }
    root.set ("masterLevel", (double) masterLevel);
    root.set ("shortcutBanks", bankState());
    root.set ("controllerNavigation", controllerNavigation);
    root.set ("masterEq", masterEq.toVar());
    root.set ("masterNotchHz", masterNotchHz);
    {
        cv::Array names;
        for (const auto& n : outputNames) names.emplace_back (n);
        root.set ("outputNames", std::move (names));
    }
    root.set ("outputPairs", outputPairs);

    {
        cv::Array partVars;
        for (const auto& part : parts) partVars.push_back (partToVar (part));
        root.set ("parts", std::move (partVars));
    }
    root.set ("masterEffects", effectsToVar (masterEffects));
    {
        cv::Array returnVars;
        for (const auto& chain : returns)
            returnVars.emplace_back (cv::Object {
                { "returnId", chain.returnId }, { "name", chain.name }, { "mute", chain.mute },
                { "level", (double) chain.level }, { "outputPair", chain.outputPair },
                { "feedbackNotchHz", chain.feedbackNotchHz }, { "effects", effectsToVar (chain.effects) } });
        root.set ("returns", std::move (returnVars));
    }
    {
        cv::Array busVars;
        for (const auto& bus : buses)
            busVars.emplace_back (cv::Object {
                { "busId", bus.busId }, { "name", bus.name }, { "mute", bus.mute },
                { "level", (double) bus.level }, { "destinationBusId", bus.destinationBusId },
                { "effects", effectsToVar (bus.effects) } });
        root.set ("buses", std::move (busVars));
    }
    {
        // A macro modulated by a route stores the value the player set, which the route keeps.
        cv::Array macroVars;
        for (const auto& macro : macros)
        {
            cv::Array targets;
            for (const auto& t : macro.targets)
                targets.emplace_back (cv::Object {
                    { "targetId", t.partId }, { "pluginCeId", t.pluginCeId }, { "parameterId", t.parameterId },
                    { "rangeMin", (double) t.rangeMin }, { "rangeMax", (double) t.rangeMax }, { "inverted", t.inverted } });
            double stored = macro.value;
            for (const auto& route : modulationRoutes)
                if (route.targetId == macro.macroId && route.parameterId == "@macro")
                {
                    stored = route.baseValue;
                    break;
                }
            macroVars.emplace_back (cv::Object { { "macroId", macro.macroId }, { "name", macro.name },
                                                 { "value", stored }, { "targets", std::move (targets) } });
        }
        root.set ("macros", std::move (macroVars));
    }
    doc::writeModulators (*this, root);
    {
        cv::Array groups;
        for (const auto& group : layerGroups)
        {
            cv::Array members;
            for (const auto& m : group.members)
                members.emplace_back (cv::Object { { "partId", m.partId }, { "minimum", (double) m.minimum },
                                                   { "maximum", (double) m.maximum }, { "crossfade", (double) m.crossfade } });
            groups.emplace_back (cv::Object {
                { "layerGroupId", group.layerGroupId }, { "name", group.name }, { "enabled", group.enabled },
                { "allocation", group.allocation }, { "source", group.source }, { "controller", group.controller },
                { "macroId", group.macroId }, { "members", std::move (members) } });
        }
        root.set ("layerGroups", std::move (groups));
    }
    root.set ("modulationRoutes", doc::routesToVar (modulationRoutes));
    {
        cv::Array pageVars;
        for (const auto& page : pages) pageVars.push_back (pageToVar (page));
        root.set ("pages", std::move (pageVars));
    }
    doc::writePerformanceSystem (*this, root);
    return root;
}

// -- reading ---------------------------------------------------------------------------------------

namespace
{
    using read::boolean;
    using read::integer;
    using read::real;
    using read::text;

    bool effectsFromVar (const cv::Value* stored, std::vector<EffectSlot>& out, std::set<std::string>& seen)
    {
        if (stored == nullptr || ! stored->isArray()) return true;   // absent: an older document
        for (const auto& e : stored->asArray())
        {
            EffectSlot slot;
            slot.effectId = text (e, "effectId");
            if (slot.effectId.empty() || ! seen.insert (slot.effectId).second) return false;
            slot.pluginCeId = text (e, "pluginCeId");
            slot.pluginModulePath = text (e, "pluginModulePath");
            slot.pluginName = text (e, "pluginName");
            slot.pluginVendor = text (e, "pluginVendor");
            slot.stateBlobBase64 = text (e, "stateBlob");
            slot.stateBlobHash = text (e, "stateBlobHash");
            slot.failSilent = boolean (e, "failSilent", false);
            slot.laneB = boolean (e, "laneB", false);
            slot.mix = real (e, "mix", 1.0f, 0.f, 1.f);
            slot.bypassed = boolean (e, "bypassed", false);
            out.push_back (std::move (slot));
        }
        return true;
    }

}

bool Performance::fromVar (const cv::Value& stored, Performance& out)
{
    out = Performance();
    if (! stored.isObject()) return false;

    Performance parsed = Performance::create();
    parsed.performanceId = text (stored, "performanceId");
    parsed.name = text (stored, "name");
    parsed.rackRecordId = text (stored, "rackRecordId");
    parsed.rackBaseline = text (stored, "rackBaseline");
    if (const auto* touched = read::field (stored, "rackTouched")) parsed.rackTouched = touched->isBool() && touched->asBool();
    if (const auto* saved = read::field (stored, "savedAs"); saved != nullptr && saved->isObject())
        for (const auto& [id, as] : saved->asObject())
            parsed.savedAs[id] = { text (as, "kind"), text (as, "name"), text (as, "digest") };
    parsed.focusedPartId = text (stored, "focusedPartId");
    parsed.schemaVersion = integer (stored, "schemaVersion", 1, 1, currentSchemaVersion);
    if (const auto* levels = read::array (stored, "outputLevels"))
        for (size_t i = 0; i < std::min<size_t> (8, levels->size()); ++i)
            parsed.outputLevels[i] = std::clamp ((float) read::numberOf (&(*levels)[i]).value_or (0.0), 0.0f, 2.0f);
    parsed.masterLevel = real (stored, "masterLevel", 1.0f, 0.0f, 2.0f);
    if (const auto* nav = read::field (stored, "controllerNavigation")) parsed.controllerNavigation = *nav;
    parsed.masterNotchHz = integer (stored, "masterNotchHz", 0, 0, 16000);
    if (const auto* eq = read::field (stored, "masterEq")) parsed.masterEq.update (*eq);
    if (const auto* names = read::array (stored, "outputNames"))
        for (size_t i = 0; i < std::min<size_t> (8, names->size()); ++i)
            parsed.outputNames[i] = read::trimmed (text ((*names)[i]), 96);
    parsed.outputPairs = integer (stored, "outputPairs", 1, 1, 8);

    doc::readSettings (stored, parsed);

    if (parsed.performanceId.empty()) return false;
    const auto* partArray = read::array (stored, "parts");
    if (partArray == nullptr) return false;

    std::set<std::string> seenIds;
    for (const auto& p : *partArray)
    {
        RackPart part;
        part.partId = text (p, "partId");
        if (part.partId.empty() || ! seenIds.insert (part.partId).second) return false;

        part.pluginCeId = text (p, "pluginCeId");
        part.pluginModulePath = text (p, "pluginModulePath");
        part.pluginName = text (p, "pluginName");
        part.pluginVendor = text (p, "pluginVendor");
        part.stateBlobBase64 = text (p, "stateBlob");
        part.stateBlobHash = text (p, "stateBlobHash");
        part.pluginMidiOutputId = text (p, "pluginMidiOutputId");
        part.pluginMidiOutputName = text (p, "pluginMidiOutputName");

        part.midi.channel = integer (p, "channel", 0, 0, 16);
        part.midi.keyLow = integer (p, "keyLow", 0, 0, 127);
        part.midi.keyHigh = integer (p, "keyHigh", 127, 0, 127);
        part.midi.velocityLow = integer (p, "velocityLow", 1, 1, 127);
        part.midi.velocityHigh = integer (p, "velocityHigh", 127, 1, 127);
        part.midi.transpose = integer (p, "transpose", 0, -60, 60);
        if (part.midi.keyLow > part.midi.keyHigh) std::swap (part.midi.keyLow, part.midi.keyHigh);
        if (part.midi.velocityLow > part.midi.velocityHigh) std::swap (part.midi.velocityLow, part.midi.velocityHigh);

        doc::readEventChain (p, part);

        if (read::has (p, "keyScale"))
        {
            part.keyRoot = integer (p, "keyRoot", 0, 0, 11);
            part.keyScale = text (p, "keyScale", "major");
        }
        else
        {
            // Saved before the song key: the part's key is the scale its note shaping used, and
            // the modules already in that key follow it from now on. Nothing sounds different.
            part.keyRoot = part.midiFx.scaleRoot;
            part.keyScale = part.midiFx.scaleType;
            for (auto& slot : part.midiChain)
                if (slot.fx.scaleType == part.keyScale && slot.fx.scaleRoot == part.keyRoot)
                    slot.fx.followSongKey = true;
        }

        part.enabled = boolean (p, "enabled", true);
        part.mute = boolean (p, "mute", false);
        part.solo = false;
        part.volume = real (p, "volume", 1.0f, 0.0f, 2.0f);
        part.duckSourcePartId = text (p, "duckSourcePartId");
        part.duckDepthDb = real (p, "duckDepthDb", 12.f, 0.f, 36.f);
        part.insertBlend = real (p, "insertBlend", 0.5f, 0.f, 1.f);
        part.pan = real (p, "pan", 0.0f, -1.0f, 1.0f);
        part.editorOpen = boolean (p, "editorOpen", false);
        part.destinationBusId = text (p, "destinationBusId");
        part.midiSourcePartId = text (p, "midiSourcePartId");
        part.lastPresetRecordId = text (p, "lastPresetRecordId");
        part.lastPresetName = text (p, "lastPresetName");
        part.morphRecordIdA = text (p, "morphRecordIdA");
        part.morphNameA = text (p, "morphNameA");
        part.morphRecordIdB = text (p, "morphRecordIdB");
        part.morphNameB = text (p, "morphNameB");
        part.morphAmount = real (p, "morphAmount", 0.0f, 0.0f, 1.0f);
        part.microtuningEnabled = boolean (p, "microtuningEnabled", false);
        part.outputPair = integer (p, "outputPair", 0, 0, 7);
        // A pair the document does not have (as setOutputPairs leaves it): the main pair.
        if (part.outputPair >= parsed.outputPairs) part.outputPair = 0;

        if (const auto* outs = read::array (p, "extraOuts"))
            for (const auto& o : *outs)
            {
                ExtraOut extra;
                extra.pairIndex = integer (o, "pairIndex", 1, 1, 15);
                extra.pan = real (o, "pan", 0.f, -1.f, 1.f);
                extra.sendLevel = real (o, "sendLevel", 0.f, 0.f, 2.f);
                extra.sendReturn = text (o, "sendReturn");
                extra.label = text (o, "label");
                extra.destinationBusId = text (o, "destinationBusId");
                extra.gain = real (o, "gain", 1.0f, 0.0f, 2.0f);
                bool duplicate = false;
                for (const auto& existing : part.extraOuts) duplicate = duplicate || existing.pairIndex == extra.pairIndex;
                if (! duplicate) part.extraOuts.push_back (extra);
            }

        if (text (p, "kind") == "input")
        {
            part.liveInput = true;
            part.audioReturnStereo = boolean (p, "audioReturnStereo", false);
            part.inputConnection = read::trimmed (text (p, "inputConnection"), 96);
            part.audioReturnChannel = part.inputConnection.empty()
                ? integer (p, "audioReturnChannel", 0, 0, part.audioReturnStereo ? 62 : 63) : -1;
            if (const auto* strip = read::field (p, "channelStrip"); strip != nullptr && ! part.channelStrip.update (*strip))
                return false;
            part.inputTrimDb = real (p, "inputTrimDb", 0.0f, -24.0f, 24.0f);
            part.midiChain.clear();
        }
        else if (boolean (p, "hardware", false))
        {
            part.hardware = true;
            part.midiConnection = read::trimmed (text (p, "midiConnection"), 96);
            part.midiOutputId = text (p, "midiOutputId");
            part.midiOutputName = text (p, "midiOutputName");
            part.midiOutChannel = integer (p, "midiOutChannel", 1, 1, 16);
            part.inputConnection = read::trimmed (text (p, "inputConnection"), 96);
            part.audioReturnChannel = part.inputConnection.empty() ? integer (p, "audioReturnChannel", -1, -1, 63) : -1;
            part.audioReturnStereo = boolean (p, "audioReturnStereo", true);
            part.programBank = integer (p, "programBank", -1, -1, 16383);
            part.programNumber = integer (p, "programNumber", -1, -1, 127);
            if (const auto* v = read::field (p, "profileControlValues")) part.profileControlValues = *v;
            part.panelName = text (p, "panelName");
            part.panelDocument = text (p, "panelDocument");
            part.panelProfileName = text (p, "panelProfileName");
            part.panelProfileDocument = text (p, "panelProfileDocument");
            part.deviceProfileId = text (p, "deviceProfileId");
            part.hardwarePatchBase64 = text (p, "hardwarePatch");
            part.hardwarePatchName = text (p, "hardwarePatchName");
            const auto policy = text (p, "hardwareRestore");
            part.hardwareRestore = (policy == "always" || policy == "never") ? policy : std::string ("ask");
            part.hardwareHandshake = handshake::Setting::fromVar (read::field (p, "hardwareHandshake") != nullptr
                                                                      ? *read::field (p, "hardwareHandshake") : cv::Value());
        }
        parsed.parts.push_back (std::move (part));
    }

    // One part belongs to at most one layer group; damaged entries are dropped, not fatal.
    if (const auto* groupArray = read::array (stored, "layerGroups"))
    {
        std::set<std::string> seenGroupIds, claimed;
        static const std::set<std::string> allocations { "all", "roundRobin", "leastBusy" };
        static const std::set<std::string> sources { "velocity", "key", "cc", "expression", "macro" };
        for (const auto& value : *groupArray)
        {
            if (parsed.layerGroups.size() >= 32) break;
            LayerGroup group;
            group.layerGroupId = text (value, "layerGroupId");
            if (group.layerGroupId.empty() || ! seenGroupIds.insert (group.layerGroupId).second) continue;
            group.name = read::trimmed (text (value, "name", "Layer"), 80);
            group.enabled = boolean (value, "enabled", true);
            group.allocation = text (value, "allocation", "all");
            if (allocations.count (group.allocation) == 0) group.allocation = "all";
            group.source = text (value, "source", "velocity");
            if (sources.count (group.source) == 0) group.source = "velocity";
            group.controller = integer (value, "controller", 11, 0, 127);
            group.macroId = text (value, "macroId");

            std::set<std::string> candidates;
            if (const auto* members = read::array (value, "members"))
                for (const auto& m : *members)
                {
                    if (group.members.size() >= 8) break;
                    LayerMember member;
                    member.partId = text (m, "partId");
                    const auto* part = parsed.findPart (member.partId);
                    if (member.partId.empty() || candidates.count (member.partId) != 0 || claimed.count (member.partId) != 0
                        || part == nullptr || part->liveInput || ! part->midiSourcePartId.empty())
                        continue;
                    member.minimum = real (m, "minimum", 0.0f, 0.0f, 1.0f);
                    member.maximum = real (m, "maximum", 1.0f, 0.0f, 1.0f);
                    if (member.minimum > member.maximum) std::swap (member.minimum, member.maximum);
                    member.crossfade = real (m, "crossfade", 0.0f, 0.0f, 0.5f);
                    candidates.insert (member.partId);
                    group.members.push_back (std::move (member));
                }
            if (group.members.size() < 2) continue;
            claimed.insert (candidates.begin(), candidates.end());
            parsed.layerGroups.push_back (std::move (group));
        }
    }

    // Effect ids share one namespace across every chain.
    std::set<std::string> seenEffectIds;
    for (size_t i = 0; i < parsed.parts.size(); ++i)
        if (! effectsFromVar (read::field ((*partArray)[i], "effects"), parsed.parts[i].effects, seenEffectIds))
            return false;
    if (! effectsFromVar (read::field (stored, "masterEffects"), parsed.masterEffects, seenEffectIds))
        return false;

    if (const auto* returnArray = read::array (stored, "returns"))
    {
        std::set<std::string> seenReturnIds;
        for (const auto& r : *returnArray)
        {
            ReturnChain chain;
            chain.returnId = text (r, "returnId");
            if (chain.returnId.empty() || ! seenReturnIds.insert (chain.returnId).second) return false;
            chain.name = text (r, "name");
            chain.outputPair = integer (r, "outputPair", 0, 0, 7);
            chain.feedbackNotchHz = integer (r, "feedbackNotchHz", 0, 0, 16000);
            chain.mute = boolean (r, "mute", false);
            chain.level = real (r, "level", 1.0f, 0.0f, 2.0f);
            if (! effectsFromVar (read::field (r, "effects"), chain.effects, seenEffectIds)) return false;
            parsed.returns.push_back (std::move (chain));
        }
    }

    if (const auto* busArray = read::array (stored, "buses"))
    {
        std::set<std::string> seenBusIds;
        for (const auto& b : *busArray)
        {
            BusChain bus;
            bus.busId = text (b, "busId");
            if (bus.busId.empty() || ! seenBusIds.insert (bus.busId).second) return false;
            bus.name = text (b, "name");
            bus.mute = boolean (b, "mute", false);
            bus.level = real (b, "level", 1.0f, 0.0f, 2.0f);
            bus.destinationBusId = text (b, "destinationBusId");
            if (! effectsFromVar (read::field (b, "effects"), bus.effects, seenEffectIds)) return false;
            parsed.buses.push_back (std::move (bus));
        }
        // A destination that is gone, or that closes a loop, falls back to the master.
        for (auto& bus : parsed.buses)
            if (! bus.destinationBusId.empty()
                && (parsed.findBus (bus.destinationBusId) == nullptr || parsed.busRoutingWouldLoop (bus.busId, bus.destinationBusId)))
                bus.destinationBusId.clear();
    }

    for (auto& part : parsed.parts)
        if (! part.destinationBusId.empty() && parsed.findBus (part.destinationBusId) == nullptr)
            part.destinationBusId.clear();

    // Sends after returns, so a send into a return that is gone is dropped.
    for (size_t i = 0; i < parsed.parts.size(); ++i)
        if (const auto* sendArray = read::array ((*partArray)[i], "sends"))
            for (const auto& s : *sendArray)
            {
                PartSend send;
                send.returnId = text (s, "returnId");
                send.preFader = boolean (s, "preFader", false);
                send.pan = real (s, "pan", 0.0f, -1.0f, 1.0f);
                send.level = real (s, "level", 0.0f, 0.0f, 2.0f);
                bool duplicate = false;
                for (const auto& existing : parsed.parts[i].sends) duplicate = duplicate || existing.returnId == send.returnId;
                if (! duplicate && parsed.findReturn (send.returnId) != nullptr)
                    parsed.parts[i].sends.push_back (std::move (send));
            }

    if (const auto* macroArray = read::array (stored, "macros"))
    {
        std::set<std::string> seenMacroIds;
        for (const auto& m : *macroArray)
        {
            Macro macro;
            macro.macroId = text (m, "macroId");
            if (macro.macroId.empty() || ! seenMacroIds.insert (macro.macroId).second) return false;
            macro.name = text (m, "name");
            macro.value = real (m, "value", 0.0f, 0.0f, 1.0f);
            if (const auto* targets = read::array (m, "targets"))
                for (const auto& t : *targets)
                {
                    ControlBinding target;
                    target.partId = text (t, "targetId");
                    target.pluginCeId = text (t, "pluginCeId");
                    target.parameterId = text (t, "parameterId");
                    target.rangeMin = real (t, "rangeMin", 0.0f, 0.0f, 1.0f);
                    target.rangeMax = real (t, "rangeMax", 1.0f, 0.0f, 1.0f);
                    if (target.rangeMin > target.rangeMax) std::swap (target.rangeMin, target.rangeMax);
                    target.inverted = boolean (t, "inverted", false);
                    macro.targets.push_back (std::move (target));
                }
            parsed.macros.push_back (std::move (macro));
        }
    }

    // A deleted macro must not leave a silent crossfade behind.
    for (auto& group : parsed.layerGroups)
        if (group.source == "macro" && parsed.findMacro (group.macroId) == nullptr)
        {
            group.source = "velocity";
            group.macroId.clear();
        }

    if (! doc::readModulation (stored, parsed)) return false;

    if (! parsed.focusedPartId.empty() && parsed.indexOfPart (parsed.focusedPartId) < 0)
        parsed.focusedPartId.clear();

    if (const auto* pageArray = read::array (stored, "pages"))
    {
        std::set<std::string> seenPageIds;
        for (const auto& pg : *pageArray)
        {
            ControlPage page;
            page.pageId = text (pg, "pageId");
            if (page.pageId.empty() || ! seenPageIds.insert (page.pageId).second) return false;

            page.name = text (pg, "name");
            page.generated = boolean (pg, "generated", false);
            const auto number = std::to_string (seenPageIds.size());
            if (! page.generated && ! read::has (pg, "surfaceNameVersion")
                && ((seenPageIds.size() == 1 && page.name == "Surface") || page.name == "Page " + number))
                page.name = "Surface - " + number;
            page.fromTouches = boolean (pg, "fromTouches", false);
            page.generatedForPartId = text (pg, "generatedForPartId");
            if (const auto* v = read::field (pg, "panelLayout")) page.panelLayout = *v;
            if (const auto* v = read::field (pg, "panelBindings")) page.panelBindings = *v;
            page.envelopeLayout = boolean (pg, "envelopeLayout", false);
            if (const auto* v = read::field (pg, "screenLayout")) page.screenLayout = *v;
            page.presetRecordId = text (pg, "presetRecordId");
            page.presetName = text (pg, "presetName");

            std::set<std::string> seenSlotIds;
            int legacyEncoders = 0;
            if (const auto* slotArray = read::array (pg, "slots"))
                for (const auto& s : *slotArray)
                {
                    ControlSlot slot;
                    slot.slotId = text (s, "slotId");
                    if (slot.slotId.empty() || ! seenSlotIds.insert (slot.slotId).second) return false;

                    const auto kind = text (s, "kind");
                    slot.kind = (kind == "fader" || kind == "pad" || kind == "button" || kind == "switch") ? kind : std::string ("encoder");
                    const auto index = integer (s, "index", -1, -1000000, 1000000);
                    if (index >= 0) slot.index = std::min (127, index);
                    else if (slot.kind == "encoder" && ! read::has (s, "index")) slot.index = legacyEncoders;
                    else slot.index = -1;
                    if (slot.kind == "encoder") ++legacyEncoders;

                    slot.binding.partId = text (s, "partId");
                    slot.binding.pluginCeId = text (s, "pluginCeId");
                    slot.binding.parameterId = text (s, "parameterId");
                    slot.binding.label = text (s, "label");
                    slot.binding.rangeMin = real (s, "rangeMin", 0.0f, 0.0f, 1.0f);
                    slot.binding.rangeMax = real (s, "rangeMax", 1.0f, 0.0f, 1.0f);
                    slot.binding.inverted = boolean (s, "inverted", false);
                    slot.binding.bipolar = boolean (s, "bipolar", false);
                    slot.binding.toggle = boolean (s, "toggle", false);
                    slot.binding.steps = integer (s, "steps", 0, 0, 128);
                    slot.midiCc = integer (s, "midiCc", -1, -1, 127);
                    slot.midiChannel = integer (s, "midiChannel", 0, 0, 16);
                    slot.midiNote = integer (s, "midiNote", -1, -1, 127);
                    slot.midiPickup = boolean (s, "midiPickup", false);
                    slot.midiRelative = boolean (s, "midiRelative", false);
                    slot.midiRelativeFormat = integer (s, "midiRelativeFormat", 0, 0, 2);
                    slot.latched = boolean (s, "latched", false);
                    slot.layer = (slot.kind == "pad" || slot.kind == "fader")
                                   ? integer (s, "layer", 0, 0, ControlPage::maxPadLayers - 1) : 0;
                    const auto colour = integer (s, "colour", -1, -1, 0x7fffffff);
                    if (const auto* v = read::field (s, "commandSteps")) slot.commandSteps = *v;
                    slot.colour = colour >= 0 ? (colour & 0xFFFFFF) : -1;
                    page.slots.push_back (std::move (slot));
                }

            if (const auto* layerArray = read::array (pg, "padLayers"))
                for (const auto& l : *layerArray)
                {
                    const auto padIndex = integer (l, "index", -1, -1, 1000);
                    if (padIndex < 0 || padIndex > 127) continue;
                    page.setPadLayerCount (padIndex, integer (l, "count", 1, -1000, 1000));
                    page.setActivePadLayer (padIndex, integer (l, "active", 0, -1000, 1000));
                }
            if (const auto* faders = read::field (pg, "faderLayers"); faders != nullptr && faders->isObject())
            {
                page.setFaderLayerCount (integer (*faders, "count", 1, -1000, 1000));
                page.setActiveFaderLayer (integer (*faders, "active", 0, -1000, 1000));
            }
            parsed.pages.push_back (std::move (page));
        }
    }

    if (! doc::readPerformanceSystem (stored, parsed)) return false;

    if (const auto* positionArray = read::array (stored, "canvasPositions"))
    {
        std::set<std::string> seenNodeIds;
        for (const auto& c : *positionArray)
        {
            CanvasNodePosition position;
            position.nodeId = text (c, "nodeId");
            if (position.nodeId.empty() || ! seenNodeIds.insert (position.nodeId).second) continue;
            position.x = integer (c, "x", 0, 0, 100000);
            position.y = integer (c, "y", 0, 0, 100000);
            parsed.canvasPositions.push_back (position);
        }
    }

    if (const auto* banks = read::array (stored, "shortcutBanks"))
        for (const auto& row : *banks)
        {
            const int index = integer (row, "index", -1, -1, 1000);
            const auto id = text (row, "partId");
            if (index < 0 || index >= 200 || (! id.empty() && parsed.findPart (id) == nullptr)) continue;
            bool duplicate = false;
            for (const auto& bank : parsed.shortcutBanks)
                if (bank.index == index || (! id.empty() && bank.partId == id)) duplicate = true;
            if (! duplicate) parsed.shortcutBanks.push_back ({ index, id, text (row, "customName") });
        }
    for (const auto& part : parsed.parts) parsed.ensurePartBank (part);

    out = std::move (parsed);
    return true;
}

} // namespace cr
