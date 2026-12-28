// cl/Rsa.h — RSA signatures with SHA-256 and PKCS #1 v1.5 padding (RFC 8017, 8.2 and 9.2),
// written here, with no library under it.
//
// Keys are text, so a build can carry the public one as a string:
//   public key   "<e>,<n>"   the public exponent and the modulus, in hex
//   private key  "<d>,<n>"   the private exponent and the modulus, in hex
// The public exponent is always 65537.

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace cl
{

struct KeyPair
{
    std::string publicKey;
    std::string privateKey;
};

// A new key pair whose modulus has exactly `bits` bits (1024 to 8192; 2048 is the size to ship).
// Takes its randomness from the operating system. Throws std::runtime_error when it cannot get any.
KeyPair generateKeyPair (int bits);

// The signature of `message`: as many bytes as the modulus has. nullopt when the key is not one.
std::optional<std::string> sign (std::string_view message, std::string_view privateKey);

// True only when `signature` is the signature of `message` under `publicKey`.
bool verify (std::string_view message, std::string_view signature, std::string_view publicKey);

// Whether the text has the shape of a key ("<hex>,<hex>" with a modulus of 512 bits or more).
bool isKey (std::string_view key);

// Fills `count` bytes from the operating system's random source. Throws std::runtime_error.
void randomBytes (void* destination, std::size_t count);

} // namespace cl
