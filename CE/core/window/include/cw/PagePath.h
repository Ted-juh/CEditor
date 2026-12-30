// cw/PagePath.h — which file on disk a page's request names, for a program that serves its pages
// from a folder (Options::fetchResource in cw/WebView.h).
//
// The page chooses the path, and a page is not to be trusted with the whole disk: a request reads
// only what is inside the folder. So the path is taken apart here, once, for every program.

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace cw
{

// The file under `root` that `requestPath` names ("/assets/app.js", with or without a query), or
// nothing when it names none there. %xx is decoded first, so a name with a space can be served.
// Refused: an empty path, an absolute one ("//etc/passwd", "/C:/Users"), a drive or share name,
// a backslash, any ".." part, and anything that ends up outside `root` once links are followed.
// The file itself need not exist: reading it says so.
std::optional<std::filesystem::path> fileUnderRoot (const std::filesystem::path& root, std::string_view requestPath);

// Whether `url` is a page of the server `base` names: the same scheme, host and port. For
// Options::allowNavigation, where a program lets its view go to its dev server and nowhere else.
// "http://localhost:5173/x" is one of "http://localhost:5173"; "http://localhost:5173.example/"
// is not; a blob: address one of its pages made ("blob:http://localhost:5173/<id>", which a page
// saves a file with) is. False when `base` is not an address with a host.
bool sameOrigin (const std::string& base, const std::string& url);

} // namespace cw
