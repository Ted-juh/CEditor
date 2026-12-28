#pragma once
//
// SpecialFolders.h — the few well-known folders HoSTage looks in, and the one Windows registry
// read it makes (ported: these were the old framework's special locations and its registry
// helper; ours now, written for what VendorPresetDiscovery.h asks of them).
//
//                       Windows                    macOS                  elsewhere
//   userDocuments       the Documents known folder ~/Documents            $XDG_DOCUMENTS_DIR, else ~/Documents
//   commonDocuments     the Public Documents folder /Users/Shared         /usr/share
//   userApplicationData %APPDATA%                  ~/Library              $XDG_CONFIG_HOME, else ~/.config
//   userHome            %USERPROFILE%              $HOME                  $HOME
//
// Each answers an empty path when it cannot say.

#include "HostTypes.h"

namespace conspire::host::folders
{
fs::path userDocuments();
fs::path commonDocuments();
fs::path userApplicationData();
fs::path userHome();

/** A string value from the Windows registry, by its full name ("HKEY_LOCAL_MACHINE\\SOFTWARE\\...\\Name");
    empty when it is not there, and always empty off Windows. */
std::string windowsRegistryValue (const std::string& fullName);
}
