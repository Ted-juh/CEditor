// Ctrl49ScreenLayout — a control page's screen layout, and the bytes the keyboard draws it from.
//
// A control page used to have one look: a title and eight knobs. A layout says where the page's
// dials, bars, values, pads, envelopes, meters, labels and lines sit on the 480 x 272 screen instead. A widget is the face of one
// hardware control of the page (encoder 3, fader 2) and shows whatever is assigned there, so
// assigning is what it was; a label has no control, and one with no text shows the page's name.
//
// Nothing new travels to the keyboard on its own. What stays put rides on set_labels, after its
// eight labels, and is sent when the labels change; what moves rides on a control page's
// set_values, after its eight value texts:
//
//   set_labels  ... [76][1][count]  count x [kind][x/4][y/4][w/4][h/4][length][label]
//   set_values  ... [2][count]      count x [flags][position][length][text]
//
// Kinds: 1 dial, 2 bar, 3 value, 4 label, 5 envelope (its text is its four stages' positions),
// 6 pad (position 127 while it is on), 7 meter (position its left level, its text one byte, the
// right), 8 divider. Flags: 1 the control turned last, 2 assigned, 4 assigned
// and unresolved. A page strip (WidgetKind::strip) is never sent as itself: it is the switches
// above the pads, each sent as a pad's tile side by side across its box (stripTiles), named for
// what a short press of it does and lit on the page it goes to. A page that knows neither extension reads the bytes before them and draws the
// standard page; Hostage_MultiKnob.lua (draw_layout) draws this one.
//
// Pure std, no I/O, header-only. The web builds the same bytes (screen/screenLayout.js), so the
// preview draws what the keyboard is sent; Ctrl49RackDisplayTests.cpp and
// CE/web/test/ctrl49ScreenLayout.test.js pin one vector between them.

#pragma once

#include "Ctrl49Protocol.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace conspire::ctrl49
{

/** The screen is kScreenWidth x kScreenHeight (Ctrl49Protocol.h). Positions and sizes are whole
    multiples of this, so each fits one byte. */
inline constexpr int kScreenUnit = 4;
inline constexpr std::size_t kMaxLayoutWidgets = 24;
inline constexpr std::size_t kMaxWidgetLabel = 16;
inline constexpr std::size_t kMaxWidgetText = 12;
inline constexpr std::uint8_t kLayoutMark = 76;        // 'L', then the version
inline constexpr std::uint8_t kLayoutVersion = 1;
inline constexpr std::uint8_t kLayoutValuesMark = 2;
/** The most a set_labels payload may be with a layout in it: under the frame's 819 raw bytes. */
inline constexpr std::size_t kMaxLayoutLabelPayload = 800;

enum class WidgetKind { dial = 1, bar = 2, value = 3, label = 4, envelope = 5, pad = 6, meter = 7, divider = 8,
                        strip = 9 /* kept, never sent: drawn as pad tiles */ };

/** The switches above the pads, numbered as the pads are (1..8), and the room between two tiles
    of a page strip. */
inline constexpr int kSwitchCount = 8;
inline constexpr int kStripGap = 4;

/** A meter's part is the rack's nth, and a rack is not longer than this. */
inline constexpr int kMaxMeterPart = 64;

/** A control a widget can be the face of: "encoder", "fader", "pad", "button" or "switch" and its index. */
struct LayoutControl
{
    std::string kind;
    int index = -1;
    bool empty() const { return kind.empty(); }
};

inline LayoutControl sanitizedControl (const std::string& kind, int index)
{
    const bool known = kind == "encoder" || kind == "fader" || kind == "pad" || kind == "button" || kind == "switch";
    return known && index >= 0 && index < 128 ? LayoutControl { kind, index } : LayoutControl {};
}

/** One widget as the page keeps it. `controlKind` is "encoder", "fader", "pad" or "button", empty
    for none; `text` is its own label, empty to show the control's (a label: the page's name). */
struct LayoutWidget
{
    WidgetKind kind = WidgetKind::dial;
    int x = 0, y = 0, w = 0, h = 0;
    std::string controlKind;
    int controlIndex = -1;
    std::string text;
    /** An envelope's attack, decay, sustain and release, each a control or empty. */
    std::array<LayoutControl, 4> stages;
    /** A meter's source: the master, or the rack's nth part (0-based) when this is not negative. */
    int meterPart = -1;
    /** A page strip's switches: `stripCount` of them from `stripFirst` (1..8). */
    int stripFirst = 1, stripCount = kSwitchCount;
};

/** A page strip's run of switches, made one there is: from 1..8, at least one, not past S8. */
inline void setStripRun (LayoutWidget& widget, int first, int count)
{
    widget.stripFirst = std::clamp (first, 1, kSwitchCount);
    widget.stripCount = std::clamp (count, 1, kSwitchCount - widget.stripFirst + 1);
}

/** One tile of a page strip: where it is drawn, and the switch (1..8) it is the face of. */
struct StripTile { int x = 0, y = 0, w = 0, h = 0, index = 1; };

/** The tiles a page strip is drawn as: side by side across it, on the grid, the room left over
    shared out at both ends. screenLayout.js (stripTiles) has the same rule. */
inline std::vector<StripTile> stripTiles (const LayoutWidget& widget)
{
    const int count = std::clamp (widget.stripCount, 1, kSwitchCount);
    const int w = std::max (kScreenUnit, (int) std::floor (((widget.w + kStripGap) / (double) count - kStripGap) / kScreenUnit) * kScreenUnit);
    const int offset = std::max (0, (int) std::floor ((widget.w - (count * w + (count - 1) * kStripGap)) / 2.0 / kScreenUnit) * kScreenUnit);
    std::vector<StripTile> out;
    for (int i = 0; i < count; ++i)
        out.push_back ({ widget.x + offset + i * (w + kStripGap), widget.y, w, widget.h, widget.stripFirst + i });
    return out;
}

inline const char* widgetKindName (WidgetKind kind)
{
    switch (kind)
    {
        case WidgetKind::dial:  return "dial";
        case WidgetKind::bar:   return "bar";
        case WidgetKind::value: return "value";
        case WidgetKind::label: return "label";
        case WidgetKind::envelope: return "envelope";
        case WidgetKind::pad:   return "pad";
        case WidgetKind::meter: return "meter";
        case WidgetKind::divider: return "divider";
        case WidgetKind::strip: return "strip";
    }
    return "";
}

/** False for a name that is no widget. */
inline bool widgetKindFromName (const std::string& name, WidgetKind& kind)
{
    for (const auto k : { WidgetKind::dial, WidgetKind::bar, WidgetKind::value, WidgetKind::label,
                          WidgetKind::envelope, WidgetKind::pad, WidgetKind::meter, WidgetKind::divider, WidgetKind::strip })
        if (name == widgetKindName (k)) { kind = k; return true; }
    return false;
}

/** Puts a widget on the grid, inside the screen, at least as large as its kind can be drawn (a
    dial's ring and its name; the others, enough to see), with a control only where its kind has
    one. Geometry arrives as the numbers a document held, so it is given as doubles; the text is
    the caller's to cut to kMaxWidgetLabel characters (the bytes are capped as they are sent). */
inline LayoutWidget sanitizedWidget (WidgetKind kind, double x, double y, double w, double h,
                                     const std::string& controlKind, int controlIndex, const std::string& text)
{
    const auto snap = [] (double v) { return (int) std::floor (v / kScreenUnit + 0.5) * kScreenUnit; };
    int minW = 8, minH = 8;
    switch (kind)
    {
        case WidgetKind::dial:     minW = 64; minH = 80; break;
        case WidgetKind::value:    minW = 24; minH = 16; break;
        case WidgetKind::label:    minW = 8;  minH = 12; break;
        case WidgetKind::envelope: minW = 64; minH = 40; break;
        case WidgetKind::pad:      minW = 24; minH = 20; break;
        case WidgetKind::divider:  minW = 4;  minH = 4;  break;
        case WidgetKind::strip:    minW = 64; minH = 20; break;
        case WidgetKind::bar:
        case WidgetKind::meter:    break;
    }

    LayoutWidget out;
    out.kind = kind;
    out.w = std::clamp (snap (std::isfinite (w) ? w : 0.0), minW, kScreenWidth);
    out.h = std::clamp (snap (std::isfinite (h) ? h : 0.0), minH, kScreenHeight);
    out.x = std::clamp (snap (std::isfinite (x) ? x : 0.0), 0, kScreenWidth - out.w);
    out.y = std::clamp (snap (std::isfinite (y) ? y : 0.0), 0, kScreenHeight - out.h);
    // One control is the face of a dial, a bar, a value and a pad; an envelope has its four
    // stages, a meter its source, and a label and a divider nothing (the caller sets those).
    const bool oneControl = kind == WidgetKind::dial || kind == WidgetKind::bar || kind == WidgetKind::value || kind == WidgetKind::pad;
    if (const auto control = sanitizedControl (controlKind, controlIndex); oneControl && ! control.empty())
    {
        out.controlKind = control.kind;
        out.controlIndex = control.index;
    }
    out.text = text;
    return out;
}

/** What one widget shows now: its place, and its control's label, position and text. */
/** A control's name in the room its widget has: about six pixels a letter, sixteen at most. A
    name too long loses its leading words first ("ADSR attack" on a narrow bar is "attack": the
    group a parameter is in says least), and is then cut. screenLayout.js has the same rule. */
inline std::string fitWidgetLabel (const std::string& name, int width)
{
    const auto room = (size_t) std::clamp (width / 6, 1, (int) kMaxWidgetLabel);
    std::vector<std::string> words;
    std::string word;
    for (const char c : name)
    {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
        {
            if (! word.empty()) words.push_back (word);
            word.clear();
        }
        else
            word += c;
    }
    if (! word.empty()) words.push_back (word);

    const auto joined = [&words] (size_t from)
    {
        std::string out;
        for (auto i = from; i < words.size(); ++i)
            out += (i > from ? " " : "") + words[i];
        return out;
    };
    size_t first = 0;
    while (first + 1 < words.size() && joined (first).size() > room)
        ++first;
    return joined (first).substr (0, room);
}

struct LayoutWidgetView
{
    WidgetKind kind = WidgetKind::dial;
    int x = 0, y = 0, w = 0, h = 0;
    std::string label;
    int flags = 0;            // 1 turned last, 2 assigned, 4 assigned and unresolved
    int position = 0;         // 0..127
    std::string valueText;
};

namespace layoutDetail
{
    inline void appendString (Bytes& out, const std::string& s, std::size_t cap)
    {
        const auto n = std::min (cap, s.size());
        out.push_back (static_cast<std::uint8_t> (n));
        for (std::size_t i = 0; i < n; ++i)
            out.push_back (static_cast<unsigned char> (s[i]) < 0x80 ? static_cast<std::uint8_t> (s[i]) : std::uint8_t { '?' });
    }
}

/** The layout's fixed half, added to a set_labels payload. Widgets go in while the payload stays
    within kMaxLayoutLabelPayload; returns how many did, which the values must then match. */
inline std::size_t appendLayoutLabels (Bytes& out, const std::vector<LayoutWidgetView>& views)
{
    std::size_t length = out.size() + 3, count = 0;
    for (const auto& view : views)
    {
        if (count == kMaxLayoutWidgets) break;
        const auto next = 6 + std::min (kMaxWidgetLabel, view.label.size());
        if (length + next > kMaxLayoutLabelPayload) break;
        length += next;
        ++count;
    }
    out.push_back (kLayoutMark);
    out.push_back (kLayoutVersion);
    out.push_back (static_cast<std::uint8_t> (count));
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& view = views[i];
        out.push_back (static_cast<std::uint8_t> (view.kind));
        for (const auto v : { view.x, view.y, view.w, view.h })
            out.push_back (static_cast<std::uint8_t> (std::clamp (v / kScreenUnit, 0, 127)));
        layoutDetail::appendString (out, view.label, kMaxWidgetLabel);
    }
    return count;
}

/** The layout's moving half, added to a control page's set_values: the first `count` views. */
inline void appendLayoutValues (Bytes& out, const std::vector<LayoutWidgetView>& views, std::size_t count)
{
    count = std::min ({ count, views.size(), kMaxLayoutWidgets });
    out.push_back (kLayoutValuesMark);
    out.push_back (static_cast<std::uint8_t> (count));
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& view = views[i];
        out.push_back (static_cast<std::uint8_t> (view.flags & 7));
        out.push_back (static_cast<std::uint8_t> (std::clamp (view.position, 0, 127)));
        layoutDetail::appendString (out, view.valueText, kMaxWidgetText);
    }
}

} // namespace conspire::ctrl49
