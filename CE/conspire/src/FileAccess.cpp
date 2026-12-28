#include "FileAccess.h"

#include "cb/Files.h"

#include <array>

namespace conspire
{

std::string FileAccess::key (const std::filesystem::path& file)
{
    if (file.empty() || ! file.is_absolute())
        return {};
    std::error_code error;
    auto canonical = std::filesystem::weakly_canonical (file, error);
    if (error)
        return {};
    const auto generic = canonical.generic_u8string();
    std::string text (reinterpret_cast<const char*> (generic.data()), generic.size());
   #if defined(_WIN32)
    // Windows paths are not case-sensitive: compare them folded (ASCII is enough for a key).
    for (auto& c : text)
        if (c >= 'A' && c <= 'Z')
            c = char (c - 'A' + 'a');
   #endif
    return text;
}

void FileAccess::grantRead (const std::filesystem::path& file)
{
    if (auto k = key (file); ! k.empty())
        reads.insert (k);
}

void FileAccess::grantDocument (const std::filesystem::path& file)
{
    const auto k = key (file);
    if (k.empty())
        return;
    reads.insert (k);
    writes.insert (k);
    if (auto folder = key (file.parent_path()); ! folder.empty())
        assetFolders.insert (folder.back() == '/' ? folder : folder + "/");
}

bool FileAccess::canWrite (const std::filesystem::path& file) const
{
    const auto k = key (file);
    return ! k.empty() && writes.count (k) != 0;
}

bool FileAccess::canRead (const std::filesystem::path& file) const
{
    const auto k = key (file);
    if (k.empty())
        return false;
    if (reads.count (k) != 0)
        return true;

    static const std::array<const char*, 11> assets { "png", "jpg", "jpeg", "gif", "bmp", "svg", "webp",
                                                      "ttf", "otf", "woff", "woff2" };
    const auto ext = cb::lowerExtension (file);
    bool isAsset = ext == "psd";
    for (auto* a : assets)
        isAsset = isAsset || ext == a;
    if (! isAsset)
        return false;

    for (auto& folder : assetFolders)
        if (k.compare (0, folder.size(), folder) == 0)
            return true;
    return false;
}

} // namespace conspire
