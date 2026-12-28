#include "ComponentLibrary.h"

#include "cb/Files.h"

#include <algorithm>

namespace conspire
{
namespace fs = std::filesystem;

fs::path componentLibraryFolder (const fs::path& conspireDataFolder)
{
    return conspireDataFolder / "components";
}

cv::Value listComponentLibrary (const fs::path& folder)
{
    std::vector<fs::path> files;
    std::error_code error;
    for (fs::directory_iterator it (folder, error), end; ! error && it != end; it.increment (error))
        if (it->is_regular_file (error) && cb::lowerExtension (it->path()) == "json")
            files.push_back (it->path());
    std::sort (files.begin(), files.end());

    cv::Array packages;
    for (const auto& file : files)
        if (auto text = cb::readFile (file))
            packages.push_back (cv::Value (cv::Object { { "fileName", cb::utf8FromPath (file.filename()) }, { "text", *text } }));

    return cv::Value (cv::Object { { "folder", cb::utf8FromPath (folder) }, { "packages", cv::Value (std::move (packages)) } });
}

fs::path saveToComponentLibrary (const fs::path& folder, const std::string& fileName, const std::string& text)
{
    // A name, never a path: nothing the page sends may write outside the folder.
    std::string name;
    for (char c : fileName)
        name += (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|'
                 || static_cast<unsigned char> (c) < 32) ? '_' : c;
    while (! name.empty() && (name.front() == '.' || name.front() == ' '))
        name.erase (name.begin());
    if (name.empty() || text.empty())
        return {};
    if (cb::lowerExtension (cb::pathFromUtf8 (name)) != "json")
        name += ".mo-component.json";

    const auto file = folder / cb::pathFromUtf8 (name);
    return cb::writeFileAtomically (file, text) ? file : fs::path();
}

} // namespace conspire
