// OscTests — ce.osc's reading, writing, matching and transport.

#include "co/OscCodec.h"
#include "co/OscService.h"
#include "co/Tcp.h"
#include "co/Udp.h"

#include "cb/Files.h"
#include "cv/Json.h"

#include <chrono>
#include <cmath>
#include <deque>
#include <filesystem>
#include <functional>
#include <iostream>
#include <mutex>
#include <thread>

using namespace co;

namespace
{
int failures = 0;

void check (bool ok, const std::string& name)
{
    std::cout << (ok ? "  ok   " : "  FAIL ") << name << "\n";
    if (! ok) ++failures;
}

Bytes hex (std::string text)
{
    Bytes out;
    std::string digits;
    for (char c : text) if (c != ' ') digits += c;
    for (std::size_t i = 0; i + 1 < digits.size(); i += 2) out.push_back (std::uint8_t (std::stoi (digits.substr (i, 2), nullptr, 16)));
    return out;
}

std::string hexOf (const Bytes& b)
{
    static const char* d = "0123456789abcdef";
    std::string s;
    for (auto x : b) { s += d[x >> 4]; s += d[x & 15]; }
    return s;
}

cv::Array decode (const Bytes& b, int& bad, std::string& why)
{
    bad = 0; why.clear();
    return decodePacket (b.data(), b.size(), bad, why);
}

std::string argsText (const cv::Value& message)
{
    auto* a = message.find ("args");
    return a ? cv::write (*a) : std::string ("?");
}

std::string field (const cv::Value& v, const char* key)
{
    auto* f = v.find (key);
    return f && f->isString() ? f->asString() : std::string();
}

bool truthy (const cv::Value& v, const char* key)
{
    auto* f = v.find (key);
    return f && f->isBool() && f->asBool();
}

long long count (const cv::Value& v, const char* key)
{
    auto* f = v.find (key);
    return f && f->isNumber() ? (long long) f->asNumber() : -1;
}

cv::Value q (const std::string& json) { return cv::parse (json); }

int freePortNear (int start)
{
    for (int p = start; p < start + 200; ++p)
    {
        UdpSocket probe;
        if (probe.bind (p, false)) return p;
    }
    return start;
}

// The program's main thread, for the tests: work posted to it waits until pump().
struct MainThread
{
    std::mutex lock;
    std::deque<std::function<void()>> work;
    OscService::Post post() { return [this] (std::function<void()> w) { std::scoped_lock hold (lock); work.push_back (std::move (w)); }; }
    void pump()
    {
        std::deque<std::function<void()>> now;
        { std::scoped_lock hold (lock); now.swap (work); }
        for (auto& w : now) w();
    }
    template <typename Done> void pumpUntil (Done done)
    {
        for (int i = 0; i < 200 && ! done(); ++i)
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (5));
            pump();
        }
    }
};
}

int main()
{
    std::cout << "OSC reading and writing\n";
    {
        // OSC 1.0 specification: "/oscillator/4/frequency" ,f 440.0
        const auto packet = hex ("2f6f7363 696c6c61 746f722f 342f6672 65717565 6e637900 2c660000 43dc0000");
        int bad; std::string why;
        const auto m = decode (packet, bad, why);
        check (m.size() == 1 && bad == 0, "the specification's first example is one message");
        check (field (m[0], "address") == "/oscillator/4/frequency", "  its address");
        check (field (m[0], "types") == "f" && m[0].find ("args")->asArray()[0].asNumber() == 440.0, "  440 as a decimal");
        std::string error;
        check (hexOf (encodeMessage ("/oscillator/4/frequency", { cv::Value (440.0) }, "f", error)) == hexOf (packet), "  and written back byte for byte");
    }
    {
        // OSC 1.0 specification: "/foo" ,iisff 1000 -1 "hello" 1.234 5.678
        const auto packet = hex ("2f666f6f 00000000 2c696973 66660000 000003e8 ffffffff 68656c6c 6f000000 3f9df3b6 40b5b22d");
        int bad; std::string why;
        const auto m = decode (packet, bad, why);
        check (m.size() == 1 && field (m[0], "types") == "iisff", "the second example's types");
        const auto& a = m[0].find ("args")->asArray();
        check (a[0].asInt() == 1000 && a[1].asInt() == -1 && a[2].asString() == "hello", "  1000, -1 and \"hello\"");
        check (std::abs (a[3].asNumber() - 1.234) < 1e-6 && std::abs (a[4].asNumber() - 5.678) < 1e-6, "  1.234 and 5.678");
        std::string error;
        check (hexOf (encodeMessage ("/foo", { cv::Value (1000), cv::Value (-1), cv::Value ("hello"), cv::Value (1.234), cv::Value (5.678) }, "iisff", error)) == hexOf (packet),
               "  written back byte for byte");
    }
    {
        const cv::Array args { cv::Value (7), cv::Value (1LL << 40), cv::Value (0.5), cv::Value (0.1), cv::Value ("text"), cv::Value ("sym"),
                               cv::Value (true), cv::Value (false), cv::Value(), cv::Value (true),
                               cv::Value (cv::Array { cv::Value (1), cv::Value (2), cv::Value (3) }), cv::Value ("#FF8000CC"),
                               cv::Value (cv::Array { cv::Value (0), cv::Value (0x90), cv::Value (60), cv::Value (100) }), cv::Value (3913056000.5), cv::Value ("x") };
        std::string error;
        const auto packet = encodeMessage ("/all", args, "ihfdsSTFNIbrmtc", error);
        check (error.empty() && packet.size() % 4 == 0, "every type is written, padded to four (" + error + ")");
        int bad; std::string why;
        const auto m = decode (packet, bad, why);
        check (m.size() == 1 && bad == 0 && field (m[0], "types") == "ihfdsSTFNIbrmtc", "  and read back with its types");
        const auto got = m.empty() ? std::string() : argsText (m[0]);
        check (got == R"([7,1099511627776,0.5,0.1,"text","sym",true,false,null,true,[1,2,3],"#FF8000CC",[0,144,60,100],3913056000.5,"x"])",
               "  each as a script gets it: " + got);
    }
    {
        std::string error;
        int bad; std::string why;
        const auto m = decode (encodeMessage ("/max", { cv::Value (0.25), cv::Value (true), cv::Value (false), cv::Value() }, "dTFN", error), bad, why);
        check (m.size() == 1 && argsText (m[0]) == "[0.25,true,false,null]", "a double, true, false and nothing arrive");
    }
    {
        auto packet = hex ("2f617272 00000000 2c695b69 695d0000 00000001 00000002 00000003");
        int bad; std::string why;
        const auto m = decode (packet, bad, why);
        check (m.size() == 1 && argsText (m[0]) == "[1,[2,3]]", "an array is a list: " + (m.empty() ? why : argsText (m[0])));
    }
    {
        // 40 arrays one inside the other, in a packet that carries no data at all.
        const std::string tags = "," + std::string (40, '[') + std::string (40, ']');
        Bytes packet { '/', 'n', 0, 0 };
        packet.insert (packet.end(), tags.begin(), tags.end());
        packet.resize ((packet.size() + 4) & ~std::size_t (3), 0);
        int bad; std::string why;
        const auto m = decode (packet, bad, why);
        check (m.empty() && bad == 1 && why.find ("nested") != std::string::npos, "arrays nested too deep are refused: " + why);
    }
    {
        std::string error;
        auto good1 = encodeMessage ("/a", { cv::Value (1) }, "i", error);
        auto good2 = encodeMessage ("/b", { cv::Value ("x") }, "s", error);
        auto bad = hex ("2f630000 2c7a0000"); // type 'z' is not OSC
        const auto bundle = encodeBundle ({ good1, bad, good2 }, 3913056000.0);
        int badCount; std::string why;
        const auto m = decode (bundle, badCount, why);
        check (m.size() == 2 && badCount == 1, "a bundle's readable messages arrive, the bad one is counted");
        check (m.size() == 2 && field (m[0], "address") == "/a" && field (m[1], "address") == "/b", "  in order");
        check (m.size() == 2 && m[0].find ("time")->asNumber() == 3913056000.0, "  with the bundle's time");
        check (why.find ("'z'") != std::string::npos, "  and the reason says which type: " + why);
    }
    {
        std::string error;
        encodeMessage ("nope", {}, "", error);
        check (error.find ('/') != std::string::npos, "an address must start with /");
        error.clear();
        encodeMessage ("/x", { cv::Value (1.5) }, "i", error);
        check (error.find ("'i'") != std::string::npos, "1.5 is not a whole number: " + error);
        error.clear();
        encodeMessage ("/x", { cv::Value (1) }, "", error);
        check (error.find ("one type") != std::string::npos, "one type for each value");
        error.clear();
        encodeMessage ("/x", { cv::Value (1e30) }, "h", error);
        check (error.find ("'h'") != std::string::npos, "1e30 is too large for an 'h': " + error);
        int bad; std::string why;
        decode (hex ("2f6100"), bad, why);
        check (bad == 1, "a packet that is not a multiple of four is bad");
        std::string c;
        int b;
        const auto star = decode (encodeMessage ("/c", { cv::Value ("\xE2\x82\xAC") }, "c", error), b, c);
        check (star.size() == 1 && argsText (star[0]) == "[\"\xE2\x82\xAC\"]", "a character beyond ASCII goes and comes back");
    }

    std::cout << "OSC address patterns\n";
    check (addressMatches ("/fader/*", "/fader/12") && ! addressMatches ("/fader/*", "/fader/1/x"), "* stays inside one part");
    check (addressMatches ("/fader/[1-4]", "/fader/3") && ! addressMatches ("/fader/[1-4]", "/fader/5"), "[1-4] is a range");
    check (addressMatches ("/xy/[!0-9]", "/xy/a") && ! addressMatches ("/xy/[!0-9]", "/xy/1"), "[!0-9] is anything but");
    check (addressMatches ("/{knob,fader}/?", "/knob/5") && ! addressMatches ("/{knob,fader}/?", "/slider/5"), "{knob,fader} is one of a list");
    check (addressMatches ("/a*c/x", "/abbc/x") && addressMatches ("/a", "/a") && ! addressMatches ("/a", "/b"), "as oscCore.js matches");

    std::cout << "OSC over this computer's loopback\n";
    const auto grants = std::filesystem::temp_directory_path() / ("co-osc-grants-" + std::to_string (std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
    MainThread main;
    {
        OscService service (main.post());
        service.grantsFile = grants;
        cv::Array got;
        service.emit = [&] (const std::string& name, const cv::Value& m) { if (name == "oscMessage") got.push_back (m); };
        const auto port = freePortNear (47110);
        const auto ps = std::to_string (port);
        auto listening = service.command (q ("{\"op\":\"listen\",\"port\":" + ps + "}"));
        check (truthy (listening, "ok") && count (listening, "port") == port, "listening on this computer needs no yes");

        OscService second (main.post());
        auto refused = second.command (q ("{\"op\":\"listen\",\"port\":" + ps + "}"));
        check (! truthy (refused, "ok") && field (refused, "error") == "portInUse",
               "a second listener on a port in use is refused, not deaf: " + cv::write (refused));
        auto next = second.command (q ("{\"op\":\"listen\",\"port\":" + ps + ",\"nextFree\":true}"));
        check (truthy (next, "ok") && count (next, "port") > port, "with nextFree it takes the next free port");

        auto sent = service.command (q ("{\"op\":\"send\",\"to\":\"127.0.0.1:" + ps + "\",\"address\":\"/fader/1\",\"args\":[0.5,\"x\"],\"types\":\"fs\"}"));
        check (truthy (sent, "ok") && sent.find ("waiting") == nullptr, "sending to this computer needs no yes");
        service.waitUntilSent();
        main.pumpUntil ([&] { return ! got.empty(); });
        check (got.size() == 1 && field (got[0], "address") == "/fader/1" && argsText (got[0]) == "[0.5,\"x\"]",
               "what was sent arrives, as a script gets it");
        check (got.size() == 1 && field (*got[0].find ("from"), "host") == "127.0.0.1" && count (*got[0].find ("from"), "port") > 0,
               "  with who sent it");
        check (count (service.command (q ("{\"op\":\"status\"}")), "received") == 1, "  and status counts it");

        service.command (q ("{\"op\":\"target\",\"name\":\"self\",\"host\":\"localhost\",\"port\":" + ps + "}"));
        auto bundled = service.command (q ("{\"op\":\"bundle\",\"to\":\"self\",\"messages\":["
                                           "{\"address\":\"/a\",\"args\":[1],\"types\":\"i\"},{\"address\":\"/b\",\"args\":[],\"types\":\"\"}]}"));
        service.waitUntilSent();
        got.clear();
        main.pumpUntil ([&] { return got.size() >= 2; });
        check (truthy (bundled, "ok") && got.size() == 2 && field (got[0], "address") == "/a" && field (got[1], "address") == "/b",
               "a bundle to a named target (\"localhost\") arrives as its messages, in order");

        service.command (q ("{\"op\":\"send\",\"to\":\"::1:" + ps + "\",\"address\":\"/six\",\"args\":[],\"types\":\"\"}"));
        service.waitUntilSent();
        got.clear();
        main.pumpUntil ([&] { return ! got.empty(); });
        check (got.size() == 1 && field (got[0], "address") == "/six", "a send to this computer's IPv6 loopback arrives at the IPv4 listener");

        auto net = service.command (q ("{\"op\":\"listen\",\"port\":" + ps + ",\"network\":true,\"panel\":\"p1\"}"));
        check (! truthy (net, "ok") && ! truthy (service.command (q ("{\"op\":\"status\"}")), "listening"),
               "the network with nobody to ask: not listening");
        auto remote = service.command (q ("{\"op\":\"send\",\"to\":\"192.0.2.7:9000\",\"address\":\"/x\",\"args\":[],\"types\":\"\"}"));
        check (field (remote, "error") == "refusedByUser" || truthy (remote, "waiting"), "another computer with nobody to ask is not sent to");
        auto named = service.command (q ("{\"op\":\"send\",\"to\":\"127.example.invalid:9000\",\"address\":\"/x\",\"args\":[],\"types\":\"\"}"));
        check (field (named, "error") == "refusedByUser" || truthy (named, "waiting"), "a name that only starts with 127. is not this computer");
    }
    {
        OscService service (main.post());
        service.grantsFile = grants;
        int asked = 0;
        service.ask = [&] (const std::string& question, std::function<void (bool)> answer)
        {
            ++asked;
            check (question.find ("receive OSC from your network") != std::string::npos, "the question says what and where: " + question);
            answer (true);
            return true;
        };
        const auto port = freePortNear (47310);
        const auto ps = std::to_string (port);
        service.command (q ("{\"op\":\"listen\",\"port\":" + ps + ",\"network\":true,\"panel\":\"p2\"}"));
        check (asked == 1 && truthy (service.command (q ("{\"op\":\"status\"}")), "listening"), "a yes starts listening on the network");
        check (truthy (service.command (q ("{\"op\":\"status\"}")), "network"), "  from the network");
        service.command (q ("{\"op\":\"stop\"}"));
        OscService again (main.post());
        again.grantsFile = grants;
        again.ask = [&] (const std::string&, std::function<void (bool)> answer) { ++asked; answer (false); return true; };
        again.command (q ("{\"op\":\"listen\",\"port\":" + ps + ",\"network\":true,\"panel\":\"p2\"}"));
        check (asked == 1 && truthy (again.command (q ("{\"op\":\"status\"}")), "listening"), "the yes is kept: the panel is not asked again");
        again.command (q ("{\"op\":\"listen\",\"port\":" + ps + ",\"network\":true,\"panel\":\"p3\"}"));
        check (asked == 2 && field (again.command (q ("{\"op\":\"status\"}")), "error") == "refusedByUser", "another panel is asked; its no is a no");
        const auto kept = cb::readFile (grants).value_or ("");
        check (kept.find ("\"p1|") == std::string::npos, "nobody to ask was not taken for an answer");
    }
    {
        // TCP: a server on a free loopback port, a client connecting to it, a line each way.
        TcpServer server;
        check (server.listen (0, false) && server.boundPort() > 0, "a TCP server listens on a free loopback port");
        TcpSocket client;
        check (client.connect ("127.0.0.1", server.boundPort(), 1000), "  a client connects to it");
        check (server.waitForConnection (1000), "  the server sees the connection");
        auto peer = server.accept();
        check (peer != nullptr && peer->peerHost() == "127.0.0.1", "  and accepts it, from 127.0.0.1");
        check (client.writeAll ("ping", 4, 1000), "  the client writes");
        char got[16] = {};
        check (peer && peer->waitToRead (1000) && peer->read (got, sizeof (got)) == 4 && std::string (got, 4) == "ping", "  the server reads what it wrote");
        check (peer && peer->writeAll ("pong", 4, 1000) && client.waitToRead (1000) && client.read (got, sizeof (got)) == 4
               && std::string (got, 4) == "pong", "  and the answer comes back");
        if (peer) peer->close();
        check (client.waitToRead (1000) && client.read (got, sizeof (got)) == 0, "  a close reads as 0");
        const auto port = server.boundPort();
        server.close();
        TcpSocket refused;
        check (! refused.connect ("127.0.0.1", port, 500), "  nothing listening: the connect fails");
    }
    std::error_code ignored;
    std::filesystem::remove (grants, ignored);

    if (failures == 0) { std::cout << "--------------------\nALL PASS" << std::endl; return 0; }
    std::cout << "--------------------\n" << failures << " FAILED" << std::endl;
    return 1;
}
