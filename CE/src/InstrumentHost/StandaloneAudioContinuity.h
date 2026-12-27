#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace conspire::host
{
// Device managers can open the system default during hotplug. New streams start silent
// until the message thread confirms the requested device and the input-mute policy.
class StandaloneOutputGate final : public juce::AudioIODeviceCallback
{
public:
    explicit StandaloneOutputGate (juce::AudioIODeviceCallback& destination) : sink(destination) {}
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override
    {
        std::lock_guard lock(lifecycle);
        admitted.store(nullptr); current.store(d);
    }
    void audioDeviceStopped() override
    {
        std::lock_guard lock(lifecycle);
        current.store(nullptr);
        if (admitted.exchange(nullptr)) sink.audioDeviceStopped();
    }
    bool admit (juce::AudioIODevice* d)
    {
        std::lock_guard lock(lifecycle);
        if (!d || current.load()!=d) return false;
        if (admitted.load()!=d)
        {
            sink.audioDeviceAboutToStart(d);
            admitted.store(d);
        }
        return true;
    }
    bool isOpen() const {auto* d=admitted.load();return d && current.load()==d;}
    void audioDeviceIOCallbackWithContext (const float*const* input,int inputs,float*const* output,
        int outputs,int samples,const juce::AudioIODeviceCallbackContext& context) override
    {
        if (isOpen()) sink.audioDeviceIOCallbackWithContext(input,inputs,output,outputs,samples,context);
        else for (int i=0;i<outputs;++i) if (output[i]) juce::FloatVectorOperations::clear(output[i],samples);
    }
private:
    std::mutex lifecycle;
    juce::AudioIODeviceCallback& sink;
    std::atomic<juce::AudioIODevice*> current {nullptr}, admitted {nullptr};
};

class SilentRackClock
{
public:
    ~SilentRackClock() { stop(); }
    void start (juce::AudioProcessor& graph,juce::MidiMessageCollector& collector,double sampleRate,int blockSize)
    {
        stop();
        const int size=juce::jmax(16,blockSize);
        stopping=false;
        worker=std::thread([this,&graph,&collector,sampleRate,size]{
            const juce::ScopedNoDenormals noDenormals;
            juce::AudioBuffer<float> buffer(juce::jmax(16,graph.getTotalNumInputChannels(),graph.getTotalNumOutputChannels()),size);
            juce::MidiBuffer midi;
            midi.ensureSize(2048);
            using Clock=std::chrono::steady_clock;
            const auto interval=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(size/sampleRate));
            auto deadline=Clock::now();
            for (;;)
            {
                buffer.clear();midi.clear();
                collector.removeNextBlockOfMessages(midi,size);
                {
                    const juce::ScopedLock lock(graph.getCallbackLock());
                    if (!graph.isSuspended()) graph.processBlock(buffer,midi);
                }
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
