// ProductName.h — the names a person sees, in one place for the C++ side (Modus Operandi plan, step 5.3).
//
// The web side has its own copy, CE/web/src/CE_Application/product.js; a test holds the two to the
// same names. Data folders, file types and the export identities' hashes are not here: they are
// part of what files and folders are called, which the rename tools change on purpose.

#pragma once

namespace ceditor::product
{
    inline constexpr const char* name    = "CEditor";         // the program
    inline constexpr const char* player  = "CEditor Player";  // the stand-alone player
    inline constexpr const char* company = "Tedjuh";          // the vendor an exported plug-in names
    inline constexpr const char* defaultPluginName = "CEditor Panel";   // a plug-in whose panel has no name
}
