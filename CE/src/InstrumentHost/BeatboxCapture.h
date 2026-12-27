#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

namespace conspire::host
{
// A bounded single-producer queue of transient descriptions. No microphone recording is retained.
class BeatboxCapture
{
public:
    struct Hit { double atMs=0; std::array<float,4> shape{}; float peak=0; };
    void start()
    {
        const auto next = ++generation;
        active.store (next);
    }
    void stop() { active.store (0); }
    bool pop(Hit& hit)
    {
        for (;;)
        {
            auto scope = fifo.read (1);
            if (! scope.blockSize1) return false;
            const auto index = (size_t) scope.startIndex1;
            if (sessions[index] == active.load()) { hit = hits[index]; return true; }
        }
    }
    void process(const juce::AudioBuffer<float>& audio,double rate)
    {
        const auto session = active.load();
        if (! session) return;
        if (session != recording || rate != lastRate)
        {
            recording = session;
            lastRate = rate;
            remaining = quiet = 0;
            previous = 0;
            floor = .001f;
        }
        if (audio.getNumChannels() == 0 || ! std::isfinite (rate) || rate <= 0) return;
        const double start=juce::Time::getMillisecondCounterHiRes()-1000.0*audio.getNumSamples()/rate;
        const auto* left = audio.getReadPointer (0);
        const auto* right = audio.getReadPointer (std::min (1, audio.getNumChannels() - 1));
        for(int i=0;i<audio.getNumSamples();++i)
        {
            const auto l = std::isfinite (left[i]) ? left[i] : 0.0f;
            const auto r = std::isfinite (right[i]) ? right[i] : 0.0f;
            if (! remaining) useRight = std::abs (r) > std::abs (l);
            const auto x = useRight ? r : l;
            const auto a = std::abs (x);
            if(!remaining && quiet>0){--quiet;previous=x;continue;}
            if(!remaining)
            {
                if(a<std::max(.015f,4.5f*floor)){floor=.999f*floor+.001f*a;previous=x;continue;}
                window=remaining=juce::jmax(32,(int)(rate*.025));
                peak=sum=diff=early=0;cross=0;at=start+1000.0*i/rate;
            }
            peak=std::max(peak,a);sum+=a;diff+=std::abs(x-previous);
            if(remaining>window*3/4)early+=a;
            if((x>=0)!=(previous>=0))++cross;
            previous=x;
            if(--remaining==0)
            {
                auto scope=fifo.write(1);
                if (scope.blockSize1)
                {
                    sessions[(size_t)scope.startIndex1] = session;
                    hits[(size_t)scope.startIndex1]={at,
                    {diff/std::max(.001f,sum),4.f*early/std::max(.001f,sum),
                     4.f*cross/window,sum/(window*std::max(.001f,peak))},peak};
                }
                quiet=(int)(rate*.05);
            }
        }
    }
private:
    std::atomic<unsigned> active {0};
    unsigned generation = 0, recording = 0; // controlling thread and audio thread respectively
    double lastRate = 0;
    bool useRight = false;
    std::array<unsigned,128> sessions {};
    juce::AbstractFifo fifo{128};
    std::array<Hit,128> hits{};
    int quiet=0,remaining=0,window=0,cross=0;
    float previous=0,floor=.001f,peak=0,sum=0,diff=0,early=0;double at=0;
};
}
