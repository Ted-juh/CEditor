// product.js — the names a person sees, in one place for the web side (Modus Operandi plan, step 5.3).
//
// The C++ side has its own copy, CE/src/ProductName.h; test/productName.test.js holds the two to
// the same names, and fails when a visible string in the editor names the program by hand. Data
// folders, file types and the export identities' hashes are not here: they are part of what files
// and folders are called, which the rename tools change on purpose.

export const PRODUCT_NAME = 'CONspire';                  // the program
export const PLAYER_NAME = 'CONspire Player';            // the stand-alone player
export const COMPANY_NAME = 'Modus Operandi';                   // the vendor an exported plug-in names
export const DEFAULT_PLUGIN_NAME = 'CONspire Panel';     // a plug-in whose panel has no name
