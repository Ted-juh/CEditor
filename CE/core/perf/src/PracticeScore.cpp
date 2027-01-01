#include "cp/PracticeScore.h"
#include "cp/MidiFile.h"
#include "cp/PerfSupport.h"
#include "ScoreFiles.h"

#include <cb/Text.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <tuple>

namespace conspire::practice
{
// ported: the old framework's MIDI file, XML document, zip file and strings are ours now:
// cp/MidiFile.h, ScoreFiles.h and std::string with the txt functions.
using namespace files;
using perf::MidiFile;
using perf::MidiMessage;
using perf::MidiMessageSequence;
using perf::clampTo;
using perf::isPositiveAndBelow;
using perf::roundToInt;
namespace
{
constexpr int maxNotes = 250000, maxBars = 20000, maxTracks = 512;
constexpr int maxBytes = 32 * 1024 * 1024;
struct LimitExceeded {};
struct Unsupported { std::string reason; };

struct Builder
{
    Score score;
    std::map<std::string, size_t> indices;
    int noteCount = 0;

    void add (const std::string& id, const std::string& name, const std::string& hand, bool drums, Note note)
    {
        if (note.duration <= 0 || note.pitch < 0 || note.pitch > 127) return;
        if (++noteCount > maxNotes || !std::isfinite (note.beat + note.duration)) throw LimitExceeded {};
        if (!indices.count (id))
        {
            if (indices.size() >= maxTracks) throw LimitExceeded {};
            indices[id] = score.tracks.size();
            score.tracks.push_back ({ id, name, hand, drums, {} });
        }
        score.tracks[indices[id]].notes.push_back (note);
        score.end = std::max (score.end, note.beat + note.duration);
    }
};

std::string childText (const XmlElement& e, const char* name)
{
    auto* child = e.getChildByName (name);
    return child ? txt::trim (child->getAllSubText()) : std::string();
}
int number (const XmlElement& e, const char* name, int fallback)
{
    const auto text = childText (e, name);
    return text.empty() ? fallback : txt::intValue (text);
}

// ported: takes the file already read (it read a stream); a type 2 file's patterns come back
// here one at a time as files of their own, as they did when they were written out and read again.
void midiScore (const MidiFile& midi, int type, Builder& build, int trackOffset = 0)
{
    if (midi.getTimeFormat() == 0)
        throw Unsupported { "This file does not contain a readable MIDI performance." };
    if (type == 2)
    {
        // Type 2 contains successive independent patterns, each with its own tempo map.
        for (int t=0; t<midi.getNumTracks(); ++t)
        {
            MidiFile single;
            const int division = midi.getTimeFormat();
            if (division > 0) single.setTicksPerQuarterNote (division);
            else single.setSmpteTimeFormat (-(division >> 8), division & 255);
            single.addTrack (*midi.getTrack (t));
            Builder pattern;
            midiScore (single, 0, pattern, t);
            if (pattern.noteCount == 0)
            {
                build.score.silentMidiTracks.push_back (t + 1);
            }
            const auto offset = build.score.end;
            build.score.lastBarEnd = offset + pattern.score.lastBarEnd;
            for (const auto& [beat,bpm] : pattern.score.tempo) build.score.tempo[offset+beat]=bpm;
            for (const auto& [beat, fifths] : pattern.score.keySignatures) build.score.keySignatures[offset+beat] = fifths;
            if (pattern.score.bars.size() > maxBars - build.score.bars.size()) throw LimitExceeded {};
            for (const auto& bar : pattern.score.bars)
                build.score.bars.push_back ({offset+bar.beat,std::to_string ((int)build.score.bars.size()+1), bar.countBeats, bar.beatUnit});
            for (const auto& track : pattern.score.tracks)
                for (auto n : track.notes)
                {
                    n.beat += offset;
                    build.add (std::to_string(t)+"-"+track.id,track.name,track.hand,track.drums,n);
                }
            build.score.end = offset + pattern.score.end;
        }
        return;
    }
    const int ticks = midi.getTimeFormat();
    const double fps = -(ticks >> 8);
    const double ticksPerSecond = (fps == 29 ? 30000.0 / 1001.0 : fps) * (ticks & 255);
    if (ticks < 0 && (ticksPerSecond <= 0 || (fps != 24 && fps != 25 && fps != 29 && fps != 30))) throw Unsupported { "Invalid MIDI time division." };
    MidiMessageSequence tempos;
    midi.findAllTempoEvents (tempos);
    struct Segment { double tick, beat, bpm; };
    std::vector<Segment> clock {{ 0, 0, 120 }};
    auto beatAt = [&] (double tick)
    {
        if (ticks > 0) return tick / ticks;
        auto it = std::upper_bound (clock.begin(), clock.end(), tick,
            [] (double pos, const Segment& s) { return pos < s.tick; });
        const auto& s = *(it == clock.begin() ? it : it - 1);
        return s.beat + (tick - s.tick) * s.bpm / (60.0 * ticksPerSecond);
    };
    for (const auto* event : tempos)
    {
        const auto& m = event->message;
        const double seconds = m.getTempoSecondsPerQuarterNote();
        if (seconds <= 0) continue;
        const double beat = beatAt (m.getTimeStamp());
        clock.push_back ({ m.getTimeStamp(), beat, 60.0 / seconds });
        build.score.tempo[beat] = 60.0 / seconds;
    }
    std::map<double, std::pair<int,double>> meters {{ 0, {4, 1.0} }};
    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        const int before = build.noteCount;
        const auto* seq = midi.getTrack (t);
        std::string name;
        for (const auto* e : *seq)
            if (e->message.isTrackNameEvent()) { name = e->message.getTextFromTextMetaEvent(); break; }
        if (name.empty()) name = "Track " + std::to_string (trackOffset + t + 1);
        for (const auto* event : *seq)
        {
            const auto& m = event->message;
            const double beat = beatAt (m.getTimeStamp());
            if (m.isKeySignatureMetaEvent() && m.getMetaEventLength() >= 2)
                build.score.keySignatures[beat] = clampTo (-7, 7, m.getKeySignatureNumberOfSharpsOrFlats());
            if (m.isTimeSignatureMetaEvent())
            {
                int n, d;
                m.getTimeSignatureInfo (n, d);
                if (n > 0 && d > 0) meters[beat] = {n, 4.0 / d};
            }
            if (!m.isNoteOn() || !event->noteOffObject) continue;
            const int ch = m.getChannel();
            build.add (std::to_string (t) + (ch == 10 ? "-drums" : ""), name + (ch == 10 ? " · Drums" : ""),
                       {}, ch == 10, { beat, beatAt (event->noteOffObject->message.getTimeStamp()) - beat,
                                       m.getNoteNumber(), m.getVelocity(), ch, 0, {} });
        }
        if (build.noteCount == before) build.score.silentMidiTracks.push_back (trackOffset + t + 1);
    }
    if (!build.score.keySignatures.count (0))
    {
        // Before the first declared key, prefer the simplest signature covering the notes.
        const auto until = build.score.keySignatures.empty() ? build.score.end : build.score.keySignatures.begin()->first;
        std::array<double, 12> weights {};
        for (const auto& track : build.score.tracks)
            if (!track.drums)
                for (const auto& note : track.notes)
                    if (note.beat < until) weights[(size_t)(note.pitch % 12)] += std::min (note.duration, until - note.beat);
        int best = 0;
        double bestFit = -1;
        for (int fifths = -6; fifths <= 6; ++fifths)
        {
            double fit = 0;
            for (int degree : {0,2,4,5,7,9,11})
                fit += weights[(size_t)((degree + 84 + fifths * 7) % 12)];
            if (fit > bestFit + 1e-8 || (std::abs (fit - bestFit) <= 1e-8 && std::abs (fifths) < std::abs (best)))
            { best = fifths; bestFit = fit; }
        }
        build.score.keySignatures[0] = best;
    }
    build.score.end = std::max (build.score.end, beatAt (midi.getLastTimestamp()));
    int bar = 0;
    for (double beat = 0; beat < build.score.end; )
    {
        if (++bar > maxBars) throw LimitExceeded {};
        auto next = meters.upper_bound (beat);
        const auto [beats, unit] = std::prev (next)->second;
        build.score.bars.push_back ({ beat, std::to_string (bar), beats, unit });
        const double length = beats * unit;
        beat = next == meters.end() ? beat + length : std::min (beat + length, next->first);
        build.score.lastBarEnd = beat;
    }
}

std::string zipText (const ZipReader& zip, const std::string& name)
{
    const auto* entry = zip.getEntry (name);
    if (!entry || entry->uncompressedSize <= 0 || entry->uncompressedSize > maxBytes)
        throw Unsupported { "The compressed score is missing a readable score document." };
    const auto bytes = zip.read (*entry);
    if (!bytes)
        throw Unsupported { "The compressed score is incomplete." };
    return textFromBytes (bytes->data(), bytes->size());
}

struct Measure
{
    std::string label;
    double duration = 0, beatUnit = 1;
    int countBeats = 4;
    bool repeatStart = false;
    int repeatTimes = 0;
    std::set<int> endings;
    std::vector<std::pair<double, double>> tempo;
    struct Tone { Note note; int staff = 1; std::string voice; bool startTie = false, stopTie = false, unpitched = false; };
    std::vector<Tone> notes;
};

struct Instrument
{
    int channel = 1, drumPitch = -1;
};
std::vector<Measure> xmlPart (const XmlElement& part, const XmlElement* definition)
{
    Instrument defaultInstrument;
    std::map<std::string, Instrument> instruments;
    if (definition)
        for (auto* midi : definition->getChildWithTagNameIterator ("midi-instrument"))
        {
            Instrument instrument { clampTo (1, 16, number (*midi, "midi-channel", 1)),
                                    clampTo (0, 128, number (*midi, "midi-unpitched", 0)) - 1 };
            if (instruments.empty()) defaultInstrument = instrument;
            instruments[midi->getStringAttribute ("id")] = instrument;
        }
    std::vector<Measure> measures;
    double divisions = 1;
    int transpose = 0, diatonicShift = 0;
    bool spellTransposed = true;
    double meterLength = 4, meterUnit = 1;
    std::set<int> endings;
    for (auto* measure : part.getChildWithTagNameIterator ("measure"))
    {
        if (measures.size() >= maxBars) throw LimitExceeded {};
        Measure m;
        m.label = measure->getStringAttribute ("number", std::to_string ((int) measures.size() + 1));
        double cursor = 0, onset = 0;
        m.endings = endings;
        for (auto* e : measure->getChildIterator())
        {
            if (e->hasTagName ("attributes"))
            {
                if (auto* d = e->getChildByName ("divisions"))
                {
                    divisions = txt::doubleValue (d->getAllSubText());
                    if (!std::isfinite (divisions) || divisions <= 0)
                        throw Unsupported { "Invalid MusicXML divisions." };
                }
                if (auto* key = e->getChildByName ("transpose"))
                {
                    const int octaves = number (*key, "octave-change", 0);
                    const int chromatic = number (*key, "chromatic", 0);
                    transpose = chromatic + 12 * octaves;
                    spellTransposed = key->getChildByName ("diatonic") != nullptr || chromatic % 12 == 0;
                    diatonicShift = number (*key, "diatonic", 7 * (chromatic / 12)) + 7 * octaves;
                }
                if (auto* time = e->getChildByName ("time"))
                {
                    double total = 0, smallestUnit = 4;
                    double beats = 0;
                    for (auto* component : time->getChildIterator())
                    {
                        if (component->hasTagName ("beats"))
                        {
                            beats = 0;
                            for (const auto& term : txt::tokens (component->getAllSubText(), "+"))
                                beats += clampTo (0, 1024, txt::intValue (term));
                        }
                        else if (component->hasTagName ("beat-type"))
                        {
                            const int denominator = txt::intValue (component->getAllSubText());
                            if (denominator > 0 && beats > 0)
                            {
                                const double unit = 4.0 / denominator;
                                total += beats * unit;
                                smallestUnit = std::min (smallestUnit, unit);
                            }
                            beats = 0;
                        }
                    }
                    if (total > 0) { meterLength = total; meterUnit = smallestUnit; }
                }
            }
            auto* sound = e->hasTagName ("sound") ? e : e->getChildByName ("sound");
            const double playbackTempo = sound ? sound->getDoubleAttribute ("tempo") : 0.0;
            const bool hasPlaybackTempo = std::isfinite (playbackTempo) && playbackTempo > 0;
            const double offset = txt::doubleValue (childText (*e, "offset")) / divisions;
            if (hasPlaybackTempo)
            {
                const double playbackOffset = sound->getChildByName ("offset")
                    ? txt::doubleValue (childText (*sound, "offset")) / divisions : offset;
                m.tempo.emplace_back (std::max (0.0, cursor + playbackOffset), playbackTempo);
            }
            if (e->hasTagName ("barline"))
            {
                if (auto* r = e->getChildByName ("repeat"))
                {
                    if (r->getStringAttribute ("direction") == "forward") m.repeatStart = true;
                    else if (r->getStringAttribute ("direction") == "backward") m.repeatTimes = clampTo (1, 32, r->getIntAttribute ("times", 2));
                }
                if (auto* ending = e->getChildByName ("ending"))
                {
                    if (ending->getStringAttribute ("type") == "start")
                    {
                        endings.clear();
                        for (const auto& value : txt::tokens (ending->getStringAttribute ("number"), ", "))
                            if (txt::intValue (value) > 0) endings.insert (txt::intValue (value));
                        m.endings = endings;
                    }
                    else endings.clear();
                }
            }
            if (!hasPlaybackTempo && e->hasTagName ("direction"))
                for (auto* dir : e->getChildWithTagNameIterator ("direction-type"))
                    if (auto* met = dir->getChildByName ("metronome"))
                    {
                        const std::vector<std::string> units {"maxima","long","breve","whole","half","quarter","eighth","16th","32nd","64th","128th","256th","512th","1024th"};
                        const int unit = txt::indexOf (units, childText (*met,"beat-unit"));
                        double bpm = txt::doubleValue (childText (*met,"per-minute"));
                        if (unit >= 0 && bpm > 0)
                        {
                            bpm *= std::ldexp (32.0, -unit);
                            double factor = 1.0, dot = 0.5;
                            for (auto* child : met->getChildIterator())
                            {
                                if (child->hasTagName ("per-minute")) break;
                                if (child->hasTagName ("beat-unit-dot")) { factor += dot; dot *= 0.5; }
                            }
                            bpm *= factor;
                            m.tempo.emplace_back (std::max (0.0, cursor + offset), bpm);
                        }
                    }
            const double length = std::max (0.0, txt::doubleValue (childText (*e, "duration")) / divisions);
            if (e->hasTagName ("backup")) cursor = std::max (0.0, cursor - length);
            if (e->hasTagName ("forward")) cursor += length;
            if (e->hasTagName ("note"))
            {
                const bool chord = e->getChildByName ("chord") != nullptr;
                if (!chord) onset = cursor;
                auto instrument = defaultInstrument;
                if (auto* ref = e->getChildByName ("instrument"))
                    if (auto it = instruments.find (ref->getStringAttribute ("id")); it != instruments.end())
                        instrument = it->second;
                const int staff = number (*e, "staff", 1);
                const auto voice = e->getChildByName ("voice") ? childText (*e, "voice") : std::string ("1");
                const int velocity = clampTo (1, 127, roundToInt (0.9 * clampTo (0.0, 200.0, e->getDoubleAttribute ("dynamics", 100))));
                if (e->getChildByName ("unpitched") && instrument.drumPitch >= 0 && length > 0 && !e->getChildByName ("cue"))
                    m.notes.push_back ({{ onset, length, instrument.drumPitch, velocity, instrument.channel, 0, {} },
                                        staff, voice, false, false, true });
                if (auto* pitch = e->getChildByName ("pitch"); pitch && length > 0 && !e->getChildByName ("cue"))
                {
                    const auto letterName = childText (*pitch, "step");
                    const int degree = letterName.length() == 1 ? txt::indexOf ("CDEFGAB", letterName) : -1;
                    if (degree >= 0 && degree < 7)
                    {
                        constexpr int offsets[] { 0, 2, 4, 5, 7, 9, 11 };
                        Measure::Tone tone;
                        tone.note.beat = onset;
                        tone.note.duration = length;
                        tone.note.pitch = 12 * (number (*pitch, "octave", 4) + 1) + offsets[degree] + transpose
                                        + number (*pitch, "alter", 0);
                        tone.note.velocity = velocity;
                        tone.note.channel = instrument.channel;
                        tone.staff = staff;
                        tone.voice = voice;
                        if (spellTransposed && isPositiveAndBelow (tone.note.pitch, 128))
                        {
                            const int letterIndex = 7 * (number (*pitch, "octave", 4) + 1) + degree + diatonicShift;
                            const int letter = (letterIndex % 7 + 7) % 7;
                            const int octaveBase = (letterIndex - letter) / 7;
                            const int alter = tone.note.pitch - (12 * octaveBase + offsets[letter]);
                            if (std::abs (alter) <= 2)
                                tone.note.spelling = std::string (1, "CDEFGAB"[letter])
                                    + txt::repeatedString (alter < 0 ? "b" : "#", std::abs (alter))
                                    + std::to_string (octaveBase - 1);
                        }
                        if (auto* notation = e->getChildByName ("notations"))
                            if (auto* technical = notation->getChildByName ("technical"))
                                tone.note.finger = clampTo (0, 5, number (*technical, "fingering", 0));
                        for (auto* tie : e->getChildWithTagNameIterator ("tie"))
                        {
                            tone.startTie |= tie->getStringAttribute ("type") == "start";
                            tone.stopTie |= tie->getStringAttribute ("type") == "stop";
                        }
                        m.notes.push_back (tone);
                    }
                }
                if (!chord) cursor += length;
                m.duration = std::max (m.duration, onset + length);
            }
            m.duration = std::max (m.duration, cursor);
        }
        m.beatUnit = meterUnit;
        m.countBeats = roundToInt (clampTo (1.0, 1024.0, meterLength / meterUnit));
        if (m.duration == 0 || !measure->getBoolAttribute ("implicit"))
            m.duration = std::max (m.duration, meterLength);
        measures.push_back (std::move (m));
    }
    return measures;
}

void xmlScore (const std::string& contents, Builder& build)
{
    auto doc = parseXml (contents);
    if (doc && doc->hasTagName ("score-timewise"))
    {
        auto converted = std::make_unique<XmlElement> ("score-partwise");
        if (auto* list = doc->getChildByName ("part-list")) converted->addChildElement (new XmlElement (*list));
        if (auto* title = doc->getChildByName ("movement-title")) converted->addChildElement (new XmlElement (*title));
        if (auto* work = doc->getChildByName ("work")) converted->addChildElement (new XmlElement (*work));
        std::map<std::string, XmlElement*> parts;
        for (auto* measure : doc->getChildWithTagNameIterator ("measure"))
            for (auto* part : measure->getChildWithTagNameIterator ("part"))
            {
                auto& target = parts[part->getStringAttribute ("id")];
                if (!target) { target=converted->createNewChildElement ("part"); target->setAttribute ("id",part->getStringAttribute ("id")); }
                auto* bar = target->createNewChildElement ("measure");
                for (int i=0;i<measure->getNumAttributes();++i)
                    bar->setAttribute (measure->getAttributeName(i),measure->getAttributeValue(i));
                for (auto* entry : part->getChildIterator()) bar->addChildElement (new XmlElement (*entry));
            }
        doc = std::move (converted);
    }
    if (!doc || !doc->hasTagName ("score-partwise"))
        throw Unsupported { "Expected a partwise MusicXML score." };
    if (auto* work = doc->getChildByName ("work")) build.score.title = childText (*work, "work-title");
    if (build.score.title.empty()) build.score.title = childText (*doc, "movement-title");
    std::map<std::string, const XmlElement*> definitions;
    if (auto* list = doc->getChildByName ("part-list"))
        for (auto* sp : list->getChildWithTagNameIterator ("score-part"))
            definitions[sp->getStringAttribute ("id")] = sp;
    std::vector<int> order;
    std::vector<double> starts;
    for (auto* part : doc->getChildWithTagNameIterator ("part"))
    {
        const auto id = part->getStringAttribute ("id");
        const auto* definition = definitions[id];
        const auto name = definition ? childText (*definition, "part-name") : std::string();
        const auto measures = xmlPart (*part, definition);
        if (measures.empty()) continue;
        if (order.empty())
        {
            struct Repeat { int from, pass; };
            std::vector<Repeat> repeats;
            int implicitFrom = 0, endingPass = 0;
            double beat = 0;
            for (int i = 0, visited = 0; i < (int) measures.size();)
            {
                if (++visited > maxBars) throw LimitExceeded {};
                const auto& m = measures[(size_t) i];
                if (m.repeatStart && (repeats.empty() || repeats.back().from != i))
                    repeats.push_back ({i, 1});
                if (m.endings.empty() || m.repeatStart) endingPass = 0;
                const int pass = endingPass ? endingPass : repeats.empty() ? 1 : repeats.back().pass;
                if (m.endings.empty() || m.endings.count (pass))
                {
                    starts.push_back (beat);
                    build.score.bars.push_back ({ beat, m.label, m.countBeats, m.beatUnit });
                    order.push_back (i);
                    beat += m.duration;
                }
                if (m.repeatTimes)
                {
                    if (repeats.empty()) repeats.push_back ({implicitFrom, 1});
                    auto& repeat = repeats.back();
                    if (repeat.pass < m.repeatTimes)
                    {
                        ++repeat.pass;
                        i = repeat.from;
                        endingPass = 0;
                        continue;
                    }
                    endingPass = repeat.pass;
                    repeats.pop_back();
                    if (repeats.empty()) implicitFrom = i + 1;
                }
                ++i;
            }
            build.score.end = beat;
        }
        std::set<int> staves;
        for (const auto& m : measures)
            for (const auto& tone : m.notes) staves.insert (tone.staff);
        std::map<std::tuple<std::string,std::string,int,int>, std::pair<std::string,size_t>> ties;
        for (size_t j = 0; j < order.size(); ++j)
        {
            if ((size_t) order[j] >= measures.size()) continue;
            const auto& m = measures[(size_t) order[j]];
            for (const auto& [offset,bpm] : m.tempo) build.score.tempo[starts[j] + offset] = bpm;
            for (const auto& tone : m.notes)
            {
                const auto track = id + "-" + std::to_string (tone.staff) + (tone.unpitched ? "-drums" : "");
                const auto key = std::make_tuple (track, tone.voice, tone.note.channel, tone.note.pitch);
                auto note = tone.note;
                note.beat += starts[j];
                if (auto it = ties.find (key); tone.stopTie && it != ties.end())
                {
                    auto& old = build.score.tracks[build.indices.at (track)].notes[it->second.second];
                    if (std::abs (old.beat + old.duration - note.beat) < 0.001)
                    {
                        old.duration += note.duration;
                        build.score.end = std::max (build.score.end, old.beat + old.duration);
                        if (!tone.startTie) ties.erase (it);
                        continue;
                    }
                }
                if (note.pitch < 0 || note.pitch > 127) continue;
                const std::string hand = staves.size() > 1 ? (tone.staff == 1 ? "right" : "left") : "";
                build.add (track, (! name.empty() ? name : id) + (tone.unpitched ? " · Drums" : ""), hand, tone.unpitched, note);
                if (tone.startTie) ties[key] = {track, build.score.tracks[build.indices.at (track)].notes.size()-1};
                else ties.erase (key);
            }
        }
    }
    // A backward repeat restores the tempo in force where the repeated passage begins.
    std::map<int,double> entryTempos;
    for (size_t j = 0; j < order.size(); ++j)
    {
        const auto start = starts[j];
        if (j && order[j] <= order[j-1] && entryTempos.count (order[j]))
            build.score.tempo.try_emplace (start, entryTempos.at (order[j]));
        entryTempos.try_emplace (order[j], std::prev (build.score.tempo.upper_bound (start))->second);
    }
}
}

cb::Result readScore (const std::string& name, const std::vector<std::uint8_t>& bytes, Score& destination)
{
    try
    {
        if (bytes.empty() || bytes.size() > maxBytes) throw LimitExceeded {};
        Builder build;
        if (txt::endsWithIgnoreCase (name, ".mid") || txt::endsWithIgnoreCase (name, ".midi"))
        {
            MidiFile midi;
            int type = 0;
            if (!midi.readFrom (bytes, true, &type))
                throw Unsupported { "This file does not contain a readable MIDI performance." };
            midiScore (midi, type, build);
        }
        else if (txt::endsWithIgnoreCase (name, ".mxl"))
        {
            ZipReader zip;
            zip.open (bytes.data(), bytes.size());
            auto container = parseXml (zipText (zip, "META-INF/container.xml"));
            auto* roots = container ? container->getChildByName ("rootfiles") : nullptr;
            auto* root = roots ? roots->getChildByName ("rootfile") : nullptr;
            if (!root) throw Unsupported { "Missing MusicXML rootfile." };
            xmlScore (zipText (zip, root->getStringAttribute ("full-path")), build);
        }
        else if (txt::endsWithIgnoreCase (name, ".musicxml") || txt::endsWithIgnoreCase (name, ".xml"))
            xmlScore (textFromBytes (bytes.data(), bytes.size()), build);
        else throw Unsupported { "Choose a MIDI or MusicXML song." };
        if (!build.noteCount) throw Unsupported { "The score has no playable notes." };
        if (build.score.title.empty()) build.score.title = txt::upToLastOccurrenceOf (name, ".", false, false);
        for (auto& track : build.score.tracks)
            std::stable_sort (track.notes.begin(), track.notes.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
        destination = std::move (build.score);
        return cb::Result::ok();
    }
    catch (const Unsupported& error) { return cb::Result::fail (error.reason); }
    catch (const LimitExceeded&) { return cb::Result::fail ("This song exceeds the supported score size."); }
}

std::string Score::pitchName (int pitch, double beat) const
{
    if (!isPositiveAndBelow (pitch, 128)) return {};
    const auto next = keySignatures.upper_bound (beat);
    const int fifths = next == keySignatures.begin() ? 0 : std::prev (next)->second;
    const int pc = pitch % 12;
    // In a neutral key, use the conventional mixed names C#, Eb, F#, Ab and Bb.
    const bool sharp = fifths > 0 || (fifths == 0 && (pc == 1 || pc == 6));
    if ((pc == 11 && fifths <= -6) || (pc == 4 && fifths == -7)
        || (pc == 5 && fifths >= 6) || (pc == 0 && fifths == 7))
    {
        const char* name = pc == 11 ? "Cb" : pc == 4 ? "Fb" : pc == 5 ? "E#" : "B#";
        return std::string (name) + std::to_string (pitch / 12 - 1 + (pc == 11 ? 1 : pc == 0 ? -1 : 0));
    }
    return MidiMessage::getMidiNoteName (pitch, sharp, true, 4);
}

cv::Value Score::toVar() const
{
    cv::Array rows, markers, timings;
    for (const auto& t : tracks)
    {
        cv::Array notes;
        for (const auto& n : t.notes)
        {
            cv::Array fields { n.beat, n.duration, n.pitch, n.velocity, n.channel, n.finger };
            fields.push_back (! n.spelling.empty() ? n.spelling : pitchName (n.pitch, n.beat));
            notes.push_back (std::move (fields));
        }
        cv::Object row;
        row.set ("id", t.id); row.set ("name", t.name); row.set ("hand", t.hand);
        row.set ("drums", t.drums); row.set ("notes", std::move (notes));
        rows.push_back (std::move (row));
    }
    for (const auto& b : bars) markers.push_back (cv::Array { b.beat, b.label });
    for (const auto& [beat,bpm] : tempo) timings.push_back (cv::Array { beat, bpm });
    cv::Object song;
    song.set ("title", title); song.set ("end", end);
    cv::Array silent;
    for (int number : silentMidiTracks) silent.push_back (number);
    song.set ("silentMidiTracks", std::move (silent));
    song.set ("tracks", std::move (rows)); song.set ("bars", std::move (markers)); song.set ("tempo", std::move (timings));
    return cv::Value (std::move (song));
}
}
