#include "InstrumentHost/MachOArchitectures.h"
#include <array>
#include <stdexcept>
#include <iostream>

int main()
{
    using conspire::host::machOArchitectures;
    const auto check = [] (bool condition) { if (! condition) throw std::runtime_error ("Mach-O architecture check failed"); };
    std::array<std::uint8_t, 72> bytes {};
    auto put = [&] (size_t offset, std::uint32_t value, bool little = false)
    {
        for (size_t i = 0; i < 4; ++i) bytes[offset + i] = static_cast<std::uint8_t> (value >> (8 * (little ? i : 3 - i)));
    };
    for (const bool little : { false, true })
        for (const bool fat64 : { false, true })
        {
            bytes.fill (0);
            put (0, fat64 ? 0xcafebabf : 0xcafebabe, little);
            put (4, 2, little);
            put (8, 0x01000007, little);
            put (8 + (fat64 ? 32 : 20), 0x0100000c, little);
            const auto arch = machOArchitectures (bytes);
            check (arch.size() == 2 && arch[0] == "x86_64" && arch[1] == "arm64");
            check (machOArchitectures (std::span (bytes).first (16)).empty());
            put (4, 0xffffffff, little);
            check (machOArchitectures (bytes).empty());
        }
    for (const bool little : { false, true })
    {
        bytes.fill (0);
        put (0, 0xfeedfacf, little);
        put (4, 0x0100000c, little);
        const auto arch = machOArchitectures (bytes);
        check (arch.size() == 1 && arch[0] == "arm64");
    }
    bytes.fill (0);
    check (machOArchitectures (bytes).empty());
    check (machOArchitectures (std::span (bytes).first (4)).empty());
    std::cout << "Mach-O thin/universal, byte order, 32/64-bit table and truncation checks passed\n";
}
