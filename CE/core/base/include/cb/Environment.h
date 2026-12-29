#pragma once

#include <cstdlib>
#include <memory>
#include <optional>
#include <string>

namespace cb
{
// Own a copy so a later environment change cannot invalidate the result.
// An empty variable and an absent variable have different meanings.
inline std::optional<std::string> environment (const char* name)
{
#ifdef _WIN32
    char* raw = nullptr;
    if (_dupenv_s (&raw, nullptr, name) != 0 || !raw) return {};
    const std::unique_ptr<char, decltype (&std::free)> value (raw, &std::free);
    return std::string (value.get());
#else
    if (const auto* value = std::getenv (name)) return std::string (value);
    return {};
#endif
}

#ifdef _WIN32
inline std::optional<std::wstring> environment (const wchar_t* name)
{
    wchar_t* raw = nullptr;
    if (_wdupenv_s (&raw, nullptr, name) != 0 || !raw) return {};
    const std::unique_ptr<wchar_t, decltype (&std::free)> value (raw, &std::free);
    return std::wstring (value.get());
}
#endif
}
