#pragma once
#include "cr/PatternModel.h"   // ported: the pattern model is the rack's now

#include <cb/Text.h>
#include <cb/Values.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace conspire::ctrl49
{
// ported: the old framework's lists answered an index out of range with an empty value; these
// pages lean on that (a name not in its list, a row shorter than the step), so they read through
// this rather than with [] .
template <typename List>
inline typename List::value_type safeAt (const List& list, int index)
{
    return index >= 0 && index < (int) list.size() ? list[(size_t) index] : typename List::value_type {};
}

// ported: the old framework's Array::set, which appends when the index is past the end.
template <typename List, typename Item>
inline void setOrAppend (List& list, int index, Item&& item)
{
    if (index < 0) return;
    if (index < (int) list.size()) list[(size_t) index] = std::forward<Item> (item);
    else list.push_back (std::forward<Item> (item));
}

// ported: the VELOCITY page drew perf::MidiFxChain::responsePlot (Performance/MidiFxChain.h). The
// MIDI effects chain is not in the rack's port yet; the plot is a pure function of the settings,
// so it is here with the two helpers it calls, as MidiFxChain had them. When the chain lands in
// the rack, call it there and delete these.
namespace moduleResponse
{
    inline float responseAt (float input, perf::MidiFxSettings::ResponseCurve curve,
                             const int* custom) noexcept
    {
        using MidiFxSettings = perf::MidiFxSettings;
        const auto x = values::clampTo (0.0f, 1.0f, input);
        switch (curve)
        {
            case MidiFxSettings::ResponseCurve::soft:
                return std::sqrt (x);
            case MidiFxSettings::ResponseCurve::hard:
                return x * x;
            case MidiFxSettings::ResponseCurve::sCurve:
                return x * x * (3.0f - 2.0f * x);
            case MidiFxSettings::ResponseCurve::custom:
            {
                const auto scaled = x * (float) (MidiFxSettings::responseCurvePoints - 1);
                const auto left = values::clampTo (0, MidiFxSettings::responseCurvePoints - 1,
                                                   (int) std::floor (scaled));
                const auto right = std::min (MidiFxSettings::responseCurvePoints - 1, left + 1);
                const auto fraction = scaled - (float) left;
                const auto a = (float) custom[left] / 127.0f;
                const auto b = (float) custom[right] / 127.0f;
                return a + (b - a) * fraction;
            }
            case MidiFxSettings::ResponseCurve::linear:
            default:
                return x;
        }
    }

    inline int shape7Bit (int value, int inputMin, int inputMax, int outputMin,
                          int outputMax, perf::MidiFxSettings::ResponseCurve curve,
                          const int* custom, bool noteVelocity) noexcept
    {
        const auto inLow = std::min (inputMin, inputMax);
        const auto inHigh = std::max (inputMin, inputMax);
        const auto outLow = std::min (outputMin, outputMax);
        const auto outHigh = std::max (outputMin, outputMax);
        const auto normalized = inHigh == inLow ? (value >= inHigh ? 1.0f : 0.0f)
            : (float) (values::clampTo (inLow, inHigh, value) - inLow) / (float) (inHigh - inLow);
        const auto shaped = responseAt (normalized, curve, custom);
        const auto mapped = values::roundToInt ((float) outLow + shaped * (float) (outHigh - outLow));
        return values::clampTo (noteVelocity ? 1 : 0, 127, mapped);
    }

    inline std::array<uint8_t,33> responsePlot (const perf::MidiFxSettings& fx, bool expression)
    {
        using MidiFxSettings = perf::MidiFxSettings;
        std::array<uint8_t,33> plot;
        int points[MidiFxSettings::responseCurvePoints];
        const auto& curve = expression ? fx.expressionCurveValues : fx.velocityCurveValues;
        for (int i = 0; i < MidiFxSettings::responseCurvePoints; ++i)
            points[i] = curve.size() == MidiFxSettings::responseCurvePoints ? curve[(size_t) i]
                : values::roundToInt (127.f * i / (MidiFxSettings::responseCurvePoints - 1));
        for (size_t i = 0; i < plot.size(); ++i)
        {
            const int input = values::roundToInt (127.0 * i / (plot.size()-1));
            int output;
            if (expression)
                output = fx.expressionEnabled ? shape7Bit (input, fx.expressionInputMin, fx.expressionInputMax,
                    fx.expressionOutputMin, fx.expressionOutputMax, fx.expressionCurve, points, false) : input;
            else
            {
                const int shaped = shape7Bit (input, fx.velocityInputMin, fx.velocityInputMax,
                    fx.velocityOutputMin, fx.velocityOutputMax, fx.velocityCurve, points, true);
                output = fx.velocityFixed > 0 ? fx.velocityFixed : values::roundToInt (shaped * fx.velocityScale);
            }
            plot[i] = static_cast<uint8_t> (values::clampTo (expression ? 0 : 1, 127, output));
        }
        return plot;
    }
}

struct ModuleField
{
    const char* key = "";
    const char* label = "";
    double low = 0, high = 127, increment = 1;
    const char* options = "";
    bool timeInBeats = false;
};

struct MidiModulePage
{
    const char* name;
    std::vector<ModuleField> knobs, pads;
};

inline const MidiModulePage* midiModulePage (const std::string& type, int page)
{
    using F = ModuleField;
    static const F amount {"amount","Amount",0,1,.01};
    static const char* curves="linear|soft|hard|s curve|custom";
    static const char* formats="mpe|poly aftertouch|channel pressure|cc";
    static const char* axes="pressure|timbre|pitch bend";
    static const std::map<std::string, MidiModulePage> pages {
        {"articulation",{"ARTICULATIONS",{{"@entry","Articulation"},{"@trigger","Trigger"},{"@type","Sends"},
            {"@value","Value"},{"@channel","Out ch"},{"@extra","Velocity/CC"},{"articulationEnabled","Map"}}, {}}},
        {"drumMap",{"DRUM MAP",{{"@incoming","Incoming"},{"@play","Play note"}}, {}}},
        {"key",{"KEY",{{"transpose","Transpose",-48,48},{"transposeMode","Mode",0,0,1,"chromatic|diatonic"},
            {"scaleRoot","Root",0,11},{"scaleType","Scale",0,0,1,"@scales"},{"scaleFold","Fold",0,0,1,"snap|drop"}},
            {{"constrainToScale","Lock"},{"followSongKey","Song key"}}}},
        {"velocity",{"VELOCITY",{{"velocityCurve","Curve",0,0,1,curves},{"velocityInputMin","In min",1,127},
            {"velocityInputMax","In max",1,127},{"velocityOutputMin","Out min",1,127},{"velocityOutputMax","Out max",1,127},
            {"velocityScale","Scale",.1,2,.01},{"velocityFixed","Fixed"}},{{},{},{},{},{},{},{},{"@next","Expr"}}}},
        {"expression",{"EXPRESSION",{{"expressionSource","Source",0,0,1,"cc|channel pressure|poly aftertouch"},
            {"expressionCc","Controller"},{"expressionCurve","Curve",0,0,1,curves},{"expressionInputMin","In min"},
            {"expressionInputMax","In max"},{"expressionOutputMin","Out min"},{"expressionOutputMax","Out max"}},
            {{"expressionEnabled","On"},{},{},{},{},{},{},{"@next","Velocity"}}}},
        {"echo",{"ECHO",{{"echoRepeats","Repeats",0,8},{"echoStepBeats","Step",.125,4,.125,"",true},
            {"echoFeedback","Feedback",.1,1,.01},{"echoTranspose","Transpose",-12,12},
            {"echoFeel","Feel",0,0,1,"straight|dotted|triplet"},{"echoFloor","Floor",1,127},amount},
            {{"echoScaleClimb","Scale"},{"echoShorter","Shorter"}}}},
        {"strum",{"STRUM",{{"strumBeats","Spread",0,1,.005,"",true},
            {"strumPattern","Pattern",0,0,1,"ascending|descending|alternate|outside in|inside out|random|by velocity"},
            {"strumCurve","Curve",-1,1,.02},{"strumVelocityRamp","Vel ramp",-64,64},
            {"strumRepeatPerBeat","Repeat",0,4,1,"0|2|3|4"},amount},{{"strumGuitar","Guitar"},{"strumHarderFaster","Tighter"}}}},
        {"humanize",{"HUMANIZE",{{"humanizeTimingBeats","Timing",0,.25,.002,"",true},{"humanizeVelocity","Velocity",0,64},
            {"humanizeGatePercent","Gate %",0,100},{"humanizeLayBackBeats","Lay back",0,.125,.002,"",true},
            {"humanizeSwing","Swing",0,.75,.01},{"humanizeSwingGrid","Grid",.25,.5,.25,"",true},
            {"humanizeAccent","Accent",0,40},amount},{{"humanizePreserveChords","Together"},{"humanizeProtectBeats","Beats"},
            {"humanizeFreeze","Freeze"},{"humanizeSeed","New roll"}}}},
        {"chance",{"CHANCE",{{"chance","Chance",0,1,.01},amount},{{"chanceKeepDownbeats","Beats"},{"chanceSoftFirst","Soft 1st"}}}},
        {"length",{"NOTE LENGTH",{{"lengthMode","Mode",0,0,1,"as played|fixed|at most|at least|legato"},
            {"lengthBeats","Length",0,8,.025,"",true}}, {}}},
        {"latch",{"LATCH",{{"latchMode","Mode",0,0,1,"replace|add|toggle"}},{{"latchOn","Latch"},{"latchPedalRelease","Pedal"}}}},
        {"mpe",{"MPE",{{"mpeInput","In",0,0,1,formats},{"mpeInputAxis","In axis",0,0,1,axes},{"mpeInputCc","In CC"},
            {"mpeOutput","Out",0,0,1,formats},{"mpeOutputAxis","Out axis",0,0,1,axes},{"mpeOutputCc","Out CC"},
            {"mpeCollapse","Collapse",0,0,1,"latest|highest|average"},{"mpeOutputChannel","Channel",1,16}},{{"mpeEnabled","On"}}}}
    };
    const auto it=pages.find(type=="velocity" && page==1 ? std::string("expression") : type);
    return it==pages.end()?nullptr:&it->second;
}

inline cv::Value moduleFields (const perf::MidiSlot& slot)
{
    auto fields=perf::MidiSlot::isNoteModule(slot.type) ? perf::noteModuleToVar(slot.mod) : perf::midiFxToVar(slot.fx);
    if (auto* object = values::objectOf (fields)) object->set("amount",slot.amount);
    return fields;
}

inline std::string readModuleControl (const ModuleField& field,const cv::Value& state,int delta,
                                       double tempo,cv::Object& edit)
{
    using namespace conspire::values;
    const std::string key(field.key);
    auto value=propOr(state,key);
    if (key=="lengthMode")
        value=boolOf(prop(state,"legato")) ? cv::Value("legato") : doubleOf(prop(state,"lengthBeats"))==0 ? cv::Value("as played") : value;
    if (*field.options)
    {
        const auto list=std::string(field.options)=="@scales" ? perf::scaleNames() : txt::tokens(field.options,"|");
        if (delta)
        {
            const auto next=safeAt(list,clampTo(0,(int)list.size()-1,txt::indexOf(list,textOf(value))+delta));
            if(key=="lengthMode")
            {
                edit.set("legato",next=="legato");
                if (next=="as played") edit.set("lengthBeats",0);
                else if(next!="legato")
                {
                    edit.set(key,next);
                    if(doubleOf(prop(state,"lengthBeats"))==0) edit.set("lengthBeats",.25);
                }
            }
            else if(value.isInt()) edit.set(key,txt::intValue(next));
            else edit.set(key,next);
        }
        return textOf(value);
    }
    const double v=doubleOf(value);
    if(delta) edit.set(key,clampTo(field.low,field.high,v+delta*field.increment));
    if(field.timeInBeats) return std::to_string(roundToInt(60000*v/std::max(20.0,tempo)))+" ms";
    if(field.high<=2 && field.increment<1) return std::to_string(roundToInt(100*v))+"%";
    return std::to_string(roundToInt(v));
}
}
