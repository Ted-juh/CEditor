// Ctrl49EffectPage — the CTRL49's own page for each of HoSTage's own effects (BuiltInEffects.h).
//
// A plug-in's effect gets the general EFFECT page: its parameters a group at a time, by name. These
// four are ours, so each has a page made for it: a picture of what it does, its switches on the
// pads and its settings on the knobs, in an order that suits it. draw_effect in
// Hostage_MultiKnob.lua draws all four from the same few shapes; the picture is worked out here.
//
// CE/web/src/CE_Application/screen/ctrl49EffectPage.js is the same page for the screen preview
// (/ctrl49.html): change both.

#pragma once

#include "BuiltInEffects.h"
#include "Ctrl49Protocol.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace conspire::ctrl49
{

/** A knob or a pad: the setting it moves and what the screen calls it. */
struct EffectControl
{
    std::string id;             // "" a knob with nothing on it, "@mix" the insert's own Mix
    std::string label;
};

/** The pages of one effect. Pad 1 is always the effect's own on and off; `pads` are the next ones,
    each a setting that is on or off. */
struct EffectPages
{
    std::string title;
    std::vector<std::vector<EffectControl>> knobs;      // eight on each page
    std::vector<EffectControl> pads;
};

/** `settingOf` answers with a setting as it is now. */
using EffectSettings = std::function<std::optional<host::builtin::SettingView> (const std::string& id)>;

/** nullptr for anything that is not one of HoSTage's own effects. The delay's first knob depends on
    whether it follows the tempo: a note then, a time otherwise. */
std::optional<EffectPages> effectPages (const std::string& ceId, const EffectSettings& settingOf);

struct EffectPageState
{
    int page = 0;
    float mix = 1.0f;
    bool on = true;
    double tempo = 120.0;
    std::string right;          // the title bar's right-hand side
    bool following = false;     // the page follows what is selected in the app: pad 7 stops that
};

/** set_effect:

      [len][title] 8 x [len]["name|value"]          as set_labels has them
      8 x [0..127]                                  where each knob stands
      [len][right-hand title] [on]
      [n] n x [len][name][on]                       the pads
      [n] n x [y][len][text]                        lines across, with what they stand for
      [n] n x [x][len][text]                        lines down
      [x]                                           the compressor's threshold; 255 for none
      [n] n x [y]                                   the curve, evenly spaced from left to right
      [n] n x [x][y]                                the EQ's bands
      [n] n x [x][top][bottom]                      the delay's echoes
      [from][end][end of the highs]                 the reverb's tail; 0 0 0 for none

    Places in the picture run 0 to 250, from the left and from the bottom. The longest, the EQ's,
    is about 330 bytes. */
Bytes buildEffectPayload (const std::string& ceId, const EffectPages& pages, const EffectPageState& state,
                          const EffectSettings& settingOf);

} // namespace conspire::ctrl49
