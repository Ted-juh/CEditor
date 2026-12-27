#include "PracticeScore.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace conspire::practice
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
            }
            const auto offset = build.score.end;
            build.score.lastBarEnd = offset + pattern.score.lastBarEnd;
            for (const auto& [beat,bpm] : pattern.score.tempo) build.score.tempo[offset+beat]=bpm;
            for (const auto& [beat, fifths] : pattern.score.keySignatures) build.score.keySignatures[offset+beat] = fifths;
            if (pattern.score.bars.size() > maxBars - build.score.bars.size()) throw LimitExceeded {};
            for (const auto& bar : pattern.score.bars)
                build.score.bars.push_back ({offset+bar.beat,String ((int)build.score.bars.size()+1), bar.countBeats, bar.beatUnit});
            for (const auto& track : pattern.score.tracks)
                for (auto n : track.notes)
                {
                    n.beat += offset;
                    build.add (String(t)+"-"+track.id,track.name,track.hand,track.drums,n);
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
                if (n > 0 && d > 0) meters[beat] = {n, 4.0 / d};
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
    build.score.end = std::max (build.score.end, beatAt (midi.getLastTimestamp()));
    int bar = 0;
    for (double beat = 0; beat < build.score.end; )
    {
        if (++bar > maxBars) throw LimitExceeded {};
        auto next = meters.upper_bound (beat);
        const auto [beats, unit] = std::prev (next)->second;
        build.score.bars.push_back ({ beat, String (bar), beats, unit });
        const double length = beats * unit;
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
    double duration = 0, beatUnit = 1;
    int countBeats = 4;
    bool repeatStart = false;
    int repeatTimes = 0;
    std::set<int> endings;
    std::vector<std::pair<double, double>> tempo;
    struct Tone { Note note; int staff; String voice; bool startTie, stopTie, unpitched; };
    std::vector<Tone> notes;
};

struct Instrument
{
    int channel = 1, drumPitch = -1;
};
std::vector<Measure> xmlPart (const XmlElement& part, const XmlElement* definition)
{
    Instrument defaultInstrument;
    std::map<String, Instrument> instruments;
    if (definition)
        for (auto* midi : definition->getChildWithTagNameIterator ("midi-instrument"))
        {
            Instrument instrument { jlimit (1, 16, number (*midi, "midi-channel", 1)),
                                    jlimit (0, 128, number (*midi, "midi-unpitched", 0)) - 1 };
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
        m.label = measure->getStringAttribute ("number", String ((int) measures.size() + 1));
        double cursor = 0, onset = 0;
        m.endings = endings;
        for (auto* e : measure->getChildIterator())
        {
            if (e->hasTagName ("attributes"))
            {
                if (auto* d = e->getChildByName ("divisions"))
                {
                    divisions = d->getAllSubText().getDoubleValue();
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
                            for (const auto& term : StringArray::fromTokens (component->getAllSubText(), "+", {}))
                                beats += jlimit (0, 1024, term.getIntValue());
                        }
                        else if (component->hasTagName ("beat-type"))
                        {
                            const int denominator = component->getAllSubText().getIntValue();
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
            const double offset = childText (*e, "offset").getDoubleValue() / divisions;
            if (hasPlaybackTempo)
            {
                const double playbackOffset = sound->getChildByName ("offset")
                    ? childText (*sound, "offset").getDoubleValue() / divisions : offset;
                m.tempo.emplace_back (std::max (0.0, cursor + playbackOffset), playbackTempo);
            }
            if (e->hasTagName ("barline"))
            {
                if (auto* r = e->getChildByName ("repeat"))
                {
                    if (r->getStringAttribute ("direction") == "forward") m.repeatStart = true;
                    else if (r->getStringAttribute ("direction") == "backward") m.repeatTimes = jlimit (1, 32, r->getIntAttribute ("times", 2));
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
            if (!hasPlaybackTempo && e->hasTagName ("direction"))
                for (auto* dir : e->getChildWithTagNameIterator ("direction-type"))
                    if (auto* met = dir->getChildByName ("metronome"))
                    {
                        const StringArray units {"maxima","long","breve","whole","half","quarter","eighth","16th","32nd","64th","128th","256th","512th","1024th"};
                        const int unit = units.indexOf (childText (*met,"beat-unit"));
                        double bpm = childText (*met,"per-minute").getDoubleValue();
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
            const double length = std::max (0.0, childText (*e, "duration").getDoubleValue() / divisions);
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
                const auto voice = e->getChildByName ("voice") ? childText (*e, "voice") : String ("1");
                const int velocity = jlimit (1, 127, roundToInt (0.9 * jlimit (0.0, 200.0, e->getDoubleAttribute ("dynamics", 100))));
                if (e->getChildByName ("unpitched") && instrument.drumPitch >= 0 && length > 0 && !e->getChildByName ("cue"))
                    m.notes.push_back ({{ onset, length, instrument.drumPitch, velocity, instrument.channel, 0 },
                                        staff, voice, false, false, true });
                if (auto* pitch = e->getChildByName ("pitch"); pitch && length > 0 && !e->getChildByName ("cue"))
                {
                    const auto letterName = childText (*pitch, "step");
                    const int degree = letterName.length() == 1 ? String ("CDEFGAB").indexOf (letterName) : -1;
                    if (degree >= 0 && degree < 7)
                    {
                        constexpr int offsets[] { 0, 2, 4, 5, 7, 9, 11 };
                        Measure::Tone tone {{ onset, length,
                            12 * (number (*pitch, "octave", 4) + 1) + offsets[degree] + transpose + number (*pitch, "alter", 0),
                            velocity, instrument.channel, 0 }, staff, voice, false, false, false };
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
        m.beatUnit = meterUnit;
        m.countBeats = roundToInt (jlimit (1.0, 1024.0, meterLength / meterUnit));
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
        if (auto* title = doc->getChildByName ("movement-title")) converted->addChildElement (new XmlElement (*title));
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
    if (build.score.title.isEmpty()) build.score.title = childText (*doc, "movement-title");
    std::map<String, const XmlElement*> definitions;
    if (auto* list = doc->getChildByName ("part-list"))
        for (auto* sp : list->getChildWithTagNameIterator ("score-part"))
            definitions[sp->getStringAttribute ("id")] = sp;
    std::vector<int> order;
    std::vector<double> starts;
    for (auto* part : doc->getChildWithTagNameIterator ("part"))
    {
        const auto id = part->getStringAttribute ("id");
        const auto* definition = definitions[id];
        const auto name = definition ? childText (*definition, "part-name") : String();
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
        std::map<std::tuple<String,String,int,int>, std::pair<String,size_t>> ties;
        for (size_t j = 0; j < order.size(); ++j)
        {
            if ((size_t) order[j] >= measures.size()) continue;
            const auto& m = measures[(size_t) order[j]];
            for (const auto& [offset,bpm] : m.tempo) build.score.tempo[starts[j] + offset] = bpm;
            for (const auto& tone : m.notes)
            {
                const auto track = id + "-" + String (tone.staff) + (tone.unpitched ? "-drums" : "");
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
                const String hand = staves.size() > 1 ? (tone.staff == 1 ? "right" : "left") : "";
                build.add (track, (name.isNotEmpty() ? name : id) + (tone.unpitched ? " · Drums" : ""), hand, tone.unpitched, note);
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
