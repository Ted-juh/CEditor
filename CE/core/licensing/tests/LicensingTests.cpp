// LicensingTests — that it works: a code the tool's functions make is accepted, a changed code is
// refused, and a code for one edition unlocks that edition and no more.

#include "cl/LicenceStore.h"
#include "cl/Rsa.h"
#include "cl/Sha256.h"
#include "cl/Sha512.h"
#include "cl/Ed25519.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>

namespace
{
int failures = 0;

std::string unhex (std::string_view hex)
{
    std::string bytes;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2)
        bytes += static_cast<char> (std::stoi (std::string (hex.substr (i, 2)), nullptr, 16));
    return bytes;
}

std::string toHex (std::string_view bytes)
{
    static const char* digits = "0123456789abcdef";
    std::string text;
    for (unsigned char c : bytes)
        text += { digits[c >> 4], digits[c & 15] };
    return text;
}

void check (bool condition, const std::string& label)
{
    std::cout << (condition ? "  PASS  " : "  FAIL  ") << label << std::endl;
    if (! condition)
        ++failures;
}

cl::LicenceDocument sample (cl::Edition edition)
{
    cl::LicenceDocument d;
    d.productId = "com.example.hostage";
    d.licensee = "A Customer";
    d.email = "customer@example.com";
    d.orderId = "ORD-1";
    d.edition = edition;
    d.issuedAt = "2026-12-28T00:00:00.000Z";
    d.updatesUntil = "2027-12-31T23:59:59.000Z";
    return d;
}
} // namespace

int main()
{
    using cl::Edition;
    using cl::Feature;
    using State = cl::LicenceStatus::State;

    // SHA-256 against FIPS 180-4's own examples.
    check (cl::sha256Hex ("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of \"abc\"");
    check (cl::sha256Hex ("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")
               == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "SHA-256 of the two-block example");

    const auto started = std::chrono::steady_clock::now();
    const auto keys = cl::generateKeyPair (2048);
    const auto other = cl::generateKeyPair (1024);
    const auto seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - started).count();
    std::cout << "  (two key pairs in " << seconds << " s)" << std::endl;

    const auto now = *cl::parseIsoTime ("2027-06-01");
    const auto later = *cl::parseIsoTime ("2028-06-01");
    // The checks that are not about a build's release day say the build has none (released 0),
    // so they read the same in a build that was given a release date.

    // A pro code is accepted, and unlocks everything.
    const auto code = cl::issueCode (sample (Edition::pro), keys.privateKey);
    std::cout << "  code: " << code.substr (0, 60) << "... (" << code.size() << " characters)" << std::endl;
    const auto status = cl::verifyCode (code, keys.publicKey, "com.example.hostage", now, 0);
    check (status.state == State::licensed && status.edition() == Edition::pro, "a code the tool makes is accepted");
    const auto proEntitlements = cl::entitlementsFor (status.edition());
    check (proEntitlements.maxLoadedParts > 1 && proEntitlements.allows (Feature::patternEngine)
               && proEntitlements.allows (Feature::scenesAndSetlists),
           "pro: more than one plug-in, and the Pro features");

    // Spaces and line breaks in a pasted code do not matter.
    check (cl::verifyCode (code.substr (0, 40) + "\n  " + code.substr (40) + "\n", keys.publicKey, "com.example.hostage", now, 0).verified(),
           "a code wrapped over lines still reads");

    // A changed code is refused: a free document's edition turned into "pro", one letter of
    // the signature, and a code signed with another key.
    {
        auto document = sample (Edition::free);
        const auto genuine = cl::issueCode (document, keys.privateKey);
        document.edition = Edition::pro;
        const auto forged = cl::issueCode (document, keys.privateKey);
        // the pro document with the free one's signature
        const auto spliced = forged.substr (0, forged.rfind ('.')) + genuine.substr (genuine.rfind ('.'));
        const auto s = cl::verifyCode (spliced, keys.publicKey, "com.example.hostage", now, 0);
        check (s.state == State::tampered && s.edition() == Edition::free, "an edited document is refused");

        auto flipped = code;
        auto& c = flipped[flipped.size() - 5];
        c = c == 'A' ? 'B' : 'A';
        check (cl::verifyCode (flipped, keys.publicKey, "com.example.hostage", now, 0).state == State::tampered,
               "one changed letter of the signature is refused");

        const auto otherCode = cl::issueCode (sample (Edition::pro), other.privateKey);
        check (cl::verifyCode (otherCode, keys.publicKey, "com.example.hostage", now, 0).state == State::tampered,
               "a code signed with another key is refused");
        check (! cl::verifyCode ("hello", keys.publicKey, "com.example.hostage", now, 0).verified(), "text that is not a code is refused");
        check (cl::verifyCode (code, keys.publicKey, "com.example.other", now, 0).state == State::wrongProduct,
               "a code for another product is refused");
    }

    // Each edition unlocks only itself.
    {
        const auto free = cl::entitlementsFor (cl::verifyCode (cl::issueCode (sample (Edition::free), keys.privateKey), keys.publicKey,
                                                               "com.example.hostage", now, 0).edition());
        check (free.edition == Edition::free && free.maxLoadedParts == 1 && ! free.allows (Feature::advancedRouting),
               "free: one plug-in");

        const auto pro = cl::entitlementsFor (cl::verifyCode (cl::issueCode (sample (Edition::pro), keys.privateKey), keys.publicKey,
                                                              "com.example.hostage", now, 0).edition());
        check (pro.edition == Edition::pro && pro.maxLoadedParts > 1 && pro.allows (Feature::patternEngine)
                   && pro.allows (Feature::scenesAndSetlists) && pro.allows (Feature::advancedRouting)
                   && pro.allows (Feature::advancedScripting),
               "pro: everything");

        check (cl::editionFromName ("founder") == Edition::pro, "a founder code is pro");
        check (cl::editionFromName ("core") == Edition::free, "there is no core edition");
    }

    // After updatesUntil the code still works; only updates stop being included.
    {
        const auto s = cl::verifyCode (code, keys.publicKey, "com.example.hostage", later, 0);
        check (s.state == State::updatesExpired && s.edition() == Edition::pro && ! s.updatesIncluded()
                   && cl::LicenceStatus::runnable(),
               "updates lapsed: still pro, still runs");
    }

    // The date binds a build, not the clock: a build released after updatesUntil runs as the
    // free edition with this code, and a build released before it stays pro however late it is.
    {
        const auto before = *cl::parseIsoTime ("2027-06-01"), after = *cl::parseIsoTime ("2028-01-15");
        const auto newer = cl::verifyCode (code, keys.publicKey, "com.example.hostage", now, after);
        check (newer.state == State::notIncluded && newer.edition() == Edition::free && ! newer.verified()
                   && cl::LicenceStatus::runnable(),
               "a build released after the update date is free with this code, and still runs");
        check (cl::verifyCode (code, keys.publicKey, "com.example.hostage", later, before).edition() == Edition::pro,
               "a build released before the update date stays pro long after it");
        check (cl::verifyCode (code, keys.publicKey, "com.example.hostage", now, 0).state == State::licensed,
               "a build with no release date is included");
        auto open = sample (Edition::pro);
        open.updatesUntil.clear();
        check (cl::verifyCode (cl::issueCode (open, keys.privateKey), keys.publicKey, "com.example.hostage", now, after).state
                   == State::licensed,
               "a licence with no update date includes every build");
    }

    // The short codes a shop's key list holds (Payhip, 2026-12-29): SHA-512 and Ed25519 against
    // FIPS 180-4's and RFC 8032's own examples, then the code itself.
    {
        const auto d = cl::sha512 ("abc");
        check (toHex (std::string (d.begin(), d.end()))
                   == "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
                      "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f", "SHA-512 of \"abc\"");

        struct Vector { const char* seed; const char* publicKey; const char* message; const char* signature; };
        const Vector vectors[] = {
            { "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
              "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
              "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b" },
            { "4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
              "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
              "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00" },
        };
        int n = 0;
        for (const auto& v : vectors)
        {
            ++n;
            const auto seed = unhex (v.seed), message = unhex (v.message);
            const auto signature = cl::ed25519::sign (message, seed);
            check (toHex (cl::ed25519::publicKeyFor (seed)) == v.publicKey, "Ed25519 RFC 8032 test " + std::to_string (n) + ": public key");
            check (signature && toHex (*signature) == v.signature, "Ed25519 RFC 8032 test " + std::to_string (n) + ": signature");
            check (signature && cl::ed25519::verify (message, *signature, unhex (v.publicKey))
                       && ! cl::ed25519::verify (message + "x", *signature, unhex (v.publicKey)),
                   "Ed25519 RFC 8032 test " + std::to_string (n) + ": checks, and refuses another message");
        }

        const auto pair = cl::generateShortKeyPair();
        cl::ShortLicence licence;
        licence.serial = 123;
        licence.updatesUntil = "2027-12-31";
        const auto code = cl::issueShortCode (licence, "com.example.hostage", pair.privateKey);
        check (! code.empty() && code.size() <= 100, "short code: " + std::to_string (code.size()) + " characters, at most 100");
        const auto now = cl::nowMillis();
        const auto status = cl::verifyCode (code, pair.publicKey, "com.example.hostage", now, 0);
        check (status.verified() && status.edition() == Edition::pro && status.document.orderId == "#000123",
               "short code: verifies as Pro, numbered #000123");
        check (! cl::verifyCode (code, pair.publicKey, "com.example.conspire", now, 0).verified(),
               "short code: does not verify for another product");
        auto changed = code;
        changed[5] = changed[5] == 'A' ? 'B' : 'A';
        check (cl::verifyCode (changed, pair.publicKey, "com.example.hostage", now, 0).state == State::tampered,
               "short code: a changed code is refused");
        check (cl::verifyCode (code, keys.publicKey + ";" + pair.publicKey, "com.example.hostage", now, 0).verified()
                   && cl::verifyCode (cl::issueCode (sample (Edition::pro), keys.privateKey), keys.publicKey + ";" + pair.publicKey,
                                      "com.example.hostage", now, 0).verified(),
               "a key of both kinds checks both kinds of code");
        check (! cl::verifyCode (code, keys.publicKey, "com.example.hostage", now, 0).verified(),
               "short code: refused by a build with only the RSA key");
        check (cl::verifyCode (code, pair.publicKey, "com.example.hostage", *cl::parseIsoTime ("2028-06-01"), 0).state
                   == State::updatesExpired,
               "short code: after its last update day it still runs, without later updates");
    }

    // The store: a good code is installed and activated here, a forged one does not replace it.
    {
        const auto folder = std::filesystem::temp_directory_path() / "cl-licensing-tests";
        std::filesystem::remove_all (folder);
        cl::LicenceStore store (folder, keys.publicKey, "com.example.hostage", 0);
        check (store.entitlements().edition == Edition::free, "store: free with nothing installed");
        check (store.install (code, now).message.empty() && store.entitlements().edition == Edition::pro && store.activatedHere(),
               "store: a good code installs and activates this machine");
        check (store.install ("MO1.e30.AAAA", now).failed() && store.entitlements().edition == Edition::pro,
               "store: a bad code is refused and the good one stays");
        cl::LicenceStore reopened (folder, keys.publicKey, "com.example.hostage", 0);
        check (reopened.status().verified() && reopened.seatsUsed() == 1, "store: read back from disk");

        // A build released after the update date finds the same code: free, but the licence is
        // still shown as whose it is, with the seats bought and the machine the older build recorded.
        const auto after = *cl::parseIsoTime ("2028-01-15");
        cl::LicenceStore newer (folder, keys.publicKey, "com.example.hostage", after);
        check (newer.status().state == State::notIncluded && newer.entitlements().edition == Edition::free
                   && newer.status().document.licensee == "A Customer" && newer.seatsAllowed() == 3 && newer.seatsUsed() == 1,
               "store: a newer build reads the code as not included, and still counts its seats");
        const auto why = newer.activateHere (now);
        check (why == newer.status().detail && ! why.empty() && newer.seatsUsed() == 1,
               "store: a build the licence does not include takes no seat, and says why");
        check (newer.install (code, now).kept && newer.install (code, now).message == newer.status().detail && newer.seatsUsed() == 1,
               "store: the same code pasted again keeps the older build's seat record");
        std::filesystem::remove_all (folder);

        // Pasted into the newer build first, the code is kept all the same, so the older build
        // finds it; a forged one still is not.
        cl::LicenceStore fresh (folder, keys.publicKey, "com.example.hostage", after);
        const auto notice = fresh.install (code, now);
        check (notice.kept && ! notice.failed() && ! notice.message.empty() && fresh.status().state == State::notIncluded && std::filesystem::exists (fresh.licenceFile())
                   && fresh.entitlements().edition == Edition::free && fresh.seatsUsed() == 0,
               "store: a newer build keeps a genuine code it does not include, and says it runs free");
        const auto forged = fresh.install ("MO1.e30.AAAA", now);
        check (forged.failed() && ! forged.kept && fresh.status().state == State::notIncluded,
               "store: a bad code does not replace it there either, and is an error though the kept one is not");
        cl::LicenceStore older (folder, keys.publicKey, "com.example.hostage", 0);
        check (older.status().state == State::licensed && older.entitlements().edition == Edition::pro,
               "store: an included build finds the code the newer one kept");
        std::filesystem::remove_all (folder);

        // A code this build is too new for does not push out a different one that works here.
        auto lasting = sample (Edition::pro);
        lasting.updatesUntil = "2030-01-01";
        lasting.orderId = "#000777";
        const auto lastingCode = cl::issueCode (lasting, keys.privateKey);
        cl::LicenceStore holder (folder, keys.publicKey, "com.example.hostage", after);
        check (holder.install (lastingCode, now).message.empty() && holder.status().verified() && holder.seatsUsed() == 1,
               "store: a licence that includes the newer build installs there");
        const auto tooOld = holder.install (code, now);
        cl::LicenceStore again (folder, keys.publicKey, "com.example.hostage", after);
        check (tooOld.failed() && holder.status().verified() && holder.status().document.orderId == "#000777"
                   && holder.seatsUsed() == 1 && again.status().document.orderId == "#000777" && again.seatsUsed() == 1,
               "store: a too-old code is refused over a working licence, which stays with its seats");
        std::filesystem::remove_all (folder);
    }

    std::cout << (failures == 0 ? "All passed" : std::to_string (failures) + " failed") << std::endl;
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
