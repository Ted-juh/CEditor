#pragma once
#include <memory>

namespace conspire::perf
{
struct LinkBeat
{
    double tempo, beat;
};

// One audio-thread timeline for the existing transport. startBeat >= 0 requests a
// local launch/seek at that phase. Other participants keep their own play state.
class LinkSession
{
public:
    virtual ~LinkSession() = default;
    virtual LinkBeat read (double quantum, double startBeat, double newTempo, int outputLatencyUs) = 0;
    virtual int peers() const = 0;
};

std::unique_ptr<LinkSession> joinAbletonLink (double initialTempo);
}
