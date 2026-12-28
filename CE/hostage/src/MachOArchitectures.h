#pragma once
#include <cstdint>
#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace conspire::host
{
// Read the architecture table only. No plug-in code is loaded. Unknown/truncated
// tables remain unknown so the scanner can report the actual loader error.
inline std::vector<std::string_view> machOArchitectures (std::span<const std::uint8_t> bytes)
{
    const auto word = [&] (std::size_t offset, bool little)
    {
        std::uint32_t result = 0;
        for (std::size_t i = 0; i < 4; ++i)
            result |= std::uint32_t (bytes[offset + i]) << (8 * (little ? i : 3 - i));
        return result;
    };
    std::vector<std::string_view> result;
    const auto add = [&] (std::uint32_t cpu)
    {
        const std::string_view name = cpu == 0x01000007 ? "x86_64"
                                    : cpu == 0x0100000c ? "arm64"
                                    : cpu == 7 ? "x86" : "";
        if (name.empty()) return;
        for (const auto old : result) if (old == name) return;
        result.push_back (name);
    };
    if (bytes.size() < 8) return result;
    const auto magic = word (0, false);
    if (magic == 0xcffaedfe || magic == 0xcefaedfe) { add (word (4, true)); return result; }
    if (magic == 0xfeedfacf || magic == 0xfeedface) { add (word (4, false)); return result; }
    const bool little = magic == 0xbebafeca || magic == 0xbfbafeca;
    const bool fat64 = magic == 0xcafebabf || magic == 0xbfbafeca;
    if (! little && magic != 0xcafebabe && magic != 0xcafebabf) return result;
    const auto count = word (4, little);
    const std::size_t stride = fat64 ? 32 : 20;
    if (count == 0 || count > (bytes.size() - 8) / stride) return result;
    for (std::size_t i = 0; i < count; ++i) add (word (8 + i * stride, little));
    return result;
}
}
