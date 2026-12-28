// The channel strip's and the master EQ's settings, as the session and the page hold them.

#include "Read.h"

#include <cr/ChannelStrip.h>
#include <cr/MasterEq.h>

namespace cr
{

// -- channel strip ------------------------------------------------------------------------------

cv::Value ChannelStripSettings::toVar() const
{
    cv::Array bands;
    for (size_t i = 0; i < hz.size(); ++i)
        bands.emplace_back (cv::Object { { "hz", (double) hz[i] }, { "gain", (double) gain[i] } });

    return cv::Object {
        { "highPass", highPass },
        { "highPassHz", (double) highPassHz },
        { "gate", gate },
        { "gateDb", (double) gateDb },
        { "equalizer", equalizer },
        { "bands", std::move (bands) },
        { "compressor", compressor },
        { "thresholdDb", (double) thresholdDb },
        { "ratio", (double) ratio },
    };
}

bool ChannelStripSettings::update (const cv::Value& fields)
{
    if (! fields.isObject()) return false;
    auto next = *this;
    const auto number = [] (const cv::Value& row, const char* key, float low, float high, float& value)
    {
        const auto* v = read::field (row, key);
        if (v == nullptr) return true;
        if (! v->isNumber()) return false;
        const double n = v->asNumber();
        if (! std::isfinite (n) || n < low || n > high) return false;
        value = (float) n;
        return true;
    };
    if (! number (fields, "highPassHz", 20, 1000, next.highPassHz)
        || ! number (fields, "gateDb", -90, 0, next.gateDb)
        || ! number (fields, "thresholdDb", -60, 0, next.thresholdDb)
        || ! number (fields, "ratio", 1, 20, next.ratio))
        return false;
    if (read::has (fields, "bands"))
    {
        const auto* bands = read::array (fields, "bands");
        if (bands == nullptr || bands->size() != 4) return false;
        for (size_t i = 0; i < 4; ++i)
            if (! (*bands)[i].isObject() || ! number ((*bands)[i], "hz", 20, 20000, next.hz[i])
                || ! number ((*bands)[i], "gain", -18, 18, next.gain[i]))
                return false;
    }
    next.highPass = read::boolean (fields, "highPass", highPass);
    next.gate = read::boolean (fields, "gate", gate);
    next.equalizer = read::boolean (fields, "equalizer", equalizer);
    next.compressor = read::boolean (fields, "compressor", compressor);
    *this = next;
    return true;
}

// -- master EQ ------------------------------------------------------------------------------------

int MasterEqSettings::hz (int count, int i)
{
    static constexpr int broad[] { 120, 450, 2200, 6500 };
    static constexpr int fine[] { 25, 40, 63, 100, 160, 250, 400, 630, 1000, 1600, 2500, 4000, 6300, 10000, 12500, 16000 };
    static constexpr int third[] { 16, 20, 25, 32, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800,
                                   1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000 };
    return count == 4 ? broad[i] : count == 8 ? centres[(size_t) i] : count == 16 ? fine[i] : third[i];
}

MasterEqSettings::Curve MasterEqSettings::interpolate (const Curve& old, int from, int to)
{
    Curve result {};
    for (int i = 0; i < to; ++i)
    {
        const int f = hz (to, i);
        int hi = 0;
        while (hi < from - 1 && hz (from, hi) < f) ++hi;
        const int lo = std::max (0, hi - 1);
        const double t = lo == hi ? 0.0
            : std::clamp (std::log (double (f) / hz (from, lo)) / std::log (double (hz (from, hi)) / hz (from, lo)), 0.0, 1.0);
        result[(size_t) i] = float (std::round (2 * (old[(size_t) lo] + t * (old[(size_t) hi] - old[(size_t) lo]))) / 2);
    }
    return result;
}

void MasterEqSettings::selectSize (int count)
{
    if (count == bandCount || (count != 4 && count != 8 && count != 16 && count != 32)) return;
    sizes[(size_t) sizeIndex (bandCount)] = { graphicGain, userCurves, preset, true };
    auto& next = sizes[(size_t) sizeIndex (count)];
    if (! next.visited)
    {
        next.gain = interpolate (graphicGain, bandCount, count);
        for (size_t i = 0; i < 2; ++i) next.users[i] = interpolate (userCurves[i], bandCount, count);
        next.preset = preset;
    }
    graphicGain = next.gain;
    userCurves = next.users;
    preset = next.preset;
    bandCount = count;
    bank = 0;
}

MasterEqSettings::Curve MasterEqSettings::curveFor (int index) const
{
    if (index == 1) return interpolate ({ 3, 2, 1, 0, 0, -1, -2, -2 }, 8, bandCount);
    if (index == 2) return interpolate ({ -2, -1, 0, 0, 1, 2, 3, 1 }, 8, bandCount);
    if (index >= 3 && index <= 4) return userCurves[(size_t) index - 3];
    return {};
}

namespace
{
    cv::Value curveVar (const MasterEqSettings::Curve& curve, int count)
    {
        cv::Array values;
        for (int i = 0; i < count; ++i) values.emplace_back ((double) curve[(size_t) i]);
        return values;
    }

    void readCurve (const cv::Value* data, MasterEqSettings::Curve& curve)
    {
        if (data == nullptr || ! data->isArray()) return;
        const auto& values = data->asArray();
        for (size_t i = 0; i < std::min<size_t> (32, values.size()); ++i)
        {
            const float v = (float) read::numberOf (&values[i]).value_or (0.0);
            if (std::isfinite (v)) curve[i] = std::clamp (v, -12.0f, 12.0f);
        }
    }
}

cv::Value MasterEqSettings::toVar() const
{
    cv::Array history;
    for (int i = 0; i < 4; ++i)
    {
        const auto& saved = sizes[(size_t) i];
        if (! saved.visited || (4 << i) == bandCount) continue;
        history.emplace_back (cv::Object {
            { "count", 4 << i },
            { "gain", curveVar (saved.gain, 4 << i) },
            { "user1", curveVar (saved.users[0], 4 << i) },
            { "user2", curveVar (saved.users[1], 4 << i) },
            { "preset", saved.preset },
        });
    }
    cv::Array bands;
    for (size_t i = 0; i < 4; ++i)
        bands.emplace_back (cv::Object { { "frequency", (double) frequency[i] }, { "gain", (double) gain[i] }, { "q", (double) q[i] } });

    return cv::Object {
        { "enabled", enabled },
        { "output", (double) output },
        { "mode", graphic ? "graphic" : "parametric" },
        { "graphicGain", curveVar (graphicGain, bandCount) },
        { "user1", curveVar (userCurves[0], bandCount) },
        { "user2", curveVar (userCurves[1], bandCount) },
        { "graphicPreset", preset },
        { "bandCount", bandCount },
        { "eqBank", bank },
        { "sizeHistory", std::move (history) },
        { "bands", std::move (bands) },
    };
}

void MasterEqSettings::update (const cv::Value& value)
{
    const auto readValue = [] (const cv::Value& v, const char* key, float old, float lo, float hi)
    {
        const auto n = (float) read::number (v, key, old);
        return std::isfinite (n) ? std::clamp (n, lo, hi) : old;
    };
    graphic = read::text (value, "mode", graphic ? "graphic" : "parametric") == "graphic";
    selectSize (read::integer (value, "bandCount", bandCount, -1000000, 1000000));
    bank = std::clamp (read::integer (value, "eqBank", bank, -1000000, 1000000), 0, (bandCount - 1) / 8);
    if (const auto* history = read::array (value, "sizeHistory"))
    {
        sizes = {};
        for (const auto& entry : *history)
        {
            const int n = read::integer (entry, "count", 0, -1000000, 1000000);
            if (n != 4 && n != 8 && n != 16 && n != 32) continue;
            auto& saved = sizes[(size_t) sizeIndex (n)];
            readCurve (read::field (entry, "gain"), saved.gain);
            readCurve (read::field (entry, "user1"), saved.users[0]);
            readCurve (read::field (entry, "user2"), saved.users[1]);
            saved.preset = read::integer (entry, "preset", 0, -1, 4);
            saved.visited = true;
        }
    }
    if (read::has (value, "graphicGain"))
    {
        readCurve (read::field (value, "graphicGain"), graphicGain);
        preset = -1;
    }
    const auto bandIndex = read::integer (value, "graphicBand", -1, -1000000, 1000000);
    if (bandIndex >= 0 && bandIndex < bandCount && read::has (value, "gainDb"))
    {
        graphicGain[(size_t) bandIndex] = readValue (value, "gainDb", graphicGain[(size_t) bandIndex], -12, 12);
        preset = -1;
    }
    readCurve (read::field (value, "user1"), userCurves[0]);
    readCurve (read::field (value, "user2"), userCurves[1]);
    preset = read::integer (value, "graphicPreset", preset, -1, 4);
    const int load = read::integer (value, "loadGraphicPreset", -1, -1000000, 1000000);
    const int save = read::integer (value, "saveGraphicPreset", -1, -1000000, 1000000);
    if (load >= 0 && load < 5) { graphicGain = curveFor (load); preset = load; }
    if (save == 3 || save == 4) { userCurves[(size_t) save - 3] = graphicGain; preset = save; }
    enabled = read::boolean (value, "enabled", enabled);
    output = readValue (value, "output", output, -24, 12);
    if (const auto* bandValues = read::array (value, "bands"))
        for (size_t i = 0; i < std::min<size_t> (4, bandValues->size()); ++i)
        {
            frequency[i] = readValue ((*bandValues)[i], "frequency", frequency[i], 20, 20000);
            gain[i] = readValue ((*bandValues)[i], "gain", gain[i], -18, 18);
            q[i] = readValue ((*bandValues)[i], "q", q[i], 0.2f, 10);
        }
}

} // namespace cr
