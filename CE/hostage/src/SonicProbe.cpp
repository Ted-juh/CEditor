#include "SonicProbe.h"

#include <algorithm>
#include <chrono>
#include <complex>
#include <stdexcept>
#include <thread>
#include <cmath>

namespace conspire::host
{

namespace
{

/** A logarithmic 0..1 mapping between two ends, clamped rather than wrapped. */
float logNormalise (float value, float low, float high)
{
    if (! (value > 0.0f) || low <= 0.0f || high <= low)
        return 0.0f;
    const auto t = (std::log (std::clamp (value, low, high)) - std::log (low))
                     / (std::log (high) - std::log (low));
    return std::clamp (t, 0.0f, 1.0f);
}

float logDenormalise (float normalised, float low, float high)
{
    const auto t = std::clamp (normalised, 0.0f, 1.0f);
    return std::exp (std::log (low) + t * (std::log (high) - std::log (low)));
}

constexpr int fftOrder = 12;                  // 4096 samples: ~11 Hz bins at 44.1k
constexpr int fftSize = 1 << fftOrder;

// ported: the window and the transform were the old framework's DSP module's; these are ours.
// A Hann window, and an in-place radix-2 transform whose magnitudes feed the same sums as before.
// Centroid and flatness are both ratios, so how the window is scaled does not move them.

void hannWindow (std::vector<float>& data)
{
    const auto size = (int) data.size();
    constexpr double pi = 3.14159265358979323846;
    for (int i = 0; i < size; ++i)
        data[(size_t) i] *= (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / (size - 1)));
}

/** The magnitude of each of the first size/2 bins of the transform of `samples` (a power of two long). */
std::vector<float> magnitudes (const std::vector<float>& samples)
{
    const auto size = samples.size();
    std::vector<std::complex<double>> x (samples.begin(), samples.end());
    for (size_t i = 1, j = 0; i < size; ++i)
    {
        auto bit = size >> 1;
        for (; (j & bit) != 0; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (x[i], x[j]);
    }
    constexpr double pi = 3.14159265358979323846;
    for (size_t length = 2; length <= size; length <<= 1)
    {
        const auto step = std::polar (1.0, -2.0 * pi / (double) length);
        for (size_t first = 0; first < size; first += length)
        {
            std::complex<double> w (1.0, 0.0);
            for (size_t k = 0; k < length / 2; ++k)
            {
                const auto even = x[first + k];
                const auto odd = x[first + k + length / 2] * w;
                x[first + k] = even + odd;
                x[first + k + length / 2] = even - odd;
                w *= step;
            }
        }
    }
    std::vector<float> out (size / 2);
    for (size_t bin = 0; bin < out.size(); ++bin) out[bin] = (float) std::abs (x[bin]);
    return out;
}

/** The largest absolute sample over every channel in a range (was the buffer's getMagnitude). */
float magnitudeOf (const ProbeAudio& audio, int start, int length)
{
    float peak = 0.0f;
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        for (int i = 0; i < length; ++i)
            peak = std::max (peak, std::abs (audio.getSample (channel, start + i)));
    return peak;
}

/** One channel's RMS over a range (was the buffer's getRMSLevel). */
float channelRms (const ProbeAudio& audio, int channel, int start, int length)
{
    if (length <= 0) return 0.0f;
    double sum = 0.0;
    for (int i = 0; i < length; ++i)
    {
        const auto v = (double) audio.getSample (channel, start + i);
        sum += v * v;
    }
    return (float) std::sqrt (sum / length);
}

/** The window of the loud render that the spectrum is taken from: the sustain, not the attack.
    A transient's spectrum is every frequency at once and says nothing about the sound's colour,
    which is why a naive "FFT the whole thing" reads every plucked sound as bright. */
int spectrumStart (const ProbeRender& render, const ProbeSpec& spec)
{
    const auto quarter = (int) (0.25 * spec.holdSeconds * render.sampleRate);
    return std::clamp (render.noteOffSample - fftSize > quarter ? render.noteOffSample - fftSize : quarter,
                       0, std::max (0, render.audio.getNumSamples() - fftSize));
}

struct Spectrum
{
    float centroidHz = 0.0f;
    float flatness = 0.0f;      // geometric mean over arithmetic mean: 0 tonal, 1 noise
    bool valid = false;
};

Spectrum analyseSpectrum (const ProbeRender& render, const ProbeSpec& spec)
{
    Spectrum out;
    const auto& audio = render.audio;
    if (audio.getNumSamples() == 0 || audio.getNumChannels() == 0)
        return out;

    int start = spectrumStart (render, spec);
    // A pluck or drum can have finished before the sustain window. Use its
    // loudest window when the preferred window contains no measurable signal.
    auto magnitudeAt = [&](int at) {
        return magnitudeOf (audio, at, std::min (fftSize, audio.getNumSamples() - at));
    };
    if (magnitudeAt (start) < 1.0e-5f)
    {
        float highest = 0;
        for (int at = 0; at < audio.getNumSamples(); at += fftSize / 2)
        {
            const int n = std::min (fftSize, audio.getNumSamples()-at);
            float energy = 0;
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            {
                const float rms = channelRms (audio, ch, at, n);
                energy += rms * rms * n;
            }
            if (energy > highest) { start = at; highest = energy; }
        }
    }
    const int count = std::min (fftSize, audio.getNumSamples() - start);
    std::vector<float> data (fftSize);
    std::vector<double> powers (fftSize / 2);
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        std::fill (data.begin(), data.end(), 0.f);
        std::copy_n (audio.getReadPointer (channel, start), count, data.begin() + (fftSize-count)/2);
        hannWindow (data);
        const auto spectrum = magnitudes (data);
        for (size_t bin = 0; bin < powers.size(); ++bin)
            powers[bin] += (double) spectrum[bin] * spectrum[bin] / audio.getNumChannels();
    }

    const auto binHz = (float) (render.sampleRate / fftSize);
    double weighted = 0.0, total = 0.0, logSum = 0.0;
    int counted = 0;

    // Below 30 Hz is DC and rumble, above 16 kHz is above anything the centroid should be pulled
    // by; both ends would move the number without changing what anybody hears.
    const auto firstBin = std::max (1, (int) (30.0f / binHz));
    const auto lastBin = std::min (fftSize / 2, (int) (16000.0f / binHz));

    for (int bin = firstBin; bin < lastBin; ++bin)
    {
        const auto power = powers[(size_t) bin];
        weighted += (double) power * bin * binHz;
        total += power;
        logSum += std::log ((double) power + 1.0e-12);
        ++counted;
    }

    if (! (total > 1.0e-9) || counted == 0)
        return out;

    out.centroidHz = (float) (weighted / total);

    const auto geometric = std::exp (logSum / counted);
    const auto arithmetic = total / counted;
    out.flatness = std::clamp ((float) (geometric / (arithmetic + 1.0e-12)), 0.0f, 1.0f);
    out.valid = true;
    return out;
}

/** Peak magnitude across channels, per sample. */
float peakAt (const ProbeAudio& audio, int sample)
{
    float peak = 0.0f;
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        peak = std::max (peak, std::abs (audio.getSample (channel, sample)));
    return peak;
}

float rmsOf (const ProbeAudio& audio, int start, int length)
{
    if (length <= 0 || audio.getNumChannels() == 0)
        return 0.0f;
    double sum = 0.0;
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        for (int i = 0; i < length; ++i)
        {
            const auto v = (double) audio.getSample (channel, start + i);
            sum += v * v;
        }
    return (float) std::sqrt (sum / (length * audio.getNumChannels()));
}

} // namespace

float normaliseBrightness (float centroidHz)     { return logNormalise (centroidHz, 120.0f, 9000.0f); }
float brightnessToHz (float normalised)          { return logDenormalise (normalised, 120.0f, 9000.0f); }
float normaliseAttack (float seconds)            { return logNormalise (seconds, 0.001f, 2.0f); }
float attackToSeconds (float normalised)         { return logDenormalise (normalised, 0.001f, 2.0f); }
float normaliseTail (float seconds)              { return logNormalise (seconds, 0.05f, 10.0f); }
float tailToSeconds (float normalised)           { return logDenormalise (normalised, 0.05f, 10.0f); }
float normaliseCost (float percentOfOneCore)     { return std::clamp (percentOfOneCore / 25.0f, 0.0f, 1.0f); }
float costToPercent (float normalised)           { return std::clamp (normalised, 0.0f, 1.0f) * 25.0f; }

ProbeRender renderProbe (ProbeTarget& processor, const ProbeSpec& spec, int velocity)
{
    if (! spec.usable())
        throw std::invalid_argument ("The probe was given a length, rate or note it cannot render.");

    ProbeRender out;
    out.sampleRate = spec.sampleRate;
    const auto total = spec.totalSamples();
    // The key comes up inside the render even with no tail asked for: a release that fell on the
    // sample after the last was never sent, and the note was left held in the plug-in.
    out.noteOffSample = std::min (spec.holdSamples(), total - 1);

    processor.setNonRealtime (true);
    // Whatever goes wrong from here, the plug-in is handed back released and in real time again.
    struct Restore
    {
        ProbeTarget& target;
        bool done = false;
        ~Restore()
        {
            if (done) return;
            try { target.releaseResources(); } catch (...) {}
            try { target.setNonRealtime (false); } catch (...) {}
        }
    } restore { processor };

    processor.prepareToPlay (spec.sampleRate, spec.blockSize);
    out.latencySamples = processor.getLatencySamples();

    const auto channels = std::max (1, processor.getTotalNumOutputChannels());
    out.audio.setSize (channels, total);

    // ported: the block was an audio buffer of the old framework's, and a view of its first
    // `length` samples; here it is rows of samples and the length is passed beside them.
    ProbeAudio block;
    block.setSize (std::max (channels, processor.getTotalNumInputChannels()), spec.blockSize);
    std::vector<float*> rows;
    for (auto& row : block.channels) rows.push_back (row.data());
    const auto clearBlock = [&block] { for (auto& row : block.channels) std::fill (row.begin(), row.end(), 0.0f); };
    std::vector<ProbeEvent> midi;


    // Let the preset land before the note does. See ProbeSpec::settleWallMs for why a wait and
    // not a length: what is being waited for is another thread, not the audio.
    if (spec.settleWallMs > 0.0 || spec.settleMinBlocks > 0)
    {
        const auto settleStart = std::chrono::steady_clock::now();
        for (int rendered = 0;; ++rendered)
        {
            clearBlock();
            midi.clear();
            processor.processBlock (rows.data(), block.getNumChannels(), spec.blockSize, midi);
            const auto waited = std::chrono::duration<double, std::milli> (
                std::chrono::steady_clock::now() - settleStart).count();
            if (rendered + 1 >= spec.settleMinBlocks && waited >= spec.settleWallMs)
                break;
            if (waited < spec.settleWallMs)
                std::this_thread::sleep_for (std::chrono::milliseconds (4));
        }
    }

    const auto started = std::chrono::steady_clock::now();

    for (int position = 0; position < total; position += spec.blockSize)
    {
        const auto length = std::min (spec.blockSize, total - position);
        clearBlock();
        midi.clear();

        // Note on in the first block, note off in whichever block the hold ends in — placed at
        // its exact sample so a fast release is not quantised to a block boundary.
        if (position == 0)
            midi.push_back ({ 0, cm::MidiMessage::noteOn (1, spec.note, (std::uint8_t) velocity) });
        if (out.noteOffSample >= position && out.noteOffSample < position + length)
            midi.push_back ({ out.noteOffSample - position, cm::MidiMessage::noteOff (1, spec.note) });

        processor.processBlock (rows.data(), block.getNumChannels(), length, midi);

        for (int channel = 0; channel < channels; ++channel)
            std::copy_n (block.getReadPointer (std::min (channel, block.getNumChannels() - 1)), length,
                         out.audio.channels[(size_t) channel].begin() + position);
    }

    out.renderSeconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - started).count();

    restore.done = true;
    processor.releaseResources();
    processor.setNonRealtime (false);
    return out;
}

SonicProfile analyseProbe (const ProbeRender& loud, const ProbeRender& quiet, const ProbeSpec& spec)
{
    SonicProfile profile;
    profile.measured = true;

    const auto& audio = loud.audio;
    const auto samples = audio.getNumSamples();
    if (samples <= 0 || audio.getNumChannels() == 0)
    {
        profile.silent = true;
        return profile;
    }

    profile.latencySamples = loud.latencySamples;

    // Peak first, because everything below is relative to it.
    float peak = 0.0f;
    int peakSample = 0;
    for (int i = 0; i < samples; ++i)
        if (const auto value = peakAt (audio, i); value > peak)
        {
            peak = value;
            peakSample = i;
        }

    profile.peak = std::clamp (peak, 0.0f, 1.0f);

    // Silence is a finding, not a failure: a preset that needs a sustain pedal, or one whose
    // plug-in refused the state, is worth listing rather than dropping.
    if (peak < 1.0e-4f)
    {
        profile.silent = true;
        profile.envelope.insert (profile.envelope.begin(), (size_t) sonicEnvelopePoints, 0.0f);
        return profile;
    }

    // ATTACK: to nine-tenths of the peak. Measured from the first sample that leaves the noise
    // floor rather than from sample zero, so a plug-in that reports latency it does not remove
    // is not credited with a slow attack it does not have.
    const auto floorLevel = peak * 0.02f;
    int firstSound = 0;
    while (firstSound < samples && peakAt (audio, firstSound) < floorLevel)
        ++firstSound;

    const auto attackTarget = peak * 0.9f;
    int reached = firstSound;
    while (reached < peakSample && peakAt (audio, reached) < attackTarget)
        ++reached;

    profile.attackSeconds = (float) std::max (0.0, (reached - firstSound) / loud.sampleRate);
    profile.attack = normaliseAttack (profile.attackSeconds);

    // TAIL: from the release to -60 dB of the level the note was holding at. Bounded by the
    // probe, so a pad that outlasts it reports the probe's length — which reads as "at least
    // this long" and is the honest answer rather than a wrong one.
    const auto holdWindow = std::max (1, (int) (0.1 * loud.sampleRate));
    const auto loudOff = std::clamp (loud.noteOffSample, 0, samples);
    const auto loudWindow = std::min (loudOff, holdWindow);
    const auto sustained = rmsOf (audio, loudOff - loudWindow, loudWindow);
    const auto tailFloor = std::max (1.0e-5f, sustained * 0.001f);

    int quiet60 = samples - 1;
    while (quiet60 > loudOff && peakAt (audio, quiet60) < tailFloor)
        --quiet60;

    profile.tailSeconds = (float) std::max (0.0, (quiet60 - loudOff) / loud.sampleRate);
    profile.tail = normaliseTail (profile.tailSeconds);

    // WIDTH: how much the two sides disagree. A correlation of 1 is mono however loud it is;
    // fully decorrelated channels read 1. A mono plug-in has no width and says 0 rather than
    // being scored as narrow.
    if (audio.getNumChannels() >= 2)
    {
        double left = 0.0, right = 0.0, cross = 0.0;
        for (int i = 0; i < samples; ++i)
        {
            const auto l = (double) audio.getSample (0, i);
            const auto r = (double) audio.getSample (1, i);
            left += l * l;
            right += r * r;
            cross += l * r;
        }
        const auto denominator = std::sqrt (left * right);
        const auto correlation = denominator > 1.0e-12 ? cross / denominator : 1.0;
        profile.width = std::clamp ((float) ((1.0 - correlation) * 0.5), 0.0f, 1.0f);
    }

    // COLOUR, from the sustain rather than from the transient.
    if (const auto spectrum = analyseSpectrum (loud, spec); spectrum.valid)
    {
        profile.centroidHz = spectrum.centroidHz;
        profile.brightness = normaliseBrightness (spectrum.centroidHz);
        // Flatness is a ratio that lives in the bottom of its range for anything tonal, so the
        // cube root spreads it across a scale a slider can actually be dragged along.
        profile.noisiness = std::clamp (std::cbrt (spectrum.flatness), 0.0f, 1.0f);
    }

    // TOUCH: what velocity 40 did against velocity 100, over the same window. Silence at 40 is
    // the maximum answer — that is a sound that needs to be hit.
    if (quiet.audio.getNumSamples() > 0 && quiet.audio.getNumChannels() > 0)
    {
        const auto quietOff = std::clamp (quiet.noteOffSample, 0, quiet.audio.getNumSamples());
        const auto window = std::min (loudWindow, quietOff);
        const auto loudRms = rmsOf (audio, loudOff - window, window);
        const auto quietRms = rmsOf (quiet.audio, quietOff - window, window);
        if (loudRms > 1.0e-6f)
        {
            // ported: was the old framework's gain-to-decibels with a -60 dB floor.
            const auto gain = std::max (1.0e-6f, quietRms / loudRms);
            const auto decibels = std::max (-60.0f, 20.0f * std::log10 (gain));
            profile.dynamics = std::clamp ((float) (-decibels / 24.0), 0.0f, 1.0f);
        }
    }

    // COST: how much of one core a real-time render of this would have taken.
    const auto rendered = (double) samples / loud.sampleRate;
    if (rendered > 0.0 && loud.renderSeconds > 0.0)
    {
        profile.costPercent = (float) (100.0 * loud.renderSeconds / rendered);
        profile.cost = normaliseCost (profile.costPercent);
    }

    // THE DRAWING. Peak per bucket, normalised to the loudest — the shape, not the level, is
    // what makes a slow pad recognisable as one at 190 pixels wide.
    profile.envelope.reserve ((size_t) sonicEnvelopePoints);
    for (int point = 0; point < sonicEnvelopePoints; ++point)
    {
        const int start = (int) ((std::int64_t) point * samples / sonicEnvelopePoints);
        const int end = (int) ((std::int64_t) (point+1) * samples / sonicEnvelopePoints);
        const int length = std::max (1, end-start);
        float bucketPeak = 0.0f;
        for (int i = 0; i < length; ++i)
            bucketPeak = std::max (bucketPeak, peakAt (audio, start + i));
        profile.envelope.push_back (std::clamp (bucketPeak / peak, 0.0f, 1.0f));
    }

    return profile;
}

} // namespace conspire::host
