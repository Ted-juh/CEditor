// LicensingTests — that it works: a code the tool's functions make is accepted, a changed code is
// refused, and a code for one edition unlocks that edition and no more.

#include "cl/LicenceStore.h"
#include "cl/Rsa.h"
#include "cl/Sha256.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>

namespace
{
int failures = 0;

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

    // A founder code is accepted, and founder is what it unlocks: everything Pro has.
    const auto code = cl::issueCode (sample (Edition::founder), keys.privateKey);
    std::cout << "  code: " << code.substr (0, 60) << "... (" << code.size() << " characters)" << std::endl;
    const auto status = cl::verifyCode (code, keys.publicKey, "com.example.hostage", now);
    check (status.state == State::licensed && status.edition() == Edition::founder, "a code the tool makes is accepted");
    const auto founderEntitlements = cl::entitlementsFor (status.edition());
    check (founderEntitlements.maxLoadedParts > 1 && founderEntitlements.allows (Feature::patternEngine)
               && founderEntitlements.allows (Feature::scenesAndSetlists),
           "founder: more than one plug-in, and the Pro features");

    // Spaces and line breaks in a pasted code do not matter.
    check (cl::verifyCode (code.substr (0, 40) + "\n  " + code.substr (40) + "\n", keys.publicKey, "com.example.hostage", now).verified(),
           "a code wrapped over lines still reads");

    // A changed code is refused: the edition in the document turned into "pro", one letter of
    // the signature, and a code signed with another key.
    {
        auto document = sample (Edition::founder);
        const auto genuine = cl::issueCode (document, keys.privateKey);
        document.edition = Edition::pro;
        const auto forged = cl::issueCode (document, keys.privateKey);
        // the pro document with core's signature
        const auto spliced = forged.substr (0, forged.rfind ('.')) + genuine.substr (genuine.rfind ('.'));
        const auto s = cl::verifyCode (spliced, keys.publicKey, "com.example.hostage", now);
        check (s.state == State::tampered && s.edition() == Edition::free, "an edited document is refused");

        auto flipped = code;
        auto& c = flipped[flipped.size() - 5];
        c = c == 'A' ? 'B' : 'A';
        check (cl::verifyCode (flipped, keys.publicKey, "com.example.hostage", now).state == State::tampered,
               "one changed letter of the signature is refused");

        const auto otherCode = cl::issueCode (sample (Edition::pro), other.privateKey);
        check (cl::verifyCode (otherCode, keys.publicKey, "com.example.hostage", now).state == State::tampered,
               "a code signed with another key is refused");
        check (! cl::verifyCode ("hello", keys.publicKey, "com.example.hostage", now).verified(), "text that is not a code is refused");
        check (cl::verifyCode (code, keys.publicKey, "com.example.other", now).state == State::wrongProduct,
               "a code for another product is refused");
    }

    // Each edition unlocks only itself.
    {
        const auto free = cl::entitlementsFor (cl::verifyCode (cl::issueCode (sample (Edition::free), keys.privateKey), keys.publicKey,
                                                               "com.example.hostage", now).edition());
        check (free.edition == Edition::free && free.maxLoadedParts == 1 && ! free.allows (Feature::advancedRouting),
               "free: one plug-in");

        const auto pro = cl::entitlementsFor (cl::verifyCode (cl::issueCode (sample (Edition::pro), keys.privateKey), keys.publicKey,
                                                              "com.example.hostage", now).edition());
        check (pro.edition == Edition::pro && pro.maxLoadedParts > 1 && pro.allows (Feature::patternEngine)
                   && pro.allows (Feature::scenesAndSetlists) && pro.allows (Feature::advancedRouting)
                   && pro.allows (Feature::advancedScripting),
               "pro: everything");

        const auto founder = cl::entitlementsFor (Edition::founder);
        check (founder.maxLoadedParts == pro.maxLoadedParts && founder.allows (Feature::patternEngine)
                   && founder.allows (Feature::scenesAndSetlists) && founder.allows (Feature::advancedRouting)
                   && founder.allows (Feature::advancedScripting) && founder.label() == "Founder",
               "founder: what pro has, under its own name");
        check (cl::editionFromName ("core") == Edition::free, "there is no core edition");
    }

    // After updatesUntil the code still works; only updates stop being included.
    {
        const auto s = cl::verifyCode (code, keys.publicKey, "com.example.hostage", later);
        check (s.state == State::updatesExpired && s.edition() == Edition::founder && ! s.updatesIncluded()
                   && cl::LicenceStatus::runnable(),
               "updates lapsed: still core, still runs");
    }

    // The store: a good code is installed and activated here, a forged one does not replace it.
    {
        const auto folder = std::filesystem::temp_directory_path() / "cl-licensing-tests";
        std::filesystem::remove_all (folder);
        cl::LicenceStore store (folder, keys.publicKey, "com.example.hostage");
        check (store.entitlements().edition == Edition::free, "store: free with nothing installed");
        check (store.install (code, now).empty() && store.entitlements().edition == Edition::founder && store.activatedHere(),
               "store: a good code installs and activates this machine");
        check (! store.install ("MO1.e30.AAAA", now).empty() && store.entitlements().edition == Edition::founder,
               "store: a bad code is refused and the good one stays");
        cl::LicenceStore reopened (folder, keys.publicKey, "com.example.hostage");
        check (reopened.status().verified() && reopened.seatsUsed() == 1, "store: read back from disk");
        std::filesystem::remove_all (folder);
    }

    std::cout << (failures == 0 ? "All passed" : std::to_string (failures) + " failed") << std::endl;
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
