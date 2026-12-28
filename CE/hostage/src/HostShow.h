#pragma once

#include "HostTypes.h"
#include "HostForward.h"
#include "FileNames.h"

#include <map>

// HostShow — a show, as a file (docs/design/hostage-creator-editor-player.md, step 3).
//
// A show is what a player needs to run one evening without its editor: the rack (parts and their
// sounds, effects, mixer, macros, control pages and CTRL49 screens, scenes, songs, the setlist,
// captured hardware patches), every sound-library record that rack points at, the controller
// description and the CTRL49 stage pages. It names the plug-ins it needs and never carries them:
// their licences forbid it, and a player says what is missing instead.
//
//   { "format": "hostage-show", "version": 1, "name": "Friday at the Paradiso",
//     "savedAtMs": …, "rack": <Performance with plug-in states>,
//     "library": <Library JSON form, the records the rack needs>,
//     "controller": { "name", "encoders", "faders", "pads" }, "stagePages": { … },
//     "requires": { "plugins": [ { "ceId", "name", "vendor" } ] } }
//
// The rack is the same Performance a session file holds, so a show opens through the same
// restore a session does. What is here is the part that needs no service: names, and walking a
// rack for what it refers to. The base library and the rack model only (ported: the old
// framework's core module and the rack model), so a plain test can prove it.

namespace conspire::host::show
{

inline constexpr const char* formatName = "hostage-show";
inline constexpr int formatVersion = 1;

inline std::string extension() { return ".hostageshow"; }

/** The file a show of this name is kept in, or empty when the name leaves nothing a file system
    accepts. "Friday: Paradiso" -> "Friday Paradiso.hostageshow". */
inline std::string fileNameFor (const std::string& showName)
{
    // Leading dots too: "../x" has its slash removed by legalFileName and would otherwise
    // leave "..x", which isShowFileName then refuses to open.
    auto legal = txt::trim (legalFileName (txt::trim (showName)));
    legal = txt::trim (legal.substr (std::min (legal.find_first_not_of ('.'), legal.size())));
    return legal.empty() ? std::string() : legal + extension();
}

/** A bare show file name, as the page names one: the extension, and no folder in it. Anything
    else (a path, "..") is refused before it reaches the file system. */
inline bool isShowFileName (const std::string& fileName)
{
    return txt::endsWithIgnoreCase (fileName, extension())
        && fileName.size() > extension().size()
        && ! txt::containsAnyOf (fileName, "/\\:")
        && ! txt::startsWith (fileName, "..");
}

/** A show can carry rack captures inside its library. Collect the media dependencies of each
    included rack, using the same validation as session restore before resolving file names. */
inline bool backingAssets (const cv::Value& document, StringList& assets)
{
    const auto collect = [&] (const cv::Value& rack)
    {
        if(const auto* parts=arrayOf(prop(rack,"parts"))) for(const auto& part:*parts)
        {
            if(textOf(prop(part,"pluginCeId"))!="hostage.builtin.oneshots") continue;
            const auto encoded=textOf(prop(part,"stateBlob"));
            if(encoded.empty()) continue;
            if(encoded.size()>65536)return false;
            const auto decoded=cb::fromBase64(encoded);
            if(!decoded)return false;
            const auto kit=fromJson(*decoded);
            const auto* pads=arrayOf(kit);
            if(!pads || pads->size()>64)return false;
            for(const auto& pad:*pads)
            {
                auto name=textOf(prop(pad,"asset"));
                if(name.empty())continue;
                if(txt::startsWith(name,".") || txt::containsAnyOf(name,"/\\:") || name!=legalFileName(name))return false;
                txt::addIfNotAlreadyThere(assets,name);
            }
        }
        if (const auto* songs = arrayOf (prop (prop (rack, "setlist"), "items")))
            for (const auto& song : *songs)
            {
                if (! hasProp (song, "backing")) continue;
                std::vector<perf::BackingStem> stems;
                if (! perf::readBackingStems (prop (song, "backing"), stems)) return false;
                for (const auto& stem : stems) txt::addIfNotAlreadyThere (assets, stem.asset);
            }
        return true;
    };
    if (! collect (prop (document, "rack"))) return false;
    if (const auto* records = arrayOf (prop (prop (document, "library"), "records")))
        for (const auto& record : *records)
            if (textOf (prop (record, "type")) == "rack" && ! collect (fromJson (textOf (prop (record, "rackManifest")))))
                return false;
    return true;
}

struct PluginNeed
{
    std::string ceId, name, vendor;
};

/** Every plug-in a rack loads: each part's instrument and every effect chain. Keyed by the
    catalogue's class identity, which is what the player looks up. */
inline void collectPlugins (const Performance& performance, std::map<std::string, PluginNeed>& into)
{
    const auto add = [&into] (const std::string& ceId, const std::string& name, const std::string& vendor)
    {
        if (! ceId.empty() && ceId!="hostage.builtin.oneshots" && into.find (ceId) == into.end())
            into[ceId] = { ceId, name, vendor };
    };
    const auto chain = [&add] (const std::vector<EffectSlot>& effects)
    {
        for (const auto& effect : effects)
            add (effect.pluginCeId, effect.pluginName, effect.pluginVendor);
    };

    for (const auto& part : performance.parts)
    {
        add (part.pluginCeId, part.pluginName, part.pluginVendor);
        chain (part.effects);
    }
    chain (performance.masterEffects);
    for (const auto& ret : performance.returns)
        chain (ret.effects);
    for (const auto& bus : performance.buses)
        chain (bus.effects);
}

/** Every sound-library record a rack points at by id: the sound each part last loaded, both
    ends of a morph, the sound a control page belongs to, and a song's own rack. Those five are
    the only references the rack model has; a show carries each, or the songs and morphs that
    need them arrive broken. */
inline void collectRecordIds (const Performance& performance, StringList& into)
{
    const auto add = [&into] (const std::string& id)
    {
        if (! id.empty())
            txt::addIfNotAlreadyThere (into, id);
    };
    for (const auto& part : performance.parts)
    {
        add (part.lastPresetRecordId);
        add (part.morphRecordIdA);
        add (part.morphRecordIdB);
    }
    for (const auto& page : performance.pages)
        add (page.presetRecordId);
    for (const auto& item : performance.setlist.items)
        add (item.rackRecordId);
}

/** Points the same five references at other ids: where a show's sound is already in this
    library under an id of its own, the rack is pointed at that one rather than at a copy. */
inline void remapRecordIds (Performance& performance, const std::map<std::string, std::string>& to)
{
    const auto swap = [&to] (std::string& id)
    {
        if (const auto found = to.find (id); found != to.end())
            id = found->second;
    };
    for (auto& part : performance.parts)
    {
        swap (part.lastPresetRecordId);
        swap (part.morphRecordIdA);
        swap (part.morphRecordIdB);
    }
    for (auto& page : performance.pages)
        swap (page.presetRecordId);
    for (auto& item : performance.setlist.items)
        swap (item.rackRecordId);
}

/** Stage notes and section charts travel in a factory product only when the owner includes them. */
inline void stripStageNotes (Performance& performance)
{
    for (auto& section : performance.arrangement.items) { section.chart.clear(); section.rehearsalNote.clear(); }
    for (auto& song : performance.setlist.items)
    {
        song.notes.clear();
        for (auto& section : song.sections.items) { section.chart.clear(); section.rehearsalNote.clear(); }
    }
}

} // namespace conspire::host::show
