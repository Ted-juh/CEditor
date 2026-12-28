// Ctrl49RackDisplay — Hostage rack display payloads for the CTRL49.
//
// The proven multiknob Lua page takes two calls: set_labels ([titleLen][title][8x[len][label]],
// ASCII) and set_values ([activeSlot][v0..v7]). For the RACK surface the
// value truth lives in the parameter model, not the reducer — so this builds both payloads
// from the host's slot views: labels from display names, knob positions from the bindings'
// 0..1 positions, switches marking unresolved slots so a broken binding is visible on the
// hardware instead of a knob that silently does nothing.
//
// Pure std, no I/O, no framework — same tier as the protocol library, testable everywhere. The
// diffing lives here too: a display update is worth sending only when the payload actually
// changed, and "did it change" is a byte compare the caller shouldn't reinvent.

#pragma once

#include "Ctrl49Protocol.h"
#include "SurfaceBrowse.h"

#include <array>
#include <string>
#include <vector>

namespace conspire::ctrl49
{

struct RackSlotView
{
    std::string label;        // display name; shown under the knob, ASCII-sanitized, capped
    int position = 0;         // 0..127 knob position (the binding's mapped position)
    bool assigned = false;
    bool resolved = false;
    std::string valueText;    // the plug-in's own formatted value ("2.40 kHz"); empty: none
};

using RackSlotViews = std::array<RackSlotView, 8>;

/** The most of a value's text a knob shows: "-12.0 dB", "2.40 kHz", "Sawtooth" fit; more would
    run over the ring. */
inline constexpr std::size_t kMaxValueCharacters = 12;

/** set_labels payload: [titleLen][title][ 8x [labelLen][label] ]. Non-ASCII bytes become
    '?', every string caps at kMaxLabelCharacters, an unassigned slot shows an empty label. */
Bytes buildRackLabelPayload (const std::string& title, const RackSlotViews& slots);

/** The 22-byte set_values state in the reducer's documented shape:
    [page][activeSlot][padBank][lastPad][lastVelocity][division][values x8][switches x8].
    Values come from the slot positions; the switch flags light unresolved-but-assigned
    slots. The pad/velocity/division bytes are zeroed — the rack page does not use them. */
Bytes buildRackStatePayload (int activeSlot, const RackSlotViews& slots);

/** A control page's set_values: the nine bytes above, and then what the page shows besides
    the knobs, which Hostage_MultiKnob.lua reads when the payload is longer than twelve bytes:

      [9] 0, a control page   [10] 0  [11] 4  (the performance page's beat bytes, unused here)
      [12] this page's number, 1-based   [13] how many control pages there are
      then 8 x [length][text]: each slot's value as the plug-in writes it, ASCII ('?' for any
      other byte), at most kMaxValueCharacters, empty for a slot with nothing assigned.

    The longest is 14 + 8 x 13 = 118 bytes. A page that does not know the extension reads the
    first nine bytes as before. */
Bytes buildRackStatePayload (int activeSlot, const RackSlotViews& slots, int pageNumber, int pageCount);

/** The library browser as this page's eight slots (Sound Browser Stage F).

    Browsing needs NO NEW WIRE FORMAT and no new page on the device, which is why it is here
    rather than in a file of its own: a row of results is eight labels and eight knob positions,
    which is exactly what the multiknob page already draws. The row under the cursor takes a
    full knob and the rest take none, so the highlight is visible in the graphic the page is
    built around rather than fought against; a result that cannot be loaded comes back
    unresolved, which this page already marks.

    Labels carry the NAME only. `detail` ("STAGE KEYS", "HW · JUNO-106") belongs to a screen
    with room for it — truncating "Wool Pad · STAGE KEYS" into twelve characters produces
    "Wool Pad · S." which is worse than "Wool Pad", and a name you can read is the whole
    point of browsing without looking at the computer. */
RackSlotViews browseSlotViews (const std::vector<surface::BrowseEntry>& rows,
                               int cursorRowInWindow, int columns);

/** The most of the browser's current sound the bottom strip shows: "Wool Pad - STAGE KEYS". */
inline constexpr std::size_t kMaxBrowseLineCharacters = 48;

/** The browse page's set_values. The nine bytes give the cursor row the full ring and the rest
    none, as before, but a ring's NUMBER meant nothing there: the keyboard drew "127" under the
    cursor and "0" under every other sound. So the browser says it is the browser, and the page
    draws no numbers:

      [9] 7, the browser   [10] 0  [11] 4   [12] 0  [13] 0  (no page number)
      8 x [0]: no value texts
      [length][text]: the current sound, name and detail, for the bottom strip, ASCII ('?' for
      any other byte), at most kMaxBrowseLineCharacters.

    A page that does not know kind 7 reads the nine bytes and draws what it always drew. */
Bytes buildBrowseStatePayload (int cursorRow, const RackSlotViews& slots, const std::string& current);

/** The current sound as the strip writes it: its name, and its detail after " - " when it has
    one, the computer's " · " made " - " as in the title. */
std::string browseLineForDisplay (const surface::BrowseEntry& entry);

/** The browser's title as the screen can draw it. surface::browseTitle separates its parts with
    " · " for the computer's screen; the label payload turns each byte of that UTF-8 dot into '?',
    so the keyboard read "SOUNDS ?? Pad ?? 5/40". The HoSTage screen preview showed it before
    anyone had to look at the hardware. */
std::string browseTitleForDisplay (const std::string& title);

} // namespace conspire::ctrl49
