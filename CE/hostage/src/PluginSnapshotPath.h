#pragma once

#include "HostTypes.h"

namespace conspire::host
{

/** A moduleinfo snapshot path as the SDK writes it, relative to the BUNDLE
    ("Contents/Resources/Snapshots/<CID>_snapshot.png" — moduleinfocreator.cpp strips the
    bundle path off the front), made relative to Contents, which is what the rest of this file
    resolves against. A path already relative to Contents is returned as it is. */
inline std::string contentsRelativeSnapshotPath (std::string path)
{
    path = txt::replaceCharacter (path, '\\', '/');
    return txt::startsWith (path, "Contents/") ? path.substr (9) : path;
}

namespace snapshot_path_detail
{
    /** What the old file type called an absolute path: a leading separator, or a drive. */
    inline bool isAbsolutePath (std::string_view path)
    {
        if (path.empty()) return false;
        if (path[0] == '/' || path[0] == '\\') return true;
       #if defined (_WIN32)
        return path.size() >= 2 && path[1] == ':';
       #else
        return path[0] == '~';
       #endif
    }

    /** `child` lies somewhere below `parent`, compared lexically, as the old isAChildOf did. */
    inline bool isAChildOf (const fs::path& child, const fs::path& parent)
    {
        const auto c = child.lexically_normal();
        const auto p = parent.lexically_normal();
        auto ci = c.begin();
        for (auto pi = p.begin(); pi != p.end(); ++pi, ++ci)
        {
            if (pi->empty()) continue;   // a trailing separator
            if (ci == c.end() || *ci != *pi) return false;
        }
        return ci != c.end() && ! ci->empty();
    }
}

/** Rejects dangerous moduleinfo path syntax before any filesystem query can follow a UNC
    path or other attacker-controlled root. Accepts the SDK's bundle-relative form and a
    Contents-relative one; both must land under Resources/Snapshots. */
inline bool isSafeVst3SnapshotRelativePath (std::string path)
{
    if (path.empty() || snapshot_path_detail::isAbsolutePath (path)
        || txt::startsWith (path, '/') || txt::startsWith (path, '\\') || txt::containsChar (path, ':'))
        return false;

    path = contentsRelativeSnapshotPath (path);
    if (! txt::startsWith (path, "Resources/Snapshots/")
        || txt::endsWith (path, '.') || txt::endsWith (path, ' '))
        return false;

    // ported: the old token list kept empty tokens between two '/'; so does this.
    std::size_t start = 0;
    for (;;)
    {
        const auto end = path.find ('/', start);
        const auto part = path.substr (start, end == std::string::npos ? std::string::npos : end - start);
        if (part.empty() || part == "." || part == "..")
            return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }

    return txt::endsWithIgnoreCase (txt::fromLastOccurrenceOf (path, "/", false, false), ".png");
}

/** Resolves a VST3 moduleinfo snapshot without allowing the manifest to escape the bundle. */
inline fs::path validatedVst3Snapshot (const fs::path& moduleFileOrBundle,
                                       const std::string& path)
{
    if (path.empty())
        return {};

    std::error_code error;
    const auto bundle = fs::is_directory (moduleFileOrBundle, error)
                          ? moduleFileOrBundle : moduleFileOrBundle.parent_path();
    const auto contents = bundle / "Contents";
    const auto snapshots = contents / "Resources" / "Snapshots";
    const auto candidate = snapshot_path_detail::isAbsolutePath (path)
                             ? cb::pathFromUtf8 (path)
                             : contents / cb::pathFromUtf8 (contentsRelativeSnapshotPath (path));

    if (! snapshot_path_detail::isAChildOf (candidate, snapshots)
        || cb::lowerExtension (candidate) != "png"
        || ! fs::is_regular_file (candidate, error))
        return {};

    // isAChildOf is lexical. A link below Snapshots could still redirect outside the package.
    for (auto part = candidate.lexically_normal(); part != snapshots.lexically_normal() && part.has_relative_path();
         part = part.parent_path())
        if (fs::is_symlink (part, error))
            return {};

    return candidate;
}

} // namespace conspire::host
