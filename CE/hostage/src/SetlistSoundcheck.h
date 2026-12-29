#pragma once
#include "HostTypes.h"
#include "HostForward.h"
#include "InterfaceMidiMap.h"
#include <functional>
#include <map>

// ported: port lists were the old framework's string-pair arrays (id → name); std::map now. A
// lookup by name still refuses a name two ports share, so the order of the map does not matter.

namespace conspire::host
{
// Keep rehearsal checks and cue delivery on the same port-selection rules.
inline std::string availableMidiPort (const std::map<std::string, std::string>& ports,
                                      const std::string& id, const std::string& name,
                                      bool* ambiguous = nullptr)
{
    if (ambiguous) *ambiguous = false;
    // A handle may have been reassigned since the performance was saved.
    if (const auto found = ports.find (id); ! id.empty() && found != ports.end()
        && (name.empty() || found->second == name)) return id;
    if (name.empty()) return {};
    std::string match;
    for (const auto& [key, portName] : ports)
        if (portName == name)
        {
            if (! match.empty())
            {
                if (ambiguous) *ambiguous = true;
                return {};
            }
            match = key;
        }
    return match;
}

inline void checkCuePorts (StringList& issues, const std::vector<perf::ShowMidiCue>& cues,
                           const std::map<std::string, std::string>& outputs)
{
    for (const auto& cue : cues)
        if (availableMidiPort (outputs, cue.portId, cue.portName).empty())
            txt::addIfNotAlreadyThere (issues, "MIDI cue output unavailable: "
                                         + (! cue.portName.empty() ? cue.portName : cue.portId));
}

// Reference checks only: neither loading processors nor sending MIDI is part of this pass.
inline StringList soundcheckReferences (const Performance& rig, const perf::SetlistItem& item,
    const std::function<std::string (const std::string&)>& pluginIssue,
    const std::map<std::string, std::string>& midiOutputs, const InterfaceMidiMap& connections,
    const std::string& interfaceKey)
{
    StringList issues;
    const auto plugin = [&] (const std::string& ceId, const std::string& name) {
        if (ceId.empty()) return;
        if (const auto why = pluginIssue (ceId); ! why.empty())
            txt::addIfNotAlreadyThere (issues, (! name.empty() ? name : ceId) + ": " + why);
    };
    const auto effects = [&] (const auto& slots) {
        for (const auto& slot : slots) plugin (slot.pluginCeId, slot.pluginName);
    };
    for (const auto& part : rig.parts)
    {
        if (! part.hardware) plugin (part.pluginCeId, part.pluginName);
        else
        {
            MappedMidiPort port { part.midiOutputId, part.midiOutputName };
            if (! part.midiConnection.empty())
                port = connections.get (interfaceKey, part.midiConnection)
                           .value_or (MappedMidiPort { {}, part.midiConnection });
            if (availableMidiPort (midiOutputs, port.id, port.name).empty())
            {
                auto label = ! port.name.empty() ? port.name : port.id;
                if (label.empty()) label = part.midiConnection.empty() ? "no port selected" : part.midiConnection;
                txt::addIfNotAlreadyThere (issues, "MIDI output unavailable: " + label);
            }
        }
        const auto checkReturn = [&] (const std::string& id) {
            if (! id.empty() && rig.findReturn (id) == nullptr)
                txt::addIfNotAlreadyThere (issues, "Send return is missing: " + id);
        };
        for (const auto& send : part.sends) checkReturn (send.returnId);
        for (const auto& extra : part.extraOuts)
        {
            checkReturn (extra.sendReturn);
            if (! extra.destinationBusId.empty() && rig.findBus (extra.destinationBusId) == nullptr)
                txt::addIfNotAlreadyThere (issues, "Extra output bus is missing: " + extra.destinationBusId);
        }
        if (! part.duckSourcePartId.empty() && rig.findPart (part.duckSourcePartId) == nullptr)
            txt::addIfNotAlreadyThere (issues, "Ducking source part is missing: " + part.duckSourcePartId);
        effects (part.effects);
        if (! part.midiSourcePartId.empty() && rig.findPart (part.midiSourcePartId) == nullptr)
            txt::addIfNotAlreadyThere (issues, "MIDI source part is missing: " + part.midiSourcePartId);
        if (! part.destinationBusId.empty() && rig.findBus (part.destinationBusId) == nullptr)
            txt::addIfNotAlreadyThere (issues, "Destination bus is missing: " + part.destinationBusId);
    }
    effects (rig.masterEffects);
    for (const auto& bus : rig.buses)
    {
        effects (bus.effects);
        if (! bus.destinationBusId.empty() && rig.findBus (bus.destinationBusId) == nullptr)
            txt::addIfNotAlreadyThere (issues, "Destination bus is missing: " + bus.destinationBusId);
    }
    for (const auto& chain : rig.returns) effects (chain.effects);
    if (! item.pageId.empty() && rig.findPage (item.pageId) == nullptr)
        issues.push_back ("Control page is missing: " + item.pageId);
    StringList sceneIds;
    if (! item.sceneId.empty()) sceneIds.push_back (item.sceneId);
    for (const auto& section : item.sections.items)
        if (! section.sceneId.empty()) txt::addIfNotAlreadyThere (sceneIds, section.sceneId);
    for (const auto& stem : item.backing)
        if (stem.isMidi())
            for (size_t i = 0; i < stem.trackParts.size(); ++i)
                // ported: the old list read "" past its end; a track with no name is skipped.
                if (i < stem.trackNames.size() && ! stem.trackNames[i].empty() && ! stem.trackParts[i].empty()
                    && rig.findPart (stem.trackParts[i]) == nullptr)
                    txt::addIfNotAlreadyThere (issues, "MIDI backing track destination is missing: " + stem.trackParts[i]);
    for (const auto& sceneId : sceneIds)
    {
        const auto* scene = rig.findScene (sceneId);
        if (scene == nullptr) issues.push_back ("Scene is missing: " + sceneId);
        else
        {
            checkCuePorts (issues, scene->midiCues, midiOutputs);
            if (! scene->focusPartId.empty() && rig.findPart (scene->focusPartId) == nullptr)
                txt::addIfNotAlreadyThere (issues, "Scene focus part is missing: " + scene->focusPartId);
            for (const auto& macro : scene->macros)
                if (rig.findMacro (macro.macroId) == nullptr)
                    txt::addIfNotAlreadyThere (issues, "Scene macro is missing: " + macro.macroId);
            for (const auto& parameter : scene->parameters)
            {
                const auto* part = rig.findPart (parameter.targetId);
                const auto* effect = rig.findEffect (parameter.targetId);
                if (part == nullptr && effect == nullptr)
                    txt::addIfNotAlreadyThere (issues, "Scene parameter target is missing: " + parameter.targetId);
                else if (! parameter.targetCeId.empty()
                         && parameter.targetCeId != (part != nullptr ? part->pluginCeId : effect->pluginCeId))
                    txt::addIfNotAlreadyThere (issues, "Scene parameter plug-in has changed: " + parameter.targetId);
            }
            if (! scene->pageId.empty() && rig.findPage (scene->pageId) == nullptr)
                txt::addIfNotAlreadyThere (issues, "Scene control page is missing: " + scene->pageId);
            for (const auto& part : scene->slots)
                if (rig.findPart (part.partId) == nullptr)
                    txt::addIfNotAlreadyThere (issues, "Scene part is missing: " + part.partId);
            for (const auto& clipId : scene->clipIds)
            {
                const auto* clip = rig.findClip (clipId);
                if (clip == nullptr) txt::addIfNotAlreadyThere (issues, "Scene clip is missing: " + clipId);
                else if (rig.findPattern (clip->patternId) == nullptr)
                    txt::addIfNotAlreadyThere (issues, "Clip pattern is missing: " + clip->patternId);
            }
        }
    }
    return issues;
}
}
