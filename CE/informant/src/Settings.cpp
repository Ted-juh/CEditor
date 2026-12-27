#include "Settings.h"

#include <choc/text/choc_JSON.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>

#if defined(_WIN32)
 #include <windows.h>
 #include <shlobj.h>
#endif

namespace informant
{
namespace fs = std::filesystem;

static constexpr const char* company = "Modus Operandi";
static constexpr const char* program = "INFOrmant";

std::string pathToUTF8 (const fs::path& p)
{
    auto u8 = p.u8string();
    return { reinterpret_cast<const char*> (u8.data()), u8.size() };
}

static fs::path pathFromUTF8 (const std::string& s)
{
    return fs::path (std::u8string (reinterpret_cast<const char8_t*> (s.data()), s.size()));
}

static fs::path folderFromEnvironment (const char* name)
{
   #if defined(_WIN32)
    // _wgetenv, not getenv: the ANSI form loses any character outside the code page.
    std::wstring wide (name, name + std::char_traits<char>::length (name));
    if (const wchar_t* value = _wgetenv (wide.c_str()); value != nullptr && *value != 0)
        return fs::path (value);
   #else
    if (const char* value = std::getenv (name); value != nullptr && *value != 0)
        return pathFromUTF8 (value);
   #endif
    return {};
}

fs::path defaultDataFolder()
{
    if (auto overridden = folderFromEnvironment ("INFORMANT_DATA_DIR"); ! overridden.empty())
        return overridden;

   #if defined(_WIN32)
    PWSTR roaming = nullptr;
    fs::path base;
    if (SUCCEEDED (SHGetKnownFolderPath (FOLDERID_RoamingAppData, 0, nullptr, &roaming)))
        base = fs::path (roaming);
    CoTaskMemFree (roaming);
    if (base.empty())
        base = folderFromEnvironment ("APPDATA");
    return base / company / program;
   #elif defined(__APPLE__)
    return folderFromEnvironment ("HOME") / "Library" / "Application Support" / company / program;
   #else
    if (auto xdg = folderFromEnvironment ("XDG_CONFIG_HOME"); ! xdg.empty())
        return xdg / company / program;
    return folderFromEnvironment ("HOME") / ".config" / company / program;
   #endif
}

std::string settingsToJSON (const Settings& s)
{
    auto inputs = choc::value::createEmptyArray();
    for (auto& p : s.openInputs)
        inputs.addArrayElement (choc::json::create ("displayName", p.displayName, "portName", p.portName,
                                                    "deviceName", p.deviceName));

    auto profiles = choc::value::createEmptyArray();
    for (auto& [p, file] : s.portProfiles)
        profiles.addArrayElement (choc::json::create ("displayName", p.displayName, "portName", p.portName,
                                                      "deviceName", p.deviceName, "fileName", file));

    auto thru = choc::value::createEmptyArray();
    for (auto& p : s.thruInputs)
        thru.addArrayElement (choc::json::create ("displayName", p.displayName, "portName", p.portName,
                                                  "deviceName", p.deviceName));

    auto window = choc::json::create ("width", s.windowWidth, "height", s.windowHeight);

    auto root = choc::json::create ("version", 1,
                                    "api", s.api,
                                    "openInputs", inputs,
                                    "portProfiles", profiles,
                                    "thruInputs", thru,
                                    "showClock", s.showClock,
                                    "showActiveSensing", s.showActiveSensing,
                                    "window", window);
    if (s.hasOutput)
        root.addMember ("output", choc::json::create ("displayName", s.output.displayName, "portName", s.output.portName,
                                                      "deviceName", s.output.deviceName));
    return choc::json::toString (root, true);
}

Settings settingsFromJSON (const std::string& json)
{
    Settings s;
    auto root = choc::json::parse (json);   // throws choc::json::ParseError, a std::runtime_error

    if (! root.isObject())
        throw std::runtime_error ("settings.json does not hold an object");

    s.api = root["api"].getWithDefault<std::string> ({});
    s.showClock = root["showClock"].getWithDefault<bool> (false);
    s.showActiveSensing = root["showActiveSensing"].getWithDefault<bool> (false);

    if (auto inputs = root["openInputs"]; inputs.isArray())
        for (uint32_t i = 0; i < inputs.size(); ++i)
            if (inputs[i].isObject())
                s.openInputs.push_back ({ inputs[i]["displayName"].getWithDefault<std::string> ({}),
                                          inputs[i]["portName"].getWithDefault<std::string> ({}),
                                          inputs[i]["deviceName"].getWithDefault<std::string> ({}) });

    if (auto profiles = root["portProfiles"]; profiles.isArray())
        for (uint32_t i = 0; i < profiles.size(); ++i)
            if (auto p = profiles[i]; p.isObject())
                s.portProfiles.push_back ({ { p["displayName"].getWithDefault<std::string> ({}),
                                              p["portName"].getWithDefault<std::string> ({}),
                                              p["deviceName"].getWithDefault<std::string> ({}) },
                                            p["fileName"].getWithDefault<std::string> ({}) });

    auto portNameOf = [] (const choc::value::ValueView& p) -> PortName
    {
        return { p["displayName"].getWithDefault<std::string> ({}), p["portName"].getWithDefault<std::string> ({}),
                 p["deviceName"].getWithDefault<std::string> ({}) };
    };

    if (auto thru = root["thruInputs"]; thru.isArray())
        for (uint32_t i = 0; i < thru.size(); ++i)
            if (thru[i].isObject())
                s.thruInputs.push_back (portNameOf (thru[i]));

    if (auto output = root["output"]; output.isObject())
    {
        s.output = portNameOf (output);
        s.hasOutput = ! (s.output.displayName.empty() && s.output.portName.empty());
    }

    if (auto window = root["window"]; window.isObject())
    {
        // A window too small to use, or larger than any screen, is a broken file, not a wish.
        auto w = window["width"].getWithDefault<int> (s.windowWidth);
        auto h = window["height"].getWithDefault<int> (s.windowHeight);
        if (w >= 480 && w <= 10000) s.windowWidth = w;
        if (h >= 320 && h <= 10000) s.windowHeight = h;
    }

    return s;
}

Settings loadSettings (const fs::path& folder, std::string& problem)
{
    problem.clear();
    const auto file = folder / "settings.json";
    std::error_code ec;

    if (! fs::exists (file, ec))
        return {};

    std::string text;
    {
        // Closed before anything else happens to the file: Windows will not rename an open one.
        std::ifstream in (file, std::ios::binary);
        std::stringstream bytes;
        bytes << in.rdbuf();
        text = bytes.str();
    }

    try
    {
        auto settings = settingsFromJSON (text);
        std::erase_if (settings.portProfiles, [&] (const PortProfile& choice)
        {
            std::string contents;
            auto error = readProfile (folder, choice.fileName, contents);
            if (error.empty()) return false;
            problem += "Profile " + choice.fileName + ": " + error + " ";
            return true;
        });
        return settings;
    }
    catch (const std::exception& e)
    {
        fs::rename (file, folder / "settings.unreadable.json", ec);
        problem = "Your settings could not be read (" + std::string (e.what())
                + "). INFOrmant started with the defaults and kept the old file as settings.unreadable.json.";
        return {};
    }
}

static std::string writeFile (const fs::path& file, const std::string& text)
{
    auto folder = file.parent_path();
    std::error_code ec;
    fs::create_directories (folder, ec);
    if (ec)
        return "Could not create the folder " + pathToUTF8 (folder) + ": " + ec.message();

    auto temporary = file;
    temporary += ".tmp";
    if (fs::is_symlink (temporary, ec))
        return "Cannot write through a link.";


    {
        std::ofstream out (temporary, std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        if (! out)
            return "Could not write " + pathToUTF8 (temporary);
    }

    fs::rename (temporary, file, ec);   // replaces the old file, on Windows too
    if (ec)
    {
        std::error_code ignored;
        fs::remove (temporary, ignored);
        return "Could not replace " + pathToUTF8 (file) + ": " + ec.message();
    }
    return {};
}

std::string saveSettings (const fs::path& folder, const Settings& s)
{
    return writeFile (folder / "settings.json", settingsToJSON (s));
}

static constexpr size_t maxProfileBytes = 64 * 1024 * 1024;

static bool validName (std::string name)
{
    if (name.empty() || name.back() == '.' || name.back() == ' '
        || name.find_first_of ("<>:\"/\\|?*") != std::string::npos)
        return false;
    for (auto& c : name)
    {
        if (static_cast<unsigned char> (c) < 32) return false;
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    }
    if (name.ends_with (".TMP")) return false; // reserved for writeFile
    auto base = name.substr (0, name.find ('.'));
    while (! base.empty() && base.back() == ' ') base.pop_back();
    if (base == "CON" || base == "AUX" || base == "PRN" || base == "NUL"
        || base == "CONIN$" || base == "CONOUT$") return false;
    if (base.starts_with ("COM") || base.starts_with ("LPT"))
    {
        auto n = base.substr (3);
        if ((n.size() == 1 && n[0] >= '0' && n[0] <= '9')
            || n == "\xc2\xb9" || n == "\xc2\xb2" || n == "\xc2\xb3") return false;
    }
    return true;
}

static bool safeProfile (const fs::path& folder, const std::string& name)
{
    std::error_code ec;
    auto dir = folder / "profiles";
    return validName (name) && ! fs::is_symlink (dir, ec)
        && ! fs::is_symlink (dir / pathFromUTF8 (name), ec);
}

std::string readProfile (const fs::path& folder, const std::string& name, std::string& text)
{
    text.clear();
    if (! safeProfile (folder, name)) return "Invalid profile file name.";
    auto file = folder / "profiles" / pathFromUTF8 (name);
    std::error_code ec;
    if (! fs::is_regular_file (file, ec)) return "Profile file is missing or inaccessible.";
    auto size = fs::file_size (file, ec);
    if (ec || size == 0) return "Cannot read the profile or the file is empty.";
    if (size > maxProfileBytes) return "Profile exceeds 64 MB.";
    std::ifstream in (file, std::ios::binary);
    text.resize (static_cast<size_t> (size));
    if (! in.read (text.data(), static_cast<std::streamsize> (size)))
    {
        text.clear();
        return "Could not read the profile.";
    }
    return {};
}

std::string profileFor (const Settings& s, const PortName& port)
{
    for (auto& choice : s.portProfiles)
        if (choice.port == port) return choice.fileName;
    return {};
}

std::string setPortProfile (const fs::path& folder, Settings& s, const PortName& port,
                            const std::string& name, const std::string& text)
{
    auto old = profileFor (s, port);
    auto next = s;
    std::erase_if (next.portProfiles, [&] (auto& p) { return p.port == port; });
    auto dir = folder / "profiles";
    std::error_code ec;
    if (! text.empty())
    {
        if (! safeProfile (folder, name)) return "Invalid profile file name.";
        if (text.size() > maxProfileBytes) return "Profile exceeds 64 MB.";
        auto file = dir / pathFromUTF8 (name);
        // Never replace a different port's profile or an untracked file by accident.
        bool shared = false;
        for (auto& p : next.portProfiles)
            if (p.fileName == name) shared = true;
        if (shared || (old != name && fs::exists (file, ec)))
        {
            std::string current;
            if (! shared || ! readProfile (folder, name, current).empty() || current != text)
                return "That profile name is in use. Choose a different file name.";
        }
        else if (auto error = writeFile (file, text); ! error.empty())
            return error;
        if (old == name) return {};
        next.portProfiles.push_back ({ port, name });
    }

    if (auto error = saveSettings (folder, next); ! error.empty())
    {
        if (! text.empty() && std::none_of (s.portProfiles.begin(), s.portProfiles.end(),
                                            [&] (auto& p) { return p.fileName == name; }))
            fs::remove (dir / pathFromUTF8 (name), ec);
        return error;
    }
    s = std::move (next);
    for (auto& p : s.portProfiles)
        if (p.fileName == old) return {};
    if (! old.empty() && safeProfile (folder, old))
    {
        fs::remove (dir / pathFromUTF8 (old), ec);
        if (ec) return "Could not remove the old profile: " + ec.message();
    }
    return {};
}

} // namespace informant
