#pragma once
#include "HostTypes.h"
#include "AudioFile.h"
#include "FileNames.h"
#include <cr/Processor.h>
#include <cr/Taps.h>
#include <array>
#include <mutex>
#include <stdexcept>

// ported: a cr::Processor now (an old-framework processor with one stereo output before), and
// its samples are read by AudioFile.h, ours: WAV and AIFF. A pad whose sample was FLAC, Ogg or
// MP3 reads as missing, and says why.

namespace conspire::host
{
class OneShotSampler final : public cr::Processor
{
public:
    static constexpr char classId[] = "hostage.builtin.oneshots";
    explicit OneShotSampler (fs::path folder)
        : directory(std::move(folder))
    {}

    struct Sample
    {
        cr::AudioBuffer audio;
        double rate=44100.0;
        std::string file,name;
        cv::Array peaks;
    };
    struct Pad
    {
        std::shared_ptr<Sample> sample;
        std::string asset, name;
        int root=60,low=60,high=60,transpose=0,choke=0;
        double start=0,end=1,fadeIn=0,fadeOut=5,level=1,dynamics=1;
        bool held=false;
    };
    static constexpr size_t kitBudgetBytes = 256 * 1024 * 1024;

    cb::Result load (int index, const std::string& asset, const std::string& name)
    {
        if (! isPositiveAndBelow (index, 64))
            return cb::Result::fail ("Invalid sample pad.");
        const std::scoped_lock edit (padEdits);
        size_t used = 0;
        for (size_t i = 0; i < pads.size(); ++i)
            if (i != static_cast<size_t> (index) && pads[i].sample)
                used += decodedBytes (*pads[i].sample);
        std::shared_ptr<Sample> sample;
        if (auto result = decode (asset, name, kitBudgetBytes - used, sample); result.failed())
            return result;

        auto& pad = pads[static_cast<size_t> (index)];
        if (pad.asset.empty())
            pad.root = pad.low = pad.high = 36 + index;
        pad.asset = asset;
        pad.name = name;
        pad.sample = std::move (sample);
        publishKit();
        return cb::Result::ok();
    }

    void configure (int index, const cv::Value& row)
    {
        if (! isPositiveAndBelow (index, 64)) return;
        const std::scoped_lock edit (padEdits);
        configurePad (pads[static_cast<size_t> (index)], row);
        publishKit();
    }

    cb::Result recallKit (const cv::Value& state, bool allowMissing)
    {
        const auto* rows = arrayOf (state);
        if (rows == nullptr || rows->size() > 64)
            return cb::Result::fail ("Could not read this sample kit.");

        const std::scoped_lock edit (padEdits);
        decltype (pads) next;
        size_t used = 0;
        for (size_t i = 0; i < next.size(); ++i)
        {
            auto& pad = next[i];
            pad.root = pad.low = pad.high = 36 + static_cast<int> (i);
            const auto& row = itemOf (state, static_cast<long long> (i));
            pad.asset = textOf (prop (row, "asset"));
            pad.name = textOf (prop (row, "name"));
            if (! pad.asset.empty())
            {
                bool overBudget = false;
                auto result = decode (pad.asset, pad.name, kitBudgetBytes - used, pad.sample, &overBudget);
                if (result.failed() && (! allowMissing || overBudget))
                    return cb::Result::fail ("Pad " + std::to_string (static_cast<int> (i + 1))
                        + " (" + pad.name + "): " + result.getErrorMessage());
                if (pad.sample)
                    used += decodedBytes (*pad.sample);
            }
            configurePad (pad, row);
        }

        pads.swap (next);
        publishKit();
        return cb::Result::ok();
    }

    cv::Value settings(bool display=true) const
    {
        const std::scoped_lock edit (padEdits);
        cv::Array rows;
        for(const auto& p:pads) rows.push_back(padSettings(p,display));
        return rows;
    }
    cv::Value padSettings(int index,bool display) const
    {
        if(!isPositiveAndBelow(index,64))return {};
        const std::scoped_lock edit (padEdits);
        return padSettings(pads[(size_t)index],display);
    }
    static cv::Value padSettings(const Pad& p,bool display)
    {
            cv::Object o;
            o.set("asset",p.asset);o.set("name",p.name);
            if(display)
            {
                o.set("missing",! p.asset.empty() && !p.sample);
                if(p.sample){o.set("peaks",p.sample->peaks);o.set("bytes",p.sample->audio.channels()*p.sample->audio.frames()*4);}
            }
            o.set("root",p.root);o.set("low",p.low);o.set("high",p.high);o.set("transpose",p.transpose);
            o.set("choke",p.choke);o.set("start",p.start);o.set("end",p.end);o.set("level",p.level);
            o.set("fadeIn",p.fadeIn);o.set("fadeOut",p.fadeOut);o.set("dynamics",p.dynamics);o.set("held",p.held);
        return cv::Value (std::move (o));
    }
    void prepare(double rate,int) override {outputRate=rate;voices={};}
    void release() override {voices={};}
    void process(cr::AudioBlock& audio,cr::MidiEvents& midi) override
    {
        adoptKit();
        const auto& playing = *renderedKit;
        audio.clear();int first=0;
        for(const auto message:midi)
        {
            const int at=clampTo(first,audio.frames(),message.time);
            render(audio,first,at);first=at;
            // ported: all notes off is controller 123, all sound off 120
            if(message.isController(123)||message.isController(120)) voices={};
            if(message.isNoteOff()) for(auto& v:voices)
                if(v.pad>=0 && playing[(size_t)v.pad].held && v.key==message.note() && v.channel==message.channel()) v.pad=-1;
            if(!message.isNoteOn()) continue;
            for(int i=0;i<64;++i)
            {
                const auto& p=playing[(size_t)i];const int note=message.note();
                if(!p.sample || note<p.low || note>p.high) continue;
                if(p.choke) for(auto& v:voices) if(v.pad>=0 && playing[(size_t)v.pad].choke==p.choke) v.pad=-1;
                auto it=std::find_if(voices.begin(),voices.end(),[](const Voice& v){return v.pad<0;});
                auto& v=it!=voices.end()?*it:voices[steal++%voices.size()];
                v={i,note,message.channel(),p.start*p.sample->audio.frames(),
                   (p.sample->rate/outputRate)*std::exp2((note-p.root+p.transpose)/12.0),
                   1.0+p.dynamics*(message.velocity()/127.0-1.0)};
            }
        }
        render(audio,first,audio.frames());midi.clear();
    }
    std::vector<std::uint8_t> getState() override
    {const auto json=toJson(settings(false));return {json.begin(),json.end()};}
    void setState (const std::uint8_t* bytes, std::size_t size) override
    {
        auto state = fromJson (std::string_view (reinterpret_cast<const char*> (bytes), size));
        if (auto result = recallKit (state, true); result.failed())
            throw std::runtime_error (result.getErrorMessage());
    }
    std::string name()const override{return "Sample pads";}
    int inputChannels()const override{return 0;} int outputChannels()const override{return 2;}
    bool acceptsMidi()const override{return true;} bool producesMidi()const override{return false;}
    double tailSeconds()const override{return 90;}
private:
    static constexpr auto kitBudgetError = "The decoded kit exceeds the 256 MiB memory limit.";

    static size_t decodedBytes (const Sample& sample)
    {
        return static_cast<size_t> (sample.audio.frames()) * static_cast<size_t> (sample.audio.channels()) * sizeof (float);
    }

    cb::Result decode (const std::string& asset, const std::string& name,
                       size_t available, std::shared_ptr<Sample>& decoded, bool* overBudget = nullptr)
    {
        if (asset.empty() || asset != legalFileName (asset) || txt::contains (asset, "/") || txt::contains (asset, "\\"))
            return cb::Result::fail ("Invalid sample asset.");
        const auto path = directory / cb::pathFromUtf8 (asset);
        const auto info = audiofile::readInfo (path);
        if (! info || info->sampleRate <= 0 || info->frames <= 0 || info->frames > 4000000)
            return cb::Result::fail ("Sample is missing, unreadable or exceeds four million frames.");

        const auto frames = static_cast<int> (info->frames);
        const auto channels = clampTo (1, 2, info->channels);
        if (static_cast<size_t> (frames) * static_cast<size_t> (channels) * sizeof (float) > available)
        {
            if (overBudget) *overBudget = true;
            return cb::Result::fail (kitBudgetError);
        }
        auto sample = std::make_shared<Sample>();
        sample->file = asset;
        sample->name = name;
        sample->rate = info->sampleRate;
        audiofile::Info read;
        if (! audiofile::read (path, sample->audio, read, channels) || sample->audio.frames() != frames)
            return cb::Result::fail ("Could not read the sample.");
        const int bins = std::min (128, frames);
        for (int bin = 0; bin < bins; ++bin)
        {
            const int start = frames * bin / bins, stop = frames * (bin + 1) / bins;
            float magnitude = 0;
            for (int ch = 0; ch < channels; ++ch)
                for (int i = start; i < stop; ++i)
                    magnitude = std::max (magnitude, std::abs (sample->audio.channel (ch)[i]));
            sample->peaks.push_back ((double) magnitude);
        }
        decoded = std::move (sample);
        return cb::Result::ok();
    }

    static void configurePad (Pad& p, const cv::Value& row)
    {
        auto integer = [&] (const char* key, int value, int lo, int hi)
        { return clampTo (lo, hi, intOf (propOr (row, key, value))); };
        auto number = [&] (const char* key, double value, double lo, double hi)
        {
            const auto input = doubleOf (propOr (row, key, value));
            return clampTo (lo, hi, std::isfinite (input) ? input : value);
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
        p.held = boolOf (propOr (row, "held", p.held));
    }

    mutable std::recursive_mutex padEdits;
    struct Voice{int pad=-1,key=0,channel=1;double cursor=0,speed=1,gain=1;};
    using Kit = std::array<Pad,64>;
    cr::SpinLock handoff;
    std::unique_ptr<Kit> pendingKit, retiredKit, renderedKit = std::make_unique<Kit>();

    void publishKit()
    {
        auto next = std::make_unique<Kit> (pads);
        std::unique_ptr<Kit> retired;
        const cr::SpinLock::Scoped guard (handoff);
        pendingKit.swap (next);
        retiredKit.swap (retired);
    }

    void adoptKit()
    {
        const cr::SpinLock::ScopedTry guard (handoff);
        if (! guard.locked || ! pendingKit) return;
        for (auto& voice : voices)
            if (voice.pad >= 0 && (*pendingKit)[(size_t)voice.pad].sample != (*renderedKit)[(size_t)voice.pad].sample)
                voice.pad = -1;
        // Only the publisher destroys displaced samples, off the render thread.
        retiredKit.swap (renderedKit);
        renderedKit.swap (pendingKit);
    }
    void render(cr::AudioBlock& out,int first,int end)
    {
        for(auto& v:voices)
        {
            if(v.pad<0)continue;
            const auto& p=(*renderedKit)[(size_t)v.pad];const auto& s=*p.sample;
            const int length=s.audio.frames();
            for(int frame=first;frame<end;++frame)
            {
                if(v.cursor>=p.end*length){v.pad=-1;break;}
                const int pos=(int)v.cursor,next=std::min(pos+1,length-1);
                const double fade=clampTo(0.0,1.0,std::min((v.cursor-p.start*length+1)/std::max(1.0,p.fadeIn*.001*s.rate),(p.end*length-v.cursor)/std::max(1.0,p.fadeOut*.001*s.rate)));
                for(int ch=0;ch<out.channels();++ch)
                {
                    const auto* data=s.audio.channel(std::min(ch,s.audio.channels()-1));
                    out.channel(ch)[frame]+=(float)((data[pos]+(v.cursor-pos)*(data[next]-data[pos]))*v.gain*p.level*fade);
                }
                v.cursor+=v.speed;
            }
        }
    }
    std::array<Voice,32> voices{};std::array<Pad,64> pads{};
    size_t steal=0;double outputRate=44100;
    fs::path directory;
};
}
