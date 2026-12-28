// cb/Files.h — paths and files for every program of the Modus Operandi plan, with no framework.
//
// Text in our code is UTF-8 in std::string. A path is made from it, and turned back into it, only
// through these functions: on Windows std::filesystem::path's own std::string conversions go
// through the code page and lose any character outside it.

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cb
{
namespace fs = std::filesystem;

fs::path pathFromUtf8 (std::string_view utf8);
std::string utf8FromPath (const fs::path& path);

// An environment variable as a path, or an empty path when it is unset or empty.
fs::path pathFromEnvironment (const char* name);

// Where a program keeps its data: %APPDATA%\Modus Operandi\<program> on Windows,
// ~/Library/Application Support/Modus Operandi/<program> on macOS, and
// $XDG_CONFIG_HOME/Modus Operandi/<program> or ~/.config/Modus Operandi/<program> elsewhere.
// When the variable named by overrideVariable is set, its path is used instead (for tests).
fs::path dataFolder (std::string_view program, const char* overrideVariable = nullptr);

// The device profiles every program shares (PROFILES.md on the plan's hub): "Profiles" beside the
// programs' own folders, so %APPDATA%\Modus Operandi\Profiles or ~/.config/Modus Operandi/Profiles.
// Interrogator saves there; CONspire and INFOrmant read from there.
fs::path profilesFolder();

// The folder the running program's file is in.
fs::path programFolder();
// The running program's own file.
fs::path programFile();

// Reads a whole file. nullopt when it cannot be read.
std::optional<std::string> readFile (const fs::path& file);

// Writes a whole file so that a reader sees the old contents or the new, never half: it writes a
// file beside it, then moves that over the old one. Makes the folder if needed. False on failure,
// and then the old file is left as it was.
bool writeFileAtomically (const fs::path& file, std::string_view contents);

// A file's last change, as ISO 8601 in UTC with milliseconds ("2026-12-27T23:51:04.120Z").
std::optional<std::string> modifiedTimeIso (const fs::path& file);

std::string toBase64 (std::string_view bytes);
std::optional<std::string> fromBase64 (std::string_view text);

// "png" for "Picture.PNG": the extension without its dot, in lower case (ASCII only).
std::string lowerExtension (const fs::path& file);

} // namespace cb
