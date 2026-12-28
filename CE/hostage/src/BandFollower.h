#pragma once

#include "HostTypes.h"

#include <co/Tcp.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

// ported: the old framework's thread (its wait and notify) is a std::thread and a condition
// variable, its stream socket is co::TcpSocket (CE/core/osc), and the cue is a cv::Value. The
// request it sends and the answer it accepts are the same.

namespace conspire::host
{
// A musician pairs this instance with a leader for the current session. The network thread
// supplies cue identities only. Only the service thread can recall the local musician's rig.
class BandFollower final
{
public:
    BandFollower() = default;
    ~BandFollower() { stop(); }
    BandFollower(const BandFollower&) = delete;
    BandFollower& operator=(const BandFollower&) = delete;
    bool start(const std::string& link)
    {
        if(!txt::startsWith(link,"http://")) return false;
        const auto authority=txt::upToFirstOccurrenceOf(link.substr(7),"/",false,false);
        const auto host=txt::upToFirstOccurrenceOf(authority,":",false,false);
        const auto portString=txt::fromFirstOccurrenceOf(authority,":",false,false);
        const auto token=txt::fromFirstOccurrenceOf(link,"/#",false,false);
        const auto octets=txt::tokens(host,".");
        if(octets.size()!=4 || !txt::containsOnly(portString,"0123456789") || portString.size()>5 ||
           !isPositiveAndBelow(txt::intValue(portString)-1,65535) || token.size()!=32 ||
           !txt::containsOnly(token,"0123456789abcdefABCDEF") || link!="http://"+authority+"/#"+token) return false;
        for(const auto& s:octets) if(s.empty() || !txt::containsOnly(s,"0123456789") ||
            std::to_string(txt::intValue(s))!=s || !isPositiveAndBelow(txt::intValue(s),256)) return false;
        const int a=txt::intValue(octets[0]), b=txt::intValue(octets[1]);
        if(!(a==10 || a==127 || (a==172 && b>=16 && b<=31) || (a==192 && b==168) || (a==169 && b==254))) return false;
        stop();
        endpoint=authority;address=host;port=txt::intValue(portString);key=token;
        exiting=false;
        worker=std::thread([this]{run();});
        return true;
    }
    void stop()
    {
        {std::scoped_lock lock(waitMutex);exiting=true;}
        wake.notify_all();
        if(worker.joinable()) worker.join();
        endpoint.clear(); address.clear(); key.clear();
        std::scoped_lock lock(mutex);latest=cv::Value();published.clear();
    }
    const std::string& leader() const { return endpoint; }
    cv::Value take() {std::scoped_lock lock(mutex);return std::exchange(latest,{});}

    template<class Items> static int match(const Items& rows,const std::string& id,const std::string& name)
    {
        int found=-1;
        for(int i=0;i<(int)rows.size();++i)
        {
            const auto& row=rows[(size_t)i];
            if(!id.empty() && row.itemId==id) return i;
            if(!name.empty() && txt::equalsIgnoreCase(row.name,name)) found=found==-1?i:-2;
        }
        return found;
    }
private:
    std::string endpoint,address,key,published;
    int port=0;
    std::mutex mutex;
    cv::Value latest;
    std::atomic<bool> exiting{false};
    std::mutex waitMutex;
    std::condition_variable wake;
    std::thread worker;

    bool threadShouldExit() const {return exiting.load();}
    void wait(int ms)
    {
        std::unique_lock lock(waitMutex);
        wake.wait_for(lock,std::chrono::milliseconds(ms),[this]{return exiting.load();});
    }

    cv::Value fetch()
    {
        co::TcpSocket socket;
        if(!socket.connect(address,port,600)) return {};
        const auto request="GET /state HTTP/1.1\r\nHost: "+endpoint+"\r\nX-HoSTage-Session: "+key+"\r\nConnection: close\r\n\r\n";
        if(socket.write(request.data(),request.size())!=(int)request.size()) return {};
        std::string response;
        const auto deadline=cb::counterMs()+1000;
        while(!threadShouldExit() && response.size()<128*1024 && cb::counterMs()<deadline)
        {
            if(!socket.waitToRead(60)) continue;
            char bytes[2048];
            const int count=socket.read(bytes,sizeof(bytes));
            if(count<=0) break;
            response.append(bytes,(size_t)count);
        }
        const auto& text=response;
        if(!txt::startsWith(text,"HTTP/1.1 200 OK\r\n")) return {};
        return fromJson(txt::fromFirstOccurrenceOf(text,"\r\n\r\n",false,false));
    }
    void run()
    {
        while(!threadShouldExit())
        {
            const auto state=fetch();
            cv::Object fields;
            fields.set("connected",state.isObject());
            for(const auto* name:{"song","songId","section","sectionId"})
                fields.set(name,txt::fromCodePoints(txt::codePoints(textOf(prop(state,name))),0,256));
            const cv::Value cue(std::move(fields));
            const auto signature=toJson(cue);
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
