// cr/Processor.h — what the rack plays: a hosted plug-in (later the worker proxy,
// IsolatedPluginProxy), a test instrument, or anything else that takes audio and MIDI in and
// gives audio and MIDI back.
//
// Threads. prepare(), release(), getState() and setState() are called on the main thread, never
// while process() can run for the same object... except getState/setState, which a hosted
// plug-in must take while it plays, as any plug-in does. process() is called on the audio thread
// with at most the frames given to prepare(). The block holds max(inputChannels, outputChannels)
// channels: the input arrives in the first inputChannels(), and the output is written in place.
// The MIDI list arrives with the events for this block and leaves with what the processor
// produces (an instrument usually leaves it as it came; the rack ignores it unless
// producesMidi()).
//
// An exception thrown by any call is caught by the rack: the processor is taken out of the sound
// (silent, or dry for an effect not set to fail silent) and reported through
// RackHost::takeProcessorFailures, as the old rack did.

#pragma once

#include "Audio.h"
#include "Midi.h"

#include <cstdint>
#include <string>
#include <vector>

namespace cr
{

class Processor
{
public:
    virtual ~Processor() = default;

    virtual void prepare (double sampleRate, int maxFrames) = 0;
    virtual void process (AudioBlock& audio, MidiEvents& midi) = 0;
    /** A processor that failed inside process() without throwing (an out-of-process one whose
        worker died, say) answers true from then on; the rack treats it as a throw, so the audio
        thread never has to build an exception. */
    virtual bool processFailed() const noexcept { return false; }
    virtual void release() {}
    /** Samples of delay the processor adds; the rack lines parallel paths up by it. Asked after
        prepare(), and again on the main thread at every routing change and at
        RackHost::refreshLatency, which may be while process() runs: answer from a stored figure. */
    virtual int latency() const { return 0; }

    virtual int inputChannels() const  { return 2; }
    virtual int outputChannels() const { return 2; }
    virtual bool acceptsMidi() const   { return true; }
    virtual bool producesMidi() const  { return false; }
    /** Audio thread, after process(): what the processor itself sent in that block, without the
        MIDI it passed through (a worker that was late hands the input back). nullptr means the
        list process() left is exactly that. */
    virtual const MidiEvents* producedMidi() const noexcept { return nullptr; }
    /** Audio thread, after process(): true when some of what the processor itself sent before
        this block was lost on the way (a worker block that came back too late and was dropped). */
    virtual bool producedMidiLost() const noexcept { return false; }
    /** How long the processor keeps sounding after its input stops, in seconds. */
    virtual double tailSeconds() const { return 0.0; }
    virtual std::string name() const   { return {}; }

    /** The processor's whole state, as bytes the rack stores base64 in the session. */
    virtual std::vector<std::uint8_t> getState() { return {}; }
    virtual void setState (const std::uint8_t* data, std::size_t size) { (void) data; (void) size; }
    /** setState that says whether the processor took the state: false when it refused it and
        kept the one it had (the plug-in said no; nothing failed). */
    virtual bool trySetState (const std::uint8_t* data, std::size_t size) { setState (data, size); return true; }

    /** True for a plug-in in another process (the worker proxy): reading its state is a round
        trip, so a show capture reads it off the main thread (RackShowCapture::readWorkers). */
    virtual bool outOfProcess() const { return false; }
};

} // namespace cr
