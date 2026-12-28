#pragma once

#include "HostTypes.h"

// SafeMode — starting up after the last run did not survive (§17.1, §18.3.3).
//
// Two of the baseline's reliability requirements meet here:
//
//   §17.1  "Safe mode that starts without third-party plug-ins."
//   §18.3.3 "Offer safe startup without automatically reloading a suspected plug-in."
//
// Scanning already had its half of this from Stage 1: a dead-man marker names the module that
// was on the scanner's plate when the process died, and startup quarantines it before anything
// else happens. Active hosting got its marker in Stage 7 — but the marker was only ever read
// as evidence. A plug-in that crashed the host while playing was counted and then loaded again
// on the very next start, which is a crash loop with a log file attached.
//
// This closes it. A module that was live at an abnormal termination becomes a SUSPECT, and a
// suspect does not load on the next run. The rack still restores: the part keeps its identity,
// its saved state and its place, and reports itself degraded through the same machinery a
// missing plug-in already uses (§18.9.4). Nothing is deleted and nothing is decided for good —
// clearing a suspect is one click and the next start loads it normally.
//
// THREE LEVELS, and the middle one is the interesting one:
//
//   normal          Load everything. What a healthy install does.
//   skipSuspects    Load everything except the named suspects. Entered automatically after an
//                   incident, because the alternative is walking into the same wall.
//   noThirdParty    Load nothing third-party at all. Entered only by the user, for the case
//                   where the suspect list is wrong or the damage is not attributable — the
//                   product comes up empty but working, which is what makes it fixable.
//
// Sticky by design. A safe mode that quietly reset itself on the next start would turn a crash
// loop into a crash loop that also lies about it. The state is visible in the workspace and the
// way out is explicit.
//
// The standard library only: this is a small persisted decision, and the tests drive it on any
// machine.

namespace conspire::host
{

class SafeMode
{
public:
    enum class Level
    {
        normal,
        skipSuspects,
        noThirdParty
    };

    /** `dataDirectory` is the product's per-user directory — the same one the catalogue, the
        scanner's marker and the active-hosting log live in. Reads any stored state now. */
    explicit SafeMode (fs::path dataDirectoryToUse)
        : dataDirectory (std::move (dataDirectoryToUse))
    {
        load();
    }

    struct Suspect
    {
        std::string modulePath;
        std::string name;      // display name, for a sentence a person can read
        std::string reason;
        int incidents = 0;      // how many times this module has been live at a death
    };

    Level level() const noexcept   { return currentLevel; }

    void setLevel (Level newLevel)
    {
        if (newLevel == currentLevel)
            return;

        currentLevel = newLevel;
        save();
    }

    const std::vector<Suspect>& suspects() const noexcept   { return suspectList; }

    /** True when this module must not be instantiated on this run. An empty path is never
        blocked — a part with no module recorded has nothing to be suspicious of. */
    bool blocks (const std::string& modulePath) const
    {
        if (modulePath.empty())
            return false;

        if (currentLevel == Level::noThirdParty)
            return true;

        if (currentLevel == Level::normal)
            return false;

        return findSuspect (modulePath) != nullptr;
    }

    /** The one sentence explaining a refusal, or empty when the module is not blocked. */
    std::string reasonFor (const std::string& modulePath) const
    {
        if (! blocks (modulePath))
            return {};

        if (currentLevel == Level::noThirdParty)
            return "safe mode is on: no third-party plug-ins are being loaded";

        const auto* suspect = findSuspect (modulePath);
        const auto times = suspect != nullptr && suspect->incidents > 1
                             ? " (" + std::to_string (suspect->incidents) + " times)"
                             : std::string();

        return "not loaded after it was live when the last run ended abnormally" + times;
    }

    /** Records a module as a suspect and, if the level was normal, raises it to skipSuspects —
        recording a suspect and then loading it anyway would be a note-to-self, not a safeguard.
        Repeating a suspect updates its count and reason rather than adding a second entry. */
    void addSuspect (const std::string& modulePath, const std::string& name,
                     const std::string& reason, int incidents)
    {
        if (modulePath.empty())
            return;

        bool updated = false;
        for (auto& suspect : suspectList)
            if (suspect.modulePath == modulePath)
            {
                suspect.name      = ! name.empty() ? name : suspect.name;
                suspect.reason    = reason;
                suspect.incidents = std::max (suspect.incidents, incidents);
                updated = true;
                break;
            }

        if (! updated)
            suspectList.push_back ({ modulePath, name, reason, std::max (1, incidents) });

        if (currentLevel == Level::normal)
            currentLevel = Level::skipSuspects;

        save();
    }

    /** The user vouches for this module: it loads again from now on. When it was the last
        suspect the level drops back to normal, because skipSuspects with nothing to skip is a
        warning light nobody can turn off. `noThirdParty` is left alone — that one is the
        user's own choice and only the user ends it. */
    void clearSuspect (const std::string& modulePath)
    {
        std::erase_if (suspectList, [&] (const Suspect& suspect) { return suspect.modulePath == modulePath; });

        if (suspectList.empty() && currentLevel == Level::skipSuspects)
            currentLevel = Level::normal;

        save();
    }

    void clearAllSuspects()
    {
        suspectList.clear();

        if (currentLevel == Level::skipSuspects)
            currentLevel = Level::normal;

        save();
    }

    fs::path stateFile() const   { return dataDirectory / "safe-mode.json"; }

    static std::string levelName (Level level)
    {
        switch (level)
        {
            case Level::skipSuspects:  return "skipSuspects";
            case Level::noThirdParty:  return "noThirdParty";
            case Level::normal:        break;
        }
        return "normal";
    }

    /** Anything unrecognised reads as normal. A state file from a future build must not leave
        the product refusing to load plug-ins for a reason it cannot explain. */
    static Level levelFromName (const std::string& name)
    {
        if (name == "skipSuspects") return Level::skipSuspects;
        if (name == "noThirdParty") return Level::noThirdParty;
        return Level::normal;
    }

private:
    const Suspect* findSuspect (const std::string& modulePath) const
    {
        for (const auto& suspect : suspectList)
            if (suspect.modulePath == modulePath)
                return &suspect;
        return nullptr;
    }

    void load()
    {
        suspectList.clear();
        currentLevel = Level::normal;

        const auto stored = fromJson (loadFileAsString (stateFile()));
        if (! stored.isObject())
            return;

        currentLevel = levelFromName (textOf (prop (stored, "level")));

        if (const auto* entries = arrayOf (prop (stored, "suspects")))
            for (const auto& entry : *entries)
            {
                Suspect suspect;
                suspect.modulePath = textOf (prop (entry, "modulePath"));
                suspect.name       = textOf (prop (entry, "name"));
                suspect.reason     = textOf (prop (entry, "reason"));
                suspect.incidents  = std::max (1, intOf (propOr (entry, "incidents", 1)));

                if (! suspect.modulePath.empty())
                    suspectList.push_back (std::move (suspect));
            }
    }

    void save() const
    {
        cv::Array entries;
        for (const auto& suspect : suspectList)
            entries.push_back (cv::Object { { "modulePath", suspect.modulePath }, { "name", suspect.name },
                                            { "reason", suspect.reason }, { "incidents", suspect.incidents } });

        const cv::Value root = cv::Object { { "level", levelName (currentLevel) }, { "suspects", std::move (entries) } };
        (void) writeTextAtomically (stateFile(), toJson (root));
    }

    fs::path dataDirectory;
    Level currentLevel = Level::normal;
    std::vector<Suspect> suspectList;
};

} // namespace conspire::host
