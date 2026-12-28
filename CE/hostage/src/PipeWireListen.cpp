#include "ListenDevice.h"
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <cstring>

namespace conspire::host
{
namespace
{
class PipeWireListen final : public ListenDevice
{
    struct Output { std::string name,label,serial; };
    pw_thread_loop* loop = nullptr;
    pw_context* context = nullptr;
    pw_core* core = nullptr;
    pw_registry* registry = nullptr;
    pw_stream* stream = nullptr;
    spa_hook registryHook {}, streamHook {};
    pw_registry_events registryEvents {};
    pw_stream_events streamEvents {};
    std::map<uint32_t,Output> devices;
    uint32_t target = PW_ID_ANY;
    std::atomic<int> readyRate {0};
    int streamRate = 0;
    bool started = false;
    // Only the graph writes and only the PipeWire thread consumes.
    static constexpr unsigned capacity = 65536;
    std::array<std::array<float,2>,capacity> frames {};
    std::atomic<unsigned> head {0}, tail {0};
    double phase = 0;
    bool primed = false;
    struct Lock {
        pw_thread_loop* loop;
        explicit Lock(pw_thread_loop* l):loop(l){pw_thread_loop_lock(loop);}
        ~Lock(){pw_thread_loop_unlock(loop);}
    };
    void closeStream()
    {
        readyRate=0;
        if(stream){spa_hook_remove(&streamHook);pw_stream_destroy(stream);stream=nullptr;}
        target=PW_ID_ANY;
        primed=false;
        phase=0;
    }
    void render()
    {
        auto* buffer=pw_stream_dequeue_buffer(stream);
        if(!buffer) return;
        auto& data=buffer->buffer->datas[0];
        const auto available=data.maxsize/(2*sizeof(float));
        const auto count=(unsigned)std::min<uint64_t>(buffer->requested ? buffer->requested : available,available);
        auto* out=static_cast<float*>(data.data);
        if(out)
        {
            std::fill_n(out,count*2,0.f);
            unsigned read=tail.load(std::memory_order_relaxed);
            const auto end=head.load(std::memory_order_acquire);
            const unsigned buffered=end-read;
            const auto reserve=std::min(capacity/2,count+(unsigned)streamRate/50);
            if(!primed && buffered>=reserve) primed=true;
            if(primed)
            {
                // Independent USB clocks drift. Gently correct queue depth around
                // its reserve without blocking the Main callback or growing latency.
                const double step=1.+std::clamp((double(buffered)-reserve)/std::max(1,streamRate)*0.08,-0.004,0.004);
                for(unsigned i=0;i<count;++i)
                {
                    if(end-read<2){primed=false;phase=0;break;}
                    const auto& a=frames[read%capacity];
                    const auto& b=frames[(read+1)%capacity];
                    for(int ch=0;ch<2;++ch) out[i*2+ch]=a[ch]+float(phase)*(b[ch]-a[ch]);
                    phase+=step;
                    const auto advance=(unsigned)phase;
                    read+=advance;
                    phase-=advance;
                }
                tail.store(read,std::memory_order_release);
            }
        }
        data.chunk->offset=0;data.chunk->stride=2*sizeof(float);
        data.chunk->size=out ? count*data.chunk->stride : 0;
        buffer->size=out ? count : 0;
        pw_stream_queue_buffer(stream,buffer);
    }
public:
    PipeWireListen()
    {
        pw_init(nullptr,nullptr);
        loop=pw_thread_loop_new("HoSTage Listen",nullptr);
        if(!loop) return;
        context=pw_context_new(pw_thread_loop_get_loop(loop),nullptr,0);
        if(!context || !(core=pw_context_connect(context,nullptr,0))) return;
        registry=pw_core_get_registry(core,PW_VERSION_REGISTRY,0);
        if(!registry) return;
        registryEvents.version=PW_VERSION_REGISTRY_EVENTS;
        registryEvents.global=[](void* ud,uint32_t id,uint32_t,const char* type,uint32_t,const spa_dict* props){
            if(!props || std::strcmp(type,PW_TYPE_INTERFACE_Node)) return;
            const auto* klass=spa_dict_lookup(props,PW_KEY_MEDIA_CLASS);
            const auto* name=spa_dict_lookup(props,PW_KEY_NODE_NAME);
            const auto* serial=spa_dict_lookup(props,PW_KEY_OBJECT_SERIAL);
            if(!klass || std::strcmp(klass,"Audio/Sink") || !name || !serial) return;
            auto* label=spa_dict_lookup(props,PW_KEY_NODE_DESCRIPTION);
            static_cast<PipeWireListen*>(ud)->devices[id]={name,label?label:name,serial};
        };
        registryEvents.global_remove=[](void* ud,uint32_t id){
            auto& self=*static_cast<PipeWireListen*>(ud);
            if(self.target==id) self.closeStream();
            self.devices.erase(id);
        };
        pw_registry_add_listener(registry,&registryHook,&registryEvents,this);
        streamEvents.version=PW_VERSION_STREAM_EVENTS;
        streamEvents.state_changed=[](void* ud,pw_stream_state,pw_stream_state state,const char*){
            auto& self=*static_cast<PipeWireListen*>(ud);
            self.readyRate=state==PW_STREAM_STATE_STREAMING ? self.streamRate : 0;
            self.tail.store(self.head.load());
            self.primed=false;self.phase=0;
        };
        streamEvents.process=[](void* ud){static_cast<PipeWireListen*>(ud)->render();};
        started=pw_thread_loop_start(loop)==0;
    }
    ~PipeWireListen() override
    {
        if(started) pw_thread_loop_stop(loop);
        closeStream();
        if(registry) pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry));
        if(core) pw_core_disconnect(core);
        if(context) pw_context_destroy(context);
        if(loop) pw_thread_loop_destroy(loop);
    }
    std::map<std::string,std::string> outputs() override
    {
        std::map<std::string,std::string> result;
        if(started){Lock guard(loop);for(const auto& [id,d]:devices)result[d.name]=d.label;}
        return result;
    }
    bool select(const std::string& name,int rate) override
    {
        if(!started)return false;
        Lock guard(loop);
        auto dest=std::find_if(devices.begin(),devices.end(),[&](const auto& item){return item.second.name==name;});
        if(rate<=0 || dest==devices.end()){if(stream)closeStream();return false;}
        if(stream && target==dest->first && streamRate==rate && pw_stream_get_state(stream,nullptr)>=PW_STREAM_STATE_CONNECTING)
            return readyRate==rate;
        closeStream();
        target=dest->first;
        streamRate=rate;
        auto* props=pw_properties_new(PW_KEY_MEDIA_TYPE,"Audio",PW_KEY_MEDIA_CATEGORY,"Playback",
            PW_KEY_MEDIA_ROLE,"Music",PW_KEY_NODE_NAME,"HoSTage.Listen",PW_KEY_TARGET_OBJECT,dest->second.serial.c_str(),
            "node.dont-fallback","true","node.dont-move","true",PW_KEY_NODE_DONT_RECONNECT,"true",nullptr);
        stream=pw_stream_new(core,"HoSTage Headphone Listen",props);
        if(!stream)return false;
        pw_stream_add_listener(stream,&streamHook,&streamEvents,this);
        uint8_t storage[512];spa_pod_builder builder=SPA_POD_BUILDER_INIT(storage,sizeof storage);
        spa_audio_info_raw info {};info.format=SPA_AUDIO_FORMAT_F32;info.rate=rate;info.channels=2;
        info.position[0]=SPA_AUDIO_CHANNEL_FL;info.position[1]=SPA_AUDIO_CHANNEL_FR;
        const spa_pod* params[]={spa_format_audio_raw_build(&builder,SPA_PARAM_EnumFormat,&info)};
        const auto flags=pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT|PW_STREAM_FLAG_MAP_BUFFERS|PW_STREAM_FLAG_DONT_RECONNECT);
        if(pw_stream_connect(stream,PW_DIRECTION_OUTPUT,PW_ID_ANY,flags,params,1)<0)closeStream();
        return false;
    }
    void write(const float* left,const float* right,int n,int rate) noexcept override
    {
        if(readyRate.load(std::memory_order_relaxed)!=rate || rate<=0)return;
        const auto w=head.load(std::memory_order_relaxed);
        const auto free=capacity-(w-tail.load(std::memory_order_acquire));
        const auto count=std::min<unsigned>(free,n);
        for(unsigned i=0;i<count;++i)
            frames[(w+i)%capacity]={std::clamp(left[i],-1.f,1.f),std::clamp(right[i],-1.f,1.f)};
        head.store(w+count,std::memory_order_release);
    }
};
}
std::shared_ptr<ListenDevice> makePipeWireListen(){return std::make_shared<PipeWireListen>();}
}
