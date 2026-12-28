// BigInt — whole numbers of any size that are zero or more, for RSA and nothing else.
//
// Only what signing, checking and making a key need: add, subtract, multiply, divide with
// remainder, powers modulo a number, the greatest common divisor and the inverse modulo a number.
// Limbs are 32 bits, least significant first, with no zero limbs at the top (zero has none).
// Division is Knuth's algorithm D (The Art of Computer Programming, vol. 2, 4.3.1).
//
// Not constant-time: a signature made on a shared machine could leak the private exponent
// through timing. The private key lives only on the machine that issues codes.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cl::detail
{

class BigInt
{
public:
    BigInt() = default;
    explicit BigInt (std::uint64_t value);

    // Big-endian bytes, as RSA writes its numbers.
    static BigInt fromBytes (std::string_view bigEndian);
    // Exactly `length` big-endian bytes, zeros in front; nullopt when the number needs more.
    std::optional<std::string> toBytes (std::size_t length) const;

    static std::optional<BigInt> fromHex (std::string_view hex);
    std::string toHex() const; // lower case, "0" for zero

    bool isZero() const { return limbs.empty(); }
    bool isOdd() const  { return ! limbs.empty() && (limbs[0] & 1u) != 0; }
    std::size_t bitLength() const;
    std::size_t byteLength() const { return (bitLength() + 7) / 8; }
    bool bit (std::size_t index) const;

    // The remainder of dividing by a small number.
    std::uint32_t modSmall (std::uint32_t divisor) const;

    friend int compare (const BigInt& a, const BigInt& b);
    friend bool operator== (const BigInt& a, const BigInt& b) { return a.limbs == b.limbs; }
    friend bool operator<  (const BigInt& a, const BigInt& b) { return compare (a, b) < 0; }
    friend bool operator>= (const BigInt& a, const BigInt& b) { return compare (a, b) >= 0; }

    friend BigInt operator+ (const BigInt& a, const BigInt& b);
    friend BigInt operator- (const BigInt& a, const BigInt& b); // a must be >= b
    friend BigInt operator* (const BigInt& a, const BigInt& b);

    // quotient and remainder; divisor must not be zero
    static void divide (const BigInt& dividend, const BigInt& divisor, BigInt* quotient, BigInt* remainder);
    friend BigInt operator/ (const BigInt& a, const BigInt& b);
    friend BigInt operator% (const BigInt& a, const BigInt& b);

    static BigInt powMod (const BigInt& base, const BigInt& exponent, const BigInt& modulus);
    static BigInt gcd (BigInt a, BigInt b);
    // x with (a * x) % m == 1, or nullopt when a and m share a factor.
    static std::optional<BigInt> inverseMod (const BigInt& a, const BigInt& m);

private:
    void trim();
    std::vector<std::uint32_t> limbs;
};

} // namespace cl::detail
