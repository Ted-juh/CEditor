#include "Ctrl49EffectPage.h"

#include "Ctrl49RackDisplay.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <utility>

namespace conspire::ctrl49
{

namespace
{
    constexpr int curvePoints = 111;        // one every four pixels

    void appendText (Bytes& out, const std::string& text)
    {
        const auto length = std::min (text.size(), kMaxLabelCharacters);
        out.push_back (static_cast<std::uint8_t> (length));
        for (std::size_t i = 0; i < length; ++i)
        {
            const auto byte = static_cast<std::uint8_t> (text[i]);
            out.push_back (byte < 0x80 ? byte : static_cast<std::uint8_t> ('?'));
        }
    }

    std::uint8_t place (double value, double low, double high)
    {
        return static_cast<std::uint8_t> (std::lround (std::clamp ((value - low) / (high - low), 0.0, 1.0) * 250.0));
    }

    /** A value as a knob has room for it: "1/8 dotted" is "1/8 D" there, "4.0 : 1" is "4.0:1". */
    std::string brief (std::string text)
    {
        for (const auto& [from, to] : { std::pair<std::string, std::string> { " triplet", " T" }, { " dotted", " D" }, { " : ", ":" } })
            if (const auto at = text.find (from); at != std::string::npos) text.replace (at, from.size(), to);
        return text;
    }

    struct Mark { std::uint8_t at; std::string text; };

    struct Picture
    {
        std::vector<Mark> across, down;
        std::uint8_t limit = 255;
        std::vector<std::uint8_t> curve;
        std::vector<std::array<std::uint8_t, 2>> dots;
        std::vector<std::array<std::uint8_t, 3>> bars;
        std::array<std::uint8_t, 3> tail {};
    };

    /** What the EQ does at one frequency, in dB: the same second-order filters as the sound, on the
        analogue side, which is where they agree at any sample rate. */
    double eqDb (const std::map<std::string, host::builtin::SettingView>& at, double hz)
    {
        const auto real = [&] (const char* id) { return static_cast<double> (at.at (id).real); };
        const auto off = [&] (const char* id) { return at.at (id).off; };
        auto db = real ("output");
        const auto bell = [&] (double centre, double gain, double focus)
        {
            const auto a = std::pow (10.0, gain / 40.0), w = hz / centre, side = (1 - w * w) * (1 - w * w);
            db += 10 * std::log10 ((side + std::pow (a * w / focus, 2)) / (side + std::pow (w / (a * focus), 2)));
        };
        const auto shelf = [&] (double w, double gain)
        {
            const auto a = std::pow (10.0, gain / 40.0), slope = a * w * w / 0.5;
            db += 20 * std::log10 (a) + 10 * std::log10 ((std::pow (a - w * w, 2) + slope) / (std::pow (1 - a * w * w, 2) + slope));
        };
        if (! off ("lowcut"))  db -= 10 * std::log10 (1 + std::pow (hz / real ("lowcut"), -4));
        if (! off ("highcut")) db -= 10 * std::log10 (1 + std::pow (hz / real ("highcut"), 4));
        shelf (hz / real ("lowhz"), real ("lowdb"));
        bell (real ("mid1hz"), real ("mid1db"), real ("mid1q"));
        bell (real ("mid2hz"), real ("mid2db"), real ("mid2q"));
        shelf (real ("highhz") / hz, real ("highdb"));
        return db;
    }

    Picture eqPicture (const EffectSettings& settingOf)
    {
        const auto x = [] (double hz) { return place (std::log (hz), std::log (20.0), std::log (20000.0)); };
        const auto y = [] (double db) { return place (db, -24, 24); };
        std::map<std::string, host::builtin::SettingView> now;
        for (const auto* id : { "lowcut", "lowhz", "lowdb", "mid1hz", "mid1db", "mid1q", "mid2hz", "mid2db", "mid2q",
                                "highhz", "highdb", "highcut", "output" })
            now[id] = settingOf (id).value_or (host::builtin::SettingView { 0.0f, 1.0f, false, 0, {} });
        Picture out;
        out.across = { { y (12), "+12" }, { y (0), "0" }, { y (-12), "-12" } };
        out.down = { { x (100), "100" }, { x (1000), "1k" }, { x (10000), "10k" } };
        for (int i = 0; i < curvePoints; ++i)
            out.curve.push_back (y (eqDb (now, 20.0 * std::pow (1000.0, i / static_cast<double> (curvePoints - 1)))));
        for (const auto& [at, gain] : { std::pair<const char*, const char*> { "lowhz", "lowdb" }, { "mid1hz", "mid1db" },
                                        { "mid2hz", "mid2db" }, { "highhz", "highdb" } })
            if (std::abs (now[gain].real) > 0.05f)
            {
                const double hz = now[at].real;
                out.dots.push_back ({ x (hz), y (eqDb (now, hz)) });
            }
        return out;
    }

    Picture compressorPicture (const EffectSettings& settingOf)
    {
        const auto real = [&] (const char* id) { return static_cast<double> (settingOf (id)->real); };
        const auto x = [] (double db) { return place (db, -60, 0); };
        const auto y = [] (double db) { return place (db, -60, 12); };
        const auto threshold = real ("threshold"), slope = 1 - 1 / real ("ratio"), knee = real ("knee"), up = real ("makeup");
        Picture out;
        out.across = { { y (0), "0" }, { y (-20), "-20" }, { y (-40), "-40" } };
        out.down = { { x (-40), "-40" }, { x (-20), "-20" }, { x (0), "0 dB in" } };
        out.limit = x (threshold);
        for (int i = 0; i < curvePoints; ++i)
        {
            const auto level = -60.0 + 60.0 * i / (curvePoints - 1), over = level - threshold;
            const auto down = 2 * over >= knee ? slope * over
                            : 2 * over > -knee ? slope * std::pow (over + knee / 2, 2) / (2 * knee) : 0.0;
            out.curve.push_back (y (level - down + up));
        }
        return out;
    }

    /** The two that are drawn against time, `span` seconds of it: left above the middle, right below. */
    Picture timePicture (double span)
    {
        Picture out;
        out.across = { { 188, "L" }, { 62, "R" } };
        double step = 20;
        for (const auto candidate : { 0.05, 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0 })
            if (span / candidate <= 5) { step = candidate; break; }
        for (int i = 1; step * i < span; ++i)
        {
            char text[16];
            if (step * i < 0.999) std::snprintf (text, sizeof (text), "%.0f ms", step * i * 1000);
            else                  std::snprintf (text, sizeof (text), "%g s", std::round (step * i * 100) / 100);
            out.down.push_back ({ place (step * i, 0, span), text });
        }
        return out;
    }

    Picture delayPicture (const EffectSettings& settingOf, double tempo)
    {
        const auto step = host::builtin::delaySeconds (settingOf ("sync")->real > 0.5f, static_cast<int> (std::lround (settingOf ("note")->real)),
                                                       settingOf ("time")->real, tempo);
        const auto again = static_cast<double> (settingOf ("feedback")->real) / 100;
        const bool sides = settingOf ("pingpong")->real > 0.5f;
        std::vector<double> levels;
        for (auto level = 1.0; levels.size() < 40 && level > 0.03; level *= again) levels.push_back (level);

        const auto span = step * static_cast<double> (std::max<std::size_t> (2, levels.size())) * 1.06;
        auto out = timePicture (span);
        for (std::size_t i = 0; i < levels.size(); ++i)
        {
            const auto reach = static_cast<int> (std::lround (118 * levels[i]));
            const bool left = ! sides || i % 2 == 0, right = ! sides || i % 2 == 1;
            out.bars.push_back ({ place (step * static_cast<double> (i + 1), 0, span),
                                  static_cast<std::uint8_t> (left ? 125 + reach : 125), static_cast<std::uint8_t> (right ? 125 - reach : 125) });
        }
        return out;
    }

    Picture reverbPicture (const EffectSettings& settingOf)
    {
        const auto wait = settingOf ("predelay")->real / 1000.0, decay = static_cast<double> (settingOf ("decay")->real);
        const auto highs = std::pow (std::clamp (settingOf ("damping")->real / 20000.0, 0.12, 1.0), 0.6);
        const auto span = (wait + decay) * 1.04;
        auto out = timePicture (span);
        out.tail = { place (wait, 0, span), place (wait + decay, 0, span), place (wait + decay * highs, 0, span) };
        return out;
    }
}

std::optional<EffectPages> effectPages (const std::string& ceId, const EffectSettings& settingOf)
{
    const EffectControl none, mix { "@mix", "Mix" };
    if (ceId == host::builtin::reverbId)
        return EffectPages { "REVERB", { { { "size", "Size" }, { "decay", "Decay" }, { "predelay", "Pre-dly" }, { "damping", "Damping" },
                                           { "lowcut", "Low cut" }, { "movement", "Movement" }, { "width", "Width" }, mix } }, {} };
    if (ceId == host::builtin::delayId)
    {
        const auto sync = settingOf ("sync");
        const auto time = sync && sync->real > 0.5f ? EffectControl { "note", "Note" } : EffectControl { "time", "Time" };
        return EffectPages { "DELAY", { { time, { "feedback", "Feedback" }, { "lowcut", "Low cut" }, { "highcut", "High cut" },
                                          { "wobble", "Wobble" }, none, none, mix } },
                             { { "sync", "Tempo" }, { "pingpong", "Sides" } } };
    }
    if (ceId == host::builtin::compressorId)
        return EffectPages { "COMPRESSOR", { { { "threshold", "Thresh" }, { "ratio", "Ratio" }, { "knee", "Knee" }, { "attack", "Attack" },
                                               { "release", "Release" }, { "lows", "Ignore <" }, { "makeup", "Make-up" }, mix } }, {} };
    if (ceId == host::builtin::eqId)
        return EffectPages { "EQ", { { { "lowhz", "Low at" }, { "lowdb", "Low" }, { "mid1hz", "Mid 1 at" }, { "mid1db", "Mid 1" },
                                       { "mid2hz", "Mid 2 at" }, { "mid2db", "Mid 2" }, { "highhz", "High at" }, { "highdb", "High" } },
                                     { { "lowcut", "Low cut" }, { "mid1q", "Mid 1 foc" }, { "mid2q", "Mid 2 foc" }, { "highcut", "High cut" },
                                       { "output", "Output" }, none, none, mix } }, {} };
    return {};
}

Bytes buildEffectPayload (const std::string& ceId, const EffectPages& pages, const EffectPageState& state,
                          const EffectSettings& settingOf)
{
    const auto count = [] (Bytes& out, std::size_t n) { out.push_back (static_cast<std::uint8_t> (n)); };

    Bytes out, positions;
    appendText (out, pages.title);
    const auto& knobs = pages.knobs[static_cast<std::size_t> (std::clamp (state.page, 0, static_cast<int> (pages.knobs.size()) - 1))];
    for (const auto& knob : knobs)
    {
        const auto setting = knob.id == "@mix"
            ? std::optional (host::builtin::SettingView { state.mix, state.mix, false, 0, std::to_string (std::lround (state.mix * 100)) + "%" })
            : settingOf (knob.id);
        appendText (out, setting ? knob.label + "|" + brief (setting->text) : std::string());
        positions.push_back (setting ? static_cast<std::uint8_t> (std::clamp (std::lround (setting->position * 127), 0L, 127L)) : std::uint8_t { 0 });
    }
    out.insert (out.end(), positions.begin(), positions.end());
    appendText (out, state.right);
    out.push_back (state.on ? 1 : 0);

    std::vector<std::pair<std::string, bool>> pads { { "On", state.on } };
    for (const auto& pad : pages.pads)
        if (const auto setting = settingOf (pad.id)) pads.emplace_back (pad.label, setting->real > 0.5f);
    if (state.following)
    {
        pads.resize (6);
        pads.emplace_back ("Unfollow", false);
    }
    count (out, pads.size());
    for (const auto& [name, on] : pads)
    {
        appendText (out, name);
        out.push_back (on ? 1 : 0);
    }

    const auto picture = ceId == host::builtin::eqId         ? eqPicture (settingOf)
                       : ceId == host::builtin::compressorId ? compressorPicture (settingOf)
                       : ceId == host::builtin::delayId      ? delayPicture (settingOf, state.tempo)
                                                             : reverbPicture (settingOf);
    for (const auto* marks : { &picture.across, &picture.down })
    {
        count (out, marks->size());
        for (const auto& mark : *marks)
        {
            out.push_back (mark.at);
            appendText (out, mark.text);
        }
    }
    out.push_back (picture.limit);
    count (out, picture.curve.size());
    out.insert (out.end(), picture.curve.begin(), picture.curve.end());
    count (out, picture.dots.size());
    for (const auto& dot : picture.dots) out.insert (out.end(), dot.begin(), dot.end());
    count (out, picture.bars.size());
    for (const auto& bar : picture.bars) out.insert (out.end(), bar.begin(), bar.end());
    out.insert (out.end(), picture.tail.begin(), picture.tail.end());
    return out;
}

} // namespace conspire::ctrl49
