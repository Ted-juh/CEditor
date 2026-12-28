// ComponentLibrary.h — the component library on disk, shared by CONspire and Forger.
//
// One file per saved component, `<name>-<version>.mo-component.json` (the page's own package
// format, utils/customComponentPackage.js), in the `components` folder of CONspire's data folder.
// Forger saves there; CONspire's page reads the folder at start and adds what its own library does
// not hold yet. A save there changes no panel: a copy on a panel is updated only when the person
// asks, in CONspire.

#pragma once

#include "cv/Value.h"

#include <filesystem>
#include <string>

namespace conspire
{

// <data>/components, where <data> is CONspire's data folder (cb::dataFolder ("CONspire", "CONSPIRE_DATA_DIR")).
std::filesystem::path componentLibraryFolder (const std::filesystem::path& conspireDataFolder);

// { folder, packages: [ { fileName, text } ] }: every *.json file in the folder, by name.
cv::Value listComponentLibrary (const std::filesystem::path& folder);

// Writes one package into the folder under fileName (its own name only: no folders), replacing a
// file of that name. Returns the file written, or an empty path when it could not be.
std::filesystem::path saveToComponentLibrary (const std::filesystem::path& folder, const std::string& fileName,
                                              const std::string& text);

} // namespace conspire
