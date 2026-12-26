# CEditor Manual

CEditor builds the control panel for a piece of hardware. You draw the knobs, sliders and buttons,
tell each one which setting of your synth it changes, try it out, and export the result as a
plugin you can open in your DAW next to the track it controls.

This manual explains the program in two parts. **Part 1** walks through CEditor in the order you
will use it: finding your way around, building a panel, connecting it to a synth, testing it,
saving it and exporting it. **Part 2** is the reference: every menu, every tool in the dock, every
component and every keyboard shortcut.

CEditor is still being built. This manual describes the program as it is today, and where
something is unfinished or does not work yet, it says so in a note marked **Not finished yet**.
Scripting has its own manual: see the [scripting manual](scripting-manual.md).

## Contents

**Part 1: Using CEditor**

1. [What CEditor does](#1-what-ceditor-does)
2. [The window](#2-the-window)
3. [Building a panel](#3-building-a-panel)
4. [Making it look right](#4-making-it-look-right)
5. [Connecting to your synth](#5-connecting-to-your-synth)
6. [Describing a synth: device profiles](#6-describing-a-synth-device-profiles)
7. [Testing your panel](#7-testing-your-panel)
8. [States and animations](#8-states-and-animations)
9. [Scripts](#9-scripts)
10. [Custom components](#10-custom-components)
11. [Saving and sharing](#11-saving-and-sharing)
12. [Exporting a plugin](#12-exporting-a-plugin)
13. [HoSTage, the instrument host](#13-hostage-the-instrument-host)
14. [Settings](#14-settings)
15. [Known limits](#15-known-limits)

**Part 2: Reference**

- [Menus](#menus)
- [The dock tools](#the-dock-tools)
- [Components](#components)
- [Keyboard shortcuts and mouse](#keyboard-shortcuts-and-mouse)

---

# Part 1: Using CEditor

## 1. What CEditor does

A few words come up again and again in this manual:

- A **panel** is what you build: one screen of controls for one synth (or a few). It is saved as a
  `.cepanel` file.
- A **control** — also called a **component** — is one thing on the panel: a knob, a slider, a
  button, a label, a keyboard. Part 2 lists all of them.
- A **device profile** describes a synth: its parameters, the MIDI messages that change them, and
  how it sends and receives whole sounds. You choose one, import one or make one in the Device
  Profile Designer.
- A **binding** connects a control to a parameter, so that moving the control sends the right MIDI
  message to the synth, and a change on the synth moves the control.
- **Preview** is the mode in which you use the panel as the finished product, instead of editing it.
- **Exporting** turns the panel into a plugin (VST3, and optionally CLAP and LV2) for your DAW.

The usual way through is: create a panel, put controls on it, make it look the way you want, bind
the controls to your synth, preview it to check that it works, save it, and export it. You can
design and save a panel without any hardware connected; you only need the synth to test the MIDI.

If you would rather follow along step by step for a first panel, read
[Your first working panel](editor-getting-started.md) first, then come back here.

## 2. The window

The CEditor window has these parts:

- **The menu bar** along the top: File, Edit, View, Insert, Build, Window and Help, then the tabs
  (below). The [Menus](#menus) reference lists every item.
- **The icon rail** down the left edge. Its buttons insert new controls, switch **Preview** on and
  off (F5), and show or hide the dock, the component tree and the properties panel.
- **The context bar** across the top of the canvas. It shows the name and type of the selected
  control, quick settings for it (text, fill, border, position and size, effects, icon), the state
  your changes go to (**State**), and two buttons: **Device**, what the control is bound to, and
  **Scripts**, how many scripts it has. It is one row; on a narrow window it wraps onto a second or
  third, and only the open section keeps its name — the others show their icon, and their name when
  you point at them. The panel stays where it is when the bar gets taller: the canvas takes the room
  from the space above the panel, or scrolls by it when the panel is bigger than the canvas.
- **The tabs**, in the menu bar's row after **Help**. Every open document has a tab: panels,
  device profiles, custom components, script workspaces, the Settings page and the HoSTage host.
  **+ New** and **Open** at the right end of the row start or open documents.
- **The canvas** in the middle, where you build the panel. Rulers run along the top and left edge.
- **The component tree** to the right of the canvas: every control on the panel as a list, with
  buttons to hide and lock controls.
- **The properties panel** on the far right: every setting of the selected control, or of the
  panel itself when nothing is selected.
- **The dock** under the canvas: a strip of tools such as Colors, Text, Effects, Layers, Align,
  Device and MIDI. It is hidden when you first start CEditor; press **Ctrl+J** or **Dock** in the
  icon rail to show it. [The dock tools](#the-dock-tools) in Part 2 describes each one.
- **The status bar** along the bottom: messages, the MIDI output in use, the size and position of
  the selection, the panel size, grid and snap, ruler and guide toggles, and the zoom.

You can drag the borders between the canvas, the tree, the properties panel and the dock to resize
them. CEditor remembers the sizes, and which parts were showing, for next time. The properties
panel opens 600 pixels wide and goes down to 420, which on a laptop screen gives the canvas about a
third more room; narrower than about 525, its tabs put two fields in a row instead of four, so
every value stays readable. **Ctrl+\\** (**Window → Canvas Only**) hides the tree, the properties
panel and the dock at once, and pressed again brings back the ones it hid. In a window narrower
than 920 pixels the tree, the dock and the properties panel are hidden to make room for the canvas.

### Documents and workspaces

Each kind of document opens in its own tab. A panel tab shows the canvas with everything around
it. Device profiles, custom components, script workspaces, the CTRL49 screen builder and HoSTage
each take over the whole window while their tab is in front: the context bar, tree, dock and
properties panel step aside (the custom component workspace keeps the properties panel).

Click a tab to switch to it, or use **Ctrl+Tab**, **Ctrl+Shift+Tab** and **Ctrl+1** to **Ctrl+9**.
Drag tabs to reorder them. Close one with its **×**, a middle click or **Ctrl+W**; if it has unsaved
changes you are asked first. Right-click a tab for **Close Others**, **Close to the Right**, **Copy
Path** and **Reveal in File Browser**. A blue dot on a tab means it has unsaved changes.

One split view exists: a panel and a device profile side by side. With a panel in front, press the
small **Side** button on a device profile's tab. **Swap** and the orientation button on the tab bar
rearrange the two; closing the device profile tab ends the split.

With nothing open, the canvas offers buttons to start: **New Panel**, **Open Panel**, **New Custom
Component**, **New Device Profile**, **New Script Workspace**, **New Screen (CTRL49)** and **Import
Device Profile**.

**New Screen (CTRL49)** (also **File → New CTRL49 Screen**) opens the Screen Builder, an early
prototype for putting knob pages for a hardware synth on the screen of an M-Audio CTRL49 keyboard.
**Save** (Ctrl+S) and **Save As…** write the screen as a `.assignment.json` file, which is also the file
CEditor's CTRL49 bridge loads; **File → Open CTRL49 Screen...** opens one again. It cannot send pages to
the keyboard itself. To put your own pages on a CTRL49, use the control pages in HoSTage
([chapter 13](#13-hostage-the-instrument-host)).

### The dock

The dock holds tools you use while you work: the colour picker, the text and effects editors,
layers, alignment, the device parameter browser, the MIDI monitor and more. Click a tab along its
top to switch tools. To use two at once — Text beside Effects, say — **Alt+click** or right-click a
second tab, or press the split button at the end of the tab strip. Colors, Gradient, Notepad,
Viewer and Preview can only be shown on their own.

The dock also opens by itself when it is needed: clicking a colour swatch anywhere opens it on
**Colors**, and clicking **MIDI out** in the status bar opens it on **Ports**.

### Help

**Help → Documentation** opens the manuals inside CEditor as a tab beside your panels, with a
search box (**Ctrl+F**). A link in a manual jumps to the section it names; **Back** (or
**Alt+Left**) returns to where you clicked it. **Own window** moves the manual into a window of its
own, which you can move, resize or put on a second screen; **Back to the editor** in that window
puts it in a tab again. CEditor remembers which of the two you used last. **F1** shows every
keyboard shortcut. When you hover over a setting in the properties panel, the **Info** bar at its
bottom explains what the setting does.

**Help → Tutorials** takes you through a task in the editor itself. **Your first button** makes a
toggle button on a new panel, names it, gives it a colour and a second colour for when it is on,
binds it to CC 64, tries it in Preview, shows it in the MIDI monitor, saves the panel and ends on the
Export tab. A ring marks the next thing to click and a box beside it says what to do; each step moves
on once you have done it. Where a step asks for one click, clicks elsewhere are ignored, so you
cannot lose your place; **Esc** still closes a menu. **Back** returns to the step before, **Skip**
goes on without doing a step, and **×** leaves the tutorial. What you made stays. The first time
CEditor starts, it offers this tutorial once.

**Connect your synth** takes a knob to your synth: it has you choose the synth's ports in **Ports**,
its profile with the profile button in the dock's **Device** tool, a parameter from that tool's list
for the knob, and **Dry Run** off on the knob's **Device** tab; then you turn the knob in Preview, and
it ends on **Sync**, which reads the synth's sound into the panel. Have the synth connected and
switched on first. A step whose choice is already right can be skipped.

**A device profile from a manual** makes a new profile in Interrogator (device profiles) and reads it
from the synth's manual in **From the manual**: open the manual (a PDF, a scan or photographs), find
its MIDI chart and check the rows, start the profile from them, add the manual's message format where
it explains one, then check it on the synth in **Capture** with **Ask the synth**, and **Save to
engine**. Everything read from a manual stays unconfirmed until the synth confirms it.

**Your first script** attaches a script to a knob: it opens the Script Editor with **Scripts** in the bar
above the canvas, adds a **Runtime** script, attaches it to the knob, has you add a `log` line to its
handler (shown in the box to copy), enable scripts, turn the knob in Preview, and read the line in
**Test / Trace**.

**A tour of the dock** opens each of the dock's tools in turn, in five stages (how things look,
laying out the panel, special controls, MIDI and the synth, and checking your work), and says what
the open one is for. You can try each tool before you click **Next**; the rest of the window waits.

## 3. Building a panel

### Starting a panel

Choose **File → New Panel** (Ctrl+N). The **New Panel** dialog asks for:

- **Name** — leave it empty for "Untitled Panel".
- **Start from** — **Blank**, or one of three starting layouts: **Synth basics** (filter and envelope
  knobs, volume sliders and an Init Patch button), **Performance pads** (drum pads, transport and two
  macro knobs) or **Mixer strip** (four channels with a gain knob over a fader).
- **Size** — a ready size (**Default** 600 × 400, **Wide editor**, **Mixer strip**, **Control bar**,
  **Large**) or your own width and height in pixels.

Press **Create Panel**. You can change the size later on the panel's **Core** tab.

There are other ways to start. **File → New Panel from Device Profile** makes a panel with one
control for every parameter of a synth, already bound. **New Panel from Vector Artwork...** and **New
Panel from Photoshop Artwork...** build a panel from a drawing (see
[Importing artwork](#importing-artwork)).

### The panel's own settings

Click an empty part of the canvas (or press Esc) so that nothing is selected. The properties panel
then shows the panel itself, on four tabs:

- **Core** — the name and other details, **Locked** (to stop accidental editing), the **Width** and
  **Height**, and under **Constraints** whether the plugin window can be resized and which key is the
  **Panic key**.
- **Background** — the panel's **Control set** (see [Control sets](#control-sets)) and its background:
  a solid colour, a gradient, an image and a texture, each of which can be switched on and off.
- **Grid** — whether the grid shows, whether controls snap to it, its size, style and colour.
- **Export** — how the plugin is built (see [chapter 12](#12-exporting-a-plugin)).

### Adding controls

The icon rail on the left has a button for each group of components: **Layout & Display**, **Buttons
& Choices**, **Values & Sliders**, **Modulation & Routing** and **Music & Performance**. Point at one
and its list opens. Then either:

- **click** a component to place it in the middle of the view, or
- **drag** it onto the canvas to place it exactly where you drop it.

The **+** button at the top of the rail searches every component by name, and lists the ones you used
recently. The **Insert** menu offers the same components. [Components](#components) in Part 2 says what
each one is for.

A new control is selected straight away, ready to be set up. If one container is selected when you
click a component, the new control goes inside it. (Dragging from the rail always places the control
on the panel itself, even over a container; drag it into the container afterwards.)

### Selecting

- **Click** a control to select it.
- **Ctrl+click** adds a control to the selection, or takes it out again. (Shift+click does the same.)
- **Drag** across an empty part of the canvas to select everything the rectangle touches; hold **Shift**
  to add to the selection.
- **Ctrl+A** selects everything. **Esc** clears the selection.
- **Tab** and **Shift+Tab** move the selection to the next or previous control.

When several controls are selected, the one you clicked last is the **key object**: its handles are
orange, the properties panel shows its settings, and alignment can line the others up with it.

The component tree on the right is often the easiest way to select a control that is hidden under
others. Click a row to select it; **Ctrl+click** adds; **Shift+click** selects a range.

The arrow in front of a group opens or shuts it. To fold many at once, use the **Levels** buttons
at the top of the tree: **1** shows only the top rows, the last number opens everything, and the
ones between show that many levels with everything below them shut. **Alt+click** an arrow to open
or shut that group and every group inside it; **Expand All Inside** and **Collapse All Inside** on
the tree's right-click menu do the same for every selected group.

### Moving, resizing and turning

- **Drag** a control to move it. Hold **Shift** to keep to a straight line, **Alt** to leave a copy
  behind, and **Ctrl** to stop it snapping to things. **Esc** while dragging puts it back.
- The **arrow keys** move the selection by 1 pixel; **Shift+arrow** by 10 pixels (or by the grid size,
  if that is larger).
- Drag one of the eight **handles** to resize. **Shift** keeps the proportions; **Alt** resizes around the
  centre.
- To turn a control, drag just **outside a corner**. **Shift** turns it in steps of 15°.
- For exact numbers, use the **Box** section of the context bar (X, Y, W, H) or the **Transform** tab
  of the properties panel, which also has the rotation and the opacity.
- **Double-click** a control with text to type the text straight onto the canvas. **Enter** finishes,
  **Esc** cancels.
- Hold **Alt** and point at another control to see the distance to it.

While you drag, controls snap to the grid (when **Snap** is on), to the edges and centres of other
controls, to the panel's edges and centre, and to guides.

### Guides, rulers, grid and zoom

Drag from a **ruler** onto the canvas to make a **guide**: a line that controls snap to. Drag it to
move it; right-click it to remove it. Guides are saved with the panel. The buttons in the status bar
show or hide the rulers, the guides and the distance labels.

**View → Grid** shows the grid and **View → Snap to Grid** makes controls snap to it; the panel's
**Grid** tab sets its size and look. The grid is an aid to editing: it is drawn on the canvas only,
never in Preview, on Diversion's stage or in an exported plug-in.

Zoom with **Ctrl++** and **Ctrl+-**, or **Ctrl+scroll wheel** to zoom where the pointer is. **Ctrl+0**
fits the whole panel in the window. The scroll wheel scrolls; **Shift+wheel** scrolls sideways. Hold
**Space** and drag, or drag with the middle mouse button, to move around.

The zoom keys zoom the canvas wherever you are, even while typing in a field, and Forger's
surface while it is open. **Ctrl+scroll wheel** zooms only the canvas, the Viewer and
Forger (components), whichever is under the pointer, also over a component in the designer's Preview,
where a plain scroll drives it; anywhere else it does nothing. The size of the whole window's contents, menus and panels included, is
**Settings → General → Interface Size**, and the canvas's zoom works on top of it.

### Copying, duplicating and deleting

**Ctrl+C**, **Ctrl+X** and **Ctrl+V** copy, cut and paste within CEditor (not to other programs).
**Ctrl+Shift+V** pastes in exactly the same place; right-click → **Paste Here** pastes where you
clicked. **Ctrl+D** duplicates the selection, a little offset. **Delete** removes it.

**Copy Style** (Ctrl+Alt+C) and **Paste Style** (Ctrl+Alt+V) copy the look of one control — its
background, border, text styling, icon and effects — onto others, without changing what they do.

### A knob's name, value and range

A knob or a slider draws no text of its own. Its name, its value and the ends of its range are
Labels of their own beside it, so every text setting applies to them and they go wherever you put
them. A knob you insert comes without any; add the ones you want.

Select the knob and open its **Labels** tab. It lists the Labels attached to the knob, each with
what it reads and a **Select** button, and adds one with **+ Name**, **+ Value**, **+ Min**, **+ Max**
or **+ Unit** (and **+ Start** and **+ End** for a range): the name above the knob, the value below
it, min and max beside the ends of the arc or under the ends of the track, each as wide as its
words. The control set letters it as it letters that part of a knob.

On any Label's **Text** tab, **Shows** chooses what it reads: its own text, or the value, name, min,
max, unit, start or end of a control. On the canvas it reads the control as it is set up; in
Preview, the player and the plug-in it follows the live value, printed as the control prints it (a
frequency, a note name, a plus sign). **Attached to** names the control the Label belongs to;
**Detach** sets it free, and it goes on showing that control.

An attached Label moves with its control however the control is moved (a drag, the arrow keys, the
X and Y fields, Align, a script), is copied with it by Copy and Paste, Duplicate and Alt+drag and
attached to the copy, goes into a container with it, and is deleted with it. Moved on its own, it
stays where you put it. **Alt+click** selects a control together with its Labels, and the component
tree lists them under it. Selected with the knob for **Create Component from Selection**, they come
in too, the value as a layer that follows the knob's value.

The labels that ride a knob's or slider's handles as they move are still its own: **Handle Labels**
on its Labels tab. On a knob, **Sits** puts the value's label **At the tip** of its pointer, riding
it round, or **In the cap**, still, in the middle of the dial; there a line or bar pointer becomes a
tick at the rim, so the number is not struck through. On a vertical slider the label starts just past
its cap, or past its scale where the ticks and their numbers reach further, and reads away from it.
A slider's or a knob's value label is drawn in its set's **Fader and knob readout** colour, which reads
on the set's panel (Settings → Control Sets, among the controls' colours). A knob's label that sits in
the cap is lettered to read on the knob instead. A colour you give the label yourself is kept.

A meter works the same way. It draws no reading and no caption of its own; the **Labels** section
at the top of its **Meter** tab adds **+ Value** (the reading, printed with the meter's precision,
prefix and suffix), **+ Name**, **+ Min**, **+ Max**, **+ Unit** and **+ Caption** (your own words).
Its scale numbers, and a legend its design prints in its window, stay part of the meter.

A key or switch your set draws as a device (a key in a housing, a lever, a rocker) prints its
caption beside or under itself, in the set's lettering. Make the caption a Label of its own with
**+ Text** in the **Labels** section at the top of its **Button** tab: the Label shows the button's
own text, so a script or a state that changes the text changes the Label, and every text setting
applies to it. A button whose text a Label shows prints none itself, so the device takes its whole
box. A flat button keeps the text printed on its face, where it lights up and moves with the key;
**+ Text** works there too, if you would rather have the words beside it. Sets drawn as
illustrations (Iris, Satellite and the classic forms) print their captions as part of the drawing.

### A menu on a control

Any control can have a menu of its own, and so can the panel. Select the control, open its
**Core** tab and scroll to **Menu** and **Menu rows**; for the panel's own menu, click the empty
canvas and look in the panel's **Core** tab.

**Opens** says how the menu is reached:

- **off**: the control has no menu. This is how every control starts.
- **right-click**: a context menu. It opens where you right-click the control in Preview and in
  the exported plugin.
- **click**: the control is a menu button. A click drops the menu under it, and a second click
  closes it. Put several menu buttons side by side and they work as a menu bar: with one open,
  pointing at the next opens that one. **Insert > Buttons & Choices > Menu Button** adds a button
  set up this way, with two rows to start from.
- **press**: a menu button whose menu drops as the button goes down. Keep it down, move to a row
  and let go to pick it in one movement; let go on the button and the menu stays open, as with
  **click**.
- **hover**: a menu button whose menu drops when the pointer rests on it, and closes a moment
  after the pointer has left both the button and the menu.

A menu works from the keyboard as well. On a menu button, Enter, Space or the Down arrow opens the
menu with its first row lit; the arrows move, Enter picks and Escape closes, and at the top of the
menu Left and Right go to the next menu button on the same line. The menu key, or Shift+F10, opens
a control's context menu.

**Title** puts a heading above the rows, **Width** sets how wide the menu is (0 fits the longest
row), **Row height** makes the rows compact for a small panel or roomy for a touch screen, **Accent**
is the colour of the lit row and of a tick (empty keeps the menu's own blue), and
**Reset row** adds a first row, *Reset to default*, that puts the control back to its default
value.

**Add row** adds a row and **Add separator** a dividing line. Each row has a label, an id, an
optional hint shown at the right, an optional shortcut, an optional icon from your icon library,
and what picking it does:

| Action | What picking the row does |
|---|---|
| **Nothing** | Nothing by itself. A script hears `onMenuPick` and decides. |
| **Set value** | Sets a control to the value you type. Leave the value empty for its default. |
| **Toggle value** | Switches a control between its two values, or between the ends of its range. |
| **Cycle value** | Moves a control to its next value, and from the last back to the first. |
| **Choose value** | Opens a submenu of the control's own value rows, with the current one ticked. |
| **MIDI learn** | Waits for the next controller you move on your MIDI gear, and from then on that controller moves the control. The row is ticked and names the controller; pick it again to let the controller go. |
| **Run action** | Runs an action a script defined with `defineAction()`. |

The control a row changes is the one whose menu it is, unless you name another in the row. A row
that sets a value is ticked while the control holds that value. To make a submenu, choose a row in
another row's **Under** list; a menu goes three levels deep at most. A submenu opens beside its row,
to the right or else the left; in a panel with room for neither it opens under the row or above
it, never over the rows that led to it. A label too long for its menu is cut with an ellipsis, and
travels to its end and back while its row is lit. **Enabled** off greys a row,
**Danger** draws it as a warning, and the arrows move a row up and down the list.

**Shortcut** gives a row a key of its own, written as a key and its modifiers joined by +, such
as `Alt+N` or `F2`. Pressing it while the panel has the keyboard does what picking the row does,
without opening the menu, and a script hears the same `onMenuPick`. The row shows the key at its
right unless you gave it a hint. A greyed row's key does nothing, nor does a key on a row that
only opens a submenu. The field refuses a key the panel cannot have and says why when you point at
it: the panel's panic key, the editor's own keys such as Ctrl+S, keys a DAW takes first, and a key
another row of the same menu already has. If a script makes a shortcut on the same key with
`ce.keys.shortcut`, the script's wins. On a Menu Bar a title can have a key too: it opens the
title's menu, which is how Alt+F opens File. When a title's key is Alt and a letter or digit of
its label, that character is underlined on the bar. Any other key of a title shows in a tip
under it, when the pointer has rested on the title or the keyboard is on it.

**MIDI learn** is for whoever plays the panel, not for you building it: what it learns is kept
while the panel is open and is not saved in the panel. To tie a controller to a control for good,
give the control a device binding instead.

A value a row sets is sent to your synth exactly as if you had moved the control. A panel's own
menu opens for a right-click anywhere no control has a context menu of its own; a script hears a
pick from it as `onPanelMenuPick`.

Every menu a panel shows is drawn in the panel's control set: a control's own menu, the panel's, a
Menu Bar's and one a script opens. The sheet takes the set's field colour, with text chosen to
read on it, the set's corners and lettering, and the set's accent for the lit row and the ticks. A
menu's own **Accent** still wins over the set's. On Graphite a menu keeps its own dark look.

A script can open a menu too, with `ce.ui.menu()`. On a control that also has rows of its own,
`onContextMenu` is asked first: if it opens a menu, or returns true, the control's own menu stays
shut.

### A menu bar

A row of menu buttons works as a menu bar, and a **Menu Bar** is that bar as one control: one thing
to place and style, with its titles laid out for you and all its rows in one list.
**Insert > Buttons & Choices > Menu Bar** adds one with File, Edit and Help to start from. Its own
tab, **Menu bar**, has everything about it.

**Opens** is **click**, **press** or **hover**, each as on a menu button. With a menu open,
moving to another title opens that one. **Row height**, **Menu width** and **Accent** are the
menus' own, as in a control's menu.

Under **Titles**: **Align** puts the titles at the left, the centre or the right of the bar,
**Padding** is the space either side of a title's text and **Gap** the space between two titles,
**Font size**, **Bold**, **Font** and **Weight** are the titles' lettering (Font lists the fonts
the Text tab offers, and its first entry keeps the panel's own; Weight is for a font with a weight
axis, and its first entry leaves the weight to Bold), **Lit title** says how the title that is lit is drawn (a filled box, a frame, a line under it
or a filled capsule) and **Corner** how round it is, and the three colours are a title's text, the
title that is lit (its menu is open, or the pointer or the keyboard is on it) and that title's
text when it is filled. The bar itself is an ordinary background: its fill, border and corners are on the
**Background** tab.

**Titles and rows** is the list of a control's menu, one level taller. A row under nothing is a
**title** on the bar; **Add title** adds one, and **Add row under** on a title's card adds a row
to its menu. Rows have the same label, id, hint, shortcut, icon and action as any menu row, the same
**Under** list makes a submenu, and a title's menu goes three levels deep. **Add separator** at
the top of the list leaves a gap between two groups of titles. A title with no rows under it is a
plain item, the way a bar's Help or Panic is: clicking it does what its own action says. A title
with **Enabled** off is greyed, and its menu cannot be opened.

A bar with more titles than fit shows as many as do and then **»**. Its menu lists the titles that
are not showing, each with its own menu under it, so nothing is out of reach on a narrow panel: a
row there does what it does on a wide bar, and a script hears the same `onMenuPick`. The keyboard
goes from the last title to » and round, and a hidden title's own key drops its menu under ». A
bar too narrow even for its first title shows it cut short, and its text travels to its end and
back while the title is lit.

A control set draws a Menu Bar as it draws the rest of the panel: the bar takes the set's field
colour and corners, the lit title the set's accent and the form of the set's keys (framed on an
outlined set, underlined on a recessed one, a capsule on a glass one), the titles its lettering,
and the menus' lit row its accent. Graphite leaves the bar as you made it. What you set on the bar
yourself stays yours, as on any control.

From the keyboard, Tab reaches the bar; Left and Right choose a title, Home and End the first and
the last; Enter, Space or Down opens its menu with the first row lit. With a menu open, Left and
Right go to the next title's menu, and Escape closes the menu and leaves the keyboard on the bar. However
the menu was opened, a bar worked from the keys is **Focused** in Preview, with the keyboard's ring.

Its **Motion** section moves the titles: a line sliding to the title lit, a flash and a ring as a menu
opens, and a Demo that lights them in turn (see Menu Bar motion).

Like every control, a Menu Bar starts with quiet states — **Hover**, **Pressed**, **Focused** and
**Disabled** — that change nothing until you give them a look or an animation (see States). Hover
ends when the pointer moves into an open menu: the menu is drawn over the panel, not inside the bar.

A script hears every pick as `onMenuPick` on the bar: `info.id` is the row, `info.menu` the title
it is under, and `info.path` the ids from the title down. A script can also keep the bar true
while the panel runs: `ce.ui.menuRow("Bar", "sync", { checked = true })` ticks a row, and the
same call greys one, renames one or changes its hint; a title is a row too, so it greys or renames
a title. `ce.ui.menuOpen("Bar", "file")` opens a title's menu, for a shortcut such as Alt+F. Both
work on a control's own menu as well. What a script changes is kept while the panel is open and is
not saved in the panel.

### Containers and grouping

A **container** holds other controls, so that they move together. **Ctrl+G** (Edit → Group into
Container) puts the selected controls into a new container; **Ctrl+Shift+G** takes them out again.
Dragging a control onto a container puts it inside; dragging it out takes it out. Hold **Space** while
dragging to stop that happening.

**Double-click** a container to reach the control inside it that you clicked on; **Esc** goes back up to
the container. **Alt+click** reaches the innermost control at once.

There are four kinds of container: **Container** (invisible), **Group / Frame** (with a frame and a
title), **Tabbed Container** (pages with tabs; set them up on its **Pages** tab — a control belongs to
the page that was showing when you put it in) and **Scroll Area** (contents larger than the box,
scrolled into view).

On the **Pages** tab each page is a row: its name, an icon for its tab, and two arrows that move
it earlier or later in the strip. A page can also be dragged by the grip at the left of its row
and dropped on the row whose place it should take. A page keeps its controls wherever it goes, and
the page that is showing stays the one showing. An icon sits left of the tab's name; a tab too
narrow for both, or one with no name, shows the icon alone. A script does both with
`tabContainerMove` and `tabContainerIcon`.

A Tabbed Container's page can be bound like a value, on the **Device** tab with the port **Page**.
Bound to a synth's part or mode parameter, the pages follow it both ways: choosing a page sends its
number, and when the synth reports the parameter the page turns. Label the pages as the synth names
the choices (on the **Pages** tab: UPPER, LOWER) and a page is found by name; otherwise by its
number, which is the value a page sends. That is how a panel edits a
synth with several parts. Each part gets a page of its own controls, each control bound once, and
the strip is the part buttons.

### Arranging

The dock's **Align** tool lines up the selected controls by their edges or centres, spaces them out
evenly, makes them the same size, arranges them in a grid or a circle, and flips their positions.
**Align To** decides what they line up with: each other (**Selection**), the **Key Object**, a point
(**Region**) or the **Guides**.

When controls overlap, their order decides which is on top. **Bring to Front** (Ctrl+Shift+]), **Bring Forward**
(Ctrl+]), **Send Backward** (Ctrl+[) and **Send to Back** (Ctrl+Shift+[) change that.

**Ctrl+L** locks the selected controls so they cannot be moved or resized by accident; the padlock in
the component tree does the same. The eye in the tree hides a control while you work.

### Layers

The dock's **Layers** tool divides the panel into layers, like sheets of glass on top of each other.
**Add layer** makes a new one. Each layer can be hidden (Alt+click the eye to show only that one),
locked, given a colour, renamed and moved forward or back. The dot at the left chooses the layer new
controls land on; with controls selected, click a layer's name to move them there.

### Undo and History

**Ctrl+Z** undoes and **Ctrl+Y** redoes; the Edit menu says what the step was ("Undo Move Cutoff").
**Edit → History...** lists the steps — click one to go straight back to it. CEditor keeps the last 50
steps of each document. Changing the panel's background image cannot be undone.

> **Not finished yet:** container controls show a **Grid** tab that is still empty.

## 4. Making it look right

### The properties panel

Every setting of the selected control is in the properties panel on the right. Its tabs run down its
left edge, each an icon with its name under it. Which tabs a control has depends on what it is; the
common ones are **Core** (name, look, visible, enabled), **Transform** (position and size),
**Background**, **Border**, **Text**, **Effects**, **Icon**, **Behavior** (range and value), **States**
and **Device** (what it is bound to).

- Click a tab to show it. **Ctrl+click** a second tab to show several at once, stacked.
- The magnifier in the toolbar searches the settings by name. If a match is in the dock rather than
  here, it says so, with a button to open it.
- Point at any setting and the **Info** bar at the bottom explains it.
- With several controls selected, changes on the Core, Transform, Background, Border, Text, Effects,
  Icon, Behavior and Content Layout tabs apply to all of them.
- In number fields you can type a value and press Enter, use the arrow keys, turn the mouse wheel, or
  drag sideways on the label. Double-click the label to go back to the default.
- Many tabs have **Presets** at the bottom, to save a look and apply it again.

A knob, a button and a switch each have a tab for the parts they are drawn with: **Knob** (housing,
skirt, track and value arc, cap, insert, pointer), **Button** and, on a toggle, **Switch**. On the
Knob tab the **Housing**, **Skirt**, **Cap** and **Insert** are plates, one over the other: each has
an **Outline** (a circle, a polygon, a rounded square, a scallop, flutes, a **Gear**, the ribbed
grip of a synth knob, a **Chicken-head**, or a ring), a size, a fill and a border, a finish, and a
**Shadow** on the panel: its outline again, lower by **Shadow %** of its radius, its edge as soft as
**Softness %** (with no drop and a bright colour, a glow). **Height %** makes a plate an oval, a
round part seen at an angle, and **Offset Y %** moves it down or up: a side wall under a top, a cap
lifted off it. An oval that turns turns as a gimbal does. An insert with no fill and a border is a
ring engraved in the cap. A plate's **Look** is **Flat**, drawn from those fields, or **Rendered**:
drawn as a lit, three-dimensional object, lit from the set's **Lamp**. A rendered plate has its own
fields instead: **Size**, **Turns**, a **Profile** (smooth, knurled or fluted) with its **Ridges** and
their **Depth**, a **Taper**, a **Height**, a **Top** (flat, with an insert, or a dome), a
**Material** and a **Top Material** (spun or brushed metal, gloss or satin plastic, rubber), and a
**Body Colour** and **Top Colour**. Its ridges turn with the value while the light stays where the
lamp is. The images are made in the editor and stored in the plug-in when the panel is exported, so
the plug-in renders nothing itself; until an image is ready, or on a computer that cannot render it,
the plate shows its plain fill. The **Pointer** can be a **Bar**, a painted bar with square ends: **Taper
%** narrows its tip into a wedge (below 0 the tip is the wider end) and **Edge** draws a rim round
it, or two fine lines when the bar has no fill; a gradient on its fill makes it a brushed lever. Under
the ticks, **Scale Radius %** sets the scale on a radius of its own, outside a value arc that runs
close round the cap, and **Numbers** prints numbers round it, evenly **From** one value **To**
another: 6 from 0 to 10 is a synth panel's 0 2 4 6 8 10. The Button and Switch
tabs show one part at a time: pick **Housing**, **Guard**, **Actuator** (called **Key** on a button),
**Symbol**, **Indicator** or **Legend** in the row at the top (a green dot marks a part that is drawn),
then its **Shape** (outline, depth, corner, and a pattern that repeats it in lines or a grid; a
**Drawn Outline** is a classic design's own curve, kept as the design drew it, and may change when
the part is pressed or on, as a rocker tips),
**Position** (in % of the device, with its rotation and the pivot it turns about), **Appearance**
(fill, opacity, finish, border and shading, and a drop **Shadow** under it, with its **Softness** and
colour) and what it does **When On** or **When Pressed**: how far
it moves and swings, its opacity and colour then, and whether it follows the actuator, as the ball on
a lever does. The Legend part has its text as well. Choosing a form under **Core → Control design**
fills the parts in, to change from there. The Housing, Guard, Actuator and Indicator also have a
**Look** at the top of **Appearance**: **Rendered** draws the part as a lit object its box's size (a
turned body if it is a circle), with a **Top** (flat, with an insert, ridged, a dome or a dish), its
**Ridges**, **Depth**, **Height** and **Taper**, two materials and a **Body Colour** and **Top
Colour**, in place of the border, finish, shading and shadow; its corners are the Shape section's
**Corner**. A part that lights up when pressed or on is rendered in its lit colour then.

On a slider's tab, a fader cap of the bar, console, block, dot, lens or glass kind has a **Cap
Look** under **Cap** and **Cap Finish**: **Rendered** draws it as a lit block the cap's size (a turned
body for a round cap), with its own **Cap Top**, **Ridges** (across its travel), **Depth**,
**Height**, **Taper**, **Corner**, **Cap Material**, **Top Material** and **Top Colour**; the cap's
own colour is the Current Handle's fill under **Style**. The fields apply to all of a slider's
handles. Rendered caps and parts are made and exported as rendered plates are.

A meter's parts are on its **Meter** tab, below its value, **Colour Zones** and peak hold. Pick
**Housing**, **Face**, **Track**, **Scale**, **Indicator**, **Marker**, **Cover**, **Legend** or
**Clip Lamp**. **Reading** says how the part answers the meter's reading, or the peak it holds:
it **fills** from an edge (a bar, a glass column), **slides** (a ruler's cursor), **swings** from
its rest angle (a needle), **lights** its cells up to the reading from the left or the foot (a dot
array, an LED ladder), or, as a **Clip Lamp**, lights at its level and stays lit while the peak
holds. **Zone Colours** colours a part from the meter's colour zones: **By Position**, each part
of a bar, each lit cell and each tick in the zone it sits in, or **By Level**, all of it in the
reading's zone. The zones themselves are rows of a level in % and a colour, with **Steps** or
**Blend** between them. On the **Scale** part: marks **Along a Line** or **Round an Arc**, the
**Major Count** and **Minor / Gap**, each kind's length and width, the arc's sweep, a zone of
ticks in their own colour, and **Numerals** on the long ticks in the reading's units, dB or
percent. **Fill Type** makes any part a gradient, edited in the Gradient tab of the dock; a part can
cast a drop **Shadow**, as a button's can. A **Bow** is the curved line of a paper meter's scale.
The **Housing** and the **Clip Lamp** also have a **Look** at the top of **Appearance**, with the
same fields as a button's part: **Rendered** draws the housing as a low lit block (a bezel, the face
and scale drawn over it; its **Height** starts at 12) and a round lamp as a lit dome, in its **Body
Colour** when unlit and its **Lit Colour** (under **Reading**) when lit. A part coloured by **Zone
Colours** is drawn flat while they are on, since its colour changes with the reading; the tab says
so, and keeps its rendered fields for when they are off.
While
the parts draw the meter, the plain meter's own fill, arc and tick settings are hidden.

How the parts fit the meter's box depends on what they draw. A **bar** (a part that fills, a cursor
that slides along, a row of lamps lit in turn) runs the length of the box and fills it across: only
the stretch of the reading grows, so a cursor still ends where its scale ends, and a cap, a lamp or
the legend keeps its size. Round lamps in a row stay round, with more of them along a longer bar.
**Orientation** on the **Meter** tab then offers **Horizontal** and **Vertical**: Vertical stands the
bar up, filling from its foot, and a column drawn standing lies down under Horizontal. A box too
short for the drawing shows it whole instead of squeezing it. A **picture** (a needle, an arc, a
counter's figures) keeps its shape and is fitted whole, cut to what it draws, and Orientation is not
offered for it. A new meter or progress bar whose set draws it as a picture is placed in a box of the
picture's shape: a console's VU meter lands about 149 by 75.

Two things move a meter by itself, under **Motion** on its **Meter** tab. **Rise** and **Fall** say
how long its drawing takes to reach a new level going up and coming back, and **Overshoot** how far
past it the needle swings first: a VU meter's 300 ms with a little overshoot, a PPM's quick rise
and slow fall. Both at 0, it jumps to each level, as before. Only the drawing waits: its reading,
a Label showing it, and what its animations hear are the level as it arrives. A **Needle** effect
moves through the same ballistics: a self-test on a lazy needle never quite catches its sweep, and
hands back to the level without a jump. **Test signal** moves
a meter in Preview while nothing else gives it a level: **Programme** (a beat and a phrase that
reaches the top), **Sweep** (up and down in six seconds) or **Bursts** (quiet, with a burst to the
top every 2.4 seconds). Every meter on one signal moves as one. An exported plug-in never plays it:
there a meter shows what it is sent.

The **context bar** above the canvas holds the settings you change most often — text, fill, border,
size and position, effects and icon — so you can often work without the properties panel.

### Control sets

A **control set** is a complete visual style for the ready-made controls: the colours and, for many
sets, the shape of the knobs and the finish of the buttons and the panel. Every new panel starts with
**Graphite**, whose meters and progress bars are drawn plain, with every orientation and colour
setting of their own; **Control design** on a meter's **Core** tab gives one the bar's parts
instead. Choose another on the panel's **Background** tab under **Control set**; every control that
has not been given its own look follows the change. On a control's **Core** tab, **Control design**
pins that one control to a different design, form and size.

**Settings → Control Sets** has three columns. On the left, the **Library**: each set shown by one of its
controls, grouped (the panel's set, your own, the built-ins), searchable, with two rows of buttons above
it: which control the cards show (Knobs, Sliders, Buttons, Switches, Meters, Pads) and which style
(Modern, Metal, Vintage, Glow, Illustrated). In the middle, the chosen set itself: its colour roles in
groups (panel and borders, controls, buttons, fields and menus, text and accent, displays; the ten
worked out from those are shown and not edited), its **Lettering** (typeface, weight and letter
spacing for every family's text), its **Lamp** (where the light on finishes comes from), its surface
material and its control families. A swatch opens the **Colors** dock on that role. Each family takes
its design from one of the templates or is an **Own design**; **Reset** returns it to the set it was
copied from, and **Edit on Panel** places one of the family's controls on the open panel to style.
Built-in sets are read-only, and editing one creates a copy. On the right,
the live preview, **Apply to** the panel, the default for new panels, **Browse the 36 templates** and
**Import a set…**.

Two sets, **Iris** and **Satellite**, are **illustrated** and work differently from the others. Their
knobs, keys, switches and meters are drawn as whole illustrations: their colours, size and depth can be
changed in **Core → Control design**, but they cannot be edited part by part, the parts on the **Knob**,
**Button**, **Switch** and **Meter** tabs do not apply to them, and **Convert to Parts** is not
available. The value moves the mechanism (Iris's knob opens an aperture, Satellite's tilts a dish)
rather than a pointer over a scale. Their pads and Number steppers are ordinary parts. The Library
marks their cards **Illustration**, the set's page says what differs, and the set pickers and the
**Form** list name them "(illustrated)". To edit such a control part by part, choose one of the other
forms in **Core → Control design**.

Applying a set opens the **Apply Control Set** window: the background colour, the surface material,
each kind of control on the panel, or the selected controls only, and whether controls assigned to
another set are included. Items left unselected keep their current appearance. It is one undo step,
and the panel's own **Set** opens the same window.

A control **inherits** its appearance from its set. A property you change on the control is an
**override**: the properties panel marks it with a bar in the margin and a bold label, and **Revert**
beside it restores the set's value. A colour drawn from one of the set's colour roles shows the role's
name. **Core → Control design** shows the control's set and its number of overrides, with **Clear
Overrides**, which reverts them all, and **Detach from Set**, which stores the set's appearance on the
control so that set changes no longer affect it (with **Keep colour roles linked**, its colours still
follow the set). **Reattach to Set** makes it inherit again. All three apply to every selected control.

The card also lists the overrides, each with **Revert** and **Apply**. **Apply to Set…** works the other
way round: it writes the control's overrides into its set, so every control of its kind that follows the
set takes the look (as a prefab's overrides are applied in Unity, or a main component is updated in
Figma). The window lists the overrides, all ticked, and says how many other controls of the kind change
and how many keep a value of their own. A colour drawn from a role stays a role. A built-in set is never
changed: the window names a copy of it, the change goes into the copy, and the panel moves to the copy.
The control then inherits the applied values from the set again. It is one undo step.

**Edit on Panel**, in Settings → Control Sets, starts from the set instead: it places one of the family's
controls on the open panel, selected, with a card in the bottom-left corner of the canvas (under the
"Scripts are paused" card when that shows too). Style it, then press **Apply to Set** on the card, or
**Cancel** to take it away. The card's **×** folds it to an **Editing <family>** chip, which opens it
again.

A family can also use a **library component** instead of a design. In Settings → Control Sets, the
family's design list has a **Library components** group with the components in your library that can
stand in for that kind of control: for knobs and sliders, one value that a drag moves, drawn from its
position rather than its number, so that each copy can keep its own range; for buttons, an on/off value
that a press holds; for switches, one that a click flips; for meters, one value and nothing that moves
it. When the set is applied, each control of the family becomes a linked copy of the component, in the
same place and at the same size, with the control's name, value, range, device bindings and plug-in
parameter. A script that sets `Cutoff.value` still reaches it, and the control's caption goes into the
component's caption text if it has one. Controls with a script of their own, with two handles or with
bindings that drive other controls stay as they are, and the Apply window names them. Each copy
remembers the control it replaced: applying a set that names no component (or another one) for the
family puts the controls back, and the Apply window lists these changes with a tick for each. The
set's live preview and its card in the Library show the component where applying the set would place
it. A copy keeps the component's proportions: it takes the largest box of the component's shape that
fits where the control was, centred there, and the control comes back at its own size. **Reset**
on the family's row removes the component from the set. The copies are ordinary library copies: their
**Component** tab offers newer versions, and an update keeps each copy's range. Exporting the set
includes the components it names, and importing it adds them to your library.

### Colours

Click any colour swatch — in the properties panel or the context bar — and the dock opens on **Colors**,
showing what you are editing. Choose a colour and press **Done**, or **Cancel** to go back. **Panel**
shows the colours this panel already uses and **Recent** the ones you used last.

For a colour of a control or of a component's layer, **Set colours** above them shows the colour roles
of the control set it is drawn with (the control's own set, or the panel's), in the groups Settings →
Control Sets uses. Click one to link the colour to that role: the bar above the picker shows the link
(🔗 Knob / fader cap), and the colour then follows the set, so a component placed on a panel with
another set takes that set's colours. A colour picked after that, or a Panel or Recent chip, unlinks it.
In Forger (components) the look bar marks a linked swatch and names its role. The swatch grid holds
your own palettes: click an empty square to store the current colour, click a filled one to use it,
right-click for more.

The **Gradient** tool edits gradient fills: linear, radial, conical and several multi-point kinds.
Click the bar to add a colour stop, drag a stop to move it, double-click it to change its colour and
right-click to remove it.

### Text

The dock's **Text** tool has every text setting of the selected control: font, size, weight, spacing,
alignment, how text wraps, its colour or fill, and effects. **Follow selection** switches to whichever
control you select; **Pinned** keeps it on one.

#### Text styles

A panel with twelve section headings should not need twelve edits to change them. A **text style**
is a text's type under a name — *Section heading*, *Caption*, *Readout* — and every text that uses it
follows it. The **Style** list in the Text tool's top row, and the buttons beside it, hold them:

- **New...** makes a style from the selected text as it is now, under a name you type, and links
  that text to it.
- **Style** chooses the style a text uses. Choosing one gives the text the style's look at once;
  with **Follow selection** on and several controls selected, it gives it to all of them. The list
  says how many texts use each style. **None** unlinks the text and leaves it looking as it does.
- **Changed** appears when you have changed a text by hand after giving it its style. **Update
  style** makes the style what this text is now, and every other text using it follows. **Reset**
  puts this one text back to the style.
- **Rename...** renames the style; the texts stay linked. **Delete** removes it; the texts that used
  it keep their look and stop following anything.

Each of these is a single step of undo, however many texts it reaches.

A style holds the type, not the layout: the font, weight, size, letter and word spacing, case,
underline, strikethrough and overline, the colour, and the line height. Alignment, wrapping, effects
and the words themselves stay each text's own. A colour that comes from the colour roles (such as
`{text.primary}`) stays linked to them in the style.

Where a text still has the typeface its control set gives it, the style leaves that to the set: a
heading in the *Graphite* set keeps drawing in its set's lettering, every text you give the style
does the same, and switching the panel to another set changes them all. Choose a typeface yourself,
and that typeface becomes part of the style.

Styles are kept in the panel file. The values are written into each text as well, so the preview,
the player and an exported plugin show the same panel with or without them.

### Fonts and icons

CEditor has a set of fonts built in. You can add your own in **Settings → Fonts**, in two ways:

- **From Google Fonts.** Under **Add Google Font**, type the name of the font exactly as it appears
  on [fonts.google.com](https://fonts.google.com) — for example *JetBrains Mono* — and press **Add**
  (or Enter). CEditor checks the name with Google, downloads the regular, bold and italic styles and
  keeps them on your computer, so you need the internet only this once. If the name is not quite
  right, it says "Google could not find that family"; copy the name from the Google Fonts page.
- **From a file.** Press **Import Local Fonts**, which opens a file browser for .ttf, .otf, .woff and
  .woff2 files, or drop the files anywhere onto the page.

The **Library** below lists every font you added, marked **Google** or **Local**; you can switch one
off or remove it. Added fonts then appear in the font list wherever you choose a font.

Your fonts are kept on your computer, not in the panel file. When the panel leaves your computer —
with **File → Share Panel...**, or as an exported plugin — CEditor puts the fonts it uses inside, cut
down to the characters the panel shows, so the text looks the same everywhere. That includes a font
only a script applies, as long as the script names it in quotes, as in
`ce.text.style("Title", { family: "Inter" })`. Whoever opens the shared panel finds those fonts in
the font list as *"name (carried by the panel)"*, so they can use them on other controls of that
panel too. A plain `.cepanel` file opened on another computer shows a stand-in font instead.

**Icons** for buttons and labels are added in **Settings → Icons**, also in two ways:

- **From Google's icons.** **Add Google Icons** offers Google's free icon set, Material Symbols —
  more than 4,000 icons. Before you type, it shows a selection that suits a synth panel (play, stop,
  volume, piano, tune and so on); type in the search box to search them all, for example *volume* or
  *arrow*. Choose the look: **Outlined**, **Rounded** or **Sharp**, **Filled** or not, the **Weight**
  (thin 100 to bold 700) and the colour, **White** or **Black**. The previews show the result. Click
  the icons you want — they get a blue outline — and press **Add to library**. CEditor fetches them
  from Google and keeps them on your computer, so the internet is needed only now. To browse the
  whole set with pictures, visit [fonts.google.com/icons](https://fonts.google.com/icons) and type the
  name you find there; if the name is newer than CEditor's list, **Try "…" anyway** fetches it
  directly.
- **From a file.** Press **Import Icons**, or drop files onto the page; SVG, PNG, JPG, GIF, BMP and
  WebP all work, and an icon you already have is skipped.

Then choose an icon on a control's **Icon** tab or in the **Icon** section of the context bar. A
button or label starts out showing only its text; choosing an icon for it also changes its layout, so
the icon appears to the left of the text, or on its own if there is no text. To put it somewhere
else — above, below, to the right — change **Mode** on the control's **Content Layout** tab; a layout
you have chosen yourself is left alone when you change the icon. The **Library** on the Icons
page lists every icon, marked **Google** or **Local**, and lets you switch icons off or remove them.
Google's icons are stored white by default, because panels are usually dark; the **Tint** setting on
a control's Icon tab recolours any icon.

Icons travel the same way fonts do. Your icon library is kept on your computer, and a panel only
points at the icons in it — but when the panel leaves your computer, with **File → Share Panel...**
or as an exported plugin, CEditor packs in the icons the panel uses. Whoever opens the shared panel
sees them even though their own library does not have them; in the icon list they appear as
*"name (carried by the panel)"*, and stay with the panel when it is saved or shared again. An icon
that only a script switches to is packed too, as long as the script names it in quotes, as in
`ce.image.icon("Play", "pause")`. As with fonts, a plain `.cepanel` file copied to another computer
does not carry them.

### Effects

The dock's **Effects** tool adds effects to the selected control: shadows, glows, outlines, bevels,
blur and more for the control and its text, and backlight and dot-matrix effects for screens. Choose
what an effect applies to (**Apply to**) and in which state, and stack several; the list runs from
front to back.

### Images

To show a picture, insert an **Image**, or switch on the **Image** layer on any control's
**Background** tab, and choose the file with the **...** button. The panel's own background can have an
image too.

A saved panel remembers where each image is on your computer; it does not contain the image. On
another computer the image is missing — to take a panel elsewhere, use **File → Share Panel...**, which
puts the images inside.

The dock's **Assets** tool manages the images of custom components, including **filmstrips**: one
image holding every frame of a knob or switch, one after another.

### Patterns

A pattern is one small picture — a wave, dots, lines — repeated across a control and painted in a
colour you choose, behind the control's text or in front of it. A control can have several. On the
control's **Background** tab, press **Add a pattern** under **Patterns**; each pattern then has its
own section:

- **Tile** — the picture: a sine, triangle, saw or square wave, dots, stripes, a grid, checks,
  chevrons or scan lines; or **Your image**, which reads a picture into the panel, so it travels with
  it. Its opaque pixels are painted in the tint, so a one-colour PNG works best.
- **Tint** and **Opacity** — its colour (with its own see-through amount) and how strongly it shows.
- **Size** — 1 is the tile as drawn, 2 twice as large.
- **Repeat** — everywhere, along **One row** or down **One column**; **Sits** puts a row at the top,
  middle or bottom (a column at the left, centre or right), and **Offset** moves it from there.
- **Place** — **Behind the content**, over the fill, or **In front of the content**, over the text.
  A part's pattern goes in front of the part's own words and picture the same way, clipped to the
  part's shape.
- A state can change a pattern (its tint, **Opacity**, **Size** or **Speed**, on its **States** tab),
  and with a colour animation on the control the change eases on its timing: the pattern fades,
  grows and speeds up or slows down, keeping its place as it moves.
- **Speed** and **Direction** — set a speed, in pixels a second, and the pattern moves on its own:
  right, left, up, down or at any angle. A row moves only left or right, and a column only up or
  down. A moving pattern plays in Preview, on the Animation tool's stage and in the exported plugin;
  on the design canvas it is drawn still, and it stops when the computer is set to reduce motion.
- **Blend**, **Flip** and **Show** — how it mixes with what is under it, mirrored, or switched off.

A pattern's tint can be animated like a fill colour: in the **Animation** tool it is
**Background › Pattern 1 tint**.

A moving pattern costs the computer a little every frame, and so does every animation that loops. A
panel can keep up to ten things moving (a gradient that turns or sweeps counts as two, and a looping
scene counts each of its clips); over that,
the status bar shows the count in amber, the **Animation** tool shows **Panel: … loops**, and the
**Export** tab says so above **Export Plugin** — the plugin still builds. Click any of them to go to
the loops one by one. In the **Export** tab, **Patterns at 30 fps** makes moving patterns in the
exported plugin step thirty times a second: about 40% lighter, and most look the same.

### Shapes

A **Shape** draws a rectangle, ellipse, line, triangle, star, arrow and more; choose the **Kind** on its
**Shape** tab, and resize the control to resize the shape. Drawing your own shapes with the pen tool is
possible inside Forger (components) (see [chapter 10](#10-custom-components)).

### Displays

An **LCD Display** looks like the character display of a synth — or a segment display, or a graphic
one — and a **Pixel Display** is a dot-matrix screen. Edit them in the dock's **Screen** tool. A display
holds no values of its own: each line or element shows the value of another control, as text, a
number, a bar, a needle or a small graph.

An LCD's **Screen effects**, in the Screen tool, play in the screen itself, as a display on a synth
does, and only in its cells, in its own colour: **Power**, as the panel opens (the backlight fading
up and the rows coming on, a row of solid blocks as a self-test, a VFD warming, or a splash of its
own typed in and held, a `|` between its rows); **Change**, as its words change, in only the cells
that changed (they roll, flash, are typed again, leave a fading ghost, or flicker through other
glyphs, and a value turned without stopping only rolls); **Page**, as its page changes (a wipe, a
slide, a blank or a dissolve); and the backlight, which dims after so many seconds with nothing new
and flashes as a message, an overlay page, comes up. They play in Preview and the exported plug-in,
never on the canvas while you edit, and not at all when the computer asks for reduced motion.

A Pixel Display has **Screen effects** of its own, in the dots: **Power** (the backlight and then the
rows, every dot lit a moment as a self-test, a VFD warming, a tube's line opening out to the screen,
or a splash of words typed and held); **Change**, as an element's words change, in only the
characters that changed (they roll up a dot at a time, flash, are typed again, leave a fading ghost,
scramble, or dissolve); **Page** (a wipe, a blank, a dissolve dot by dot, a pixelation coarse to
fine, or a **Cascade**, its elements coming on one after another); **Arrive**, its elements sliding
or dropping in as a page shows; the backlight's dim and flash, as on an LCD; and its phosphor:
**Afterglow**, a dot fading as it goes out so what moves leaves a trail, **Refresh Roll**, a brighter
band rolling down the glass, and **Burn-in**, what was lit a few seconds staying faintly when it goes
out, and healing. Under **Every element**, **Marquee**, **Blink**, **Smooth** and **Peak Hold** reach
every element at once, and **Test Signal** moves the bars, needles, scopes and readings that have
nothing behind them, in Preview only and never in an exported plug-in. The same rules hold as for the
LCD: in Preview and the plug-in, never on the canvas, not at all under reduced motion.

A Pixel Display's words are drawn in a built-in 5 × 7 face, which is made larger only by doubling
its dots. For smoother letters, give it a **Custom font** (Screen tool, Screen group): an image of
glyph cells, a character to a cell, left to right and then down, from the character code under
**First**. Text elements whose **Font** is Custom then draw in it, at the cell's height or a whole
multiple of it. **Spacing** says how the cells are set: **Fixed** gives every character its whole
cell, as a font made for it wants; **Proportional** measures each glyph's ink in the sheet and gives
it only that, a dot apart, as a typeface such as Nunito Sans is spaced, so an i is no longer as wide
as an M. A new sheet starts fixed. A **Power** splash is written in the custom font too, at its own
size rather than enlarged; for larger letters there, give it a **Splash sheet**, a second font with the
same settings that the splash alone uses. The Waldorf Blofeld panel's screen has both: Nunito Sans at
13 dots for its words and at 22 for its splash.

### The keyboard

A **Keyboard** is a piano's keys: a click plays a note, a drag across the keys a glissando, and
**Latch** holds a chord with one pointer. Under **Action & light** a key can go down as a real one
does (**Travel: Dip**, its front lip closing up and a shadow falling from the keys behind, with
**Press**, **Release** and **Spring** times), glow, light in the held colour or paler the softer it
was played or in a colour of its own note, fade over an **Afterglow** once let go, and light a lamp
above itself (**Light guide**). None of that changes what a key sends. Under **Notes in**, **Echo**
lights the keys for notes arriving on MIDI in (it shows them and sends nothing; off unless you turn
it on, as a synth that echoes what you play back would light every key twice), and **Demo** plays a
phrase or chords on the keys in Preview, so a keyboard moves with nothing plugged in. The demo sends
nothing and never plays in an exported plug-in. A click on the keyboard's edge, off the keys, plays
nothing.

### The envelope

An **Envelope** draws a shape of points you drag, and its playhead moved only as another control's
value moved it. Under **Motion** it can run itself. **Play: On notes** runs it as notes are played on
the panel's keyboards and arrive on MIDI in: through its attack and decay at its own times (its width
stands for a second unless a script's `timeMax()` says otherwise), waiting at the sustain point while
a note is held, or going round a stretch of the curve with **Hold: Loop**, and through its release as
the note ends; with **Legato**, a note played while another is held carries on rather than starting
again. **Demo** plays notes of its own, in Preview only. It shows the notes and sends nothing: an
envelope running is a drawing, and off unless you turn it on. Then how its playhead looks as it runs
(**Trace**: a dot, a comet's tail or a glow; **Level Lines** to both axes with its level; **Sweep
Fill**); the stage it is in (**Light Stage**, **Point Pulse** as a point is passed, **Sustain
Breath** while held, **Stage Names** thrown as they begin, which a script's `onStage` hears too); a
new shape eased into over **Morph** milliseconds, or the old one left faintly (**Ghost**); the curve
drawn on (**Draw On**) and its points popping in (**Points In**) as the panel opens; and under the
hand, a point that grows (**Grow**), its time and level beside it (**Readout**) and **Guides** to the
axes as it is dragged. All of it plays in Preview and the exported plug-in, never on the canvas
while you edit; under reduced motion only the playhead moves.

### The XY pad

An **XY pad** (a **Vector Joystick**) sends X and Y as you drag its puck, and how much of each corner
the puck stands for, each a port a binding can take; it can spring back to rest when let go. Under
**Motion** it can show more of what it is doing. Under the hand, the puck can grow (**Grow**), send a
ring from where it is touched (**Ripple**), glow while held (**Glow**), stretch along a fast move
(**Stretch**) and bounce as it comes to rest (**Settle**). Behind it, under **Trail style**, it can
leave a **Comet**, a **Ribbon**, **Dots**, **Echo**es of itself or **Ink** that stays a while; the
old **Line** keeps its count of points. The pad itself can light the grid lines near the puck (**Lit
grid**), ripple across the grid from a touch (**Grid ripple**), tint the quarter the puck is in
(**Quadrant**) and draw itself in as the panel opens (**Draw on**). Its corners can grow with their
share of the blend (**Weights**), light the nearest and throw its name as it changes (**Nearest**),
and show their shares in per cent (**Shares**). It can show X and Y beside the puck
(**Coordinates**), where the crosshair meets the edges (**Rulers**), or thrown up as the hand lets go
(**Throw**), and name its axes along the edges (**Axis names**): **X name** and **Y name**, or, left
empty, what X and Y are bound to. **Demo** moves the puck by itself (a circle, a figure eight, or a
wander that never repeats) in Preview only: it moves what is drawn and sends nothing, a hand takes the
puck over, and a moment after you let go the demo takes it back. All of it plays in Preview and the
exported plug-in, never on the canvas while you edit, and the Demo never in a plug-in; under reduced
motion nothing moves but what your hand moves, and the readouts still show.

### The step sequencer

A **Step Sequencer** plays a pattern of steps, tracks down and steps across, while **Running**, at its
own tempo or the transport's. In Preview and the exported plug-in a click switches a step on or off
and a drag paints a run of them (a drag begun on a lit step rubs them out); turn off **Editable** to
leave the pattern to the editor. Under **Motion** it can show more of what it plays: the playhead as a
**Line** or **Rings** round the cells instead of the column, sliding to the next step (**Glide**) and
leaving a **Comet** of the steps just played; a step as it plays, its lit cells flashing, popping,
sending a ring out or lighting and fading over the note (**As a step plays**), and the names of its
rows lit (**Row light**); the beat lines flashing as they are reached (**Beat flash**), step one marked
and glowing as the pattern comes round (**Downbeat**), a wash across as it starts again (**Sweep**), and
each lit cell as tall as it is hard (**Tall**, square cells only); the step it is on (**Step**), the
notes it plays thrown up by name (**Notes**), and bar, beat and step as a DAW counts them (**Bar &
beat**); and under your hand, a step that pops as you switch it (**Step pop**) and a run that stays
outlined as you paint it (**Trail**). **Demo** walks the pattern by itself in Preview while it is not
Running: it draws the walk and plays no note, and never in an exported plug-in. All of it plays in
Preview and the plug-in, never on the canvas while you edit; under reduced motion nothing walks by
itself, and the step, bar and beat still show.

### The pitch and mod wheels

A **Pitch Wheel** bends both ways and springs back to the centre when you let go; a **Mod Wheel** stays
where you leave it. Both are the touch strip (**Ribbon**) drawn as a wheel, flat or realistic, and the
strip takes most of what follows too. Under **Motion** a wheel can show more of what it is doing: its
surface turning as it moves (**Ridges**, on a flat wheel; the realistic one turns already), a shudder as
it springs back to rest (**Settle**), rising under your hand (**Lift**), and a tick of light as it passes
its rest (**Detent**); a light that grows the further it is moved (**Bend light**), a rail beside it
filled to the value (**Rail**), a lamp lit while it rests (**Rest lamp**) and a ladder of LEDs (**LEDs**);
the value thrown up as you let go (**Throw**); an arc beside it from rest to where it is (**Arc**), ghosts
of where it just was (**Echo**) and ticks along the slot with the nearest lit (**Ticks**). Under
**Display**, **Readout in** says the readout's value **as set**, in **Semitones** of the **Bend range**,
or as a **MIDI value** (0–127, or a bend of ±8192). **Demo** moves the wheel by itself in Preview (a
**Vibrato**, a **Swell** or a **Sweep**): it moves what is drawn and sends nothing, your hand takes it
over, and a moment after you let go the demo takes it back. All of it plays in Preview and the exported
plug-in, never on the canvas while you edit, and the Demo never in a plug-in; under reduced motion
nothing moves, and what shows the value still does.

### Drum Pads motion

Under **Motion** a **Drum Pads** grid can show more of what you play on it. As a pad is struck, it can
light white and fade (**Flash**), send a ring out from where it was struck (**Ripple**), sink under the
hit and spring back (**Press**) and spill its light onto the pads around it (**Splash**). A held pad can
be lit as brightly as it was struck (**Velocity light**), stay warm a moment after you let go
(**Afterglow**), warm up the more often it is struck and cool again, with a bar at its foot
(**Heat**), and be pinched out when its choke group cuts it (**Choke snuff**). Each restrike of a roll
can strobe the pad (**Roll strobe**), and a flam's grace note can show as a ghost of the pad just before
the hit (**Flam**). The drum's name (**Name thrown**) or how hard it was struck (**Velocity thrown**) can
be thrown up off the pad, and the last hit can slide into the header (**Header ticker**). **Demo** strikes
a groove on the pads by itself in Preview (**Rock**, **Breakbeat** or **Four on the floor**, with rolls,
flams and open hats a closed one cuts): it draws the strikes and sends no note, your first strike takes
it over, and two seconds after your last it plays again. All of it plays in Preview and the exported
plug-in, never on the canvas while you edit, and the Demo never in a plug-in; under reduced motion
nothing moves, and a held pad still shows how hard it was struck.

### Crossfader motion

Under **Motion** a **Crossfader** can show more of what its handle is doing: growing a little while you
hold it (**Lift**), a tick of light as it passes the centre detent (**Snap**), a shudder as its spring
brings it back to rest (**Settle**), and ghosts where it just was, a fast move left as a streak
(**Trail**). Each end can be lit by how much of its side is heard (**Side glow**), the two sides' colours
washed across it as they mix (**Wash**), and a flash can mark the moment the handle reaches an end
(**Cut flash**), with that side's name thrown up (**Throw**). **Readout** says the blend between the two
names, as **Percent** (how much of each, out of a hundred) or **Decibels** (each side's gain under the
fader's curve). **Demo** moves the handle by itself in Preview (a **Sweep** from end to end, **Cuts** in
time between the ends, or a slow **Drift** about the centre): it moves what is drawn and sends nothing,
your hand takes it over, and a moment after you let go the demo takes it back. All of it plays in
Preview and the exported plug-in, never on the canvas while you edit, and the Demo never in a plug-in;
under reduced motion nothing moves, and the readout still says the blend.

### Chord Pad and Arp motion

Under **Motion** a **Chord Pad** can show more of the chord you take: its pad blooming out (**Bloom**),
its keys on the piano strip lighting one by one, low to high, at the pad's strum (**Strum light**), a
needle in the wheel's hub turning to it (**Needle**, the wheel only) and lines from its pad to each of
its keys (**Voice lines**); its name (**Chord thrown**) or its numeral in the key (**Roman thrown**) can
be thrown up off the pad. **Demo** plays a **Progression** on the pads by itself in Preview, four chords
a bar each (I–V–vi–IV in a major key, i–♭VI–♭III–♭VII in a minor one): it draws the chords and sends no
note, your hand takes it over, and two seconds after you let go it plays again. An **Arpeggiator** can
show more of its walk: the head sliding to the next step (**Glide**), the steps just played fading
behind it (**Comet**), each step's cell popping (**Step pop**), the note lit for as long as its gate
holds (**Gate light**) and each note's name thrown up (**Note thrown**). Its **Demo**, **Walk**, walks its
notes by itself in Preview while it is not running, drawn and never sent; **Running** plays for real.
All of it plays in Preview and the exported plug-in, never on the canvas while you edit, and the Demos
never in a plug-in; under reduced motion nothing plays by itself.

### Note Ribbon motion

Under **Motion** a **Ribbon Keyboard** can show more of the finger on it: the zone under the finger lit
(**Zone glow**), a trail of where it slid (**Trail**), a ring where it lands (**Ripple**) and the touch
growing while the finger is down (**Lift**). Each note's name can be thrown up off its zone (**Note
thrown**), the scale's degrees written on its zones, the one played lit (**Degrees**), the step from the
note before named as a musician writes it, "M3 ↑" (**Interval**), and the zones just played left glowing
as they fade (**Afterglow**). **Pitch bubble** puts the note on the touch, with how many cents off it the
finger is while gliding; **Snap pull** draws the touch pulling to the centre of its zone (not on a
gliding strip). **Demo** puts a finger on the strip by itself in Preview (a **Melody** or an
**Arpeggio** in its key, or a **Glide** up the strip, a vibrato and back): it draws the touch and sends
no note, your finger takes it over, and two seconds after you let go it plays again. All of it plays in
Preview and the exported plug-in, never on the canvas while you edit, and the Demo never in a plug-in;
under reduced motion nothing plays by itself, and the degrees still show.

### Transport motion

Under **Motion** a **Transport** can show its beat without your reading it: the face flashing on each
beat, harder on the first of the bar (**Beat flash**), a lamp for each beat of the bar with the one it is
on lit (**Beat lamps**), a metronome's needle beside the tempo swinging beat to beat (**Pendulum**) and a
ring from the play button as each bar begins (**Bar ring**). The readout can roll over as each bar begins
(**Odometer**), a line along the bottom fill through each bar (**Progress**), a marker along the top show
where it is in its loop (**Loop sweep**, its own loop only), and the count-in's numbers be thrown up over
the face (**Count thrown**). The tempo's numbers can pulse on the beat (**Tempo pulse**), and the bar's
eighths be drawn along the top with the off-beats as late as the swing plays them (**Swing lean**).
**Demo** draws a clock running by itself in Preview, at the transport's tempo and through its loop
(**Run**), or counting in first (**Count-in and run**): it is drawn only, never the panel's real clock,
and pressing **Play** runs the real one in its place; two seconds after you stop it the demo runs
again. All of it plays in Preview and the exported plug-in, never on the canvas while you edit, and the
Demo never in a plug-in; under reduced motion nothing moves, and the lamps, the line and the loop still
say where it is.

### Matrix motion

Under **Motion** a **Matrix** can show what goes where without your reading the numbers: a light
travelling each route, along its source's row to the cell and up to its destination, faster the deeper
the route (**Route pulse**); each cell glowing as deep as its route (**Cell glow**); a lamp beside each
source's name, pulsing at a rate of its own (**Source pulse**); and under each destination's name a line
as long as all that reaches it (**Sums**). Under your hand, the amount can be thrown up as you let go of a
cell (**Value thrown**), the cell you hold lit with its row and its column (**Halo**), and a cell set from
outside, by a script or the synth, flash as it changes (**Change flash**). **Demo** moves the amounts by
themselves in Preview: each route breathing (**Sweep**), or routes patched in one at a time by a hand
drawn as one, which lights its halo and throws its value as yours would (**Patch**). The Demo is drawn
only and sends nothing; take a cell and it waits for you, two seconds after you let go it moves them
again. All of it plays in Preview and the exported plug-in, never on the canvas while you edit, and the
Demo never in a plug-in; under reduced motion nothing moves, and the glow and the sums still show how
much goes where.

### Looper motion

Under **Motion** a **Looper** can show its loop going round: the lanes flashing as it comes round
(**Lap flash**), a wash fading behind the playhead (**Trail**), the part of each take played this lap lit
(**Played lit**) and four lamps along its foot counting the laps (**Lap lamps**). Each take can show what
it is doing as it plays: the dot on it glowing as high as it is (**Bead glow**), its value as a number at
the lane's top right (**Readout**), a spark where it turns as the playhead passes (**Peaks**) and a level
at the lane's end, what the lane sends (**Level**). While you record, the lane can be rimmed in red
(**Rec glow**), the pen's tip and its last stroke glow (**Pen**), and as you let go the take you replaced
fade out behind the new one (**Take swap**). **Demo** draws takes by itself in Preview: a hand drawn as
one records a take on each lane in turn (**Draw**), or each take turns into the next shape (**Shapes**).
The Demo's takes are drawn only, never stored and never sent; press in a lane to record and it waits for
you, two seconds after you let go it draws again. All of it plays in Preview and the exported plug-in,
never on the canvas while you edit, and the Demo never in a plug-in; under reduced motion nothing moves
but the playhead, and the part played, the numbers, the levels and the lamps still show where it is.

### Macro motion

Under **Motion** a **Macro** can show its turn round the ring: a glow along it, brighter the further it is
turned (**Ring glow**), ticks round it lit as the turn passes them (**Ring ticks**), a trail fading behind
the pointer (**Trail**) and the value thrown up over the knob as you let go (**Value thrown**). Its lanes
can show how they follow: light running along each bar the way it moves (**Flow**), each lane following a
moment after the one above (**Cascade**: drawn only, the numbers say where each really is), all each lane
can reach outlined on its track (**Reach**) and the curve each follows drawn across its track with a dot
riding it (**Curve**). And what joins them: a wire from the knob to each lane, lit while it moves
(**Wires**), a lane flashing as it reaches either end of its reach (**End flash**) and chevrons running
back along a lane that goes the other way (**Reverse marks**). **Demo** turns the knob by itself in
Preview: end to end and back (**Sweep**), to one place after another by a hand drawn as one, which
throws the value it lets go of as yours would (**Recall**), or drifting (**Wander**); a set's knob turns
with it. The Demo is drawn only, its numbers included, and nothing is sent; turn the knob and it waits
for you, two seconds after you let go it turns it again. All of it plays in Preview and the exported
plug-in, never on the canvas while you edit, and the Demo never in a plug-in; under reduced motion
nothing moves, and the ring, the reach, the curves and the wires still show what goes where.

### Turing machine motion

Under **Motion** a **Turing machine** can show its head walking the register: a glow round the step
playing (**Head glow**), each step flashing as the head reaches it (**Step flash**), the steps just
played lit behind it (**Trail**) and each value thrown up as it plays (**Value thrown**). It can show
what chance does: a step that changes as it plays flashing (**Change flash**), its old height left
outlined and fading (**Ghost**), a padlock, shut when the loop is locked, and a meter of how locked it is
(**Lock**), and the field flashing as the head comes round (**Loop seam**). And the gate: its light
flashing as a step opens it (**Gate flash**), the threshold drawn across the bars (**Threshold**) and a
ring spreading from the gate as it opens (**Gate ring**). **Demo** draws the register by itself in
Preview: a hand drawn as one draws a new shape across the steps, one after another (**Seed**), or the
register evolves as chance goes from locked to wild and back (**Drift**). The Demo is drawn only and
nothing is sent; paint the bars and it waits for you, two seconds after you let go it draws again. All
of it plays in Preview and the exported plug-in, never on the canvas while you edit, and the Demo never
in a plug-in; under reduced motion nothing moves but the head, and the lock and the threshold still
show how it plays.

### Recorder motion

Under **Motion** a **Recorder** can show its take as it plays: each note lit as the playhead plays it
(**Note flash**), a glow along the playhead (**Head glow**), each note's name thrown up as it starts
(**Note thrown**) and the row of what sounds lit, its name in the gutter too (**Row light**). As you
record, the face can be rimmed in red, blinking while armed (**Rec pulse**), a note being played in get
a bright tip (**Ink**), older passes fade back under the newest as you overdub (**Layers**), and the
count-in's beats show large across the roll (**Count-in**). And the take at a glance: a stalk under each
note as hard as it was played (**Velocity**), the melody's line through its notes (**Contour**) and the
roll flashing as the playhead comes round (**Loop seam**). **Demo** plays a take of its own by itself in
Preview (**Play**), or counts in, records a pass, plays it, overdubs another and plays both
(**Record**). The Demo's take is drawn only and no note is sent; arm the recorder and it waits for you,
two seconds after you stop it plays again. All of it plays in Preview and the exported plug-in, never on
the canvas while you edit, and the Demo never in a plug-in; under reduced motion nothing moves, and the
stalks and the contour still show what was played.

### Orbit motion

Under **Motion** an **Orbit** can show its satellites going round: each ring lit for a stretch behind its
satellite (**Path arc**), a ring flashing as its satellite comes round (**Lap flash**), the hub pulsing as
each cycle begins (**Hub pulse**) and ticks round the edge lit as satellites pass (**Edge ticks**). It can
show what each sends: a meter for each along the left edge (**Meters**), a spark at the top of each swing
(**Peak spark**), each satellite's shadow on the axis its output is read from (**Shadow**) and each output
traced over the last second and a half (**Scope**). And how they stand to one another: lines between
them, brighter the closer (**Links**), and a flash from the hub where two line up (**Line-up**). **Demo**
moves the orbit by itself in Preview: a hand drawn as one carries a satellite to a new orbit at a time
(**Drag**), or the whole orbit speeds up and slows down (**Speed**). The Demo is drawn only and nothing is
sent; press on the orbit and it waits for you, two seconds after you let go it moves it again. All of it
plays in Preview and the exported plug-in, never on the canvas while you edit, and the Demo never in a
plug-in; under reduced motion nothing moves but the orbit itself, and the meters, the shadows and the
links still show what it sends.

### Kinetic motion

Under **Motion** a **Kinetic** can show its ball in flight: stretched along its flight and squashed
against the wall it hits (**Squash**), glowing hotter the faster it goes (**Heat**), with ghosts of it
left behind (**Ghosts**) and an arrow the way it flies (**Arrow**). It can show the walls it meets: the
wall flashing where it was hit (**Wall flash**), a ring spreading from the impact (**Impact ring**) and
the bounces counted in the corner (**Bounces**). And what it sends: lines from the ball to the left edge
and the foot, where its y and x are read (**Crosshair**), a meter of its speed (**Speed meter**) and a lamp
lit as the bounce gate fires (**Gate lamp**). **Demo** moves a ball of its own by itself in Preview: flung
by a hand drawn as one (**Fling**), or falling as the box tips from side to side (**Tilt**). The Demo's
ball is drawn only and nothing is sent; fling the ball and it waits for you, two seconds after you let go
it moves its own again. All of it plays in Preview and the exported plug-in, never on the canvas while
you edit, and the Demo never in a plug-in; under reduced motion nothing moves but the ball, and the
crosshair and the meter still show what it sends.

### Constellation motion

Under **Motion** a **Constellation** can show its probe as it travels: its path left behind it, fading
(**Trail**), ripples from it as it goes (**Ripple**), a line from it to every star as heavy as that star
weighs in the blend (**Weights**), and the star it recalls flashing as the recall changes (**Recall
flash**). It can show its stars: twinkling, each at a pace of its own (**Twinkle**), each with a halo as
big as its share of the blend (**Halo**), and the recalled star's name thrown up as it is picked (**Name
thrown**). And what it sends: a bar for each target along the foot (**Target bars**), and light travelling
the links between stars (**Link pulse**). **Demo** moves the probe by itself in Preview: drifting over
the map (**Drift**), or carried from star to star by a hand drawn as one (**Tour**). The Demo's probe is
drawn only and nothing is sent; drag the probe or a star and it waits for you, two seconds after you let
go it moves again. All of it plays in Preview and the exported plug-in, never on the canvas while you
edit, and the Demo never in a plug-in; under reduced motion nothing moves but the probe, and the weights,
the halos and the bars still show the blend and what it sends.

### Timbre motion

Under **Motion** a **Timbre** pad can show its puck as it moves: its path left behind it, fading
(**Trail**), ripples from it as it goes (**Ripple**), its glow in the anchors' colours as it blends them
(**Tint**), and lines from it to the left edge and the foot with where it reads on each axis
(**Crosshair**). It can show its anchors: a line from the puck to each, as heavy as that anchor weighs in
the blend (**Weights**), each anchor swelling with its share (**Swell**), and the leading anchor's name
thrown up as it takes the lead (**Name thrown**). And what it sends: a bar for each target along the top
(**Target bars**), and a ring round the puck divided between the anchors by their weights (**Blend
ring**). **Demo** moves the puck by itself in Preview: wandering over the pad from where it sits
(**Wander**), or carried from anchor to anchor by a hand drawn as one (**Visit**). The Demo's puck is drawn
only and nothing is sent; drag the puck or an anchor and it waits for you, two seconds after you let go
it moves again. All of it plays in Preview and the exported plug-in, never on the canvas while you edit,
and the Demo never in a plug-in; under reduced motion nothing moves but the puck, and the tint, the
weights, the swells, the bars and the ring still show the blend and what it sends.

### Router motion

Under **Motion** a **Router** can show what comes in: the input's last two seconds drawn across its bar
(**History**), the source's lamp flaring as the input moves (**Lamp**), and the input as the controller
sends it, 0 to 127, in its bar (**Value**). It can show the curve at work: the output's path along the
curve, fading (**Trace**), the curve lit up to where the input is (**Curve light**), and a node flashing
as the input passes it (**Node flash**). And what each destination is sent: wires from the curve's output
to each lane, lit as the value flows (**Wires**), each lane's peak held a moment and then falling (**Peak
hold**), and each lane glowing with what it sends (**Lane glow**). **Demo** moves the input by itself in
Preview: a hand rolling the wheel up and down (**Sweep**), or a breath swelling and letting go
(**Breath**). The Demo's input is drawn only and nothing is sent; drag a curve node, or play the real
controller, and it waits for you, two seconds after you let go it moves again. All of it plays in
Preview and the exported plug-in, never on the canvas while you edit, and the Demo never in a plug-in;
under reduced motion nothing moves but the input, and the value and the lanes' glow still show what it
sends.

### Phrase motion

Under **Motion** a **Phrase** sequencer can show its head at work: the playing column lit and outlined
(**Column glow**), each note flashing as it plays (**Note flash**), the columns just played lit behind the
head (**Trail**), and each note's name thrown up from its cell as it plays (**Note thrown**). It can show
the pattern as a melody: a line through the highest note of each step, in time (**Contour**), the gutter's
label lit for each row sounding (**Row light**), the bar line flashing as the head crosses it (**Bar
flash**), and each note's velocity as a bar in its cell (**Velocity**). **Demo** draws a pattern by itself
in Preview: a melody painted cell by cell by a hand drawn as one, then played (**Compose**), or the
pattern moved up and down the scale a degree at a time (**Transpose**); on a stopped phrase it walks a head
of its own. The Demo's notes are drawn only and nothing is played; paint a cell and it waits for you, two
seconds after you let go it draws again. All of it plays in Preview and the exported plug-in, never on
the canvas while you edit, and the Demo never in a plug-in; under reduced motion nothing moves but the
head, and the contour and the velocities still show the pattern.

### Setlist motion

Under **Motion** a **Setlist** can show the moment one scene gives way to the next: the highlight sliding
from the old scene to the new one (**Slide**), the new scene flashing as it is called (**Flash**), its
name thrown up across the list (**Name thrown**), and the header's lamp flaring (**Lamp**). It can show
where the set is: the scene after this one outlined, pulsing (**Up next**), a bar under the header of how
far through the set (**Progress**), and a dot on the current scene beating at its tempo (**Tempo
pulse**). **Demo** moves the setlist by itself in Preview: stepped a song at a time by a foot on the pedal
(**Step**), or scenes picked here and there by a hand drawn as one (**Jump**). The Demo's scene is drawn
only and nothing is recalled or sent; click a row and it waits for you, two seconds after you let go it
moves again. All of it plays in Preview and the exported plug-in, never on the canvas while you edit, and
the Demo never in a plug-in; under reduced motion nothing moves, and up next and the progress still show
where the set is.

### Harmoniser motion

Under **Motion** a **Harmoniser** can show how its harmony is built: the added notes blooming out from
the one you played, nearest first (**Bloom**), arcs from the played key to each added one (**Arcs**), the
chord's name thrown up as it changes (**Name thrown**), and each added key marked with its interval from
the played note (**Intervals**). It can show its keys: the sounding keys glowing (**Glow**), a chord let
go fading out rather than snapping off (**Release**), and each sounding key's note name at its foot
(**Note names**). **Demo** plays by itself in Preview: a tune played by a hand drawn as one, harmonised
(**Melody**), or the scale walked up and down a degree at a time, each degree's chord shown (**Scale**).
The Demo's notes are drawn only and nothing is sent; press a key, with the mouse or a keyboard, and it
waits for you, two seconds after you let go it plays again. All of it plays in Preview and the exported
plug-in, never on the canvas while you edit, and the Demo never in a plug-in; under reduced motion
nothing moves, and the arcs, the intervals and the names still show the chord.

### Split Zone motion

Under **Motion** a **Split Zone** can show where each note goes: a line from each key held up to the zone
that takes it (**Lines**), the zone's band flashing as it takes a note (**Band flash**), its channel and
transposition thrown up ("ch1 −12", **Channel thrown**), and the key a transposed note lands on, ringed
in its zone's colour (**Landing**). It can show the zones themselves: the split points marked in the band
strip, ready to drag (**Edges**), each zone's keys tinted its colour (**Tint**), and each band counting the
notes it is playing (**Counts**). **Demo** moves it by itself in Preview: notes played across the zones by
a hand drawn as one (**Play**), or the split point between two zones dragged back and forth
(**Split**). The Demo's notes and splits are drawn only and nothing is sent; press a key, or grab a split
point, and it waits for you, two seconds after you let go it moves again. All of it plays in Preview and
the exported plug-in, never on the canvas while you edit, and the Demo never in a plug-in; under reduced
motion nothing moves, and the edges, the tint and the lines still show the split.

### Constraint motion

Under **Motion** a **Constraint** can show its rule at work: an arrow on each bar the rule pushed, the way
it went (**Push**), a sum's members stacked to their total along the foot (**Stack**), light along the
chain from the bar that moved to the others (**Chain pulse**), and the rule's badge flashing as it acts
(**Badge flash**). It can show the bars: each bar's height before a move left as a line, fading
(**Ghosts**), the bar a hand drives glowing (**Glow**), and each bar's change written over it, in
hundredths (**Deltas**). **Demo** drags the bars by itself in Preview: the first bar swung up and down by a
hand drawn as one, the others answering by the rule (**Drag**), or each bar taken in turn (**Cycle**). The
Demo's bars are drawn only and nothing is sent; drag a bar and it waits for you, two seconds after you let
go it moves them again. All of it plays in Preview and the exported plug-in, never on the canvas while
you edit, and the Demo never in a plug-in; under reduced motion nothing moves, and the stack still shows
the shares.

### Numpad motion

Under **Motion** a **Numpad** can show its keys being pressed: a key flashing (**Press flash**), a ring
spreading from it (**Ripple**), and the digit typed flying up to the readout (**Digit flight**). It can show
its readout at work: a cursor blinking after the entry while you type (**Cursor**), the readout flashing as
Enter commits, and shaking when a value is refused (**Commit flash**), the committed value rolling in a
digit at a time (**Roll**), and a bar under the readout of where the value sits between Min and Max
(**Range**). **Demo** types by itself in Preview: values and Enter, typed by a hand drawn as one
(**Type**), or a value out of range, refused, cleared and typed again (**Mistype**). Every press goes
through the pad's own rules, so the Demo shows what the pad would do; but it is drawn only and nothing is
sent. Press a key and it waits for you, two seconds after you let go it types again. All of it plays in
Preview and the exported plug-in, never on the canvas while you edit, and the Demo never in a plug-in;
under reduced motion nothing moves, and the range still shows where the value sits.

### Panic motion

Under **Motion** a **Panic** button can show itself armed: hazard stripes running round its border
(**Hazard**), a beacon glowing slowly round it (**Beacon**), and a tick for each of the sixteen channels,
lit for those it will silence (**Scope ticks**). It can show itself firing, since the silence it makes is
invisible: a shockwave spreading from it (**Shockwave**), the channels lit one after another as it sends
to each (**Sweep**), and a tick and "sent" after, fading (**Sent tick**). **Demo** runs a fire drill in
Preview: the button pressed now and then by a hand drawn as one (**Drill**), drawn only, nothing sent.
Press it for real (that is sent) and it waits for you, two seconds after it drills again. All of it plays
in Preview and the exported plug-in, never on the canvas while you edit, and the Drill never in a plug-in;
under reduced motion nothing moves, and the scope ticks still show what it reaches.

### Touch strip motion

A **Ribbon** in its flat style is a touch strip, and a finger on a strip lands at a place rather than
turning something. Under **Motion** it can show where: rings spreading from where a finger lands (**Touch
rings**), the finger's trail as it slides, fading (**Trail**), and a glow under the finger while it touches
(**Glow**). The wheels' lights and readouts that fit a strip fit it too: **Bend light**, **Rail**, **LEDs**
in a row beside it, the value as a **MIDI value**, and the value thrown up as the finger lifts (**Throw**).
**Demo** touches it by itself in Preview: a finger landing at one place after another (**Tap**), or
sliding all the way up and back (**Sweep**). It moves what is drawn and sends nothing; touch the strip and
it waits for you, two seconds after you let go it plays again. All of it plays in Preview and the exported
plug-in, never on the canvas while you edit, and the Demo never in a plug-in; under reduced motion nothing
moves, and what shows the value still does.

### Label motion

A **Label**'s words already take the text effects of the **Animation** tab: typed in, exploded in, rolled
through a reel as the panel opens, or swapped as they change (a script writing them, or a control they
show). Under **Motion**, on its **Label** tab, a Label can also draw on its words: an underline drawn on as they arrive and each
time they change (**Underline**), a highlighter swept on behind them (**Marker**, its colour your own), a
caret blinking after the last letter (**Caret**), and words too long for the label scrolled across and
back, resting at each end (**Marquee**: the words stay on one line). **Demo** changes its words by itself
in Preview, one after another (**Words**, from **Demo words**, or a few of its own) or typed a letter at a
time and taken back (**Type**), so what plays as they change plays. A Label takes no hand, so what takes
the Demo over is words written to it by a script; two seconds after the last, it carries on. All of it
plays in Preview and the exported plug-in, never on the canvas while you edit, and the Demo never in a
plug-in; under reduced motion nothing moves: the underline and the marker are drawn whole, the caret stays
lit, and a marquee rests at the start of its words.

### Combobox motion

A **Combobox**'s shown option takes the text effects of the **Animation** tab as the choice changes:
rolled, pushed, crossfaded or decoded in. Under **Motion**, on its **Combobox** tab, it can show its list opening: the arrow turned
over while the list is open (**Arrow turn**), the list dropping open from the box, its rows one after
another (**Drop**), the highlight one block gliding from row to row under the pointer and the keys
(**Glide**), and the box flashing as a choice lands (**Pick flash**). It can show where the choice is: a
dot for each option along its foot, the chosen one lit (**Dots**, up to twelve options), or its place
counted on the corner, 3/8 (**Count**). **Demo** chooses by itself in Preview now and then, the next option
in turn (**Step**) or any other (**Jump**): drawn only, nothing sent. Open the list and it waits for you,
two seconds after it closes it chooses again. All of it plays in Preview and the exported plug-in, never on
the canvas while you edit, and the Demo never in a plug-in; under reduced motion nothing moves, and the dots
and the count still say where the choice is.

### Listbox motion

A **Listbox** already has motion of its own: under **Interaction**, **Hover anim** plays on the row under the
pointer (**Glow**, **Slide**, **Scale**, or each row's icon shown only there, **Icon reveal**); under
**Selection**, **Animate** glides the bar to the new pick; under **Scroll & navigation**, a **Smooth**
**Scroll** glides to the pick rather than jumping; and the **Fade edges** flag under **Rows** fades the rows
where the list goes on. Under **Motion** it can also flash the picked row as the pick lands (**Pick flash**), keep the
picked row breathing while it is picked (**Pick pulse**), and bring its rows in one after another as the
panel opens (**Cascade**). **Demo** browses it by itself in Preview: the highlight walked down the list, a
row picked now and then, the list scrolled with it (**Browse**), or any other row picked now and then
(**Jump**): drawn only, nothing sent. Point at the list and it waits for you, two seconds after the pointer
leaves it browses again. All of it plays in Preview and the exported plug-in, never on the canvas while you
edit, and the Demo never in a plug-in; under reduced motion nothing moves, and the pick still shows.

### Text input motion

A **Text input** is a field the browser draws, so its motion is drawn round it. Under **Motion**, on its
**Text Input** tab, it can show that it has the keys: a ring round it (**Focus ring**) and a line drawn on under it (**Focus line**),
and its name (the placeholder, which hides once there are words in the field) floated above it while there
are (**Float name**). It can show the typing: its edge flashing at each key (**Key flash**), the count of
letters at its right end (**Count**), and the field flashing as Enter commits it (**Commit flash**).
**Demo** types into it by itself in Preview, a letter at a time and taken back (**Type**), or sets one name
after another (**Words**), from **Demo words** or a few patch names: drawn only, nothing sent, since only a
commit sends. Click into the field and it waits for you, two seconds after you leave it it types again.
All of it plays in Preview and the exported plug-in, never on the canvas while you edit, and the Demo never
in a plug-in; under reduced motion nothing flashes or moves, and the ring, the line, the name and the count
show at once.

### Number and Range motion

A **Number** (a value between a − and a +) and a **Range** (two of them, low and high) share one **Motion**
section, on the tab called **Number** or **Range**. As the value changes the field can flash (**Field flash**), the old number float away the way the
value went, up as it rises and down as it falls (**Old value**), and the field's edge on that side glow
(**Edge glow**): all drawn round the field, which in Preview is a field you can type a number into. A step
can flash the − or + it went by (**Step flash**) and throw the change up from the field, +1 or −3
(**Throw**); a bar along the foot shows where the value sits between Min and Max, or the span from low to
high (**Bar**). **Demo** moves it by itself in Preview, counting a few steps up and back (**Count**: a
Range's ends spread and close) or wandering a step or three either way (**Wander**): its numbers are drawn
in the fields and nothing is sent. Press it and it waits for you, two seconds after you let go it moves
again. All of it plays in Preview and the exported plug-in, never on the canvas while you edit, and the
Demo never in a plug-in; under reduced motion nothing moves, and the bar still shows where the value is.

### Progress bar motion

A **Progress bar** in its **Original parts** (Core, Form) has a **Motion** section of its own, on its
**Progress** tab: stripes
running along the fill (**Stripes**), a light sweeping along it now and then (**Shimmer**), the bar
flashing as it fills (**Done flash**), a mark at each quarter lit as the fill passes it (**Marks**), and the
percentage riding at the fill's end on a chip of its own (**Percent**). They draw on the bar's own fill, a
track or a row of segments, so a set that draws the bar as a device refuses them. **Demo** fills the bar by
itself in Preview, loading unevenly, holding full and starting again (**Load**), or a quarter at a time
(**Stages**): it is the bar's level, as a meter's **Test signal** is, so any drawing shows it, and a value
given to the bar takes it over. All of it plays in Preview and the exported plug-in, never on the canvas
while you edit, and the Demo never in a plug-in; under reduced motion the stripes stand still and nothing
flashes or sweeps, and the marks and the percentage still say how far it has got.

### Shape motion

A **Shape**'s **Motion** section moves it by itself: its outline drawn on as the panel opens (**Draw
on**), dashes marching round it (**March**), a bright trace running along it (**Trace**), turning slowly
about its centre (**Spin**), rings of its outline spreading from it (**Ripple**), and a glow breathing
about it (**Glow**). **Demo** takes it through other kinds in Preview, a circle, a triangle, a hexagon and
a star, and back to its own (**Morph**); a change written to the shape takes it over. A Shape with any of it
on is drawn live rather than folded into the panel's still background. All of it plays in Preview and the
exported plug-in, never on the canvas while you edit, and the Demo never in a plug-in; under reduced motion
nothing moves and the outline is whole.

### Tab container motion

A **Tab container**'s **Motion** section moves it as its page changes: a bar sliding along the strip to
the tab showing (**Slide**), the new tab flashing (**Flash**), a ring spreading from it (**Ring**), the
page sliding in from the side it went (**Slide in**) or fading in (**Fade in**), and its name thrown up
over it (**Name**); **Dots** puts a dot per page along the page's foot, the one showing drawn long. The bar,
the flash and the dots take the **Accent** colour. **Demo** pages through it by itself in Preview (**Tour**):
the pages are drawn, never sent, and a hand on the container takes it over. A container with one page
refuses all of it, and one whose strip is hidden refuses what plays on the strip. All of it plays in Preview
and the exported plug-in, never on the canvas while you edit, and the Demo never in a plug-in; under reduced
motion nothing slides, flashes or comes in, and the bar and the dots still say which page shows.

### Scroll area motion

A **Scroll area**'s **Motion** section moves it as it scrolls: the content gliding to where the wheel or
the bar takes it (**Glide**), giving a little past an end the wheel pushes on and springing back
(**Spring**), and fading out at an edge with more past it (**Fade**); the thumb lit while it moves
(**Light**), how far it has got as a percentage in the corner (**Readout**), and a chevron at the far edge
saying there is more until it is first scrolled (**Hint**). The light and the chevron take the **Accent**
colour. **Demo** moves the content by itself in Preview, a view at a time and back as a page key would
(**Browse**), or slowly end to end (**Drift**): where it is drawn, never sent, and the wheel or a hand on
it takes it over. An area whose content all fits refuses all of it. All of it plays in Preview and the
exported plug-in, never on the canvas while you edit, and the Demo never in a plug-in; under reduced motion
nothing glides or springs and the chevron stands still, and the fade, the readout and the chevron still say
where it is.

### Image motion

An **Image** has a **Motion** section of its own, on its **Image** tab: the picture slowly zooming and panning across
(**Drift**), developing from grey, soft and pale to itself as the panel opens (**Develop**), wiped on from
its left edge (**Reveal**), a sheen sweeping across it now and then (**Sheen**), and the picture tilting
toward the pointer with a glare where it is (**Tilt**). **Demo** shows the tilt by itself in Preview, a hand
going round over the picture (**Look around**); moving the pointer over it takes over. An Image with no
picture refuses all of it, and one with any of it on is drawn live rather than folded into the panel's still
background. All of it plays in Preview and the exported plug-in, never on the canvas while you edit, and the
Demo never in a plug-in; under reduced motion the picture is as it is, whole and flat.

### Group and Container motion

A **Group** and a **Container** share a **Frame** section of motion, on the tab of that name: a light running round the border
(**Trace**), brackets drawn in at the corners as the panel opens (**Brackets**), the border glowing and
breathing (**Glow**), the frame lit while a hand is on something inside it (**Lit**), and what it holds
arriving one after another as the panel opens (**Cascade**), in reading order. They take the section's
**Accent** colour, which follows the control set's accent until you choose one. **Demo** moves a light from
one control inside to the next by itself in Preview (**Spotlight**); a hand on anything inside takes over.
One that holds nothing refuses Cascade and the Demo. All of it plays in Preview and the exported plug-in,
never on the canvas while you edit, and the Demo never in a plug-in; under reduced motion nothing moves, the
brackets are whole, and the frame is still lit while a hand is inside it.

### Menu Bar motion

A **Menu Bar**'s **Motion** section, on its **Menu bar** tab, moves its titles: a line sliding along the
bar to the title that is lit, the one under the pointer, the one the keyboard is on or the one whose menu
is open, and fading when none is (**Slide**); the title whose menu opens flashing (**Flash**); and a ring
spreading from it (**Ring**). They take the bar's **Accent**, or its **Lit** colour while Accent is empty.
**Demo** lights the titles in turn by itself in Preview, as if each were opened (**Tour**): drawn, never
opened, nothing run; pointing at the bar, or a hand or a key on it, takes it over. A bar with no title that
can be picked refuses all of it, one with only one refuses the Tour, and one whose **Lit title** is
**underline** refuses Slide, since the lit title is underlined already. All of it plays in Preview and the
exported plug-in, never on the canvas while you edit, and the Demo never in a plug-in; under reduced motion
the line jumps to the title rather than sliding, and nothing flashes or spreads.

### Curve Display motion

A **Curve Display**'s **Motion** section, on its **Curve** tab, moves the curve and its dots. On any
curve: **Draw on** lets the curve out from the left as the panel opens, its fill with it; **Morph** eases a
new shape in over the milliseconds you give it, and **Ghost** leaves the old one faintly for a moment (a
shape is a filter's type and slope, an equaliser's kinds of band, a waveform: a cutoff moving is not a
change of shape); **Line glow** lights the line while the curve is changing. Under the hand: **Grow**
makes the dot under the pointer bigger, and bigger again while it is held; **Ripple** spreads a ring from
a dot as it is taken; **Guides** draws lines from the dot in hand to both axes; **Drag readout** writes
where that dot is beside it.

What only one kind of curve can show is offered while **Draws** is that kind. A filter: **Peak glow**
lights the peak by how much resonance there is, **Cutoff line** drops a line from the cutoff with its
frequency at the foot, **Stop band** shades what the filter cuts away. An equaliser: **Band lit** draws
the band in hand as its own bell under the curve, **Gain thrown** throws its gain in dB up from the dot as
it is let go, **Flat tick** marks the 0 dB line as a band crosses flat. A waveform: **Scroll** runs it
through the display, **Scan dot** rides a dot along it, **Level breath** swells its shading as the level
changes.

**Demo** moves what is drawn by itself in Preview: **Sweep** a filter's cutoff and resonance, **Band
tour** each band of an equaliser lifted and dropped in turn, **Shape cycle** a waveform through its
shapes. Each moves one kind of curve and does nothing on another. A Demo is drawn only: the display's own
values stay where they are, a control it follows is never moved, and nothing is sent. Take a dot and the
Demo stops; a moment after you let go it carries on. The presets are in the library under **Curve
Display**; one for a filter is refused on an equaliser, with the reason, and so on, and what plays under
the hand is refused on a display that is not **Editable** or shows no **Dot**. All of it plays in Preview
and the exported plug-in, never on the canvas while you edit, and a Demo never in a plug-in. Where the
system asks for reduced motion (on Windows, with **Animation effects** off) nothing moves and no Demo runs,
and what only says where the curve is stays: the stop band, the cutoff line, the peak's light, the band in
hand's bell, a grown dot, the guides and the drag readout.

### An envelope's axes

An **Envelope** draws its shape and, until asked, nothing about what the shape is measured in. On
its **Envelope** tab, under **Axes**, turn **Names** on and it writes two things in the corners of
the plot: the level's name top left, and bottom right the time's name with what the whole axis
stands for, "Time · 1000 ms". **Time** and **Level** are the names, **Span** the number and
**Unit** the word after it; an empty name is left out, and the span stands alone. The span is a
readout only: it does not change the shape. A script sets the same five with `envelopeShowAxisLabels`,
`envelopeXLabel`, `envelopeYLabel`, `envelopeTimeMax` and `envelopeTimeUnit`.

### A curve display

A **Curve Display** (**Insert > Layout & Display > Curve Display**) draws a frequency response,
of one filter or of an equaliser, or an oscillator's waveform. A filter's first: flat where the sound passes, falling away where it is cut, with a peak at the cutoff that
grows with the resonance. It is the picture a synth's own screen shows above its filter knobs.

It holds no value a synth hears. On its **Curve** tab, under **Follows**, point it at the controls
that do:

- **Cutoff** and **Resonance**: a knob or slider each. The curve moves as they move, whoever moves
  them: your hand, a script, or the synth answering back.
- **Type**: a combo box, radio group or other selector. The label of the chosen entry is read for a
  type and a slope, so "LP 24", "High Pass", "BPF 12" and "Notch" all work as written. What a label
  does not say stays as the tab's own **Type** and **Slope** set it.

In Preview, drag the dot: sideways moves the linked Cutoff control and up and down the linked
Resonance control, and they send whatever they are bound to, as if you had turned them. Hold Shift
for a tenth of the movement. Nothing jumps when you press: the dot moves from where it is. With no
control linked, the dot moves the display's own **Cutoff** and **Resonance**, which is all it shows
on the canvas while you are editing. Preview is a rehearsal, so leaving it puts those two back; in
an exported plugin they stay where the dot was left. Turn **Editable** off for a display that only
shows.

The curve is a textbook filter, low-pass, high-pass, band-pass or notch at 12 or 24 dB per octave.
It is not a model of your synth's filter, and no synth says where a cutoff of 64 sits in hertz. So
the left and right edges of the plot are yours to set, under **Scale**: **Lowest** is where a
cutoff control at its minimum sits and **Highest** where it sits at its maximum. Take them from the
synth's manual if the readout in the corner should match the instrument, or turn **Readout** off.
**Peak** is how tall full resonance is drawn.

Set **Draws** to **Equaliser** and the same control draws an equaliser instead: several bands
added together, shaded up and down from the 0 dB line, with a numbered dot for each band. Under
**Bands**, each band is a **Low shelf**, a **Bell** or a **High shelf** with a frequency, a gain
(0.5 is flat) and, for a bell, a width; **+ Add** adds one and the cross removes one. Under its
three numbers each band has three pickers, for the controls its frequency, gain and width follow.
In Preview, press on a band's dot and drag: sideways moves its Frequency control and up and down
its Gain control, and the corner reads out that band's frequency and gain while you hold it. A
bell's dot is at its peak; a shelf's is at its corner, half way to its gain, where its curve is.
A press between the dots takes hold of nothing. **Range**, under **Scale**, is how many dB a band
boosts at full gain and cuts at none: take it from the instrument, 15 for an equaliser of plus and
minus 15 dB. A shelf's corner and a bell's width are textbook shapes too, as the filter's are.

Set **Draws** to **Waveform** and it draws an oscillator instead: a sine, triangle, saw, square,
pulse or noise, as many **Cycles** of it as you ask for. **Width** is a pulse's width and a
triangle's lean (0.5 is even; towards 1 it becomes a rising saw); the other shapes have none.
**Level** is how tall it is drawn. Under **Follows**, **Shape** takes a selector and reads the
chosen entry's label, so "Saw", "SQR", "Tri" and "PWM" work as written, and **Width** and
**Level** take a knob or slider each. In Preview the dot sits on the top of the wave: sideways
moves the Width control and up and down the Level control. The picture is the textbook shape, not
a recording of the synth's output.

The keys do what the pointer does. Tab to the display in Preview and the arrows move the dot:
left and right its first value, up and down its second, a hundredth of the plot a press and a
tenth with Shift. A linked control moves by at least one of its own steps, and sends. In an
equaliser the arrows move band 1 until a number, **1** to **9**, chooses another, and **[** and
**]** narrow and widen a bell, which no drag does. **Home** and **End** take the first value all
the way down and up. A screen reader hears the display as a slider and its value in words, "Cutoff
1.26 kHz, resonance 30%"; with **Editable** off it is a picture, and Tab passes it by.

A script can do all of this: `curveDisplayMode`, the links by the controls' names
(`curveDisplayCutoffSource`, `curveDisplayWaveWidthSource`, and `curveDisplayBandSource` for one
band's frequency, gain or width), and every value the tab has. The scripting manual lists them.

A control set draws it as it draws an envelope: the set's accent for the curve, its field colour
behind, and a line as heavy as the set's other drawing.

### Importing artwork

If you design your panel in a drawing program, CEditor can build it from the drawing.

1. In the drawing, put a layer (or group) called **components**. In it, draw a rectangle, circle or
   ellipse wherever a control should go. Name each one after what it should become — knob, slider,
   button, toggle, led, label, display, meter or menu — or give it a colour that stands for one.
2. Everything else in the drawing becomes the panel's background picture.
3. Choose **File → New Panel from Vector Artwork...** (or **from Photoshop Artwork...**). Vector
   artwork is an SVG, a PDF, or an Illustrator file saved with **Create PDF Compatible File**
   (Illustrator's default).

The Console lists what CEditor guessed and what it skipped. When the drawing changes, **Update Panel
from Vector Artwork...** moves the controls whose placeholders moved and adds new ones; it never
removes controls, and it shows you what will change first. Photoshop layer styles, masks and
adjustment layers are not drawn.

A PDF or an Illustrator file keeps the names of its top-level layers and nothing below them, so put
the placeholders in a top-level layer called **components** and give each its colour: CEditor types
them by colour and shape, and you rename the controls afterwards. A file with several artboards asks
which one to read.

### A panel made in Ctrlr

**File → New Panel from Ctrlr Panel...** opens a panel made in Ctrlr as a new CEditor panel. It reads
every form a Ctrlr panel comes in: a `.panel`, a `.bpanelz` or `.bpanel`, and a program or plug-in
Ctrlr exported (an `.exe`, `.dll`, `.vst3`, `.so` or `.dylib`), which carries its panel inside it.
The panel comes across in three parts:

- Its **MIDI map** becomes a new device profile, one parameter for each control that sends a message
  of its own: a CC, an NRPN, a pair of CCs, or a SysEx message — with its address, its channel and its
  checksum, of whichever kind Ctrlr writes. A value that goes through a formula
  (an offset, a signed value, a list whose rows send their own numbers) is worked out the way Ctrlr
  works it out. Each parameter sends the bytes the Ctrlr panel sent, value for value. The profile is
  saved with your other profiles, under the Ctrlr panel's name; importing the same panel again makes a
  second profile rather than replacing the first.
- Its **controls** are placed where they were, at their size and in their colours, each bound to its
  parameter: knobs, sliders, buttons, switches, lists, labels, LCD displays and keyboards. Controls
  inside a group or on a tab page are placed inside it, on their page; captions become labels
  attached to their control; Ctrlr's layers become the panel's layers, and the ones that started
  hidden start hidden. Knobs, sliders and buttons drawn from a strip of pictures draw from the same
  pictures, and the panel keeps its background picture — when the file carries them.
- Many panels send a control's MIDI from **Lua** rather than from the control itself. For each such
  control, the import runs its Lua, in CEditor's own Lua against a stand-in for Ctrlr, through every
  value the control can take, and records what it sends. Where those bytes follow from the control's
  value, it becomes a parameter of the profile like any other, checked to send exactly what the Lua
  sent, value for value. A control whose Lua also reads other controls (a mode switch, a mute) is
  learned with those as the panel loads, and the note says which it reads. The panel's Lua runs in a
  sandbox while it is learned: it cannot reach your files, start programs or load anything from disk.
- The rest of the **Lua** does not run in the new panel. Each method is kept, as text, in the panel's
  notes (**Ctrlr Lua**), with the hooks that call it, marked by what porting it takes: value and MIDI
  logic that maps onto CEditor's scripting, panel logic, or drawing, which has no counterpart.

Not everything converts, and what does not is listed, by name and with the reason, in the Console
and in the note **Ctrlr import**: a control whose Lua moves other controls or sends something
different depending on the rest of the panel, a program change, a message that sends several SysEx
messages at once, a picture the file does not carry. Such a control is placed, and sends nothing
until you give it a script or a parameter. Some panels keep their Lua in files beside the panel
rather than in it; the import is given only the panel, so those methods are listed as not read. Fonts, the look of the controls and anything
Ctrlr drew with Lua will look different: the aim is a panel that works and that you can restyle,
not a copy of the original's look. The new panel is not saved until you save it.

### Importing a control you drew

A knob, a fader or a switch drawn in a drawing program can become a control of its own, with every
part of the drawing still a layer you can change.

1. Draw the control. Name the parts that move: **pointer** (or indicator, needle, rotor) turns with
   the value; **fader** (or thumb, handle) slides along the layer called **track**; **lamp** (or led,
   light, on) shows when the value is on, **off** when it is off, and **pressed** while it is held.
   A layer named **pivot** marks where a pointer turns; without one, it turns about the middle of
   the knob it sits on. A pivot named after a turning layer as well (**pointer shadow pivot**) marks
   where that one layer turns. Pictures of a turning layer drawn as it looks turned, named with
   their angle (**pointer reflection at 27**, **at -27**), become one layer of frames: it shows the
   one for the knob's angle, mixed into the next as the knob turns. A name counts inside a group's
   name too.
2. Choose **File → New Component from Vector Artwork...** or **New Component from Photoshop Artwork...**.
   From a PDF or an Illustrator file, name the moving parts as top-level layers (**pointer**,
   **cap**, **lamp on**): those are the names the file keeps.

The control opens in Forger (components), ready to use and to change:

- **From SVG, PDF or Illustrator** (Illustrator, Inkscape, Affinity Designer, Figma, Sketch), every shape is a vector
  layer, with its colours, gradient (on its fill and its outline), pattern, outline and opacity. Text
  stays text. A shape cut by a clip path is cut for good and stays a vector; a mask, or a clip on
  text, a picture or an outlined shape, becomes the layer's own mask. Pictures linked from the SVG
  are read from beside it.
- **From Photoshop** (and GIMP, Krita, Affinity Photo, Photopea, Procreate), every pixel layer is a
  picture layer with its opacity and blend mode, and every shape layer a vector layer, its paths,
  fill and stroke editable. Layer masks and vector masks stay masks, on or off as they were. Drop
  shadows and outer glows stay shadows you can change; a shape layer's other styles become its own
  fill, outline, inner shadows and bevel, and a picture's are drawn into it, close to Photoshop's.
  Adjustment layers are applied to the layers under them. Text layers stay text where the file says
  their size and colour.

**A picture layer's colour.** Select a picture layer and the look bar shows its **Colour**; the
dock's **Colors** tab opens on it (**Editing: skirt › Colour**). The colour the picture was drawn in
becomes the one you pick, and every other pixel keeps its proportion to it, so its shading, a
highlight painted into it or a printed scale stays as drawn. A part made with the Blender add-on is
worked out again in the new colour, with its shading and highlights, as Blender would light it. A colour from the control set's roles
links it to the set, as for a fill. Beside the picker, **Drawn** is the colour it was drawn in and
**Now** the one it has; **Pick from the picture** shows the picture to click the colour that is to
change (for a picture of more than one colour, which then changes as a whole), and **Back to as
drawn** gives it its own colours again. A layer of frames changes all its frames together. Light
(a layer that multiplies, adds or dodges, or one named shading, highlights, shadow, reflection or
shine) has no colour of its own: the look bar and the dock say so and offer **Edit skirt's colour**
for the layer it lights. The **Layers** list marks each layer **Picture**, **Frames** or **Light**.

### A 3D part

A **3D part** is a knob CEditor renders itself, with no other program: a small scene of objects,
each with a shape, a material and a motion, lit by the control set's lamp and seen from straight above.

1. Choose **3D** in the tool strip under the canvas and drag a square on the canvas (a click places
   one 64 pixels across). It starts as a knob: a skirt that stays put, a body and a knurled metal top
   that turn, and a pointer.
2. The **Layers** list shows the 3D part with its objects under it, each with what it does: **stays**,
   **turns · round** (a turned body: its ridges turn and its light stays where the lamp is) or
   **turns** (anything else, rendered every 27 degrees). Click one to edit it in the dock's **3D** tab.
3. In the **3D** tab: its **Name**; **With the Value** (Stays, Turns or Lamp); its **Shape**: a
   **Turned Body** (Side smooth, knurled or fluted, Ridges, Depth, Diameter, Height, where it Stands,
   Taper, a Top flat, inset, domed or dished), a **Block** (Width, Length, Corner, Height) or a
   **Pointer** (a line, a bar, a dot or a chicken-head); and its **Material**: Finish (spun, brushed or
   polished metal, gloss or satin plastic, rubber), **Colour** and Roughness. **Add Object** copies the
   one selected; **Remove** takes it away.

A change of shape, finish or motion renders the part again: about a second with a graphics card,
several without one (the status line in the 3D tab says how long, and the picture there until then
stays). A **colour** changes at once, picked in the **Colors** dock: the part is worked out again in
the new colour, lit as it was, as a knob modelled in Blender is. Moving the 3D part moves what it made;
resizing it renders it again. The component's value turns it; in a new component it gets a grab area
to turn it by. What it makes is ordinary layers, so the Player and an exported plug-in draw it with
no 3D at all. It draws as Blender's real-time renderer does, not as its ray tracer: no light bounces
from one part onto another.

**From a model.** **File → New Component from 3D Model...** opens a glTF file (`.glb`, or a `.gltf`
with the files it names beside it), which Blender writes with **File → Export → glTF 2.0** and most 3D
programs can too. It makes a component whose 3D part is the model's objects: each moves by its name,
as everywhere else (**pointer** turns, **lamp** lights, everything else stays put), and takes its
colour, metalness and roughness from the file; the 3D tab changes them, and its motion, but not its
shape. An object named **panel** (or ground, floor, backdrop) is the surface it stands on: the panel
the control is placed on stands in for it. The file's camera and lights are not used, nor its
textures. **Replace Model...** in the 3D tab reads a new version of the file and keeps what was set on
each object of the same name. For a knob that must look exactly as Blender's own renderer draws it,
use the add-on below instead.

### A control drawn in Figma

The **CEditor Export** plugin saves a Figma frame as an SVG with every layer's name kept. It comes
with CEditor, in `tools/figma-plugin` beside the program; in Figma choose **Plugins → Development →
Import plugin from manifest...** and pick `manifest.json` there, once.

1. Select the frame, component or component set that is the control, and run **CEditor Export**.
   Its window lists each layer and what it will do in CEditor (turns with the value, shown when on,
   stays put), and warns about a layer with Figma's own name (**Ellipse 12**) and about effects.
2. With **Variants as states** on, a component set's variants become the control's looks: the one
   whose property says on (**State=On**, **On=true**) is shown when on, off when off, pressed while
   held. **Keep text as text** keeps text editable. **Flatten effects into pictures** keeps drop
   shadows and blurs, which CEditor does not draw from an SVG, by saving each layer that has one as a
   picture of it.
3. Choose **Save SVG for CEditor**, then in CEditor **File → New Component from Vector Artwork...**
   (or **New Panel from Vector Artwork...** for a frame with a **components** layer).

### A knob modelled in Blender

A knob, a fader or a switch modelled in Blender comes in the same way, every part a layer, through a
small add-on that comes with CEditor.

1. Install it once. In Blender (3.0 or later, from blender.org), choose **Edit → Preferences →
   Add-ons → Install...** and pick `tools\blender\ceditor_layers.py` in CEditor's folder.
2. Name the objects as for a drawing: **pointer** turns with the value (model it pointing straight
   up, the middle of its travel); **rotor** is a round cap whose grip turns while its light stays;
   **lamp** lights; **fader** slides. Everything else stays still. The object the control sits on
   is the **panel** (or ground, floor, backdrop); without one, a plane is put under the control
   while it renders, to catch its shadow.
3. Choose **File → Export → CEditor Layers (.psd)**, or **Export for CEditor...** on the CEditor
   tab of the 3D Viewport's sidebar, which also lists what each object will do. Then, in CEditor,
   **File → New Component from Photoshop Artwork...**.

Each object comes in as its colour, with its shading multiplied over it and its highlights added:
change a part's colour (see [Importing a control you drew](#importing-a-control-you-drew)) and it is
lit as Blender would light it in that colour, its edge included: the add-on writes the light on each
part beside it, and CEditor works the part's shading and highlights out again with the new colour. A
metal's reflections are its colour: a metal cap's glint, and the pointer's reflection in it, take its
new colour. So does the light a part that stays put throws on what is beside it: a red skirt casts
red on the panel by it, and a brass cap a warm light on the skirt under its rim. The shadow
on the panel is a layer. The pointer is rendered turned every 27 degrees, and so are its shadow and its
reflection in the parts under it: each comes in as one layer of frames that turns with the value
and shows the frame for the pointer's angle, the two either side mixed, so the side of the pointer
towards the light stays lit, and a metal cap mirrors it, as it turns. The shadow turns about a point of its own beside the axis, so it stays on the
side away from the light whichever way the pointer points. Blender's camera looks straight down
(the scene's own, when it is orthographic).

A lamp's glow is a layer of its own, and so is its light on the panel; in a switch or a button they
show when the switch is on, and on a knob they light with a value of their own, **Lamp**, which the
panel sets with a binding or a script. The **Interact** card lists it under **Set by the panel**,
with the layers it shows and whether it starts on or off; its **Value From** can make it follow a
knob or slider on the panel instead, on once that is past half way. Light on the panel brightens whatever panel the control is
put on in proportion, as light does, a little on a dark panel and a lot on a light one. And CEditor
mixes the knob's outline with the colour under it as Blender does, so it looks right on a panel of
any colour, or on a plate filled with one. **For this panel** in the export (on by default) lights a
lit lamp's outermost pixels as on the scene's own panel.

### Layer masks

A mask says how much of a layer shows: white shows it, black or clear hides it, grey shows it
partly. In Forger's **Layers** list a masked layer shows its mask beside its own
thumbnail. Click the mask to edit it in the dock's **Mask** tab; Shift-click it to turn it off and
on (it is struck through while off). The link between the two says whether the mask moves with the
layer; click it to unlink, and the mask stays put while the layer moves under it, as a pointer
turning behind a fixed window does.

In the **Mask** tab:

- **Enabled** and **Invert** turn the mask off, or show the layer where the mask is clear instead.
- **Linked to Layer** is the same link. **X %**, **Y %**, **W %** and **H %** place the mask: in %
  of the layer while linked, in % of the component while not. **Fit to Layer** puts it back over
  the whole layer.
- **Add Mask** gives a layer a mask that shows all of it, to size from there. **Load Image...** uses
  a picture: its transparency, or for a picture without any, its brightness. **Mask With Layer**
  uses another layer's outline, as a clipping mask does; that layer stays as it is, so hide it when
  it should only mask. **Delete Mask** removes it.

### Rendered layers

A layer can be drawn as a lit object instead of from its fill and stroke: the picture a knob's
rendered plate, a fader cap, a key or a meter's housing draws on the panel, lit by the set's lamp.
Select the layer and open the dock's **Render** tab (in Forger (components) only):

- **Look**: Flat, or Rendered. Rendered turns the layer's fill on: its colour is the body's.
- **Shape**: a **Turned Body**, round, the size of the layer's larger side (a knob, a lamp), or a
  **Block** the layer's box (a key, a fader cap, a housing).
- A turned body's **Profile** (smooth, knurled, fluted), **Ridges**, **Depth**, **Taper**, **Height**
  and **Top**; **Light Stays Put** makes its ridges turn with its rotation while its highlight stays
  where the lamp is, as a knob's plate turns with its value.
- A block's **Corner %**, **Height %**, **Taper %** and **Top** (flat, insert, ridged, dome, dish),
  and for a ridged top its **Ridges**, their **Depth** and which way they run.
- **Material**, **Top Material**, **Body Colour** (the layer's fill) and **Top Colour**.

Until its picture is made the layer shows its fill. An exported plug-in carries the pictures.

What moves is wired: a dial, a fader, a switch or a button, with its value, the area that takes the
mouse, and the layers that follow the value. A drawing with nothing named to move comes in as
layers only. The Console says what each name made, and what was drawn close to rather than exactly:
Photoshop's Bevel, Satin and some adjustments.

## 5. Connecting to your synth

### Devices and ports

CEditor talks to each synth through a **device**: a name, such as **mainSynth**, with a MIDI output
to send to, a MIDI input to listen to, and the device profile that describes the synth. Every binding
on the panel names the device it belongs to. A new panel uses **mainSynth**.

Set up the ports in either of two places:

- **Settings → MIDI** has a card for each device: **Send To** (the MIDI output), **Listen To** (the MIDI
  input) and **Device Profile** (see [Choosing a profile](#choosing-a-profile)). **Test** asks the instrument to say who it is, and reports **Instrument
  answered**, **Wrong instrument** or **No answer**. **Add A Device** adds another one, for a panel that
  controls several synths. Ports are read when the page opens; if you plug something in later, press
  **Rescan**.
- The **MIDI out** item in the status bar opens the dock's **Ports** tool, which has the same choices
  for the device you pick.

**Preview Only** means the messages are prepared but not sent anywhere; **No MIDI Input** means nothing
is received. The port choices are saved with the panel and with CEditor's settings. MIDI only works in
the desktop app.

Two kinds of output never leave CEditor, and they are listed after your computer's ports:

- **Simulated device** stands in for the synth when it is not connected. It answers from the device's
  profile: it keeps what your controls send, sends a patch back when the panel asks for one, and
  answers **Test**. It needs no input; its answers arrive on the device itself. It makes no sound,
  sends nothing unless asked, and knows only what the profile says. That makes it good for building
  and trying a panel, and no proof that the profile matches the real instrument. It does this for
  profiles that use Roland-style addresses, such as the GAIA SH-01 and SH-201. For other profiles it
  only answers **Test**, and only if the profile describes the synth's identity.
- **Internal cable 1** to **4** connect devices inside CEditor. What one device sends to a cable arrives
  on every device whose **Listen To** is that cable. Other programs cannot see these cables. To
  connect CEditor to another program on Windows, use a virtual MIDI port program such as loopMIDI;
  its ports then appear in the lists like any other.

### Binding a control

A control does nothing to the synth until it is bound. Select it and open the **Device** tab of the
properties panel (the cable icon). There are four ways to make a binding:

- **From the Device tool.** Open the dock's **Device** tool and choose the synth's profile. Select the
  control on the canvas, then click the parameter in the list. The control takes on the parameter's
  range and settings.
- **From the context bar.** For an unbound control, the context bar's **Device** button reads
  **Unbound**. Click it for a list of the device's parameters to choose from.
- **By MIDI learn.** Open the dock's **MIDI** tool. Turn a knob on the synth: it appears at the top as a
  chip. Drag the chip onto the control on the canvas.
- **By hand.** Press **Add** on the **Device** tab. Choose **Kind**: **Device parameter** (and enter the
  parameter's ID), or **MIDI control** for a plain MIDI message — CC, NRPN, RPN, aftertouch, program
  change — with its number and **Channel**. (Channel 0 listens on every channel and sends on 1.) For an
  ordinary 7-bit CC, set the control's **Behavior** range to 0–127, as whole numbers.

**Dry Run** prepares the message but does not send it — useful to check what would be sent. Bindings
made with **Add** or from the Device tool start with Dry Run **on**; switch it off to send. Bindings
made from the context bar or by MIDI learn start with it off.

**Binding status**, at the top of the Device tab, always says the next thing to do — "Dry Run is on",
"Output is Preview Only", "Edit mode. Turn on Preview…" — until it says **Ready to send**. **Last
received** shows the last message that came in from the synth.

### What happens when a control moves

In Preview, moving a bound control sends its message to the synth. When the synth sends a change back
— you turn its knob, or it sends a whole sound — the bound control moves to match, as long as the
binding's **Feedback** is on. Values that arrive
from the synth are not sent back to it.

When a panel opens and its device is connected, CEditor offers once to **Read the current patch** from
the synth, so the controls start at the synth's real settings. Reading changes nothing on the synth.

### Several synths in one panel

Each binding has a **Role** — the name of its device. Give the bindings for a second synth a different
role, say **drums**, add that device in **Settings → MIDI** and give it its own ports.

> **Not finished yet:** several tools work only with the device called **mainSynth**: the dock's
> Device tool, **Detect devices** and **Presets** in Interrogator (device profiles). A panel made with
> **New Panel from Device Profile** uses a device called **primary**; give it ports in Settings → MIDI.
> Note buttons and Panic only send when the panel uses exactly one device.

### Linking controls to each other

The dock's **Routes** tool links one control to another: moving the source moves the target, by a
chosen amount and curve. A route that ends at a parameter of the synth does not send anything yet —
bind the target control instead.

### A synth's arpeggio pattern

A custom component with an arpeggiator grid can edit a synth's own user arpeggio pattern. The GAIA
panel's grid does this: its READ PATTERN and SEND PATTERN zones bring the pattern from the synth and
write it back. Choose whose pattern on the grid's **Device** tab, under **Arpeggio Pattern**:
**Roland GAIA SH-01** or **Roland SH-201**. Then bind the grid's **Loop End Step** port to that
synth's End Step parameter. The pattern is read from and sent to that binding's device. The choice
belongs to this copy of the grid, not to its library component.

## 6. Describing a synth: device profiles

A **device profile** is the description of one synth: its parameters, with their names, ranges and
choices; the MIDI message that changes each one (CC, NRPN or SysEx); how the synth sends and receives a
whole sound in one go (a **dump**); and its banks of presets. With a profile, you bind controls by
choosing a parameter by name, and CEditor builds the right message.

CEditor comes with over a hundred profiles: a generic MIDI CC profile, the Yamaha AN1x, reface synths, MONTAGE, MODX, MOTIF, MOXF, MX and CP and YC stage keyboards, Roland synths
from the JD-Xi, INTEGRA-7 and FANTOM to the Boutiques and the TR drum machines, Novation's Peak, Summit, Bass Station II and Circuits, Moog's Sub 37, Subsequent, Matriarch, Grandmother and Muse, Korg's minilogue,
prologue and volca families, Sequential and Dave Smith Instruments synths from the Mopho to the Prophet-6, the Oberheim OB-6, OB-X8 and
TEO-5, the Waldorf Blofeld, Microwave, Microwave II/XT, Wave, micro Q, Pulse, Rocket and Streichfett, and Elektron's Digitone, Digitakt, Syntakt, Analog Four, Rytm, Heat, Octatrack, Tonverk and Model:Cycles and :Samples, Behringer's UB-1 Micro, PRO-800, JN-80, CZ-1 Mini, Spice and minis, Arturia's MiniFreak, MicroFreak, MatrixBrute and PolyBrute, and ASM's Hydrasynth and Leviasynth, most of them read out of the maker's
own MIDI documentation. All of them are marked experimental, and none has been
tried on a real instrument yet. [The device profile library](device-profile-library.md) lists them
and says what each kind covers. **File → Import Device Profile...** loads a profile from a file.

### Choosing a profile

Wherever you choose a profile (a device's card in **Settings → MIDI**, the top of the **Device** tool,
**File → Open Device Profile** and **File → New Panel from Device Profile**), the same window opens.
Type any part of the model, the brand or the family in the search box (**rd 88**, **prophet**), or
click a brand in the row beneath it; the busiest brands come first. The list starts with the profile
the panel was made for (**This panel**) and the ones you chose recently, then every profile by brand
and family. The pane on the right says what the one you are on can do: how many parameters, which
kind of message it sends, whether it can read the synth's sound back, recall presets, and recognise
the synth when it is connected, and which document it was read from. The arrow keys move through the
list, **Enter** chooses, **Esc** closes.

Older versions of a profile, and the profiles the test suite uses, are not listed: the first two
GAIA SH-01 profiles (15 and 40 parameters) gave way to the full one. A panel that still uses one shows
it as **This panel**, and **Show older and internal profiles** lists them all.

### The Device tool

The dock's **Device** tool shows the parameters of a profile. Choose the profile and the MIDI ports at
the top, search with **Search parameters**, and bind by selecting a control and clicking a parameter.
**Pull**, **Push** and **Live** set which way **Sync** copies values: from the synth to the panel, from
the panel to the synth, or both, all the time. **Scan presets** asks the synth for its preset names, and
**Interrogator (device profiles)** opens the profile beside the panel.

Some synths send a knob as two controllers, a coarse one and a fine one, for 16,384 steps instead of
128 (the Moog profiles do this wherever the manual prints both). CEditor sends both, and when you turn
the knob on the synth the control follows either: the coarse controller on its own, the fine one
together with it.

### Interrogator (device profiles)

Open it with **Interrogator (device profiles)** in the Device tool, **Interrogator (device profiles)** under the context bar's **Device** button, or **File → Open
Device Profile**. Its screens are listed on the left:

- **Overview** — what the profile is based on, and how complete it is.
- **Parameters** — every parameter, its message and its range. A parameter of a repeated block (a
  part, a drum key) is listed once, marked with how many there are (×37). Type in the search box to
  find one by name, group, message or address (`cutoff`, `CC 74`, `19 01 00`). **+ Add parameter**
  adds one. Click a row to edit it in the drawer on the right: its name and group, value type,
  range and default, the message it is sent with (controller, NRPN or RPN number, or SysEx shape and
  address), whether it is sent as it moves or once set, and its list of choices. An edit to a row
  marked ×37 applies to all 37. Each field takes effect when you leave it, and the validator's
  complaints about that parameter are listed under its fields. Below them the drawer lists each
  instance (each of the 37 keys) with its own name, message and default; a name or default typed
  there belongs to that instance alone, and emptying it goes back to the block's. A block that does
  not number its instances lists them without letting them be edited.
- **Bulk dumps** — the dumps the synth sends, with a map of which byte holds which parameter.
- **Device structure** — how CEditor talks to the synth: its device ID and channel, the pause between
  messages, how it answers a device inquiry, its parameters' blocks and how often each repeats, what
  it can be asked (each request, and the dump that answers it) and what is asked when it connects.
  The device ID, channel, pause, identity codes and each block's count, base address and stride can
  be edited here; a value the format does not allow is put back, and an emptied field falls back to
  what the profile inherits. The requests are shown as they are.
- **Message shapes** — how the synth's SysEx messages are built.
- **Advanced** — the whole profile as text, to edit anything the other screens cannot, with
  **Validate** and **Apply**.
- **Share & impact** — what a change would break in panels that already use the profile.
- **Presets** — the synth's banks and presets: how to recall them, their names, and your own preset
  library, which can be exported as JSON or a `.syx` file.
- **Detect devices** — finds synths that can describe themselves over MIDI 2.0 (MIDI-CI).
- **From the manual** — reads parameter names, their groups, option labels and CC numbers from the
  synth's manual: a PDF with text in it, or a plain-text transcription. The page is shown beside what
  was read from it, each row lit where it was found; pick a row to check it against the page, correct
  it, or untick it to leave it out. Rows the reader doubts (a CC number that does not exist, a table
  carrying on over a page break, a row printed twice) say why, and the ones it cannot trust start
  unticked. **Start the profile from these** makes a new profile of the ticked rows; on a profile that
  already has parameters, **Add to this profile** adds the ones it does not have by name. Nothing read
  from a manual is marked verified, and every parameter says which page and line it came from.

  **SysEx address tables.** Where the manual has a parameter address map (an address, a bit pattern
  and a name on each row), each row's address is read too, as a candidate. A table's addresses run in
  order, so an address out of order with the rows around it is left out and the row says so; so is
  one past the size a table declares for its block ("Total Size"). A dump from the device confirms
  the addresses.

  **Blocks and where they start.** An address map prints each block's parameters under the block's
  name ("Patch Tone"), counted from the block's start, and where each block starts in tables of
  blocks higher up: one of start addresses ("10 00 00 00 Temporary Patch"), and under a block's name
  one of offsets within it ("00 01 00 Patch Tone 1"). The reader follows that chain by name, so each
  row knows its block and its address on the device, and says both. Numbered blocks ("Patch Tone 1"
  to "3", or a run shortened with ":") become one block that repeats, their spacing its stride; where
  a block is named twice over, the Temporary one is taken, as that is the one an editor writes to.
  The tables of blocks are not parameters and are not listed. Pages set in two columns of tables
  are read a column at a time. A value marked "#" is spread over several bytes, its name beside the
  last of them: it is read with the address on its first line, as four bits a byte (Roland's
  nibbles). A "(reserved)" row is left unticked. In the profile each block is a scope whose base is
  the block's start. Where the map does not say where a block starts (it calls it something else in
  its tables, as the FA-06's "PCM Systh Tone" is "Temporary PCM Tone"), its rows say so and keep the
  address as printed.

  **Sent through the message format.** A parameter whose block's start is known is sent through the
  profile's change message (DT1 for Roland) as soon as the profile has one: its own, one its family
  template gives it, or one added from **Message format**, in either order. Until the device answers
  it is as unconfirmed as the rest. The message after adding says how many were linked.

  **The message format.** Where the manual explains how its SysEx messages are built (Roland's
  "F0H 41H dev …" lines, Yamaha's and Korg's byte tables, Waldorf's indexed tables), **Message
  format** beside **Parameters** shows what was read from it: the maker, the model ID, the device ID,
  how many bytes an address has, the checksum, and each message as a list of bytes and parts
  (`$address`, `$size`, `$encodedValue`, `$checksum`). Pick a message to see where it is on the page.
  **Checksum** is a decision you can see the proof of. The list holds each checksum the engine
  computes, from each part of the message it can start at, and *No checksum*; each says how many of
  the manual's printed example messages it gives. Under it are the manual's own words on the checksum
  and every example, each with the byte the chosen checksum gives and the byte printed: ✓ where they
  match, ✗ where not. If the examples disagree with the choice, the nearest checksum that fits is
  offered with **Use it**. A message the synth sent, confirmed in **Capture**, counts too. Click a
  line to see it on the page. The checksum chosen here is the one **Add** writes.

  **Values the synth shows.** Where an address map prints the value the synth shows under the one it
  sends (Octave Shift sent as 61 - 67, shown as -3 - +3), the parameter keeps it as its display. The
  card groups the rows by how the two relate (the number sent less 64, scaled, the same number with a
  unit) with examples of each; choose **Show the number sent** to leave the displays out.

  **Values over one byte.** Values the manual splits four bits a byte (each line 0000 aaaa, Roland's
  # rows) are written as nibbles. Values split another way are read back only, unless you choose how
  those of two bytes go: seven bits a byte, high or low byte first.

  **Dumps.** Where the manual has a table of what each byte of a dump holds (Waldorf's *Index, Range,
  Value, Parameter*, Sequential's *Param, NRPN, Range*, Korg's *TABLE 1: PROGRAM PARAMETER*), each
  row comes in under **Parameters** with its byte in the dump, and the NRPN that sets it live where
  the table gives one. A table placed inside another (Korg's *VOICE1 DATA … (TABLE 2)*) comes in once
  for each place, under that place's name. Text bytes (a patch name) are left out. The **Dumps** card
  shows each dump message the manual describes: where its data starts, how long it is, its checksum,
  the request that asks for it, and how many values were placed in it. Most makers pack eight-bit
  data into MIDI's seven bits, seven bytes in eight. The card reads that from the manual's own
  counts (*256 bytes expanded to 293*) and its diagram of the eighth byte, and marks a packing that
  does not fit them. A dump from the synth in **Capture** proves the order. **Add** writes each dump
  with its layout, in either order with the parameters.

  **Dumps by address.** Roland and Yamaha send a dump as a block of the address map. **Dumps by
  address** lists each block with its start, its size (from the map's *Total Size*, else as far as its
  last parameter) and the request that asks for it, and **Add** writes them as dumps. Yamaha's *Bulk
  Dump Block* tables give the blocks they list. A block where two rows land on one byte is left out,
  and says so.

  Where the manual prints a message two different ways, the message says so. **Add … to this
  profile** adds the ticked messages as message shapes, and sets an ID only where the profile has
  none: an ID it already has is kept. A message the profile already has, built the same way (often
  from its family template), is shown with a ✓ and not added again. Each shape added says which page
  it came from, and **Message shapes** shows it as *from the manual · unconfirmed* until the device
  has answered one. **Check it on the synth** opens **Capture** to do that.

  **Checking the message format on the synth.** The **Message format** card in **Capture** asks the
  synth with one of the profile's requests: choose it, fill in the address and size it asks for (a
  slot, for a request by slot; a bank and a program, for one that names both), and press **Ask the synth**. It is sent with the device ID the MIDI tab
  gives the synth, else the profile's, then 7F, 10 and 00 in turn until one is answered. The answer is
  read against the profile's message shapes: the shape it fits, its device byte, and whether its
  checksum is right. **Listen** reads whatever SysEx the synth sends as well: send a dump from its
  menu, or turn a knob on a synth that sends SysEx when edited. A message that fits a shape but not
  its checksum says which checksum the synth did use, worked out from the message itself; where more
  than one would give it, another message tells them apart. **Mark … confirmed** marks the shapes the
  synth proved as confirmed on the hardware, and puts right a checksum it corrected; a request the
  synth answered counts as proved. **Use device ID …** sets the profile's device ID to the one the
  synth answered to.

  A message from the synth's maker that fits no shape is shown too. Where it is one or two bytes off
  a shape (a misread model ID or command byte), the card says which byte, what the profile has and
  what the synth sent, and **Use the synth's byte** puts the synth's into the profile. Otherwise set
  it beside the shapes to find what was misread.

  **Write and read back.** An answer proves the request; it does not prove the synth takes a change
  written the profile's way. **Write and read back** does: it asks for a parameter's value, writes one
  step away from it with the profile's change message (DT1), asks again, and puts the old value back.
  If the value read back is the one written, the change message, the parameter's address and its
  byte all work, and **Mark … confirmed** marks the parameter and the messages it went through as
  confirmed on the hardware. If the synth answers with the value it had, it ignored the change: check
  the change message's command byte, and that the synth receives SysEx. Only one-byte parameters at an
  address are offered, the patch's before the synth's own settings.

  **A dump's packing.** When the synth sends a packed dump (asked for, or sent from its menu while
  the card listens), the card reads it both ways round. The right way puts every value inside its
  parameter's range; the card names the values the other way puts out of range, and **Pack … and mark
  it confirmed** sets the order. A dump with no value above 127 reads the same both ways: set one
  higher, or a negative one, on the synth and send it again.

  **Scans and photographs.** A page that is only a picture (a scanned PDF with no text in it, or
  photographs of the pages, opened together as one manual) is read when you ask: **Read page N from
  the picture**, a range of pages (**Pages** *from* **to** *to*, which start at the page shown and the
  last page), or **Read all picture pages**. It takes a few seconds a page, on your computer; nothing
  is sent anywhere. Read only the pages with the chart on them if the manual is long: a D-50's
  owner's manual has its SysEx pages at 108 to 124 of 124. The page
  is straightened and cleaned up first, and then shown as the reader saw it, with each row lit on it.
  Names the reader was unsure of are flagged, and the doubtful ones start unticked. Every number is
  read twice, the second time as digits only: where the two readings disagree, or there is more ink
  beside a number than was read (a digit lost), the number is left out and the row says so, so a CC is
  never guessed from a picture. An address is read a second time as hex digits only, so a B stays a
  B; one misread digit that leaves it out of order is put right only where a single look-alike swap
  (8 for B, 0 for D) fits between its neighbours, and said. A name misread with a look-alike letter
  ("Oscl" for "Osc1", "Fiiter" for "Filter") is put right where exactly one spelling is a word that
  other device profiles use, and the row says what was read; a name can still be misread in other
  ways, so read the names against the page. A page that bows off the spine, falls into it or is folded
  (a photograph of an open book) is flattened before it is read, and the page shown says so and how far
  it was turned; a crease's shadow across the print is taken out. Very small or blurred print reads
  poorly, and on a page whose print is too small to trust (a fax, a photograph from across the room)
  the numbers are left out and each row says so: the names still come in. A scan at 300 dpi reads best.
  The message diagrams on a scanned page (F0H 41H dev 14H 12H …, a table a byte a row, or F0, 43, 1n,
  … with commas) are read the same way: each byte read again as hex, and a message with a byte the
  reader is unsure of left out rather than built with a guess.

  **Older Roland sheets** (the D-50 and synths like it) number their parameters by an offset, and say
  in another table where each block starts. The reader puts the two together: one row in the list
  becomes a parameter in every block it belongs to, and the row says which. The offsets count up by
  one, so one that was hard to read is known from the rows around it. A range is checked against the
  values printed beside it; where they disagree it is left out. Rows the manual keeps for later
  ("Extension") start unticked. These sheets print their messages in binary, with what each byte is
  beside it. The reader uses those words, and leaves out a message whose command it cannot confirm.

  **Check them on the synth.** After the rows are in the profile, **Check them on the synth** opens
  **Capture** on a list of what came from the manual. Each parameter is named in turn: press
  **Listen**, move that control on the synth from one end to the other, and Capture says what the synth
  sent. If it is the controller the manual printed, the manual is right; if it is another, the synth is
  believed (the page can be misread or misprinted) and both numbers are shown; if the manual printed
  none, the synth's is taken. **Keep** marks the parameter confirmed on the hardware with that
  controller; two controllers moving together, or a nudge, settle nothing. **Skip this one** leaves a
  parameter as read from the manual. This needs the synth's MIDI input mapped under its device role,
  and the synth must send a controller when its controls move.

  **Learning from dumps.** A synth that sends nothing when its controls move can still be learned in
  **Capture**, if the profile describes one of its dumps. Choose the dump under **Compare** before
  **Start a session**; Capture asks the synth for it on the port mapped under the profile's device role
  (with that role's device id), takes three baselines with nothing touched, then one dump after each
  move of a control. A dump the profile has no request for is listed as *sent from the synth*: send it
  from the synth's own menu each time Capture waits. Capture compares the dump's data only, without the
  header or the checksum, so the offset it finds is the one the dump's layout on **Bulk dumps** uses.
  Learn the controls in one dump per session.

  **Adding what Capture learned.** **Add to the profile** on the **Learned** card writes what the
  session kept into the profile you are editing. A controller becomes a parameter that sends and
  receives it; bytes in a dump become a parameter and its place in that dump's layout, read from the
  dump (Capture cannot know the message that sets it alone). A name the profile already has gets the
  controller, or the place in the dump, added to that parameter. If the profile already gives that
  controller or that byte to a parameter of the same name, the profile is confirmed, and a parameter
  kept with **I wrote the value back** ticked is marked confirmed on the hardware. If it gives it to
  another parameter, nothing is written: decide which is right on the Parameters screen. Guesses, and
  bytes Capture could not read as one value, are not added either. The card lists each one with the
  reason. Undo takes the additions back out, and **Save to engine** keeps them.

  **A manual's addresses, checked by a dump.** The addresses read from a manual's address table are
  only what the page printed. In a dump session, when Capture has found the byte that moved, **Name it**
  shows what the manual puts at that byte (its address counted as a position in the dump: `00 2E` is
  byte 46) as a button with the manual's group and name. Pick it, keep it, and **Add to the profile**:
  if the address agrees, the parameter gets its place in the dump and the card says *the manual's
  address agrees*. If you name a manual parameter whose printed address is somewhere else, the synth
  is believed: the address is changed to the byte that moved, and the card says what the manual
  printed. A parameter from the manual with an address and no controller says so on **Check them on
  the synth**: skip it there and learn it from a dump.

  Not every dump starts at its block's first address: one may leave out the patch name, so its byte 0
  is the manual's `00 10`. Capture works out where a dump starts from the fields it already places
  (each one's address less its position), or from two learned bytes that are off from the manual by the
  same amount; the card then says where the dump starts. One byte off on its own is still taken for a
  misprint, as before. Whole addresses (`10 00 00 0B`) and a manual's addresses within a block
  (`00 0B`) are counted apart.

**Save to engine** saves your changes to the profile; **Export portable profile** saves a copy. Closing
the profile's tab with unsaved changes asks first, as every tab does.

A new profile (**File → New Device Profile**) starts as a copy of **Generic MIDI CC**: the standard
controllers every synth answers (modulation, volume, pan, expression, filter and envelope CCs). It is a
working profile from the start: rename it, delete what your synth does not have and add its own
parameters. The first **Save to engine** gives it a file of its own, in a `profiles` folder in your
CEditor settings folder, and from then on it is loaded with the others every time CEditor starts.
**File → Discover Device (MIDI-CI)...** opens a new profile on **Detect devices** instead, to start from
what the device says about itself.

> **Not finished yet:** Interrogator (device profiles) can show and edit the three profiles it was built
> with — Generic MIDI CC, Roland GAIA SH-01 and Yamaha AN1x — profiles found over MIDI-CI and new ones,
> but not other profiles you import. Apart from lists of choices, a parameter can only be edited as text
> on the **Advanced** screen. **Capture** checks the names from a manual and learns new controllers from
> a synth that sends them, and learns where a control sits in a dump from one that answers the
> profile's dump requests. A choice learned from a synth is added as a number: name its choices on the
> Parameters screen. The preset library is kept on this computer only.

## 7. Testing your panel

### Preview

Press **Preview** at the bottom of the icon rail, or **F5**. Now the panel works as it will in the
plugin: knobs turn, buttons press, and bound controls send MIDI. Press **Stop** (or F5 again) to go back
to editing. Bindings only send in Preview.

Preview is a rehearsal: when you stop it, every value you changed is put back, so testing never changes
the panel you are building.

### Watching the MIDI

The dock's **MIDI** tool is a monitor of the last 500 messages: when, which way (→ sent, ← received),
which device, what kind, what it means, the bytes, and whether it got out. Filter it by direction,
device, type or text, and tick **Failures only** to see what went wrong. When nothing was sent, a banner
says why.

The dock's **Ports** tool shows the connection, who answered the last identity request, lets you send
raw bytes (for example `B0 4A 64`), and decodes a dump you paste or capture.

Seeing a message go out proves that CEditor sent it. If the synth does not react, check its MIDI
channel and what that controller number does on it.

### Panic

In Preview, **Esc** is the panic key: it silences every note on all 16 channels and resets the
controllers. Change the key on the panel's **Core** tab, under **Constraints → Panic key**. A **Panic**
button component does the same on a click.

### Snapshots

The dock's **Snapshots** tool saves the values of the whole panel under a name, and recalls them. With
two or more snapshots you can **Morph** smoothly from one to the other, **Compare** two, and **Roll** new
random values — gently (**Humanize**), completely (**Full**) or only for some controls. Snapshots are
saved in the panel file. Capture them in Preview.

### Trying one control on its own

The dock's **Preview** tool tests one selected control on its own — its look in every state and its
value — without sending MIDI.

### Can everyone use it?

The dock's **Access** tool checks two things about the panel in front.

**Names.** In Preview, the player and the exported plug-in, a screen reader announces each control
somebody operates by a name and what it is: "Cutoff, slider, 64". That name is the control's
**Screen-reader text** (on its **Core** tab) when you wrote one; else the caption attached to it (a
Label beside it that prints its own words); else a button's own text; else its name in the tree,
read out as words ("tone1_lfo_shape" is read "tone1 lfo shape"). The tool lists the controls whose name
is only an id or a type ("Knob 9", a button still called "Button") — type what the control does into
the field beside each, which becomes its Screen-reader text — and the names several controls share,
grouped ("FADER" on nine buttons), which a listener cannot tell apart. Click a name to select it on the
canvas.

A control with nothing to operate (a Label, an Image, a Shape, a Background, a Meter, a Progress bar) is
not announced as something to press, and Tab passes over it. Give one Screen-reader text and it is read
as a picture of that name: a Meter named "Input level" is read "Input level, image". A Group or a
Container is announced as a group of the controls in it.

A performance control is announced by what kind of thing it is: "Lead keys, piano keyboard", "Filter
XY, XY pad", "Beat, drum pads", "Bend, pitch wheel". Each is one Tab stop, and the keys it takes work
there as they always have. The Panic is a button and is announced as one. The tool checks their names
as it checks a knob's: a Keyboard still called "Keyboard 2", or two XY pads named alike, is listed. A
name like "Panic" or "Transport", for the one a panel has, says what it is for; "Transport 2" does not.

**Text contrast.** Press **Check** and every text on the panel is measured against what is drawn behind
it — the control's plate, a gradient, the panel's picture — as the canvas draws it. Text that reaches
less than the WCAG AA standard is listed with its contrast and what it needs: 4.5:1, or 3:1 for large
text (24 pixels, or 19 pixels and bold). Where most of the text's background is fine and a small part
is not, the text passes; where a gradient runs into the text's own colour, it does not. Text painted
with a gradient or a picture has no single colour, so it is listed to check by eye.

## 8. States and animations

### States

A **state** is a situation a control can be in — hovered, pressed, switched on, disabled — together
with how it looks in that situation. Every control has states. Buttons, sliders, knobs and the other
controls you set a value with start with states that change how they look. The rest — a group, a
label, a picture, a meter, a keyboard, an XY pad and so on — start with quiet ones: **Hover**,
**Pressed** and **Disabled**, with **Focused** where the control takes the keys and **Dragging** on the
Envelope, the Macro and the Looper. A quiet state changes nothing until you give it a look, or put an
animation on it (see Animations, below). A group stays hovered while the pointer is over a control
inside it; a press on that control presses the control, not the group. A Custom component's states
are the ones made in its Designer.

A label or a picture with a state that changes it, or an animation, takes the pointer in Preview like
any other control, so one lying over a knob takes the knob's hover. One without is usually drawn
into the still picture Preview makes of the panel's lettering, and the pointer passes through it.

Edit states on the **States** tab of the properties panel (one control at a time):

1. The **States** row shows **Base** — the normal look — and a chip for each state. A dot on a chip
   means that state changes something.
2. Pick a state and press **Edit <state>**. Now every change you make on the visual tabs
   (Background, Text, Border…) applies to that state only. Press **Edit Base** to go back to
   changing the normal look.
3. **When** says when the state is active: seven switches — **Hover**, **Pressed**, **Focused**,
   **Dragging**, **Disabled**, **Checked**, **Mixed** — and an optional **Rule** for anything more
   specific. A rule can compare the control's value: `value > 64` is active above 64, and
   `valueNormalized >= 0.5` in the top half of the range, whatever the range is.
4. **Overrides** lists what the state changes, with buttons to clear them.

The **State** list in the context bar does what **Edit <state>** and **Edit Base** do: it shows which
state your changes go to, and switches it. A dot after a name means that state changes something.

Add your own state by typing a name in **New** and pressing **Add**. When several states are active
at once, the stronger one wins: pressed beats hover, and disabled beats everything.

### Animations

An animation makes a change happen smoothly instead of at once — a button that grows a little when
you hover over it, a light that pulses with the beat. Animations are edited in the dock's
**Animation** tool. Select a control and press **Edit the selected control's animations**; the tool
stays on that control until you choose another.

There are four kinds, and two more for what a value draws:

- **Transition** — eases from one state to another, for example from normal to hover. Choose
  **From** and **To**, the **Duration**, and what it eases: scale, rotation, position, size,
  opacity, a fill, text or border colour, a pattern's tint, or the fill's **Gradient** — its angle,
  centre and stops glide from one state's gradient to the next, as long as it keeps its type and has
  no more than twelve stops.
- **Keyframes** — a little loop of poses, played all the time, in a state, when the value changes,
  on each step of the value, on the beat, on a gesture, or when a script asks for it; on a timed
  button, also **While held to confirm**, which plays once over exactly as long as the button must be
  held and stops if it is let go early: a lamp that fills as you hold; on a choice group, also
  **When its options change**, for a group whose options follow another group's choice: it plays
  over the new ones; on a meter, also **When it clips**, as its level reaches the level its clip
  lamp lights at (else where its top colour zone starts, else full scale), and **When it crosses a
  level**, a line of your own, going up, down or either way. A meter's level is the value its
  animations hear, so **When the value changes** and **On each step of the value** play on it too;
  it is only heard, and nothing is ever sent. On a meter that lights lamps, **Every lamp** plays on
  each of them, and **Each lamp** sets them off one after another: along the row, from the top
  down, out from the level, or **Scattered**. A plain meter's LED segments are lamps too (give it
  **Segments** on its **Meter** tab); one drawn as a single bar has none. A text effect plays on the
  words a meter draws itself: its legend ("LEVEL", "VU", or its reading in figures), a letter, a
  word or a figure at a time, and its scale's numbers, a number at a time. A key's legend plays a
  letter or a word at a time too. Those words keep their part's colour, its colour frames included,
  while an effect plays, and a **Reel** spins each letter in a window of its own. **On each step
  of the value** plays once each time the value comes to another step, while it is turned too: as
  many steps as the control has (a knob of five choices, four), one every 5% on a knob with none,
  or the number under **Steps**. A detent felt as you turn. With **Step back** set to
  **Mirrored**, a step back plays it mirrored side for side: a choice group leaning toward the
  option chosen, whichever side it is. Besides the poses, a frame can **turn**
  the fill's gradient (degrees) and **shift** its stops (percent), so a sheen sweeps across or a
  conic gradient spins while the control stays put. Where the fill has an image, a frame can also
  **pan** it across or down (percent of the box), **zoom** it and **spin** it, inside its clip: a
  slow push into a photograph, or a dial face turning behind the knob. **Image drift** and **Image
  spin** in Diversion's **Paint** effects are ready-made ones.
  A control drawn with its parts (a meter or a button from most sets, and every knob and slider)
  has no face of its own for a colour frame on the whole control to paint, so its fill colours the
  part that stands for it: a meter's housing (else its face, its track, its indicator), a button's
  key (else its housing), a knob's cap (else its housing), a slider's track. The Animation tab names
  that part under the frames. A form drawn whole (the Iris and Satellite sets, and the forms under
  **Control design**) colours its body. To colour another part, play the animation on that part.
- **Sequence** — a timeline of keyframes on several tracks, which you can scrub with a playhead.
- **Text** — an effect on the control's words themselves: **Typewriter**, **Explode**, **Roll**,
  **Push**, **Wipe**, **Crossfade**, **Shimmer**, **Part**, **Reel**, **Odometer**, **Fly** and
  **Fan**, each **In** or **Out**. An **Odometer** rolls only the letters that changed since the
  words before, as a counter's digits do (0.44 to 0.45 rolls the last one). **Fly** brings each piece
  in from where it starts: on a knob's scale, from the dial's centre out along its own line, and out
  along it, away; on a Label, up from just below. **Fan** turns a knob's ticks into place round the
  dial from the first one, as a fan opens. On a step trigger, **Direction** can be **The way it
  turned**: a push or a wipe brings the next word in from the right as the value rises and from the
  left as it falls, a roll or an odometer rolls up or down. **Part**
  opens the words down their middle like a pair of doors, each half into the edge of the box (in,
  they close). **Reel** rolls each letter up through a column of other glyphs to the letter, like a
  slot machine or a code breaking; its **Spins** say how many glyphs it passes, and **Through**
  gives it glyphs of its own. Each is cut into letters, words
  or lines that start one after another (**ms apart**), forwards, backwards, from the centre or in
  a random order. It can wait for the words to change: to the value, or to the name. A knob or a
  slider has no words of its own (its name and value are Labels beside it), so on one it plays on
  what it draws itself, picked under **Plays on**: the **Numbers** round its scale, its **Ticks**, or
  the labels on its handles. On a scale each number or tick is one piece, round the dial in order:
  a typewriter writes 0 2 4 6 8 10 one after another, and **Whole** plays them together. Ticks
  drawn as lines or dots take it too, so a scale can light a tick at a time. A text effect dropped
  on a knob in Diversion (animations) goes to its numbers, else its numeral ticks, its handle
  labels or its ticks, whichever it shows. A knob drawn as a form (picked under its form, not
  converted to parts) prints no numbers: there a text effect plays on its readout, whole, and on
  the ring of ticks the pointer, halo, skirt, vernier and scalloped forms have, a tick at a time.
  A knob carried in a component's part takes an effect on that part on its own words, as above.
  Two effects on the same marks at once (the ticks flying away, and back) take turns, each in its
  own time.
- **Value** (knobs, sliders, the Macro and meters) — moves what the value draws, its arc, ring, pointer, needle or bar, then hands
  back to the value: a new one is a ring sweep, round to full and back. It plays on the same
  triggers as **Keyframes** except **all the time**, and with **Loop** it repeats while its state
  holds (a wiggle while the pointer is over the knob). Each frame is the value itself, a point of
  the range, or so far from the value. Only the drawing moves: the value, its readout and what it
  sends stay as they are, and while you turn the knob it shows where you turned it to. A looping
  one counts two against the panel's ten loops.
- **Words** (knobs, sliders and buttons) — throws words out each time it plays, which fly and
  fade, several in the air at once: **The value**, as the readout prints it, **How far it moved**
  since the last word, signed ("+2.4"), **Words** of your own ("+1", "SENT"), or **A count** of how
  many times it has played. From **The pointer's tip** or **The centre**, **Along the pointer** or
  **Up**, so many px, at a **Size**. On each step of the value it is a stream of numbers as the knob
  turns; when the knob is let go, how far it was turned. The words fly within the knob's own box,
  as its readout does: give it room round the dial. A button has no value to throw, so it throws
  words or a count, rising from **The key** or from **Above it**, past its box.

Two questions under **Runs when** say what an animation does when things come quickly, asked only
of the animations they apply to:

- **Set off again** — anything that plays once each time (keyframes, a text effect, a value's
  motion, words thrown), or a sequence a state starts, set off again while it still plays: **Start
  over** (back to its first frame), **Let it finish** (the second time is ignored; words are not
  thrown while the last are in the air), **Carry on from here** (keyframes and sequences: it starts
  again from the pose it has reached, so nothing jumps: a pop clicked twice grows on from where it
  was), or **Finish, then once more** (it plays to its end, then once more if it was set off
  meanwhile, however often). A value change lets it finish unless told otherwise, so a knob turned
  by MIDI does not restart its pulse every frame; anything else starts over.
- **State ends** — a keyframe animation, a text effect or a value's motion that loops while in a
  state, or a sequence a state starts, when the state ends: **Stop at once** (the control is its
  own self that moment, as it always was), **Finish the round** (the cycle it is in plays out; one
  that goes back and forth ends back where it began; a text effect's last letter finishes too; a
  sequence that does not loop plays to its end), **Glide back** (keyframes and sequences: from
  wherever it is to the control at rest, over the **Glide** time; a sequence glides to what the
  states the control is still in say, so out of Pressed while still hovered it lands on Hover's
  look), or, for a sequence, **Play backwards** (it runs back from where it is to its start). A
  hover pulse that should not snap off when the pointer leaves finishes its round. Back in the
  state before the round is over, it simply goes on. A colour on its way to or from the control's
  own colour, which only the control knows, plays on from where it was rather than starting again,
  so it never jumps.

A transition needs neither: interrupted, it carries on from wherever it has got to.

What an animation changes is picked as a path — **Knob01 › Body › Cap › Scale** — by stepping through
the levels, typing (`text col`), or **Browse**, which shows them side by side.

A choice group's options are places of their own: **Thumb**, the mark of the choice (a strip's
thumb, the chosen key's face, the radio's dot, the lit lamp, the tab's underline); **Chosen
option** and **Chosen label**, the option just chosen and its word; and **Every option** and
**Every label**. Anything played on the **Thumb** draws it apart, so a new choice sends it across to
the option chosen instead of moving it at once. A transition on its **x** eases the edge ahead as
it travels and one on its **width** the edge behind: give the width the longer time and the thumb
stretches toward the new option, then draws in after it. On **Every option** or **Every label**,
**Each option** starts each one so many ms after the last, **In order**, **Last first** or **Out from
the chosen**, each waiting unseen until its turn: options that cascade in as the panel opens, or
words typed one label after another. A state can move one option: in its options patch, a
**scale** and an **opacity** for the option and a **scale** for its word, eased by a transition on
**Every option** or **Every label**. Hover moves the option under the pointer; a state with **Other
hovered** switched on (a choice group's own toggle in the **States** tab) moves every other one, so
the rest can dim.

Below the editor, **Easing** sets the feel of the movement (linear, smooth in and out, overshooting
"back" curves, a custom curve, or a spring), and **Presets** add ready-made animations: **Hover
lift**, **Press squish**, **Fade when disabled**, **Blink while on**, **Beat pulse**, **Value
glide** and **Gradient sheen**. Shift+click a preset to add it to every selected control at once.
**Name ↔ value** goes on a knob's name label: it shows the knob's name, and its value while the knob
is touched, the value pushed in and the name typed back when you let go.

Your own **animation presets**: **Save as preset…** (beside **Debug**) saves the selected animation,
or all of the control's as a recipe, with a name, a category and tags, in **My library** or in
**This panel only**, keeping its colours or leaving colour to the control it goes on. It takes the
state changes the animation eases with it, and says before you save what it needs (a state, a part)
and which kinds of control it goes on. **Library…** at the end of the presets lists **Mine** and
**This panel**, each with **Apply**, **Export…** and **Remove**, and **Import…** for a `.ceanim`
file; a preset with a keyframe, text or value animation previews it while you point at it. A preset is applied linked: the animation follows it. Change a setting on the animation and it
is an override, marked with a blue bar in the card above **Kind**, with **Revert**; **Apply to
preset** makes your change the preset's, for every animation that follows it; **Clear overrides**
and **Detach** work as they do for a control set. A panel carries the presets it uses, so it plays
on another computer and in the exported plugin; open one that carries presets you do not have, and
the library offers to add them to yours.

Many of the presets below are settings, not animations: a Tab container's **Slide** switches on the
**Slide** of its own **Pages** tab. They are applied linked too: the control remembers which preset
set what, and the panel carries the preset. A control with motion of its own shows it under
**Motion**, above its animations: what of it is on, in the words its tab uses, and its settings to
change there as on its tab (**Also on its Pages tab** goes there). Under them, a card for each preset
whose settings it follows: **From Tab container › Slide**, what it set, a setting changed since
marked with **Revert**, and **Apply to preset**, **Clear overrides**, **Detach** and **Remove**, which
puts back each setting the preset set that you have not changed since, and stops following it. The
count at the top of the tab says how many of its own settings are on as well as how many animations
it has ("0 animations, 2 motion settings"), as the properties panel's **Animations** summary does, and
**This panel** counts a control that follows a preset's settings as it counts an animation.

There are 964 built-in presets, described below, so the library opens on the kind the tab's
control is, first and open, the others closed under their names; the search above them
finds a preset in every kind by its name, how it plays or what it does ("glide", "demo"). A preset that
will not go on the control, as its set draws it, is dimmed with the reason, and its **Apply** is off:
a Tab container with one page refuses what plays as the page changes until it has another. A preset
that only sets the control's own settings has a ▶ where the others have their preview: it shows the
control itself under the row, the preset laid on a copy of it, moving as it would in Preview.

Below them are the presets each kind of control comes with, under its name: **Knob**, by group —
**Numbers**, **Ticks**, **Touch**, **Turning**, **Attention**, **Gestures** and **Words** — and
**Slider**, the same groups read for a fader (**Moving** for **Turning**), with a few of its own:
**Unfold** slides the ticks up out of the bottom one, **Throw** sends the cap past where a flick
left it and back, **Lift** and **Grip** lift and squeeze the fader cap. **Choice group** has
**Attention** and **Choosing**, which move the whole group (**Lean** leans the way the choice went),
and **Thumb**, **The chosen**, **Appear**, **Hover** and **New options**, which play on its options.
**Meter** has **Attention**; **Needle**, which moves what the level draws (a sweep, a kick, a shiver)
and hands it back to the level, the reading never changing; **Readout**, which goes on the Label
that shows the meter's reading and plays on each new one; **Parts**, on its own parts (a clip lamp
that flares, a face that warms, a needle that burns bright, a glint on its cover, a scale that lights
up); **Level**, as the level clips or crosses a line (a flash, a shudder, a red wash, "OVER" thrown);
**Ballistics**, how its needle moves (VU, PPM, Bouncy, Lazy, Sticky peak), which are settings and
not animations, followed as settings are (above); **Segments**, on every lamp of a row, one
after another; and **Words**, on the words it draws itself (Type on, Shimmer, Shatter, Roll call, and
Numbers in turn, which turns its scale's numbers on). A meter's states are quiet ones (Hover, Pressed, Disabled): a hand's preset plays on a click or a double-click, and an animation of your own can wait for the pointer over it.
**LCD** has its own **Motion** (Marquee, Ping-pong and Ticker once scroll a long line; Blink;
Cursor) and **Screens**, a graphic panel's own layer (Wave, Scanner, Rain, Starfield, Spinner,
Plasma), which turn the graphic panel on; then its Screen effects, above: **Power**, **Change**,
**Pages** and **Backlight**. All of them are settings, as Ballistics are. A page effect is refused on
a display with no pages, a message flash on one with no overlay page, and the backlight's presets on
a display whose glass has none, each with the reason.
**Keyboard** has **Attention**, the whole keyboard; **Playing** (Latch chords, Scale guide, Snap to
key, Only in key), **Travel** (Dip, Spring back, Heavy action, Feather), **Light** (Held glow,
Velocity colour, Afterglow, Light guide, Rainbow) and **Notes in** (Echo MIDI in, Demo phrase, Demo
chords), all settings; **Words**, a note's name thrown from its key or a chord's over the keys; and
**Together**, on its keys one after another (Power-on sweep, Scale reveal, Glissando trail, and a
Ripple out from the key pressed). A keyboard's keys are parts an animation can play on (**Every
key**, **Keys held**, **Keys in the key**), one after another along it, and **When a key goes
down**, **When a key is let go** and **When a chord is held** play animations as notes are played,
echoed or demoed.
**Pixel Display** has **Attention**, the whole display; **Screens**, its own layer (Wave, Scanner,
Rain, Starfield, Spinner, Plasma, Colour plasma); then its Screen effects, above: **Power**,
**Change**, **Pages** (with the Fade and Slide it already had), **Every element**, **Phosphor** and
**Backlight**, all settings. Besides the LCD's three refusals, a change effect is refused on a
display with no words, Smooth bars and Peak hold on one with no bars, Marquee on one with no text
element given a width, and the test signal on one whose every element has a source.
**Envelope** has **Attention**, the whole envelope; **Play** (Run on notes, Demo, Loop while held,
Legato), **Trace** (Comet, Glow dot, Level lines, Sweep fill), **Stages** (Light the stage, Point
pulse, Sustain breath, Stage names), **Shape** (Morph, Ghost, Draw on, Points in) and **Edit** (Grow
under hand, Drag readout, Guides), all settings. A trace is refused on an envelope that draws no
playhead, a stage on one that does not run, Sustain breath and Loop while held on one with no sustain
point, and the edit aids on one whose points cannot be dragged.
**XY pad** has **Attention**, the whole pad; **Puck** (Grow under hand, Touch ripple, Held glow,
Stretch, Settle), **Trail** (Comet, Ribbon, Dots, Echo, Ink), **Field** (Lit grid, Grid ripple,
Quadrant tint, Draw on), **Corners** (Corner weights, Nearest corner, Blend readout), **Readout**
(Coordinates, Rulers, Values thrown, Axis names) and **Demo** (Circle, Figure eight, Scribble), all
settings. A corner preset is refused on a pad that hides its corners, Lit grid and Grid ripple on one
with no grid, what a hand starts on one that cannot be moved, and Stretch on one that nothing moves.
**Step Sequencer** has **Attention**, the whole sequencer; **Playhead** (Line, Glide, Comet, Ring),
**Trigger** (Flash, Pop, Ripple, Decay, Row light), **Grid** (Beat flash, Downbeat, Cycle sweep, Velocity
as height), **Words** (Step count, Notes thrown, Bar and beat), **Edit** (Step pop, Paint trail) and
**Demo** (Run), all settings. Step pop and Paint trail are refused on a sequencer that is not Editable,
Velocity as height on shaped cells, and Beat flash on one with no beat lines.
**Pitch and mod wheels** has **Attention**, the whole wheel; **Wheel** (Rolling ridges, Settle, Lift,
Detent tick), **Light** (Bend light, Fill rail, Centre lamp, LED ladder), **Readout** (Semitones, MIDI
value, Values thrown), **Trace** (Bend arc, Echo, Ticks) and **Demo** (Vibrato, Swell, Sweep), all
settings, which fit the touch strip too. Settle, Centre lamp and Detent tick are refused on a wheel that
does not spring back, Semitones on one that does not bend both ways, Rolling ridges and Lift on a flat
strip (and Rolling ridges on the realistic wheel, which rolls already).
**Drum Pads** has **Attention**, the whole grid; **Strike** (Flash, Ripple, Press, Splash), **Light**
(Velocity light, Afterglow, Heat, Choke snuff), **Roll** (Roll strobe, Flam), **Words** (Name thrown,
Velocity thrown, Header ticker) and **Demo** (Rock, Breakbeat, Four on the floor), all settings. What a
strike shows is refused on a grid no hand may play and no Demo strikes; without a Demo, Roll strobe wants
a pad or a corner that rolls, Flam a corner that flams, Choke snuff two pads in one choke group and
Velocity light a velocity that varies; Header ticker is refused where the header is hidden.
**Crossfader** has **Attention**, the whole fader; **Handle** (Lift, Detent snap, Settle, Scratch trail),
**Blend** (Side glow, Gain meters, Blend wash, Cut flash), **Words** (Percent, Decibels, Side thrown) and
**Demo** (Sweep, Cuts, Drift), all settings. Detent snap is refused on a fader with no detent, Settle on
one with no spring, and Lift and Settle on one no hand may move.
**Chord Pad and Arp** has **Attention**, the whole control, either one; **Chord** (Bloom, Strum light,
Needle, Voice lines) for the Chord Pad; **Walk** (Glide, Comet, Step pop, Gate light) for the Arp;
**Words** (Chord thrown and Roman thrown for the Chord Pad, Note thrown for the Arp) and **Demo**
(Progression, Walk), all settings. Needle is refused on a grid, Strum light and Voice lines on a pad
that hides its piano strip, Roman thrown on a pad that plays single notes, what a chord shows on a pad
no hand may play and no Demo plays, and what a step shows on an Arp that neither runs nor walks by its
Demo.
**Note Ribbon** has **Attention**, the whole strip; **Touch** (Zone glow, Trail, Ripple, Lift), **Notes**
(Note thrown, Scale degrees, Interval, Afterglow), **Glide** (Pitch bubble, Snap pull) and **Demo**
(Melody, Glide, Arpeggio), all settings. Snap pull is refused on a strip that glides, and what the touch
shows on a strip no hand may play and no Demo plays.
**Transport** has **Attention**, the whole transport; **Beat** (Beat flash, Beat lamps, Pendulum,
Downbeat ring), **Position** (Bar odometer, Bar progress, Loop sweep, Count-in thrown), **Tempo** (Tempo
pulse, Swing lean) and **Demo** (Run, Count-in and run), all settings. Loop sweep is refused on a
transport with no loop of its own (or one following another clock), Count-in thrown on one that counts
none in (unless its Demo does), Swing lean on one that plays straight, and Bar odometer where the
readout is hidden.
**Matrix** has **Attention**, the whole matrix; **Routes** (Route pulse, Cell glow, Source pulse,
Destination sum), **Hand** (Value thrown, Active halo, Change flash) and **Demo** (Sweep, Patch), all
settings. Value thrown and Active halo are refused on a matrix no hand may change, and Destination sum and
Source pulse on one that hides its labels.
**Looper** has **Attention**, the whole looper; **Loop** (Lap flash, Trail, Played lit, Lap lamps),
**Curve** (Bead glow, Readout, Peaks, Level), **Record** (Rec glow, Pen, Take swap) and **Demo** (Draw,
Shapes), all settings. What plays as the loop goes round is refused on a looper whose loop is stopped,
Trail on one that hides its playhead, and what plays as a take is recorded on one no hand may record on.
**Macro** has **Attention**, the whole macro; **Knob** (Ring glow, Ring ticks, Trail, Value thrown),
**Lanes** (Flow, Cascade, Reach, Curve), **Links** (Wires, End flash, Reverse marks) and **Demo** (Sweep,
Recall, Wander), all settings. Value thrown is refused on a macro no hand may turn, what plays on the
lanes on one that shows none, and Reverse marks on one whose lanes all go with the knob.
**Turing machine** has **Attention**, the whole machine; **Step** (Head glow, Step flash, Trail, Value
thrown), **Chance** (Change flash, Ghost, Lock, Loop seam), **Gate** (Gate flash, Threshold, Gate ring)
and **Demo** (Seed, Drift), all settings. What plays as the head steps is refused on a machine whose
clock is stopped, what plays as a step changes on a locked loop (unless its Demo drifts), and the gate's
light and ring where the gate is hidden.
**Recorder** has **Attention**, the whole recorder; **Playback** (Note flash, Head glow, Note thrown, Row
light), **Record** (Rec pulse, Ink, Layers, Count-in), **Take** (Velocity, Contour, Loop seam) and
**Demo** (Play, Record), all settings. What plays back is refused on a recorder that does not play
(unless its Demo does), what plays as it records on one no hand may arm (unless its Demo records), Row
light where the gutter is hidden, and Count-in on one that counts none in (unless its Demo does).
**Orbit** has **Attention**, the whole orbit; **Paths** (Path arc, Lap flash, Hub pulse, Edge ticks),
**Output** (Meters, Peak spark, Shadow, Scope), **Links** (Links, Line-up) and **Demo** (Drag, Speed), all
settings. What plays as the satellites go round is refused on a stopped orbit (unless its Demo speeds
it), what lights a ring where the rings are hidden, and what joins satellites where fewer than two are on.
**Kinetic** has **Attention**, the whole box; **Ball** (Squash, Heat, Ghosts, Arrow), **Walls** (Wall
flash, Impact ring, Bounce count), **Output** (Crosshair, Speed meter, Gate lamp) and **Demo** (Fling,
Tilt), all settings. What plays as the ball flies is refused on a stopped box (unless its Demo flies a
ball of its own), and Wall flash where the walls are hidden.
**Constellation** has **Attention**, the whole map; **Probe** (Trail, Ripple, Weights, Recall flash),
**Stars** (Twinkle, Halo, Name thrown), **Output** (Target bars, Link pulse) and **Demo** (Drift, Tour),
all settings. What plays as the probe moves is refused on a map nothing moves (not wandering, not
editable, no Demo), Weights and Halo on a map that recalls the nearest star rather than morphing, and Link
pulse where the links are hidden.
**Timbre** has **Attention**, the whole pad; **Puck** (Trail, Ripple, Tint, Crosshair), **Anchors**
(Weights, Swell, Name thrown), **Output** (Target bars, Blend ring) and **Demo** (Wander, Visit), all
settings. What plays as the puck moves is refused on a pad nothing moves (not editable, no Demo), what
draws on the anchors where they are hidden, Target bars on a pad with no target, and Blend ring on one
with fewer than two anchors.
**Router** has **Attention**, the whole router; **Input** (History, Lamp, Value), **Curve** (Trace,
Light, Node flash), **Lanes** (Wires, Peak hold, Glow) and **Demo** (Sweep, Breath), all settings. Light
is refused on a router with no curve, Node flash on a curve with no node between its ends, and what draws
on the lanes where no destination is enabled.
**Phrase** has **Attention**, the whole grid; **Play** (Column glow, Note flash, Trail, Note thrown),
**Shape** (Contour, Row light, Bar flash, Velocity) and **Demo** (Compose, Transpose), all settings. What
plays as the head steps is refused on a stopped phrase (unless its Demo walks a head of its own), Row
light where the gutter is hidden, Bar flash on a phrase one bar long, and Contour on a pattern of fewer
than two notes.
**Setlist** has **Attention**, the whole list; **Change** (Slide, Flash, Name thrown, Lamp), **Ahead** (Up
next, Progress, Tempo pulse) and **Demo** (Step, Jump), all settings. What plays as the scene changes is
refused on a list of one scene, or one nothing changes (not editable, no footswitch, no Demo); Lamp and
Progress where the header is hidden; and Tempo pulse where no scene has a tempo.
**Harmoniser** has **Attention**, the whole keyboard; **Chord** (Bloom, Arcs, Name thrown, Intervals),
**Keys** (Glow, Release, Note names) and **Demo** (Melody, Scale), all settings. What draws the added
notes is refused on a memory shape of one note, which adds none.
**Split Zone** has **Attention**, the whole splitter; **Route** (Lines, Band flash, Channel thrown,
Landing), **Zones** (Edges, Tint, Counts) and **Demo** (Play, Split), all settings. What shows the zones at
work is refused where no zone is on, Landing where no zone transposes, and Edges and Split where no two
zones meet.
**Constraint** has **Attention**, the whole cell; **Rule** (Push, Stack, Chain pulse, Badge flash),
**Bars** (Ghosts, Glow, Deltas) and **Demo** (Drag, Cycle), all settings. What shows the rule moving the
others is refused on a Free cell or one of a single member, and Stack on any rule but a sum.
**Numpad** has **Attention**, the whole pad; **Keys** (Press flash, Ripple, Digit flight), **Display**
(Cursor, Commit flash, Roll, Range) and **Demo** (Type, Mistype), all settings. What plays as keys are
pressed is refused on a pad that takes no presses (not editable, no Demo), what is drawn in the readout
where the Display is hidden, and Roll where the readout goes blank after Enter.
**Panic** has **Attention**, the whole button; **Alarm** (Hazard, Beacon, Scope ticks), **Fire**
(Shockwave, Sweep, Sent tick) and **Demo** (Drill), all settings. None is refused: every Panic button fires
on Esc, editable or not.
**Touch strip** has **Attention**, the whole strip; **Touch** (Touch rings, Trail, Glow), **Light** (Bend
light, Fill rail, LED ladder), **Readout** (MIDI value, Values thrown) and **Demo** (Tap, Sweep), all
settings of the Ribbon. What plays where a finger lands (Touch, and the Tap demo) is refused on a Ribbon
drawn as a wheel, which is turned, not touched at a place.
**Label** has **Attention**, the whole label; **Arrive** (Typewriter, Explode, Reel, Part, Wipe, Shimmer),
the words brought in as the panel opens; **Change** (Roll, Push, Crossfade, Decode), the words swapped as
they change; **Ink** (Underline, Marker, Caret, Marquee) and **Demo** (Words, Type), settings. What is drawn
along the words is refused on words that follow a curve (Text, Position, Flow), and a Demo on a label that
shows a control's words.
**Combobox** has **Attention**, the whole box; **Choose** (Roll, Push, Crossfade, Decode), the shown option
swapped as the choice changes; **Open** (Arrow turn, Drop, Glide, Pick flash), **Place** (Dots, Count) and
**Demo** (Step, Jump), settings. The dots are refused on more than twelve options, and a Demo on fewer than
two.
**Listbox** has **Attention**, the whole list; **Hover** (Glow, Slide, Scale, Icon), **Select** (Glide,
Smooth scroll, Pick flash, Pick pulse), **Rows** (Cascade, Fade edges) and **Demo** (Browse, Jump), all
settings, most of them its own older ones. What plays under the pointer is refused on a list with **Hover**
off, the Icon on rows with no icons, and the Glide and a Demo on a list that picks several.
**Text input** has **Attention**, the whole field; **Focus** (Focus ring, Focus line, Float name), **Type**
(Key flash, Count, Commit flash) and **Demo** (Type, Words), settings. What plays as a hand types is refused
on a field no hand can type in (with no Demo), and Float name on a field with no placeholder.
**Number** and **Range** each have **Attention**, the whole spinner; **Count** (Field flash, Old value, Edge
glow), **Step** (Step flash, Throw, Bar) and **Demo** (Count, Wander), settings. A Demo and the Bar are
refused on a spinner with no room between Min and Max.
**Progress bar** has **Attention**, the whole bar; **Fill** (Stripes, Shimmer), **Done** (Done flash, Marks,
Percent) and **Demo** (Load, Stages), settings. What draws on the fill is refused where a set draws the bar
as a device (choose Original parts), Percent on a bar that stands up, and a Demo on a bar that shows a
control's value.
**Shape** has **Attention**, the whole shape; **Line** (Draw on, March, Trace), **Body** (Spin, Ripple, Glow)
and **Demo** (Morph), settings. Ripple, Glow and Morph are refused on a line, which has no outline.
Each row
says what plays it (hover, let go, panel opens, a flick) and what it does, and **Apply** puts it on
the selected controls, linked, as one of yours. A few need something the control may not show: a
preset on the scale's numbers is refused on a knob whose numbers are off, and one on a key's lamp
on a button whose set draws no lamp, each with the reason. **Glide**,
**Snap** and **Spring** take the place of the knob's own glide rather than adding a second one.
**Name ↔ value** and **Decode** go on the control's name Label, not on the control. The
**Components** showcase (below) shows every one of them on a knob, a fader, a button, a choice
group, a meter, an LCD or a keyboard. They come with
CEditor, so a panel that uses one never asks you to add it to your library.

The **States** tab has a **Motion** section for the state you are editing: **Entering** (mouse over,
for Hover), **While in** and **Leaving** (mouse exit), each showing the animations that fill it and
**New** to make one. Under it, **Events** plays an animation on a click, a double-click, a long
press, a flick or a turn of the wheel: keyframes, a text effect, a value effect, or words thrown.

The **Preview** side of the tool is a small stage where you can hover, press and drag the control
and watch the animation, with **0.25×** slow motion. Animations also play in Preview mode and in the
exported plugin. The tool warns when an animation changes something that is not there ("does
nothing"), or when two animations fight over the same property ("clashes").

A new transition changes nothing until you add something under **What it eases**.

### Diversion (animations)

The dock's **Animation** tool edits one control. **Diversion (animations)** shows the whole panel:
a **scene** is several controls' animations on one timeline, such as the panel's name typing itself
in while the knobs fade up one after another. It opens in a tab of its own, "Diversion (animations) · <panel>", in
three ways:

- **File › Diversion (animations)**, for the panel in front;
- **New** at the end of the tabs › **Diversion (animations)**;
- the **⤢** button at the top of the dock's **Animation** tool.

There is one Designer per panel, and it closes with its panel.

- **Library** (left). Effects by kind (**Text**, **Swap**, **Move**, **Paint**, **Pattern**,
  **Value**) and **Mine**, your own presets. Drag one onto a control on the stage or onto a track,
  or pick a control and click the effect. Each card shows the effect on a small stand-in while you
  point at it: a box that moves or is painted, the word "Text", a framed pattern, a knob's ring. A
  scene preset's card plays on one stand-in for each control it uses, or on three for one that
  repeats over every knob. With reduced motion turned on, they stay still.

  **Pattern** effects (fades in or out, rises in, a pulse, a flicker) play on one of the control's
  patterns, the first unless you drop one on another pattern's track. The pattern moves and fades
  as a whole while its own scroll goes on underneath. A pattern takes moves and fades only; a control
  with no pattern says so. Any move or fade from **Move** can go on a pattern too: choose it under
  **Plays on**. A part's patterns are there as well, named by the part (**band › Pattern › Pattern 1**),
  so a component's stripe can pulse while the component stays still; a Pattern effect goes on a
  part's first pattern when the control has none of its own. A knob's, a button's or a meter's own
  parts are not offered: the control draws those itself, and a clip cannot reach them.

  **Value** effects move what a knob's or a slider's value draws (its arc, ring, pointer or fill)
  for a moment, then hand back to the value: **Ring sweep** runs round to full and settles on the
  value, and there are also **Rise to value**, **Fall to value**, **Reach full and back** and
  **Wiggle**. Only the drawing moves: the value, its readout and what it sends stay as they are.
  A clip always ends on the value, wherever the value went meanwhile, and while you turn the
  knob it shows where you turned it to. Each frame of a value clip is the value itself, a point
  of the range, or so far from the value. They play on knobs, on sliders with one value, on the
  Macro (its ring, its knob and its lanes' bars; its numbers keep reading the Macro's value), and
  on meters and progress bars (the needle or the bar: a power-up sweep). A
  knob's own **Value** animations (the Animation tool's fifth kind) show under **Controls' own**,
  and **Save as preset** keeps a value clip in your library, to drop on any knob, slider, Macro or meter.

  **Components** lists every component's built-in presets, as the Animation tab's **Library…** does:
  pick a control on the stage and its own kind opens first, each preset saying whether it goes on it,
  and the search finds the rest. **Apply** puts one on the control picked, linked, as the Animation
  tab does, and one undo takes it off again.
- **Stage** (middle). The panel as it looks, posed at the playhead. Click a control to pick it.
  Nothing on the stage reaches the synth. **Try a trigger** holds **Hover** or **Press** for a
  moment, so you can see a control's state animations.
- **Clip** (right). The picked clip's settings:
  - where it plays (the whole control, its text, or one of its parts);
  - **Start** and **Length**;
  - **Each piece**, for text effects;
  - **Easing**;
  - **Turns about**, for a clip that moves the whole control: the point it scales and turns about,
    **Its middle** (the default), an edge or a corner. A tree bending in the wind turns about
    **Its foot**. When several clips move the same control at once, it turns about the point the
    last of them names;
  - the effect itself, in the same editors the Animation tool uses.

  **Save as preset** keeps the effect in your library.
- **Scenes** (bottom left). **+ Scene** makes one. Give it a name, choose what starts it, and tick
  **Loop** to repeat it:
  - **Panel opens**: when the plugin's window opens, and each time you start Preview;
  - **A control enters a state**: pick the control and the state, such as **Hover** (the pointer
    over it), **Pressed**, a state of its own, or **Back to Base** (when no state holds any more);
  - **A gesture on a control**: a click, double-click, long press, flick or wheel turn;
  - **The beat**: every so many beats while the transport runs;
  - **MIDI in**: a note (one, or any), a note let go, a controller going past a point (a sustain
    pedal pressed: once as it goes down, not again while it is held), or a program change, on one
    channel or any. A note and its letting go make a pair: one scene lights a key, the other puts
    it out, so it stays lit as long as the key is held. It hears what the panel's MIDI input
    brings, in Preview and in the plugin;
  - **A script asks**: `ce.anim.play("Intro")` from a script.

  A scene that does not loop says what it does when its trigger comes again while it still plays,
  in the list beside **Loop**: **Start over** (from the top, as it always did), **Let it finish**,
  or **Finish, then once more**. A script's `ce.anim.play` always starts it.

  **Driven by** can hand the scene's playhead to a control instead of time. The scene then sits
  at its start until the control moves it, and never starts or loops by itself:
  - **A control's value**: the scene is as far along as the value is, so a knob at half way holds
    it half way;
  - **A drag on a control**: dragging the given number of pixels (up to 20,000), in the given
    direction, plays the whole scene. Let go, it **stays**, **goes back** to the start, or **carries on** with the drag's
    speed. Dragging a knob still turns it, and the scene follows along;
  - **The wheel on a control**: the given number of notches (up to 4,000) plays the whole scene;
  - **The pointer across** or **down a control**: the scene follows the pointer over it. When the
    pointer leaves, the scene stays or goes back.

  A driven scene keeps the length you give it, since the control is mapped onto that length: a
  clip that would run past its end is cut there, and the Designer says so. Make the scene longer to
  keep all of it. A scene that plays by itself grows instead to the end of its last clip, and the
  Designer says that too.

  **Heard on** narrows a drag, the wheel or the pointer to one part of the control, such as a
  button's key: a press on its margin then moves nothing, and the pointer is measured across that
  part alone.

  The wheel reaches the control it is heard on through any control lying over it that uses none of
  it: a label, a picture, a knob with its **Wheel** off. One that uses it keeps it: a knob with
  Wheel on turns, a list scrolls, and so does a control with a script, an animation or a scene of
  its own on the wheel.

  **Follows** says how closely: **Exactly**, **Smoothly** (a little behind), **On a spring**, or
  **Fluidly**, for a hand that travels through the scene a notch or a flick at a time: the scene
  keeps a steady speed while the hand does, instead of easing into each notch, and comes to rest
  about half a second after it. A drag let go glides on longer, a second flick adds to it, and
  holding the control still brakes it.
  With "reduce motion" on, a driven scene follows exactly and does not carry on after you let go.

  **Save as preset** keeps the whole scene, to put on other controls or another panel. **Library ›
  Scenes** has yours and two built in: **Knobs sweep in** and **Labels type in**. Click one, then:
  - **On one I choose**: pick a control for each part of it; the Designer offers one of the same
    kind first, and only controls that can play it (a value effect wants a knob or a slider, a text
    effect a control with words);
  - **On every … that fits**, for a preset of one control that nothing on a control starts: every
    control that can take it, left to right, each so many milliseconds after the last. A ring sweep
    over every knob, 0.15 s apart, is **Knobs sweep in**.

  Either way it becomes a new scene, which you edit like any other.

  A scene preset is also a file of its own, **.cescene**. **Export…** saves the one you clicked, to
  send to someone or keep; **Import…**, at the top of **Scenes**, brings one into yours. **Carry on
  this panel** keeps a copy in the panel itself, so it travels with the panel file. Whoever opens
  that panel sees it under **Scenes** as **This panel**, can use it straight away, and can **Keep in
  my library** to have it for every panel. A panel needs no copy to play the scenes it already has;
  carrying one is for handing the preset on.

  Under
  **Controls' own** is every animation the controls already have, each shown as a scene of one
  clip. It is the same animation, not a copy: move or stretch it here and the control's animation
  changes. Below them, **Off the timeline**, is what has no place on a scene's clock: each control's
  transitions, which ease a state change (a knob's **Lift** or **Grip**), and its own motion (a Tab
  container's **Slide**). They are listed, not played here; **Animation tab** goes to the panel, its
  Animation tab on that control, where they are edited.
- **Timeline** (bottom). A track for each place a scene plays on.
  - Drag the ruler to scrub.
  - **+ Marker** (by the scene's name) puts a marker on the ruler at the playhead: a flag at a moment
    that calls one of your scripts' actions as a play passes it, in Preview and the plug-in. Click its
    flag to name the action under **Calls** (the actions your scripts register with
    `ce.core.action` are offered) or to change its time; drag the flag to move it; **Delete** takes
    it out. A loop calls it every time round, and a scene driven by a control calls it as the hand
    moves the scene forward past it. On a driven scene, **Going back too** calls it as the hand
    takes the scene back past it as well; the action is told which way (`direction` is `"forward"`
    or `"back"`), so a script can say where the hand has got to either way. With reduced motion the
    scene jumps to its end and calls them all. A grey flag has no action yet.
  - Drag a clip to move it, Alt+drag to copy it, or drag its right edge to make it longer.
  - The arrow keys nudge a clip, and Delete removes it.
  - **Snap** sets the grid.

**Play scene** plays the scene at **1×**, **0.5×** or **0.25×**. The stage only moves under the
playhead. While you are designing, a scene does not start by itself. Undo (Ctrl+Z) in the Designer
undoes the Designer's own changes. Scenes are saved in the panel, and Ctrl+S in the Designer saves it.

In Preview and in the exported plugin, a scene plays by itself when what it waits for happens:

- **A scene that ends holds its last frame** until something starts it again.
- **A trigger that comes again while the scene plays** starts it again from the beginning.
- **A looping scene** starts again each time its length has passed.
- **With your system's "reduce motion" setting on**, a scene goes straight to its last frame.

On the design canvas nothing moves by itself, and in the Designer a scene moves only under the
playhead.

A script can do the same:
- `ce.anim.play("Intro")` plays a scene by its name.
- `ce.anim.seek("Cover", 0.5)` holds a scene at a point, which lets a script be its clock. On a
  driven scene it moves the scene there until the control moves it again.
- `ce.anim.effect("Lamp", "Pop")` plays one effect from the library, or one of the panel's presets,
  without a scene. `ce.anim.effect("Cutoff", "Ring sweep")` sweeps a knob's ring.
- `ce.anim.swap("Readout", "Saw", "roll")` changes a control's words with a transition.
- `ce.anim.pattern("Wave", { speed = 40 })` changes a pattern while it moves.

The scripting manual has the details.

#### Showcases

CEditor installs seven folders of example panels next to the **Control set starters**, in
`CE/panels/`. Each panel shows off something the Designer can do. Open one with **File › Open**,
then choose **Preview** to play it, or open **Diversion (animations)** to see how it is made.

- **Film Festival:** title sequences in the manner of well-known films.
- **Song Book:** panels named after songs, acting out what each is about.
- **Mechanisms:** gears, a tape machine, a music box, a domino run and a clock.
- **Gallery:** art movements set moving.
- **Animated Synths:** working panels for a Moog Subsequent 37, a Roland JU-06A, a Korg minilogue
  xd and a Yamaha YC61, every control bound to the instrument's profile. They move with what you
  play and turn: the Moog's signal path glows with its mix and sends each note down it, the JU-06A
  lights its keys and steps out each note's echoes, the minilogue's screen names what you touched,
  and the YC61 draws the wave its drawbars make and turns its rotary speaker at the speeds it is set
  to, ramping between slow and fast.
- **Showpieces:** four panels that put the whole animation editor to work at once, as instruments.
  **Reactor** is a fusion console whose core knob drives everything: its rings turn faster and
  glow hotter as you turn it up, and past 80% it reads CRITICAL. Hold **IGNITE** to fire it, with
  shockwaves and a shudder through the panel; press **SCRAM** to cool it down. **Night Drive** is a
  road at sunset that you drive by hand: pull the road toward you and it moves, flick it and let go
  and it coasts to a stop. As you go the sun sets, night falls and a city rises at the end, while
  the speedometer, the trip computer and the clock follow your driving. Move the pointer across the
  sky to look around, switch on the **LIGHTS**, and tune the radio. **Deep Zoom** is a dive of a
  million times: scroll up and you fall from a galaxy to a star, a planet, a city at night, a room
  under a skylight, the synth on its desk and, at the bottom, one knob. Turn it, and a light climbs
  back up through every world; scroll down beside the knob to rise and see each one answer.
  **Storm** is a coast at night where you are the weather: the **RAIN** fader runs from a clear
  night to a downpour of 300 drops, sweeping the pointer across the sky raises a wind that leans the
  rain, bends the pines and drives the clouds and the waves, and a click on the sky strikes
  lightning there, with thunder as late as the strike is far. A barometer, a rain gauge, a wind
  meter and a screen read the storm, and it rolls in by itself as the panel opens.
- **Components:** a folder for each kind of control, with a panel for each group of the presets it
  comes with. Every control wears one preset, captioned with its name, what plays it and what it
  does, and each panel is in a control set of its own. **Knob** is the first: **Knob Numbers**,
  **Ticks**, **Touch**, **Turning**, **Attention**, **Gestures** and **Words**, and **Knob
  Together**, whose scenes play one effect along a row of knobs. **Slider** is the second, on
  faders: **Slider Numbers**, **Ticks**, **Touch**, **Moving**, **Attention**, **Gestures** and
  **Words**, and **Slider Together**, a mixing desk's row. **Button** is the third, each key drawn as
  its set draws one: **Button Press**, **Attention** and **Gestures**, which move the whole key;
  **Light**, **Switch**, **Words** and **Signals**, which play on the key's own parts (its lamp,
  the key, its legend and caption); **Thrown**, words rising from the key; **Hold**, a timed button
  held to confirm; and **Button Together**, a row of keys that pop in, rise in turn, pass a press
  along when you click the first, and chase a light along their bars. **Choice group** is the
  fourth, in its five styles: **Choice group Attention** and **Choosing**, which move the whole
  group; **Thumb**, the mark of the choice travelling to the next; **The chosen**; **Appear**, the
  options arriving one after another; **Hover**; **New options**, three groups that take a new list
  when you choose another section above them; and **Choice group Together**, rows of groups that
  cascade in, rise in turn, and pass a pulse along when you choose on the first. **Meter** is the
  fifth, each meter drawn as its set draws one: **Meter Attention**; **Needle**, a valve VU's needle
  sweeping, kicking and trembling; **Readout**, readings that roll, spin and push as the level moves;
  and **Meter Together**, rows of lamps that power on in turn, move like an analyser, chase a peak
  and bounce on the beat; then **Meter Parts**, **Meter Level**, **Meter Ballistics** (five needles
  on one signal, each moving its own way), **Meter Segments** and **Meter Words**, each meter on a test
  signal of its own so it moves in Preview with nothing plugged in. **LCD** is the sixth, kept apart
  from every control set: each screen wears one of the LCD's own palettes (green STN, amber,
  blue and white, a cyan VFD, a red LED, a white OLED). **LCD Motion** and **LCD Screens**; **LCD
  Power & Backlight**, the screens powering on as Preview starts, one that dims when nothing new
  comes and one that flashes when you press SAVE; **LCD Change**, each screen reading the knob under
  it; and **LCD Pages**, three pages each, a soft key on the screen for the next. **Keyboard** is the
  seventh, each panel in a set of its own: **Keyboard Attention**, **Playing** (the panel in D
  minor), **Travel**, **Light**, **Notes in**, **Words** and **Together**, most of their keyboards
  playing their demo in Preview. **Pixel Display** is the eighth, each panel in a set of its own
  that dresses its screens (an OLED, a red LED matrix, a VFD, a reflective LCD, green phosphor):
  **Pixel Display Attention**, **Screens**, **Power & Backlight**, **Change** (each screen reading the
  knob under it), **Pages**, **Every element** and **Phosphor**. **Envelope** is the ninth, each panel
  in a set of its own: **Envelope Attention**, **Play** (a keyboard under it to play), **Trace**,
  **Stages** (two of them a DAHDSR, for its stage names), **Shape** and **Edit**. **XY pad** is the
  tenth, each panel in a set of its own: **XY pad Attention**, **Puck**, **Trail**, **Field**,
  **Corners**, **Readout** and **Demo**. **Step Sequencer** is the eleventh, each panel in a set of
  its own: **Step Sequencer Attention**, **Playhead**, **Trigger**, **Grid**, **Words**, **Edit** and
  **Demo**. **Pitch and mod wheels** is the twelfth, each tile a pitch wheel and a mod wheel side by
  side: **Pitch and mod wheels Attention**, **Wheel**, **Light**, **Readout**, **Trace** and **Demo**.
  **Drum Pads** is the thirteenth, each tile a General MIDI kit: **Drum Pads Attention**, **Strike**,
  **Light**, **Roll**, **Words** and **Demo**. **Crossfader** is the fourteenth: **Crossfader
  Attention**, **Handle**, **Blend**, **Words** and **Demo**. **Chord Pad and Arp** is the fifteenth:
  **Chord Pad and Arp Attention**, **Chord**, **Walk**, **Words** and **Demo**. **Note Ribbon** is the
  sixteenth: **Note Ribbon Attention**, **Touch**, **Notes**, **Glide** and **Demo**. **Transport** is the
  seventeenth: **Transport Attention**, **Beat**, **Position**, **Tempo** and **Demo**. **Matrix** is the
  eighteenth: **Matrix Attention**, **Routes**, **Hand** and **Demo**. **Looper** is the nineteenth:
  **Looper Attention**, **Loop**, **Curve**, **Record** and **Demo**. **Macro** is the twentieth: **Macro
  Attention**, **Knob**, **Lanes**, **Links** and **Demo**. **Turing machine** is the twenty-first:
  **Turing machine Attention**, **Step**, **Chance**, **Gate** and **Demo**. **Recorder** is the
  twenty-second: **Recorder Attention**, **Playback**, **Record**, **Take** and **Demo**. **Orbit** is the
  twenty-third: **Orbit Attention**, **Paths**, **Output**, **Links** and **Demo**. **Kinetic** is the
  twenty-fourth: **Kinetic Attention**, **Ball**, **Walls**, **Output** and **Demo**. **Constellation** is
  the twenty-fifth: **Constellation Attention**, **Probe**, **Stars**, **Output** and **Demo**. **Timbre**
  is the twenty-sixth: **Timbre Attention**, **Puck**, **Anchors**, **Output** and **Demo**. **Router** is
  the twenty-seventh: **Router Attention**, **Input**, **Curve**, **Lanes** and **Demo**. **Phrase** is
  the twenty-eighth: **Phrase Attention**, **Play**, **Shape** and **Demo**. **Setlist** is the
  twenty-ninth: **Setlist Attention**, **Change**, **Ahead** and **Demo**. **Harmoniser** is the
  thirtieth: **Harmoniser Attention**, **Chord**, **Keys** and **Demo**. **Split Zone** is the
  thirty-first: **Split Zone Attention**, **Route**, **Zones** and **Demo**. **Constraint** is the
  thirty-second: **Constraint Attention**, **Rule**, **Bars** and **Demo**. **Numpad** is the
  thirty-third: **Numpad Attention**, **Keys**, **Display** and **Demo**. **Panic** is the thirty-fourth:
  **Panic Attention**, **Alarm**, **Fire** and **Demo**. **Touch strip** is the thirty-fifth: **Touch strip
  Attention**, **Touch**, **Light**, **Readout** and **Demo**. **Label** is the thirty-sixth, the first of
  the layout and text controls: **Label Attention**, **Arrive**, **Change**, **Ink** and **Demo**. **Combobox** is
  the thirty-seventh: **Combobox Attention**, **Choose**, **Open**, **Place** and **Demo**. **Listbox** is the
  thirty-eighth: **Listbox Attention**, **Hover**, **Select**, **Rows** and **Demo**. **Text input** is the
  thirty-ninth: **Text input Attention**, **Focus**, **Type** and **Demo**. **Number** and **Range**
  are the fortieth and forty-first: **Number Attention**, **Count**, **Step** and **Demo**, and the same four for
  **Range**. **Progress bar** is the forty-second: **Progress bar Attention**, **Fill**, **Done** and **Demo**. **Shape** is the
  forty-third: **Shape Attention**, **Line**, **Body** and **Demo**.

Most of them play by themselves. A few wait for you:

- **Blue Monday** and **Tape Machine** follow the transport: press Play.
- **Every Breath You Take** follows the pointer, and **Gear Train** turns with its knob.
- **Domino Run**, **Clockwork**, the **minilogue xd** and the **YC61** run scripts of their own. A
  panel opened from a file runs no script until you trust it, so choose **Enable scripts for this
  session** in the bar at the foot of the window. Until then, a marker that calls one of the
  scripts' actions says so in the script console.
- The **Showpieces** run scripts of their own (trust them as above): the Reactor's script spins the
  core up and down, and the Night Drive's works out your speed and keeps the trip computer and the
  radio, and the Deep Zoom's names on the screen under its knob how far up the knob reaches. The
  Storm's script is its wind, its lightning and its instruments, and rolls the storm in. Without
  them, Reactor still turns with its knob, the road still moves under your hand, the dive still
  follows the wheel and the storm still follows the RAIN fader and the WIND knob.
- The **Animated Synths** answer MIDI from the synth or a keyboard, and the minilogue's step lamps
  and the JU-06A's beat lamp follow the transport.
- Most of the **Components** knobs, faders, buttons and choice groups wait for your hand: hover,
  press, turn or move, let go, flick, a turn of the wheel, a double-click or a long press, or a
  choice, as each caption says. Nothing is plugged into **Meter Readout**, so a small script moves
  its meters; trust its scripts for the readings to change. **LCD Change** and **LCD Pages** do the
  same, turning their knobs and pages; **LCD Power & Backlight** powers on once, as Preview starts,
  so stop and start Preview to see it again. The **Keyboard** panels play their demos by
  themselves and under your hand; **Echo MIDI in** waits for a MIDI keyboard played into CEditor,
  and the power-on sweep and the scale reveal play as Preview starts. **Pixel Display Change**,
  **Pages**, **Every element** and **Phosphor** run small scripts (turning knobs and pages), so trust
  them; **Pixel Display Power & Backlight** powers on as Preview starts, and its SAVE is yours to
  press. The **Envelope Play**, **Trace** and **Stages** envelopes play their own notes in Preview,
  and **Run on notes**, **Loop while held** and **Legato** follow the keyboard under them too (hold
  a key and press another). **Envelope Shape** runs a small script that reshapes two of them, so
  trust it; its other two draw themselves as Preview starts, so stop and start Preview to see that
  again. **Envelope Edit** waits for your hand: point at a point and drag it. Most of the **XY pad**
  pads move by themselves in Preview, and each takes your hand when you grab its puck; **XY pad
  Puck** waits for it but for **Stretch** (point at a puck, press it, hold it, let it go), as do
  **Grid ripple** (touch it) and **Values thrown** (drag it and let go). **XY pad Attention**'s Look here runs a small script, so
  trust it; **Draw on** draws itself as Preview starts, so stop and start Preview to see it again.
  The **Step Sequencer** panels walk their patterns by themselves in Preview and play no note; in
  **Step Sequencer Edit** click a step or drag across a row to paint, and **Step Sequencer
  Attention**'s Look here runs a small script, so trust it. Most of the **Pitch and mod wheels** move
  by themselves in Preview and send nothing; **Settle**, **Lift**, **Values thrown** and the **Centre
  lamp** wait for your hand (bend a wheel and let go), and **Attention**'s Look here runs a small script.
  The **Drum Pads** grids strike grooves by themselves in Preview and send no note; strike a pad and the
  groove waits for you (in **Drum Pads Roll** hold the closed hat to roll it, or strike a pad's lower-left
  corner to flam), and **Drum Pads Attention**'s Look here runs a small script, so trust it. Most of
  the **Crossfader** handles move by themselves in Preview and send nothing; **Lift** and **Settle** wait
  for your hand (drag the handle and let go), and **Crossfader Attention**'s Look here runs a small script.
  The **Chord Pad and Arp** panels play by themselves in Preview and send nothing: take a chord on a
  Chord Pad and its progression waits for you (your chord does play); the Arps are stopped and walk
  their chord by their Demo, so press **Run** in the inspector to hear one. **Chord Pad and Arp
  Attention**'s Look here runs a small script. The **Note Ribbon** strips play by a finger of their own in
  Preview and send nothing; put your finger on one and it waits for you (your notes do play), and **Note
  Ribbon Attention**'s Look here runs a small script. The **Transport** panels run a clock drawn by
  itself in Preview, never the panel's real one; press **Play** on any of them to run the real clock,
  which they all show, and **Transport Attention**'s Look here runs a small script. The **Matrix**
  panels move their amounts by themselves in Preview and send nothing; take a cell and it waits for you.
  **Matrix Hand**'s Change flash is set by a small script, as a synth would set it, and **Matrix
  Attention**'s Look here runs one. The **Looper** panels run their loops in Preview, bound to nothing,
  so nothing is sent; **Looper Record** and **Demo** draw takes by themselves, and pressing in a lane to
  record makes them wait for you. **Looper Attention**'s Look here runs a small script. The **Macro**
  panels' knobs are turned by themselves in Preview, and nothing is sent; turn one and it waits for you.
  **Macro Attention**'s Look here runs a small script. The **Turing machine** panels run their clocks in
  Preview, bound to nothing, so nothing is sent; **Turing machine Demo**'s draw their registers by
  themselves, and painting the bars makes them wait for you. **Turing machine Attention**'s Look here
  runs a small script. The **Recorder** panels' own takes are empty, so they play nothing out; their
  Demos play and record takes of their own, and clicking one to arm it makes it wait for you.
  **Recorder Attention**'s Look here runs a small script. The **Orbit** panels run their clocks in
  Preview, bound to nothing, so nothing is sent; **Orbit Demo**'s move by themselves, and pressing on one
  makes it wait for you. **Orbit Attention**'s Look here runs a small script. The **Kinetic** panels run
  their balls in Preview, each launched its own way, bound to nothing, so nothing is sent; **Kinetic
  Demo**'s move balls of their own, and flinging the ball makes them wait for you. **Kinetic
  Attention**'s Look here runs a small script. The **Constellation** panels let their probes wander in
  Preview, each at its own pace, bound to nothing, so nothing is sent; **Constellation Demo**'s move the
  probe by themselves, and dragging the probe or a star makes them wait for you. **Constellation
  Attention**'s Look here runs a small script. A **Timbre** pad has no clock of its own, so on the
  **Puck**, **Anchors** and **Output** panels each puck is moved by a Wander demo, each from a place of its
  own, bound to nothing, so nothing is sent; **Timbre Demo**'s show both Demos, and dragging a puck makes
  it wait for you. **Timbre Attention**'s Look here runs a small script. A **Router** moves only as its
  controller does, so on the **Input**, **Curve** and **Lanes** panels each input is swept by a Demo, each
  from a value of its own, bound to nothing, so nothing is sent; **Router Demo**'s show both Demos, and
  dragging a curve node makes them wait for you. **Router Attention**'s Look here runs a small script.
  The **Phrase** panels run their own clocks in Preview, each at its own pace, and play their patterns on
  their channel; **Phrase Demo**'s stand stopped, drawing patterns of their own and playing nothing, and
  painting a cell makes them wait for you. **Phrase Attention**'s Look here runs a small script. A
  **Setlist** changes only under a hand or a pedal, so on the **Change** and **Ahead** panels each set of
  seven songs is stepped by a Demo, each from a song of its own, and nothing is recalled; **Setlist Demo**'s
  show both Demos, and clicking a row makes them wait for you. **Setlist Attention**'s Look here runs a
  small script. A **Harmoniser** sounds only as a key is played, so on the **Chord** and **Keys** panels
  each plays a tune by a Demo, each in a key of its own, and nothing is sent; **Harmoniser Demo**'s show
  both Demos, and pressing a key makes them wait for you. **Harmoniser Attention**'s Look here runs a small
  script. A **Split Zone** routes only what a keyboard plays, so on the **Route** and **Zones** panels each
  is played across its zones by a Demo, each split at a note of its own, and nothing is sent; **Split Zone
  Demo**'s show both Demos, and pressing a key makes them wait for you. **Split Zone Attention**'s Look here
  runs a small script. A **Constraint** moves only under a hand, so on the **Rule** and **Bars** panels each
  cell's bars are taken in turn by a Demo, each under a rule of its own, and nothing is sent; **Constraint
  Demo**'s show both Demos, and dragging a bar makes them wait for you. **Constraint Attention**'s Look here
  runs a small script. A **Numpad** types only under a hand, so on the **Keys** and **Display** panels each
  pad types by a Demo, each over a range of its own, and nothing is sent; **Numpad Demo**'s show both
  Demos, and pressing a key makes them wait for you. **Numpad Attention**'s Look here runs a small script.
  On the **Panic** panels the **Fire** buttons and **Panic Demo**'s are pressed by a Drill, and nothing is
  sent; pressing one for real is (it silences what it silences), and makes the Drill wait. **Panic Alarm**'s
  Scope ticks button silences the drums only, channel 10. **Panic Attention**'s Look here runs a small
  script. A **Touch strip** moves only under a finger, so on its panels each strip is tapped, or slid
  along, by a Demo, and nothing is sent; touch one and it waits for you. **Touch strip Attention**'s Look
  here runs a small script.
  On the **Label Change** and **Ink** panels the words are changed by a Demo (the Caret's typed), and in
  **Label Arrive** they come in as the panel opens: stop Preview and start it again to see them come.
  **Label Attention**'s Look here runs a small script.
  On the **Combobox** panels each box is chosen by a Demo where something plays as the choice changes, and
  nothing is sent; in **Combobox Open** click a box to open its list (Arrow turn, Drop, Glide), and opening
  one makes its Demo wait for you. **Combobox Attention**'s Look here runs a small script.
  On the **Listbox Hover** and **Select** panels each list is browsed by a Demo, and nothing is sent; point
  at one and it waits for you. **Listbox Rows**' Cascade plays as the panel opens: stop Preview and start it
  again to see it. **Listbox Attention**'s Look here runs a small script.
  A **Text input** moves only as it is typed in, so on its **Focus** and **Type** panels each field is typed
  into by a Demo, and nothing is sent; click into one to type yourself (Enter commits, and that is sent).
  **Text input Attention**'s Look here runs a small script.
  On the **Number** and **Range** panels each spinner but Attention's is moved by a Demo, and nothing is
  sent; press one and it waits for you (a step you take is sent). Their Attention panels' Look here runs a
  small script.
  On the **Progress bar** panels each bar but Attention's is filled by a Demo; **Progress bar Attention**'s
  Look here runs a small script.
  The **Shape** panels play by themselves; **Shape Line**'s Draw on plays as Preview starts, and **Shape
  Attention**'s Look here runs a small script.
  **Focus nod** nods when Tab reaches it: click the panel, then press Tab. **Numbers** and
  **Attention** run a small script each (a synth sending new values; a "look here"), as do
  **Button Light** (a synth switching a toggle) and **Button Signals** (an alert); **Beat pulse**
  and **Beat blink** follow the transport.

## 9. Scripts

When the ordinary settings are not enough — one knob moving three others, a display showing the
name of the patch, a light blinking on a timer — you can attach a script. Scripts are written in the
**Behavior Designer**, which opens in a **Script Workspace** tab: press the **Scripts** button in the
context bar, or choose **File → New Script Workspace**.

The [scripting manual](scripting-manual.md) explains scripting from the beginning; start with
[Scripting: getting started](scripting-getting-started.md).

The dock on the right of the code has four tabs, and opens on the one you used last: **Insert**
(the commands and your controls, to insert), **Library** (scripts you saved to reuse), **History**
(earlier versions of the script) and **Values**. **Values** lists the values in the statement the
caret is in, with what each means and any problem with it, and the code shows which: a faint band
over the statement, a light box around the value under the pointer, an outlined box around the one
you are editing. A colour's swatch opens the display panel's **Colors** tab, which shows in the
script workspace for this (and from the **Dock** button on the left, which has a setting of its own
here: a dock left open in the panel editor stays there, and one the swatch opened closes again when
you finish); the colour is written into the code when you let go, as one step of the editor's undo,
and **Cancel** puts back exactly what was there before. A gradient opens the **Gradient** tab the
same way, with the angle and the stops alone, since a drawing's gradient is always linear. A list of
choices is a dropdown in the row, a font family's of the fonts the panel can use, an image's of
the library's and the panel's images, and a device parameter's (`ce.device.write("cutoff", …)`) of
the parameters of the synth's device profile, each with its name; a number with a unit is a field; a
curve written as four numbers has the **Animation** tab's curve editor under its row, written when
you let go of a handle; and the points of an envelope (`ce.anim.envelope`) have its shape under
their row, with each point to drag, a double-click to add one and **Remove** to take one out,
written when you let go. A row that names one of the panel's controls, by its name or in a path,
has **Select**: the control is selected on the panel when you go back to its tab, and the code is
left as it is. A stroke's dash is drawn in its row as the line it makes. An animation effect's name
(`ce.anim.effect`, and a swap's in `ce.anim.swap`) is shown in its row on a small stand-in, and with
the caret in it the library's effects and the panel's presets are under the row as cards that play
while you point at them; a click on one writes its name. Where an effect plays is a dropdown of the
control's places, named as Diversion's timeline names them, and a scene's name
(`ce.anim.play`, `ce.anim.seek`) a dropdown of the panel's scenes.
The lists are in the code as well: with the caret inside a
value that has one, such as a curve's name, **Ctrl+Space** shows its choices with the one written
selected, and the one you choose replaces the whole value. A property path is completed one part
at a time: inside `"Cutoff."` the list is what Cutoff has, its value and its sections, and the part
you choose replaces only the part the caret is in.

Two things to know from the editor's side:

- **Scripts are paused until you approve them.** When a panel has scripts, a notice says "Scripts
  are paused in <panel>.": a card in the bottom-left corner of the canvas, or, in the Script tab and
  the other workspaces, a bar above the status bar. Press **Enable scripts for this session** to run
  them; the panel stays where it is. The card's **×** folds it to a **Scripts paused** chip, which
  opens it again, and the scripts stay paused until you enable them. CEditor asks again after every
  change to the code, and never remembers the approval in the panel file. Scripts in Python, C++, C#
  or Java need an extra tick, because that code is not sandboxed.
- **Export needs the approval too.** A panel with scripts cannot be exported until its scripts are
  approved.

## 10. Custom components

When none of the ready-made components looks or behaves the way you want, design your own. A
custom component is built from parts — shapes, text, images, hit zones — and can have its own
inputs, outputs and settings, so that every copy on a panel can carry, say, its own label.

### Making one

Import one or start one, change it, choose what a panel may change about it, and export it:

1. Start from one of these:
   - **File → New Custom Component** opens an empty component in a **Forger (components)** tab.
   - **File → Import Component...** (or a component file dropped on the window) brings in a
     `.ceditor-component.json` file, puts it in your library and opens it.
   - **File → Open Component from Library...** opens one you saved before.
   - On a panel: insert a **Custom Component** (Insert → Values & Sliders → Custom Component, or
     from the icon rail), select it and press **Forger (components)** on the canvas (or **Open Forger (components)** at the foot of the properties panel).
2. Draw the component with the tools along the bottom of the canvas: **Select** (V), **Shape**,
   **Text** (T), **Hit Zone** (H) for the parts that react to the mouse, and **Interactive** (I) for
   ready-wired knobs, sliders and buttons. **Starters** gives you a beginning to work from. Press
   **?** for the designer's shortcuts. The properties panel works for the component as it does for
   a control on a panel, in its own tab too.
3. On the properties panel's **Settings** tab, choose what a panel can change on each copy (see
   below).
4. Press **Export...** in the designer's header (or Ctrl+S in a component's own tab). Give it a
   **Name** and a **Version** (it suggests the next one after what your library holds under that
   name) and, if you like, a line on **What changed**. Under **Save to**, tick **My component
   library**, **A file** (a `.ceditor-component.json` to keep or give to someone), or both, and
   press **Export**. **Details** opens the description, category, tags, author and licence the
   library shows and searches; they are filled in from the last version you exported.
5. On a panel, press **Back to Panel**. A component exported from a panel stays there as a linked
   copy of what you saved.

The Export window checks three things: that the component draws something, that something on it (a
hit zone) changes its value, and that every setting a panel may change points at something that
still exists. A warning never stops the export; a display, for one, rightly has no hit zone. A
setting that points at nothing has a **Remove** button beside it. These are the only checks: the
designer does not grade a component while you draw it.

The **Settings** tab has two lists:

- **Values.** Every value the component has (made on the Interact tab) is the panel's: a panel can
  bind it to a synth parameter on the Device tab, link it to other components, and the exported
  plug-in automates it. Nothing has to be published. Switch **Panel can use it** off for a value
  only the component itself uses.
- **Settings the panel can change.** What each copy on a panel can set for itself, such as a label's
  text or a colour. **+ Add a setting** lists the component's own layers under **Texts**,
  **Colours**, **Images** and **Show / hide**. A setting shows the component's own value, and
  changing it here changes the component, so a copy starts as the component looks. Click a
  colour's swatch to colour it in the dock's **Colors** tool with its layer selected, or type its
  code. Click a setting's name to rename it (the name is what the panel's author sees), and ✕ to
  remove it.

The **Shapes** palette down the left is for drawing. It opens folded, two narrow columns of its
tools, so the artboard has the room; point at a tool for its name and key. The first of the three
buttons at its foot unfolds it with the group names, and it stays the way you leave it.

A selected layer is styled in the bar along the top of the designer (**Fill**, **Gradient**,
**Stroke** with its width beside it, **Corners** for the corner radius, **Opacity**, and for text
its colour, size and words) and in the dock's **Colors** and **Gradient** tools. The bar shows only
what draws on the selected layer: an ellipse, a ring or a capsule is always round, so it has no
**Corners**, and nor has a polygon (both take a **Gradient** over their fill); a line has only
**Stroke**; and an arc takes its colour and thickness from its own settings on the
inspector's **Display** tab, so the bar shows only its **Opacity**. Beside them are
the layer's own buttons (duplicate, copy, paste, order, make interactive, lock, delete). On a
narrower window those are under one **Layer** button, and on a laptop-sized one the style controls
have a row of their own, so all of them stay in sight.

The strip under the canvas has **Snap**, **Grid** and **Smart** for snapping, **View** and **?** for
the shortcuts. **View** lists what the canvas shows (**Measure**, **Bounds**, **Generated names**
when the component has generated layers, **Hit zones** and which of them are drawn when it has hit
zones, **Rulers**) and the **Zoom step**, how far the status
bar's **−** and **+** zoom. On a narrow window the strip takes a second row rather than hide
anything. **Starters** replaces the component with a ready-made one, and its first entry, **Blank
canvas**, clears it. Both ask first when there is a layer to lose, and undo takes either back.

The inspector in the dock has four tabs. **Object** holds the selection's name, position, size and
rotation, and **Rotate around arc centre** when the component has an arc to turn around. **Display**
holds the settings of an arc and of a hit zone, and **Behavior** what a hit zone does and which value
it drives; for anything else the two are greyed out, and pointing at one says why. **Preview** holds
what the canvas shows while you work.

While the designer is open, the dock's **Colors** tool colours the fill of the layer selected on its
surface (several selected layers take the colour together; with none selected it changes nothing),
and the status bar's grid, snap and zoom are the designer's. **Preview** on the icon rail switches the
designer between **Preview** and **Edit**, as the buttons in its header do. Selecting layers and
switching between **Preview** and **Edit** are not edits: they do not mark the panel as changed or add
a step to undo. **Simple** and **Advanced**, at the foot of the properties panel, decide how much of
the component's workings the properties panel shows. In the **Layers** list, five or more layers named
the same but for a number (tick0 to tick10) fold into one row; click it to open it. It opens by
itself when you select one of them on the canvas.

A behaviour is what turns the mouse, the keys or the wheel into a value. Each has four switches,
the **Input** chips beside it on the Interact tab (and under **Interaction** in **Advanced**,
**Behaviors (flat list)**): **Pointer** (drag and click), **Keyboard** (arrow keys, Home and End),
**Wheel** and **Snap** (values land on the channel's steps). They apply on the panel, in the designer's Preview and in an exported
plug-in. A new slider or dial starts with Wheel on, a button, toggle or pad with it off; turn it
off on a control that should leave the wheel to scrolling the page, or to what lies under it.

A grab area's **momentaryValue** action holds its channel on while it is pressed, by the pointer or
by Space or Enter, and turns it off again when it is let go, as a momentary button does;
**toggleValue** flips it on each click.

A channel's **Curve**, under **Formatting & Mapping**, maps how far the control is turned to the value
it gives, as a small graph beside it shows. **Linear** follows the travel. **Exponential** and
**Logarithmic** bend it, through the **Centre value**, the value at half travel: half way round an
Exponential 20 Hz to 20 kHz knob is 632 Hz by default. **S-Curve** is slow at both ends. **Stepped**
clicks into **Steps** positions, and **Hysteresis** holds a step until the control is that share of a
step past its edge. **Bipolar** rests at its centre (a double-click returns there) and offers bindings
**-1 to 1**, so artwork can grow both ways from the centre. **Dead Zone** holds the centre value over a
band around the middle; Bipolar takes a dead zone too. The drag, the wheel and the keys move by travel,
and so does artwork bound to the channel's **0 to 1**. An exported plug-in gives the parameter the same
curve, so a DAW's automation lane drawn half way sits where the knob is at half travel.

You can also turn existing artwork into a component: select some backgrounds, images, shapes,
labels, knobs, sliders, buttons, switches or meters and choose **Edit → Create Component from
Selection...**. A window asks for the component's name and, for knobs, sliders, buttons, switches and
meters, how they come in. **As layers** makes each part a
layer you can select, move, restyle and recolour (housing, track, value arc, cap, pointer, ticks;
a slider's track, fill and fader cap), wired to the value by bindings the **React** tab
shows, with their colours still linked to the set's colour roles. **As one exact part** keeps the
knob as it was, drawn by the panel's own knob code. Every set's controls come in as layers, Iris and
Satellite aside (they are drawn whole): a plate in perspective, a skirt, an insert, a drop shadow
(a layer of its own under its part), grooves, a bar pointer, a second scale and the scale's numbers;
every fader cap, its sheen, glow and finish; a key's shadow, a switch's lamp or bat lever, a meter's counter and
a fill drawn in a pattern. A plate that turns with the value turns its outline while its light and
shadow stay put, as on the panel. What a layer does not draw yet (a control form that is not made
of parts) comes in as one exact part, and the window names it and why. A rendered plate, fader cap,
key or meter housing comes in as a layer that draws the same lit picture, its ridges turning under a
light that stays put. A track, value arc or dot pointer in a gradient, a picture or a finish keeps
it. A label that rides the pointer or the fader cap moves with the value, upright. A knob's name,
value and range ends are Labels of their own: selected with it (**Alt+click** takes them all), they
come in too, a value Label as a layer that reads the knob's value as the synth does (a frequency, a
pan position, a note name, a table entry, a plus sign on positive values). A range (two
handles) or a band (a value between them) comes in with a value for each handle, kept in order: the
fill runs from one to the other, the ticks light between them, and a press on the track takes the
handle nearest to it, as on the panel. The fill is moved by both ends: on the **React** tab, the
start's binding has **Combine** set to **Add to the bindings before it**, so its value is added to
what the end's binding wrote. The grab area's row on the **Interact** card says it **Takes** the
nearest of the handles. Handles that may pass each other (**Allow Handle Cross**) or wrap round the
end come in too, kept in no order: their fill and lit ticks run from whichever handle comes first,
and on a knob that wraps, round through the gap. Those bindings read the end **Minus** the start,
a field on the **React** tab: a binding's source less another value, how far apart two handles are
and which way round. A knob made into layers turns about its own centre when the component holds several: its
behaviour is **Measured in** its grab area, not the whole component. A meter on a decibel scale
comes in as layers that place the reading, and the held peak, on that scale, as the meter does: its
bindings' **Scale** is **Decibels**, from **Floor dB** to **Ceil dB**. A meter part coloured by the zones keeps them: lit cells, scale
marks and a fill by where they sit (cells of any shape, outlined or not), a needle, lamp, legend or
counter window by the zone the reading is in, stepped or blended, and blended as the meter blends
them even where the part is see-through. A bar meter on a track you can see through shows its fill
through a mask as wide as the reading. A meter
that shows another control's value keeps showing it: the knob that came into the component with it,
or the control that stayed on the panel. The **Interact** card lists a value no grab area moves under
**Set by the panel**, with what it changes and what it follows; **Value From** there, or in the
value's **Definition** (Advanced), changes it: its own value, another value of
the component, or a knob or slider on the panel. A control drawn in a classic design (**Core › Control
design**: Flat disc, Moulded pebble, Studio needle and the rest) comes in as layers that draw that design in its
own colours: a knob as the drawing itself, shape by shape, its pointer or cap turning with the value;
a button, switch or meter in a base design as the design's parts, and in a synth set's design as
its drawing too: pressed or switched on it changes as the drawing does, and a meter's needle swings,
its bar grows and its cells light with the reading. A counter's
digits are written by a **Counter Figures** binding on the **React** tab: one figure of the reading
to each window, and each count of figures its own windows, shown while the reading has that many
figures. Counter cells that fill or light come in the same way, a set of cells for each count. A meter that holds its peak (**Peak
Hold**, a **Clip Lamp**, a part that shows the peak) keeps it on its value, held and falling as the
meter's is, and its layers read it as the value's **held peak**: the lamp lights at its level and
stays lit while the peak holds; a range binding with **Inside Only** marks the segment the peak is
in. A button comes in
as its plate and its text, or, drawn as a device, as its housing, key, symbol, indicator and legend
with its caption; a switch flips its value on a click, a button holds it on while pressed, and the
parts move and light up as they did. A button that fired otherwise keeps doing so: on the
**Interact** card its behaviour **Fires** when pressed, when released, after a hold (**Hold ms**),
on a double click (**Clicks**, **Within ms**), again and again while held (**Delay ms**, **Every
ms**) or only while held, and **Afterwards** it is ready again, disabled, or locked for a time
(**Locked ms**). A timed button comes in firing after its hold or on its clicks, a one-shot button
firing on release and then disabled (or locked for its lockout), a repeating one again and again
while held. A button that fires sends its value on for a moment, and a switch flips; a held timed
button looks pressed while it is held. Radio, cyclic and combo-box buttons do not come in yet. A meter comes in as its track and its zones' colours covered past
the reading, its segments each lighting as the reading reaches them, or, drawn as a device, as its
housing, face, scale, needle or bar, moving with its value (its reading is a Label of its own, which
comes in as a text layer when it is selected with it); it takes no input, and its
value arrives as a knob's does. A button's or a label's text keeps where it is placed, its lines,
its baseline shift and a line under, through or over it; its icon comes in as a layer of its own.
A button, switch, meter or piece of artwork that is turned or scaled comes in turned and scaled, and
a button is pressed where it is drawn. A control's shadow, bevel and colour filters come with it,
the shadow cast by its plate. Buttons and meters come in as layers only. CEditor saves
the result as a component in your library and puts a linked copy in their place. Each label's text
becomes a setting, so every copy can have its own.

> **Not finished yet:** **Variants**, named looks a copy could pick, are hidden while custom
> components are being made simpler. A component made with variants keeps the look it shows.

### Using saved components

The dock's **Library** tool shows every saved component, drawn as it really looks. Double-click a
card, drag it onto the panel, or press **Place a copy**. **Open in Forger (components)** opens it in a tab of
its own to change and export again, and **Save as file...** writes it as a `.ceditor-component.json`.
The icon rail and the insert search list your saved components too.

An **image strip** is a component drawn from pictures, one per position: an imported strip, a KnobMan
or Blender render, a vendor pack. Its card says **Image strip**, and when the library holds one, a row
above the cards shows **All**, **Made of parts** or **Image strips**. A strip's shapes and colours
cannot be edited part by part; it can be resized, and tinted per layer in **Effects › Filters** (hue
and brightness).

Select a placed copy and the properties panel opens on its **Component** tab (moving on to another
copy keeps the tab you are on):

- Its name and version, and where it came from: your library, or "made on this panel", with
  **Export...** to put it in the library.
- When the library has a newer version, a notice says so and quotes what changed (the line typed at
  Export). **Update this copy** takes it, and **Update all N on this panel** updates every copy
  that has no changes of its own. A copy's value and settings stay as you set them.
- **Value**: where each value starts on this panel, and whether it is bound to a synth parameter
  (click that to go to the **Device** tab).
- **Settings**: what this copy can change, each with a reset arrow. A colour's swatch opens the
  dock's **Colors** tool on it; an image has **Choose image...**.
- **More**: the differences from the library, **Save to library as <version>...** for a copy changed
  in its own designer, **Reset to library**, **Reset settings** and **Detach** (it stays as it is,
  without library updates). Each of these asks first and says what it changes.

The dock's **API** tool shows a placed component's inputs, outputs and properties as one table you
can edit.

### Sharing a component

Your library lives inside CEditor, not as files on disk. To give a component to someone else, export
it with **A file** ticked. On the other computer, use **File → Import Component...** or drop the file
on the window. To give all of them at once, press **Export all...** in the dock's **Library** tool;
**Import...** beside it (or File → Import Component...) adds every component in that file to the
library.

## 11. Saving and sharing

**File → Save** (Ctrl+S) saves the panel as a `.cepanel` file; **Save As...** (Ctrl+Shift+S) saves
it under a new name. A failed save is reported and the panel stays marked as unsaved.

A `.cepanel` file refers to its images, fonts and icons where they are on your computer. On another
computer they are missing. To give a panel to someone else, use **File → Share Panel...**: it writes
one `.cepanelpkg` file with the images, fonts and icons inside, and without your file paths and MIDI
port settings. If some files could not be found, it says how many and lists them in the Console. Open
a shared panel with **File → Open Shared Panel...**, then use **Save** to keep your own editable copy;
the fonts and icons it brought stay in that copy, so it can be shared on again. Files that scripts
read for themselves are not included. See [Fonts and icons](#fonts-and-icons) for which fonts and
icons go along.

Custom components placed from your library go along with their library package, the version each
copy was placed from. Opening the shared panel adds the packages your library does not have and says
which, so the copies are linked there as they were on the author's computer: their Source card can
update them, and the Library dock can place more. A package your library already has under the same
name and version, but with a different design, is kept as it is, and you are told.

**Open Recent** in the File menu lists your recent panels, components, device profiles and script
workspaces.

### Pictures of the design

**File → Export Picture...** saves a PNG of what you designed, for a mock-up, a product page, a
manual, or another program. The picture is drawn by the same code that draws the canvas, so it is
what you see there, without what only the editor shows: the grid, guides, rulers, the selection and
its handles, the dashed "component" outlines and hidden controls. Choose:

- **The whole panel**, as the canvas shows it now. In Preview that means the values the controls show
  there, so you can set them first.
- **The selection**, cropped to what the selected controls draw (a knob's scale can reach outside
  its box). Tick **Only the selected controls, on a transparent background** to leave out the panel
  and whatever is behind them, including the plate of a container they sit in. **Margin** adds room
  around them.
- **A filmstrip of the selected control**: the control at every position, one frame after another
  in one picture. This is how JUCE's LookAndFeel, HISE and KnobMan read a knob, a fader or a switch.
  A knob, a slider, a meter or a component with a number for its value gets as many **Frames** as you
  ask for (64 is usual), from its lowest value to its highest, evenly along its travel. A switch gets
  two (off and on), a button two (up and pressed), and a component whose value is a list one for each
  entry. **Frames down** puts them one under another, which is what most programs expect; **Frames
  across** puts them side by side. The frames are drawn as Preview draws the control, and nothing in
  the panel changes.

**Size** is 1× to 4×: at 2× every panel pixel is two pixels across, and text and shapes are drawn
again at that size, not enlarged from a smaller picture. The window shows the size in pixels before
you export. The file says its size in inches too (96 panel pixels to the inch), so a document or a
page layout places a 2× picture at the panel's own size, only sharper.

If an image or font the panel uses could not be read, the picture is drawn without it and a notice
says so, with the details in the Console.

The picture is a PNG. There is no SVG or PDF export: the controls are drawn from styles, effects and
text the way a web page is, not as vector shapes, so an SVG or PDF of them would only be a PNG inside
another file.

### Reading and editing the file as text

The script editor can show the panel's file as text, one item at a time, and you can edit it there.
Open the **Script Editor**, then **Tools → Panel file**. On the left is an outline: **Panel settings**,
then every control, with a container's controls under it. **Find a control...** searches them by name,
type or id. The screen opens on the control that was selected when you opened the Script Editor.

Each item is written the way the file writes it: only what differs from a new control of that type,
or from a new panel. So a short text means a control close to its defaults, and **deleting a line
puts that property back to its default**. Tick **Every field** to see all of the control's
properties with their defaults, to look up a property's name; that view is for reading only.

Change the text and press **Apply** (or Ctrl+Enter). **Revert** throws your changes away. An edit you
have not applied stays when you look at another item; the outline marks it with a dot. Before
anything is applied, CEditor checks:

- **The text has to be valid JSON.** A mistake is shown with its line; click it to jump there.
- **A control's type and id stay as they are.** Turning a knob into a slider is not an edit. The id
  is what ties the control's scripts, layers and snapshots to it. The panel's `panelGuid` stays too:
  it is the panel's identity to every plug-in exported from it.
- **A name another control already has** is given `_2`, as a rename in the properties panel is.
- **A property that no control in the panel uses** is kept as you wrote it, with a warning to check
  the spelling, because it does nothing.

Some things are not in the text and cannot be changed there, so no edit can lose them: a
container's controls (they are items of their own), scripts (the script screens), the notes (the
notepad), the panel's name (it is the file's name), the host parameter list (made from the controls
on every save), and an embedded image, which shows as a short placeholder and is kept as it is.

An applied edit is one step in the panel's undo history, named after what you edited, such as
"Edit cutoff as text". Go back to the panel and press **Undo** to take it back. **Show on the
panel** goes there with the control selected.

**Values**, above the text, shows the script editor's dock with its **Values** tab alone: the colours,
gradients and choices in the object the caret is in, a `Fill` say, read the way the panel reads them.
A colour's swatch, or a gradient's strip, opens the display panel; what you choose there is written
into the text as typing it would be, so it is an edit like any other, applied with **Apply**. In
**Every field** and in the whole file the values are listed, to read, and nothing is edited.

**Whole file**, at the top of the outline, shows the whole file instead, as **Save** would write it
now, laid out to read. A large panel's file is long (the Roland GAIA's is about 71,000 lines), so the
outline becomes its table of contents: click a control, or **Host parameters**, **Scripts**,
**Shared drawings** or **Notes**, to go to its lines. As you scroll or click, the header says which
line you are at and what it belongs to, and the outline marks that row. **Ctrl+F** finds text
anywhere in the file, starting from where you are; **Enter** goes to the next match. You can select
and copy what is on screen.

The whole file is for reading. To change something, click in it and press **Edit this item** (or
**One item**): it opens as an item, to edit as above. **Whole file** from an item takes you back to its
lines. Embedded images are shortened to a placeholder here, and an edit you have not applied yet is
not in it.

### Autosave and recovery

CEditor's autosave does **not** save your file. It keeps a recovery copy of panels with unsaved
changes, every 20 seconds by default, so that after a crash CEditor can offer to restore your work.
Save to a file when you want your work kept. The options are in **Settings → General**: **Enable
Autosave**, **Autosave Delay**, **Restore Unsaved Work** and **Reopen Last Session**.

### Quitting

When you quit CEditor — **File → Close Program**, Alt+F4 or the window's close button — and something
has unsaved changes, CEditor lists it and asks: panels, script workspaces, components, CTRL49 screens
and device profiles in the Designer. Choose:

- **Save and quit** saves everything that already has a file, waits until each is written, and then
  quits. Something that was never saved, or a component (saved with **Export**), cannot be saved
  without a dialog, so the window stays open and lists what is left: **Cancel**, save those yourself,
  and quit again.
- **Quit without saving** keeps the recovery copy of your open panels first, so **Restore Unsaved Work**
  can offer it next time, and quits.
- **Cancel** goes back to CEditor.

With nothing unsaved CEditor quits at once. If the window is not answering at all, CEditor still quits
after a few seconds, so it can always be closed.

## 12. Exporting a plugin

Choose **Build → Export Plugin**. CEditor deselects everything, opens the panel's **Export** tab in the
properties panel and starts building. The same **Export Plugin** button sits at the top of the Export
tab.

Before it builds, CEditor checks that the panel's scripts are approved, collects every image, font and
icon the panel uses (if one cannot be read, the export stops and says which), and works out which
settings the DAW will be able to automate.

### The Export tab

- **Build** — the **Export Plugin** button, the build log, **Reveal in folder** when it is done, and a
  **History** of recent exports.
- **Plugin** — **Plugin Name** (also the file name; blank means the panel's name), **Version**,
  **Vendor** and **Mfr Code** (a four-letter maker code with at least one capital letter).
- **Identity** — the plugin's unique ID, which a DAW uses to find the plugin again when it reopens a
  project. **Regenerate** gives the plugin a new ID — and then old projects no longer find it. When you
  export a copy of a panel that has already been exported, CEditor asks whether you are making an
  **update** of that plugin or a **new plugin**.
- **Scripting Modules** — leave it on **Auto**; see the [scripting manual](scripting-manual.md).
- **Hardware Restore** — what the plugin does when a DAW project is reopened: **Ask**, **Always** send
  the saved sound to the synth, or **Never**.
- **Scripting Runtime** — **Python: Auto / On / Off**. Auto includes Python only when a script needs it.
- **Formats** — **VST3** is always built. Tick **CLAP** and **LV2** to build those too.
- **Programs** — for a panel that uses a device profile, a bank of presets can become the plugin's
  program list in the DAW.

### Where the plugin goes

The installed CEditor puts the result in `Documents\CEditor\Exports`:

- `<Name>.vst3` — copy it into your VST3 folder.
- `<Name>\<Name>.clap` — a folder; copy the whole folder into your CLAP folder.
- `<Name>.lv2` — a bundle; copy the whole bundle into your LV2 folder.

Exporting again replaces the previous export of the same name.

The installed CEditor exports panels whose scripts are written in Lua, JavaScript and TypeScript. A
panel with Python, C++, C# or Java scripts needs the developer version of the exporter (a source
checkout with a C++ build setup), and then only as VST3. There is no standalone app, AU, AAX or VST2
export.

> **Not finished yet:** some texts on the Export tab are out of date. The **Formats** note says CLAP
> and LV2 need a source checkout — the installed CEditor does build them. The **Build** note says the
> plugin goes into `export-out/` — it goes into `Documents\CEditor\Exports`. The **History** list labels
> every export "VST3". The **Export Defaults** in Settings → General are not used yet.

### The plugin in your DAW

Add the export folder to your DAW's plugin paths, rescan, and load the plugin. Its window opens at
800 × 480 and can be resized; the panel is scaled to fit. It looks and behaves like the panel in
Preview, without the editor around it.

- **MIDI.** The plugin has no MIDI port setting of its own. It uses the port saved in the DAW project,
  or else picks the first hardware MIDI output. MIDI from scripts also leaves through the plugin's MIDI
  output, for the DAW to route. MIDI the DAW sends into the plugin reaches the panel's main device.
- **Automation.** Every control that holds a value becomes a parameter the DAW can automate, named
  after the control. Use clear control names. Meters, displays, note pads and some others do not
  become parameters.
- **Projects.** The DAW project stores every value, the port, and the last sound received from the
  synth. When a project is reopened, **Hardware Restore** decides whether that sound is sent back to
  the synth.

- **Keys.** Keys the panel does not use go to the DAW, so the space bar starts and stops playback and
  the DAW's shortcuts work while the plugin window has focus. The panel keeps what it uses: what you
  type into a text field or a field on its screen, Tab to move between controls, the arrow keys on a
  knob you clicked or in a list it has open, and its panic key (Escape unless the panel sets
  another). Space and Enter go to the DAW even after you click a control; they press a control only
  when you reached it with Tab. In a field you are editing on the panel's screen they type a space
  and finish the edit.
  This is on Windows, where the plugin's window would otherwise take every key.

## 13. HoSTage, the instrument host

HoSTage is a plugin host for playing live, built into CEditor. HoSTage has its own manual — the
[HoSTage manual](hostage-manual.md), also in **Help** — which explains all of it. In short:

- You build a **rack** of parts, each holding a VST3 instrument or an external hardware synth, with
  its own key range, MIDI effects, audio effects and mixer channel, and play the whole rack from a
  keyboard. Splits and layers are part of it.
- Around the rack sit a **sound library** with instant auditioning; **performance tools** — patterns,
  a clip launcher, a looper, a modulation matrix and microtuning; **songs and setlists**; and a
  large-type **Stage** screen with a lock against accidental changes.
- **Control pages** put the parameters you want on the knobs, faders and pads of any MIDI controller,
  eight to a page. On an **M-Audio CTRL49**, each control page is shown on the keyboard's colour
  screen, with the name and value of every knob — that is how you build screens for the CTRL49. See
  the HoSTage manual's chapters on controllers and on the CTRL49.

Open it with **File → Hostage...**; it opens in a tab of its own. It saves the rack by itself after
every change.

> **Not finished yet:** loading plugins into HoSTage and driving the CTRL49 work on Windows only.

## 14. Settings

Open **File → Settings...** (Ctrl+,). Changes apply straight away. There are six pages:

- **General** — what happens at start-up (**Reopen Last Session**, **Restore Unsaved Work**, **Check for
  Updates on Startup**, off by default), autosave, the **Interface Size** (80% to 200%; the size of
  everything in the window, canvas included), the grid for new panels, what the canvas shows
  (rulers, guides, distances), and editing distances: how far a pasted or duplicated control is
  offset, and how far the arrow keys move a control (1 pixel, or 10 with Shift). **Play Panel Motion
  Always** is here too. A panel's motion and its Demos hold still wherever the computer asks for
  reduced motion, and Windows asks for it whenever **Animation effects** is off (Settings >
  Accessibility > Visual effects). If your panels do not move in Preview, that is why: turn this on
  and they play in CEditor whatever Windows says. The row tells you what your system asks for now. An
  exported plug-in has no such switch; it follows the computer it runs on.
- **Control Sets** — the ready-made looks for controls: the default for new panels, the built-in sets,
  and your own. Built-in sets must be duplicated before you can change them.
- **Fonts** — add a font from Google Fonts by typing its name (this needs the internet once; the font
  is then kept on your computer), or import font files (.ttf, .otf, .woff, .woff2). See
  [Fonts and icons](#fonts-and-icons).
- **Icons** — add icons from Google's free icon set (Material Symbols) by searching for them, or
  import icon images (SVG, PNG, JPG, GIF, BMP, WebP). See [Fonts and icons](#fonts-and-icons).
- **MIDI** — the devices your panels talk to, and their MIDI ports (see
  [chapter 5](#5-connecting-to-your-synth)).
- **Scripting Toolchains** — Lua, JavaScript and TypeScript are built in; Python, C++, C# and Java
  need a one-time download, which you can start here.

**Help → Check for Updates** checks whether a newer CEditor exists and tells you; it never downloads or
installs anything. The automatic check at start-up is off by default, because it tells GitHub your
computer's address.

## 15. Known limits

CEditor is a beta. Things to know before you rely on it:

- **Windows first.** The release is built and tested for Windows. Loading plugins in HoSTage and the
  CTRL49 keyboard work only there.
- **Untested on real hardware.** The MIDI has been checked in software, not yet against real synths.
- **Unsigned.** There is no code-signing certificate yet, so Windows SmartScreen warns about the
  installer and about every plugin you export. Choose **More info → Run anyway**.
- **Licence.** CEditor is AGPL-3.0, and exported plugins include JUCE, so they carry the AGPL too: if
  you give an exported plugin to others, you must offer its source. Your `.cepanel` designs are your
  own.
- **Interrogator (device profiles) is partly built.** It edits the profiles it was built with, new ones
  and ones found over MIDI-CI, not other imported profiles. See
  [chapter 6](#6-describing-a-synth-device-profiles).
- **One device for some tools.** The Device tool, Detect devices and Presets work only with the device
  called **mainSynth**.
- **Some tools are partly built.** The dock's **Designer** draws the contents of the Step Sequencer,
  the Envelope and the Turing Modulator only. The CTRL49 Screen Builder cannot send its pages to the
  keyboard itself.

[Known issues](known-issues.md) lists the open problems in detail, and the
[release notes](../RELEASE-NOTES.md) say what this version is.

---

# Part 2: Reference

## Menus

### File

| Item | Shortcut | What it does |
|---|---|---|
| **New Panel** | Ctrl+N | Opens the New Panel dialog: name, starting template and size. |
| **Open Panel** | Ctrl+O | Opens a `.cepanel` file. |
| **New Panel from Device Profile** | | Creates a panel with a control for each parameter of a loaded device profile. |
| **New Panel from Vector Artwork...** | | Builds a panel from an SVG, PDF or Illustrator drawing; see [Importing artwork](#importing-artwork). |
| **Update Panel from Vector Artwork...** | | Applies a revised drawing to the open panel, after showing what will change. |
| **New Panel from Photoshop Artwork...** | | The same from a Photoshop file. |
| **New Panel from Ctrlr Panel...** | | Opens a Ctrlr panel (`.panel`, `.bpanelz`, `.bpanel`, or a program Ctrlr exported) as a new panel, its MIDI map as a new device profile. See [A panel made in Ctrlr](#a-panel-made-in-ctrlr). |
| **Update Panel from Photoshop Artwork...** | | The same update from a Photoshop file. |
| **Open Recent** | | Recently used panels, components, device profiles and script workspaces. |
| **New Custom Component** | | Opens an empty custom component in its own tab. |
| **Import Component...** | | Brings in a `.ceditor-component.json` (or library) file and opens a single component. Dropping the file on the window does the same. |
| **New Component from Vector Artwork...** | | Makes a control from an SVG, PDF or Illustrator drawing, every shape a layer; see [Importing a control you drew](#importing-a-control-you-drew). |
| **New Component from Photoshop Artwork...** | | The same from a Photoshop file, every layer a layer; a knob modelled in Blender comes in this way too, see [A knob modelled in Blender](#a-knob-modelled-in-blender). |
| **New Component from 3D Model...** | | Makes a control of a glTF model's objects, rendered by CEditor; see [A 3D part](#a-3d-part). |
| **Open Component from Library...** | | Opens a component from your library in its own tab. |
| **New Device Profile** | | Starts a new device profile in Interrogator (device profiles), from the standard MIDI controllers. |
| **Open Device Profile** | | Opens a loaded device profile in the designer. |
| **Import Device Profile...** | | Loads a device profile from a file. |
| **Discover Device (MIDI-CI)...** | | Starts a new profile by asking a connected MIDI 2.0 device to describe itself. |
| **New Script Workspace** | | Opens the scripts of the active panel in the Behavior Designer. |
| **Open Script Workspace** | | Opens a saved script workspace file. |
| **Diversion (animations)** | | Opens the panel in front's scenes and animations on one timeline, in a tab of its own; see [Diversion (animations)](#diversion-animations). |
| **New CTRL49 Screen** | | Opens a new screen in the Screen Builder. |
| **Open CTRL49 Screen...** | | Opens a saved screen (a `.assignment.json` file). |
| **Save** | Ctrl+S | Saves the panel (or the script workspace or CTRL49 screen in front); with a component's own tab in front, opens **Export**. |
| **Save As...** | Ctrl+Shift+S | Saves under a new name. |
| **Share Panel...** | | Saves a `.cepanelpkg` with images, fonts, icons and library components inside, for another computer. |
| **Open Shared Panel...** | | Opens a `.cepanelpkg`. |
| **Export Picture...** | | Saves a PNG of the panel, the selection, or a filmstrip of the selected control, at 1× to 4×. See [Pictures of the design](#pictures-of-the-design). |
| **Close Tab** | Ctrl+W | Closes the tab in front, asking first if it has unsaved changes. |
| **Hostage...** | | Opens HoSTage, the instrument host. |
| **Settings...** | Ctrl+, | Opens the Settings page. |
| **Close Program** | Alt+F4 | Quits CEditor, asking first when something has unsaved changes; see [Quitting](#quitting). |

### Edit

| Item | Shortcut | What it does |
|---|---|---|
| **Undo** / **Redo** | Ctrl+Z / Ctrl+Y | Undoes or redoes the last change; the menu names it. |
| **History...** | | Shows every undo step of the document; click one to go back to it. |
| **Cut**, **Copy**, **Paste** | Ctrl+X, Ctrl+C, Ctrl+V | The usual. **Ctrl+Shift+V** pastes in the same place. |
| **Duplicate** | Ctrl+D | Copies the selection beside itself. |
| **Delete** | Del | Removes the selection. |
| **Group into Container** | Ctrl+G | Puts the selected controls in a new container. |
| **Create Component from Selection...** | | Turns the selection into a custom component. |
| **Ungroup** | Ctrl+Shift+G | Takes the controls out of a container. |
| **Bring to Front**, **Bring Forward** | Ctrl+Shift+], Ctrl+] | Moves the selection on top of other controls. |
| **Send Backward**, **Send to Back** | Ctrl+[, Ctrl+Shift+[ | Moves the selection underneath. |
| **Tidy Grid**, **Arrange in Circle** | | Arranges several selected controls in a grid or a circle. |
| **Select All** | Ctrl+A | Selects every control. |
| **Copy Style** / **Paste Style** | Ctrl+Alt+C / Ctrl+Alt+V | Copies the look of one control onto others. |

### View

| Item | Shortcut | What it does |
|---|---|---|
| **Zoom In** / **Zoom Out** | Ctrl++ / Ctrl+- | Zooms the canvas, from 10% to 400%. |
| **Reset Zoom** | | Back to 100%. |
| **Fit to Window** | Ctrl+0 | Shows the whole panel. |
| **Zoom to Selection** | Ctrl+Shift+P | Zooms to the selected controls. |
| **Grid** | | Shows or hides the grid. |
| **Snap to Grid** | | Makes moved and resized controls line up with the grid. |

### Insert

Every component, in five groups. [Components](#components) below says what each one is for. Without
an open panel the items are greyed out.

### Build

| Item | What it does |
|---|---|
| **Export Plugin** | Builds the plugin; see [chapter 12](#12-exporting-a-plugin). |

### Window

| Item | Shortcut | What it does |
|---|---|---|
| **Component Tree** | Ctrl+Shift+E | Shows or hides the component tree. |
| **Properties Panel** | Ctrl+Shift+D | Shows or hides the properties panel. |
| **Display Panel** | Ctrl+J | Shows or hides the dock. |
| **Canvas Only** | Ctrl+\ | Hides the tree, the properties panel and the dock at once; again brings back the ones it hid. |
| **Close Tab** | Ctrl+W | Closes the tab in front. |

### Help

| Item | Shortcut | What it does |
|---|---|---|
| **Documentation** | | Opens the manuals, with search. |
| **Tutorials** | | Takes you through a task in the editor, step by step: **Your first button**, **Connect your synth**, **A device profile from a manual**, **Your first script** and **A tour of the dock**. |
| **Keyboard Shortcuts** | F1 | Lists every shortcut. |
| **Check for Updates** | | Checks for a newer version and shows the result in About. |
| **About CEditor** | | The version, the licence notices and the last update check. |

## The dock tools

| Tool | What it is for |
|---|---|
| **Colors** | The colour picker. When you clicked a colour swatch elsewhere, it shows what you are editing, with **Cancel** and **Done**. |
| **Gradient** | Edits a gradient fill. |
| **Effects** | The selected control's effects: shadows, glows, blur and more, and saved looks. |
| **Mask** | In Forger (components) only: the selected layer's mask; see [Layer masks](#layer-masks). |
| **Render** | In Forger (components) only: the selected layer's rendered look; see [Rendered layers](#rendered-layers). |
| **Text** | Every text setting of the selected control: font, size, spacing, alignment and more. |
| **Assets** | A control's images, including filmstrips (one image holding every frame of a knob). |
| **Screen** | Editors for LCD and pixel display controls. |
| **API** | A placed custom component's inputs, outputs and properties. |
| **Library** | Your saved custom components, ready to place. |
| **Animation** | A control's animations; see [chapter 8](#8-states-and-animations). |
| **Designer** | Draws the contents of a Step Sequencer, Envelope or Turing Modulator. |
| **Notepad** | Notes kept with the panel. |
| **Viewer** | Reference pictures for the panel, with an eyedropper that saves colours to your swatches. |
| **Layers** | The panel's layers: add, rename, reorder, hide, lock and choose where new controls go. |
| **Align** | Aligns, spaces out, matches sizes, arranges and flips the selected controls. |
| **Device** | The parameters of a device profile, ready to drag onto controls. |
| **MIDI** | The MIDI monitor: the last 500 messages in and out, with their meaning. |
| **Ports** | MIDI connections and diagnostics: which ports, which instrument answered, send raw bytes. |
| **Routes** | Links between controls, as a list or as patch cords. |
| **Snapshots** | Saves the values of the whole panel, and recalls, compares, blends and randomises them. |
| **Preview** | Tries out one selected control on its own. |
| **Access** | What screen readers will call each control, and whether every text can be read against what is behind it; see [Can everyone use it?](#can-everyone-use-it). |
| **Console** | Messages from the program: build output, update checks, MIDI errors. |

## Components

These are the components you can insert, in the groups the icon rail and the Insert menu use.

### Layout & Display

| Component | What it is for |
|---|---|
| **Background** | A plain area of colour, gradient or picture to put behind other controls. |
| **Label** | A piece of text: a heading, a section name, a caption under a knob. |
| **Text Input** | A box the user can type into, such as a patch name. |
| **Container** | An invisible box that holds other controls, so they move together. |
| **Group / Frame** | A container with a visible frame and a title — the box around an "Oscillator" or "Filter" section. |
| **Tabbed Container** | A container with tabs along the top; each tab holds its own set of controls. |
| **Scroll Area** | A container whose contents can be larger than the box and are scrolled into view. |
| **Image** | A picture: a logo, a photo of the hardware, a hand-drawn decoration. |
| **LCD Display** | A character display in the style of a synth's LCD screen, with lines of text, a backlight and scrolling. |
| **Pixel Display** | A dot-matrix display made of individual pixels, for small graphics and text. |
| **Meter** | A level meter that shows a value as a bar or a needle. |
| **Curve Display** | A filter's or an equaliser's frequency response, or an oscillator's waveform, drawn from the controls it follows; drag a dot to move them. |
| **Progress Bar** | A bar that fills up to show how far something has got. |
| **Shape** | A drawn shape: a rectangle, ellipse, line, triangle, star, arrow and more. |

### Buttons & Choices

| Component | What it is for |
|---|---|
| **Momentary Button** | A button that is on only while it is held down. |
| **Menu Button** | A button that drops a menu of rows you write: see A menu on a control. |
| **Toggle Button** | A button that switches on with one click and off with the next. |
| **Radio Button Group** | A few settings side by side, one of them chosen (or several, if you allow it): a strip, a row of keys, rings, lamps or tabs. |
| **Cyclic Button** | A single button that steps through a list of settings each time it is clicked. |
| **Menu Bar** | A bar of titles such as File, Edit and Help, each dropping a menu of rows you write. |
| **Combobox** | A drop-down list for choosing one setting out of many. |
| **Listbox** | A list that shows several settings at once, one of which is chosen. |
| **Timed Button** | A button that acts only when it is held down for a moment (or double-clicked), so it cannot be pressed by accident. |
| **One-Shot Button** | A button that acts once and then switches itself off for a while, so a message cannot be sent twice by accident. |

### Values & Sliders

| Component | What it is for |
|---|---|
| **Slider** | A straight fader, vertical or horizontal. |
| **Knob** | A rotary control. |
| **Range** | A slider with two handles, for setting a lowest and a highest value. |
| **Number** | A value shown as a number, changed by dragging on it. |
| **Crossfader** | A slider that blends between two sides, A and B. |
| **Numpad** | A keypad for typing a number, such as a program number. |
| **Ribbon** | A touch strip that follows your finger, and can spring back when you let go. |
| **Pitch Wheel** | A pitch-bend wheel that springs back to the centre. |
| **Mod Wheel** | A modulation wheel that stays where you leave it. |
| **Macro** | One control that moves several parameters at once, each by its own amount. |
| **Vector Joystick** | A two-dimensional pad with a puck, for moving two values (or blending four sounds) at once. |
| **Custom Component** | A component you design yourself from parts, in the Designer. |

### Modulation & Routing

| Component | What it is for |
|---|---|
| **Envelope** | A drawn envelope with breakpoints you can drag, such as an attack-decay-sustain-release shape. |
| **Mod Matrix** | A modulation matrix: a grid of sources against destinations, with an amount in each cell. |
| **Orbit Modulator** | Points circling a centre at their own speeds, each producing a moving value. |
| **Gesture Looper** | Records the movement of a control and plays it back in a loop. |
| **Expression Router** | Takes one incoming value, such as an expression pedal, and sends it to several destinations, each shaped its own way. |
| **Timbre Space** | A pad with anchor points; moving the puck blends between the sounds placed at the anchors. |
| **Turing Modulator** | A random sequence that can be locked so it repeats, after the Turing Machine module. |
| **Kinetic Modulator** | A ball that bounces around a box under gravity; its position becomes values. |
| **Preset Constellation** | A map of presets as points; moving between them blends or snaps from one to the next. |
| **Constraint Cell** | A group of values that always add up to the same total: move one, and the others make room. |

### Music & Performance

| Component | What it is for |
|---|---|
| **Keyboard** | A playable piano keyboard. |
| **Step Sequencer** | A row of steps, each with its own value, played in time. |
| **Chord Pad** | Pads that each play a chord from a chosen key and scale. |
| **Arpeggiator** | An arpeggiator: plays the notes you hold one after another, in a pattern. |
| **Ribbon Keyboard** | A strip you slide along to play notes, kept in a chosen scale. |
| **Drum Pads** | A grid of pads for playing drums, each sending its own note. |
| **Phrase Sequencer (note grid)** | A step grid whose rows are the notes of a scale, for writing short phrases. |
| **Phrase Recorder (record + loop notes)** | Records the notes you play and loops them. |
| **Harmoniser (one finger, full chord)** | Plays a whole chord from a single note you press. |
| **Zone Splitter (keyboard split)** | Splits a keyboard into zones, each with its own channel and transpose. |
| **Setlist (scenes on a footswitch)** | A list of scenes you step through during a performance, for example with a footswitch. |
| **Transport (master clock)** | The panel's master clock: tempo, play and stop. |
| **Panic button** | A button that silences every stuck note on every channel. |

### A Radio Button Group's looks

A **Radio Button Group** has five looks, chosen with **Style** on the Behavior tab:

- **Segmented**: one strip, with the chosen option filled. The strip is the control's Background.
- **Buttons**: a key for each option, each painted with the Background.
- **Radio**: a ring beside each label, with a dot in the chosen one.
- **LED**: the control set's button lamp beside each label, lit for the chosen one.
- **Tabs**: a line under the chosen option.

Radio, LED and tabs sit on the panel: the Background draws nothing, and the labels take the panel's
text colour. **Widths** sizes the options: on **auto** they are equal while every label fits, and
otherwise as wide as their labels need. The pointer lights the option it is over, and the
**Segments** tab styles each option, and each option in each state, on its own.

In Preview and in the plugin the group is one Tab stop. The arrow keys move the choice (in a group
that allows several choices they move the focus, and Space or Enter chooses), and a screen reader
reads each option as a radio button. Scripts hear every change.

## Keyboard shortcuts and mouse

The same list as **Help → Keyboard Shortcuts** (F1). Undo, redo and the panel toggles do nothing
while you are typing in a text field; the File and tab shortcuts, F1 and F5 work everywhere.

### Application

| Keys | What it does |
|---|---|
| F1 | Keyboard shortcuts |
| Esc | Close the F1 shortcuts list |

### File

| Keys | What it does |
|---|---|
| Ctrl+Shift+S | Save As |
| Ctrl+S | Save |
| Ctrl+N | New Panel |
| Ctrl+O | Open Panel |
| Ctrl+W | Close Tab |
| Ctrl+, | Settings |

### Tabs

| Keys | What it does |
|---|---|
| Ctrl+Tab | Next tab |
| Ctrl+Shift+Tab | Previous tab |
| Ctrl+1…9 | Go to tab 1-9 |
| Middle Click | Close tab |

### Edit

| Keys | What it does |
|---|---|
| Ctrl+Z | Undo |
| Ctrl+Y | Redo |
| Ctrl+A | Select All |
| Ctrl+V | Paste |
| Ctrl+Shift+V | Paste in Place |
| Ctrl+Alt+C | Copy style |
| Ctrl+Alt+V | Paste style |
| Ctrl+C | Copy |
| Ctrl+X | Cut |
| Delete | Delete selected |
| Ctrl+D | Duplicate |
| Ctrl+Shift+G | Ungroup container |
| Ctrl+G | Group into container |
| Ctrl+L | Lock / unlock selected |

### Arrange

| Keys | What it does |
|---|---|
| Ctrl+Shift+] | Bring to Front |
| Ctrl+Shift+[ | Send to Back |
| Ctrl+] | Bring Forward |
| Ctrl+[ | Send Backward |

### Selection

| Keys | What it does |
|---|---|
| Esc | Cancel drag / leave container / deselect |
| Tab | Select next sibling |
| Shift+Tab | Select previous sibling |
| Shift+Arrow | Nudge by grid size |
| Arrow keys | Nudge 1px |

### View

| Keys | What it does |
|---|---|
| F5 | Toggle preview mode |
| Ctrl+Shift+P | Zoom to Selection |
| Ctrl++ | Zoom In |
| Ctrl+- | Zoom Out |
| Ctrl+0 | Fit to Window |
| Scroll | Scroll canvas |
| Shift+Scroll | Scroll sideways |
| Ctrl+Scroll | Zoom at cursor |

### Canvas

| Keys | What it does |
|---|---|
| Space+Drag | Pan canvas |
| Middle Drag | Pan canvas |
| Right Click | Context menu |
| Alt+Hover | Measure to the hovered control |

### Components

| Keys | What it does |
|---|---|
| Click | Select |
| Shift+Click | Extend selection |
| Ctrl+Click | Toggle multi-select |
| Double Click | Enter container / edit text |
| Shift+Marquee | Add marquee to selection |
| Drag | Move |
| Shift+Drag | Constrain to axis |
| Alt+Drag | Move a copy |
| Ctrl (hold) | Suspend snapping |
| Space (hold) | Keep current container |
| Shift+Resize | Aspect ratio lock |
| Alt+Resize | Resize about the centre |
| Esc (dragging) | Cancel drag / resize |
| Corner outside | Rotate |
| Shift+Rotate | Snap to 15° |

### Guides

| Keys | What it does |
|---|---|
| Drag from ruler | Create guide |
| Drag guide label | Move guide |
| Click guide label | Select guide |
| Delete | Remove selected guide |
| Right-click guide | Remove guide |

### Tree

| Keys | What it does |
|---|---|
| F2 | Rename row |
| Double Click | Rename row |
| Alt+Click arrow | Open or shut everything inside |

### Panels

| Keys | What it does |
|---|---|
| Ctrl+J | Show / hide the display dock |
| Ctrl+Shift+E | Show / hide the component tree |
| Ctrl+Shift+D | Show / hide the properties panel |
| Ctrl+\ | Hide the dock, tree and properties panel / bring them back |

---

*This manual is generated: the prose comes from `CE/web/scripts/editor-manual.template.md`, and the
component and shortcut tables from the program itself. To change it, edit the template and run
`npm run docs:editor` in `CE/web`.*
