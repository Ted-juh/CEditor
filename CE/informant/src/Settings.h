// Settings.h — what INFOrmant remembers between runs, and where it keeps it.
//
// The data folder is INFOrmant's own (Modus Operandi plan, step 3): nothing else writes there.
//   Windows  %APPDATA%\Modus Operandi\INFOrmant
//   macOS    ~/Library/Application Support/Modus Operandi/INFOrmant
//   Linux    $XDG_CONFIG_HOME/Modus Operandi/INFOrmant, else ~/.config/Modus Operandi/INFOrmant
// INFORMANT_DATA_DIR overrides it, for tests and for running two copies side by side.
//
// settings.json is written whole to a temporary file beside it and renamed over it, so a crash
// or a full disk leaves the old file rather than half a new one. A file that cannot be read is
// set aside as settings.unreadable.json and the defaults are used: the program starts either way.

#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace informant
{

struct PortName
{
    bool operator== (const PortName&) const = default;
    std::string displayName;    // what the person sees
    std::string portName;       // what the MIDI system calls it
    std::string deviceName;     // the client that owns it (ALSA, CoreMIDI); empty where there is none (WinMM)
};

struct PortProfile
{
    PortName port;
    std::string fileName;
};

struct Settings
{
    std::string api;                    // libremidi's API name, e.g. "alsa_seq"; empty means the default
    std::vector<PortName> openInputs;   // the ports that were open, reopened at start
    std::vector<PortProfile> portProfiles;
    bool hasOutput = false;             // whether an output is chosen
    PortName output;                    // the output thru and Send use (MidiOutputs)
    std::vector<PortName> thruInputs;   // the inputs whose messages go on to the output
    bool showClock = false;
    bool showActiveSensing = false;
    int windowWidth = 980, windowHeight = 640;
};

std::filesystem::path defaultDataFolder();

std::string profileFor (const Settings&, const PortName&);
// Return an empty string on success or an explanation for the page. Empty text clears a choice.
std::string setPortProfile (const std::filesystem::path&, Settings&, const PortName&,
                            const std::string& fileName, const std::string& text);
std::string readProfile (const std::filesystem::path&, const std::string& fileName, std::string& text);

/** Reads settings.json from the folder. Never throws: a missing or broken file gives the defaults,
    and `problem` says what was wrong, for the page to show. */
Settings loadSettings (const std::filesystem::path& folder, std::string& problem);

/** Writes settings.json in the folder, creating the folder. Returns an empty string, or what went wrong. */
std::string saveSettings (const std::filesystem::path& folder, const Settings&);

std::string settingsToJSON (const Settings&);
Settings settingsFromJSON (const std::string& json);   // throws std::runtime_error on bad JSON

/** A path as UTF-8 text, on every system. */
std::string pathToUTF8 (const std::filesystem::path&);

} // namespace informant
