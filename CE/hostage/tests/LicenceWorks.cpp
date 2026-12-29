// The HoSTage that is sold checks keys made for its fixed product id against the key built into
// it, on every install alike (docs/selling.md): a Host Project's random appId must not get in the way.

#include "HostService.h"
#include "PlayerCreator.h" // the service's Options holds a player template

#include <cl/Licence.h>
#include <cl/Rsa.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace
{
int failures = 0;

void check (bool condition, const std::string& label)
{
    std::printf ("  %s  %s\n", condition ? "PASS" : "FAIL", label.c_str());
    if (! condition)
        ++failures;
}
} // namespace

int main()
{
    namespace host = conspire::host;
    namespace fs = std::filesystem;
    const std::string productId = "64894485-CA3B-4F0A-9A4B-7325FACD83C6";
    const auto keys = cl::generateKeyPair (1024);

    cl::LicenceDocument document;
    document.productId = productId;
    document.licensee = "A Buyer";
    document.edition = cl::Edition::pro;
    const auto code = cl::issueCode (document, keys.privateKey);
    document.productId = "SOME-OTHER-PRODUCT";
    const auto otherCode = cl::issueCode (document, keys.privateKey);

    for (int install = 1; install <= 2; ++install)
    {
        const auto data = fs::temp_directory_path() / ("hostage-licence-test-" + std::to_string (install));
        fs::remove_all (data);
        fs::create_directories (data);
        host::InstrumentHostService::Options options;
        options.dataDirectory = data;
        options.auditionOutOfProcess = false;
        options.licenceProductId = productId;
        options.licencePublicKey = keys.publicKey;
        host::InstrumentHostService service (options);

        const auto n = " (install " + std::to_string (install) + ")";
        check (service.entitlements().edition == cl::Edition::free, "free before a key" + n);
        check (! service.installLicence (otherCode).empty(), "a key for another product is refused" + n);
        check (service.installLicence (code).empty() && service.entitlements().edition == cl::Edition::pro,
               "a key for HoSTage makes it Pro" + n);
        fs::remove_all (data);
    }

    std::printf ("%s\n", failures == 0 ? "All passed" : (std::to_string (failures) + " failed").c_str());
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
