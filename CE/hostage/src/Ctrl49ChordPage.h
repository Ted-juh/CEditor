#pragma once
#include "Ctrl49MidiModulePage.h"

#include <cm/MidiMessage.h>

namespace conspire::ctrl49
{
// ported: the old page called perf::MidiFxChain::buildSetChord (Performance/MidiFxChain.h). The
// MIDI effects chain is not in the rack's port yet, and this page needs only that one static: so
// it is here, with the helpers it calls, as MidiFxChain had them. When the chain lands in the
// rack, call it there and delete these.
namespace setChordShape
{
    constexpr int maxVoices = 6;   // MidiFxChain::maxVoices

    inline void sortNotes (int* notes, int count) noexcept
    {
        for (int i = 1; i < count; ++i)
        {
            const auto value = notes[i];
            auto j = i;
            while (j > 0 && notes[j - 1] > value)
            {
                notes[j] = notes[j - 1];
                --j;
            }
            notes[j] = value;
        }
    }

    inline void fitToMidi (int* notes, int count) noexcept
    {
        sortNotes (notes, count);
        while (count > 0 && notes[0] < 0)
            for (int i = 0; i < count; ++i)
                notes[i] += 12;
        while (count > 0 && notes[count - 1] > 127)
            for (int i = 0; i < count; ++i)
                notes[i] -= 12;
        for (int i = 0; i < count; ++i)
            notes[i] = values::clampTo (0, 127, notes[i]);
    }

    /** Applies the player's requested inversion and register shape before automatic motion. */
    inline void applyVoicing (int* notes, int count, int inversion,
                              perf::MidiFxSettings::ChordVoicing voicing) noexcept
    {
        using MidiFxSettings = perf::MidiFxSettings;
        sortNotes (notes, count);

        const auto rotations = count > 0 ? values::clampTo (0, 3, inversion) % count : 0;
        for (int turn = 0; turn < rotations; ++turn)
        {
            const auto raised = notes[0] + 12;
            for (int i = 1; i < count; ++i)
                notes[i - 1] = notes[i];
            notes[count - 1] = raised;
        }

        switch (voicing)
        {
            case MidiFxSettings::ChordVoicing::close:
                break;
            case MidiFxSettings::ChordVoicing::open:
                if (count >= 3)
                    notes[1] += 12;
                break;
            case MidiFxSettings::ChordVoicing::drop2:
                if (count >= 3)
                    notes[count - 2] -= 12;
                break;
            case MidiFxSettings::ChordVoicing::wide:
                if (count >= 2)
                {
                    notes[0] -= 12;
                    notes[count - 1] += 12;
                }
                break;
        }

        fitToMidi (notes, count);
    }

    /** Moves a note up `steps` scale tones within `mask`. The diatonic walk. */
    inline int scaleStepsUp (int note, int steps, std::uint16_t mask) noexcept
    {
        auto n = note;
        for (int s = 0; s < steps; ++s)
            for (int i = 1; i <= 12; ++i)
                if (n + i <= 127 && (mask & (std::uint16_t) (1 << ((n + i) % 12))) != 0)
                {
                    n += i;
                    break;
                }
        return n;
    }

    /** A plain interval shape on `root`, each tone after the root folded by `add`. */
    template <typename Add>
    inline int shape (int root, std::initializer_list<int> intervals, const Add& add,
                      int (&out)[maxVoices]) noexcept
    {
        auto count = 0;
        for (const auto interval : intervals)
        {
            if (count >= maxVoices)
                break;
            out[count] = count == 0 ? root : add (root + interval);
            ++count;
        }
        return count;
    }

    /** The notes one incoming note produces. `out` must hold maxVoices. */
    inline int chordNotes (perf::MidiFxSettings::ChordType type, int root, std::uint16_t scale,
                           std::uint16_t diatonic, int (&out)[maxVoices]) noexcept
    {
        using MidiFxSettings = perf::MidiFxSettings;
        const auto add = [&scale] (int note) { return perf::constrainNoteToScale (values::clampTo (0, 127, note), scale); };

        switch (type)
        {
            case MidiFxSettings::ChordType::off:
                out[0] = root;
                return 1;

            case MidiFxSettings::ChordType::powerFifth:
                out[0] = root; out[1] = add (root + 7);
                return 2;

            case MidiFxSettings::ChordType::triad:
                out[0] = root; out[1] = add (root + 4); out[2] = add (root + 7);
                return 3;

            case MidiFxSettings::ChordType::triadFirstInversion:
                out[0] = root; out[1] = add (root + 3); out[2] = add (root - 5);
                return 3;

            case MidiFxSettings::ChordType::seventh:
                out[0] = root; out[1] = add (root + 4); out[2] = add (root + 7); out[3] = add (root + 10);
                return 4;

            case MidiFxSettings::ChordType::octaveDouble:
                out[0] = root; out[1] = values::clampTo (0, 127, root + 12);
                return 2;

            case MidiFxSettings::ChordType::diatonic:
            case MidiFxSettings::ChordType::diatonicSeventh:
            {
                // Stacked scale thirds: the chord OF this degree — C major's D plays D-F-A,
                // its B plays B-D-F — which is what one-finger harmony means. Over a
                // chromatic scale (none selected) the stack degenerates, so fall back to
                // the plain shapes rather than emit diminished mush.
                if (diatonic == (std::uint16_t) 0x0fff)
                {
                    out[0] = root; out[1] = add (root + 4); out[2] = add (root + 7);
                    if (type == MidiFxSettings::ChordType::diatonicSeventh)
                    {
                        out[3] = add (root + 10);
                        return 4;
                    }
                    return 3;
                }

                const auto degreeRoot = perf::constrainNoteToScale (root, diatonic);
                out[0] = degreeRoot;
                out[1] = scaleStepsUp (degreeRoot, 2, diatonic);
                out[2] = scaleStepsUp (degreeRoot, 4, diatonic);
                if (type == MidiFxSettings::ChordType::diatonicSeventh)
                {
                    out[3] = scaleStepsUp (degreeRoot, 6, diatonic);
                    return 4;
                }
                return 3;
            }

            case MidiFxSettings::ChordType::keyChords:
                break;   // the key map is its own layer now; never a follow shape

            case MidiFxSettings::ChordType::minor:          return shape (root, { 0, 3, 7 }, add, out);
            case MidiFxSettings::ChordType::major7:         return shape (root, { 0, 4, 7, 11 }, add, out);
            case MidiFxSettings::ChordType::minor7:         return shape (root, { 0, 3, 7, 10 }, add, out);
            case MidiFxSettings::ChordType::sus2:           return shape (root, { 0, 2, 7 }, add, out);
            case MidiFxSettings::ChordType::sus4:           return shape (root, { 0, 5, 7 }, add, out);
            case MidiFxSettings::ChordType::sixth:          return shape (root, { 0, 4, 7, 9 }, add, out);
            case MidiFxSettings::ChordType::add9:           return shape (root, { 0, 4, 7, 14 }, add, out);
            case MidiFxSettings::ChordType::ninth:          return shape (root, { 0, 4, 7, 10, 14 }, add, out);
            case MidiFxSettings::ChordType::diminished:     return shape (root, { 0, 3, 6 }, add, out);
            case MidiFxSettings::ChordType::augmented:      return shape (root, { 0, 4, 8 }, add, out);
            case MidiFxSettings::ChordType::halfDiminished: return shape (root, { 0, 3, 6, 10 }, add, out);
        }

        out[0] = root;
        return 1;
    }

    inline std::vector<int> buildSetChord (const perf::MidiFxSettings::SetChord& shape)
    {
        using MidiFxSettings = perf::MidiFxSettings;
        int notes[maxVoices] {};
        const int root=values::clampTo(0,127,shape.root);
        int size=chordNotes(MidiFxSettings::chordTypeFromName(shape.quality),root,0x0fff,0x0fff,notes);
        applyVoicing(notes,size,shape.inversion,MidiFxSettings::chordVoicingFromName(shape.voicing));
        if(shape.bass && root>=12 && size<maxVoices) notes[size++]=root-12;
        std::vector<int> result(notes,notes+size);
        std::sort(result.begin(),result.end());
        return result;
    }
}

struct ChordPage
{
    int bank=0, selected=0, key=60, progressionStep=0;
    static std::vector<std::string> names() { return {"CHORDS","SET","FOLLOW","KEYS","PADS","PROG"}; }

    static int degree (const perf::MidiFxSettings& fx,int index,int root,const std::string& scale)
    {
        if(!(index>=0 && index<(int)fx.chordSet.size())) return 0;
        const auto& chord=fx.chordSet[(size_t)index];
        if(chord.notes.empty()) return 0;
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

    using Readout=std::pair<std::string,std::string>;
    Readout control(const perf::MidiFxSettings& fx,int page,int index,int delta,cv::Object& edit)
    {
        using namespace conspire::values;
        using Fx=perf::MidiFxSettings;
        const auto bound=[&](int value,int low,int high){return clampTo(low,std::max(low,high),value+delta);};
        const auto number=[&](auto field,auto label,int v,int lo,int hi)->Readout{
            if(delta) edit.set(field,bound(v,lo,hi));
            return {label,std::to_string(v)};
        };
        const auto toggle=[&](auto field,auto label,bool value)->Readout{
            if(delta) edit.set(field,delta>0);
            return {label,value?"On":"Off"};
        };
        const auto choice=[&](auto field,auto label,const std::string& v,const std::vector<std::string>& options)->Readout{
            if(delta) edit.set(field,safeAt(options,bound(txt::indexOf(options,v),0,(int)options.size()-1)));
            return {label,v};
        };
        const std::vector<std::string> shapes {"triad","minor","seventh","maj7","m7","sus2","sus4","6","add9","9","dim","aug","m7b5","power fifth","octave"};
        const std::vector<std::string> voicings {"close","open","drop2","wide"};
        const int setSize=(int)fx.chordSet.size();
        if(page==0)
        {
            switch(index)
            {
                case 0:return number("scaleRoot","Key",fx.scaleRoot,0,11);
                case 1:return choice("scaleType","Scale",fx.scaleType,perf::scaleNames());
                case 2:bank=bound(bank,0,3); return {"Pad bank",std::to_string(bank+1)};
                case 3:return toggle("chordFollow","Follow",fx.chordFollow);
                case 4:return toggle("chordKeyMap","Key map",fx.chordKeyMap);
                case 5:return toggle("chordPads","Pads",fx.chordPads);
                case 6:return toggle("chordProgression","Progression",fx.chordProgression);
                default:return toggle("followSongKey","Song key",fx.followSongKey);
            }
        }
        if(page==1)
        {
            selected=clampTo(0,std::min(Fx::maxSetChords-1,setSize),selected);
            if(index==0)
            {
                selected=bound(selected,0,std::min(Fx::maxSetChords-1,setSize));
                return {"Chord",selected==setSize?"New":fx.setChordName(selected)};
            }
            if(index==6)
            {
                if(delta>0){edit.set("cmd","learnKeyChord");edit.set("setOnly",true);}
                return {"Learn","Turn +"};
            }
            if(index==7) return number("chordTopAccent","Top accent",fx.chordTopAccent,0,40);
            Fx::SetChord chord;
            if(selected<setSize) chord=fx.chordSet[(size_t)selected];
            if(chord.root<0) chord.root=chord.notes.empty()?60:chord.notes[0];
            if(chord.quality.empty()) chord.quality="triad";
            Readout value;
            switch(index)
            {
                case 1: chord.root=bound(chord.root,0,127);value={"Root",std::to_string(chord.root)};break;
                case 2: chord.quality=safeAt(shapes,bound(txt::indexOf(shapes,chord.quality),0,(int)shapes.size()-1));value={"Shape",chord.quality};break;
                case 3: chord.inversion=bound(chord.inversion,0,3);value={"Inversion",std::to_string(chord.inversion)};break;
                case 4: chord.voicing=safeAt(voicings,bound(txt::indexOf(voicings,chord.voicing),0,3));value={"Voicing",chord.voicing};break;
                default: if(delta) chord.bass=delta>0;value={"Bass",chord.bass?"On":"Off"};break;
            }
            if(delta)
            {
                chord.notes=setChordShape::buildSetChord(chord);
                auto updated=fx;
                if(selected==(int)updated.chordSet.size()) updated.chordSet.push_back(chord);
                else setOrAppend(updated.chordSet,selected,chord);
                edit.set("chordSet",prop(perf::midiFxToVar(updated),"chordSet"));
            }
            return value;
        }
        if(page==2)
        {
            auto all=shapes; all.push_back("diatonic");all.push_back("diatonic 7th");
            switch(index)
            {
                case 0:if(delta) edit.set("chordFollow",fx.chordFollow);return choice("chord","Shape",Fx::chordTypeName(fx.chord),all);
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
            if(index==0){key=bound(key,0,127);return {"Key",cm::MidiMessage::getMidiNoteName(key,true,true,4)};}
            if(index!=1) return {};
            int current=-1;
            for(const auto& m:fx.keyMap) if(m.key==key) current=m.chord;
            if(delta){copy.mapKey(key,bound(current,-1,setSize-1));edit.set("keyMap",prop(perf::midiFxToVar(copy),"keyMap"));}
            return {"Chord",current<0 ? "-" : fx.setChordName(current)};
        }
        if(page==4)
        {
            const int at=8*bank+index;
            const int current=at<(int)fx.padMap.size()?fx.padMap[(size_t)at]:-1;
            if(delta)
            {
                while((int)copy.padMap.size()<=at) copy.padMap.push_back(-1);
                copy.padMap[(size_t)at]=bound(current,-1,setSize-1);
                edit.set("padMap",prop(perf::midiFxToVar(copy),"padMap"));
            }
            return {"Pad "+std::to_string(at+1),current<0?"-":fx.setChordName(current)};
        }
        const int progressionSize=(int)fx.progression.size();
        progressionStep=clampTo(0,std::max(0,progressionSize-1),progressionStep);
        switch(index)
        {
            case 0:progressionStep=bound(progressionStep,0,progressionSize-1);return {"Step",std::to_string(progressionStep+1)};
            case 1:{
                const int current=fx.progression.empty()?-1:safeAt(fx.progression,progressionStep);
                if(delta && !fx.chordSet.empty())
                {
                    setOrAppend(copy.progression,progressionStep,bound(current,0,setSize-1));
                    edit.set("progression",prop(perf::midiFxToVar(copy),"progression"));
                }
                return {"Chord",current<0?"-":fx.setChordName(current)};
            }
            case 2:return choice("progressionAdvance","Next on",fx.progressionAdvance,{"key","pedal"});
            case 3:return number("progressionLow","Low",fx.progressionLow,0,127);
            case 4:return number("progressionHigh","High",fx.progressionHigh,0,127);
            case 5:{
                if(delta && !fx.chordSet.empty())
                {
                    const int size=bound(progressionSize,0,Fx::maxProgression);
                    copy.progression.resize((size_t)size);
                    edit.set("progression",prop(perf::midiFxToVar(copy),"progression"));
                }
                return {"Length",std::to_string(progressionSize)};
            }
            default:return {};
        }
    }
};
}
