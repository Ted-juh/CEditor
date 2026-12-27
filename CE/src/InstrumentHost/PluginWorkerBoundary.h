#pragma once
#include "../Performance/TimedParameterBlock.h"

#include <juce_core/juce_core.h>

// Small type-erased boundary shared with the host service and rack guard. They deliberately know
// nothing about named pipes or shared memory: the service can ask an isolated worker to prepare
// its editor once normal loading is finished, and the guard can terminate a worker after an audio
// failure. Keeping this interface header-only avoids coupling rack tests to the concrete proxy.

namespace conspire::host
{

struct PluginWorkerBoundary
{
    virtual std::shared_ptr<std::atomic<float>> parameterMirror(int)const{return {};}
    virtual juce::StringArray drumNames(){return {};}
    virtual std::shared_ptr<perf::TimedParameterBlock> automationBlock() const {return {};}
    virtual ~PluginWorkerBoundary() = default;
    virtual void setFailSilent (bool) noexcept {}
    virtual double workerLoadPercent() const noexcept { return -1.0; }
    virtual bool workerIsRunning() const noexcept = 0;
    /** Explicit rack saves must read the worker, even when autosave has a cached state. */
    virtual bool readFreshState (juce::MemoryBlock&, juce::String& error)
    {
        error = "The plug-in worker cannot supply a fresh state.";
        return false;
    }
    virtual bool lastStateReadUsedCache() const noexcept { return false; }
    virtual void terminateWorker() noexcept = 0;
    /** Schedules hidden editor construction only after control traffic has been quiet for the
        requested interval. Returns false when the caller should retry later. */
    virtual bool prewarmEditorIfIdle (int) noexcept { return true; }
    /** Refreshes the program names after a bank has changed inside the vendor editor. */
    virtual bool refreshProgramList() { return true; }
};

} // namespace conspire::host
