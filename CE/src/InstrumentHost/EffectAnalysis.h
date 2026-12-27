#pragma once
#include <algorithm>
#include <array>
#include <juce_audio_basics/juce_audio_basics.h>

namespace conspire::host
{
// The audio callback samples a short stereo window ten times per second. The reader does
// the frequency and dynamics calculations. Neither side can hold up the audio callback.
class EffectAnalysis
{
    static constexpr int length = 1024;
    using Stereo = std::array<std::array<float,length>,2>;
    struct Window { Stereo input {}, output {}; double rate=48000; };
    struct Level { float rms = 0, peak = 0; };
    static constexpr int historySize = 40;
    struct Stream
    {
        Stereo samples {};
        std::array<Level,historySize> levels {};
        int position = 0, skip = 0;
        uint64_t windows = 0;

        template<typename T, typename Fn>
        void capture (const juce::AudioBuffer<T>& buffer, int interval, Fn completed)
        {
            for (int offset = 0; offset < buffer.getNumSamples();)
            {
                const int ignored = std::min (skip, buffer.getNumSamples() - offset);
                offset += ignored;
                skip -= ignored;
                const int count = std::min (length-position, buffer.getNumSamples()-offset);
                for (int ch = 0; ch < 2; ++ch)
                {
                    auto* dest = samples[ch].data() + position;
                    if (buffer.getNumChannels() == 0) std::fill_n (dest, count, 0.f);
                    else
                    {
                        // The analysis is in float whatever the host processes in; said outright, since
                        // std::copy_n narrowed a double buffer silently and MSVC warned (C4244) in every
                        // target that compiles the rack.
                        const auto* source = buffer.getReadPointer (std::min (ch,buffer.getNumChannels()-1),offset);
                        std::transform (source, source + count, dest, [] (T value) { return static_cast<float> (value); });
                    }
                }
                offset += count;
                position += count;
                if (position < length) continue;

                double energy = 0;
                float peak = 0;
                for (const auto& channel : samples)
                    for (const auto sample : channel)
                    {
                        energy += (double) sample * sample;
                        peak = std::max (peak, std::abs (sample));
                    }
                levels[windows % historySize] = { (float) std::sqrt (energy/(2*length)), peak };
                completed (windows++);
                position = 0;
                skip = interval-length;
            }
        }
    };
    Stream input, output;
    Stereo inputSpectrum {};
    Window published;
    juce::SpinLock lock;
    int interval = 4800;
    double sampleRate = 48000;
    uint64_t generation = 0, lastRead = 0;
    juce::var cached;
    struct History
    {
        std::array<float,historySize> input {}, output {};
        int next = 0;
        float ringing = 0, lastTail = 0;
    };
    History history, publishedHistory;
    bool hasSignal = false, hasWindow = false;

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
        sampleRate = rate > 0 ? rate : 48000;
        interval = std::max (length, juce::roundToInt (sampleRate * .1));
        input.position = input.skip = output.position = output.skip = 0;
        input.windows = output.windows = 0;
        hasSignal = false;
        history = {};
        const juce::SpinLock::ScopedLockType guard (lock);
        hasWindow = false;
        ++generation;
    }
    template <typename T> void before(const juce::AudioBuffer<T>& audio)
    {
        input.capture (audio, interval, [&](uint64_t) { inputSpectrum = input.samples; });
    }
    template <typename T> void after(const juce::AudioBuffer<T>& audio)
    {
        output.capture (audio, interval, [&](uint64_t sequence)
        {
            if (input.windows - sequence > historySize) return;
            const int index = (int) (sequence % historySize);
            const auto in = input.levels[index], out = output.levels[index];
            history.input[index] = in.rms;
            history.output[index] = out.rms;
            history.next = (index+1) % historySize;
            if (in.peak > .001f) { hasSignal = true; history.ringing = 0; }
            else if (hasSignal && out.peak > .001f)
            {
                history.ringing += (float) (interval/sampleRate);
                history.lastTail = history.ringing;
            }
            else { hasSignal = false; history.ringing = 0; }

            // Only the final complete pair in this callback needs a spectrum.
            if (sequence+1 != input.windows) return;
            const juce::SpinLock::ScopedTryLockType guard (lock);
            if (!guard.isLocked()) return;
            published.input = inputSpectrum;
            published.output = output.samples;
            published.rate = sampleRate;
            publishedHistory = history;
            hasWindow = true;
            ++generation;
        });
    }
    juce::var reading()
    {
        Window frame;
        History levels;
        {
            const juce::SpinLock::ScopedLockType guard (lock);
            if (!hasWindow) return {};
            if (generation == lastRead) return cached;
            lastRead = generation;
            frame = published;
            levels = publishedHistory;
        }
        const auto in=analyse(frame.input,frame.rate),out=analyse(frame.output,frame.rate);
        const auto db=[](float v){return juce::Decibels::gainToDecibels(v,-90.f);};
        const float gain=db(out.rms)-db(in.rms);
        const float tone=db(out.brightness)-db(in.brightness);
        const float squash=(db(in.peak)-db(in.rms))-(db(out.peak)-db(out.rms));
        const float width=100*(out.width-in.width);
        auto* o=new juce::DynamicObject();
        const auto array=[&](const auto& values,int start)
        {
            juce::Array<juce::var> data;
            for(size_t i=0;i<values.size();++i) data.add(db(values[(start+i)%values.size()]));
            return juce::var(data);
        };
        o->setProperty("input",db(in.rms));o->setProperty("output",db(out.rms));
        o->setProperty("gain",gain);o->setProperty("tone",tone);o->setProperty("squash",squash);
        o->setProperty("width",width);o->setProperty("tail",levels.lastTail);
        o->setProperty("inputBands",array(in.bands,0));o->setProperty("outputBands",array(out.bands,0));
        o->setProperty("inputHistory",array(levels.input,levels.next));o->setProperty("outputHistory",array(levels.output,levels.next));
        juce::String label="Unchanged";
        if(in.peak<.001f && out.peak<.001f) label="Silent";
        else if(levels.ringing>0) label="Tail "+juce::String(levels.ringing,1)+" s";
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
