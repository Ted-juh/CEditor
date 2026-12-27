// WebResources.h — the page's files, built into the program.
//
// cmake/EmbedWeb.cmake writes the table from CE/web/dist-informant/ (`npm run build:informant`),
// so INFOrmant is one file that runs on a PC without CONspire or anything else beside it.

#pragma once

#include <cstddef>
#include <span>

namespace informant
{

struct WebResource
{
    const char* path;               // "/informant.html", "/assets/informant-1a2b.js", ...
    const char* mimeType;
    const unsigned char* data;
    std::size_t size;
};

std::span<const WebResource> webResources();

} // namespace informant
