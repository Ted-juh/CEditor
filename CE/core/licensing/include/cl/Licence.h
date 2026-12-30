// cl/Licence.h — the licence code: what it holds, how it is made, and how a program checks it.
//
// The rules this keeps, from the old licence check it replaces:
//   - It is checked offline: a signature against a public key built into the program. No
//     network, no server, no first-run handshake.
//   - `updatesUntil` decides whether newer builds are included: a build released after it
//     runs as the free edition with that code. It never stops a program running;
//     LicenceStatus::runnable() is a constant, so nothing can make it.
//   - Anything that does not verify leaves the program on the free edition, which works.
//
// THE CODE. One line of text a person pastes in (spaces and line breaks anywhere are ignored, so
// a code wrapped by a mail program still reads):
//
//   MO1.<document>.<signature>
//
// <document> is the licence as compact JSON, <signature> the RSA signature (SHA-256, PKCS #1
// v1.5) of the text "MO1.<document>", both in base64url without padding (RFC 4648, 5). The
// signature covers the document's exact bytes, so nothing has to be put in a canonical form
// first. "MO1" names the format; a later one gets a new name.
//
// THE SHORT CODE, for a shop that sends each buyer one key from a list made in advance (Payhip,
// 2026-12-29), where a key may have at most 100 characters:
//
//   M2<base64url of 71 bytes>     (97 characters)
//
// The 71 bytes are 7 of licence and a 64-byte Ed25519 signature (cl/Ed25519.h). The 7: one byte
// with the format (1) in its low four bits and the edition in its high four (0 free, 1 pro, 15 the
// sunset code), the serial number in four bytes, and in two the last day of included updates,
// counted from 2026-01-01 (0: no limit), all big-endian. The signature is of
// "M2|<productId>|" and those 7 bytes, so the product is checked without being written in the
// code; a code for another product does not verify. It carries no name: it reads as "Licence
// #000123", and the shop knows which buyer had which number.
//
// A program's public key is the RSA key, the Ed25519 key ("ED1." and 43 characters), or both
// with a ';' between them.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace cv { class Value; }

namespace cl
{

// The editions. On paper a name this build does not know reads as free, so a code from a later
// build leaves the program usable rather than locked. There are two (Michael, 2026-12-29: Core is
// gone, and Founder is Pro, in CONspire and in HoSTage). A code that says "founder" is Pro.
enum class Edition
{
    free,       // the keyboard and one plug-in
    pro
};

std::string editionName (Edition edition);
Edition editionFromName (std::string_view name);
int editionRank (Edition edition); // free 0, pro 1
inline bool hasPro (Edition edition) { return edition == Edition::pro; }

// Times are milliseconds since 1970-01-01 UTC.
std::int64_t nowMillis();
// "2027-08-27", "2027-08-27T23:59:59", with ".123" and with "Z" or "+01:00" after it. No zone
// means UTC. nullopt when the text is not such a date.
std::optional<std::int64_t> parseIsoTime (std::string_view text);
std::string isoTime (std::int64_t millis);  // "2027-08-27T23:59:59.000Z"
std::string longDate (std::int64_t millis); // "27 August 2027"

struct LicenceDocument
{
    // Which product the licence is for. "*" is kept for the sunset code.
    std::string productId;
    std::string licensee;
    std::string email;
    std::string orderId;
    Edition edition = Edition::free;
    // How many machines the purchase covers (1 to 100).
    int activations = 3;
    std::string issuedAt;     // ISO 8601
    // Updates released up to this moment are included. AFTER IT THE PROGRAM STILL RUNS.
    // Empty means no limit.
    std::string updatesUntil;
    // The vendor's published unlock: with productId "*" it licenses every product on every
    // machine for good.
    bool sunset = false;

    cv::Value toValue() const;
    static LicenceDocument fromValue (const cv::Value& value);
};

struct LicenceStatus
{
    enum class State
    {
        unlicensed,     // nothing installed, or nothing that is a code
        licensed,       // verified, and updates are included
        updatesExpired, // verified; updatesUntil has passed. STILL FULLY RUNNING.
        notIncluded,    // a genuine code, but THIS build was released after its updatesUntil:
                        // the build runs as the free edition; every earlier build is as it was
        sunsetUnlocked, // the published unlock
        wrongProduct,   // a genuine code, for another product
        tampered        // a code whose signature does not match it
    };

    State state = State::unlicensed;
    LicenceDocument document;
    std::string detail; // one sentence a person can act on

    // The edition in force: anything that did not verify is free.
    Edition edition() const;
    bool updatesIncluded() const;
    static constexpr bool runnable() { return true; }
    bool verified() const
    {
        return state == State::licensed || state == State::updatesExpired || state == State::sunsetUnlocked;
    }
};

// The code for a document, signed with the vendor's private key. Empty when the key is not one.
std::string issueCode (const LicenceDocument& document, std::string_view privateKey);

// The short code. `privateKey` is an Ed25519 private key ("ED1S." ...). `updatesUntil` is
// "YYYY-MM-DD" or empty. Empty when the key is not one or the date is outside 2026-01-02 to 2205.
struct ShortLicence
{
    Edition edition = Edition::pro;
    std::uint32_t serial = 0;
    std::string updatesUntil;
    bool sunset = false;
};
std::string issueShortCode (const ShortLicence& licence, std::string_view productId, std::string_view privateKey);

// An Ed25519 key pair in the text forms above: publicKey "ED1.<43>", privateKey "ED1S.<43>".
struct ShortKeyPair
{
    std::string publicKey;
    std::string privateKey;
};
ShortKeyPair generateShortKeyPair();
bool isShortPrivateKey (std::string_view key);

// The day this build was released, in milliseconds since 1970, or 0 when the build was not
// given one (CONSPIRE_RELEASE_DATE, an ISO date, set when a release is configured). A build
// with no date, or one that cannot be read, is included in every licence.
std::int64_t buildReleased();

// What a program concludes from a code, at the moment `now`, for a build released at `released`
// (0: not known, which counts as included). An empty expectedProductId accepts a code for any
// product.
//
// A licence includes the builds released up to its updatesUntil. A build released after that
// day reads the code as notIncluded and runs as the free edition; the builds released before
// it go on as licensed whatever the clock says, which is the promise that nothing bought is
// ever taken away. The comparison is with the build's own date and never with the clock, so
// setting the clock back changes nothing.
LicenceStatus verifyCode (std::string_view code, std::string_view publicKey,
                          std::string_view expectedProductId, std::int64_t now,
                          std::int64_t released = buildReleased());

} // namespace cl
