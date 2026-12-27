#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <cmath>

namespace conspire::host
{
struct ChannelStripSettings
{
    bool highPass = false, gate = false, equalizer = false, compressor = false;
    float highPassHz = 80, gateDb = -50, thresholdDb = -18, ratio = 4;
    std::array<float,4> hz {100, 500, 2500, 10000}, gain {};

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("highPass", highPass);
        obj->setProperty ("highPassHz", highPassHz);
        obj->setProperty ("gate", gate);
        obj->setProperty ("gateDb", gateDb);
        obj->setProperty ("equalizer", equalizer);
        juce::Array<juce::var> bands;
        for (size_t i = 0; i < hz.size(); ++i)
        {
            auto* band = new juce::DynamicObject();
            band->setProperty ("hz", hz[i]);
            band->setProperty ("gain", gain[i]);
            bands.add (juce::var (band));
        }
        obj->setProperty ("bands", bands);
        obj->setProperty ("compressor", compressor);
        obj->setProperty ("thresholdDb", thresholdDb);
        obj->setProperty ("ratio", ratio);
        return juce::var (obj);
    }

    bool update (const juce::var& fields)
    {
        if (! fields.isObject()) return false;
        auto next = *this;
        const auto number = [] (const juce::var& row, const char* key, float low, float high, float& value)
        {
            if (! row.hasProperty (key)) return true;
            const auto& v = row[key];
            if (! v.isDouble() && !v.isInt() && !v.isInt64()) return false;
            const double n = v;
            if (! std::isfinite (n) || n < low || n > high) return false;
            value = (float) n;
            return true;
        };
        if (! number (fields,"highPassHz",20,1000,next.highPassHz)
            || ! number (fields,"gateDb",-90,0,next.gateDb)
            || ! number (fields,"thresholdDb",-60,0,next.thresholdDb)
            || ! number (fields,"ratio",1,20,next.ratio)) return false;
        if (fields.hasProperty ("bands"))
        {
            const auto* bands = fields["bands"].getArray();
            if (! bands || bands->size() != 4) return false;
            for (int i = 0; i < 4; ++i)
                if (! (*bands)[i].isObject() || ! number ((*bands)[i],"hz",20,20000,next.hz[(size_t)i])
                    || ! number ((*bands)[i],"gain",-18,18,next.gain[(size_t)i])) return false;
        }
        next.highPass = (bool) fields.getProperty ("highPass", highPass);
        next.gate = (bool) fields.getProperty ("gate", gate);
        next.equalizer = (bool) fields.getProperty ("equalizer", equalizer);
        next.compressor = (bool) fields.getProperty ("compressor", compressor);
        *this = next;
        return true;
    }
};

// Sits on the existing pre-insert input node, after trim. All envelope detectors link
// left and right so a transient on one side cannot pull a stereo source across the mix.
class ChannelStripDSP
{
public:
    void set (const ChannelStripSettings& next)
    {
        const juce::SpinLock::ScopedLockType guard (lock);
        pending = next;
        changed.store (true);
    }

    void prepare (double rate)
    {
        sampleRate = juce::jmax (1.0, rate);
        attack = (float) -std::expm1 (-1 / (0.005 * sampleRate));
        release = (float) -std::expm1 (-1 / (0.100 * sampleRate));
        gateGain = compGain = 1;
        gateOpen = true;
        gateEnvelope = compEnvelope = 0;
        for (auto& channel : filters) for (auto& filter : channel) filter.reset();
        for (auto& mix : wet) mix.reset (sampleRate, 0.005);
        update (true);
    }

    float process (juce::AudioBuffer<float>& audio)
    {
        if (changed.load()) update (false);
        if (! current.highPass && ! current.gate && ! current.equalizer && ! current.compressor
            && std::none_of (wet.begin(),wet.end(),[] (const auto& m){ return m.isSmoothing(); })) return 0;
        juce::ScopedNoDenormals denormals;
        const int channels = juce::jmin (2,audio.getNumChannels());
        float lowest = 1;
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const float hp = wet[0].getNextValue(), gate = wet[1].getNextValue();
            const float eq = wet[2].getNextValue(), comp = wet[3].getNextValue();
            float x[2] {}, peak = 0;
            for (int ch = 0; ch < channels; ++ch)
            {
                auto v = audio.getSample (ch,i);
                if (hp > 0) v += hp * (filters[ch][0].processSingleSampleRaw (v) - v);
                x[ch] = v;
                peak = juce::jmax (peak,std::abs (v));
            }
            gateEnvelope = juce::jmax (peak, gateEnvelope * (1-release));
            gateOpen = gateEnvelope >= gateThreshold || (gateOpen && gateEnvelope > gateThreshold * 0.708f);
            gateGain += ((gateOpen ? 1.f : 0.f) - gateGain) * (gateOpen ? attack : release);
            const float g = 1 + gate * (gateGain - 1);
            peak = 0;
            for (int ch = 0; ch < channels; ++ch)
            {
                float v = x[ch] * g;
                if (eq > 0)
                {
                    float filtered = v;
                    for (int b = 1; b <= 4; ++b) filtered = filters[ch][b].processSingleSampleRaw (filtered);
                    v += eq * (filtered-v);
                }
                x[ch] = v;
                peak = juce::jmax (peak,std::abs (v));
            }
            compEnvelope = juce::jmax (peak, compEnvelope * (1-release));
            const float desired = compEnvelope > compThreshold ? std::pow (compEnvelope / compThreshold, exponent) : 1.f;
            compGain += (desired-compGain) * (desired < compGain ? attack : release);
            const float reduction = 1 + comp * (compGain - 1);
            lowest = juce::jmin (lowest,reduction);
            for (int ch = 0; ch < channels; ++ch) audio.setSample (ch,i,x[ch]*reduction);
        }
        return -juce::Decibels::gainToDecibels (lowest);
    }
private:
    void update (bool preparing)
    {
        {
            const juce::SpinLock::ScopedTryLockType guard (lock);
            if (! guard.isLocked()) { changed.store (true); return; }
            current = pending;
            changed.store (false);
        }
        const std::array<bool,4> on {current.highPass,current.gate,current.equalizer,current.compressor};
        for (size_t i = 0; i < on.size(); ++i)
            if (preparing) wet[i].setCurrentAndTargetValue (on[i] ? 1.f : 0.f);
            else wet[i].setTargetValue (on[i] ? 1.f : 0.f);
        gateThreshold = juce::Decibels::decibelsToGain (current.gateDb);
        compThreshold = juce::Decibels::decibelsToGain (current.thresholdDb);
        exponent = 1.f/current.ratio - 1;
        const auto limit = [this] (float hz) {return juce::jmin ((double)hz, sampleRate * 0.45);};
        for (auto& channel : filters)
        {
            channel[0].setCoefficients (juce::IIRCoefficients::makeHighPass (sampleRate,limit(current.highPassHz)));
            for (size_t i = 0; i < 4; ++i)
            {
                const auto hz = limit(current.hz[i]);
                const auto gain = juce::Decibels::decibelsToGain (current.gain[i]);
                channel[i+1].setCoefficients (i == 0 ? juce::IIRCoefficients::makeLowShelf (sampleRate,hz,0.707,gain)
                    : i == 3 ? juce::IIRCoefficients::makeHighShelf (sampleRate,hz,0.707,gain)
                             : juce::IIRCoefficients::makePeakFilter (sampleRate,hz,1.0,gain));
            }
        }
    }
    ChannelStripSettings current, pending;
    juce::SpinLock lock;
    std::atomic<bool> changed {true};
    std::array<std::array<juce::SingleThreadedIIRFilter,5>,2> filters;
    std::array<juce::SmoothedValue<float>,4> wet;
    double sampleRate = 44100;
    float attack = 1, release = 1, gateGain = 1, compGain = 1, gateThreshold = 0, compThreshold = 1, exponent = 0;
    float gateEnvelope = 0, compEnvelope = 0;
    bool gateOpen = true;
};
}
