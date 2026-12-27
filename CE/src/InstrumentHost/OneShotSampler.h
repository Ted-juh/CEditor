#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <stdexcept>

namespace conspire::host
{
class OneShotSampler final : public juce::AudioProcessor
{
public:
    static constexpr char classId[] = "hostage.builtin.oneshots";
    explicit OneShotSampler (juce::File folder)
        : AudioProcessor (BusesProperties().withOutput ("Samples",juce::AudioChannelSet::stereo(),true)), directory(std::move(folder))
    { formats.registerBasicFormats(); }

    struct Sample
    {
        juce::AudioBuffer<float> audio;
        double rate=44100.0;
        juce::String file,name;
        juce::Array<juce::var> peaks;
    };
    struct Pad
    {
        std::shared_ptr<Sample> sample;
        juce::String asset, name;
        int root=60,low=60,high=60,transpose=0,choke=0;
        double start=0,end=1,fadeIn=0,fadeOut=5,level=1,dynamics=1;
        bool held=false;
    };
    static constexpr size_t kitBudgetBytes = 256 * 1024 * 1024;

    juce::Result load (int index, const juce::String& asset, const juce::String& name)
    {
        if (! juce::isPositiveAndBelow (index, 64))
            return juce::Result::fail ("Invalid sample pad.");
        const juce::ScopedLock edit (padEdits);
        size_t used = 0;
        for (size_t i = 0; i < pads.size(); ++i)
            if (i != static_cast<size_t> (index) && pads[i].sample)
                used += decodedBytes (*pads[i].sample);
        std::shared_ptr<Sample> sample;
        if (auto result = decode (asset, name, kitBudgetBytes - used, sample); result.failed())
            return result;

        auto& pad = pads[static_cast<size_t> (index)];
        if (pad.asset.isEmpty())
            pad.root = pad.low = pad.high = 36 + index;
        pad.asset = asset;
        pad.name = name;
        pad.sample = std::move (sample);
        publishKit();
        return juce::Result::ok();
    }

    void configure (int index, const juce::var& row)
    {
        if (! juce::isPositiveAndBelow (index, 64)) return;
        const juce::ScopedLock edit (padEdits);
        configurePad (pads[static_cast<size_t> (index)], row);
        publishKit();
    }

    juce::Result recallKit (const juce::var& state, bool allowMissing)
    {
        const auto* rows = state.getArray();
        if (rows == nullptr || rows->size() > 64)
            return juce::Result::fail ("Could not read this sample kit.");

        const juce::ScopedLock edit (padEdits);
        decltype (pads) next;
        size_t used = 0;
        for (size_t i = 0; i < next.size(); ++i)
        {
            auto& pad = next[i];
            pad.root = pad.low = pad.high = 36 + static_cast<int> (i);
            const auto row = (*rows)[static_cast<int> (i)];
            pad.asset = row["asset"].toString();
            pad.name = row["name"].toString();
            if (pad.asset.isNotEmpty())
            {
                bool overBudget = false;
                auto result = decode (pad.asset, pad.name, kitBudgetBytes - used, pad.sample, &overBudget);
                if (result.failed() && (! allowMissing || overBudget))
                    return juce::Result::fail ("Pad " + juce::String (static_cast<int> (i + 1))
                        + " (" + pad.name + "): " + result.getErrorMessage());
                if (pad.sample)
                    used += decodedBytes (*pad.sample);
            }
            configurePad (pad, row);
        }

        pads.swap (next);
        publishKit();
        return juce::Result::ok();
    }

    juce::var settings(bool display=true) const
    {
        const juce::ScopedLock edit (padEdits);
        juce::Array<juce::var> rows;
        for(const auto& p:pads) rows.add(padSettings(p,display));
        return rows;
    }
    juce::var padSettings(int index,bool display) const
    {
        if(!juce::isPositiveAndBelow(index,64))return {};
        const juce::ScopedLock edit (padEdits);
        return padSettings(pads[(size_t)index],display);
    }
    static juce::var padSettings(const Pad& p,bool display)
    {
            juce::var row(new juce::DynamicObject());auto& o=*row.getDynamicObject();
            o.setProperty("asset",p.asset);o.setProperty("name",p.name);
            if(display)
            {
                o.setProperty("missing",p.asset.isNotEmpty() && !p.sample);
                if(p.sample){o.setProperty("peaks",p.sample->peaks);o.setProperty("bytes",p.sample->audio.getNumChannels()*p.sample->audio.getNumSamples()*4);}
            }
            o.setProperty("root",p.root);o.setProperty("low",p.low);o.setProperty("high",p.high);o.setProperty("transpose",p.transpose);
            o.setProperty("choke",p.choke);o.setProperty("start",p.start);o.setProperty("end",p.end);o.setProperty("level",p.level);
            o.setProperty("fadeIn",p.fadeIn);o.setProperty("fadeOut",p.fadeOut);o.setProperty("dynamics",p.dynamics);o.setProperty("held",p.held);
        return row;
    }
    void prepareToPlay(double rate,int) override {outputRate=rate;voices={};}
    void releaseResources() override {voices={};}
    void processBlock(juce::AudioBuffer<float>& audio,juce::MidiBuffer& midi) override
    {
        adoptKit();
        const auto& playing = *renderedKit;
        audio.clear();int first=0;
        for(auto metadata:midi)
        {
            const int at=juce::jlimit(first,audio.getNumSamples(),metadata.samplePosition);
            render(audio,first,at);first=at;
            const auto message=metadata.getMessage();
            if(message.isAllNotesOff()||message.isAllSoundOff()) voices={};
            if(message.isNoteOff()) for(auto& v:voices)
                if(v.pad>=0 && playing[(size_t)v.pad].held && v.key==message.getNoteNumber() && v.channel==message.getChannel()) v.pad=-1;
            if(!message.isNoteOn()) continue;
            for(int i=0;i<64;++i)
            {
                const auto& p=playing[(size_t)i];const int note=message.getNoteNumber();
                if(!p.sample || note<p.low || note>p.high) continue;
                if(p.choke) for(auto& v:voices) if(v.pad>=0 && playing[(size_t)v.pad].choke==p.choke) v.pad=-1;
                auto it=std::find_if(voices.begin(),voices.end(),[](const Voice& v){return v.pad<0;});
                auto& v=it!=voices.end()?*it:voices[steal++%voices.size()];
                v={i,note,message.getChannel(),p.start*p.sample->audio.getNumSamples(),
                   (p.sample->rate/outputRate)*std::exp2((note-p.root+p.transpose)/12.0),
                   1.0+p.dynamics*(message.getFloatVelocity()-1.0)};
            }
        }
        render(audio,first,audio.getNumSamples());midi.clear();
    }
    void getStateInformation(juce::MemoryBlock& block) override
    {const auto json=juce::JSON::toString(settings(false),true);block.replaceAll(json.toRawUTF8(),json.getNumBytesAsUTF8());}
    void setStateInformation (const void* bytes, int size) override
    {
        auto state = juce::JSON::parse (juce::String::fromUTF8 (static_cast<const char*> (bytes), size));
        if (auto result = recallKit (state, true); result.failed())
            throw std::runtime_error (result.getErrorMessage().toStdString());
    }
    const juce::String getName()const override{return "Sample pads";}
    bool acceptsMidi()const override{return true;} bool producesMidi()const override{return false;}
    double getTailLengthSeconds()const override{return 90;}
    juce::AudioProcessorEditor* createEditor()override{return nullptr;} bool hasEditor()const override{return false;}
    int getNumPrograms()override{return 1;} int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{} const juce::String getProgramName(int)override{return {};}
    void changeProgramName(int,const juce::String&)override{}
private:
    static constexpr auto kitBudgetError = "The decoded kit exceeds the 256 MiB memory limit.";

    static size_t decodedBytes (const Sample& sample)
    {
        return static_cast<size_t> (sample.audio.getNumSamples()) * sample.audio.getNumChannels() * sizeof (float);
    }

    juce::Result decode (const juce::String& asset, const juce::String& name,
                         size_t available, std::shared_ptr<Sample>& decoded, bool* overBudget = nullptr)
    {
        if (asset.isEmpty() || asset != juce::File::createLegalFileName (asset) || asset.contains ("/") || asset.contains ("\\"))
            return juce::Result::fail ("Invalid sample asset.");
        const auto path = directory.getChildFile (asset);
        auto reader = std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (path));
        if (! reader || reader->sampleRate <= 0 || reader->lengthInSamples <= 0 || reader->lengthInSamples > 4000000)
            return juce::Result::fail ("Sample is missing, unreadable or exceeds four million frames.");

        const auto frames = static_cast<int> (reader->lengthInSamples);
        const auto channels = juce::jlimit (1, 2, static_cast<int> (reader->numChannels));
        if (static_cast<size_t> (frames) * channels * sizeof (float) > available)
        {
            if (overBudget) *overBudget = true;
            return juce::Result::fail (kitBudgetError);
        }
        auto sample = std::make_shared<Sample>();
        sample->file = asset;
        sample->name = name;
        sample->rate = reader->sampleRate;
        sample->audio.setSize (channels, frames);
        if (! reader->read (&sample->audio, 0, frames, 0, true, true))
            return juce::Result::fail ("Could not read the sample.");
        const int bins = juce::jmin (128, frames);
        for (int bin = 0; bin < bins; ++bin)
        {
            const int first = frames * bin / bins;
            sample->peaks.add (sample->audio.getMagnitude (first, frames * (bin + 1) / bins - first));
        }
        decoded = std::move (sample);
        return juce::Result::ok();
    }

    static void configurePad (Pad& p, const juce::var& row)
    {
        auto integer = [&] (const char* key, int value, int lo, int hi)
        { return juce::jlimit (lo, hi, static_cast<int> (row.getProperty (key, value))); };
        auto number = [&] (const char* key, double value, double lo, double hi)
        {
            const auto input = static_cast<double> (row.getProperty (key, value));
            return juce::jlimit (lo, hi, std::isfinite (input) ? input : value);
        };
        p.root = integer ("root", p.root, 0, 127);
        p.low = integer ("low", p.low, 0, 127);
        p.high = integer ("high", p.high, p.low, 127);
        p.transpose = integer ("transpose", p.transpose, -48, 48);
        p.choke = integer ("choke", p.choke, 0, 8);
        p.start = number ("start", p.start, 0, .999);
        p.end = number ("end", p.end, p.start + .001, 1);
        p.level = number ("level", p.level, 0, 2);
        p.fadeIn = number ("fadeIn", p.fadeIn, 0, 5000);
        p.fadeOut = number ("fadeOut", p.fadeOut, 0, 5000);
        p.dynamics = number ("dynamics", p.dynamics, 0, 1);
        p.held = (bool) row.getProperty ("held", p.held);
    }

    mutable juce::CriticalSection padEdits;
    struct Voice{int pad=-1,key=0,channel=1;double cursor=0,speed=1,gain=1;};
    using Kit = std::array<Pad,64>;
    juce::SpinLock handoff;
    std::unique_ptr<Kit> pendingKit, retiredKit, renderedKit = std::make_unique<Kit>();

    void publishKit()
    {
        auto next = std::make_unique<Kit> (pads);
        std::unique_ptr<Kit> retired;
        const juce::SpinLock::ScopedLockType guard (handoff);
        pendingKit.swap (next);
        retiredKit.swap (retired);
    }

    void adoptKit()
    {
        const juce::SpinLock::ScopedTryLockType guard (handoff);
        if (! guard.isLocked() || ! pendingKit) return;
        for (auto& voice : voices)
            if (voice.pad >= 0 && (*pendingKit)[voice.pad].sample != (*renderedKit)[voice.pad].sample)
                voice.pad = -1;
        // Only the publisher destroys displaced samples, off the render thread.
        retiredKit.swap (renderedKit);
        renderedKit.swap (pendingKit);
    }
    void render(juce::AudioBuffer<float>& out,int first,int end)
    {
        for(auto& v:voices)
        {
            if(v.pad<0)continue;
            const auto& p=(*renderedKit)[(size_t)v.pad];const auto& s=*p.sample;
            const int length=s.audio.getNumSamples();
            for(int frame=first;frame<end;++frame)
            {
                if(v.cursor>=p.end*length){v.pad=-1;break;}
                const int pos=(int)v.cursor,next=juce::jmin(pos+1,length-1);
                const double fade=juce::jlimit(0.0,1.0,std::min((v.cursor-p.start*length+1)/std::max(1.0,p.fadeIn*.001*s.rate),(p.end*length-v.cursor)/std::max(1.0,p.fadeOut*.001*s.rate)));
                for(int ch=0;ch<out.getNumChannels();++ch)
                {
                    const auto* data=s.audio.getReadPointer(juce::jmin(ch,s.audio.getNumChannels()-1));
                    out.addSample(ch,frame,(float)((data[pos]+(v.cursor-pos)*(data[next]-data[pos]))*v.gain*p.level*fade));
                }
                v.cursor+=v.speed;
            }
        }
    }
    std::array<Voice,32> voices{};std::array<Pad,64> pads{};
    size_t steal=0;double outputRate=44100;
    juce::AudioFormatManager formats;juce::File directory;
};
}
