// The HoSTage that is sold checks keys made for its fixed product id against the key built into
// it, on every install alike (docs/selling.md): a Host Project's random appId must not get in the way.

#include "HostService.h"
#include "PlayerCreator.h" // the service's Options holds a player template

#include <cl/Licence.h>
#include <cl/Rsa.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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
        // A command may name a file only where the program says so: off in the first install,
        // as in the programs, and on in the second, as for a scripted driver.
        const bool mayNamePaths = install == 2;
        options.commandsMayNamePaths = mayNamePaths;
        // From what the service sent last: the first pattern's id and which of its lanes are
        // muted, a letter a lane (for the kit pad below); the last error; where the last support
        // bundle went.
        std::string patternId, muted, lastError, bundlePath;
        options.emit = [&] (const std::string& event, const cv::Value& payload)
        {
            namespace values = conspire::values;
            if (event == "instrumentHostError") lastError = values::textOf (values::prop (payload, "message"));
            if (event == "instrumentHostSupportBundle") bundlePath = values::textOf (values::prop (payload, "path"));
            if (event != "instrumentHostState") return;
            if (const auto* patterns = values::arrayOf (values::prop (values::prop (payload, "performance"), "patterns")))
                if (! patterns->empty())
                {
                    patternId = values::textOf (values::prop (patterns->front(), "patternId"));
                    muted.clear();
                    if (const auto* lanes = values::arrayOf (values::prop (patterns->front(), "lanes")))
                        for (const auto& lane : *lanes)
                            muted += values::boolOf (values::prop (lane, "muted")) ? 'm' : '-';
                }
        };
        host::InstrumentHostService service (options);

        const auto n = " (install " + std::to_string (install) + ")";
        check (service.entitlements().edition == cl::Edition::free, "free before a key" + n);
        check (! service.installLicence (otherCode).empty(), "a key for another product is refused" + n);
        const auto send = [&service] (cv::Object command) { service.handleCommand (cv::Value (std::move (command))); };

        // The page may not have the service read or write a file it names
        // (Options::commandsMayNamePaths): a licence named by its path is refused, and a support
        // bundle goes to the data folder whatever path the command gives. A scripted driver may.
        {
            const auto licenceFile = data / "licence.txt";
            std::ofstream (licenceFile) << code;
            cv::Object byPath;
            byPath.set ("cmd", "installLicence");
            byPath.set ("path", host::pathText (licenceFile));
            lastError.clear();
            send (std::move (byPath));
            if (mayNamePaths)
                check (lastError.empty() && service.entitlements().edition == cl::Edition::pro,
                       "a scripted driver installs a key by its file's path" + n);
            else
                check (! lastError.empty() && service.entitlements().edition == cl::Edition::free,
                       "the page cannot have a key's file read by naming its path" + n);

            const auto named = data / "named" / "bundle.zip";
            fs::create_directories (named.parent_path());
            cv::Object bundle;
            bundle.set ("cmd", "exportSupportBundle");
            bundle.set ("path", host::pathText (named));
            send (std::move (bundle));
            const auto written = cb::pathFromUtf8 (bundlePath);
            if (mayNamePaths)
                check (fs::exists (named) && fs::equivalent (written, named),
                       "a scripted driver's support bundle goes where it says" + n);
            else
                check (! fs::exists (named) && ! bundlePath.empty() && fs::exists (written)
                           && fs::equivalent (written.parent_path(), data),
                       "the page's support bundle goes to the data folder, not to a path it names" + n);
        }

        check (service.installLicence (code).empty() && service.entitlements().edition == cl::Edition::pro,
               "a key for HoSTage makes it Pro" + n);

        // A kit pad past the pattern's drum lanes does nothing. It used to read past the end of
        // the list of them, which a pad on the keyboard's Groove page could do. In the kit's
        // Mute mode a pad mutes its drum's lane, which the state shows: the first pad does, and
        // a pad that has no lane leaves every lane as it was.
        {
            cv::Object add;
            add.set ("cmd", "addPattern");
            add.set ("kind", "drums");
            send (std::move (add));
        }
        check (! patternId.empty() && ! muted.empty(), "a drum pattern is made, with lanes" + n);
        {
            cv::Object edit;
            edit.set ("cmd", "setPatternOptions");
            edit.set ("patternId", patternId);
            edit.set ("kitMode", "mute");
            send (std::move (edit));
        }
        const auto pressPad = [&] (int pad)
        {
            cv::Object press;
            press.set ("cmd", "kitPad");
            press.set ("patternId", patternId);
            press.set ("pad", pad);
            send (std::move (press));
        };
        const auto before = muted;
        pressPad (0);
        auto firstMuted = before;
        if (! firstMuted.empty()) firstMuted[0] = 'm';
        check (before.find ('m') == std::string::npos && muted == firstMuted, "the first kit pad mutes the first drum's lane" + n);
        const int lanes = (int) muted.size();
        bool unchanged = true;
        lastError.clear();
        for (const int pad : { lanes, lanes + 1, 63, 100000, -1 })
        {
            pressPad (pad);
            unchanged = unchanged && muted == firstMuted;
        }
        check (unchanged && lastError.empty(), "kit pads past the drum lanes change nothing" + n);
        {
            // The kit drum is kept up to 127, whatever the pattern has; "pitch" plays that one.
            cv::Object edit;
            edit.set ("cmd", "setPatternOptions");
            edit.set ("patternId", patternId);
            edit.set ("kitDrum", 127);
            edit.set ("kitMode", "pitch");
            send (std::move (edit));
            cv::Object press;
            press.set ("cmd", "kitPad");
            press.set ("patternId", patternId);
            press.set ("pad", 0);
            send (std::move (press));
        }
        check (muted == firstMuted && lastError.empty(), "a kit drum past the drum lanes plays nothing and changes nothing" + n);
        fs::remove_all (data);
    }

    std::printf ("%s\n", failures == 0 ? "All passed" : (std::to_string (failures) + " failed").c_str());
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
