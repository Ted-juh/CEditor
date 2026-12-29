// TempoSync.h — HoSTage's tempo sync (TempoSync.cpp; the session itself is reached through
// conspire::perf::joinTempoSync in cp/LinkSession.h). Only the tests use what is here.

#pragma once

#include <atomic>

namespace conspire::tempo::testing
{
// How often a peer re-measures its own session's clock (30 s), the pause after each clock answer
// before the next request (none: a test makes the network slow with it), and every clock request
// sent so far, and every clock measurement started and finished, by every peer in the process.
inline std::atomic<int> remeasureMs { 30000 };
inline std::atomic<int> answerGapMs { 0 };
inline std::atomic<int> requestsSent { 0 };
inline std::atomic<int> measurementsStarted { 0 };
inline std::atomic<int> measurementsFinished { 0 };
}
