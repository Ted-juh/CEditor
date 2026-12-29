// The tempo-sync messages against the packets captured for the clean-room description
// (CLEAN-ROOM/captures on the hub, copied to tests/tempo): every captured payload decodes, and
// encodes back to the same bytes.

#include "sync/TempoWire.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

using namespace conspire::tempo;

namespace
{
int failures = 0;
void check (bool ok, const std::string& what)
{
    std::cout << (ok ? "  PASS  " : "  FAIL  ") << what << std::endl;
    if (! ok) ++failures;
}

// The payloads of a classic pcap (little-endian headers, as the captures are).
std::vector<std::vector<std::uint8_t>> payloads (const std::string& file)
{
    std::ifstream in (file, std::ios::binary);
    std::vector<std::uint8_t> bytes ((std::istreambuf_iterator<char> (in)), {});
    std::vector<std::vector<std::uint8_t>> out;
    auto u32 = [&] (std::size_t at) { std::uint32_t v; std::memcpy (&v, bytes.data() + at, 4); return v; };
    if (bytes.size() < 24 || u32 (0) != 0xa1b2c3d4) return out;
    for (std::size_t at = 24; at + 16 <= bytes.size();)
    {
        const auto length = u32 (at + 8);
        if (at + 16 + length > bytes.size()) break;
        out.emplace_back (bytes.begin() + static_cast<long> (at + 16), bytes.begin() + static_cast<long> (at + 16 + length));
        at += 16 + length;
    }
    return out;
}

std::vector<std::uint8_t> reencode (const std::vector<std::uint8_t>& p, bool& known)
{
    known = true;
    if (auto d = decodeDiscovery (p.data(), p.size()))
    {
        if (d->kind == DiscoveryKind::goodbye) return encodeGoodbye (d->state.peer);
        return encodeDiscovery (d->kind, d->lifetimeSeconds, d->state);
    }
    if (auto m = decodeMeasure (p.data(), p.size())) return encodeMeasure (*m);
    known = false;
    return {};
}
}

int main (int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "CE/hostage/tests/tempo";
    int total = 0, same = 0, ipv6 = 0, unknown = 0, announces = 0, answers = 0, goodbyes = 0, asks = 0, replies = 0;
    for (const auto* name : { "join.pcap", "race.pcap" })
    {
        for (const auto& p : payloads (dir + "/" + name))
        {
            ++total;
            bool known = false;
            const auto again = reencode (p, known);
            if (! known) { ++unknown; continue; }
            if (again == p) ++same;
            else if (p.size() == 119) ++ipv6; // mep6 in place of mep4: read, not written
            if (auto d = decodeDiscovery (p.data(), p.size()))
                (d->kind == DiscoveryKind::announce ? announces : d->kind == DiscoveryKind::answer ? answers : goodbyes)++;
            else if (auto m = decodeMeasure (p.data(), p.size())) (m->isAnswer ? replies : asks)++;
        }
    }
    std::cout << "  " << total << " payloads: " << announces << " announcements, " << answers << " answers, " << goodbyes
              << " goodbyes, " << asks << " clock requests, " << replies << " clock answers, " << ipv6 << " over IPv6" << std::endl;
    check (total == 632, "both captures read (632 payloads)");
    check (unknown == 0, "every payload is a message we understand");
    check (same + ipv6 == total, "every IPv4 payload encodes back to the same bytes");
    check (asks == 208 && replies == 208, "52 clock requests and 52 answers from each peer, in each capture");

    // The first timeline the description quotes: 500000 us per beat (120 BPM).
    Timeline t { 500000, 38884, 0 };
    check (t.tempo() == 120.0 && std::abs (t.beatAt (1000000) - 2.038884) < 1e-9, "a timeline gives tempo and beat");
    // Its tempo change keeps the phase: 444444 us per beat from beat 8.857966 at 4409541.
    check (std::abs (t.beatAt (4409541) - 8.857966) < 1e-6, "the change the description quotes is phase-continuous");

    std::cout << (failures ? std::to_string (failures) + " failed" : std::string ("All passed")) << std::endl;
    return failures ? 1 : 0;
}
