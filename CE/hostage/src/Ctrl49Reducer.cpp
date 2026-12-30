#include "Ctrl49Reducer.h"

#include <algorithm>

namespace conspire::ctrl49
{

namespace
{
    Ctrl49Action makeAction (std::string text, bool render)
    {
        Ctrl49Action action;
        action.text   = std::move (text);
        action.render = render;
        return action;
    }
} // namespace

Ctrl49Reducer::Ctrl49Reducer()
    : pages_ ((std::size_t) kDefaultPageCount)
{
}

void Ctrl49Reducer::setPageCount (int count)
{
    pageCount_ = count < 1 ? 1 : count;
    if (pages_.size() < (std::size_t) pageCount_)
        pages_.resize ((std::size_t) pageCount_);
    if (page_ >= pageCount_)
        page_ = pageCount_ - 1;
}

bool Ctrl49Reducer::setPage (int page)
{
    const auto next = std::clamp (page, 0, pageCount_ - 1);
    if (next == page_)
        return false;
    page_ = next;
    activeSlot_ = 0;
    return true;
}

int Ctrl49Reducer::clamp (int value)
{
    return value < 0 ? 0 : (value > 127 ? 127 : value);
}

int Ctrl49Reducer::delta (int value)
{
    // Proven relative encoding: 0x01 clockwise +1, 0x7F counter-clockwise -1. It is a seven-bit
    // two's complement number, so a fast turn back sends 0x7E for -2, 0x7D for -3: read as they
    // stand, those threw the value up by 126 in the middle of a turn down.
    return value < 64 ? value : value - 128;
}

std::optional<Ctrl49Action> Ctrl49Reducer::process (const std::uint8_t* data, std::size_t size)
{
    if (data == nullptr || size < 3)
        return std::nullopt;

    const int status = data[0] & 0xF0;
    const int data1  = data[1];
    const int data2  = data[2];

    // Poly pressure from a held pad is very dense; the strike/release CC remains the
    // state-changing event. SysEx replies (keepalive, 02/3D acks) never reach here as
    // 3-byte messages, but the status filter drops them regardless.
    if (status == 0xA0)
        return std::nullopt;
    if (status != 0xB0)
        return std::nullopt;

    if (data1 >= 1 && data1 <= 8)  // pad strike/release
    {
        lastPad_      = data1;
        lastVelocity_ = data2;
        Ctrl49Action action = makeAction (
            "Pad " + std::to_string (data1) + " / Bank " + std::string (1, static_cast<char> ('A' + padBank_))
                + (data2 == 0 ? " released" : " velocity " + std::to_string (data2)),
            true);
        action.padChanged = true;
        action.pad        = data1;
        action.velocity   = data2;
        action.shiftHeld  = shiftDown_;
        return action;
    }

    if (data1 >= 11 && data1 <= 18)  // encoder turn
    {
        const int slot = data1 - 11;
        activeSlot_ = slot;
        current().values[(std::size_t) slot] = clamp (current().values[(std::size_t) slot] + delta (data2));
        Ctrl49Action action = makeAction ("Encoder " + std::to_string (slot + 1) + " = "
                                              + std::to_string (current().values[(std::size_t) slot]),
                                          true);
        action.encoderMoved = true;
        action.encoderSlot  = slot;
        action.encoderDelta = delta (data2);
        return action;
    }

    if (data1 >= 19 && data1 <= 26)  // the eight small buttons (or Time Division choice while held)
    {
        const int slot = data1 - 19;
        if (data2 != 127)
        {
            // The release changes nothing here; it is reported so the host can time the press.
            Ctrl49Action action = makeAction ("Switch " + std::to_string (slot + 1) + " released", false);
            action.switchChanged = true;
            action.switchSlot    = slot;
            action.switchDown    = false;
            return action;
        }
        activeSlot_ = slot;
        if (timeDivisionDown_)
        {
            division_ = slot + 1;
            return makeAction ("Time Division " + std::to_string (division_) + " selected", true);
        }
        current().switches[(std::size_t) slot] = ! current().switches[(std::size_t) slot];
        Ctrl49Action action = makeAction ("Switch " + std::to_string (slot + 1)
                                              + (current().switches[(std::size_t) slot] ? " ON" : " OFF"),
                                          true);
        action.switchChanged = true;
        action.switchSlot    = slot;
        action.switchDown    = true;
        return action;
    }

    if (data1 == 34)  // data dial adjusts the active slot
    {
        current().values[(std::size_t) activeSlot_] = clamp (current().values[(std::size_t) activeSlot_] + delta (data2));
        Ctrl49Action action = makeAction ("Data Dial / slot " + std::to_string (activeSlot_ + 1) + " = "
                                              + std::to_string (current().values[(std::size_t) activeSlot_]),
                                          true);
        action.encoderMoved = true;
        action.encoderSlot  = activeSlot_;
        action.encoderDelta = delta (data2);
        return action;
    }

    if (data1 >= 35 && data1 <= 38 && data2 == 127)  // Main/Browser/Control/Multi -> pages 1..4
    {
        const int requested = data1 - 35;
        if (requested >= pageCount_)
            return std::nullopt;  // no such page in this host
        page_ = requested;
        Ctrl49Action action = makeAction ("Mode button selected page " + std::to_string (page_ + 1), true);
        action.pageChanged = true;
        return action;
    }

    if ((data1 == 39 || data1 == 40) && data2 == 127 && shiftDown_)  // Shift + Page: the setlist
    {
        Ctrl49Action action = makeAction (data1 == 39 ? "Shift + Page Left: previous song"
                                                      : "Shift + Page Right: next song",
                                          false);
        action.setlistStep = data1 == 39 ? -1 : 1;
        return action;
    }

    if (data1 == 39 && data2 == 127)  // Page Left
    {
        page_ = (page_ + pageCount_ - 1) % pageCount_;
        Ctrl49Action action = makeAction ("Page Left -> page " + std::to_string (page_ + 1), true);
        action.pageChanged = true;
        return action;
    }

    if (data1 == 40 && data2 == 127)  // Page Right
    {
        page_ = (page_ + 1) % pageCount_;
        Ctrl49Action action = makeAction ("Page Right -> page " + std::to_string (page_ + 1), true);
        action.pageChanged = true;
        return action;
    }

    if (data1 >= 42 && data1 <= 45 && data2 == 127 && shiftDown_)  // Shift + Pad Bank A..D
    {
        padBank_ = data1 - 42;
        Ctrl49Action action = makeAction (
            "Pad Bank " + std::string (1, static_cast<char> ('A' + padBank_)) + " selected", true);
        action.bankChanged = true;
        action.bank        = padBank_;
        return action;
    }

    if (data1 == 57)  // Time Division held-state
    {
        timeDivisionDown_ = data2 == 127;
        return makeAction (timeDivisionDown_ ? "Time Division held; press an encoder switch"
                                             : "Time Division released",
                           false);
    }

    if (data1 == 58)  // Shift held-state
    {
        shiftDown_ = data2 == 127;
        return makeAction (shiftDown_ ? "Shift held; press Pad Bank A/B/C/D"
                                      : "Shift released",
                           false);
    }

    return std::nullopt;
}

Bytes Ctrl49Reducer::displayArguments() const
{
    Bytes result (22);
    result[0] = static_cast<std::uint8_t> (page_);
    result[1] = static_cast<std::uint8_t> (activeSlot_);
    result[2] = static_cast<std::uint8_t> (padBank_);
    result[3] = static_cast<std::uint8_t> (lastPad_);
    result[4] = static_cast<std::uint8_t> (lastVelocity_);
    result[5] = static_cast<std::uint8_t> (division_);
    for (int slot = 0; slot < kSlotCount; ++slot)
    {
        result[6 + static_cast<std::size_t> (slot)]  = static_cast<std::uint8_t> (current().values[(std::size_t) slot]);
        result[14 + static_cast<std::size_t> (slot)] = current().switches[(std::size_t) slot] ? 1 : 0;
    }
    return result;
}

} // namespace conspire::ctrl49
