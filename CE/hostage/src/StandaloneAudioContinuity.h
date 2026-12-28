#pragma once
#include "HostTypes.h"
#include "MidiMessageCollector.h"
#include <ca/AudioSystem.h>
#include <cr/Audio.h>
#include <cr/Midi.h>
#include <cr/RackHost.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#if defined (__SSE__) || defined (_M_X64) || defined (_M_IX86) || defined (__x86_64__)
 #include <xmmintrin.h>
 #define HOSTAGE_DENORMALS_SSE 1
#endif

namespace conspire::host
{
/** ported: the old framework's scope that turned denormal numbers off on a thread. Flush to zero
    and denormals-are-zero on x86 and on 64-bit ARM; nothing elsewhere. */
class ScopedNoDenormals
{
public:
    ScopedNoDenormals() noexcept
    {
       #if defined (HOSTAGE_DENORMALS_SSE)
        saved = _mm_getcsr();
        _mm_setcsr (saved | 0x8040u);
       #elif defined (__aarch64__)
        asm volatile ("mrs %0, fpcr" : "=r" (saved));
        const std::uint64_t on = saved | (1ull << 24);
        asm volatile ("msr fpcr, %0" : : "r" (on));
       #endif
    }
    ~ScopedNoDenormals()
    {
       #if defined (HOSTAGE_DENORMALS_SSE)
        _mm_setcsr (saved);
       #elif defined (__aarch64__)
        asm volatile ("msr fpcr, %0" : : "r" (saved));
       #endif
    }
    ScopedNoDenormals (const ScopedNoDenormals&) = delete;
    ScopedNoDenormals& operator= (const ScopedNoDenormals&) = delete;
private:
   #if defined (HOSTAGE_DENORMALS_SSE)
    unsigned int saved = 0;
   #else
    std::uint64_t saved = 0;
   #endif
};

// Device managers can open the system default during hotplug. New streams start silent
// until the message thread confirms the requested device and the input-mute policy.
//
// ported: the gate is a ca::AudioCallback in front of the player's. The old device manager told
// the gate which device started; a ca::AudioDevice runs the callback it was started with, so a
// stream is the device the service started with this gate, and admit() asks that the device it
// names is the one running. Only one device is open at a time (the service's audioDevice).
class StandaloneOutputGate final : public ca::AudioCallback
{
public:
    explicit StandaloneOutputGate (ca::AudioCallback& destination) : sink(destination) {}
    void aboutToStart (const ca::StreamInfo& info) override
    {
        std::lock_guard lock(lifecycle);
        admitted.store(false); stream=info; current.store(true);
    }
    void stopped() override
    {
        std::lock_guard lock(lifecycle);
        current.store(false);
        if (admitted.exchange(false)) sink.stopped();
    }
    bool admit (ca::AudioDevice* d)
    {
        std::lock_guard lock(lifecycle);
        if (!d || !current.load() || !d->isRunning()) return false;
        if (!admitted.load())
        {
            sink.aboutToStart(stream);
            admitted.store(true);
        }
        return true;
    }
    bool isOpen() const {return admitted.load() && current.load();}
    void process (const float* const* input,int inputs,float* const* output,int outputs,int samples) override
    {
        if (isOpen()) sink.process(input,inputs,output,outputs,samples);
        else for (int i=0;i<outputs;++i) if (output[i]) std::fill(output[i],output[i]+samples,0.0f);
    }
private:
    std::mutex lifecycle;
    ca::AudioCallback& sink;
    ca::StreamInfo stream;
    std::atomic<bool> current {false}, admitted {false};
};

class SilentRackClock
{
public:
    ~SilentRackClock() { stop(); }
    // ported: the old graph was processed under its callback lock and skipped while suspended.
    // The rack's process() takes no lock, and the service stops this clock before it prepares
    // the rack again (resumeExpectedAudio, stopAudio), so neither is needed.
    void start (cr::Graph& graph,MidiMessageCollector& collector,double sampleRate,int blockSize)
    {
        stop();
        const int size=std::max(16,blockSize);
        stopping=false;
        worker=std::thread([this,&graph,&collector,sampleRate,size]{
            const ScopedNoDenormals noDenormals;
            const int inputs=graph.getTotalNumInputChannels(), outputs=graph.getTotalNumOutputChannels();
            cr::AudioBuffer input(std::max(1,inputs),size), output(std::max({16,inputs,outputs}),size);
            auto midi=MidiMessageCollector::makeBlockEvents();
            using Clock=std::chrono::steady_clock;
            const auto interval=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(size/sampleRate));
            auto deadline=Clock::now();
            for (;;)
            {
                input.clear();output.clear();midi.clear();
                collector.removeNextBlockOfMessages(midi,size);
                graph.process(input.block().data(),inputs,output.block().data(),outputs,midi,size);
                deadline+=interval;
                if (deadline<Clock::now()-interval) deadline=Clock::now();
                std::unique_lock lock(mutex);
                if (wake.wait_until(lock,deadline,[this]{return stopping;})) break;
            }
        });
    }
    void stop()
    {
        if (!worker.joinable()) return;
        {std::lock_guard lock(mutex);stopping=true;}
        wake.notify_one();
        worker.join();
    }
private:
    std::thread worker;
    std::mutex mutex;
    std::condition_variable wake;
    bool stopping=true;
};
}
