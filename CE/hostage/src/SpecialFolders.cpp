#include "SpecialFolders.h"

#include <cstdlib>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shlobj.h>
 #include <knownfolders.h>
#endif

namespace conspire::host::folders
{
namespace
{
fs::path fromEnvironment (const char* name)
{
    return cb::pathFromEnvironment (name);
}

#if defined (_WIN32)
fs::path knownFolder (const KNOWNFOLDERID& id)
{
    PWSTR wide = nullptr;
    fs::path out;
    if (SUCCEEDED (SHGetKnownFolderPath (id, 0, nullptr, &wide)) && wide != nullptr)
        out = fs::path (wide);
    CoTaskMemFree (wide);
    return out;
}
#endif
}

fs::path userHome()
{
   #if defined (_WIN32)
    return fromEnvironment ("USERPROFILE");
   #else
    return fromEnvironment ("HOME");
   #endif
}

fs::path userDocuments()
{
   #if defined (_WIN32)
    return knownFolder (FOLDERID_Documents);
   #elif defined (__APPLE__)
    const auto home = userHome();
    return home.empty() ? fs::path() : home / "Documents";
   #else
    if (const auto xdg = fromEnvironment ("XDG_DOCUMENTS_DIR"); ! xdg.empty()) return xdg;
    const auto home = userHome();
    return home.empty() ? fs::path() : home / "Documents";
   #endif
}

fs::path commonDocuments()
{
   #if defined (_WIN32)
    return knownFolder (FOLDERID_PublicDocuments);
   #elif defined (__APPLE__)
    return "/Users/Shared";
   #else
    return "/usr/share";
   #endif
}

fs::path userApplicationData()
{
   #if defined (_WIN32)
    return fromEnvironment ("APPDATA");
   #elif defined (__APPLE__)
    const auto home = userHome();
    return home.empty() ? fs::path() : home / "Library";
   #else
    if (const auto xdg = fromEnvironment ("XDG_CONFIG_HOME"); ! xdg.empty()) return xdg;
    const auto home = userHome();
    return home.empty() ? fs::path() : home / ".config";
   #endif
}

std::string windowsRegistryValue (const std::string& fullName)
{
   #if defined (_WIN32)
    const auto firstSlash = fullName.find ('\\');
    const auto lastSlash = fullName.rfind ('\\');
    if (firstSlash == std::string::npos || lastSlash == firstSlash)
        return {};
    const auto hiveName = fullName.substr (0, firstSlash);
    HKEY hive = nullptr;
    if (hiveName == "HKEY_LOCAL_MACHINE" || hiveName == "HKLM") hive = HKEY_LOCAL_MACHINE;
    else if (hiveName == "HKEY_CURRENT_USER" || hiveName == "HKCU") hive = HKEY_CURRENT_USER;
    else if (hiveName == "HKEY_CLASSES_ROOT" || hiveName == "HKCR") hive = HKEY_CLASSES_ROOT;
    else return {};

    const auto key = cb::pathFromUtf8 (fullName.substr (firstSlash + 1, lastSlash - firstSlash - 1)).wstring();
    const auto value = cb::pathFromUtf8 (fullName.substr (lastSlash + 1)).wstring();
    for (const DWORD view : { (DWORD) KEY_WOW64_64KEY, (DWORD) KEY_WOW64_32KEY })
    {
        DWORD bytes = 0;
        if (RegGetValueW (hive, key.c_str(), value.c_str(), RRF_RT_REG_SZ | view,
                          nullptr, nullptr, &bytes) != ERROR_SUCCESS || bytes == 0)
            continue;
        std::wstring buffer (bytes / sizeof (wchar_t) + 1, L'\0');
        if (RegGetValueW (hive, key.c_str(), value.c_str(), RRF_RT_REG_SZ | view,
                          nullptr, buffer.data(), &bytes) != ERROR_SUCCESS)
            continue;
        buffer.resize (wcsnlen (buffer.c_str(), buffer.size()));
        return pathText (fs::path (buffer));
    }
    return {};
   #else
    (void) fullName;
    return {};
   #endif
}
}
