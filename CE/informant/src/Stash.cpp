#include "Stash.h"
#include "MessageQueue.h"

#include "Json.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>

#if defined(_WIN32)
 #include <fcntl.h>
 #include <io.h>
 #include <sys/stat.h>
#endif

namespace informant
{
namespace fs = std::filesystem;
namespace
{
bool validName (std::string name)
{
    if (name.empty() || name.size() > 64 || name.front() == ' ' || name.back() == ' '
        || name.find_first_not_of ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 -_") != std::string::npos)
        return false;
    for (auto& c : name)
        c = static_cast<char> (std::toupper (static_cast<unsigned char> (c)));
    return name != "CON" && name != "PRN" && name != "AUX" && name != "NUL"
        && ! (name.size() == 4 && (name.starts_with ("COM") || name.starts_with ("LPT"))
              && std::isdigit (static_cast<unsigned char> (name.back())));
}

bool complete (const std::vector<uint8_t>& bytes)
{
    return bytes.size() >= 3 && bytes.size() <= MessageQueue::maxPatch
        && bytes.front() == 0xf0 && bytes.back() == 0xf7
        && std::all_of (bytes.begin() + 1, bytes.end() - 1, [] (auto b) { return b < 128; });
}

cv::Value error (const std::string& text) { return json::error (text); }
cv::Value ok() { return cv::Object { { "ok", true } }; }
}

std::optional<cv::Value> handleStash (const std::string& command,
                                      const cv::Value& argument,
                                      const fs::path& dataFolder, const MessageQueue& queue,
                                      const StashSender& send)
{
    if (command != "stashList" && command != "stashRead" && command != "stashSend" && command != "stashSave" && command != "stashDelete")
        return {};

    const auto folder = dataFolder / "Stash";
    try
    {
        if (fs::is_symlink (fs::symlink_status (folder)))
            return error ("Stash must be a folder, not a link.");
        if (command == "stashList")
        {
            std::vector<std::string> names;
            if (fs::exists (folder))
                for (auto& entry : fs::directory_iterator (folder))
                    if (entry.path().extension() == ".syx" && fs::is_regular_file (entry.symlink_status()))
                    {
                        auto name = entry.path().stem().u8string();
                        std::string text (name.begin(), name.end());
                        if (validName (text))
                            names.push_back (text);
                    }
            std::sort (names.begin(), names.end());
            cv::Array list;
            for (auto& name : names) list.emplace_back (name);
            return cv::Value (cv::Object { { "names", std::move (list) } });
        }

        const auto name = json::text (argument, "name");
        if (! validName (name))
            return error ("Use 1 to 64 letters A-Z, digits, spaces, hyphens or underscores. Avoid reserved device names.");
        const auto file = folder / (name + ".syx");
        if (command == "stashSave")
        {
            std::vector<uint8_t> bytes;
            if (const auto& id = json::member (argument, "capture"); id.isInt())
            {
                bytes = queue.captured (id.asInt());
                if (bytes.empty()) return error ("This capture expired. Receive the patch again.");
            }
            else
            {
                const auto& values = json::member (argument, "bytes");
                if (! values.isArray() || values.asArray().size() > MessageQueue::maxPatch)
                    return error ("Expected one SysEx message under 1 MiB.");
                for (const auto& b : values.asArray())
                {
                    if (! b.isInt() || b.asInt() < 0 || b.asInt() > 255)
                        return error ("Invalid MIDI byte.");
                    bytes.push_back (static_cast<uint8_t> (b.asInt()));
                }
            }
            if (! complete (bytes)) return error ("Stash needs one complete SysEx message.");
            fs::create_directories (folder);
            // Exclusive creation also protects an existing file with a different case on Windows.
           #if defined(_WIN32)
            // MinGW's MSVCRT can ignore the "x" in "wbx" and truncate an existing patch.
            const int fd = _wopen (file.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY,
                                   _S_IREAD | _S_IWRITE);
            std::FILE* stream = nullptr;
            if (fd >= 0)
            {
                stream = _fdopen (fd, "wb");
                if (stream == nullptr)
                {
                    _close (fd);
                    fs::remove (file);
                }
            }
           #else
            auto* stream = std::fopen (file.c_str(), "wbx");
           #endif
            if (stream == nullptr) return error ("Cannot create the patch. Check the folder or choose another name.");
            const auto written = std::fwrite (bytes.data(), 1, bytes.size(), stream);
            if (std::fclose (stream) != 0 || written != bytes.size())
            {
                fs::remove (file);
                return error ("Could not write the whole patch.");
            }
        }
        else
        {
            if (! fs::is_regular_file (fs::symlink_status (file)))
                return error ("That patch is no longer available.");
            if (command == "stashRead" || command == "stashSend")
            {
                const auto size = fs::file_size (file);
                if (size > MessageQueue::maxPatch) return error ("Patch must be under 1 MiB.");
                std::vector<uint8_t> bytes (static_cast<std::size_t> (size));
                std::ifstream input (file, std::ios::binary);
                if (! input.read (reinterpret_cast<char*> (bytes.data()), static_cast<std::streamsize> (size))
                    || input.peek() != EOF || ! complete (bytes))
                    return error ("The file is not one complete SysEx message.");
                if (command == "stashSend")
                {
                    if (! send) return error ("No MIDI output is available.");
                    if (auto problem = send (bytes); ! problem.empty()) return error (problem);
                    return ok();
                }
                cv::Array list;
                list.reserve (bytes.size());
                for (auto b : bytes) list.emplace_back (static_cast<int> (b));
                return cv::Value (cv::Object { { "bytes", std::move (list) } });
            }
            if (! fs::remove (file)) return error ("Could not delete this patch.");
        }
        return ok();
    }
    catch (const fs::filesystem_error&)
    {
        return error ("Cannot access the Stash folder. Check permissions and free space.");
    }
}
}
