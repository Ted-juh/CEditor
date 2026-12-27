// FileAccess.h — which files the page may read and write.
//
// The page names files by path, and a page is not to be trusted with the whole disk: it reads and
// writes only what the person chose in a dialog, or opened before, and reads pictures and fonts in
// the folder of a document they opened (a panel names its images beside it). The grants live here,
// in the program, never in a document or a payload.

#pragma once

#include <filesystem>
#include <set>
#include <string>

namespace conspire
{

class FileAccess
{
public:
    void grantRead (const std::filesystem::path& file);
    void grantDocument (const std::filesystem::path& file); // read, write, and its folder's assets

    bool canRead (const std::filesystem::path& file) const;
    bool canWrite (const std::filesystem::path& file) const;

private:
    static std::string key (const std::filesystem::path& file);
    std::set<std::string> reads, writes, assetFolders;
};

} // namespace conspire
