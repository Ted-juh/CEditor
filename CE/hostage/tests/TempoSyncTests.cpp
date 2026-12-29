// Two of our tempo-sync peers in one process, on this computer's network: they find each other,
// end up in one session, and a tempo change on one reaches the other with the phase kept. Skips
// (77) when the machine gives no multicast at all.

#include <cp/LinkSession.h>

#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <thread>

using namespace conspire::perf;

namespace
{
int failures = 0;
void check (bool ok, const std::string& what)
{
    std::cout << (ok ? "  PASS  " : "  FAIL  ") << what << std::endl;
    if (! ok) ++failures;
}

template <typename Done>
bool waitFor (Done&& done, int ms)
{
    for (int i = 0; i < ms / 10; ++i)
    {
        if (done()) return true;
        std::this_thread::sleep_for (std::chrono::milliseconds (10));
    }
    return done();
}

double phase (double beat, double quantum) { return beat - quantum * std::floor (beat / quantum); }
}

int main()
{
    auto a = joinTempoSync (120);
    std::this_thread::sleep_for (std::chrono::milliseconds (700)); // a's session is the older one
    auto b = joinTempoSync (90);

    if (! waitFor ([&] { return a->peers() == 1 && b->peers() == 1; }, 3000))
    {
        std::cout << "  SKIP  the two peers never saw each other (no multicast here?)" << std::endl;
        return 77;
    }
    check (true, "each peer sees the other");

    check (waitFor ([&] { return std::abs (b->read (4, -1, 0, 0).tempo - 120) < 1e-6; }, 2000),
           "the newcomer takes the older session's tempo (120, not its own 90)");

    const auto ra = a->read (4, -1, 0, 0), rb = b->read (4, -1, 0, 0);
    check (std::abs (ra.beat - rb.beat) < 0.01, "and its beat: " + std::to_string (ra.beat) + " against " + std::to_string (rb.beat));

    b->read (4, -1, 135, 0); // b changes the tempo
    check (waitFor ([&] { return std::abs (a->read (4, -1, 0, 0).tempo - 135) < 0.01; }, 2000),
           "a tempo change on one reaches the other");
    const auto pa = a->read (4, -1, 0, 0), pb = b->read (4, -1, 0, 0);
    check (std::abs (pa.beat - pb.beat) < 0.01, "and both are on the same beat after it");

    // A launch with others keeps their bar: the requested beat lands on the shared phase.
    const auto launched = a->read (4, 0, 0, 0);
    const auto other = b->read (4, -1, 0, 0);
    check (launched.beat <= 0 && launched.beat > -4.0001
               && std::abs (phase (launched.beat, 4) - phase (other.beat, 4)) < 0.01,
           "a start waits for the shared bar (" + std::to_string (launched.beat) + ")");

    b.reset(); // says goodbye
    check (waitFor ([&] { return a->peers() == 0; }, 1500), "a goodbye is seen at once");
    const auto alone = a->read (4, -1, 0, 0);
    check (std::abs (alone.tempo - 135) < 0.01, "the one left keeps the tempo");

    std::cout << (failures ? std::to_string (failures) + " failed" : std::string ("All passed")) << std::endl;
    return failures ? 1 : 0;
}
