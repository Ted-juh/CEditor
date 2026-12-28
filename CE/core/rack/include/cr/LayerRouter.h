// cr/LayerRouter.h — one decision for every live note before the rack fans out to its parts.
//
// A round-robin decision cannot live in each part's filter: all of them see the same input and
// would each decide that they won. The router runs once per block, writes a private MIDI list
// for every grouped part, and remembers the winners so the matching note-off reaches exactly
// those parts. Ungrouped parts keep reading the original input.
//
// Continuous sources (a controller, expression, a macro) also publish a gain per member that
// the part's fader stage reads later in the same block, so a crossfade is an audio fade rather
// than a velocity trick that only changes the next note.
//
// The configuration travels inside the rack's render plan, so the audio thread never takes a
// lock for it: a new plan with a new revision resets the router's note memory.

#pragma once

#include "Midi.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace cr
{

class LayerRouter
{
public:
    static constexpr int maxParts = 64;
    static constexpr int maxGroups = 32;
    static constexpr int maxMembers = 8;

    enum class Allocation { all = 0, roundRobin, leastBusy };
    enum class Source { velocity = 0, key, cc, expression, macro };

    struct Member
    {
        int partIndex = -1;
        float minimum = 0.0f;
        float maximum = 1.0f;
        float crossfade = 0.0f;
    };

    struct Group
    {
        Allocation allocation = Allocation::all;
        Source source = Source::velocity;
        int controller = 11;
        std::uint64_t macroKey = 0;
        float initialSourceValue = 0.0f;
        int memberCount = 0;
        std::array<Member, maxMembers> members {};
    };

    struct Configuration
    {
        int groupCount = 0;
        std::array<Group, maxGroups> groups {};
        std::array<bool, maxParts> routed {};
    };

    struct PlayedNote
    {
        unsigned serial = 0;
        int key = -1, channel = 0, velocity = 0;
        std::array<int, maxParts> velocityByPart {}, percentByPart {};
    };

    LayerRouter()
    {
        for (auto& gain : partGains) gain.store (1.0f);
    }

    static std::uint64_t macroKeyFor (std::string_view macroId) noexcept
    {
        std::uint64_t h = 1469598103934665603ull;   // FNV-1a
        for (const unsigned char c : macroId) { h ^= c; h *= 1099511628211ull; }
        return h;
    }

    /** Main thread: room for each part's private list. */
    void prepare (int maxFrames)
    {
        const int events = std::max (256, maxFrames * 2);
        for (auto& output : outputs) output.reserve (events, events * 3);
    }

    // -- main thread ---------------------------------------------------------------------------

    /** Records the configuration the next plan will carry. False when it is the one already
        recorded, so callers do not release held notes for an unrelated rack edit. */
    bool setConfiguration (Configuration next) noexcept
    {
        next.groupCount = std::clamp (next.groupCount, 0, maxGroups);
        for (int i = 0; i < next.groupCount; ++i)
            next.groups[(size_t) i].memberCount = std::clamp (next.groups[(size_t) i].memberCount, 0, maxMembers);
        if (same (mainConfiguration, next))
            return false;
        mainConfiguration = next;
        ++mainRevision;
        return true;
    }

    const Configuration& configuration() const noexcept { return mainConfiguration; }
    std::uint64_t revision() const noexcept             { return mainRevision; }

    void setMacroSourceValue (std::string_view macroId, float value) noexcept
    {
        const auto key = macroKeyFor (macroId);
        for (int i = 0; i < mainConfiguration.groupCount; ++i)
            if (mainConfiguration.groups[(size_t) i].source == Source::macro
                && mainConfiguration.groups[(size_t) i].macroKey == key)
                macroValues[(size_t) i].store (std::clamp (value, 0.0f, 1.0f));
    }

    PlayedNote lastPlayed() const noexcept
    {
        PlayedNote copy;
        for (;;)
        {
            const auto before = playedSequence.load (std::memory_order_acquire);
            if ((before & 1u) != 0) continue;
            copy = played;
            std::atomic_thread_fence (std::memory_order_acquire);
            if (playedSequence.load (std::memory_order_relaxed) == before) return copy;
        }
    }

    // -- audio thread --------------------------------------------------------------------------

    bool routesPart (int partIndex) const noexcept
    {
        return partIndex >= 0 && partIndex < maxParts && routedParts[(size_t) partIndex].load();
    }

    const MidiEvents& outputFor (int partIndex) const noexcept
    {
        return outputs[(size_t) std::clamp (partIndex, 0, maxParts - 1)];
    }

    float gainForPart (int partIndex) const noexcept
    {
        return partIndex >= 0 && partIndex < maxParts ? partGains[(size_t) partIndex].load() : 1.0f;
    }

    void process (const MidiEvents& input, const Configuration& current, std::uint64_t revision) noexcept
    {
        for (auto& output : outputs) output.clear();

        if (revision != appliedRevision)
        {
            appliedRevision = revision;
            assigned.fill (0);
            activeCounts.fill (0);
            roundRobin.fill (0);
            sourceValues.fill (0.0f);
            for (int part = 0; part < maxParts; ++part)
            {
                routedParts[(size_t) part].store (current.routed[(size_t) part]);
                partGains[(size_t) part].store (1.0f);
            }
            for (int group = 0; group < current.groupCount; ++group)
                macroValues[(size_t) group].store (current.groups[(size_t) group].initialSourceValue);
        }

        // Continuous gains move even in a block with no MIDI: a macro is a main-thread write.
        updateContinuousGains (current);

        for (const auto event : input)
        {
            if (event.isController())
                rememberController (current, event);
            if (event.isNoteOn())  { routeNoteOn (current, event); continue; }
            if (event.isNoteOff()) { routeNoteOff (event); continue; }

            // Every grouped member gets controllers, clocks and expression; a part is in at most
            // one group, so this adds once.
            for (int part = 0; part < maxParts; ++part)
                if (current.routed[(size_t) part])
                    outputs[(size_t) part].add (event);
        }

        updateContinuousGains (current);
    }

private:
    static bool same (const Configuration& a, const Configuration& b) noexcept
    {
        if (a.groupCount != b.groupCount || a.routed != b.routed) return false;
        for (int g = 0; g < a.groupCount; ++g)
        {
            const auto& l = a.groups[(size_t) g];
            const auto& r = b.groups[(size_t) g];
            if (l.allocation != r.allocation || l.source != r.source || l.controller != r.controller
                || l.macroKey != r.macroKey || l.initialSourceValue != r.initialSourceValue
                || l.memberCount != r.memberCount)
                return false;
            for (int m = 0; m < l.memberCount; ++m)
            {
                const auto& x = l.members[(size_t) m];
                const auto& y = r.members[(size_t) m];
                if (x.partIndex != y.partIndex || x.minimum != y.minimum || x.maximum != y.maximum
                    || x.crossfade != y.crossfade)
                    return false;
            }
        }
        return true;
    }

    static bool continuous (Source s) noexcept
    {
        return s == Source::cc || s == Source::expression || s == Source::macro;
    }

    static bool validPart (int part) noexcept { return part >= 0 && part < maxParts; }

    static float memberWeight (const Member& member, float value) noexcept
    {
        const auto low = std::clamp (member.minimum, 0.0f, 1.0f);
        const auto high = std::clamp (member.maximum, low, 1.0f);
        const auto fade = std::clamp (member.crossfade, 0.0f, 0.5f);
        if (fade <= 0.0f)
            return value >= low && value <= high ? 1.0f : 0.0f;
        float lower = 1.0f, upper = 1.0f;
        if (low > 0.0f)  lower = std::clamp ((value - (low - fade)) / (2.0f * fade), 0.0f, 1.0f);
        if (high < 1.0f) upper = std::clamp (((high + fade) - value) / (2.0f * fade), 0.0f, 1.0f);
        return std::min (lower, upper);
    }

    float sourceValue (const Group& group, int index, const MidiEvent& event) const noexcept
    {
        if (group.source == Source::velocity) return (float) event.velocity() / 127.0f;
        if (group.source == Source::key)      return (float) event.note() / 127.0f;
        if (group.source == Source::macro)    return macroValues[(size_t) index].load();
        return sourceValues[(size_t) index];
    }

    void rememberController (const Configuration& config, const MidiEvent& event) noexcept
    {
        for (int g = 0; g < config.groupCount; ++g)
        {
            const auto& group = config.groups[(size_t) g];
            const auto expected = group.source == Source::expression ? 11 : group.controller;
            if ((group.source == Source::cc || group.source == Source::expression)
                && event.controllerNumber() == expected)
                sourceValues[(size_t) g] = (float) event.controllerValue() / 127.0f;
        }
    }

    void sendOffMask (std::uint64_t mask, int channel, int note, int time) noexcept
    {
        for (int part = 0; part < maxParts; ++part)
            if ((mask & (std::uint64_t (1) << (unsigned) part)) != 0)
            {
                outputs[(size_t) part].noteOff (time, channel, note);
                activeCounts[(size_t) part] = std::max (0, activeCounts[(size_t) part] - 1);
            }
    }

    void routeNoteOn (const Configuration& config, const MidiEvent& event) noexcept
    {
        const auto channel = event.channel(), note = event.note(), time = event.time;
        const auto key = (size_t) ((channel - 1) * 128 + note);
        if (assigned[key] != 0)
            sendOffMask (assigned[key], channel, note, time);
        assigned[key] = 0;

        PlayedNote result;
        result.key = note;
        result.velocity = event.velocity();
        result.channel = channel;
        for (size_t i = 0; i < config.routed.size(); ++i)
            if (! config.routed[i]) { result.velocityByPart[i] = result.velocity; result.percentByPart[i] = 100; }

        for (int g = 0; g < config.groupCount; ++g)
        {
            const auto& group = config.groups[(size_t) g];
            const auto value = sourceValue (group, g, event);
            std::array<float, maxMembers> weights {};
            std::array<int, maxMembers> eligible {};
            int eligibleCount = 0;
            for (int m = 0; m < group.memberCount; ++m)
            {
                const auto& member = group.members[(size_t) m];
                if (! validPart (member.partIndex)) continue;
                weights[(size_t) m] = memberWeight (member, value);
                if (weights[(size_t) m] > 0.0f) eligible[(size_t) eligibleCount++] = m;
            }

            std::uint64_t selected = 0;
            if (group.allocation == Allocation::all)
            {
                for (int m = 0; m < group.memberCount; ++m)
                    if (validPart (group.members[(size_t) m].partIndex)
                        && (continuous (group.source) || weights[(size_t) m] > 0.0f))
                        selected |= std::uint64_t (1) << (unsigned) group.members[(size_t) m].partIndex;
            }
            else if (eligibleCount > 0)
            {
                auto winner = eligible[(size_t) (roundRobin[(size_t) g] % eligibleCount)];
                if (group.allocation == Allocation::leastBusy)
                    for (int i = 1; i < eligibleCount; ++i)
                    {
                        const auto candidate = eligible[(size_t) i];
                        if (activeCounts[(size_t) group.members[(size_t) candidate].partIndex]
                            < activeCounts[(size_t) group.members[(size_t) winner].partIndex])
                            winner = candidate;
                    }
                ++roundRobin[(size_t) g];
                selected = std::uint64_t (1) << (unsigned) group.members[(size_t) winner].partIndex;
            }

            for (int m = 0; m < group.memberCount; ++m)
            {
                const auto part = group.members[(size_t) m].partIndex;
                if (! validPart (part) || (selected & (std::uint64_t (1) << (unsigned) part)) == 0)
                    continue;
                int velocity = event.velocity();
                if (! continuous (group.source) && group.allocation == Allocation::all)
                    velocity = std::clamp ((int) std::lround ((float) event.velocity() * weights[(size_t) m]), 1, 127);
                result.velocityByPart[(size_t) part] = velocity;
                result.percentByPart[(size_t) part] = group.allocation != Allocation::all
                    ? 100 : (int) std::lround (100.0f * weights[(size_t) m]);
                outputs[(size_t) part].noteOn (time, channel, note, velocity);
                ++activeCounts[(size_t) part];
            }
            assigned[key] |= selected;
        }

        playedSequence.fetch_add (1, std::memory_order_acq_rel);
        result.serial = played.serial + 1;
        played = result;
        playedSequence.fetch_add (1, std::memory_order_release);
    }

    void routeNoteOff (const MidiEvent& event) noexcept
    {
        const auto key = (size_t) ((event.channel() - 1) * 128 + event.note());
        sendOffMask (assigned[key], event.channel(), event.note(), event.time);
        assigned[key] = 0;
    }

    void updateContinuousGains (const Configuration& config) noexcept
    {
        for (int g = 0; g < config.groupCount; ++g)
        {
            const auto& group = config.groups[(size_t) g];
            if (group.allocation != Allocation::all || ! continuous (group.source)) continue;
            const auto value = group.source == Source::macro ? macroValues[(size_t) g].load()
                                                             : sourceValues[(size_t) g];
            for (int m = 0; m < group.memberCount; ++m)
            {
                const auto& member = group.members[(size_t) m];
                if (validPart (member.partIndex))
                    partGains[(size_t) member.partIndex].store (memberWeight (member, value));
            }
        }
    }

    Configuration mainConfiguration;          // main thread
    std::uint64_t mainRevision = 1;           // main thread; 1 so the first plan applies
    std::uint64_t appliedRevision = 0;        // audio thread

    PlayedNote played;
    std::atomic<unsigned> playedSequence { 0 };
    std::array<MidiEvents, maxParts> outputs;
    std::array<std::atomic<bool>, maxParts> routedParts {};
    std::array<std::atomic<float>, maxParts> partGains;
    std::array<std::atomic<float>, maxGroups> macroValues {};
    std::array<float, maxGroups> sourceValues {};
    std::array<std::uint64_t, 16 * 128> assigned {};
    std::array<int, maxParts> activeCounts {};
    std::array<int, maxGroups> roundRobin {};
};

} // namespace cr
