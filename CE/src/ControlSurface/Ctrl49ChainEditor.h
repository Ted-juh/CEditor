#pragma once
#include "Ctrl49ChordPage.h"

namespace conspire::ctrl49
{
struct ChainEditor
{
    juce::String partId, slotId;
    int page = 0, step = 0, scroll = 48;
    int drumKey = 36;
    ChordPage chords;
    int parameterGroup = 0;
    bool pinned = false, following = false;

    void open (juce::String part, juce::String slot)
    {
        partId = part;
        slotId = slot;
        page = step = 0;
        scroll = 48;
        drumKey = 36;
        chords={};
        parameterGroup = 0;
        pinned = following = false;
    }

    juce::StringArray pages (const perf::MidiSlot& slot) const
    {
        if (slot.type=="chord") return ChordPage::names();
        if (slot.type=="velocity") return {"VELOCITY","EXPRESSION"};
        if (const auto* module=midiModulePage(slot.type,0)) return {module->name};
        if (slot.type == "sequencer") return {"SEQ", "NOTES"};
        return {"PLAY", slot.arp.mode == perf::ArpSettings::Mode::pattern ? "NOTES" : "MOTION",
                "STEPS", "VELOCITY", "OCTAVE", "CHANCE"};
    }

    struct Control { juce::String label, value; };

    juce::String articulationControl (const perf::MidiSlot& slot, int encoder, int delta, juce::DynamicObject& edit)
    {
        const auto& entries = slot.mod.articulations;
        if (encoder == 6)
        {
            if (delta) edit.setProperty ("articulationEnabled", delta > 0);
            return slot.mod.articulationEnabled ? "On" : "Off";
        }
        if (entries.isEmpty()) return encoder == 0 ? "Empty" : "-";
        step = juce::jlimit (0, entries.size() - 1, step + (encoder == 0 ? delta : 0));
        const auto& entry = entries.getReference (step);
        if (encoder == 0) return entry.name;
        if (encoder == 5 && entry.type == "program change") return "-";
        const juce::StringArray types {"keyswitch", "program change", "cc"};
        const char* field = nullptr;
        int value = 0, low = 0, high = 127;
        switch (encoder)
        {
            case 1: field = "triggerNote"; value = entry.triggerNote; break;
            case 2: field = "type"; value = types.indexOf (entry.type); high = types.size()-1; break;
            case 3:
                if (entry.type == "program change") { field = "program"; value = entry.program; }
                else if (entry.type == "cc") { field = "controllerValue"; value = entry.controllerValue; }
                else { field = "keyswitchNote"; value = entry.keyswitchNote; }
                break;
            case 4: field = "outputChannel"; value = entry.outputChannel; high = 16; break;
            case 5:
                if (entry.type == "cc") { field = "controller"; value = entry.controller; }
                else { field = "keyswitchVelocity"; value = entry.keyswitchVelocity; low = 1; }
                break;
            default: return {};
        }
        if (delta)
        {
            value = juce::jlimit (low, high, value + delta);
            auto rows = perf::noteModuleToVar (slot.mod).getProperty ("articulations", {});
            rows.getArray()->getReference (step).getDynamicObject()->setProperty (field,
                encoder == 2 ? juce::var (types[value]) : juce::var (value));
            edit.setProperty ("articulations", rows);
        }
        if (encoder == 2) return types[value];
        if (encoder == 4 && value == 0) return "Follow";
        return juce::String (encoder == 3 && entry.type == "program change" ? value + 1 : value);
    }

    juce::String drumMapControl (const perf::MidiSlot& slot, int encoder, int delta, juce::DynamicObject& edit)
    {
        if (encoder == 0)
        {
            drumKey = juce::jlimit (0, 127, drumKey + delta);
            return juce::String (drumKey);
        }
        const auto& map = slot.fx.drumNotes;
        const int note = drumKey < map.size() ? map[drumKey] : drumKey;
        if (encoder == 1 && delta != 0)
        {
            juce::Array<juce::var> updated;
            for (int i = 0; i < juce::jmax (map.size(), drumKey+1); ++i)
                updated.add (i == drumKey ? juce::jlimit (0, 127, note+delta) : i < map.size() ? map[i] : i);
            edit.setProperty ("drumNotes", updated);
        }
        return juce::String (note);
    }

    // A zero turn reads the control. A physical turn edits the same field shown on screen.
    Control control (const perf::MidiSlot& slot, int encoder, int delta, double tempo, juce::DynamicObject& edit)
    {
        const auto& a = slot.arp;
        const auto names = pages (slot);
        const auto name = names[juce::jlimit (0, names.size()-1, page)];
        const auto integer = [&] (const char* key, const char* label, int value, int lo, int hi)
        {
            if (delta) edit.setProperty (key, juce::jlimit (lo, hi, value + delta));
            return Control {label, juce::String (value)};
        };
        const auto percent = [&] (const char* key, const char* label, float value, int lo, int hi)
        {
            const int v = juce::roundToInt (value * 100);
            if (delta) edit.setProperty (key, juce::jlimit (lo, hi, v + delta) * 0.01);
            return Control {label, juce::String (v) + "%"};
        };
        const auto flag = [&] (const char* key, const char* label, bool value)
        {
            if (delta) edit.setProperty (key, delta > 0);
            return Control {label, value ? "On" : "Off"};
        };
        const auto choice = [&] (const char* key, const char* label, const juce::String& value, const juce::StringArray& options)
        {
            if (delta) edit.setProperty (key, options[juce::jlimit (0,options.size()-1,options.indexOf(value)+delta)]);
            return Control {label, value};
        };
        const auto cell = [&] (const char* key, juce::String label, const juce::Array<int>& row,
                                int at, int fallback, int low, int high)
        {
            const int value = row.isEmpty() ? fallback : row[at % row.size()];
            if (delta)
            {
                juce::Array<juce::var> updated;
                for (int i=0; i<juce::jmax (at+1,row.size()); ++i)
                    updated.add (i==at ? juce::jlimit (low,high,value+delta) : row.isEmpty() ? fallback : row[i%row.size()]);
                edit.setProperty (key,updated);
            }
            return Control {label, juce::String (value)};
        };
        const auto gate = [&] { return percent ("gate","Gate",a.gate,5,100); };
        const auto rate = [&] { return integer ("stepsPerBeat","Rate",a.stepsPerBeat,1,16); };
        const auto swing = [&] { return percent ("swing","Swing",a.swing,0,75); };
        const auto scale = [&] { return flag ("constrainToScale","Scale lock",a.constrainToScale); };
        const auto selectStep = [&] {
            step = juce::jlimit (0,31,step+delta);
            return Control {"Step",juce::String (step+1)};
        };
        const auto length = [&] {
            const auto count=std::max ({1, a.notePattern.size(), a.degreePattern.size(), a.velocityPattern.size(),
                                         a.kindPattern.size(),a.chancePattern.size(),a.octavePattern.size(),
                                         a.tiePattern.size(),a.ratchetPattern.size()});
            if (delta)
            {
                const int next=juce::jlimit (1,32,count+delta);
                const auto resize=[&] (const char* key, const juce::Array<int>& source, int fallback, bool required=false) {
                    if (source.isEmpty() && !required) return;
                    juce::Array<juce::var> values;
                    for(int i=0;i<next;++i) values.add (source.isEmpty()?fallback:source[i%source.size()]);
                    edit.setProperty (key,values);
                };
                resize ("velocityPattern",a.velocityPattern,100,true);
                resize ("notePattern",a.notePattern,a.rootNote);
                resize ("degreePattern",a.degreePattern,0);
                resize ("kindPattern",a.kindPattern,0);
                resize ("tiePattern",a.tiePattern,0);
                resize ("ratchetPattern",a.ratchetPattern,1);
                resize ("octavePattern",a.octavePattern,0);
                resize ("chancePattern",a.chancePattern,100);
                step=juce::jmin(step,next-1);
            }
            return Control {"Length",juce::String(count)};
        };
        if (name=="PLAY")
        {
            switch (encoder)
            {
                case 0: {
                    juce::StringArray modes;
                    for(int i=0;i<=int(perf::ArpSettings::Mode::thumb);++i)
                        modes.add(perf::ArpSettings::modeName(static_cast<perf::ArpSettings::Mode>(i)));
                    return choice ("mode","Mode",perf::ArpSettings::modeName(a.mode),modes);
                }
                case 1: return rate();
                case 2: return integer ("octaves","Octaves",a.octaves,1,4);
                case 3: return gate();
                case 4: return swing();
                case 5: return integer ("tempo","Tempo",juce::roundToInt(tempo),20,300);
                case 6: return flag ("latch","Latch",a.latch);
                default: return scale();
            }
        }
        if (name=="MOTION")
        {
            switch (encoder)
            {
                case 0: return choice ("octaveOrder","Octave order",a.octaveOrder,{"up","down","up-down","interleaved"});
                case 1: return integer ("repeat","Repeat",a.repeat,1,4);
                case 2: return integer ("transpose","Transpose",a.transpose,-12,12);
                case 3: return integer ("inversion","Inversion",a.inversion,0,15);
                case 4: return length();
                case 5: return integer ("accent","Accent",a.accent,0,127);
                case 6: return integer ("randomPercent","Random %",a.randomPercent,0,100);
                default: {
                    const juce::Array<int> bars {0,1,2,4};
                    if(delta) edit.setProperty ("resetBars",bars[juce::jlimit(0,3,bars.indexOf(a.resetBars)+delta)]);
                    return {"Reset bars",a.resetBars ? juce::String(a.resetBars) : "Off"};
                }
            }
        }
        if (name=="SEQ")
        {
            switch(encoder)
            {
                case 0: return selectStep();
                case 1: return cell ("velocityPattern","Velocity",a.velocityPattern,step,100,0,127);
                case 2: return cell ("octavePattern","Octave",a.octavePattern,step,0,-10,10);
                case 3: return cell ("ratchetPattern","Ratchet",a.ratchetPattern,step,1,1,4);
                case 4: return cell ("chancePattern","Chance %",a.chancePattern,step,100,0,100);
                case 5: return cell ("tiePattern","Tie",a.tiePattern,step,0,0,1);
                case 6: return gate();
                default: return rate();
            }
        }
        if (name=="NOTES")
        {
            switch(encoder)
            {
                case 0: return selectStep();
                case 1: {
                    if (a.notePattern.isEmpty() && !a.degreePattern.isEmpty())
                        return cell ("degreePattern",a.patternSemitones ? "Pitch row" : "Degree",a.degreePattern,step,0,-1,63);
                    return cell ("notePattern","Note",a.notePattern,step,a.rootNote,-1,127);
                }
                case 2: scroll=juce::jlimit (0,104,scroll+delta); return {"Scroll",juce::String(scroll)};
                case 3: return choice ("noteFollow","Follow",a.noteFollow,{"off","key","chord"});
                case 4: return slot.type=="arp" ? integer ("rootNote","Root",a.rootNote,0,127) : swing();
                case 5: return choice ("feel","Feel",a.feel,{"straight","triplet","dotted"});
                case 6: return length();
                default: return scale();
            }
        }
        const auto at = (step/8)*8 + encoder;
        const auto label = "Step "+juce::String(at+1);
        if (name=="VELOCITY") return cell ("velocityPattern",label,a.velocityPattern,at,100,0,127);
        if (name=="OCTAVE") return cell ("octavePattern",label,a.octavePattern,at,0,-10,10);
        if (name=="CHANCE") return cell ("chancePattern",label,a.chancePattern,at,100,0,100);
        const auto read=[&](const juce::Array<int>& row,int fallback){ return row.isEmpty()?fallback:row[at%row.size()]; };
        const int kind=read(a.kindPattern,0), hits=read(a.ratchetPattern,1), velocity=read(a.velocityPattern,100);
        const int type=velocity==0?0:kind==1?2:kind==3?3:kind==2?7:hits>1?hits+2:1;
        if(delta)
        {
            const int next=juce::jlimit(0,7,type+delta);
            const auto write=[&](const char* key,const juce::Array<int>& row,int fallback,int value){
                juce::Array<juce::var> updated;
                for(int i=0;i<juce::jmax(at+1,row.size());++i) updated.add(i==at?value:row.isEmpty()?fallback:row[i%row.size()]);
                edit.setProperty(key,updated);
            };
            write("velocityPattern",a.velocityPattern,100,next==0?0:velocity>0?velocity:100);
            write("kindPattern",a.kindPattern,0,next==2?1:next==3?3:next==7?2:0);
            write("ratchetPattern",a.ratchetPattern,1,next>=4 && next<=6?next-2:1);
            write("tiePattern",a.tiePattern,0,0);
        }
        return {label,juce::StringArray{"Rest","Note","Accent","Tie","x2","x3","x4","Chord"}[type]};
    }
};
}
