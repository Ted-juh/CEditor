#pragma once

#include <cb/Files.h>
#include <string>
#include <vector>

#ifdef _WIN32
namespace conspire::host
{
// ChildProcess starts the workers with CreateProcessW. The narrow CRT argv can already
// have lost characters before main runs. Keep each argument as UTF-8, including empty ones.
inline std::vector<std::string> workerArguments (int argc, wchar_t** wide)
{
    std::vector<std::string> args;
    args.reserve (argc);
    for (int i = 0; i < argc; ++i)
        args.push_back (cb::utf8FromPath (wide[i]));
    return args;
}
}
#endif
