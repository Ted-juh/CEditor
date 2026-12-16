# HoSTage: a control page's own screen

Mockups: [hostage-screen-layout-mockups.html](hostage-screen-layout-mockups.html).

## The problem

Every control page a user makes is drawn on the CTRL49 by one template: a title and eight knobs.
A page that puts an envelope on four faders shows nothing of it, and a page with three parameters
shows five empty knobs. The stage pages look designed because each was written by hand. A user
chooses what is on a page and has no say in how it looks.

[screen-builder-design.md](screen-builder-design.md) decided on templates and assignments, not
freeform design, and that still holds for whole screens with behaviour of their own. This is
smaller: where the controls a page already has are drawn, and as what.

## What it is

A control page may carry a **screen layout**: up to 24 widgets on the 480 x 272 screen. A page
without one is the eight knobs, exactly as before.

| Widget | Shows | Smallest |
| --- | --- | --- |
| `dial` | a control as a knob, in the keyboard theme's own knob, with its name and value | 64 x 80 |
| `bar` | a control as a fader: upright when taller than wide, flat otherwise | 8 x 8 |
| `value` | a control's value as large text, its name under it when there is room | 24 x 16 |
| `label` | words; with none of its own, the page's name | 8 x 12 |
| `envelope` | four controls as one attack, decay, sustain and release | 64 x 40 |
| `pad` | a pad or a button as a tile, lit while it is latched or held | 24 x 20 |
| `meter` | the level of the master or of a part, left and right | 8 x 8 |
| `divider` | a line along its longer side | 4 x 4 |

A widget is the **face of a hardware control** (`control: { kind, index }`: encoder 3, fader 2), not
of a parameter. What the control does stays where it is, in the page's slots, so there is one model
and two views of it: assign a parameter to encoder 3 and the dial for encoder 3 shows it. A widget
on a control with nothing assigned is drawn unlit, as an empty knob is.

Three kinds are not the face of one control. An envelope has four (`controls`: attack, decay,
sustain, release, each a control or none) and is drawn once any of them is assigned. A meter has a
source (`source: { kind: 'master' }`, or `{ kind: 'part', index }` for the rack's nth part) and reads
the peaks the METERS page reads; a part the rack has not got is drawn empty. A divider has nothing.

Positions and sizes snap to 4 pixels and stay on the screen. Colours and the knob come from the
CTRL49 theme, as on every other page; a dial is drawn at the size the theme's strip has (64 pixels
for Classic, 44 for the picture themes, 80 for Neon Glass) and is centred in its box, since the
keyboard draws pre-made images and cannot scale them.

## How it travels

No new call and no second page program. The layout rides on the two calls the control page already
gets, after what is there today, so a keyboard page that does not know it reads the same bytes as
before:

- `set_labels` … `[76][1][count]` then `count` x `[kind][x/4][y/4][w/4][h/4][len][label]`
- `set_values` … `[2][count]` then `count` x `[flags][position 0-127][len][text]`

Kinds: 1 dial, 2 bar, 3 value, 4 label, 5 envelope, 6 pad, 7 meter, 8 divider. An envelope's text
is four bytes, its stages' positions; a pad's position is 127 while it is on; a meter's position is
its left level and its text one byte, the right (both `metersLevelByte`). Flags: 1 the control turned last, 2 assigned, 4 assigned and
unresolved. A `set_labels` without the mark ends the layout. The labels payload is held under 800
bytes; widgets that do not fit are left off the end. The bytes are built twice, in
`CE/src/ControlSurface/Ctrl49ScreenLayout.h` for the keyboard and in
`CE/web/src/CE_Application/screen/screenLayout.js` for the preview, and one vector in both test
suites holds them equal. `tools/ctrl49/Hostage_MultiKnob.lua` (`draw_layout`) draws it.

The layout is saved with the page (`screenLayout`) and set by the `setScreenLayout` command, which
is the editor's: a player shows a layout and cannot change one.

## Three steps

1. **The model, the drawing and the preview** (done). Dial, bar, value, label. The only way in from
   the app is **Lay out screen** on the CTRL49 screen card, which makes a layout from what the page
   has assigned: a dial an encoder, a bar a fader. **Standard screen** takes it away.
2. **The editor** (done). A **Screen** tab in the Controller, beside Overview, Encoders, Pads and
   Faders (`sections/ScreenLayoutEditor.svelte`). The canvas runs the keyboard's own page program on
   the layout as it is dragged, so what is placed is what the keyboard draws; the boxes over it are
   handles. Widgets come from a strip (click, or drag onto the screen), move and size on the 4 pixel
   grid, and are pulled onto each other's edges and centres with the line shown (Alt places freely).
   Arrows move the selected widget, Shift and an arrow size it, Delete removes it. Selecting a
   widget selects its control, so the Assignment panel is the widget's; a parameter dropped on a
   widget is assigned to its control, and one dropped on an empty place makes a dial there on a
   control with nothing assigned. Under the screen: which control the widget shows, as what, and
   under what name. Five starting points. The rules are in `screen/screenLayout.js`, tested without
   a browser; `browser-checks/screenLayoutEditor.mjs` drives the tab.
3. **More to draw** (done). An envelope from four controls, pad tiles, meters and dividers, from
   the same strip. An envelope takes the faders whose parameters are named for its stages, else
   encoders named so (`envelopeControlsByName`: one envelope's set, "Amp attack" with "Amp decay",
   and a set no other envelope shows first; a stage nothing is named for is left empty), and with
   no names four free faders, else four encoders, as does the starting point; a
   parameter dropped on it goes to the stage that quarter of it is; its inspector has a control for
   each stage. A meter's inspector chooses the master or a part. While a page with a meter shows,
   the host keeps the rack's peaks for it as it does for the METERS page. In the editor a meter
   shows a sample level, since nothing is playing there. A sixth starting point: four dials and an
   envelope.

4. **Page switches** (done). The eight small buttons above the pads (`button-division-N` in the
   CTRL49's surface profile, kind `switch`, S1-S8) are controls of the page, as its pads are: each
   has a sequence or a parameter of its own, per page. The usual sequence is one **Show page** step,
   which the Controller's switch inspector ("Short press goes to") and the page map write. A short
   press runs it when the button is let go (`Ctrl49SurfaceBroker`, `pressSurfaceControl`), so a
   long press still steps the pad's layer, and Time Division + button still picks a division. A
   button the page gives nothing does only those two, as before. `copySwitchesToAllPages` puts one
   page's eight on every other page.

   On the screen a **page strip** (kind name `strip`) is a run of switches, S1-S8 or a half: it is
   never sent as itself but as a pad tile a switch side by side across its box (`stripTiles`, the
   same rule in both builds), named for what a short press does (the page's name, or a deleted
   page's by the name the step kept, unresolved) and lit on the page it goes to (`switchFace`). The
   keyboard page needs nothing new. A seventh starting point: four dials and a page strip.

   The **page map** (`sections/PageMap.svelte`, rules in `screen/pageMap.js`) is in Manage pages:
   a box a page and an arrow a switch that goes to a page. Dragging between two pages gives the
   first one's next free switch to the second; an arrow's label clears it; a page with no arrow out
   is outlined. A switch more than half the pages share (and at least three) is one badge on the
   page it goes to instead of an arrow from each (`sharedSwitches`); "Every arrow" draws them all.

   Found by building eight pages every way the Screen tab offers: a widget added by a click used
   to land on top of others when the screen was full, at its top-left corner, and a page strip
   always went to the foot whatever was there. Now a click places a widget only where nothing is,
   at its smallest if its usual size does not fit, and otherwise says there is no room.

## Not known yet

- What a real CTRL49 makes of 24 widgets a frame. The draw is rectangles, text and one image a
  dial, which is what the standard page does eight times over; it has not been timed on hardware.
- Dials at other sizes need a strip rendered per size, on save or shipped.
- The switches' lights on a real keyboard. They are sent as 04/05 levels on ids 19-26
  (`Ctrl49SurfaceBroker::paintSwitches`: full for the page showing, low for another action, dark
  for none), which the firmware's LED table has as a row of eight; no keyboard has shown them yet,
  and the low level may need tuning.
- A meter on a real keyboard: the levels travel with every redraw, ten a second, and that has only
  been run against the host's tests and the preview, where there is no audio.
