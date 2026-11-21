#include "PracticeScore.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace ceditor::practice
{
using namespace juce;
namespace
{
constexpr int maxNotes = 250000, maxBars = 20000, maxTracks = 512;
constexpr int maxBytes = 32 * 1024 * 1024;
struct LimitExceeded {};
struct Unsupported { String reason; };

struct Builder
{
    Score score;
    std::map<String, size_t> indices;
    int noteCount = 0;

    void add (const String& id, const String& name, const String& hand, bool drums, Note note)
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

String childText (const XmlElement& e, const char* name)
{
    auto* child = e.getChildByName (name);
    return child ? child->getAllSubText().trim() : String();
}
int number (const XmlElement& e, const char* name, int fallback)
{
    const auto text = childText (e, name);
    return text.isEmpty() ? fallback : text.getIntValue();
}

void midiScore (MemoryInputStream& stream, Builder& build, int trackOffset = 0)
{
    MidiFile midi;
    int type = 0;
    if (!midi.readFrom (stream, true, &type) || midi.getTimeFormat() == 0)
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
            MemoryOutputStream bytes;
            if (!single.writeTo (bytes,0)) throw Unsupported { "Could not read a MIDI sequence." };
            MemoryInputStream input (bytes.getData(),bytes.getDataSize(),false);
            Builder pattern;
            midiScore (input, pattern, t);
            if (pattern.noteCount == 0)
            {
                build.score.silentMidiTracks.push_back (t + 1);
                continue;
            }
            const auto offset = build.score.end;
            build.score.lastBarEnd = offset + pattern.score.lastBarEnd;
            for (const auto& [beat,bpm] : pattern.score.tempo) build.score.tempo[offset+beat]=bpm;
            for (const auto& [beat, fifths] : pattern.score.keySignatures) build.score.keySignatures[offset+beat] = fifths;
            for (const auto& bar : pattern.score.bars)
                build.score.bars.push_back ({offset+bar.beat,String ((int)build.score.bars.size()+1)});
            for (const auto& track : pattern.score.tracks)
                for (auto n : track.notes)
                {
                    n.beat += offset;
                    build.add (String(t)+"-"+track.id,track.name,track.hand,track.drums,n);
                }
        }
        return;
    }
    const int ticks = midi.getTimeFormat();
    const double fps = -(ticks >> 8);
    const double ticksPerSecond = (fps == 29 ? 30000.0 / 1001.0 : fps) * (ticks & 255);
    if (ticks < 0 && ticksPerSecond <= 0) throw Unsupported { "Invalid MIDI time division." };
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
    std::map<double, double> meters {{ 0, 4 }};
    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        const int before = build.noteCount;
        const auto* seq = midi.getTrack (t);
        String name;
        for (const auto* e : *seq)
            if (e->message.isTrackNameEvent()) { name = e->message.getTextFromTextMetaEvent(); break; }
        if (name.isEmpty()) name = "Track " + String (trackOffset + t + 1);
        for (const auto* event : *seq)
        {
            const auto& m = event->message;
            const double beat = beatAt (m.getTimeStamp());
            if (m.isKeySignatureMetaEvent() && m.getMetaEventLength() >= 2)
                build.score.keySignatures[beat] = jlimit (-7, 7, m.getKeySignatureNumberOfSharpsOrFlats());
            if (m.isTimeSignatureMetaEvent())
            {
                int n, d;
                m.getTimeSignatureInfo (n, d);
                if (n > 0 && d > 0) meters[beat] = 4.0 * n / d;
            }
            if (!m.isNoteOn() || !event->noteOffObject) continue;
            const int ch = m.getChannel();
            build.add (String (t) + (ch == 10 ? "-drums" : ""), name + (ch == 10 ? " · Drums" : ""),
                       {}, ch == 10, { beat, beatAt (event->noteOffObject->message.getTimeStamp()) - beat,
                                       m.getNoteNumber(), m.getVelocity(), ch, 0 });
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
    int bar = 0;
    for (double beat = 0; beat < build.score.end; )
    {
        if (++bar > maxBars) throw LimitExceeded {};
        build.score.bars.push_back ({ beat, String (bar) });
        auto next = meters.upper_bound (beat);
        const double length = std::prev (next)->second;
        beat = next == meters.end() ? beat + length : std::min (beat + length, next->first);
        build.score.lastBarEnd = beat;
    }
}

String zipText (ZipFile& zip, const String& name)
{
    const auto* entry = zip.getEntry (name);
    if (!entry || entry->uncompressedSize <= 0 || entry->uncompressedSize > maxBytes)
        throw Unsupported { "The compressed score is missing a readable score document." };
    std::unique_ptr<InputStream> stream (zip.createStreamForEntry (*entry));
    MemoryBlock bytes;
    if (!stream || stream->readIntoMemoryBlock (bytes, (ssize_t) entry->uncompressedSize) != entry->uncompressedSize)
        throw Unsupported { "The compressed score is incomplete." };
    return String::createStringFromData (bytes.getData(), (int) bytes.getSize());
}

struct Measure
{
    String label;
    double duration = 0;
    bool repeatStart = false;
    int repeatTimes = 0;
    std::set<int> endings;
    std::vector<std::pair<double, double>> tempo;
    struct Tone { Note note; int staff, voice; bool startTie, stopTie; };
    std::vector<Tone> notes;
};

std::vector<Measure> xmlPart (const XmlElement& part)
{
    std::vector<Measure> measures;
    int divisions = 1, transpose = 0, diatonicShift = 0;
    bool spellTransposed = true;
    double meterLength = 4;
    std::set<int> endings;
    for (auto* measure : part.getChildWithTagNameIterator ("measure"))
    {
        if (measures.size() >= maxBars) throw LimitExceeded {};
        Measure m;
        m.label = measure->getStringAttribute ("number", String ((int) measures.size() + 1));
        double cursor = 0, onset = 0;
        m.endings = endings;
        for (auto* e : measure->getChildIterator())
        {
            if (e->hasTagName ("attributes"))
            {
                divisions = std::max (1, number (*e, "divisions", divisions));
                if (auto* key = e->getChildByName ("transpose"))
                {
                    const int octaves = number (*key, "octave-change", 0);
                    const int chromatic = number (*key, "chromatic", 0);
                    transpose = chromatic + 12 * octaves;
                    spellTransposed = key->getChildByName ("diatonic") != nullptr || chromatic % 12 == 0;
                    diatonicShift = number (*key, "diatonic", 7 * (chromatic / 12)) + 7 * octaves;
                }
                if (auto* time = e->getChildByName ("time"))
                    meterLength = 4.0 * std::max (1, number (*time, "beats", 4))
                                     / std::max (1, number (*time, "beat-type", 4));
            }
            auto* sound = e->hasTagName ("sound") ? e : e->getChildByName ("sound");
            if (sound && sound->getDoubleAttribute ("tempo") > 0)
                m.tempo.emplace_back (std::max (0.0, cursor + (double) number (*e, "offset", 0) / divisions),
                                      sound->getDoubleAttribute ("tempo"));
            if (e->hasTagName ("barline"))
            {
                if (auto* r = e->getChildByName ("repeat"))
                {
                    if (r->getStringAttribute ("direction") == "forward") m.repeatStart = true;
                    else m.repeatTimes = jlimit (2, 32, r->getIntAttribute ("times", 2));
                }
                if (auto* ending = e->getChildByName ("ending"))
                {
                    if (ending->getStringAttribute ("type") == "start")
                    {
                        endings.clear();
                        for (const auto& value : StringArray::fromTokens (ending->getStringAttribute ("number"), ", ", {}))
                            if (value.getIntValue() > 0) endings.insert (value.getIntValue());
                        m.endings = endings;
                    }
                    else endings.clear();
                }
            }
            if (!sound && e->hasTagName ("direction"))
                if (auto* dir = e->getChildByName ("direction-type"))
                    if (auto* met = dir->getChildByName ("metronome"))
                    {
                        const StringArray units {"whole","half","quarter","eighth","16th","32nd"};
                        const int unit = units.indexOf (childText (*met,"beat-unit"));
                        double bpm = childText (*met,"per-minute").getDoubleValue();
                        if (unit >= 0 && bpm > 0)
                        {
                            bpm *= 4.0 / (1 << unit);
                            if (met->getChildByName ("beat-unit-dot")) bpm *= 1.5;
                            m.tempo.emplace_back (cursor,bpm);
                        }
                    }
            const double length = std::max (0.0, (double) number (*e, "duration", 0) / divisions);
            if (e->hasTagName ("backup")) cursor = std::max (0.0, cursor - length);
            if (e->hasTagName ("forward")) cursor += length;
            if (e->hasTagName ("note"))
            {
                const bool chord = e->getChildByName ("chord") != nullptr;
                if (!chord) onset = cursor;
                if (auto* pitch = e->getChildByName ("pitch"); pitch && length > 0)
                {
                    const int degree = String ("CDEFGAB").indexOf (childText (*pitch, "step"));
                    if (degree >= 0 && degree < 7)
                    {
                        constexpr int offsets[] { 0, 2, 4, 5, 7, 9, 11 };
                        Measure::Tone tone {{ onset, length,
                            12 * (number (*pitch, "octave", 4) + 1) + offsets[degree] + transpose + number (*pitch, "alter", 0),
                            90, 1, 0 }, number (*e, "staff", 1), number (*e, "voice", 1), false, false };
                        if (spellTransposed && isPositiveAndBelow (tone.note.pitch, 128))
                        {
                            const int letterIndex = 7 * (number (*pitch, "octave", 4) + 1) + degree + diatonicShift;
                            const int letter = (letterIndex % 7 + 7) % 7;
                            const int octaveBase = (letterIndex - letter) / 7;
                            const int alter = tone.note.pitch - (12 * octaveBase + offsets[letter]);
                            if (std::abs (alter) <= 2)
                                tone.note.spelling = String::charToString ("CDEFGAB"[letter])
                                    + String::repeatedString (String (alter < 0 ? "b" : "#"), std::abs (alter))
                                    + String (octaveBase - 1);
                        }
                        if (auto* notation = e->getChildByName ("notations"))
                            if (auto* technical = notation->getChildByName ("technical"))
                                tone.note.finger = jlimit (0, 5, number (*technical, "fingering", 0));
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
        if (m.duration == 0 || !measure->getBoolAttribute ("implicit"))
            m.duration = std::max (m.duration, meterLength);
        measures.push_back (std::move (m));
    }
    return measures;
}

void xmlScore (const String& contents, Builder& build)
{
    auto doc = parseXML (contents);
    if (doc && doc->hasTagName ("score-timewise"))
    {
        auto converted = std::make_unique<XmlElement> ("score-partwise");
        if (auto* list = doc->getChildByName ("part-list")) converted->addChildElement (new XmlElement (*list));
        if (auto* work = doc->getChildByName ("work")) converted->addChildElement (new XmlElement (*work));
        std::map<String, XmlElement*> parts;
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
    std::map<String, String> names;
    if (auto* list = doc->getChildByName ("part-list"))
        for (auto* sp : list->getChildWithTagNameIterator ("score-part"))
            names[sp->getStringAttribute ("id")] = childText (*sp, "part-name");
    std::vector<int> order;
    std::vector<double> starts;
    for (auto* part : doc->getChildWithTagNameIterator ("part"))
    {
        const auto measures = xmlPart (*part);
        if (measures.empty()) continue;
        const auto id = part->getStringAttribute ("id");
        if (order.empty())
        {
            int repeatFrom = 0, pass = 1;
            double beat = 0;
            for (int i = 0, visited = 0; i < (int) measures.size();)
            {
                if (++visited > maxBars) throw LimitExceeded {};
                const auto& m = measures[(size_t) i];
                if (m.repeatStart) repeatFrom = i;
                if (m.endings.empty() || m.endings.count (pass))
                {
                    starts.push_back (beat);
                    build.score.bars.push_back ({ beat, m.label });
                    order.push_back (i);
                    beat += m.duration;
                }
                if (m.repeatTimes && pass < m.repeatTimes) { ++pass; i = repeatFrom; }
                else
                {
                    ++i;
                    if (m.repeatTimes) repeatFrom = i;
                    if (i < (int) measures.size() && measures[(size_t) i].endings.empty() && i == repeatFrom) pass = 1;
                    if (!m.endings.empty() && i < (int) measures.size() && measures[(size_t) i].endings.empty()) pass = 1;
                }
            }
            build.score.end = beat;
        }
        std::set<int> staves;
        for (const auto& m : measures)
            for (const auto& tone : m.notes) staves.insert (tone.staff);
        std::map<std::tuple<int,int,int>, std::pair<String,size_t>> ties;
        for (size_t j = 0; j < order.size(); ++j)
        {
            if ((size_t) order[j] >= measures.size()) continue;
            const auto& m = measures[(size_t) order[j]];
            for (const auto& [offset,bpm] : m.tempo) build.score.tempo[starts[j] + offset] = bpm;
            for (const auto& tone : m.notes)
            {
                const auto key = std::make_tuple (tone.staff, tone.voice, tone.note.pitch);
                const auto track = id + "-" + String (tone.staff);
                auto note = tone.note;
                note.beat += starts[j];
                if (auto it = ties.find (key); tone.stopTie && it != ties.end())
                {
                    auto& old = build.score.tracks[build.indices.at (track)].notes[it->second.second];
                    if (std::abs (old.beat + old.duration - note.beat) < 0.001)
                    {
                        old.duration += note.duration;
                        if (!tone.startTie) ties.erase (it);
                        continue;
                    }
                }
                if (note.pitch < 0 || note.pitch > 127) continue;
                const String hand = staves.size() > 1 ? (tone.staff == 1 ? "right" : "left") : "";
                build.add (track, names[id].isNotEmpty() ? names[id] : id, hand, false, note);
                if (tone.startTie) ties[key] = {track, build.score.tracks[build.indices.at (track)].notes.size()-1};
                else ties.erase (key);
            }
        }
    }
}
}

Result readScore (const String& name, const MemoryBlock& bytes, Score& destination)
{
    try
    {
        if (!bytes.getSize() || bytes.getSize() > maxBytes) throw LimitExceeded {};
        Builder build;
        MemoryInputStream stream (bytes, false);
        if (name.endsWithIgnoreCase (".mid") || name.endsWithIgnoreCase (".midi")) midiScore (stream, build);
        else if (name.endsWithIgnoreCase (".mxl"))
        {
            ZipFile zip (stream);
            auto container = parseXML (zipText (zip, "META-INF/container.xml"));
            auto* roots = container ? container->getChildByName ("rootfiles") : nullptr;
            auto* root = roots ? roots->getChildByName ("rootfile") : nullptr;
            if (!root) throw Unsupported { "Missing MusicXML rootfile." };
            xmlScore (zipText (zip, root->getStringAttribute ("full-path")), build);
        }
        else if (name.endsWithIgnoreCase (".musicxml") || name.endsWithIgnoreCase (".xml"))
            xmlScore (String::createStringFromData (bytes.getData(), (int) bytes.getSize()), build);
        else throw Unsupported { "Choose a MIDI or MusicXML song." };
        if (!build.noteCount) throw Unsupported { "The score has no playable notes." };
        if (build.score.title.isEmpty()) build.score.title = name.upToLastOccurrenceOf (".", false, false);
        for (auto& track : build.score.tracks)
            std::stable_sort (track.notes.begin(), track.notes.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
        destination = std::move (build.score);
        return Result::ok();
    }
    catch (const Unsupported& error) { return Result::fail (error.reason); }
    catch (const LimitExceeded&) { return Result::fail ("This song exceeds the supported score size."); }
}

String Score::pitchName (int pitch, double beat) const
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
        return String (name) + String (pitch / 12 - 1 + (pc == 11 ? 1 : pc == 0 ? -1 : 0));
    }
    return MidiMessage::getMidiNoteName (pitch, sharp, true, 4);
}

var Score::toVar() const
{
    Array<var> rows, markers, timings;
    for (const auto& t : tracks)
    {
        Array<var> notes;
        for (const auto& n : t.notes)
        {
            Array<var> fields { n.beat, n.duration, n.pitch, n.velocity, n.channel, n.finger };
            fields.add (n.spelling.isNotEmpty() ? n.spelling : pitchName (n.pitch, n.beat));
            notes.add (std::move (fields));
        }
        auto row = std::make_unique<DynamicObject>();
        row->setProperty ("id", t.id); row->setProperty ("name", t.name); row->setProperty ("hand", t.hand);
        row->setProperty ("drums", t.drums); row->setProperty ("notes", notes);
        rows.add (var (row.release()));
    }
    for (const auto& b : bars) markers.add (Array<var>{ b.beat, b.label });
    for (const auto& [beat,bpm] : tempo) timings.add (Array<var>{ beat, bpm });
    auto song = std::make_unique<DynamicObject>();
    song->setProperty ("title", title); song->setProperty ("end", end);
    Array<var> silent;
    for (int number : silentMidiTracks) silent.add (number);
    song->setProperty ("silentMidiTracks", silent);
    song->setProperty ("tracks", rows); song->setProperty ("bars", markers); song->setProperty ("tempo", timings);
    return var (song.release());
}
}
