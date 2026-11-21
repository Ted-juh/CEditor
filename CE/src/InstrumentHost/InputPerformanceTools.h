#pragma once
#include "BeatboxCapture.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace ceditor::host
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
    std::array<float,1024> pitch {},ready {};
    int pitchPos=0,decimation=0;
    unsigned frame=0,readFrame=0;
    float detected=0;
public:
    BeatboxCapture beatbox;
    void prepare(double sampleRate)
    {
        rate.store(sampleRate);
        const juce::SpinLock::ScopedLockType guard(loopLock);
        mode=empty;pos=length=0;tuning=false;pitchPos=decimation=0;
    }
    void command(const juce::String& name)
    {
        if(name=="tune" || name=="endTune"){tuning=name=="tune";return;}
        juce::AudioBuffer<float> fresh;
        if(name=="record") fresh.setSize(2,juce::roundToInt(std::min(192000.,rate.load())*60));
        const juce::SpinLock::ScopedLockType guard(loopLock);
        if(name=="record"){loop=std::move(fresh);mode=record;pos=length=0;}
        else if(name=="clear"){loop=std::move(fresh);mode=empty;pos=length=0;}
        else if(name=="stop"){mode=length?stopped:empty;pos=0;}
        else if(name=="play" && length){if(mode==record || mode==stopped) pos=0;mode=play;}
        else if(name=="overdub" && length){if(mode==record || mode==stopped) pos=0;mode=overdub;}
    }
    void process(juce::AudioBuffer<float>& audio)
    {
        beatbox.process(audio,rate.load());
        if(tuning && audio.getNumChannels())
        {
            const int stride=juce::jmax(1,juce::roundToInt(rate.load()/12000.));
            for(int n=0;n<audio.getNumSamples();++n)
                if(++decimation>=stride)
                {
                    decimation=0;
                    pitch[pitchPos++]=audio.getSample(0,n);
                    if(pitchPos==(int)pitch.size())
                    {
                        pitchPos=0;
                        const juce::SpinLock::ScopedTryLockType guard(pitchLock);
                        if(guard.isLocked()){ready=pitch;++frame;}
                    }
                }
            audio.clear();
            return;
        }
        const juce::SpinLock::ScopedTryLockType guard(loopLock);
        if(!guard.isLocked() || mode==empty || mode==stopped) return;
        for(int n=0;n<audio.getNumSamples();++n)
        {
            for(int ch=0;ch<juce::jmin(2,audio.getNumChannels());++ch)
            {
                const auto input=audio.getSample(ch,n);
                if(mode==record) loop.setSample(ch,pos,input);
                else
                {
                    const auto mix=loop.getSample(ch,pos)+input;
                    audio.setSample(ch,n,mix);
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
    }
    juce::var state()
    {
        auto* data=new juce::DynamicObject();
        {
            const juce::SpinLock::ScopedLockType guard(loopLock);
            const char* names[]={"Empty","Recording","Playing","Overdubbing","Stopped"};
            data->setProperty("mode",names[mode]);
            data->setProperty("seconds",length/rate.load());
        }
        data->setProperty("tuning",tuning.load());
        if(tuning)
        {
            std::array<float,1024> samples;
            bool fresh=false;
            {
                const juce::SpinLock::ScopedLockType guard(pitchLock);
                if(frame!=readFrame){samples=ready;readFrame=frame;fresh=true;}
            }
            if(fresh)
            {
                const double hz=rate.load()/juce::jmax(1,juce::roundToInt(rate.load()/12000.));
                double prev=0,prev2=0;
                detected=0;
                for(int lag=juce::jmax(2,(int)(hz/2000));lag<juce::jmin(512,(int)(hz/28));++lag)
                {
                    double cross=0,a=0,b=0;
                    for(int i=0;i<512;++i){const float x=samples[i],y=samples[i+lag];cross+=x*y;a+=x*x;b+=y*y;}
                    if(a<1.e-5) break;
                    const double c=cross/std::sqrt(juce::jmax(1.e-20,a*b));
                    if(prev>.85 && prev>=prev2 && c<prev)
                    {
                        const auto correction=.5*(prev2-c)/(prev2-2*prev+c);
                        detected=(float)(hz/(lag-1+juce::jlimit(-.5,.5,correction)));break;
                    }
                    prev2=prev;prev=c;
                }
            }
            data->setProperty("frequency",detected);
        }
        return juce::var(data);
    }
};
}
