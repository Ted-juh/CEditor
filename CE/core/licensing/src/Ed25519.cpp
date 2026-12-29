// Ed25519 as RFC 8032 (5.1) defines it, on cl's BigInt. Points are kept in extended coordinates
// (X, Y, Z, T) with x = X/Z, y = Y/Z, x*y = T/Z (RFC 8032, 5.1.4). Speed is no concern: a program
// checks one code when it starts, and LicenceTool signs a few thousand at most.

#include "cl/Ed25519.h"
#include "cl/Sha512.h"

#include "BigInt.h"

#include <algorithm>

namespace cl::ed25519
{

namespace
{
    using detail::BigInt;

    BigInt fromHex (std::string_view hex) { return *BigInt::fromHex (hex); }

    // 2^255 - 19
    const BigInt& p()
    {
        static const BigInt value = fromHex ("7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffed");
        return value;
    }
    // the order of the base point: 2^252 + 27742317777372353535851937790883648493
    const BigInt& order()
    {
        static const BigInt value = fromHex ("1000000000000000000000000000000014def9dea2f79cd65812631a5cf5d3ed");
        return value;
    }

    BigInt mod (const BigInt& a) { return a % p(); }
    BigInt add (const BigInt& a, const BigInt& b) { return mod (a + b); }
    BigInt sub (const BigInt& a, const BigInt& b) { return mod (a + p() - mod (b)); }
    BigInt mul (const BigInt& a, const BigInt& b) { return mod (a * b); }
    BigInt inv (const BigInt& a) { return BigInt::powMod (a, p() - BigInt (2), p()); }

    // d = -121665 / 121666
    const BigInt& curveD()
    {
        static const BigInt value = mul (sub (BigInt (0), BigInt (121665)), inv (BigInt (121666)));
        return value;
    }

    // sqrt(-1) = 2^((p-1)/4)
    const BigInt& rootMinusOne()
    {
        static const BigInt value = BigInt::powMod (BigInt (2), (p() - BigInt (1)) / BigInt (4), p());
        return value;
    }

    // Little-endian, as RFC 8032 writes its numbers; BigInt reads big-endian.
    BigInt fromLittle (std::string_view bytes)
    {
        std::string big (bytes.rbegin(), bytes.rend());
        return BigInt::fromBytes (big);
    }

    std::string toLittle (const BigInt& value, std::size_t length)
    {
        auto big = *value.toBytes (length);
        std::reverse (big.begin(), big.end());
        return big;
    }

    struct Point
    {
        BigInt x, y, z, t;
    };

    Point neutral() { return { BigInt (0), BigInt (1), BigInt (1), BigInt (0) }; }

    // RFC 8032, 5.1.4: addition in extended coordinates; it doubles too.
    Point addPoints (const Point& a, const Point& b)
    {
        const auto A = mul (sub (a.y, a.x), sub (b.y, b.x));
        const auto B = mul (add (a.y, a.x), add (b.y, b.x));
        const auto C = mul (mul (a.t, add (curveD(), curveD())), b.t);
        const auto D = mul (add (a.z, a.z), b.z);
        const auto E = sub (B, A), F = sub (D, C), G = add (D, C), H = add (B, A);
        return { mul (E, F), mul (G, H), mul (F, G), mul (E, H) };
    }

    Point multiply (const BigInt& scalar, const Point& point)
    {
        auto result = neutral();
        for (auto i = scalar.bitLength(); i-- > 0;)
        {
            result = addPoints (result, result);
            if (scalar.bit (i))
                result = addPoints (result, point);
        }
        return result;
    }

    // RFC 8032, 5.1.3: x from y and the sign of x.
    std::optional<BigInt> recoverX (const BigInt& y, bool sign)
    {
        if (y >= p())
            return std::nullopt;
        const auto y2 = mul (y, y);
        const auto x2 = mul (sub (y2, BigInt (1)), inv (add (mul (curveD(), y2), BigInt (1))));
        if (x2.isZero())
        {
            if (sign)
                return std::nullopt;
            return BigInt (0);
        }
        auto x = BigInt::powMod (x2, (p() + BigInt (3)) / BigInt (8), p());
        if (! (mul (x, x) == x2))
            x = mul (x, rootMinusOne());
        if (! (mul (x, x) == x2))
            return std::nullopt;
        if (x.isOdd() != sign)
            x = p() - x;
        return x;
    }

    const Point& basePoint()
    {
        static const Point value = []
        {
            const auto y = mul (BigInt (4), inv (BigInt (5)));
            const auto x = *recoverX (y, false);
            return Point { x, y, BigInt (1), mul (x, y) };
        }();
        return value;
    }

    std::string encode (const Point& point)
    {
        const auto zInverse = inv (point.z);
        const auto x = mul (point.x, zInverse), y = mul (point.y, zInverse);
        auto bytes = toLittle (y, 32);
        if (x.isOdd())
            bytes[31] = static_cast<char> (static_cast<unsigned char> (bytes[31]) | 0x80);
        return bytes;
    }

    std::optional<Point> decode (std::string_view bytes)
    {
        if (bytes.size() != 32)
            return std::nullopt;
        std::string copy (bytes);
        const bool sign = (static_cast<unsigned char> (copy[31]) & 0x80) != 0;
        copy[31] = static_cast<char> (static_cast<unsigned char> (copy[31]) & 0x7f);
        const auto y = fromLittle (copy);
        const auto x = recoverX (y, sign);
        if (! x)
            return std::nullopt;
        return Point { *x, y, BigInt (1), mul (*x, y) };
    }

    std::string hash (std::string_view a, std::string_view b = {}, std::string_view c = {})
    {
        std::string all;
        all.reserve (a.size() + b.size() + c.size());
        all.append (a).append (b).append (c);
        const auto digest = sha512 (all);
        return std::string (digest.begin(), digest.end());
    }

    BigInt hashToScalar (std::string_view a, std::string_view b, std::string_view c)
    {
        return fromLittle (hash (a, b, c)) % order();
    }

    // RFC 8032, 5.1.5: the secret scalar from the first half of the seed's hash, and the prefix.
    BigInt secretScalar (const std::string& h)
    {
        std::string low = h.substr (0, 32);
        low[0] = static_cast<char> (static_cast<unsigned char> (low[0]) & 0xf8);
        low[31] = static_cast<char> ((static_cast<unsigned char> (low[31]) & 0x7f) | 0x40);
        return fromLittle (low);
    }
} // namespace

std::string publicKeyFor (std::string_view seed)
{
    if (seed.size() != 32)
        return {};
    return encode (multiply (secretScalar (hash (seed)), basePoint()));
}

std::optional<std::string> sign (std::string_view message, std::string_view seed)
{
    if (seed.size() != 32)
        return std::nullopt;
    const auto h = hash (seed);
    const auto a = secretScalar (h);
    const auto publicKey = encode (multiply (a, basePoint()));
    const auto r = hashToScalar (std::string_view (h).substr (32), message, {});
    const auto R = encode (multiply (r, basePoint()));
    const auto k = hashToScalar (R, publicKey, message);
    const auto s = (r + k * a) % order();
    return R + toLittle (s, 32);
}

bool verify (std::string_view message, std::string_view signature, std::string_view publicKey)
{
    if (signature.size() != 64 || publicKey.size() != 32)
        return false;
    const auto A = decode (publicKey);
    const auto R = decode (signature.substr (0, 32));
    if (! A || ! R)
        return false;
    const auto s = fromLittle (signature.substr (32));
    if (s >= order())
        return false;
    const auto k = hashToScalar (signature.substr (0, 32), publicKey, message);
    // [s]B = R + [k]A, compared in encoded form.
    return encode (multiply (s, basePoint())) == encode (addPoints (*R, multiply (k, *A)));
}

} // namespace cl::ed25519
