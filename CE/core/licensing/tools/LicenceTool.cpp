// LicenceTool — the vendor's side of the licence: make a key pair, issue a code, issue the
// sunset code, and check a code the way the program would.
//
//   keypair --out keys/ [--bits 2048]
//   issue   --key keys/private.key --product <appId> --edition core --name "..." [--email ...]
//           [--order ...] [--activations 3] [--updates-until 2027-08-27] [--out customer.code]
//   sunset  --key keys/private.key [--out sunset.code]
//   verify  --key keys/public.key [--product <appId>] (--code <text> | --file customer.code)
//
// THE PRIVATE KEY NEVER ENTERS THE REPOSITORY. keypair writes it where the operator says and
// nowhere else; nothing here has a default place for it inside the tree.

#include "cl/Licence.h"
#include "cl/Rsa.h"

#include <cb/Files.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace
{
using Args = std::vector<std::string>;

std::string argValue (const Args& args, const std::string& name, const std::string& fallback = {})
{
    const auto it = std::find (args.begin(), args.end(), "--" + name);
    return it != args.end() && it + 1 != args.end() ? *(it + 1) : fallback;
}

bool hasArg (const Args& args, const std::string& name)
{
    return std::find (args.begin(), args.end(), "--" + name) != args.end();
}

std::string trim (std::string text)
{
    while (! text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
        text.pop_back();
    return text;
}

int usage()
{
    std::cout << R"(LicenceTool: make and check offline licence codes.

  keypair  --out <folder> [--bits 2048]
             Writes public.key and private.key. Keep the private key OUT of the repository
             and off any machine that does not need to issue codes.

  issue    --key <private.key> --product <appId> --edition free|founder|core|pro
           --name "<licensee>" [--email <address>] [--order <reference>]
           [--activations 3] [--updates-until YYYY-MM-DD] [--out <file>]
             Prints the code, and writes it to --out when given. --updates-until is an
             ENTITLEMENT, never an expiry: after it the program still runs.

  sunset   --key <private.key> [--out <file>]
             The published unlock: licenses every product on every machine, for good.

  verify   --key <public.key> [--product <appId>] (--code <code> | --file <file>)
             What the program would conclude, printed.
)";
    return 64;
}

const char* stateName (cl::LicenceStatus::State state)
{
    switch (state)
    {
        case cl::LicenceStatus::State::licensed:       return "licensed";
        case cl::LicenceStatus::State::updatesExpired: return "licensed, updates lapsed";
        case cl::LicenceStatus::State::sunsetUnlocked: return "sunset unlock";
        case cl::LicenceStatus::State::wrongProduct:   return "genuine, for another product";
        case cl::LicenceStatus::State::tampered:       return "does not match its signature";
        case cl::LicenceStatus::State::unlicensed:     break;
    }
    return "not a licence";
}

int doKeypair (const Args& args)
{
    const auto out = argValue (args, "out");
    if (out.empty())
        return usage();
    const auto bits = std::clamp (std::atoi (argValue (args, "bits", "2048").c_str()), 1024, 8192);

    std::cout << "Making a " << bits << "-bit key pair..." << std::endl;
    const auto keys = cl::generateKeyPair (bits);

    const auto folder = cb::pathFromUtf8 (out);
    const auto publicFile = folder / "public.key";
    const auto privateFile = folder / "private.key";
    if (! cb::writeFileAtomically (publicFile, keys.publicKey + "\n")
        || ! cb::writeFileAtomically (privateFile, keys.privateKey + "\n"))
    {
        std::cout << "Could not write the keys to " << out << std::endl;
        return 1;
    }
    std::error_code ignored;
    std::filesystem::permissions (privateFile, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                  std::filesystem::perm_options::replace, ignored);

    std::cout << "Public key  -> " << cb::utf8FromPath (publicFile)
              << "\n              Build this into the program that checks codes."
              << "\nPrivate key -> " << cb::utf8FromPath (privateFile)
              << "\n\n  KEEP THE PRIVATE KEY OUT OF THE REPOSITORY AND OFF SHARED MACHINES."
                 "\n  Anyone who has it can issue codes. Lose it and the codes already issued"
                 "\n  still work, but no new one can be made: back it up.\n"
              << std::endl;
    return 0;
}

int doIssue (const Args& args, bool sunset)
{
    const auto keyPath = argValue (args, "key");
    if (keyPath.empty())
        return usage();

    const auto privateKey = cb::readFile (cb::pathFromUtf8 (keyPath));
    if (! privateKey || ! cl::isKey (*privateKey))
    {
        std::cout << "No private key at " << keyPath << std::endl;
        return 1;
    }

    cl::LicenceDocument document;
    document.issuedAt = cl::isoTime (cl::nowMillis());

    if (sunset)
    {
        document.productId = "*";
        document.sunset = true;
        document.licensee = "Published sunset key";
    }
    else
    {
        document.productId = argValue (args, "product");
        document.licensee = argValue (args, "name");
        document.email = argValue (args, "email");
        document.orderId = argValue (args, "order");
        document.edition = cl::editionFromName (argValue (args, "edition", "core"));
        document.activations = std::clamp (std::atoi (argValue (args, "activations", "3").c_str()), 1, 100);

        if (document.productId.empty() || document.licensee.empty())
        {
            std::cout << "issue needs --product and --name." << std::endl;
            return 64;
        }
        if (! hasArg (args, "edition"))
            std::cout << "No --edition given; issuing core." << std::endl;
        else if (cl::editionName (document.edition) != argValue (args, "edition"))
        {
            std::cout << "--edition must be free, founder, core or pro." << std::endl;
            return 64;
        }

        if (const auto until = argValue (args, "updates-until"); ! until.empty())
        {
            // A plain date means the end of that day, so everything released on it is included.
            document.updatesUntil = until.find ('T') != std::string::npos ? until : until + "T23:59:59.000Z";
            if (! cl::parseIsoTime (document.updatesUntil))
            {
                std::cout << "--updates-until is not a date this can read: " << until
                          << "\nUse YYYY-MM-DD. An unreadable date would be treated as no limit." << std::endl;
                return 64;
            }
        }
    }

    const auto code = cl::issueCode (document, *privateKey);
    if (code.empty())
    {
        std::cout << "The private key could not sign." << std::endl;
        return 1;
    }

    if (const auto out = argValue (args, "out"); ! out.empty())
    {
        if (! cb::writeFileAtomically (cb::pathFromUtf8 (out), code + "\n"))
        {
            std::cout << "Could not write " << out << std::endl;
            return 1;
        }
        std::cout << "Wrote " << out << "\n";
    }
    std::cout << code << std::endl;

    // Check what was just made against public.key beside the private key, when it is there.
    const auto publicFile = cb::pathFromUtf8 (keyPath).parent_path() / "public.key";
    if (const auto publicKey = cb::readFile (publicFile))
    {
        const auto status = cl::verifyCode (code, *publicKey, sunset ? std::string() : document.productId, cl::nowMillis());
        std::cout << (status.verified() ? "Verified against public.key: " : "DID NOT VERIFY: ") << status.detail << std::endl;
        return status.verified() ? 0 : 1;
    }
    std::cout << "No public.key beside the private key, so this was not checked." << std::endl;
    return 0;
}

int doVerify (const Args& args)
{
    const auto keyPath = argValue (args, "key");
    if (keyPath.empty() || (! hasArg (args, "code") && ! hasArg (args, "file")))
        return usage();

    const auto publicKey = cb::readFile (cb::pathFromUtf8 (keyPath));
    if (! publicKey)
    {
        std::cout << "No public key at " << keyPath << std::endl;
        return 1;
    }

    std::string code = argValue (args, "code");
    if (hasArg (args, "file"))
    {
        const auto text = cb::readFile (cb::pathFromUtf8 (argValue (args, "file")));
        if (! text)
        {
            std::cout << "Cannot read " << argValue (args, "file") << std::endl;
            return 1;
        }
        code = *text;
    }

    const auto status = cl::verifyCode (code, trim (*publicKey), argValue (args, "product"), cl::nowMillis());
    std::cout << "state:    " << stateName (status.state)
              << "\nedition:  " << cl::editionName (status.edition())
              << "\nupdates:  " << (status.updatesIncluded() ? "included" : "not included")
              << "\nruns:     " << (cl::LicenceStatus::runnable() ? "yes" : "no")
              << "\ndetail:   " << status.detail << std::endl;
    return status.verified() ? 0 : 1;
}
} // namespace

int main (int argc, char* argv[])
{
    Args args (argv + 1, argv + argc);
    if (args.empty())
        return usage();

    try
    {
        const auto& command = args[0];
        if (command == "keypair") return doKeypair (args);
        if (command == "issue")   return doIssue (args, false);
        if (command == "sunset")  return doIssue (args, true);
        if (command == "verify")  return doVerify (args);
    }
    catch (const std::exception& e)
    {
        std::cout << "Failed: " << e.what() << std::endl;
        return 1;
    }
    return usage();
}
