#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <cmath>

namespace conspire::host
{
struct MasterEqSettings
{
    bool enabled = false;
    float output = 0;
    std::array<float, 4> frequency { 100, 500, 2500, 10000 };
    std::array<float, 4> gain {};
    std::array<float, 4> q { 0.707f, 1, 1, 0.707f };

    using Curve = std::array<float, 32>;
    inline static constexpr std::array<int, 8> centres {63,125,250,500,1000,2000,4000,8000};
    inline static constexpr std::array<const char*, 5> presets {"Flat","Warm","Presence","User 1","User 2"};
    bool graphic = false;
    Curve graphicGain {};
    std::array<Curve, 2> userCurves {};
    int preset = 0; // -1 denotes a manually edited curve

    int bandCount = 8, bank = 0;
    struct SavedSize
    {
        Curve gain {};
        std::array<Curve, 2> users {};
        int preset = 0;
        bool visited = false;
    };
    std::array<SavedSize, 4> sizes {};
    static int sizeIndex(int n) { return n == 4 ? 0 : n == 8 ? 1 : n == 16 ? 2 : 3; }
    static int hz(int count, int i)
    {
        constexpr int broad[] {120,450,2200,6500};
        constexpr int fine[] {25,40,63,100,160,250,400,630,1000,1600,2500,4000,6300,10000,12500,16000};
        constexpr int third[] {16,20,25,32,40,50,63,80,100,125,160,200,250,315,400,500,630,800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000,10000,12500,16000,20000};
        return count==4 ? broad[i] : count==8 ? centres[i] : count==16 ? fine[i] : third[i];
    }

    static Curve interpolate(const Curve& old, int from, int to)
    {
        Curve result {};
        for (int i=0; i<to; ++i)
        {
            const int f=hz(to,i);
            int hi=0;
            while (hi<from-1 && hz(from,hi)<f) ++hi;
            const int lo=juce::jmax(0,hi-1);
            const double t=lo==hi ? 0.0 : juce::jlimit(0.0,1.0,
                std::log(double(f)/hz(from,lo))/std::log(double(hz(from,hi))/hz(from,lo)));
            result[i]=float(std::round(2*(old[lo]+t*(old[hi]-old[lo])))/2);
        }
        return result;
    }

    void selectSize(int count)
    {
        if (count==bandCount || (count!=4 && count!=8 && count!=16 && count!=32)) return;
        sizes[sizeIndex(bandCount)]={graphicGain,userCurves,preset,true};
        auto& next=sizes[sizeIndex(count)];
        if (!next.visited)
        {
            next.gain=interpolate(graphicGain,bandCount,count);
            for(int i=0;i<2;++i) next.users[i]=interpolate(userCurves[i],bandCount,count);
            next.preset=preset;
        }
        graphicGain=next.gain; userCurves=next.users; preset=next.preset;
        bandCount=count; bank=0;
    }

    Curve curveFor(int index) const
    {
        if(index==1) return interpolate({3,2,1,0,0,-1,-2,-2},8,bandCount);
        if(index==2) return interpolate({-2,-1,0,0,1,2,3,1},8,bandCount);
        if(index>=3 && index<=4) return userCurves[index-3];
        return {};
    }

    static juce::var curveVar(const Curve& curve,int count=8)
    {
        juce::Array<juce::var> values;
        for (int i=0;i<count;++i) values.add(curve[i]);
        return values;
    }

    static void readCurve(const juce::var& data,Curve& curve)
    {
        if(auto* values=data.getArray())
            for(int i=0;i<juce::jmin(32,values->size());++i)
            {
                const float v=(float)(double)(*values)[i];
                if(std::isfinite(v)) curve[i]=juce::jlimit(-12.0f,12.0f,v);
            }
    }

    juce::var toVar() const
    {
        auto* value = new juce::DynamicObject();
        value->setProperty ("enabled", enabled);
        value->setProperty ("output", output);
        value->setProperty ("mode", graphic ? "graphic" : "parametric");
        value->setProperty ("graphicGain", curveVar(graphicGain,bandCount));
        value->setProperty ("user1", curveVar(userCurves[0],bandCount));
        value->setProperty ("user2", curveVar(userCurves[1],bandCount));
        value->setProperty ("graphicPreset", preset);
        value->setProperty("bandCount",bandCount);
        value->setProperty("eqBank",bank);
        juce::Array<juce::var> history;
        for(int i=0;i<4;++i)
        {
            const auto& saved=sizes[i];
            if(!saved.visited || (4<<i)==bandCount) continue;
            auto* entry=new juce::DynamicObject();
            entry->setProperty("count",4<<i);
            entry->setProperty("gain",curveVar(saved.gain,4<<i));
            entry->setProperty("user1",curveVar(saved.users[0],4<<i));
            entry->setProperty("user2",curveVar(saved.users[1],4<<i));
            entry->setProperty("preset",saved.preset);
            history.add(entry);
        }
        value->setProperty("sizeHistory",history);
        juce::Array<juce::var> bands;
        for (int i = 0; i < 4; ++i)
        {
            auto* band = new juce::DynamicObject();
            band->setProperty ("frequency", frequency[i]);
            band->setProperty ("gain", gain[i]);
            band->setProperty ("q", q[i]);
            bands.add (band);
        }
        value->setProperty ("bands", bands);
        return value;
    }

    void update (const juce::var& value)
    {
        const auto read = [] (const juce::var& v, const char* key, float old, float lo, float hi)
        {
            const auto n = (float) (double) v.getProperty (key, old);
            return std::isfinite (n) ? juce::jlimit (lo, hi, n) : old;
        };
        graphic = value.getProperty("mode", graphic ? "graphic" : "parametric").toString() == "graphic";
        selectSize((int)value.getProperty("bandCount",bandCount));
        bank=juce::jlimit(0,(bandCount-1)/8,(int)value.getProperty("eqBank",bank));
        if(const auto* history=value["sizeHistory"].getArray())
        {
            sizes={};
            for(const auto& entry:*history)
            {
                const int n=(int)entry["count"];
                if(n!=4 && n!=8 && n!=16 && n!=32) continue;
                auto& saved=sizes[sizeIndex(n)];
                readCurve(entry["gain"],saved.gain);
                readCurve(entry["user1"],saved.users[0]); readCurve(entry["user2"],saved.users[1]);
                saved.preset=juce::jlimit(-1,4,(int)entry["preset"]); saved.visited=true;
            }
        }
        if (value.hasProperty("graphicGain"))
        {
            readCurve(value["graphicGain"], graphicGain);
            preset = -1;
        }
        const auto bandIndex = (int)value.getProperty("graphicBand",-1);
        if (juce::isPositiveAndBelow(bandIndex,bandCount) && value.hasProperty("gainDb"))
        {
            graphicGain[bandIndex] = read(value,"gainDb",graphicGain[bandIndex],-12,12);
            preset = -1;
        }
        readCurve(value["user1"], userCurves[0]);
        readCurve(value["user2"], userCurves[1]);
        preset = juce::jlimit(-1,4,(int)value.getProperty("graphicPreset",preset));
        const int load = (int)value.getProperty("loadGraphicPreset",-1);
        const int save = (int)value.getProperty("saveGraphicPreset",-1);
        if (load >= 0 && load < 5) { graphicGain = curveFor(load); preset = load; }
        if (save == 3 || save == 4) { userCurves[save-3] = graphicGain; preset = save; }
        enabled = (bool) value.getProperty ("enabled", enabled);
        output = read (value, "output", output, -24, 12);
        const auto bandValues = value.getProperty ("bands", {});
        if (const auto* bands = bandValues.getArray())
            for (int i = 0; i < juce::jmin (4, bands->size()); ++i)
            {
                frequency[i] = read ((*bands)[i], "frequency", frequency[i], 20, 20000);
                gain[i] = read ((*bands)[i], "gain", gain[i], -18, 18);
                q[i] = read ((*bands)[i], "q", q[i], 0.2f, 10);
            }
    }
};

// Fixed stereo filter state. Parameter changes are published from the message thread.
// The callback uses bounded reads and smooths parameters without allocating or locking.
class MasterEqDSP
{
public:
    void set (const MasterEqSettings& s)
    {
        revision.fetch_add (1);
        for (int stage=0;stage<stages;++stage)
        {
            const bool broad=s.graphic && s.bandCount==4;
            const bool shelfLayout=!s.graphic || broad;
            const int band=shelfLayout ? (stage==stages-1 ? 3 : juce::jmin(stage,2))
                                       : juce::jlimit(0,s.bandCount-1,stage-1);
            const bool used=shelfLayout ? stage<=2 || stage==stages-1 : stage>=1 && stage<=s.bandCount;
            const float width=s.bandCount==4 ? 0.707f : s.bandCount==8 ? 1.414f : s.bandCount==16 ? 2.2f : 4.32f;
            parameters[stage*3].store(s.graphic ? (float)s.hz(s.bandCount,band) : s.frequency[band]);
            parameters[stage*3+1].store(used ? (s.graphic ? s.graphicGain[band] : s.gain[band]) : 0.0f);
            parameters[stage*3+2].store(s.graphic ? width : s.q[band]);
        }
        parameters[stages*3].store(s.enabled ? 1.0f : 0.0f);
        parameters[stages*3+1].store(s.output);
        revision.fetch_add (1);
    }

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        read();
        current = target;
        states = {};
        lastFilterParams.fill(-1.0f);
    }

    void process (juce::AudioBuffer<float>& audio)
    {
        juce::ScopedNoDenormals denormals;
        read();
        if (rate <= 0) return;
        for (int start = 0; start < audio.getNumSamples(); start += 32)
        {
            const int count = juce::jmin (32, audio.getNumSamples() - start);
            const auto blend = (float) (1.0 - std::exp (-count / (rate * 0.02)));
            for (int i = 0; i < parameterCount; ++i) {
                const auto next = current[i] + blend * (target[i] - current[i]);
                current[i] = next == current[i] || std::abs(next-target[i]) < 0.00001f ? target[i] : next;
            }

            std::array<int,stages> active;
            int activeCount=0;
            for (int b = 0; b < stages; ++b)
            {
                const auto k = 3*b;
                if(current[k+1]==0) { states[0][b]={}; states[1][b]={}; continue; }
                active[activeCount++]=b;
                if (lastFilterParams[k] == current[k] && lastFilterParams[k+1] == current[k+1]
                    && lastFilterParams[k+2] == current[k+2]) continue;
                for (int j=0;j<3;++j) lastFilterParams[k+j]=current[k+j];
                const double frequency = juce::jlimit (1.0, rate * 0.45, (double) current[b * 3]);
                const double gain = std::pow (10.0, current[b * 3 + 1] / 20.0);
                const double q = juce::jmax (0.2, (double) current[b * 3 + 2]);
                coefficients[b] = b == 0 ? juce::IIRCoefficients::makeLowShelf (rate, frequency, q, gain)
                                : b == stages-1 ? juce::IIRCoefficients::makeHighShelf (rate, frequency, q, gain)
                                         : juce::IIRCoefficients::makePeakFilter (rate, frequency, q, gain);
            }
            const auto output = (float) std::pow (10.0, current[stages*3+1] / 20.0);
            for (int ch = 0; ch < juce::jmin (2, audio.getNumChannels()); ++ch)
                for (int n = start; n < start + count; ++n)
                {
                    const float dry = audio.getSample (ch, n);
                    double wet = dry;
                    for (int j=0;j<activeCount;++j)
                    {
                        const int b=active[j];
                        const auto* c = coefficients[b].coefficients;
                        auto& z = states[ch][b];
                        const double y = c[0] * wet + z[0];
                        z[0] = c[1] * wet - c[3] * y + z[1];
                        z[1] = c[2] * wet - c[4] * y;
                        wet = y;
                    }
                    audio.setSample (ch, n, dry + current[stages*3] * ((float) wet * output - dry));
                }
        }
    }

private:
    static constexpr int stages=34, parameterCount=stages*3+2;
    void read()
    {
        const auto before = revision.load();
        if (before & 1) return;
        std::array<float, parameterCount> values;
        for (int i = 0; i < parameterCount; ++i) values[i] = parameters[i].load();
        if (revision.load() == before) target = values;
    }
    std::array<std::atomic<float>, parameterCount> parameters {};
    std::atomic<unsigned> revision { 0 };
    std::array<float, parameterCount> target {}, current {};
    std::array<std::array<std::array<double, 2>, stages>, 2> states {};
    std::array<juce::IIRCoefficients,stages> coefficients {};
    std::array<float,stages*3> lastFilterParams {};
    double rate = 0;
};
}
