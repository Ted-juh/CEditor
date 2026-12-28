#include "cl/Entitlements.h"

namespace cl
{

std::string featureName (Feature feature)
{
    switch (feature)
    {
        case Feature::patternEngine:     return "patternEngine";
        case Feature::scenesAndSetlists: return "scenesAndSetlists";
        case Feature::advancedRouting:   return "advancedRouting";
        case Feature::advancedScripting: return "advancedScripting";
    }
    return {};
}

std::string featureRefusal (Feature feature, Edition current)
{
    const char* what = "This";
    switch (feature)
    {
        case Feature::patternEngine:     what = "Patterns and clips"; break;
        case Feature::scenesAndSetlists: what = "Scenes and setlists"; break;
        case Feature::advancedRouting:   what = "Return buses and extra outputs"; break;
        case Feature::advancedScripting: what = "Script actions"; break;
    }

    // Names the edition rather than the price, and says what still works.
    return std::string (what) + " are part of Pro. You are on " + editionName (current)
           + ", where the rack, its plug-ins, the pages, the mappings and the whole keyboard keep working.";
}

Entitlements entitlementsFor (Edition edition)
{
    Entitlements out;
    out.edition = edition;
    out.maxLoadedParts = editionRank (edition) >= 1 ? 1024 : 1;
    return out;
}

bool Entitlements::allows (Feature feature) const
{
    switch (feature)
    {
        case Feature::patternEngine:
        case Feature::scenesAndSetlists:
        case Feature::advancedRouting:
        case Feature::advancedScripting:
            return editionRank (edition) >= editionRank (Edition::pro);
    }
    return true;
}

std::string Entitlements::label() const
{
    switch (edition)
    {
        case Edition::founder: return "Founder";
        case Edition::core:    return "Core";
        case Edition::pro:     return "Pro";
        case Edition::free:    break;
    }
    return "Free";
}

std::vector<std::string> neverGated()
{
    return {
        "Full supported-hardware display communication",
        "Normal control pages",
        "VST3 hosting",
        "Preset browsing",
        "Editable mappings",
        "Basic splits, layers and multis",
        "Saving and recalling complete setups",
        "Basic screen integration",
        "Ordinary mappings",
        "Hardware detection and control testing",
        "Basic MIDI routing",
        "Diagnostic export for support",
        "Running the application at all, whatever the update entitlement says",
    };
}

} // namespace cl
