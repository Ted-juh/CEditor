#include "Settings.h"
#include "Program.h"

#include <choc/text/choc_JSON.h>

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>

#if defined(_WIN32)
 #include <windows.h>
 #include <shlobj.h>
#endif

namespace moshell
{
namespace fs = std::filesystem;

static constexpr const char* company = "Modus Operandi";

std::string pathToUTF8 (const fs::path& p)
{
    auto u8 = p.u8string();
    return { reinterpret_cast<const char*> (u8.data()), u8.size() };
}

#if ! defined(_WIN32)
static fs::path pathFromUTF8 (const std::string& s)
{
    return fs::path (std::u8string (reinterpret_cast<const char8_t*> (s.data()), s.size()));
}
#endif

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
    if (auto overridden = folderFromEnvironment ((program().environment + "_DATA_DIR").c_str()); ! overridden.empty())
        return overridden;

   #if defined(_WIN32)
    PWSTR roaming = nullptr;
    fs::path base;
    if (SUCCEEDED (SHGetKnownFolderPath (FOLDERID_RoamingAppData, 0, nullptr, &roaming)))
        base = fs::path (roaming);
    CoTaskMemFree (roaming);
    if (base.empty())
        base = folderFromEnvironment ("APPDATA");
    return base / company / program().name;
   #elif defined(__APPLE__)
    return folderFromEnvironment ("HOME") / "Library" / "Application Support" / company / program().name;
   #else
    if (auto xdg = folderFromEnvironment ("XDG_CONFIG_HOME"); ! xdg.empty())
        return xdg / company / program().name;
    return folderFromEnvironment ("HOME") / ".config" / company / program().name;
   #endif
}

std::string settingsToJSON (const Settings& s)
{
    auto inputs = choc::value::createEmptyArray();
    for (auto& p : s.openInputs)
        inputs.addArrayElement (choc::json::create ("displayName", p.displayName, "portName", p.portName,
                                                    "deviceName", p.deviceName));

    auto window = choc::json::create ("width", s.windowWidth, "height", s.windowHeight);
    auto output = choc::json::create ("displayName", s.output.displayName, "portName", s.output.portName,
                                      "deviceName", s.output.deviceName);

    auto root = choc::json::create ("version", 1,
                                    "api", s.api,
                                    "openInputs", inputs,
                                    "showClock", s.showClock,
                                    "showActiveSensing", s.showActiveSensing,
                                    "output", output,
                                    "window", window);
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

    if (auto output = root["output"]; output.isObject())
        s.output = { output["displayName"].getWithDefault<std::string> ({}),
                     output["portName"].getWithDefault<std::string> ({}),
                     output["deviceName"].getWithDefault<std::string> ({}) };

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
        return settingsFromJSON (text);
    }
    catch (const std::exception& e)
    {
        fs::rename (file, folder / "settings.unreadable.json", ec);
        problem = "Your settings could not be read (" + std::string (e.what())
                + "). " + program().name + " started with the defaults and kept the old file as settings.unreadable.json.";
        return {};
    }
}

std::string saveSettings (const fs::path& folder, const Settings& s)
{
    std::error_code ec;
    fs::create_directories (folder, ec);
    if (ec)
        return "Could not create the folder " + pathToUTF8 (folder) + ": " + ec.message();

    const auto file = folder / "settings.json";
    const auto temporary = folder / "settings.json.tmp";

    {
        std::ofstream out (temporary, std::ios::binary | std::ios::trunc);
        out << settingsToJSON (s);
        out.flush();
        if (! out)
            return "Could not write " + pathToUTF8 (temporary);
    }

    fs::rename (temporary, file, ec);   // replaces the old file, on Windows too
    if (ec)
    {
        fs::remove (temporary, ec);
        return "Could not replace " + pathToUTF8 (file) + ": " + ec.message();
    }
    return {};
}

} // namespace moshell
