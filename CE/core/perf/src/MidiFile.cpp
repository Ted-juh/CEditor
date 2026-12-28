// MidiFile.cpp — the Standard MIDI File reader and the timed sequence (cp/MidiFile.h).

#include "cp/MidiFile.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <map>

namespace conspire::perf
{

// -- MidiMessageSequence ---------------------------------------------------------------------------

void MidiMessageSequence::copyFrom (const MidiMessageSequence& other)
{
    list.clear();
    list.reserve (other.list.size());
    std::map<const MidiEventHolder*, MidiEventHolder*> moved;
    for (const auto& holder : other.list)
    {
        list.push_back (std::make_unique<MidiEventHolder> (MidiEventHolder { holder->message, nullptr }));
        moved[holder.get()] = list.back().get();
    }
    for (size_t i = 0; i < list.size(); ++i)
        if (const auto* off = other.list[i]->noteOffObject)
            if (auto found = moved.find (off); found != moved.end())
                list[i]->noteOffObject = found->second;
}

MidiMessageSequence::MidiEventHolder* MidiMessageSequence::addEvent (const MidiMessage& message, double timeAdjustment)
{
    auto holder = std::make_unique<MidiEventHolder> (MidiEventHolder { message, nullptr });
    holder->message.addToTimeStamp (timeAdjustment);
    const auto time = holder->message.getTimeStamp();
    auto at = list.end();
    while (at != list.begin() && (*(at - 1))->message.getTimeStamp() > time)
        --at;
    return list.insert (at, std::move (holder))->get();
}

void MidiMessageSequence::sort()
{
    std::stable_sort (list.begin(), list.end(), [] (const auto& a, const auto& b)
    {
        return a->message.getTimeStamp() < b->message.getTimeStamp();
    });
}

void MidiMessageSequence::updateMatchedPairs()
{
    for (size_t i = 0; i < list.size(); ++i)
    {
        auto& on = *list[i];
        on.noteOffObject = nullptr;
        if (! on.message.isNoteOn()) continue;
        const auto channel = on.message.getChannel();
        const auto note = on.message.getNoteNumber();
        for (size_t j = i + 1; j < list.size(); ++j)
        {
            const auto& m = list[j]->message;
            if (! m.isNoteOnOrOff() || m.getChannel() != channel || m.getNoteNumber() != note) continue;
            if (m.isNoteOff())
            {
                list[i]->noteOffObject = list[j].get();
                break;
            }
            // Struck again while held: release it where it is struck again.
            auto off = std::make_unique<MidiEventHolder> (MidiEventHolder { MidiMessage::noteOff (channel, note).withTimeStamp (m.getTimeStamp()), nullptr });
            auto* released = off.get();
            list.insert (list.begin() + (std::ptrdiff_t) j, std::move (off));
            list[i]->noteOffObject = released;
            break;
        }
    }
}

void MidiMessageSequence::createControllerUpdatesForTime (int channel, double time, std::vector<MidiMessage>& dest) const
{
    std::array<int, 128> controllers;
    controllers.fill (-1);
    int program = -1, pitch = -1;
    for (const auto& holder : list)
    {
        const auto& m = holder->message;
        if (m.getTimeStamp() > time) break;
        if (m.getChannel() != channel) continue;
        if (m.isController()) controllers[(size_t) m.getControllerNumber()] = m.getControllerValue();
        else if (m.isProgramChange()) program = m.getProgramChangeNumber();
        else if (m.isPitchWheel()) pitch = m.getPitchWheelValue();
    }
    for (const int bank : { 0, 32 })
        if (controllers[(size_t) bank] >= 0)
            dest.push_back (MidiMessage::controllerEvent (channel, bank, controllers[(size_t) bank]).withTimeStamp (time));
    if (program >= 0) dest.push_back (MidiMessage::programChange (channel, program).withTimeStamp (time));
    for (int cc = 0; cc < 128; ++cc)
        if (cc != 0 && cc != 32 && controllers[(size_t) cc] >= 0)
            dest.push_back (MidiMessage::controllerEvent (channel, cc, controllers[(size_t) cc]).withTimeStamp (time));
    if (pitch >= 0) dest.push_back (MidiMessage::pitchWheel (channel, pitch).withTimeStamp (time));
}

// -- MidiFile ----------------------------------------------------------------------------------------

namespace
{
struct Reader
{
    const std::uint8_t* data;
    std::size_t size, at = 0;
    bool ok = true;

    bool has (std::size_t n) const noexcept { return ok && at + n <= size; }
    std::uint32_t big (int bytes)
    {
        if (! has ((std::size_t) bytes)) { ok = false; return 0; }
        std::uint32_t v = 0;
        for (int i = 0; i < bytes; ++i) v = (v << 8) | data[at++];
        return v;
    }
    std::uint8_t byte() { if (! has (1)) { ok = false; return 0; } return data[at++]; }
    std::uint32_t variableLength()
    {
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i)
        {
            const auto b = byte();
            v = (v << 7) | (b & 0x7f);
            if ((b & 0x80) == 0) return v;
        }
        return v;
    }
};

MidiMessageSequence readTrack (const std::uint8_t* data, std::size_t size, bool createMatchingNoteOffs)
{
    MidiMessageSequence track;
    Reader in { data, size };
    double tick = 0;
    int running = 0;
    while (in.has (1))
    {
        tick += in.variableLength();
        if (! in.ok) break;
        auto status = (int) in.byte();
        if (status < 0x80)
        {
            if (running == 0) break;   // data with no status before it: the rest is unreadable
            --in.at;                   // running status: this byte is the first data byte
            status = running;
        }
        if (status == 0xff)
        {
            const auto type = in.byte();
            const auto length = in.variableLength();
            if (! in.has (length)) break;
            std::vector<std::uint8_t> raw { 0xff, type };
            auto n = length;
            std::uint8_t groups[5];
            int count = 0;
            do { groups[count++] = (std::uint8_t) (n & 0x7f); n >>= 7; } while (n != 0 && count < 5);
            while (count > 1) raw.push_back ((std::uint8_t) (groups[--count] | 0x80));
            raw.push_back (groups[0]);
            raw.insert (raw.end(), in.data + in.at, in.data + in.at + length);
            in.at += length;
            track.addEvent (MidiMessage (raw.data(), (int) raw.size(), tick));
            continue;
        }
        if (status == 0xf0 || status == 0xf7)
        {
            const auto length = in.variableLength();
            if (! in.has (length)) break;
            std::vector<std::uint8_t> raw;
            if (status == 0xf0) raw.push_back (0xf0);
            raw.insert (raw.end(), in.data + in.at, in.data + in.at + length);
            in.at += length;
            if (! raw.empty()) track.addEvent (MidiMessage (raw.data(), (int) raw.size(), tick));
            running = 0;
            continue;
        }
        if (status >= 0xf0) { running = 0; continue; }   // a stray system byte: nothing follows it here
        running = status;
        const auto kind = status & 0xf0;
        const int dataBytes = kind == 0xc0 || kind == 0xd0 ? 1 : 2;
        std::uint8_t raw[3] { (std::uint8_t) status, 0, 0 };
        for (int i = 0; i < dataBytes; ++i) raw[1 + i] = (std::uint8_t) (in.byte() & 0x7f);
        if (! in.ok) break;
        track.addEvent (MidiMessage (raw, 1 + dataBytes, tick));
    }
    track.updateMatchedPairs();
    if (createMatchingNoteOffs)
    {
        const auto end = track.getEndTime();
        std::vector<MidiMessageSequence::MidiEventHolder*> open;
        for (auto* holder : track)
            if (holder->message.isNoteOn() && holder->noteOffObject == nullptr) open.push_back (holder);
        for (auto* holder : open)
            holder->noteOffObject = track.addEvent (MidiMessage::noteOff (holder->message.getChannel(), holder->message.getNoteNumber()).withTimeStamp (end));
    }
    return track;
}
}

bool MidiFile::readFrom (const std::uint8_t* data, std::size_t size, bool createMatchingNoteOffs, int* fileType)
{
    tracks.clear();
    Reader in { data, size };
    // A RIFF-wrapped file (RMID) carries the standard file in its "data" chunk.
    if (size >= 20 && std::equal (data, data + 4, "RIFF") && std::equal (data + 8, data + 12, "RMID"))
        for (std::size_t at = 12; at + 8 <= size;)
        {
            const auto length = (std::size_t) (data[at + 4] | (data[at + 5] << 8) | (data[at + 6] << 16) | ((std::uint32_t) data[at + 7] << 24));
            if (std::equal (data + at, data + at + 4, "data")) { in = Reader { data + at + 8, std::min (length, size - at - 8) }; break; }
            at += 8 + length + (length & 1);
        }
    if (! in.has (14) || ! std::equal (in.data, in.data + 4, "MThd")) return false;
    in.at = 4;
    const auto headerLength = in.big (4);
    if (headerLength < 6) return false;
    const auto type = (int) in.big (2);
    const auto count = (int) in.big (2);
    timeFormat = (int) (std::int16_t) in.big (2);
    in.at = 8 + headerLength;
    if (fileType != nullptr) *fileType = type;
    while (in.has (8) && (int) tracks.size() < count)
    {
        const bool isTrack = std::equal (in.data + in.at, in.data + in.at + 4, "MTrk");
        in.at += 4;
        const auto length = (std::size_t) in.big (4);
        const auto available = std::min (length, in.size - in.at);
        if (isTrack) tracks.push_back (readTrack (in.data + in.at, available, createMatchingNoteOffs));
        in.at += available;
    }
    return true;
}

bool MidiFile::readFromFile (const std::filesystem::path& file, bool createMatchingNoteOffs, int* fileType)
{
    std::ifstream stream (file, std::ios::binary);
    if (! stream) return false;
    std::vector<std::uint8_t> bytes ((std::istreambuf_iterator<char> (stream)), std::istreambuf_iterator<char>());
    return readFrom (bytes, createMatchingNoteOffs, fileType);
}

double MidiFile::getLastTimestamp() const noexcept
{
    double last = 0;
    for (const auto& track : tracks) last = std::max (last, track.getEndTime());
    return last;
}

void MidiFile::findAllTempoEvents (MidiMessageSequence& tempoChanges) const
{
    for (const auto& track : tracks)
        for (const auto* holder : track)
            if (holder->message.isTempoMetaEvent()) tempoChanges.addEvent (holder->message);
}

void MidiFile::convertTimestampTicksToSeconds()
{
    MidiMessageSequence tempos;
    findAllTempoEvents (tempos);
    if (timeFormat == 0) return;
    const auto toSeconds = [&] (double tick)
    {
        if (timeFormat < 0)
        {
            const int fps = -(timeFormat >> 8);
            const double rate = (fps == 29 ? 30000.0 / 1001.0 : (double) fps) * (timeFormat & 0xff);
            return rate > 0 ? tick / rate : 0.0;
        }
        const double perQuarter = (double) timeFormat;
        double seconds = 0, from = 0, secondsPerQuarter = 0.5;
        for (const auto* holder : tempos)
        {
            const auto at = holder->message.getTimeStamp();
            if (at >= tick) break;
            seconds += (at - from) / perQuarter * secondsPerQuarter;
            from = at;
            secondsPerQuarter = holder->message.getTempoSecondsPerQuarterNote();
        }
        return seconds + (tick - from) / perQuarter * secondsPerQuarter;
    };
    for (auto& track : tracks)
        for (auto* holder : track)
            holder->message.setTimeStamp (toSeconds (holder->message.getTimeStamp()));
}

} // namespace conspire::perf
