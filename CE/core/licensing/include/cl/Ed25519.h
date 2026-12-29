// cl/Ed25519.h — Ed25519 signatures (RFC 8032, 5.1), written here on cl's own big numbers and
// SHA-512, with no library under it.
//
// Why a second kind of signature beside RSA: a shop that hands out a list of keys made in advance
// (Payhip, 2026-12-29) takes keys of at most 100 characters. An RSA signature alone is 342. An
// Ed25519 signature is 64 bytes, so a whole licence fits in under 100 (cl/Licence.h, "M2").
//
// Not constant-time, like BigInt under it: sign only on the machine that issues codes.

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace cl::ed25519
{

// A private key is a 32-byte seed; the public key is 32 bytes; a signature is 64. All raw bytes.
std::string publicKeyFor (std::string_view seed);
std::optional<std::string> sign (std::string_view message, std::string_view seed);
bool verify (std::string_view message, std::string_view signature, std::string_view publicKey);

} // namespace cl::ed25519
