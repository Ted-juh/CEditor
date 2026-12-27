#pragma once
#include "BeatboxCapture.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace conspire::host
{
// One live input's session-only pedal looper and muting tuner. Allocation and pitch
// analysis happen on the controlling thread. Stored audio never enters the rack document.
class InputPerformanceTools
{
    enum Mode { empty, record, play, overdub, stopped };
    juce::SpinLock loopLock, pitchLock;
    juce::AudioBuffer<float> loop;
    int length=0,pos=0;
    Mode mode=empty;
    std::atomic<double> rate {48000};
    std::atomic<bool> tuning {false};
    using PitchWindow = std::array<float,1024>;
    using StereoWindow = std::array<PitchWindow,2>;
    StereoWindow pitch {}, ready {};
    int pitchPos=0,decimation=0;
    std::atomic<unsigned> tuneEpoch {1};
    unsigned captureEpoch=0, readyEpoch=0, displayedEpoch=0, frame=0, readFrame=0;
    double readyPitchRate=0;
    float detected=0;

    // Meter polling must never contend with the callback that plays the loop.
    // Publish duration in microseconds and mode together once per update.
    std::atomic<uint64_t> loopStatus {0};
    void publishLoopStatus()
    {
        const double hz = rate.load();
        const auto micros = hz > 0 ? static_cast<uint64_t> (std::llround (length * 1.0e6 / hz)) : 0;
        loopStatus.store ((micros << 3) | static_cast<unsigned> (mode));
    }

    static float frequency (StereoWindow& channels, double hz)
    {
        double strongest = 0;
        const PitchWindow* best = nullptr;
        for (auto& samples : channels)
        {
            double sum = 0, energy = 0;
            for (auto x : samples) sum += x;
            const auto mean = static_cast<float> (sum / samples.size());
            for (auto& x : samples)
            {
                x -= mean;
                energy += static_cast<double> (x) * x;
            }
            if (energy > strongest) { strongest = energy; best = &samples; }
        }
        if (strongest < 1.e-5 || ! best) return 0;
        const auto& samples = *best;
        const int first = std::max (1, static_cast<int> (hz / 2000) - 1);
        const int last = std::min (512, static_cast<int> (std::ceil (hz / 28)) + 1);
        double prev = 0, prev2 = 0;
        for (int lag = first; lag <= last; ++lag)
        {
            double cross=0, a=0, b=0;
            for (int i=0; i<512; ++i)
            {
                const double x=samples[i], y=samples[i+lag];
                cross+=x*y; a+=x*x; b+=y*y;
            }
            if (a < 1.e-5) return 0;
            const double c = cross / std::sqrt (std::max (1.e-20, a*b));
            // A peak needs two measured neighbours. The first lag is often already
            // highly correlated for bass notes, while still on the downward slope.
            if (lag >= first+2 && prev > .85 && prev >= prev2 && c < prev)
            {
                const auto correction = .5 * (prev2-c) / (prev2-2*prev+c);
                return static_cast<float> (hz / (lag-1 + juce::jlimit (-.5,.5,correction)));
            }
            prev2=prev; prev=c;
        }
        return 0;
    }
public:
    BeatboxCapture beatbox;
    void prepare(double sampleRate)
    {
        const juce::SpinLock::ScopedLockType guard(loopLock);
        const double nextRate = std::isfinite (sampleRate) && sampleRate > 0 ? sampleRate : 0;
        if (rate.exchange (nextRate) != nextRate) { mode=empty; pos=length=0; }
        ++tuneEpoch;
        publishLoopStatus();
    }
    void command(const juce::String& name)
    {
        if(name=="tune" || name=="endTune")
        {
            if (name == "tune" && !tuning.load()) ++tuneEpoch;
            tuning.store (name == "tune");
            return;
        }
        juce::AudioBuffer<float> fresh;
        const auto captureRate = rate.load();
        if (name == "record")
        {
            if (captureRate <= 0 || (loopStatus.load() & 7) == record) return;
            fresh.setSize (2, std::max (1, juce::roundToInt (std::min (192000.,captureRate)*60)));
        }
        const juce::SpinLock::ScopedLockType guard(loopLock);
        if(name=="record" && captureRate==rate.load()){loop=std::move(fresh);mode=record;pos=length=0;}
        else if(name=="clear"){loop=std::move(fresh);mode=empty;pos=length=0;}
        else if(name=="stop"){mode=length?stopped:empty;pos=0;}
        else if(name=="play" && length){if(mode==record || mode==stopped) pos=0;mode=play;}
        else if(name=="overdub" && length){if(mode==record || mode==stopped) pos=0;mode=overdub;}
        publishLoopStatus();
    }
    void process(juce::AudioBuffer<float>& audio)
    {
        beatbox.process(audio,rate.load());
        if(tuning && audio.getNumChannels())
        {
            const auto epoch = tuneEpoch.load();
            if (epoch != captureEpoch) { captureEpoch=epoch; pitchPos=decimation=0; }
            const double hz = rate.load();
            const int stride=juce::jmax(1,juce::roundToInt(hz/12000.));
            for(int n=0;n<audio.getNumSamples();++n)
                if(++decimation>=stride)
                {
                    decimation=0;
                    for (int ch=0; ch<2; ++ch)
                    {
                        const auto sample=audio.getSample (std::min (ch,audio.getNumChannels()-1),n);
                        pitch[ch][pitchPos]=std::isfinite (sample) ? sample : 0.f;
                    }
                    if(++pitchPos==(int)pitch[0].size())
                    {
                        pitchPos=0;
                        const juce::SpinLock::ScopedTryLockType guard(pitchLock);
                        if(guard.isLocked()){ready=pitch; readyEpoch=epoch; readyPitchRate=hz/stride; ++frame;}
                    }
                }
            audio.clear();
            return;
        }
        const juce::SpinLock::ScopedTryLockType guard(loopLock);
        if(!guard.isLocked() || mode==empty || mode==stopped || audio.getNumChannels()==0) return;
        const bool recording = mode == record;
        for(int n=0;n<audio.getNumSamples();++n)
        {
            const float inputSamples[] = { audio.getSample (0,n), audio.getSample (std::min (1,audio.getNumChannels()-1),n) };
            for(int ch=0;ch<2;++ch)
            {
                const auto input=inputSamples[ch];
                if(mode==record) loop.setSample(ch,pos,input);
                else
                {
                    const auto mix=loop.getSample(ch,pos)+input;
                    if (ch < audio.getNumChannels()) audio.setSample(ch,n,mix);
                    if(mode==overdub) loop.setSample(ch,pos,mix);
                }
            }
            ++pos;
            if(mode==record)
            {
                length=pos;
                if(pos==loop.getNumSamples()){mode=play;pos=0;}
            }
            else if(pos==length) pos=0;
        }
        if (recording) publishLoopStatus();
    }
    juce::var state()
    {
        auto* data=new juce::DynamicObject();
        const auto status = loopStatus.load();
        const char* names[]={"Empty","Recording","Playing","Overdubbing","Stopped"};
        data->setProperty ("mode", names[status & 7]);
        data->setProperty ("seconds", static_cast<double> (status >> 3) / 1.0e6);
        const bool active = tuning.load();
        data->setProperty ("tuning", active);
        if (active)
        {
            const auto epoch = tuneEpoch.load();
            if (displayedEpoch != epoch) { detected=0; displayedEpoch=epoch; }
            StereoWindow samples;
            double sampleRate=0;
            {
                const juce::SpinLock::ScopedLockType guard(pitchLock);
                if (readyEpoch == epoch && frame != readFrame)
                {
                    samples=ready; readFrame=frame; sampleRate=readyPitchRate;
                }
            }
            if (sampleRate > 0) detected=frequency (samples, sampleRate);
            data->setProperty ("frequency", detected);
        }
        return juce::var(data);
    }
};
}
