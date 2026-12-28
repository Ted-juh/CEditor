#include "ProfileChecksums.h"
#include <iostream>
#include <vector>

// Same two inputs and expected results as web/test/fixtures/checksumCases.js.
int main()
{
    using namespace conspire::device::checksums;
    constexpr std::uint8_t ascii[] { 49, 50, 51, 52, 53, 54, 55, 56, 57 };
    constexpr std::uint8_t block[] { 0x40, 0, 0x7f, 3, 10 };
    struct Case { const char* name; std::uint32_t check; std::vector<std::uint8_t> packed; };
    const Case cases[] {
        { "sum-7bit", 93, { 76 } }, { "roland-7bit", 35, { 52 } },
        { "ones-complement-7bit", 34, { 51 } }, { "xor-7bit", 49, { 54 } },
        { "offset-7bit", 2, { 113 } }, { "sum-8bit", 221, { 1, 76 } },
        { "twos-complement-8bit", 35, { 0, 52 } }, { "crc8", 0xf4, { 1, 97 } },
        { "crc16-ccitt", 0x29b1, { 0, 0, 68 } }, { "crc16-modbus", 0x4b37, { 3, 65, 20 } },
        { "crc32", 0xcbf43926, { 0, 84, 16, 117, 100 } }
    };
    for (const auto& test : cases)
    {
        std::uint32_t value = 0;
        if (!compute (test.name, ascii, value) || value != test.check || toBytes (test.name, block) != test.packed)
        {
            std::cerr << test.name << " failed\n";
            return 1;
        }
    }
    for (const auto& name : acceptedNames())
        if (widthOf (canonicalName (name)) == 0) return 1;
    return canonicalName (" Yamaha ") != "roland-7bit" || !toBytes ("unknown", block).empty()
        || toBytes ("kawai", block, 1) != std::vector<std::uint8_t> { 77 };
}
