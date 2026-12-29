// cl/Entitlements.h — what each edition allows, and what no edition may ever withhold.
//
// The free edition is a product, not a nag: the hardware, every control, the display, the pages,
// the mappings, MIDI routing and diagnostics all work. Its one limit is one plug-in part. The
// paid editions, Pro and Founder (Pro at an early price), load any number and add the four
// features below and nothing else; neverGated() names what they must never take away.

#pragma once

#include "Licence.h"

#include <string>
#include <vector>

namespace cl
{

// The features an edition may withhold. Everything not on this list is unconditional.
enum class Feature
{
    patternEngine,     // the full pattern engine beyond a basic arp, and clip launching
    scenesAndSetlists, // advanced setlists, songs and scenes
    advancedRouting,   // return buses and the extra output pairs
    advancedScripting  // advanced scripting and package development
};

std::string featureName (Feature feature);
// The sentence shown when something is refused: what it is, and what still works.
std::string featureRefusal (Feature feature, Edition current);

struct Entitlements
{
    Edition edition = Edition::free;
    // How many parts may hold a plug-in: 1 on free, 1024 (any number) on Pro and Founder.
    int maxLoadedParts = 1;

    bool allows (Feature feature) const;
    std::string label() const; // "Free", "Founder", "Pro"
};

Entitlements entitlementsFor (Edition edition);

// What no edition may gate, by name.
std::vector<std::string> neverGated();

} // namespace cl
