#pragma once
#include "../Performance/MidiFxChain.h"
#include "Ctrl49MidiModulePage.h"

namespace conspire::ctrl49
{
struct ChordPage
{
    int bank=0, selected=0, key=60, progressionStep=0;
    static juce::StringArray names() { return {"CHORDS","SET","FOLLOW","KEYS","PADS","PROG"}; }

    static int degree (const perf::MidiFxSettings& fx,int index,int root,const juce::String& scale)
    {
        if(!juce::isPositiveAndBelow(index,fx.chordSet.size())) return 0;
        const auto& chord=fx.chordSet.getReference(index);
        if(chord.notes.isEmpty()) return 0;
        const int pitch=(chord.root<0?chord.notes[0]:chord.root)%12;
        const auto mask=perf::scaleMask(scale,root);
        int d=0;
        for(int offset=0;offset<12;++offset)
        {
            const auto pc=(root+offset)%12;
            if(mask&(1<<pc)){++d;if(pc==pitch) return d;}
        }
        return 0;
    }

    using Readout=std::pair<juce::String,juce::String>;
    Readout control(const perf::MidiFxSettings& fx,int page,int index,int delta,juce::DynamicObject& edit)
    {
        using Fx=perf::MidiFxSettings;
        const auto bound=[&](int value,int low,int high){return juce::jlimit(low,juce::jmax(low,high),value+delta);};
        const auto number=[&](auto field,auto label,int v,int lo,int hi)->Readout{
            if(delta) edit.setProperty(field,bound(v,lo,hi));
            return {label,juce::String(v)};
        };
        const auto toggle=[&](auto field,auto label,bool value)->Readout{
            if(delta) edit.setProperty(field,delta>0);
            return {label,value?"On":"Off"};
        };
        const auto choice=[&](auto field,auto label,const juce::String& v,const juce::StringArray& options)->Readout{
            if(delta) edit.setProperty(field,options[bound(options.indexOf(v),0,options.size()-1)]);
            return {label,v};
        };
        const juce::StringArray shapes {"triad","minor","seventh","maj7","m7","sus2","sus4","6","add9","9","dim","aug","m7b5","power fifth","octave"};
        const juce::StringArray voicings {"close","open","drop2","wide"};
        if(page==0)
        {
            switch(index)
            {
                case 0:return number("scaleRoot","Key",fx.scaleRoot,0,11);
                case 1:return choice("scaleType","Scale",fx.scaleType,perf::scaleNames());
                case 2:bank=bound(bank,0,3); return {"Pad bank",juce::String(bank+1)};
                case 3:return toggle("chordFollow","Follow",fx.chordFollow);
                case 4:return toggle("chordKeyMap","Key map",fx.chordKeyMap);
                case 5:return toggle("chordPads","Pads",fx.chordPads);
                case 6:return toggle("chordProgression","Progression",fx.chordProgression);
                default:return toggle("followSongKey","Song key",fx.followSongKey);
            }
        }
        if(page==1)
        {
            selected=juce::jlimit(0,juce::jmin(Fx::maxSetChords-1,fx.chordSet.size()),selected);
            if(index==0)
            {
                selected=bound(selected,0,juce::jmin(Fx::maxSetChords-1,fx.chordSet.size()));
                return {"Chord",selected==fx.chordSet.size()?"New":fx.setChordName(selected)};
            }
            if(index==6)
            {
                if(delta>0){edit.setProperty("cmd","learnKeyChord");edit.setProperty("setOnly",true);}
                return {"Learn","Turn +"};
            }
            if(index==7) return number("chordTopAccent","Top accent",fx.chordTopAccent,0,40);
            Fx::SetChord chord;
            if(selected<fx.chordSet.size()) chord=fx.chordSet[selected];
            if(chord.root<0) chord.root=chord.notes.isEmpty()?60:chord.notes[0];
            if(chord.quality.isEmpty()) chord.quality="triad";
            Readout value;
            switch(index)
            {
                case 1: chord.root=bound(chord.root,0,127);value={"Root",juce::String(chord.root)};break;
                case 2: chord.quality=shapes[bound(shapes.indexOf(chord.quality),0,shapes.size()-1)];value={"Shape",chord.quality};break;
                case 3: chord.inversion=bound(chord.inversion,0,3);value={"Inversion",juce::String(chord.inversion)};break;
                case 4: chord.voicing=voicings[bound(voicings.indexOf(chord.voicing),0,3)];value={"Voicing",chord.voicing};break;
                default: if(delta) chord.bass=delta>0;value={"Bass",chord.bass?"On":"Off"};break;
            }
            if(delta)
            {
                chord.notes=perf::MidiFxChain::buildSetChord(chord);
                auto updated=fx;
                if(selected==updated.chordSet.size()) updated.chordSet.add(chord);
                else updated.chordSet.set(selected,chord);
                edit.setProperty("chordSet",perf::midiFxToVar(updated)["chordSet"]);
            }
            return value;
        }
        if(page==2)
        {
            auto all=shapes; all.add("diatonic");all.add("diatonic 7th");
            switch(index)
            {
                case 0:if(delta) edit.setProperty("chordFollow",fx.chordFollow);return choice("chord","Shape",Fx::chordTypeName(fx.chord),all);
                case 1:return number("chordInversion","Inversion",fx.chordInversion,0,3);
                case 2:return choice("chordVoicing","Voicing",Fx::chordVoicingName(fx.chordVoicing),voicings);
                case 3:return toggle("chordVoiceLeading","Motion",fx.chordVoiceLeading);
                case 4:return toggle("chordBass","Bass",fx.chordBass);
                case 5:return number("chordFollowLow","Low",fx.chordFollowLow,0,127);
                case 6:return number("chordFollowHigh","High",fx.chordFollowHigh,0,127);
                default:return number("chordTopAccent","Top accent",fx.chordTopAccent,0,40);
            }
        }
        auto copy=fx;
        if(page==3)
        {
            if(index==0){key=bound(key,0,127);return {"Key",juce::MidiMessage::getMidiNoteName(key,true,true,4)};}
            if(index!=1) return {};
            int current=-1;
            for(const auto& m:fx.keyMap) if(m.key==key) current=m.chord;
            if(delta){copy.mapKey(key,bound(current,-1,fx.chordSet.size()-1));edit.setProperty("keyMap",perf::midiFxToVar(copy)["keyMap"]);}
            return {"Chord",current<0 ? "-" : fx.setChordName(current)};
        }
        if(page==4)
        {
            const int at=8*bank+index;
            const int current=at<fx.padMap.size()?fx.padMap[at]:-1;
            if(delta)
            {
                while(copy.padMap.size()<=at) copy.padMap.add(-1);
                copy.padMap.set(at,bound(current,-1,fx.chordSet.size()-1));
                edit.setProperty("padMap",perf::midiFxToVar(copy)["padMap"]);
            }
            return {"Pad "+juce::String(at+1),current<0?"-":fx.setChordName(current)};
        }
        progressionStep=juce::jlimit(0,juce::jmax(0,fx.progression.size()-1),progressionStep);
        switch(index)
        {
            case 0:progressionStep=bound(progressionStep,0,fx.progression.size()-1);return {"Step",juce::String(progressionStep+1)};
            case 1:{
                const int current=fx.progression.isEmpty()?-1:fx.progression[progressionStep];
                if(delta && !fx.chordSet.isEmpty())
                {
                    copy.progression.set(progressionStep,bound(current,0,fx.chordSet.size()-1));
                    edit.setProperty("progression",perf::midiFxToVar(copy)["progression"]);
                }
                return {"Chord",current<0?"-":fx.setChordName(current)};
            }
            case 2:return choice("progressionAdvance","Next on",fx.progressionAdvance,{"key","pedal"});
            case 3:return number("progressionLow","Low",fx.progressionLow,0,127);
            case 4:return number("progressionHigh","High",fx.progressionHigh,0,127);
            case 5:{
                if(delta && !fx.chordSet.isEmpty())
                {
                    const int size=bound(fx.progression.size(),0,Fx::maxProgression);
                    copy.progression.resize(size);
                    edit.setProperty("progression",perf::midiFxToVar(copy)["progression"]);
                }
                return {"Length",juce::String(fx.progression.size())};
            }
            default:return {};
        }
    }
};
}
