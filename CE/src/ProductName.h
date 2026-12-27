// ProductName.h — the names a person sees, in one place for the C++ side (Modus Operandi plan, step 5.3).
//
// The web side has its own copy, CE/web/src/CE_Application/product.js; a test holds the two to the
// same names. Data folders, file types and the export identities' hashes are not here: they are
// part of what files and folders are called, which the rename tools change on purpose.

#pragma once

namespace conspire::product
{
    inline constexpr const char* name    = "CONspire";         // the program
    inline constexpr const char* player  = "CONspire Player";  // the stand-alone player
    inline constexpr const char* company = "Modus Operandi";          // the vendor an exported plug-in names
    inline constexpr const char* defaultPluginName = "CONspire Panel";   // a plug-in whose panel has no name
}
