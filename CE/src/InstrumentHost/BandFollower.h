#pragma once

#include <juce_core/juce_core.h>
#include <mutex>

namespace conspire::host
{
// A musician pairs this instance with a leader for the current session. The network thread
// supplies cue identities only. Only the service thread can recall the local musician's rig.
class BandFollower final : private juce::Thread
{
public:
    BandFollower() : Thread("HoSTage band follow") {}
    ~BandFollower() override { stop(); }
    bool start(const juce::String& link)
    {
        if(!link.startsWith("http://")) return false;
        const auto authority=link.substring(7).upToFirstOccurrenceOf("/",false,false);
        const auto host=authority.upToFirstOccurrenceOf(":",false,false);
        const auto portString=authority.fromFirstOccurrenceOf(":",false,false);
        const auto token=link.fromFirstOccurrenceOf("/#",false,false);
        const auto octets=juce::StringArray::fromTokens(host,".","");
        if(octets.size()!=4 || !portString.containsOnly("0123456789") || portString.length()>5 ||
           !juce::isPositiveAndBelow(portString.getIntValue()-1,65535) || token.length()!=32 ||
           !token.containsOnly("0123456789abcdefABCDEF") || link!="http://"+authority+"/#"+token) return false;
        for(const auto& s:octets) if(s.isEmpty() || !s.containsOnly("0123456789") ||
            juce::String(s.getIntValue())!=s || !juce::isPositiveAndBelow(s.getIntValue(),256)) return false;
        const int a=octets[0].getIntValue(), b=octets[1].getIntValue();
        if(!(a==10 || a==127 || (a==172 && b>=16 && b<=31) || (a==192 && b==168) || (a==169 && b==254))) return false;
        stop();
        endpoint=authority;address=host;port=portString.getIntValue();key=token;
        startThread();
        return true;
    }
    void stop()
    {
        signalThreadShouldExit(); notify(); stopThread(-1);
        endpoint.clear(); address.clear(); key.clear();
        std::scoped_lock lock(mutex);latest=juce::var();published.clear();
    }
    const juce::String& leader() const { return endpoint; }
    juce::var take() {std::scoped_lock lock(mutex);return std::exchange(latest,{});}

    template<class Items> static int match(const Items& rows,const juce::String& id,const juce::String& name)
    {
        int found=-1;
        for(int i=0;i<rows.size();++i)
        {
            const auto& row=rows.getReference(i);
            if(id.isNotEmpty() && row.itemId==id) return i;
            if(name.isNotEmpty() && row.name.equalsIgnoreCase(name)) found=found==-1?i:-2;
        }
        return found;
    }
private:
    juce::String endpoint,address,key,published;
    int port=0;
    std::mutex mutex;
    juce::var latest;

    juce::var fetch()
    {
        juce::StreamingSocket socket;
        if(!socket.connect(address,port,600)) return {};
        const auto request="GET /state HTTP/1.1\r\nHost: "+endpoint+"\r\nX-HoSTage-Session: "+key+"\r\nConnection: close\r\n\r\n";
        if(socket.write(request.toRawUTF8(),(int)request.getNumBytesAsUTF8())!=(int)request.getNumBytesAsUTF8()) return {};
        juce::MemoryBlock response;
        const auto deadline=juce::Time::getMillisecondCounterHiRes()+1000;
        while(!threadShouldExit() && response.getSize()<128*1024 && juce::Time::getMillisecondCounterHiRes()<deadline)
        {
            if(socket.waitUntilReady(true,60)<=0) continue;
            char bytes[2048];
            const int count=socket.read(bytes,sizeof(bytes),false);
            if(count<=0) break;
            response.append(bytes,(size_t)count);
        }
        const auto text=response.toString();
        if(!text.startsWith("HTTP/1.1 200 OK\r\n")) return {};
        return juce::JSON::parse(text.fromFirstOccurrenceOf("\r\n\r\n",false,false));
    }
    void run() override
    {
        while(!threadShouldExit())
        {
            const auto state=fetch();
            juce::var cue(new juce::DynamicObject());
            auto* fields=cue.getDynamicObject();
            fields->setProperty("connected",state.isObject());
            for(const auto* name:{"song","songId","section","sectionId"})
                fields->setProperty(name,state.getProperty(name,{}).toString().substring(0,256));
            const auto signature=juce::JSON::toString(cue,true);
            if(signature!=published)
            {
                std::scoped_lock lock(mutex);
                published=signature;latest=cue;
            }
            wait(state.isObject()?250:1000);
        }
    }
};
}
