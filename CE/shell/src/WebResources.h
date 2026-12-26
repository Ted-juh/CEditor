// WebResources.h — the page's files, built into the program.
//
// cmake/EmbedWeb.cmake writes the table from the program's page (CE/web/dist-informant/ from
// `npm run build:informant`, dist-interrogator/ likewise), so each program is one file that runs on a PC without CEditor or anything else beside it.

#pragma once

#include <cstddef>
#include <span>

namespace moshell
{

struct WebResource
{
    const char* path;               // "/informant.html", "/assets/informant-1a2b.js", ...
    const char* mimeType;
    const unsigned char* data;
    std::size_t size;
};

std::span<const WebResource> webResources();

} // namespace moshell
