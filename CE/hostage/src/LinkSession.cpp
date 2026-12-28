#include <cp/LinkSession.h>
#include <ableton/Link.hpp>
#include <chrono>

namespace conspire::perf
{
namespace
{
class AbletonSession final : public LinkSession
{
public:
    explicit AbletonSession (double tempo) : link (tempo) { link.enable (true); }
    LinkBeat read (double quantum, double startBeat, double newTempo, int outputLatencyUs) override
    {
        const auto time = link.clock().micros() + std::chrono::microseconds (outputLatencyUs);
        auto state = link.captureAudioSessionState();
        if (newTempo > 0) state.setTempo (newTempo, time);
        if (startBeat >= 0) state.requestBeatAtTime (startBeat, time, quantum);
        if (newTempo > 0 || startBeat >= 0) link.commitAudioSessionState (state);
        return { state.tempo(), state.beatAtTime (time, quantum) };
    }
    int peers() const override { return static_cast<int> (link.numPeers()); }
private:
    ableton::Link link;
};
}
std::unique_ptr<LinkSession> joinAbletonLink (double tempo) { return std::make_unique<AbletonSession> (tempo); }
}
