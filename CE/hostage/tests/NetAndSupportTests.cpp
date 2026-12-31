// NetAndSupportTests — one check per piece ported in this file's commit: the tablet remote and the
// band follower talking over loopback, the support bundle's zip, the CTRL49 profile's conformance
// and the platform matrix's data-directory row.
//
//   HoSTageNetAndSupportTests [zip path]   writes the bundle there, for `unzip -t` to look at

#include "BandFollower.h"
#include "PlatformMatrix.h"
#include "SupportBundle.h"
#include "SurfaceProfile.h"
#include "TabletRemote.h"
#include "ZipWriter.h"

#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

using namespace conspire::host;
namespace txt = conspire::txt;

namespace
{
int failures = 0;

void check (bool ok, const std::string& name)
{
    std::cout << (ok ? "  ok   " : "  FAIL ") << name << "\n";
    if (! ok) ++failures;
}

std::string ask (int port, const std::string& request)
{
    co::TcpSocket socket;
    if (! socket.connect ("127.0.0.1", port, 1000) || ! socket.writeAll (request.data(), request.size(), 1000))
        return {};
    std::string answer;
    char buffer[2048];
    while (socket.waitToRead (1000))
    {
        const int n = socket.read (buffer, sizeof (buffer));
        if (n <= 0) break;
        answer.append (buffer, (size_t) n);
    }
    return answer;
}
}

int main (int argc, char** argv)
{
    // The tablet remote serves its state to the key, and the band follower reads it as a leader's.
    {
        TabletRemote tablet;
        check (tablet.open ("127.0.0.1"), "the tablet remote listens on loopback");
        tablet.publish (R"({"song":"Opener","songId":"s1","section":"Verse","sectionId":"v1"})");
        const auto url = tablet.url();
        const auto authority = txt::upToFirstOccurrenceOf (url.substr (7), "/", false, false);
        const int port = txt::intValue (txt::fromFirstOccurrenceOf (authority, ":", false, false));
        const auto key = txt::fromFirstOccurrenceOf (url, "/#", false, false);

        const auto state = ask (port, "GET /state HTTP/1.1\r\nHost: " + authority + "\r\nX-HoSTage-Session: " + key + "\r\n\r\n");
        check (txt::startsWith (state, "HTTP/1.1 200 OK\r\n") && txt::endsWith (state, "\"sectionId\":\"v1\"}"), "  GET /state with the key answers the state");
        check (txt::startsWith (ask (port, "GET /state HTTP/1.1\r\nHost: " + authority + "\r\n\r\n"), "HTTP/1.1 403"), "  without it, 403");

        const std::string action = R"({"action":"next"})";
        const auto posted = ask (port, "POST /action HTTP/1.1\r\nHost: " + authority + "\r\nX-HoSTage-Session: " + key
                                       + "\r\nContent-Length: " + std::to_string (action.size()) + "\r\n\r\n" + action);
        const auto taken = tablet.take();
        check (txt::startsWith (posted, "HTTP/1.1 202") && taken.size() == 1 && textOf (prop (taken.front(), "action")) == "next",
               "  POST /action queues the gesture for the service thread");

        BandFollower follower;
        check (follower.start (url), "the band follower takes the join link");
        cv::Value cue;
        for (int i = 0; i < 40 && cue.isNull(); ++i)
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (50));
            cue = follower.take();
        }
        check (boolOf (prop (cue, "connected")) && textOf (prop (cue, "song")) == "Opener" && textOf (prop (cue, "sectionId")) == "v1",
               "  and hears the leader's song and section");
        struct Row { std::string itemId, name; };
        const std::vector<Row> rows { { "a", "Intro" }, { "b", "Opener" } };
        check (BandFollower::match (rows, "", "opener") == 1 && BandFollower::match (rows, "a", "") == 0, "  a cue finds its row by id or by name");
        follower.stop();
        tablet.close();
    }

    // The support bundle: a zip with the manifest and a redacted session in it.
    {
        check (ZipWriter::crc32 ("123456789") == 0xCBF43926u, "CRC-32 of the check string");
        const auto folder = fs::temp_directory_path() / ("hostage-bundle-" + cb::uuidHex());
        fs::create_directories (folder);
        writeTextAtomically (folder / "session-performance.json", R"({"parts":[{"stateBlob":"QUJDRA=="}]})");
        SupportBundle bundle (folder, SupportBundleContents { "HoSTage", "0.1", "test" });
        const auto zip = argc > 1 ? fs::path (argv[1]) : folder / "bundle.zip";
        const auto problem = bundle.writeTo (zip, {});
        const auto bytes = loadFileAsString (zip);
        check (problem.empty() && txt::startsWith (bytes, std::string ("PK\x03\x04", 4))
               && txt::contains (bytes, "\"stateBlobBytes\": 8") && ! txt::contains (bytes, "QUJDRA=="),
               "the support bundle is a zip, and the state blob is redacted");
        // A session cut off half-way cannot have its state taken out. It is left out, with a
        // note in its place, unless the user chose to send state: then it goes in as it stands.
        {
            const auto cut = folder / "cut";
            fs::create_directories (cut);
            writeTextAtomically (cut / "session-performance.json", R"({"parts":[{"stateBlob":"QUJDRA==")");
            SupportBundle damaged (cut, SupportBundleContents { "HoSTage", "0.1", "test" });
            const auto without = cut / "without.zip";
            const auto with = cut / "with.zip";
            SupportBundleOptions sendState;
            sendState.includeStateBlobs = true;
            const auto first = damaged.writeTo (without, {});
            const auto second = damaged.writeTo (with, sendState);
            const auto kept = loadFileAsString (without);
            const auto sent = loadFileAsString (with);
            check (first.empty() && txt::contains (kept, "session-performance.json.damaged.json")
                   && txt::contains (kept, "readingStoppedAtByte") && ! txt::contains (kept, "QUJDRA=="),
                   "a damaged session is left out of the bundle, with a note that says so");
            check (second.empty() && txt::contains (sent, "session-performance.json.raw") && txt::contains (sent, "QUJDRA=="),
                   "with state included, the damaged session goes in as it stands");
        }
        std::error_code ignored;
        if (argc <= 1) fs::remove_all (folder, ignored);
        else { fs::remove (folder / "session-performance.json", ignored); fs::remove (folder, ignored); }
    }

    {
        conspire::ctrl49::registerCtrl49Profile();
        const auto conformance = conspire::ctrl49::SurfaceProfileRegistry::instance().runConformance();
        for (const auto& failure : conformance) std::cout << "    " << failure << "\n";
        check (conformance.empty(), "the CTRL49 profile passes its conformance and layout checks");
    }

    {
        const auto folder = fs::temp_directory_path() / ("hostage-platform-" + cb::uuidHex());
        const auto report = checkPlatformSupport (folder);
        check (! report.rows.empty() && report.rows.front().id == "data-directory" && report.rows.front().present,
               "the platform matrix writes to the data directory (" + report.platformName + ")");
        std::error_code ignored;
        fs::remove_all (folder, ignored);
    }

    if (failures == 0) { std::cout << "--------------------\nALL PASS" << std::endl; return 0; }
    std::cout << "--------------------\n" << failures << " FAILED" << std::endl;
    return 1;
}
