#include "cl/Rsa.h"
#include "cl/Sha256.h"
#include "BigInt.h"

#include <cstdio>
#include <stdexcept>

#if defined (_WIN32)
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
 #include <bcrypt.h>
#endif

namespace cl
{

using detail::BigInt;

namespace
{
    const BigInt publicExponent (65537);

    // RFC 8017, 9.2, note 1: what goes in front of a SHA-256 hash, saying which hash it is.
    constexpr unsigned char sha256Prefix[] = { 0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01,
                                               0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20 };

    struct ParsedKey
    {
        BigInt exponent, modulus;
    };

    std::optional<ParsedKey> parseKey (std::string_view text)
    {
        while (! text.empty() && (text.front() == ' ' || text.front() == '\n' || text.front() == '\r' || text.front() == '\t'))
            text.remove_prefix (1);
        while (! text.empty() && (text.back() == ' ' || text.back() == '\n' || text.back() == '\r' || text.back() == '\t'))
            text.remove_suffix (1);

        const auto comma = text.find (',');
        if (comma == std::string_view::npos)
            return std::nullopt;
        auto exponent = BigInt::fromHex (text.substr (0, comma));
        auto modulus = BigInt::fromHex (text.substr (comma + 1));
        if (! exponent || ! modulus || exponent->isZero() || modulus->bitLength() < 512 || ! modulus->isOdd())
            return std::nullopt;
        return ParsedKey { std::move (*exponent), std::move (*modulus) };
    }

    // EMSA-PKCS1-v1_5 (RFC 8017, 9.2): 00 01 FF..FF 00, the hash's name, the hash.
    std::optional<std::string> encode (std::string_view message, std::size_t length)
    {
        const auto hash = sha256 (message);
        const std::size_t tLength = sizeof (sha256Prefix) + hash.size();
        if (length < tLength + 11)
            return std::nullopt;

        std::string out;
        out.reserve (length);
        out += '\x00';
        out += '\x01';
        out.append (length - tLength - 3, '\xff');
        out += '\x00';
        out.append (reinterpret_cast<const char*> (sha256Prefix), sizeof (sha256Prefix));
        out.append (reinterpret_cast<const char*> (hash.data()), hash.size());
        return out;
    }

    BigInt randomBelow (const BigInt& limit) // 0 <= x < limit
    {
        std::string bytes (limit.byteLength() + 8, '\0');
        randomBytes (bytes.data(), bytes.size());
        return BigInt::fromBytes (bytes) % limit;
    }

    constexpr std::uint32_t smallPrimes[] = {
        3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97,
        101, 103, 107, 109, 113, 127, 131, 137, 139, 149, 151, 157, 163, 167, 173, 179, 181, 191, 193,
        197, 199, 211, 223, 227, 229, 233, 239, 241, 251, 257, 263, 269, 271, 277, 281, 283, 293, 307,
        311, 313, 317, 331, 337, 347, 349, 353, 359, 367, 373, 379, 383, 389, 397, 401, 409, 419, 421,
        431, 433, 439, 443, 449, 457, 461, 463, 467, 479, 487, 491, 499, 503, 509, 521, 523, 541, 547,
        557, 563, 569, 571, 577, 587, 593, 599, 601, 607, 613, 617, 619, 631, 641, 643, 647, 653, 659,
        661, 673, 677, 683, 691, 701, 709, 719, 727, 733, 739, 743, 751, 757, 761, 769, 773, 787, 797,
        809, 811, 821, 823, 827, 829, 839, 853, 857, 859, 863, 877, 881, 883, 887, 907, 911, 919, 929,
        937, 941, 947, 953, 967, 971, 977, 983, 991, 997,
    };

    // Miller-Rabin with random bases. 40 rounds leave a chance below 2^-80 of a composite passing.
    bool probablyPrime (const BigInt& n)
    {
        for (auto p : smallPrimes)
            if (n.modSmall (p) == 0)
                return false;

        const BigInt one (1), two (2);
        const auto nMinusOne = n - one;
        auto d = nMinusOne;
        int r = 0;
        while (! d.isOdd())
        {
            d = d / two;
            ++r;
        }

        for (int round = 0; round < 40; ++round)
        {
            const auto a = randomBelow (n - BigInt (3)) + two; // 2 .. n-2
            auto x = BigInt::powMod (a, d, n);
            if (x == one || x == nMinusOne)
                continue;
            bool composite = true;
            for (int i = 1; i < r; ++i)
            {
                x = (x * x) % n;
                if (x == nMinusOne)
                {
                    composite = false;
                    break;
                }
            }
            if (composite)
                return false;
        }
        return true;
    }

    // A prime of exactly `bits` bits, with its top two bits set so that two of them multiply to
    // a number of exactly twice as many bits.
    BigInt randomPrime (std::size_t bits)
    {
        const auto byteCount = (bits + 7) / 8;
        const auto extra = byteCount * 8 - bits; // bits of the first byte that are not used
        for (;;)
        {
            std::string bytes (byteCount, '\0');
            randomBytes (bytes.data(), bytes.size());
            auto first = static_cast<unsigned char> (bytes[0]);
            first = static_cast<unsigned char> (first & (0xFFu >> extra));
            first = static_cast<unsigned char> (first | (0xC0u >> extra));
            bytes[0] = static_cast<char> (first);
            bytes.back() = static_cast<char> (bytes.back() | 1);
            auto candidate = BigInt::fromBytes (bytes);
            if (probablyPrime (candidate))
                return candidate;
        }
    }
}

void randomBytes (void* destination, std::size_t count)
{
#if defined (_WIN32)
    if (! BCRYPT_SUCCESS (BCryptGenRandom (nullptr, static_cast<PUCHAR> (destination), static_cast<ULONG> (count),
                                           BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
        throw std::runtime_error ("The system's random source could not be read");
#else
    auto* file = std::fopen ("/dev/urandom", "rb");
    if (file == nullptr)
        throw std::runtime_error ("The system's random source could not be opened");
    const auto read = std::fread (destination, 1, count, file);
    std::fclose (file);
    if (read != count)
        throw std::runtime_error ("The system's random source could not be read");
#endif
}

KeyPair generateKeyPair (int bits)
{
    if (bits < 1024 || bits > 8192)
        throw std::invalid_argument ("A key must have between 1024 and 8192 bits");

    const auto pBits = static_cast<std::size_t> (bits / 2);
    const auto qBits = static_cast<std::size_t> (bits) - pBits;
    const BigInt one (1);

    for (;;)
    {
        const auto p = randomPrime (pBits);
        const auto q = randomPrime (qBits);
        if (p == q)
            continue;
        const auto phi = (p - one) * (q - one);
        const auto d = BigInt::inverseMod (publicExponent, phi);
        if (! d)
            continue; // e shares a factor with p-1 or q-1
        const auto n = p * q;
        if (n.bitLength() != static_cast<std::size_t> (bits))
            continue;
        return { publicExponent.toHex() + "," + n.toHex(), d->toHex() + "," + n.toHex() };
    }
}

std::optional<std::string> sign (std::string_view message, std::string_view privateKey)
{
    const auto key = parseKey (privateKey);
    if (! key)
        return std::nullopt;
    const auto length = key->modulus.byteLength();
    const auto encoded = encode (message, length);
    if (! encoded)
        return std::nullopt;
    const auto s = BigInt::powMod (BigInt::fromBytes (*encoded), key->exponent, key->modulus);
    return s.toBytes (length);
}

bool verify (std::string_view message, std::string_view signature, std::string_view publicKey)
{
    const auto key = parseKey (publicKey);
    if (! key)
        return false;
    const auto length = key->modulus.byteLength();
    if (signature.size() != length)
        return false;
    const auto s = BigInt::fromBytes (signature);
    if (s >= key->modulus)
        return false;
    const auto recovered = BigInt::powMod (s, key->exponent, key->modulus).toBytes (length);
    const auto expected = encode (message, length);
    return recovered && expected && *recovered == *expected;
}

bool isKey (std::string_view key)
{
    return parseKey (key).has_value();
}

} // namespace cl
