#pragma once

#include "Library.h"

#include <cm/MidiMessage.h>

// SonicProbe — playing a sound once, offline, and writing down what came out.
//
// This is the whole mechanism the Sound Browser's measured half rests on, and it is deliberately
// one small thing: press a key, record what happens, describe it. Everything else the browser
// does with measurements — the range sliders, "sounds like", duplicate folding, and later the
// map and the substitutes — is a face on the numbers this file produces.
//
// WHY A FIXED PROBE. Every sound has to be measured the same way or the numbers cannot be
// compared, so the note, the velocity, the hold and the tail are constants rather than settings.
// C3 because it is in range for a bass, a lead and a pad alike; 1.2 seconds held because that is
// long enough for a slow pad to arrive and short enough that twelve thousand of them is an hour;
// 0.8 seconds of tail because a release that outlasts it is reported as "at least this long"
// rather than measured wrongly.
//
// A SECOND, QUIETER PASS. Velocity 40 against velocity 100 is the only way to know whether a
// sound answers touch, which is most of what separates a playable instrument from a pad. It is
// half the cost of the probe and it is worth it.
//
// WHAT THIS IS NOT. It does not judge. Brightness is a spectral centroid, attack is the time to
// reach nine-tenths of the peak, and the profile says so in its own units beside every normalised
// value. There is no model here deciding your pad is emotional.

namespace conspire::host
{

struct ProbeSpec
{
    double sampleRate = 44100.0;
    int blockSize = 512;
    int note = 60;                 // C3 in the naming this project uses elsewhere
    int velocity = 100;
    int quietVelocity = 40;        // the touch pass
    double holdSeconds = 1.2;
    double tailSeconds = 0.8;
    /** The note is not played until the plug-in has had this long, wall clock, of silent blocks
        after its preset went in. Plug-ins that load a program on their own audio thread, or on
        a thread of their own (Surge XT spawns one), answer the first blocks with silence and
        drop whatever MIDI arrived meanwhile - and a note that never sounded measures as a sound
        that is silent. Off-line rendering is faster than time, so this is a wait, not a length;
        it costs about this much per preset and nothing when the plug-in was ready. Zero disables
        it, for tests that want the first sample to be the note. */
    double settleWallMs = 80.0;
    int settleMinBlocks = 2;

    int holdSamples() const { return (int) (holdSeconds * sampleRate); }
    int totalSamples() const { return (int) ((holdSeconds + tailSeconds) * sampleRate); }

    /** Whether a render can be made from this: every number a number, in the range it means
        something in, and no more than ten minutes of sound. A spec can come from a job file, and
        one that says a year of hold would ask for all the memory there is. (Written so that
        anything that is not a number fails: no comparison with one is true.) */
    bool usable() const
    {
        return sampleRate >= 1000.0 && sampleRate <= 768000.0
            && blockSize >= 1 && blockSize <= 65536
            && note >= 0 && note <= 127 && velocity >= 0 && velocity <= 127
            && quietVelocity >= 0 && quietVelocity <= 127
            && holdSeconds > 0.0 && tailSeconds >= 0.0 && holdSeconds + tailSeconds <= 600.0
            && (holdSeconds + tailSeconds) * sampleRate >= 1.0
            && settleWallMs >= 0.0 && settleWallMs <= 60000.0
            && settleMinBlocks >= 0 && settleMinBlocks <= 100000;
    }
};

/** Audio as the probe keeps it: one row of samples per channel. ported: was the old framework's
    audio buffer; only what the probe and its analysis use is here. */
struct ProbeAudio
{
    std::vector<std::vector<float>> channels;

    int getNumChannels() const { return (int) channels.size(); }
    int getNumSamples() const  { return channels.empty() ? 0 : (int) channels.front().size(); }
    float getSample (int channel, int sample) const { return channels[(size_t) channel][(size_t) sample]; }
    const float* getReadPointer (int channel, int start = 0) const { return channels[(size_t) channel].data() + start; }
    void setSize (int numChannels, int numSamples)
    {
        channels.assign ((size_t) std::max (0, numChannels), std::vector<float> ((size_t) std::max (0, numSamples), 0.0f));
    }
};

/** A MIDI event for one block, at its sample within the block. */
struct ProbeEvent
{
    int sample = 0;
    cm::MidiMessage message;
};

// /*RACK*/
/** What the probe plays through. ported: this was the old framework's audio processor,
    called by name; the rack's processor (cr::Processor) is not ported yet, so the probe asks for
    exactly what it used of one, and the rack port gives its processor these seven calls. The
    names are the old ones, so the adapter is a line each. */
class ProbeTarget
{
public:
    virtual ~ProbeTarget() = default;
    virtual void setNonRealtime (bool) = 0;
    virtual void prepareToPlay (double sampleRate, int blockSize) = 0;
    virtual int getLatencySamples() const = 0;
    virtual int getTotalNumOutputChannels() const = 0;
    virtual int getTotalNumInputChannels() const = 0;
    /** `channels` holds max (inputs, outputs) rows of `numSamples`, cleared before each call. */
    virtual void processBlock (float* const* channels, int numChannels, int numSamples,
                               const std::vector<ProbeEvent>& midi) = 0;
    virtual void releaseResources() = 0;
};

struct ProbeRender
{
    ProbeAudio audio;                 // what came out, however many channels the plug-in has
    int noteOffSample = 0;            // where the key was released, so the tail can be measured
    double sampleRate = 44100.0;
    double renderSeconds = 0.0;       // wall clock, for the cost figure
    int latencySamples = 0;
};

/** Plays the probe through a prepared-or-not processor and hands back what came out. The
    processor is prepared and released here, so the caller can hand over an instance it has done
    nothing to. Safe to call off the message thread — this is `processBlock` and nothing else,
    which is what an audio thread does anyway. */
ProbeRender renderProbe (ProbeTarget& processor, const ProbeSpec& spec, int velocity);

/** Describes one render. `quiet` is the velocity-40 pass, and may be empty — the profile then
    reports no dynamics rather than guessing at them. */
SonicProfile analyseProbe (const ProbeRender& loud, const ProbeRender& quiet, const ProbeSpec& spec);

/** Both passes and the description, for a caller that just wants the answer. */
inline SonicProfile probeProcessor (ProbeTarget& processor, const ProbeSpec& spec)
{
    const auto loud = renderProbe (processor, spec, spec.velocity);
    const auto quiet = renderProbe (processor, spec, spec.quietVelocity);
    return analyseProbe (loud, quiet, spec);
}

// -- the normalisations, exposed because the browser's sliders have to agree with them ----------
//
// A slider that maps its handle differently from the filter behind it is a slider that lies, so
// the mapping lives here, once, and both sides call it.

/** 120 Hz .. 9 kHz, logarithmic. Below and above are clamped rather than wrapped: a sub bass is
    as dark as the scale goes, and it is honest to say so. */
float normaliseBrightness (float centroidHz);
float brightnessToHz (float normalised);

/** 1 ms .. 2 s, logarithmic. */
float normaliseAttack (float seconds);
float attackToSeconds (float normalised);

/** 50 ms .. 10 s, logarithmic. */
float normaliseTail (float seconds);
float tailToSeconds (float normalised);

/** 0 .. 25% of one core. Anything heavier is off the end of the scale, which is the answer a
    person browsing for something they can run live actually needs. */
float normaliseCost (float percentOfOneCore);
float costToPercent (float normalised);

} // namespace conspire::host
