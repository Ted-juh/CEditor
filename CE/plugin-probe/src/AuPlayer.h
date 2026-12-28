#pragma once
#include <clap/clap.h>
#include <string>
#include <string_view>

namespace au
{
// AU hosts may change a parameter during render or while stopped.
bool change (const clap_plugin_t*, clap_id, double);
bool save (const clap_plugin_t*, std::string&);
bool restore (const clap_plugin_t*, std::string_view);
}
