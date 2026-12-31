#include "BuiltInEffects.h"

#include "HostTypes.h"
#include "HostedParameterGroups.h"
#include "ProcessorListener.h"
#include "StandaloneAudioContinuity.h"

#include <cr/Dsp.h>
#include <cr/Parameter.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <vector>

namespace conspire::host::builtin
{
namespace
{

constexpr const char* moduleId     = "hostage.builtin.effects";

// -- settings ------------------------------------------------------------------------------------
//
// CE/web/src/CE_Application/utils/builtInEffects.js has the same table for the pictures in the
// dock and for the browser preview: change both.

enum class Scale { linear, logarithmic, choice };
enum class OffAt { never, low, high };

struct Spec
{
    const char* id;
    const char* name;
    const char* group;
    Scale scale;
    float low, high, normal;
    const char* unit;
    OffAt offAt = OffAt::never;
    std::vector<const char*> choices {};
};

class Setting final : public cr::Parameter, public HostedParameter, public HostedParameterGroup
{
public:
    Setting (Spec s, int i, std::function<void (int)> onChange, std::function<void (int, bool)> onGesture)
        : spec (std::move (s)), changed (std::move (onChange)), gesture (std::move (onGesture))
    {
        index = i;
        value.store (getDefaultValue());
    }

    float getValue() const override { return value.load (std::memory_order_relaxed); }
    void setValue (float normalised) override
    {
        if (std::isfinite (normalised))
            value.store (snapped (std::clamp (normalised, 0.0f, 1.0f)), std::memory_order_relaxed);
    }
    void setValueNotifyingHost (float normalised) override { setValue (normalised); changed (index); }
    float getDefaultValue() const override { return normalisedOf (spec.normal); }
    void beginChangeGesture() override { gesture (index, true); }
    void endChangeGesture() override   { gesture (index, false); }

    std::string getName (int maxLength) const override { return cut (spec.name, maxLength); }
    std::string getText (float normalised, int maxLength) const override { return cut (textOf (normalised), maxLength); }
    float getValueForText (const std::string& text) const override;

    int getNumSteps() const override  { return static_cast<int> (spec.choices.size()); }
    bool isDiscrete() const override  { return spec.scale == Scale::choice; }
    bool isBoolean() const override   { return spec.choices.size() == 2 && std::string (spec.choices[0]) == "Off"; }

    std::string getParameterID() const override { return spec.id; }
    std::string groupPath() const override      { return spec.group; }

    /** The setting in its own unit (a choice's number, for a choice). */
    float realOf (float normalised) const noexcept
    {
        switch (spec.scale)
        {
            case Scale::logarithmic: return spec.low * std::pow (spec.high / spec.low, normalised);
            case Scale::choice:      return std::round (normalised * static_cast<float> (spec.choices.size() - 1));
            case Scale::linear:      break;
        }
        return spec.low + (spec.high - spec.low) * normalised;
    }

    const Spec spec;

private:
    static std::string cut (std::string text, int maxLength)
    {
        if (maxLength > 0 && static_cast<int> (text.size()) > maxLength) text.resize (static_cast<std::size_t> (maxLength));
        return text;
    }
    float snapped (float v) const noexcept
    {
        if (spec.scale != Scale::choice) return v;
        const auto last = static_cast<float> (spec.choices.size() - 1);
        return std::round (v * last) / last;
    }
    float normalisedOf (float real) const noexcept
    {
        switch (spec.scale)
        {
            case Scale::logarithmic: return std::clamp (std::log (std::max (real, 1.0e-6f) / spec.low) / std::log (spec.high / spec.low), 0.0f, 1.0f);
            case Scale::choice:      return real / static_cast<float> (spec.choices.size() - 1);
            case Scale::linear:      break;
        }
        return std::clamp ((real - spec.low) / (spec.high - spec.low), 0.0f, 1.0f);
    }
    std::string textOf (float normalised) const;

    std::atomic<float> value { 0.0f };
    std::function<void (int)> changed;
    std::function<void (int, bool)> gesture;
};

std::string Setting::textOf (float normalised) const
{
    const auto real = realOf (std::clamp (normalised, 0.0f, 1.0f));
    if (spec.scale == Scale::choice) return spec.choices[static_cast<std::size_t> (real)];
    if ((spec.offAt == OffAt::low && normalised <= 0.0f) || (spec.offAt == OffAt::high && normalised >= 1.0f)) return "Off";

    char text[48];
    const std::string unit (spec.unit);
    const auto print = [&text] (const char* format, double number) { std::snprintf (text, sizeof (text), format, number); };
    if (unit == "Hz" && real >= 9950.0f)     print ("%.1f kHz", real * 0.001);
    else if (unit == "Hz" && real >= 999.5f) print ("%.2f kHz", real * 0.001);
    else if (unit == "Hz")                   print ("%.0f Hz", real);
    else if (unit == "ms")                   print (real < 9.95f ? "%.1f ms" : "%.0f ms", real);
    else if (unit == "s")                    print ("%.1f s", real);
    else if (unit == "dB")                   // two-sided ones always carry their sign, which is how the page knows them
        print (spec.low < 0.0f && spec.high > 0.0f ? "%+.1f dB" : "%.1f dB", std::abs (real) < 0.05f ? 0.0 : real);
    else if (unit == "%")                    print ("%.0f %%", real);
    else if (unit == ":1")                   print ("%.1f : 1", real);
    else                                     print ("%.2f", real);
    return text;
}

float Setting::getValueForText (const std::string& typed) const
{
    auto text = txt::toLowerCase (txt::trim (typed));
    if (spec.scale == Scale::choice)
    {
        for (std::size_t i = 0; i < spec.choices.size(); ++i)
            if (text == txt::toLowerCase (std::string (spec.choices[i]))) return normalisedOf (static_cast<float> (i));
        return getValue();
    }
    if (text == "off" && spec.offAt != OffAt::never) return spec.offAt == OffAt::low ? 0.0f : 1.0f;

    std::replace (text.begin(), text.end(), ',', '.');
    // The number by hand: strtod reads "2.5" as 2 where the computer writes decimals with a comma.
    std::size_t at = 0;
    const bool negative = ! text.empty() && text[0] == '-';
    if (! text.empty() && (text[0] == '-' || text[0] == '+')) ++at;
    double number = 0, place = 1;
    bool digits = false, fraction = false;
    for (; at < text.size() && ((text[at] >= '0' && text[at] <= '9') || (text[at] == '.' && ! fraction)); ++at)
    {
        if (text[at] == '.') { fraction = true; continue; }
        digits = true;
        if (fraction) number += (text[at] - '0') * (place *= 0.1);
        else          number = number * 10 + (text[at] - '0');
    }
    if (! digits) return getValue();
    if (negative) number = -number;

    const auto unit = txt::trim (text.substr (at));
    const std::string own (spec.unit);
    if (own == "Hz" && ! unit.empty() && unit[0] == 'k') number *= 1000;
    if (own == "ms" && ! unit.empty() && unit[0] == 's') number *= 1000;
    if (own == "s" && unit == "ms") number *= 0.001;
    return normalisedOf (static_cast<float> (number));
}

// -- what the four have in common ----------------------------------------------------------------

/** The settings, their saving and their listeners, and the audio in short runs: a run is at most
    `runLength` frames, and between two runs every setting glides a little towards where it was put. */
class Effect : public cr::Processor, public cr::ParameterOwner, public ListenableProcessor
{
public:
    static constexpr int runLength = 32;

    Effect (std::string nameToUse, std::vector<Spec> specs) : title (std::move (nameToUse))
    {
        for (auto& spec : specs)
            settings.push_back (std::make_unique<Setting> (std::move (spec), static_cast<int> (settings.size()),
                [this] (int i) { markChanged (std::uint64_t { 1 } << i); },
                [this] (int i, bool begin)
                {
                    const std::scoped_lock lock (listenerLock);
                    pendingGestures.emplace_back (i, begin);
                }));
        gliding.assign (settings.size(), 0.0f);
    }

    // cr::Processor
    std::string name() const override { return title; }
    bool acceptsMidi() const override { return false; }

    void prepare (double sampleRate, int) override
    {
        rate = sampleRate > 0 ? sampleRate : 48000.0;
        glide = 1.0f - std::exp (-static_cast<float> (runLength) / static_cast<float> (rate * 0.02));
        for (std::size_t i = 0; i < settings.size(); ++i) gliding[i] = settings[i]->getValue();
        allocate();
        clear();
    }

    void process (cr::AudioBlock& audio, cr::MidiEvents&) override
    {
        if (audio.channels() < 1) return;
        const ScopedNoDenormals noDenormals;
        float spare[runLength];
        bool sound = true;
        for (int first = 0; first < audio.frames(); first += runLength)
        {
            const int frames = std::min (runLength, audio.frames() - first);
            float* left = audio.channel (0) + first;
            float* right = audio.channels() > 1 ? audio.channel (1) + first : spare;
            if (right == spare) std::copy (left, left + frames, spare);
            // One bad sample from the instrument before it would stay in a feedback loop for good.
            for (int i = 0; i < frames; ++i)
            {
                if (! std::isfinite (left[i]))  left[i] = 0.0f;
                if (! std::isfinite (right[i])) right[i] = 0.0f;
            }
            for (std::size_t i = 0; i < settings.size(); ++i)
            {
                const auto target = settings[i]->getValue();
                const auto distance = target - gliding[i];
                gliding[i] = settings[i]->isDiscrete() || std::abs (distance) < 1.0e-5f ? target : gliding[i] + distance * glide;
            }
            render (left, right, frames);
            for (int i = 0; i < frames; ++i) sound = sound && std::isfinite (left[i]) && std::isfinite (right[i]);
        }
        if (! sound)
        {
            clear();
            audio.clear();
        }
    }

    std::vector<std::uint8_t> getState() override
    {
        cv::Object out;
        for (const auto& setting : settings) out.set (setting->spec.id, static_cast<double> (setting->getValue()));
        const auto json = toJson (cv::Value (std::move (out)));
        return { json.begin(), json.end() };
    }
    void setState (const std::uint8_t* data, std::size_t size) override { trySetState (data, size); }
    bool trySetState (const std::uint8_t* data, std::size_t size) override
    {
        const auto state = fromJson (std::string_view (reinterpret_cast<const char*> (data), size));
        if (! state.isObject()) return false;
        for (auto& setting : settings)
            setting->setValue (static_cast<float> (doubleOf (propOr (state, setting->spec.id, static_cast<double> (setting->getDefaultValue())))));
        markChanged ((std::uint64_t { 1 } << settings.size()) - 1);
        return true;
    }

    // cr::ParameterOwner
    std::vector<cr::Parameter*> getParameters() override
    {
        std::vector<cr::Parameter*> out;
        for (const auto& setting : settings) out.push_back (setting.get());
        return out;
    }

    std::optional<SettingView> view (const std::string& id) const
    {
        for (const auto& setting : settings)
            if (id == setting->spec.id)
            {
                const auto at = setting->getValue();
                const auto off = setting->spec.offAt;
                return SettingView { at, setting->realOf (at), (off == OffAt::low && at <= 0.0f) || (off == OffAt::high && at >= 1.0f),
                                     setting->getNumSteps(), setting->getText (at, 0) };
            }
        return {};
    }

    // ListenableProcessor: told on the controlling thread, as the worker's proxy tells its own.
    void addListener (ProcessorListener* listener) override
    {
        const std::scoped_lock lock (listenerLock);
        if (std::find (listeners.begin(), listeners.end(), listener) == listeners.end()) listeners.push_back (listener);
    }
    void removeListener (ProcessorListener* listener) override
    {
        const std::scoped_lock lock (listenerLock);
        std::erase (listeners, listener);
    }
    void deliverPendingChanges() override
    {
        std::vector<std::pair<int, bool>> gestures;
        std::vector<ProcessorListener*> toTell;
        {
            const std::scoped_lock lock (listenerLock);
            gestures.swap (pendingGestures);
            toTell = listeners;
        }
        auto bits = changedBits.exchange (0, std::memory_order_acq_rel);
        for (auto* listener : toTell)
        {
            for (const auto& [i, begin] : gestures)
                if (begin) listener->processorParameterChangeGestureBegin (this, i);
                else       listener->processorParameterChangeGestureEnd (this, i);
            for (auto left = bits; left != 0; left &= left - 1)
            {
                const auto i = std::countr_zero (left);
                listener->processorParameterChanged (this, i, settings[static_cast<std::size_t> (i)]->getValue());
            }
        }
    }

protected:
    /** Main thread: buffers for `rate`. */
    virtual void allocate() {}
    /** Forgets every sound still in it. */
    virtual void clear() noexcept = 0;
    /** Audio thread: at most runLength frames, in place. */
    virtual void render (float* left, float* right, int frames) noexcept = 0;

    /** The setting now, gliding, in its own unit. */
    float now (int i) const noexcept { return settings[static_cast<std::size_t> (i)]->realOf (gliding[static_cast<std::size_t> (i)]); }
    /** Where it was put, for what does not glide (a tail's length, a choice). */
    float put (int i) const noexcept
    {
        const auto& setting = *settings[static_cast<std::size_t> (i)];
        return setting.realOf (setting.getValue());
    }
    bool isOff (int i) const noexcept
    {
        const auto at = gliding[static_cast<std::size_t> (i)];
        const auto off = settings[static_cast<std::size_t> (i)]->spec.offAt;
        return (off == OffAt::low && at <= 0.0f) || (off == OffAt::high && at >= 1.0f);
    }

    double rate = 48000.0;

private:
    void markChanged (std::uint64_t bits) noexcept { changedBits.fetch_or (bits, std::memory_order_acq_rel); }

    const std::string title;
    std::vector<std::unique_ptr<Setting>> settings;
    std::vector<float> gliding;
    float glide = 1.0f;
    std::atomic<std::uint64_t> changedBits { 0 };
    std::mutex listenerLock;
    std::vector<ProcessorListener*> listeners;
    std::vector<std::pair<int, bool>> pendingGestures;
};

/** The audio-EQ-cookbook low-pass, beside the ones cr::Biquad has. */
cr::Biquad lowPass (double rate, double hz, double q = 0.70710678118654752) noexcept
{
    const double w = 2.0 * cr::pi * hz / rate, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
    return cr::Biquad::normalised ((1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
}

struct StereoFilter
{
    void set (const cr::Biquad& q) noexcept { left.set (q); right.set (q); }
    void reset() noexcept { left.reset(); right.reset(); }
    cr::BiquadFilter left, right;
};

/** A ring of samples whose length is a power of two, read any number of samples back. */
class Ring
{
public:
    void allocate (double samples)
    {
        std::size_t size = 16;
        while (static_cast<double> (size) < samples + 8.0) size *= 2;
        data.assign (size, 0.0f);
        mask = size - 1;
        at = 0;
    }
    void reset() noexcept { std::fill (data.begin(), data.end(), 0.0f); }
    void write (float sample) noexcept { data[at] = sample; at = (at + 1) & mask; }
    /** The sample written `back` writes ago (1 = the last one), between two samples in a line. */
    float read (float back) const noexcept
    {
        const auto kept = std::clamp (back, 1.0f, static_cast<float> (mask - 1));
        const auto whole = static_cast<std::size_t> (kept);
        const auto part = kept - static_cast<float> (whole);
        const auto newer = data[(at - whole) & mask], older = data[(at - whole - 1) & mask];
        return newer + part * (older - newer);
    }

private:
    std::vector<float> data { std::vector<float> (16, 0.0f) };
    std::size_t mask = 15, at = 0;
};

// -- Reverb --------------------------------------------------------------------------------------

/** Eight delay lines feeding each other through a matrix that keeps the energy as it is, so only
    the lines' own gain makes the sound die away, and that gain is worked out from Decay. Four
    all-passes a side before them thicken what goes in; a filter in each line makes the highs go
    first; the lines' lengths drift a little so the tail does not ring on one note. */
class Reverb final : public Effect
{
    enum { size, decay, preDelay, damping, lowCut, movement, width };

public:
    Reverb() : Effect ("Reverb", {
        { "size",     "Size",      "Space", Scale::linear,      20, 150, 90, "%" },
        { "decay",    "Decay",     "Space", Scale::logarithmic, 0.2f, 20, 2.2f, "s" },
        { "predelay", "Pre-delay", "Space", Scale::linear,      0, 200, 12, "ms" },
        { "damping",  "Damping", "Tone", Scale::logarithmic, 1000, 20000, 6500, "Hz" },
        { "lowcut",   "Low cut",   "Tone",  Scale::logarithmic, 20, 600, 120, "Hz", OffAt::low },
        { "movement", "Movement",  "Tone",  Scale::linear,      0, 100, 30, "%" },
        { "width",    "Width",     "Tone",  Scale::linear,      0, 100, 100, "%" } }) {}

    double tailSeconds() const override { return std::max (4.0, static_cast<double> (put (decay)) + put (preDelay) * 0.001); }

private:
    static constexpr int lines = 8, spreaders = 4;
    static constexpr std::array<float, lines> lineMs { 31.7f, 37.3f, 41.1f, 47.9f, 53.3f, 59.9f, 67.1f, 73.7f };
    static constexpr std::array<std::array<float, spreaders>, 2> spreadMs { { { 4.77f, 3.59f, 12.73f, 9.31f }, { 4.93f, 3.41f, 12.29f, 9.67f } } };
    static constexpr std::array<float, spreaders> spreadGain { 0.72f, 0.72f, 0.62f, 0.62f };
    static constexpr float driftMs = 0.5f;

    void allocate() override
    {
        const auto perMs = rate * 0.001;
        for (auto& ring : before) ring.allocate (200.0 * perMs);
        for (std::size_t side = 0; side < 2; ++side)
            for (std::size_t s = 0; s < spreaders; ++s) spread[side][s].allocate (spreadMs[side][s] * perMs);
        for (std::size_t i = 0; i < lines; ++i) line[i].allocate ((lineMs[i] * 1.5 + 2.0 * driftMs) * perMs);
    }

    void clear() noexcept override
    {
        for (auto& ring : before) ring.reset();
        for (auto& side : spread) for (auto& ring : side) ring.reset();
        for (auto& ring : line) ring.reset();
        held.fill (0.0f);
        cut.reset();
        cutAt = -1.0f;
        for (std::size_t i = 0; i < lines; ++i) phase[i] = static_cast<float> (i) / lines;
    }

    void render (float* left, float* right, int frames) noexcept override
    {
        const auto perMs = static_cast<float> (rate * 0.001);
        const auto scale = now (size) * 0.01f, seconds = now (decay);
        const auto wait = 1.0f + now (preDelay) * perMs;
        const auto drift = now (movement) * 0.01f * driftMs * perMs;
        const auto side = now (width) * 0.01f;
        const auto dampHz = std::min (now (damping), static_cast<float> (rate * 0.45));
        const auto damp = 1.0f - std::exp (-2.0f * static_cast<float> (cr::pi) * dampHz / static_cast<float> (rate));
        if (const auto hz = now (lowCut); hz != cutAt)
        {
            cutAt = hz;
            cut.set (cr::Biquad::highPass (rate, hz));
        }

        std::array<float, lines> length {}, gain {}, sway {}, swayStep {};
        float energy = 0;
        for (std::size_t i = 0; i < lines; ++i)
        {
            length[i] = lineMs[i] * scale * perMs;
            gain[i] = std::pow (10.0f, -3.0f * (lineMs[i] * scale * 0.001f) / seconds);
            energy += gain[i] * gain[i] / lines;
            // Each line sways at its own slow speed: worked out once a run and drawn straight in it.
            const auto swayAt = [&] (float p) { return drift * std::sin (2.0f * static_cast<float> (cr::pi) * p); };
            sway[i] = swayAt (phase[i]);
            phase[i] += (0.31f + 0.07f * static_cast<float> (i)) * static_cast<float> (frames) / static_cast<float> (rate);
            phase[i] -= std::floor (phase[i]);
            swayStep[i] = (swayAt (phase[i]) - sway[i]) / static_cast<float> (frames);
        }
        // A long tail piles up in the lines; taking half of that back keeps Decay from being a level knob.
        const auto level = 0.7f * std::pow (std::max (1.0e-4f, 1.0f - energy), 0.25f);

        for (int n = 0; n < frames; ++n)
        {
            std::array<float, 2> in { cut.left.process (left[n]), cut.right.process (right[n]) };
            for (std::size_t c = 0; c < 2; ++c)
            {
                before[c].write (in[c]);
                auto x = before[c].read (wait);
                for (std::size_t s = 0; s < spreaders; ++s)
                {
                    auto& ring = spread[c][s];
                    const auto late = ring.read (spreadMs[c][s] * perMs);
                    const auto fresh = x - spreadGain[s] * late;
                    ring.write (fresh);
                    x = late + spreadGain[s] * fresh;
                }
                in[c] = x;
            }

            std::array<float, lines> out {};
            float sum = 0;
            for (std::size_t i = 0; i < lines; ++i)
            {
                const auto read = line[i].read (length[i] + driftMs * perMs + sway[i] + swayStep[i] * static_cast<float> (n));
                held[i] += damp * (read - held[i]);
                out[i] = held[i] * gain[i];
                sum += out[i];
            }
            sum *= 2.0f / lines;
            for (std::size_t i = 0; i < lines; ++i)
                line[i].write (out[i] - sum + 0.5f * in[i & 1]);

            const auto wetLeft  = level * (out[0] - out[2] + out[4] - out[6]);
            const auto wetRight = level * (out[1] - out[3] + out[5] - out[7]);
            const auto middle = 0.5f * (wetLeft + wetRight), edge = 0.5f * side * (wetLeft - wetRight);
            left[n] = middle + edge;
            right[n] = middle - edge;
        }
    }

    std::array<Ring, 2> before;
    std::array<std::array<Ring, spreaders>, 2> spread;
    std::array<Ring, lines> line;
    std::array<float, lines> held {}, phase {};
    StereoFilter cut;
    float cutAt = -1.0f;
};

// -- Delay ---------------------------------------------------------------------------------------

constexpr double longestDelay = 6.0;      // a half note at 20 beats a minute

/** Echoes, in milliseconds or in notes of the song's tempo, each one filtered a little more than
    the one before. A new time fades in over the old one, so moving it does not bend the pitch. */
class Delay final : public Effect
{
    enum { sync, note, time, feedback, pingPong, lowCut, highCut, wobble };

public:
    explicit Delay (std::function<double()> tempoToUse)
        : Effect ("Delay", {
            { "sync",     "Follow tempo", "Time", Scale::choice, 0, 1, 1, "", OffAt::never, { "Off", "On" } },
            { "note",     "Note",     "Time",  Scale::choice, 0, 7, 3, "", OffAt::never,
              { "1/16", "1/8 triplet", "1/8", "1/8 dotted", "1/4 triplet", "1/4", "1/4 dotted", "1/2" } },
            { "time",     "Time",     "Time",  Scale::logarithmic, 10, 2000, 350, "ms" },
            { "feedback", "Feedback", "Echoes", Scale::linear,     0, 95, 35, "%" },
            { "pingpong", "Side to side", "Echoes", Scale::choice, 0, 1, 0, "", OffAt::never, { "Off", "On" } },
            { "lowcut",   "Low cut",  "Tone",  Scale::logarithmic, 20, 1000, 120, "Hz", OffAt::low },
            { "highcut",  "High cut", "Tone",  Scale::logarithmic, 1000, 20000, 6000, "Hz", OffAt::high },
            { "wobble",   "Wobble",   "Tone",  Scale::linear,      0, 100, 0, "%" } }),
          tempo (std::move (tempoToUse)) {}

    double tailSeconds() const override
    {
        const auto left = put (feedback) * 0.01f;
        const auto echoes = left > 0.01f ? 1.0 + 3.0 / -std::log10 (static_cast<double> (left)) : 1.0;
        return std::clamp (echoes * wantedSeconds(), 1.0, 60.0);
    }

private:
    static constexpr float wobbleMs = 3.0f;

    double wantedSeconds() const noexcept
    {
        return delaySeconds (put (sync) > 0.5f, static_cast<int> (put (note)), put (time), tempo ? tempo() : 120.0);
    }

    void allocate() override
    {
        for (auto& ring : echo) ring.allocate ((longestDelay + 2.0 * wobbleMs * 0.001) * rate);
        fadeFrames = std::max (1, static_cast<int> (rate * 0.05));
    }
    void clear() noexcept override
    {
        for (auto& ring : echo) ring.reset();
        low.reset();
        high.reset();
        lowAt = highAt = -1.0f;
        phase = 0;
        fading = 0;
        from = to = static_cast<float> (wantedSeconds() * rate);
    }

    void render (float* left, float* right, int frames) noexcept override
    {
        if (fading == 0)
        {
            const auto wanted = static_cast<float> (wantedSeconds() * rate);
            if (std::abs (wanted - to) >= 1.0f) { from = to; to = wanted; fading = fadeFrames; }
        }
        const bool cutsLow = ! isOff (lowCut), cutsHigh = ! isOff (highCut);
        if (const auto hz = now (lowCut); hz != lowAt) { lowAt = hz; low.set (cr::Biquad::highPass (rate, hz)); }
        if (const auto hz = std::min (now (highCut), static_cast<float> (rate * 0.45)); hz != highAt) { highAt = hz; high.set (lowPass (rate, hz)); }

        const auto keep = now (feedback) * 0.01f;
        const bool across = put (pingPong) >= 0.5f;
        const auto depth = now (wobble) * 0.01f * wobbleMs * 0.001f * static_cast<float> (rate);
        const auto swayAt = [depth] (float p) { return depth * (1.0f + std::sin (2.0f * static_cast<float> (cr::pi) * p)); };
        const auto swayFirst = swayAt (phase);
        phase += 0.6f * static_cast<float> (frames) / static_cast<float> (rate);
        phase -= std::floor (phase);
        const auto swayStep = (swayAt (phase) - swayFirst) / static_cast<float> (frames);

        for (int n = 0; n < frames; ++n)
        {
            const auto sway = swayFirst + swayStep * static_cast<float> (n);
            const auto fresh = fading > 0 ? 1.0f - static_cast<float> (fading) / static_cast<float> (fadeFrames) : 1.0f;
            const auto read = [&] (const Ring& ring)
            {
                const auto next = ring.read (to + sway);
                return fading > 0 ? next * fresh + ring.read (from + sway) * (1.0f - fresh) : next;
            };
            const auto wetLeft = read (echo[0]), wetRight = read (echo[1]);
            if (fading > 0) --fading;

            auto intoLeft  = across ? 0.5f * (left[n] + right[n]) + keep * wetRight : left[n] + keep * wetLeft;
            auto intoRight = across ? keep * wetLeft                                 : right[n] + keep * wetRight;
            if (cutsLow)  { intoLeft = low.left.process (intoLeft);   intoRight = low.right.process (intoRight); }
            if (cutsHigh) { intoLeft = high.left.process (intoLeft);  intoRight = high.right.process (intoRight); }
            echo[0].write (intoLeft);
            echo[1].write (intoRight);
            left[n] = wetLeft;
            right[n] = wetRight;
        }
    }

    std::function<double()> tempo;
    std::array<Ring, 2> echo;
    StereoFilter low, high;
    float lowAt = -1.0f, highAt = -1.0f, phase = 0, from = 1, to = 1;
    int fading = 0, fadeFrames = 1;
};

// -- Compressor ----------------------------------------------------------------------------------

/** Turns down what is louder than Threshold, both sides by the same amount so the picture does not
    move. Attack and Release are how fast the turning down follows, in decibels. */
class Compressor final : public Effect
{
    enum { threshold, ratio, knee, attack, release, ignoreLows, makeUp };

public:
    Compressor() : Effect ("Compressor", {
        { "threshold", "Threshold", "Amount", Scale::linear,      -60, 0, -20, "dB" },
        { "ratio",     "Ratio",     "Amount", Scale::logarithmic, 1, 20, 4, ":1" },
        { "knee",      "Soft knee", "Amount", Scale::linear,      0, 24, 6, "dB" },
        { "attack",    "Attack",    "Speed",  Scale::logarithmic, 0.1f, 200, 10, "ms" },
        { "release",   "Release",   "Speed",  Scale::logarithmic, 10, 2000, 150, "ms" },
        { "lows",      "Ignore below", "Speed", Scale::logarithmic, 20, 500, 20, "Hz", OffAt::low },
        { "makeup",    "Make-up",   "Amount", Scale::linear,      0, 24, 0, "dB" } }) {}

private:
    void clear() noexcept override { listen.reset(); listenAt = -1.0f; reduction = 0.0f; }

    void render (float* left, float* right, int frames) noexcept override
    {
        const auto limit = now (threshold), slope = 1.0f - 1.0f / now (ratio), soft = now (knee), up = now (makeUp);
        const auto follow = [this] (float ms) { return 1.0f - std::exp (-1.0f / static_cast<float> (rate * ms * 0.001)); };
        const auto down = follow (now (attack)), back = follow (now (release));
        const bool skipLows = ! isOff (ignoreLows);
        if (const auto hz = now (ignoreLows); hz != listenAt) { listenAt = hz; listen.set (cr::Biquad::highPass (rate, hz)); }

        for (int n = 0; n < frames; ++n)
        {
            const auto heardLeft = skipLows ? listen.left.process (left[n]) : left[n];
            const auto heardRight = skipLows ? listen.right.process (right[n]) : right[n];
            const auto over = cr::gainToDecibels (std::max (std::abs (heardLeft), std::abs (heardRight))) - limit;

            float wanted = 0;
            if (2.0f * over >= soft) wanted = slope * over;
            else if (2.0f * over > -soft)
            {
                const auto into = over + 0.5f * soft;
                wanted = slope * into * into / (2.0f * soft);
            }
            reduction += (wanted > reduction ? down : back) * (wanted - reduction);
            const auto gain = cr::decibelsToGain (up - reduction);
            left[n] *= gain;
            right[n] *= gain;
        }
    }

    StereoFilter listen;
    float listenAt = -1.0f, reduction = 0.0f;
};

// -- EQ ------------------------------------------------------------------------------------------

/** A cut at either end, a shelf at either end and two bells between them. */
class Eq final : public Effect
{
    enum { lowCut, lowHz, lowDb, midOneHz, midOneDb, midOneQ, midTwoHz, midTwoDb, midTwoQ, highHz, highDb, highCut, output };

public:
    Eq() : Effect ("EQ", {
        { "lowcut",  "Low cut",   "Low",   Scale::logarithmic, 20, 1000, 20, "Hz", OffAt::low },
        { "lowhz",   "Low at",    "Low",   Scale::logarithmic, 30, 500, 100, "Hz" },
        { "lowdb",   "Low",       "Low",   Scale::linear,      -18, 18, 0, "dB" },
        { "mid1hz",  "Mid 1 at",  "Mid 1", Scale::logarithmic, 60, 8000, 400, "Hz" },
        { "mid1db",  "Mid 1",     "Mid 1", Scale::linear,      -18, 18, 0, "dB" },
        { "mid1q",   "Mid 1 focus", "Mid 1", Scale::logarithmic, 0.3f, 8, 1, "" },
        { "mid2hz",  "Mid 2 at",  "Mid 2", Scale::logarithmic, 200, 16000, 2500, "Hz" },
        { "mid2db",  "Mid 2",     "Mid 2", Scale::linear,      -18, 18, 0, "dB" },
        { "mid2q",   "Mid 2 focus", "Mid 2", Scale::logarithmic, 0.3f, 8, 1, "" },
        { "highhz",  "High at",   "High",  Scale::logarithmic, 1500, 16000, 8000, "Hz" },
        { "highdb",  "High",      "High",  Scale::linear,      -18, 18, 0, "dB" },
        { "highcut", "High cut",  "High",  Scale::logarithmic, 1000, 20000, 20000, "Hz", OffAt::high },
        { "output",  "Output",    "High",  Scale::linear,      -18, 18, 0, "dB" } }) {}

private:
    void clear() noexcept override
    {
        for (auto& stage : stages) stage.reset();
        known.fill (-1.0e9f);
    }

    void render (float* left, float* right, int frames) noexcept override
    {
        std::array<float, 12> wanted {};
        for (std::size_t i = 0; i < wanted.size(); ++i) wanted[i] = now (static_cast<int> (i));
        if (wanted != known)
        {
            known = wanted;
            const auto top = rate * 0.45;
            const auto hz = [&] (int i) { return std::min<double> (wanted[static_cast<std::size_t> (i)], top); };
            const auto gain = [&] (int i) { return static_cast<double> (cr::decibelsToGain (wanted[static_cast<std::size_t> (i)])); };
            const auto focus = [&] (int i) { return static_cast<double> (wanted[static_cast<std::size_t> (i)]); };
            stages[0].set (cr::Biquad::highPass (rate, hz (lowCut)));
            stages[1].set (cr::Biquad::lowShelf (rate, hz (lowHz), 0.707, gain (lowDb)));
            stages[2].set (cr::Biquad::peak (rate, hz (midOneHz), focus (midOneQ), gain (midOneDb)));
            stages[3].set (cr::Biquad::peak (rate, hz (midTwoHz), focus (midTwoQ), gain (midTwoDb)));
            stages[4].set (cr::Biquad::highShelf (rate, hz (highHz), 0.707, gain (highDb)));
            stages[5].set (lowPass (rate, hz (highCut)));
        }
        const std::array<bool, 6> used { ! isOff (lowCut), true, true, true, true, ! isOff (highCut) };
        const auto level = cr::decibelsToGain (now (output));
        for (std::size_t s = 0; s < stages.size(); ++s)
            if (used[s])
                for (int n = 0; n < frames; ++n)
                {
                    left[n] = stages[s].left.process (left[n]);
                    right[n] = stages[s].right.process (right[n]);
                }
        for (int n = 0; n < frames; ++n) { left[n] *= level; right[n] *= level; }
    }

    std::array<StereoFilter, 6> stages;
    std::array<float, 12> known {};
};

PluginClassRecord describe (const char* id, const char* name, const char* category)
{
    PluginClassRecord record;
    record.ceId = id;
    record.name = name;
    record.vendor = "HoSTage";
    record.category = category;
    record.formatName = "Built in";
    record.descriptionXml = id;     // what the instantiator is handed, and knows them by
    return record;
}

} // namespace

const ModuleRecord& effectsModule()
{
    static const auto module = []
    {
        ModuleRecord record;
        record.path = moduleId;
        record.classes = { describe (reverbId, "Reverb", "Fx|Reverb"), describe (delayId, "Delay", "Fx|Delay"),
                           describe (compressorId, "Compressor", "Fx|Dynamics"), describe (eqId, "EQ", "Fx|EQ") };
        return record;
    }();
    return module;
}

const PluginClassRecord* findEffect (const std::string& ceId)
{
    for (const auto& record : effectsModule().classes)
        if (record.ceId == ceId) return &record;
    return nullptr;
}

float mixWhenInserted (const std::string& ceId)
{
    return ceId == reverbId ? 0.25f : ceId == delayId ? 0.3f : 1.0f;
}

std::unique_ptr<cr::Processor> createEffect (const std::string& ceId, std::function<double()> tempo)
{
    if (ceId == reverbId)     return std::make_unique<Reverb>();
    if (ceId == delayId)      return std::make_unique<Delay> (std::move (tempo));
    if (ceId == compressorId) return std::make_unique<Compressor>();
    if (ceId == eqId)         return std::make_unique<Eq>();
    return nullptr;
}

bool isEffect (const cr::Processor& processor) { return dynamic_cast<const Effect*> (&processor) != nullptr; }

std::optional<SettingView> settingOf (const cr::Processor& processor, const std::string& id)
{
    const auto* effect = dynamic_cast<const Effect*> (&processor);
    return effect != nullptr ? effect->view (id) : std::nullopt;
}

double delaySeconds (bool followsTempo, int note, double milliseconds, double tempo) noexcept
{
    static constexpr std::array<double, 8> beats { 0.25, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0 };
    if (! followsTempo) return milliseconds * 0.001;
    return std::min (longestDelay, beats[static_cast<std::size_t> (std::clamp (note, 0, 7))] * 60.0 / std::max (20.0, tempo));
}

} // namespace conspire::host::builtin
