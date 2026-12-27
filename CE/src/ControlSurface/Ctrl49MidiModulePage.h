#pragma once
#include "../Performance/PatternModel.h"

namespace conspire::ctrl49
{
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

inline const MidiModulePage* midiModulePage (const juce::String& type, int page)
{
    using F = ModuleField;
    static const F amount {"amount","Amount",0,1,.01};
    static const char* curves="linear|soft|hard|s curve|custom";
    static const char* formats="mpe|poly aftertouch|channel pressure|cc";
    static const char* axes="pressure|timbre|pitch bend";
    static const std::map<juce::String, MidiModulePage> pages {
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
    const auto it=pages.find(type=="velocity" && page==1 ? juce::String("expression") : type);
    return it==pages.end()?nullptr:&it->second;
}

inline juce::var moduleFields (const perf::MidiSlot& slot)
{
    auto fields=perf::MidiSlot::isNoteModule(slot.type) ? perf::noteModuleToVar(slot.mod) : perf::midiFxToVar(slot.fx);
    fields.getDynamicObject()->setProperty("amount",slot.amount);
    return fields;
}

inline juce::String readModuleControl (const ModuleField& field,const juce::var& state,int delta,
                                       double tempo,juce::DynamicObject& edit)
{
    const juce::String key(field.key);
    auto value=state.getProperty(key,{});
    if (key=="lengthMode")
        value=(bool)state["legato"] ? "legato" : (double)state["lengthBeats"]==0 ? "as played" : value;
    if (*field.options)
    {
        const auto list=juce::String(field.options)=="@scales" ? perf::scaleNames() : juce::StringArray::fromTokens(field.options,"|","");
        if (delta)
        {
            const auto next=list[juce::jlimit(0,list.size()-1,list.indexOf(value.toString())+delta)];
            if(key=="lengthMode")
            {
                edit.setProperty("legato",next=="legato");
                if (next=="as played") edit.setProperty("lengthBeats",0);
                else if(next!="legato")
                {
                    edit.setProperty(key,next);
                    if((double)state["lengthBeats"]==0) edit.setProperty("lengthBeats",.25);
                }
            }
            else if(value.isInt()) edit.setProperty(key,next.getIntValue());
            else edit.setProperty(key,next);
        }
        return value.toString();
    }
    const double v=value;
    if(delta) edit.setProperty(key,juce::jlimit(field.low,field.high,v+delta*field.increment));
    if(field.timeInBeats) return juce::String(juce::roundToInt(60000*v/juce::jmax(20.0,tempo)))+" ms";
    if(field.high<=2 && field.increment<1) return juce::String(juce::roundToInt(100*v))+"%";
    return juce::String(juce::roundToInt(v));
}
}
