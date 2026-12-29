// cl/Licence.h — the licence code: what it holds, how it is made, and how a program checks it.
//
// The rules this keeps, from the old licence check it replaces:
//   - It is checked offline: a signature against a public key built into the program. No
//     network, no server, no first-run handshake.
//   - `updatesUntil` decides whether newer builds are included. It never stops the program
//     running; LicenceStatus::runnable() is a constant, so nothing can make it.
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

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace cv { class Value; }

namespace cl
{

// The editions. On paper a name this build does not know reads as free, so a code from a later
// build leaves the program usable rather than locked. There is no middle edition (Michael,
// 2026-12-29: Core is gone, in CONspire and in HoSTage).
enum class Edition
{
    free,       // the keyboard and one plug-in
    founder,    // early access: everything Pro has, under another name
    pro
};

std::string editionName (Edition edition);
Edition editionFromName (std::string_view name);
int editionRank (Edition edition); // free 0, founder and pro 1
// Whether an edition has what Pro has: Pro itself, and Founder.
inline bool hasPro (Edition edition) { return editionRank (edition) >= 1; }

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

// What a program concludes from a code, at the moment `now`. An empty expectedProductId accepts
// a code for any product.
LicenceStatus verifyCode (std::string_view code, std::string_view publicKey,
                          std::string_view expectedProductId, std::int64_t now);

} // namespace cl
