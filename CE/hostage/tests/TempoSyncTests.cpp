// Two of our tempo-sync peers in one process, on this computer's network: they find each other,
// end up in one session, and a tempo change on one reaches the other with the phase kept. Skips
// (77) when the machine gives no multicast at all.

#include <cp/LinkSession.h>
#include "sync/TempoSync.h"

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
    // A slow network: 10 ms after each clock answer before the next request, so a measurement
    // outlasts several announcements. And a re-measure every second, to see a few of them.
    conspire::tempo::testing::answerGapMs = 10;
    conspire::tempo::testing::remeasureMs = 1000;

    auto a = joinTempoSync (120);
    std::this_thread::sleep_for (std::chrono::milliseconds (700)); // a's session is the older one
    auto b = joinTempoSync (90);
    b->read (4, 100, 0, 0); // b's transport starts at beat 100 before it has found anybody

    if (! waitFor ([&] { return a->peers() == 1 && b->peers() == 1; }, 3000))
    {
        std::cout << "  SKIP  the two peers never saw each other (no multicast here?)" << std::endl;
        return 77;
    }
    check (true, "each peer sees the other");

    check (waitFor ([&] { return std::abs (b->read (4, -1, 0, 0).tempo - 120) < 1e-6; }, 2000),
           "the newcomer takes the older session's tempo (120, not its own 90)");

    const auto ra = a->read (4, -1, 0, 0), rb = b->read (4, -1, 0, 0);
    check (std::abs (phase (ra.beat, 4) - phase (rb.beat, 4)) < 0.01,
           "and its phase: " + std::to_string (ra.beat) + " against " + std::to_string (rb.beat));
    check (std::abs (rb.beat - 100) < 4, "while the newcomer's own count carries on near 100 (" + std::to_string (rb.beat) + ")");

    // Re-measuring the session on a slow network finishes, about 50 requests a time, and does not
    // start over on every announcement: in three seconds, b re-measures about twice (a founded the
    // session and does not measure it), and every measurement it starts but the last one finishes.
    namespace t = conspire::tempo::testing;
    const int sentBefore = t::requestsSent.load(), startedBefore = t::measurementsStarted.load(),
              finishedBefore = t::measurementsFinished.load();
    std::this_thread::sleep_for (std::chrono::seconds (3));
    const int sent = t::requestsSent.load() - sentBefore, started = t::measurementsStarted.load() - startedBefore,
              finished = t::measurementsFinished.load() - finishedBefore;
    check (finished >= 1 && started - finished <= 1 && sent <= 55 * started,
           "a slow re-measure finishes and goes quiet (" + std::to_string (started) + " started, " + std::to_string (finished)
               + " finished, " + std::to_string (sent) + " requests in 3 s)");

    // b changes the tempo. A change reaches the network thread on an audio block that finds it
    // free (read() never waits for it), so b goes on reading as an audio thread would: on Windows,
    // where that thread is busy more often, a test that read b once and then only a waited the
    // full two seconds (Michael's PC, 2026-12-29).
    b->read (4, -1, 135, 0);
    check (waitFor ([&] { b->read (4, -1, 0, 0); return std::abs (a->read (4, -1, 0, 0).tempo - 135) < 0.01; }, 2000),
           "a tempo change on one reaches the other");
    const auto pa = a->read (4, -1, 0, 0), pb = b->read (4, -1, 0, 0);
    check (std::abs (phase (pa.beat, 4) - phase (pb.beat, 4)) < 0.01, "and both keep the same phase after it");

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
