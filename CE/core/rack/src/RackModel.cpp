// The rack's document: editing, and reading and writing the session JSON the old rack wrote.

#include "Read.h"

#include <cr/RackModel.h>

#include <cstdio>
#include <random>
#include <set>

namespace cr
{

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
    std::uint64_t h = 1469598103934665603ull;
    for (const unsigned char c : base64State) { h ^= c; h *= 1099511628211ull; }
    char text[64];
    std::snprintf (text, sizeof (text), "fnv1a:%016llx-%zu", (unsigned long long) h, base64State.size());
    return text;
}

bool stateHashMatches (const std::string& base64State, const std::string& storedHash)
{
    if (storedHash.empty() || storedHash.rfind ("fnv1a:", 0) != 0) return true;
    return storedHash == stateHash (base64State);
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
    return p;
}

std::string Performance::addPart()
{
    RackPart part;
    part.partId = makeId();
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

    /** Copies `key` from `from` into `to` when it is there. */
    void carry (cv::Object& to, const cv::Object& from, const char* key)
    {
        if (const auto* v = from.find (key)) to.set (key, *v);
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
        carry (p, part.eventChain, "midiFx");
        carry (p, part.eventChain, "arp");
        carry (p, part.eventChain, "midiChain");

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
            if (! part.hardwareHandshake.isNull()) p.set ("hardwareHandshake", part.hardwareHandshake);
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

cv::Value Performance::toVar() const
{
    cv::Object root;
    root.set ("performanceId", performanceId);
    root.set ("name", name);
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
        const auto* routes = carried.find ("modulationRoutes");
        cv::Array macroVars;
        for (const auto& macro : macros)
        {
            cv::Array targets;
            for (const auto& t : macro.targets)
                targets.emplace_back (cv::Object {
                    { "targetId", t.partId }, { "pluginCeId", t.pluginCeId }, { "parameterId", t.parameterId },
                    { "rangeMin", (double) t.rangeMin }, { "rangeMax", (double) t.rangeMax }, { "inverted", t.inverted } });
            double stored = macro.value;
            if (routes != nullptr && routes->isArray())
                for (const auto& route : routes->asArray())
                    if (read::text (route, "targetId") == macro.macroId && read::text (route, "parameterId") == "@macro")
                    {
                        stored = read::number (route, "baseValue", 0.0);
                        break;
                    }
            macroVars.emplace_back (cv::Object { { "macroId", macro.macroId }, { "name", macro.name },
                                                 { "value", stored }, { "targets", std::move (targets) } });
        }
        root.set ("macros", std::move (macroVars));
    }
    for (const char* key : { "midiLfos", "envelopes", "msegs", "randomModulators" })
        carry (root, carried, key);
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
    carry (root, carried, "modulationRoutes");
    {
        cv::Array pageVars;
        for (const auto& page : pages) pageVars.push_back (pageToVar (page));
        root.set ("pages", std::move (pageVars));
    }
    for (const char* key : { "transport", "grooves", "gestureShapes", "patterns", "clips", "scenes", "setlist",
                             "arrangement", "performanceTakes", "microtuning", "presetAudition", "automaticFailover" })
        carry (root, carried, key);

    // Anything else the session held, written after what the old rack wrote.
    for (const auto& [key, value] : carried)
        if (! root.contains (key)) root.set (key, value);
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

    // The top-level keys this model reads itself; every other key is carried.
    const std::set<std::string>& typedKeys()
    {
        static const std::set<std::string> keys {
            "performanceId", "name", "focusedPartId", "canvasPositions", "schemaVersion", "outputLevels",
            "masterLevel", "shortcutBanks", "controllerNavigation", "masterEq", "masterNotchHz", "outputNames",
            "outputPairs", "parts", "masterEffects", "returns", "buses", "macros", "layerGroups", "pages" };
        return keys;
    }
}

bool Performance::fromVar (const cv::Value& stored, Performance& out)
{
    out = Performance();
    if (! stored.isObject()) return false;

    Performance parsed;
    parsed.performanceId = text (stored, "performanceId");
    parsed.name = text (stored, "name");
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

    for (const auto& [key, value] : stored.asObject())
        if (typedKeys().count (key) == 0) parsed.carried.set (key, value);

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

        part.midi.channel = integer (p, "channel", 0, 0, 16);
        part.midi.keyLow = integer (p, "keyLow", 0, 0, 127);
        part.midi.keyHigh = integer (p, "keyHigh", 127, 0, 127);
        part.midi.velocityLow = integer (p, "velocityLow", 1, 1, 127);
        part.midi.velocityHigh = integer (p, "velocityHigh", 127, 1, 127);
        part.midi.transpose = integer (p, "transpose", 0, -60, 60);
        if (part.midi.keyLow > part.midi.keyHigh) std::swap (part.midi.keyLow, part.midi.keyHigh);
        if (part.midi.velocityLow > part.midi.velocityHigh) std::swap (part.midi.velocityLow, part.midi.velocityHigh);

        for (const char* key : { "midiFx", "arp", "midiChain" })
            if (const auto* v = read::field (p, key)) part.eventChain.set (key, *v);

        if (read::has (p, "keyScale"))
        {
            part.keyRoot = integer (p, "keyRoot", 0, 0, 11);
            part.keyScale = text (p, "keyScale", "major");
        }
        else if (const auto* fx = read::field (p, "midiFx"))
        {
            // Saved before the song key: the part's key is the one its note shaping used.
            part.keyRoot = integer (*fx, "scaleRoot", 0, 0, 11);
            part.keyScale = text (*fx, "scaleType", "major");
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
            part.eventChain.remove ("midiChain");
            part.eventChain.set ("midiChain", cv::Array {});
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
            if (const auto* v = read::field (p, "hardwareHandshake")) part.hardwareHandshake = *v;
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
