#pragma once
#include "Ctrl49ChordPage.h"

namespace conspire::ctrl49
{
struct ChainEditor
{
    std::string partId, slotId;
    int page = 0, step = 0, scroll = 48;
    int drumKey = 36;
    ChordPage chords;
    int parameterGroup = 0;
    bool pinned = false, following = false;

    void open (std::string part, std::string slot)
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

    std::vector<std::string> pages (const perf::MidiSlot& slot) const
    {
        if (slot.type=="chord") return ChordPage::names();
        if (slot.type=="velocity") return {"VELOCITY","EXPRESSION"};
        if (const auto* module=midiModulePage(slot.type,0)) return {module->name};
        if (slot.type == "sequencer") return {"SEQ", "NOTES"};
        return {"PLAY", slot.arp.mode == perf::ArpSettings::Mode::pattern ? "NOTES" : "MOTION",
                "STEPS", "VELOCITY", "OCTAVE", "CHANCE"};
    }

    struct Control { std::string label, value; };

    std::string articulationControl (const perf::MidiSlot& slot, int encoder, int delta, cv::Object& edit)
    {
        const auto& entries = slot.mod.articulations;
        if (encoder == 6)
        {
            if (delta) edit.set ("articulationEnabled", delta > 0);
            return slot.mod.articulationEnabled ? "On" : "Off";
        }
        if (entries.empty()) return encoder == 0 ? "Empty" : "-";
        step = values::clampTo (0, (int) entries.size() - 1, step + (encoder == 0 ? delta : 0));
        const auto& entry = entries[(size_t) step];
        if (encoder == 0) return entry.name;
        if (encoder == 5 && entry.type == "program change") return "-";
        const std::vector<std::string> types {"keyswitch", "program change", "cc"};
        const char* field = nullptr;
        int value = 0, low = 0, high = 127;
        switch (encoder)
        {
            case 1: field = "triggerNote"; value = entry.triggerNote; break;
            case 2: field = "type"; value = txt::indexOf (types, entry.type); high = (int) types.size()-1; break;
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
            value = values::clampTo (low, high, value + delta);
            auto rows = values::propOr (perf::noteModuleToVar (slot.mod), "articulations");
            if (auto* list = values::arrayOf (rows); list != nullptr && step < (int) list->size())
                if (auto* row = values::objectOf ((*list)[(size_t) step]))
                    row->set (field, encoder == 2 ? cv::Value (safeAt (types, value)) : cv::Value (value));
            edit.set ("articulations", rows);
        }
        if (encoder == 2) return safeAt (types, value);
        if (encoder == 4 && value == 0) return "Follow";
        return std::to_string (encoder == 3 && entry.type == "program change" ? value + 1 : value);
    }

    std::string drumMapControl (const perf::MidiSlot& slot, int encoder, int delta, cv::Object& edit)
    {
        if (encoder == 0)
        {
            drumKey = values::clampTo (0, 127, drumKey + delta);
            return std::to_string (drumKey);
        }
        const auto& map = slot.fx.drumNotes;
        const int note = drumKey < (int) map.size() ? map[(size_t) drumKey] : drumKey;
        if (encoder == 1 && delta != 0)
        {
            cv::Array updated;
            for (int i = 0; i < std::max ((int) map.size(), drumKey+1); ++i)
                updated.push_back (i == drumKey ? values::clampTo (0, 127, note+delta) : i < (int) map.size() ? map[(size_t) i] : i);
            edit.set ("drumNotes", updated);
        }
        return std::to_string (note);
    }

    // A zero turn reads the control. A physical turn edits the same field shown on screen.
    Control control (const perf::MidiSlot& slot, int encoder, int delta, double tempo, cv::Object& edit)
    {
        const auto& a = slot.arp;
        const auto names = pages (slot);
        const auto name = safeAt (names, values::clampTo (0, (int) names.size()-1, page));
        const auto integer = [&] (const char* key, const char* label, int value, int lo, int hi)
        {
            if (delta) edit.set (key, values::clampTo (lo, hi, value + delta));
            return Control {label, std::to_string (value)};
        };
        const auto percent = [&] (const char* key, const char* label, float value, int lo, int hi)
        {
            const int v = values::roundToInt (value * 100);
            if (delta) edit.set (key, values::clampTo (lo, hi, v + delta) * 0.01);
            return Control {label, std::to_string (v) + "%"};
        };
        const auto flag = [&] (const char* key, const char* label, bool value)
        {
            if (delta) edit.set (key, delta > 0);
            return Control {label, value ? "On" : "Off"};
        };
        const auto choice = [&] (const char* key, const char* label, const std::string& value, const std::vector<std::string>& options)
        {
            if (delta) edit.set (key, safeAt (options, values::clampTo (0,(int) options.size()-1,txt::indexOf (options, value)+delta)));
            return Control {label, value};
        };
        const auto cell = [&] (const char* key, std::string label, const std::vector<int>& row,
                                int at, int fallback, int low, int high)
        {
            const int rowSize = (int) row.size();
            const int value = row.empty() ? fallback : row[(size_t) (at % rowSize)];
            if (delta)
            {
                cv::Array updated;
                for (int i=0; i<std::max (at+1,rowSize); ++i)
                    updated.push_back (i==at ? values::clampTo (low,high,value+delta) : row.empty() ? fallback : row[(size_t) (i%rowSize)]);
                edit.set (key,updated);
            }
            return Control {label, std::to_string (value)};
        };
        const auto gate = [&] { return percent ("gate","Gate",a.gate,5,100); };
        const auto rate = [&] { return integer ("stepsPerBeat","Rate",a.stepsPerBeat,1,16); };
        const auto swing = [&] { return percent ("swing","Swing",a.swing,0,75); };
        const auto scale = [&] { return flag ("constrainToScale","Scale lock",a.constrainToScale); };
        const auto selectStep = [&] {
            step = values::clampTo (0,31,step+delta);
            return Control {"Step",std::to_string (step+1)};
        };
        const auto length = [&] {
            const auto count=std::max ({1, (int) a.notePattern.size(), (int) a.degreePattern.size(), (int) a.velocityPattern.size(),
                                         (int) a.kindPattern.size(),(int) a.chancePattern.size(),(int) a.octavePattern.size(),
                                         (int) a.tiePattern.size(),(int) a.ratchetPattern.size()});
            if (delta)
            {
                const int next=values::clampTo (1,32,count+delta);
                const auto resize=[&] (const char* key, const std::vector<int>& source, int fallback, bool required=false) {
                    if (source.empty() && !required) return;
                    cv::Array values;
                    for(int i=0;i<next;++i) values.push_back (source.empty()?fallback:source[(size_t) (i%(int) source.size())]);
                    edit.set (key,values);
                };
                resize ("velocityPattern",a.velocityPattern,100,true);
                resize ("notePattern",a.notePattern,a.rootNote);
                resize ("degreePattern",a.degreePattern,0);
                resize ("kindPattern",a.kindPattern,0);
                resize ("tiePattern",a.tiePattern,0);
                resize ("ratchetPattern",a.ratchetPattern,1);
                resize ("octavePattern",a.octavePattern,0);
                resize ("chancePattern",a.chancePattern,100);
                step=std::min(step,next-1);
            }
            return Control {"Length",std::to_string(count)};
        };
        if (name=="PLAY")
        {
            switch (encoder)
            {
                case 0: {
                    std::vector<std::string> modes;
                    for(int i=0;i<=int(perf::ArpSettings::Mode::thumb);++i)
                        modes.push_back(perf::ArpSettings::modeName(static_cast<perf::ArpSettings::Mode>(i)));
                    return choice ("mode","Mode",perf::ArpSettings::modeName(a.mode),modes);
                }
                case 1: return rate();
                case 2: return integer ("octaves","Octaves",a.octaves,1,4);
                case 3: return gate();
                case 4: return swing();
                case 5: return integer ("tempo","Tempo",values::roundToInt(tempo),20,300);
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
                    const std::vector<int> bars {0,1,2,4};
                    const auto found = std::find (bars.begin(), bars.end(), a.resetBars);
                    const int index = found == bars.end() ? -1 : (int) (found - bars.begin());
                    if(delta) edit.set ("resetBars",bars[(size_t) values::clampTo(0,3,index+delta)]);
                    return {"Reset bars",a.resetBars ? std::to_string(a.resetBars) : "Off"};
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
                    if (a.notePattern.empty() && !a.degreePattern.empty())
                        return cell ("degreePattern",a.patternSemitones ? "Pitch row" : "Degree",a.degreePattern,step,0,-1,63);
                    return cell ("notePattern","Note",a.notePattern,step,a.rootNote,-1,127);
                }
                case 2: scroll=values::clampTo (0,104,scroll+delta); return {"Scroll",std::to_string(scroll)};
                case 3: return choice ("noteFollow","Follow",a.noteFollow,{"off","key","chord"});
                case 4: return slot.type=="arp" ? integer ("rootNote","Root",a.rootNote,0,127) : swing();
                case 5: return choice ("feel","Feel",a.feel,{"straight","triplet","dotted"});
                case 6: return length();
                default: return scale();
            }
        }
        const auto at = (step/8)*8 + encoder;
        const auto label = "Step "+std::to_string(at+1);
        if (name=="VELOCITY") return cell ("velocityPattern",label,a.velocityPattern,at,100,0,127);
        if (name=="OCTAVE") return cell ("octavePattern",label,a.octavePattern,at,0,-10,10);
        if (name=="CHANCE") return cell ("chancePattern",label,a.chancePattern,at,100,0,100);
        const auto read=[&](const std::vector<int>& row,int fallback){ return row.empty()?fallback:row[(size_t) (at%(int) row.size())]; };
        const int kind=read(a.kindPattern,0), hits=read(a.ratchetPattern,1), velocity=read(a.velocityPattern,100);
        const int type=velocity==0?0:kind==1?2:kind==3?3:kind==2?7:hits>1?hits+2:1;
        if(delta)
        {
            const int next=values::clampTo(0,7,type+delta);
            const auto write=[&](const char* key,const std::vector<int>& row,int fallback,int value){
                cv::Array updated;
                for(int i=0;i<std::max(at+1,(int) row.size());++i) updated.push_back(i==at?value:row.empty()?fallback:row[(size_t) (i%(int) row.size())]);
                edit.set(key,updated);
            };
            write("velocityPattern",a.velocityPattern,100,next==0?0:velocity>0?velocity:100);
            write("kindPattern",a.kindPattern,0,next==2?1:next==3?3:next==7?2:0);
            write("ratchetPattern",a.ratchetPattern,1,next>=4 && next<=6?next-2:1);
            write("tiePattern",a.tiePattern,0,0);
        }
        return {label,safeAt(std::vector<std::string>{"Rest","Note","Accent","Tie","x2","x3","x4","Chord"},type)};
    }
};
}
