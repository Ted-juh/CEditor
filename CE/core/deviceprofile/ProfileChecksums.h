#pragma once

// Same aliases and seven-bit SysEx packing as the editor's checksums.js.
#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace conspire::device::checksums
{
/** Sum of the bytes, masked to seven bits. */
inline int sum7 (std::span<const std::uint8_t> bytes)
{
    auto value = 0;
    for (auto byte : bytes)
        value = (value + (byte & 0xff)) & 0x7f;
    return value;
}

/** Sum of the bytes, masked to eight. */
inline int sum8 (std::span<const std::uint8_t> bytes)
{
    auto value = 0;
    for (auto byte : bytes)
        value = (value + (byte & 0xff)) & 0xff;
    return value;
}

/** Byte-at-a-time CRC, MSB first, no reflection. */
inline std::uint32_t crcMsbFirst (std::span<const std::uint8_t> bytes,
                                 std::uint32_t poly, std::uint32_t init, std::uint32_t xorOut, int bits)
{
    const auto top = (std::uint32_t) 1u << (bits - 1);
    const auto mask = bits == 32 ? 0xffffffffu : (((std::uint32_t) 1u << bits) - 1u);
    auto crc = init;

    for (auto byte : bytes)
    {
        crc ^= ((std::uint32_t) (byte & 0xff)) << (bits - 8);
        for (int i = 0; i < 8; ++i)
            crc = ((crc & top) != 0 ? ((crc << 1) ^ poly) : (crc << 1)) & mask;
        crc &= mask;
    }

    return (crc ^ xorOut) & mask;
}

/** Byte-at-a-time CRC with input and output reflected. */
inline std::uint32_t crcReflected (std::span<const std::uint8_t> bytes,
                                  std::uint32_t poly, std::uint32_t init, std::uint32_t xorOut, int bits)
{
    const auto mask = bits == 32 ? 0xffffffffu : (((std::uint32_t) 1u << bits) - 1u);
    auto crc = init;

    for (auto byte : bytes)
    {
        crc ^= (std::uint32_t) (byte & 0xff);
        for (int i = 0; i < 8; ++i)
            crc = ((crc & 1u) != 0 ? ((crc >> 1) ^ poly) : (crc >> 1)) & mask;
    }

    return (crc ^ xorOut) & mask;
}

/** Canonical id for a name, resolving the spellings already in the wild. Empty for an unknown name:
    the caller reports rather than this guessing a default, which is what the old scripting side did. */
inline std::string canonicalName (std::string_view name)
{
    constexpr std::string_view spaces = " \t\r\n\f\v";
    const auto first = name.find_first_not_of (spaces);
    if (first == name.npos) return {};
    std::string n (name.substr (first, name.find_last_not_of (spaces) - first + 1));
    for (auto& c : n)
        if (c >= 'A' && c <= 'Z') c = static_cast<char> (c - 'A' + 'a');

    if (n == "sum" || n == "sum-7bit")                                   return "sum-7bit";
    if (n == "roland" || n == "yamaha" || n == "roland-7bit"
        || n == "twos-complement-7bit")                                  return "roland-7bit";
    if (n == "ones" || n == "ones-complement" || n == "ones-complement-7bit")
                                                                         return "ones-complement-7bit";
    if (n == "xor" || n == "xor-7bit")                                   return "xor-7bit";
    if (n == "offset" || n == "kawai" || n == "offset-7bit")              return "offset-7bit";
    if (n == "sum-8bit")                                                 return "sum-8bit";
    if (n == "twos-complement" || n == "twos-complement-8bit")            return "twos-complement-8bit";
    if (n == "crc8")                                                     return "crc8";
    if (n == "crc16" || n == "crc16-ccitt")                              return "crc16-ccitt";
    if (n == "crc16-modbus")                                             return "crc16-modbus";
    if (n == "crc32")                                                    return "crc32";

    return {};
}

/** Every spelling canonicalName accepts, sorted: the list checksumNames() in checksums.js gives, for
    a refusal that says what could have been written. Sorted the way JavaScript sorts, which for
    these ASCII names is plain code-point order. */
inline std::vector<std::string> acceptedNames()
{
    std::vector<std::string> names { "sum-7bit", "sum", "roland-7bit", "roland", "yamaha", "twos-complement-7bit",
                              "ones-complement-7bit", "ones", "ones-complement", "xor-7bit", "xor",
                              "offset-7bit", "offset", "kawai", "sum-8bit", "twos-complement-8bit",
                              "twos-complement", "crc8", "crc16-ccitt", "crc16", "crc16-modbus", "crc32" };
    std::sort (names.begin(), names.end());
    return names;
}

/** How many 7-bit bytes one algorithm's answer needs. Zero for an unknown name. */
inline int widthOf (std::string_view canonical)
{
    if (canonical == "sum-7bit" || canonical == "roland-7bit"
        || canonical == "ones-complement-7bit" || canonical == "xor-7bit"
        || canonical == "offset-7bit")                       return 1;
    if (canonical == "sum-8bit" || canonical == "twos-complement-8bit"
        || canonical == "crc8")                              return 2;
    if (canonical == "crc16-ccitt" || canonical == "crc16-modbus") return 3;
    if (canonical == "crc32")                                return 5;
    return 0;
}

/** Compute one. `ok` is false for a name the table does not have. `offset` is only read by
    offset-7bit, where the constant belongs to the device rather than to us. */
inline bool compute (std::string_view name, std::span<const std::uint8_t> bytes,
                     std::uint32_t& result, int offset = 0xa5)
{
    const auto id = canonicalName (name);
    if (id.empty())
        return false;

    if (id == "sum-7bit")               result = (std::uint32_t) sum7 (bytes);
    else if (id == "roland-7bit")       result = (std::uint32_t) ((128 - sum7 (bytes)) & 0x7f);
    else if (id == "ones-complement-7bit") result = (std::uint32_t) ((127 - sum7 (bytes)) & 0x7f);
    else if (id == "xor-7bit")
    {
        auto value = 0;
        for (auto byte : bytes)
            value = (value ^ (byte & 0xff)) & 0x7f;
        result = (std::uint32_t) value;
    }
    else if (id == "offset-7bit")       result = (std::uint32_t) ((sum7 (bytes) + (offset & 0x7f)) & 0x7f);
    else if (id == "sum-8bit")          result = (std::uint32_t) sum8 (bytes);
    else if (id == "twos-complement-8bit") result = (std::uint32_t) ((256 - sum8 (bytes)) & 0xff);
    else if (id == "crc8")              result = crcMsbFirst (bytes, 0x07u, 0x00u, 0x00u, 8);
    else if (id == "crc16-ccitt")       result = crcMsbFirst (bytes, 0x1021u, 0xffffu, 0x0000u, 16);
    else if (id == "crc16-modbus")      result = crcReflected (bytes, 0xa001u, 0xffffu, 0x0000u, 16);
    else if (id == "crc32")             result = crcReflected (bytes, 0xedb88320u, 0xffffffffu, 0xffffffffu, 32);
    else return false;

    return true;
}

/** The bytes a checksum occupies, MSB first and 7-bit safe. Empty for an unknown name. */
inline std::vector<std::uint8_t> toBytes (std::string_view name, std::span<const std::uint8_t> bytes,
                                 int offset = 0xa5)
{
    std::vector<std::uint8_t> out;
    std::uint32_t value = 0;
    if (! compute (name, bytes, value, offset))
        return out;

    out.resize (static_cast<std::size_t> (widthOf (canonicalName (name))));
    for (auto i = out.rbegin(); i != out.rend(); ++i)
    {
        *i = static_cast<std::uint8_t> (value & 0x7fu);
        value >>= 7;
    }
    return out;
}

} // namespace conspire::device::checksums
