#include "BigInt.h"

#include <algorithm>
#include <bit>
#include <stdexcept>

namespace cl::detail
{

namespace
{
    constexpr std::uint64_t base = 1ull << 32;

    int hexDigit (char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }
}

BigInt::BigInt (std::uint64_t value)
{
    if (value != 0)
        limbs.push_back (static_cast<std::uint32_t> (value));
    if ((value >> 32) != 0)
        limbs.push_back (static_cast<std::uint32_t> (value >> 32));
}

void BigInt::trim()
{
    while (! limbs.empty() && limbs.back() == 0)
        limbs.pop_back();
}

BigInt BigInt::fromBytes (std::string_view bigEndian)
{
    BigInt out;
    out.limbs.assign ((bigEndian.size() + 3) / 4, 0);
    for (std::size_t i = 0; i < bigEndian.size(); ++i)
    {
        const auto byteIndex = bigEndian.size() - 1 - i; // i counts from the least significant
        const auto byte = static_cast<std::uint8_t> (bigEndian[byteIndex]);
        out.limbs[i / 4] |= std::uint32_t (byte) << (8 * (i % 4));
    }
    out.trim();
    return out;
}

std::optional<std::string> BigInt::toBytes (std::size_t length) const
{
    if (byteLength() > length)
        return std::nullopt;
    std::string out (length, '\0');
    for (std::size_t i = 0; i < limbs.size() * 4 && i < length; ++i)
        out[length - 1 - i] = static_cast<char> ((limbs[i / 4] >> (8 * (i % 4))) & 0xFFu);
    return out;
}

std::optional<BigInt> BigInt::fromHex (std::string_view hex)
{
    if (hex.empty())
        return std::nullopt;
    BigInt out;
    out.limbs.assign ((hex.size() + 7) / 8, 0);
    for (std::size_t i = 0; i < hex.size(); ++i)
    {
        const int d = hexDigit (hex[hex.size() - 1 - i]);
        if (d < 0)
            return std::nullopt;
        out.limbs[i / 8] |= std::uint32_t (d) << (4 * (i % 8));
    }
    out.trim();
    return out;
}

std::string BigInt::toHex() const
{
    if (limbs.empty())
        return "0";
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (std::size_t i = limbs.size(); i-- > 0;)
        for (int shift = 28; shift >= 0; shift -= 4)
            out += digits[(limbs[i] >> shift) & 0xFu];
    const auto first = out.find_first_not_of ('0');
    return out.substr (first);
}

std::size_t BigInt::bitLength() const
{
    if (limbs.empty())
        return 0;
    return limbs.size() * 32 - static_cast<std::size_t> (std::countl_zero (limbs.back()));
}

bool BigInt::bit (std::size_t index) const
{
    const auto limb = index / 32;
    return limb < limbs.size() && ((limbs[limb] >> (index % 32)) & 1u) != 0;
}

std::uint32_t BigInt::modSmall (std::uint32_t divisor) const
{
    std::uint64_t rest = 0;
    for (std::size_t i = limbs.size(); i-- > 0;)
        rest = ((rest << 32) | limbs[i]) % divisor;
    return static_cast<std::uint32_t> (rest);
}

int compare (const BigInt& a, const BigInt& b)
{
    if (a.limbs.size() != b.limbs.size())
        return a.limbs.size() < b.limbs.size() ? -1 : 1;
    for (std::size_t i = a.limbs.size(); i-- > 0;)
        if (a.limbs[i] != b.limbs[i])
            return a.limbs[i] < b.limbs[i] ? -1 : 1;
    return 0;
}

BigInt operator+ (const BigInt& a, const BigInt& b)
{
    BigInt out;
    const auto n = std::max (a.limbs.size(), b.limbs.size());
    out.limbs.resize (n + 1, 0);
    std::uint64_t carry = 0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::uint64_t sum = carry + (i < a.limbs.size() ? a.limbs[i] : 0u) + (i < b.limbs.size() ? b.limbs[i] : 0u);
        out.limbs[i] = static_cast<std::uint32_t> (sum);
        carry = sum >> 32;
    }
    out.limbs[n] = static_cast<std::uint32_t> (carry);
    out.trim();
    return out;
}

BigInt operator- (const BigInt& a, const BigInt& b)
{
    if (compare (a, b) < 0)
        throw std::logic_error ("BigInt subtraction below zero");
    BigInt out;
    out.limbs.resize (a.limbs.size(), 0);
    std::int64_t borrow = 0;
    for (std::size_t i = 0; i < a.limbs.size(); ++i)
    {
        std::int64_t d = std::int64_t (a.limbs[i]) - borrow - (i < b.limbs.size() ? std::int64_t (b.limbs[i]) : 0);
        borrow = d < 0 ? 1 : 0;
        if (d < 0)
            d += std::int64_t (base);
        out.limbs[i] = static_cast<std::uint32_t> (d);
    }
    out.trim();
    return out;
}

BigInt operator* (const BigInt& a, const BigInt& b)
{
    BigInt out;
    if (a.isZero() || b.isZero())
        return out;
    out.limbs.assign (a.limbs.size() + b.limbs.size(), 0);
    for (std::size_t i = 0; i < a.limbs.size(); ++i)
    {
        std::uint64_t carry = 0;
        const std::uint64_t ai = a.limbs[i];
        for (std::size_t j = 0; j < b.limbs.size(); ++j)
        {
            // at most (2^32-1)^2 + 2 (2^32-1) = 2^64 - 1: it fits
            const std::uint64_t t = ai * b.limbs[j] + out.limbs[i + j] + carry;
            out.limbs[i + j] = static_cast<std::uint32_t> (t);
            carry = t >> 32;
        }
        out.limbs[i + b.limbs.size()] = static_cast<std::uint32_t> (carry);
    }
    out.trim();
    return out;
}

void BigInt::divide (const BigInt& u, const BigInt& v, BigInt* quotient, BigInt* remainder)
{
    if (v.isZero())
        throw std::domain_error ("BigInt division by zero");

    if (compare (u, v) < 0)
    {
        if (quotient != nullptr) *quotient = BigInt();
        if (remainder != nullptr) *remainder = u;
        return;
    }

    const auto n = v.limbs.size();
    const auto m = u.limbs.size() - n;

    if (n == 1)
    {
        BigInt q;
        q.limbs.assign (u.limbs.size(), 0);
        std::uint64_t rest = 0;
        const std::uint64_t d = v.limbs[0];
        for (std::size_t i = u.limbs.size(); i-- > 0;)
        {
            const std::uint64_t cur = (rest << 32) | u.limbs[i];
            q.limbs[i] = static_cast<std::uint32_t> (cur / d);
            rest = cur % d;
        }
        q.trim();
        if (quotient != nullptr) *quotient = std::move (q);
        if (remainder != nullptr) *remainder = BigInt (rest);
        return;
    }

    // D1: shift both so that the divisor's top limb has its top bit set.
    const int s = std::countl_zero (v.limbs.back());
    std::vector<std::uint32_t> vn (n), un (u.limbs.size() + 1);
    for (std::size_t i = n - 1; i > 0; --i)
        vn[i] = (v.limbs[i] << s) | (s == 0 ? 0u : static_cast<std::uint32_t> (std::uint64_t (v.limbs[i - 1]) >> (32 - s)));
    vn[0] = v.limbs[0] << s;
    un[u.limbs.size()] = s == 0 ? 0u : static_cast<std::uint32_t> (std::uint64_t (u.limbs.back()) >> (32 - s));
    for (std::size_t i = u.limbs.size() - 1; i > 0; --i)
        un[i] = (u.limbs[i] << s) | (s == 0 ? 0u : static_cast<std::uint32_t> (std::uint64_t (u.limbs[i - 1]) >> (32 - s)));
    un[0] = u.limbs[0] << s;

    BigInt q;
    q.limbs.assign (m + 1, 0);

    for (std::size_t j = m + 1; j-- > 0;)
    {
        // D3: estimate this digit of the quotient from the top two limbs, then correct it.
        const std::uint64_t top = (std::uint64_t (un[j + n]) << 32) | un[j + n - 1];
        std::uint64_t qhat = top / vn[n - 1];
        std::uint64_t rhat = top % vn[n - 1];
        while (qhat >= base || qhat * vn[n - 2] > ((rhat << 32) | un[j + n - 2]))
        {
            --qhat;
            rhat += vn[n - 1];
            if (rhat >= base)
                break;
        }

        // D4: multiply and subtract.
        std::int64_t k = 0;
        std::int64_t t = 0;
        for (std::size_t i = 0; i < n; ++i)
        {
            const std::uint64_t p = qhat * vn[i];
            t = std::int64_t (un[i + j]) - k - std::int64_t (p & 0xFFFFFFFFu);
            un[i + j] = static_cast<std::uint32_t> (t);
            k = std::int64_t (p >> 32) - (t >> 32);
        }
        t = std::int64_t (un[j + n]) - k;
        un[j + n] = static_cast<std::uint32_t> (t);

        // D5 and D6: the estimate was one too big; add the divisor back.
        if (t < 0)
        {
            --qhat;
            std::uint64_t carry = 0;
            for (std::size_t i = 0; i < n; ++i)
            {
                const std::uint64_t sum = std::uint64_t (un[i + j]) + vn[i] + carry;
                un[i + j] = static_cast<std::uint32_t> (sum);
                carry = sum >> 32;
            }
            un[j + n] = static_cast<std::uint32_t> (std::uint64_t (un[j + n]) + carry);
        }
        q.limbs[j] = static_cast<std::uint32_t> (qhat);
    }

    q.trim();
    if (quotient != nullptr)
        *quotient = std::move (q);

    if (remainder != nullptr)
    {
        // D8: shift the remainder back.
        BigInt r;
        r.limbs.resize (n);
        for (std::size_t i = 0; i + 1 < n; ++i)
            r.limbs[i] = (un[i] >> s) | (s == 0 ? 0u : static_cast<std::uint32_t> (std::uint64_t (un[i + 1]) << (32 - s)));
        r.limbs[n - 1] = un[n - 1] >> s;
        r.trim();
        *remainder = std::move (r);
    }
}

BigInt operator/ (const BigInt& a, const BigInt& b)
{
    BigInt q;
    BigInt::divide (a, b, &q, nullptr);
    return q;
}

BigInt operator% (const BigInt& a, const BigInt& b)
{
    BigInt r;
    BigInt::divide (a, b, nullptr, &r);
    return r;
}

BigInt BigInt::powMod (const BigInt& b, const BigInt& exponent, const BigInt& modulus)
{
    BigInt result (1);
    result = result % modulus;
    const auto x = b % modulus;
    for (std::size_t i = exponent.bitLength(); i-- > 0;)
    {
        result = (result * result) % modulus;
        if (exponent.bit (i))
            result = (result * x) % modulus;
    }
    return result;
}

BigInt BigInt::gcd (BigInt a, BigInt b)
{
    while (! b.isZero())
    {
        auto r = a % b;
        a = std::move (b);
        b = std::move (r);
    }
    return a;
}

std::optional<BigInt> BigInt::inverseMod (const BigInt& a, const BigInt& m)
{
    // Extended Euclid, keeping the coefficient of a reduced modulo m so it never goes below zero:
    // at every step t * a = r (mod m).
    BigInt r0 = m, r1 = a % m;
    BigInt t0, t1 (1);
    while (! r1.isZero())
    {
        BigInt q, r;
        divide (r0, r1, &q, &r);
        r0 = std::move (r1);
        r1 = std::move (r);

        const auto qt = (q * t1) % m;
        auto t = t0 >= qt ? t0 - qt : (t0 + m) - qt;
        t0 = std::move (t1);
        t1 = std::move (t);
    }
    if (! (r0 == BigInt (1)))
        return std::nullopt;
    return t0 % m;
}

} // namespace cl::detail
