#pragma once
#include "RackModel.h"
#include "InterfaceMidiMap.h"
#include <functional>

namespace conspire::host
{
// Keep rehearsal checks and cue delivery on the same port-selection rules.
inline juce::String availableMidiPort (const juce::StringPairArray& ports,
                                      const juce::String& id, const juce::String& name)
{
    if (id.isNotEmpty() && ports.getAllKeys().contains (id)) return id;
    if (name.isEmpty()) return {};
    juce::String match;
    for (const auto& key : ports.getAllKeys())
        if (ports[key] == name)
        {
            if (match.isNotEmpty()) return {};
            match = key;
        }
    return match;
}

inline void checkCuePorts (juce::StringArray& issues, const juce::Array<perf::ShowMidiCue>& cues,
                           const juce::StringPairArray& outputs)
{
    for (const auto& cue : cues)
        if (availableMidiPort (outputs, cue.portId, cue.portName).isEmpty())
            issues.addIfNotAlreadyThere ("MIDI cue output unavailable: "
                                         + (cue.portName.isNotEmpty() ? cue.portName : cue.portId));
}

// Reference checks only: neither loading processors nor sending MIDI is part of this pass.
inline juce::StringArray soundcheckReferences (const Performance& rig, const perf::SetlistItem& item,
    const std::function<juce::String (const juce::String&)>& pluginIssue,
    const juce::StringPairArray& midiOutputs, const InterfaceMidiMap& connections,
    const juce::String& interfaceKey)
{
    juce::StringArray issues;
    const auto plugin = [&] (const juce::String& ceId, const juce::String& name) {
        if (ceId.isEmpty()) return;
        if (const auto why = pluginIssue (ceId); why.isNotEmpty())
            issues.addIfNotAlreadyThere ((name.isNotEmpty() ? name : ceId) + ": " + why);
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
            if (part.midiConnection.isNotEmpty())
                port = connections.get (interfaceKey, part.midiConnection)
                           .value_or (MappedMidiPort { {}, part.midiConnection });
            if (availableMidiPort (midiOutputs, port.id, port.name).isEmpty())
            {
                auto label = port.name.isNotEmpty() ? port.name : port.id;
                if (label.isEmpty()) label = part.midiConnection.isEmpty() ? "no port selected" : part.midiConnection;
                issues.addIfNotAlreadyThere ("MIDI output unavailable: " + label);
            }
        }
        const auto checkReturn = [&] (const juce::String& id) {
            if (id.isNotEmpty() && rig.findReturn (id) == nullptr)
                issues.addIfNotAlreadyThere ("Send return is missing: " + id);
        };
        for (const auto& send : part.sends) checkReturn (send.returnId);
        for (const auto& extra : part.extraOuts)
        {
            checkReturn (extra.sendReturn);
            if (extra.destinationBusId.isNotEmpty() && rig.findBus (extra.destinationBusId) == nullptr)
                issues.addIfNotAlreadyThere ("Extra output bus is missing: " + extra.destinationBusId);
        }
        if (part.duckSourcePartId.isNotEmpty() && rig.findPart (part.duckSourcePartId) == nullptr)
            issues.addIfNotAlreadyThere ("Ducking source part is missing: " + part.duckSourcePartId);
        effects (part.effects);
        if (part.midiSourcePartId.isNotEmpty() && rig.findPart (part.midiSourcePartId) == nullptr)
            issues.addIfNotAlreadyThere ("MIDI source part is missing: " + part.midiSourcePartId);
        if (part.destinationBusId.isNotEmpty() && rig.findBus (part.destinationBusId) == nullptr)
            issues.addIfNotAlreadyThere ("Destination bus is missing: " + part.destinationBusId);
    }
    effects (rig.masterEffects);
    for (const auto& bus : rig.buses)
    {
        effects (bus.effects);
        if (bus.destinationBusId.isNotEmpty() && rig.findBus (bus.destinationBusId) == nullptr)
            issues.addIfNotAlreadyThere ("Destination bus is missing: " + bus.destinationBusId);
    }
    for (const auto& chain : rig.returns) effects (chain.effects);
    if (item.pageId.isNotEmpty() && rig.findPage (item.pageId) == nullptr)
        issues.add ("Control page is missing: " + item.pageId);
    juce::StringArray sceneIds;
    if (item.sceneId.isNotEmpty()) sceneIds.add (item.sceneId);
    for (const auto& section : item.sections.items)
        if (section.sceneId.isNotEmpty()) sceneIds.addIfNotAlreadyThere (section.sceneId);
    for (const auto& stem : item.backing)
        if (stem.isMidi())
            for (int i = 0; i < stem.trackParts.size(); ++i)
                if (stem.trackNames[i].isNotEmpty() && stem.trackParts[i].isNotEmpty()
                    && rig.findPart (stem.trackParts[i]) == nullptr)
                    issues.addIfNotAlreadyThere ("MIDI backing track destination is missing: " + stem.trackParts[i]);
    for (const auto& sceneId : sceneIds)
    {
        const auto* scene = rig.findScene (sceneId);
        if (scene == nullptr) issues.add ("Scene is missing: " + sceneId);
        else
        {
            checkCuePorts (issues, scene->midiCues, midiOutputs);
            if (scene->focusPartId.isNotEmpty() && rig.findPart (scene->focusPartId) == nullptr)
                issues.addIfNotAlreadyThere ("Scene focus part is missing: " + scene->focusPartId);
            for (const auto& macro : scene->macros)
                if (rig.findMacro (macro.macroId) == nullptr)
                    issues.addIfNotAlreadyThere ("Scene macro is missing: " + macro.macroId);
            for (const auto& parameter : scene->parameters)
            {
                const auto* part = rig.findPart (parameter.targetId);
                const auto* effect = rig.findEffect (parameter.targetId);
                if (part == nullptr && effect == nullptr)
                    issues.addIfNotAlreadyThere ("Scene parameter target is missing: " + parameter.targetId);
                else if (parameter.targetCeId.isNotEmpty()
                         && parameter.targetCeId != (part != nullptr ? part->pluginCeId : effect->pluginCeId))
                    issues.addIfNotAlreadyThere ("Scene parameter plug-in has changed: " + parameter.targetId);
            }
            if (scene->pageId.isNotEmpty() && rig.findPage (scene->pageId) == nullptr)
                issues.addIfNotAlreadyThere ("Scene control page is missing: " + scene->pageId);
            for (const auto& part : scene->slots)
                if (rig.findPart (part.partId) == nullptr)
                    issues.addIfNotAlreadyThere ("Scene part is missing: " + part.partId);
            for (const auto& clipId : scene->clipIds)
            {
                const auto* clip = rig.findClip (clipId);
                if (clip == nullptr) issues.addIfNotAlreadyThere ("Scene clip is missing: " + clipId);
                else if (rig.findPattern (clip->patternId) == nullptr)
                    issues.addIfNotAlreadyThere ("Clip pattern is missing: " + clip->patternId);
            }
        }
    }
    return issues;
}
}
