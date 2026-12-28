// AudioSystem.cpp — choosing a system by name, saving a setup, and the Linux thread priority.

#include "Common.h"

#if defined(__linux__)
 #include <pthread.h>
 #include <sched.h>
#endif

namespace ca
{

std::vector<std::string> AudioSystem::names()
{
   #if defined(_WIN32)
    return { "WASAPI", "Test" };
   #elif defined(__APPLE__)
    return { "CoreAudio", "Test" };
   #elif defined(__linux__)
    return { "ALSA", "Test" };
   #else
    return { "Test" };
   #endif
}

std::unique_ptr<AudioSystem> AudioSystem::create (std::string_view name)
{
    if (name == "Test")
        return std::make_unique<TestAudioSystem>();
   #if defined(_WIN32)
    if (name == "WASAPI")
        return detail::makeWasapiSystem();
   #elif defined(__APPLE__)
    if (name == "CoreAudio")
        return detail::makeCoreAudioSystem();
   #elif defined(__linux__)
    if (name == "ALSA")
        return detail::makeAlsaSystem();
   #endif
    return nullptr;
}

namespace
{
    cv::Value channelList (const std::vector<int>& channels)
    {
        cv::Array a;
        for (int c : channels)
            a.emplace_back (c);
        return a;
    }

    std::vector<int> readChannels (const cv::Value* v)
    {
        std::vector<int> out;
        if (v != nullptr && v->isArray())
            for (const auto& c : v->asArray())
                if (c.isInt())
                    out.push_back ((int) c.asInt());
        return out;
    }

    std::string readString (const cv::Value& o, std::string_view key)
    {
        const auto* v = o.find (key);
        return v != nullptr && v->isString() ? v->asString() : std::string();
    }
}

cv::Value toValue (const AudioSetup& s)
{
    cv::Object o;
    o.set ("system", s.system);
    o.set ("inputDevice", s.inputDevice);
    o.set ("inputName", s.inputName);
    o.set ("outputDevice", s.outputDevice);
    o.set ("outputName", s.outputName);
    o.set ("sampleRate", s.sampleRate);
    o.set ("bufferSize", s.bufferSize);
    o.set ("inputChannels", channelList (s.inputChannels));
    o.set ("outputChannels", channelList (s.outputChannels));
    o.set ("exclusive", s.exclusive);
    return o;
}

AudioSetup setupFromValue (const cv::Value& v)
{
    AudioSetup s;
    if (! v.isObject())
        return s;
    s.system = readString (v, "system");
    s.inputDevice = readString (v, "inputDevice");
    s.inputName = readString (v, "inputName");
    s.outputDevice = readString (v, "outputDevice");
    s.outputName = readString (v, "outputName");
    if (const auto* r = v.find ("sampleRate"); r != nullptr && r->isNumber())
        s.sampleRate = r->asNumber();
    if (const auto* b = v.find ("bufferSize"); b != nullptr && b->isNumber())
        s.bufferSize = (int) b->asNumber();
    s.inputChannels = readChannels (v.find ("inputChannels"));
    s.outputChannels = readChannels (v.find ("outputChannels"));
    if (const auto* e = v.find ("exclusive"); e != nullptr && e->isBool())
        s.exclusive = e->asBool();
    return s;
}

void detail::raiseAudioThreadPriority()
{
   #if defined(__linux__)
    // SCHED_FIFO needs CAP_SYS_NICE or an rtprio limit (audio group, rtkit); without either the
    // call fails with EPERM and the thread keeps the normal class, which still works.
    sched_param p {};
    p.sched_priority = std::max (1, sched_get_priority_max (SCHED_FIFO) - 10);
    pthread_setschedparam (pthread_self(), SCHED_FIFO, &p);
   #endif
}

} // namespace ca
