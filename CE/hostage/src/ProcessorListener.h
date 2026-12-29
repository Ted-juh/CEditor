#pragma once

#include <cr/Processor.h>

namespace conspire::host
{

/** ported: the old framework's processor listener. A processor whose parameters report their
    changes (the worker proxy, a plug-in hosted in process) also derives from ListenableProcessor
    and calls these, on whatever thread the change happened, or from deliverPendingChanges. */
class ProcessorListener
{
public:
    virtual ~ProcessorListener() = default;

    struct ChangeDetails
    {
        bool latencyChanged = false;
        bool parameterInfoChanged = false;
        bool programChanged = false;
        bool nonParameterStateChanged = false;
    };

    virtual void processorParameterChanged (cr::Processor*, int index, float newValue) = 0;
    // Delivered on the controlling thread. Playback changes the value, but
    // a completed text lookup says nothing about who moved the parameter.
    virtual void processorParameterLabelChanged (cr::Processor*, int) {}
    virtual void processorParameterPlayback (cr::Processor*, int) {}
    virtual void processorParameterChangeGestureBegin (cr::Processor*, int) {}
    virtual void processorParameterChangeGestureEnd (cr::Processor*, int) {}
    virtual void processorChanged (cr::Processor*, const ChangeDetails&) {}
};

/** ported: the listener list the old framework's processor carried. */
class ListenableProcessor
{
public:
    virtual ~ListenableProcessor() = default;
    virtual void addListener (ProcessorListener*) = 0;
    virtual void removeListener (ProcessorListener*) = 0;

    /** A processor that only marks its changes where they happen, and tells its listeners
        later, tells them here. The worker proxy is one: its parameters change on the audio
        thread, as the worker's blocks come back, where nothing may lock or call out. The
        listener's owner calls this on its controlling thread just before it reads what it was
        told (PartParameterSync::drain does). A processor that calls back at once has nothing
        to do here. */
    virtual void deliverPendingChanges() {}
};

} // namespace conspire::host
