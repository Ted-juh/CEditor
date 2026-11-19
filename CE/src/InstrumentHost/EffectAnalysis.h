#pragma once
#include <array>
#include <juce_audio_basics/juce_audio_basics.h>

namespace ceditor::host
{
// The audio callback samples a short stereo window ten times per second. The reader does
// the frequency and dynamics calculations. Neither side can hold up the audio callback.
class EffectAnalysis
{
    static constexpr int length = 1024;
    using Stereo = std::array<std::array<float,length>,2>;
    struct Window { Stereo input {}, output {}; double rate=48000; };
    Window capture, published;
    juce::SpinLock lock;
    int position=0,skip=0,offset=0,count=0;
    unsigned generation=0, lastRead=0;
    juce::var cached;
    std::array<float,40> inHistory {},outHistory {};
    int historyIndex=0;
    float ringing=0,lastTail=0;
    bool hasSignal=false;

    template <typename T>
    void copy(const juce::AudioBuffer<T>& buffer,Stereo& dest)
    {
        for (int ch=0;ch<2 && buffer.getNumChannels();++ch)
            std::copy_n(buffer.getReadPointer(juce::jmin(ch,buffer.getNumChannels()-1),offset),count,
                        dest[(size_t)ch].begin()+position);
    }
    struct Stats { float rms=0, peak=0, width=0, brightness=0; std::array<float,8> bands {}; };
    static Stats analyse(const Stereo& audio,double rate)
    {
        Stats s;
        double power=0,side=0,slope=0;
        for (int i=0;i<length;++i)
        {
            const float l=audio[0][i], r=audio[1][i];
            power+=l*l+r*r;
            side+=(l-r)*(l-r)*.5;
            s.peak=std::max({s.peak,std::abs(l),std::abs(r)});
            if(i) for(const auto& ch:audio) slope+=(ch[i]-ch[i-1])*(ch[i]-ch[i-1]);
        }
        s.rms=(float)std::sqrt(power/(length*2));
        if(power>1.e-12) { s.width=(float)std::sqrt(side/power); s.brightness=(float)std::sqrt(slope/power); }
        // Octave-spaced spectral samples use both channels, including out-of-phase material.
        for(int k=0;k<8;++k)
        {
            const double freq=62.5*(1<<k);
            if(freq>=rate*.5) continue;
            const double coeff=2*std::cos(juce::MathConstants<double>::twoPi*freq/rate);
            double energy=0;
            for(const auto& ch:audio)
            {
                double a=0,b=0;
                for(const auto value:ch){const auto next=value+coeff*a-b;b=a;a=next;}
                energy+=a*a+b*b-coeff*a*b;
            }
            s.bands[k]=(float)(std::sqrt(std::max(0.,2*energy))/length);
        }
        return s;
    }
public:
    void prepare(double rate)
    {
        capture.rate=rate;
        position=skip=count=0;
    }
    template <typename T> void before(const juce::AudioBuffer<T>& audio)
    {
        offset=std::min(skip,audio.getNumSamples());
        skip-=offset;
        count=std::min(length-position,audio.getNumSamples()-offset);
        copy(audio,capture.input);
    }
    template <typename T> void after(const juce::AudioBuffer<T>& audio)
    {
        copy(audio,capture.output);
        position+=count;
        if(position<length) return;
        const juce::SpinLock::ScopedTryLockType hold(lock);
        if(hold.isLocked()){ published=capture; ++generation; }
        position=0;
        skip=std::max(0,juce::roundToInt(capture.rate*.1)-length-(audio.getNumSamples()-offset-count));
    }
    juce::var reading()
    {
        Window frame;
        unsigned current;
        {
            const juce::SpinLock::ScopedLockType hold(lock);
            current=generation;
            if(current==lastRead) return cached;
            frame=published;
        }
        const int elapsed=(int)std::min(current-lastRead,40u);
        lastRead=current;
        const auto in=analyse(frame.input,frame.rate),out=analyse(frame.output,frame.rate);
        const auto db=[](float v){return juce::Decibels::gainToDecibels(v,-90.f);};
        const float gain=db(out.rms)-db(in.rms);
        const float tone=db(out.brightness)-db(in.brightness);
        const float squash=(db(in.peak)-db(in.rms))-(db(out.peak)-db(out.rms));
        const float width=100*(out.width-in.width);
        if(in.peak>.001f){hasSignal=true;ringing=0;}
        else if(hasSignal && out.peak>.001f){ringing+=elapsed*.1f;lastTail=ringing;}
        else hasSignal=false;
        auto* o=new juce::DynamicObject();
        for(int i=0;i<elapsed;++i)
        {
            inHistory[historyIndex]=in.rms;
            outHistory[historyIndex]=out.rms;
            historyIndex=(historyIndex+1)%40;
        }
        const auto array=[&](const auto& values,int start)
        {
            juce::Array<juce::var> data;
            for(size_t i=0;i<values.size();++i) data.add(db(values[(start+i)%values.size()]));
            return juce::var(data);
        };
        o->setProperty("input",db(in.rms));o->setProperty("output",db(out.rms));
        o->setProperty("gain",gain);o->setProperty("tone",tone);o->setProperty("squash",squash);
        o->setProperty("width",width);o->setProperty("tail",lastTail);
        o->setProperty("inputBands",array(in.bands,0));o->setProperty("outputBands",array(out.bands,0));
        o->setProperty("inputHistory",array(inHistory,historyIndex));o->setProperty("outputHistory",array(outHistory,historyIndex));
        juce::String label="Unchanged";
        if(in.peak<.001f && out.peak<.001f) label="Silent";
        else if(ringing>0) label="Tail "+juce::String(ringing,1)+" s";
        else if(squash>2) label="Squash "+juce::String(squash,1)+" dB";
        else if(std::abs(gain)>1) label="Gain "+juce::String(gain,1)+" dB";
        else if(std::abs(tone)>1) label=tone>0?"Brighter":"Darker";
        else if(std::abs(width)>5) label=width>0?"Wider":"Narrower";
        o->setProperty("label",label);
        cached=juce::var(o);
        return cached;
    }
};
}
