# Your first working CONspire panel

This walkthrough covers creating a control, connecting it to MIDI, testing it, saving it and
exporting a VST3. You can design and save a panel without connecting any hardware.

To do much of this with CONspire pointing at each click, choose **Help → Tutorials → Your first
button**, and for a synth of your own, **Connect your synth**.

## Create a panel and control

Choose **File → New Panel** (Ctrl+N). Give it a name and choose **Blank**, or use **Synth basics**
for a starting layout. Panel width and height are canvas pixels. Create the panel.

Point at **Values & Sliders** in the left rail and click **Knob** (or press **+** at the top of the
rail and search for it). Select it to edit its properties. In edit mode,
dragging selects or arranges controls; it does not operate the instrument.

## Choose where MIDI goes

The bottom status bar shows **MIDI out**. **Preview Only** means that nothing is sent to hardware.
Click this status to open **Ports**, then choose the output connected to your instrument and an
input for receiving its changes. The same choices are available in **Settings → MIDI**.

Ports selects the device used by the panel's bindings. If the panel uses several devices, choose
one in **Device** before changing its ports or sending a message. A new blank panel starts with
`mainSynth`. A control's Role must match the device you configured; profile assignment and additional
device settings are available in Settings → MIDI.

## Bind the knob

With the knob selected, open **Device Bindings** in Properties. There are two ways to bind it:

- **Known device parameter:** choose the instrument's profile in the dock's **Device** tab, then,
  with the knob selected, click the parameter in the list. This uses the profile's message
  definition and compatible metadata. The binding starts with **Dry Run** on.
- **Raw MIDI control:** click **Add** in Device Bindings and change **Kind** to **MIDI control**.
  Choose **CC**, enter the controller number from the instrument's MIDI implementation, and set
  its channel. For example, CC 74 is only a useful test if your instrument assigns it a function.
  Channel 0 listens on any channel and sends on channel 1; choose 1–16 for an exact channel.
  Raw bindings send the control's value directly. For a standard 7-bit CC, set the knob's
  **Behavior** minimum to **0**, maximum to **127**, and value type to **integer**.

The bar above the canvas also has a **Device** button. On an unbound knob it reads **Device
Unbound**; click it for the current profile's parameters. After choosing one, the knob adopts its
range and value type, with Dry Run off. Click the button again to see the binding: its
**Properties** button opens Device Bindings directly.

You can also click **MIDI learn**, move a control on your instrument, and drag its learned chip
onto the on-screen knob. **Last received** shows the latest controller number, channel and value
for the selected binding's device role. Clock and keep-alive bytes do not replace that readout.

**Binding status** explains the next missing step. A binding made with **Add**, or by clicking a
parameter in the Device tab, starts with **Dry Run** enabled: turn it off to send. Keep Dry Run on when you only want to inspect
the generated message. Input-only bindings, such as note velocity, follow incoming messages;
moving them does not send MIDI.

## Operate and check it

Turn on **Preview** in the left rail, then move the knob. Open **MIDI** to inspect messages.
The binding needs to be enabled, assigned, and routed to an available output, with Dry Run off.
If the knob still does nothing, read Binding status and verify the instrument's MIDI channel
and controller assignment. Seeing an outgoing message proves that CONspire produced it; check
that the instrument actually responds too.

Turn Preview off to continue arranging and styling the panel. The Text, Effects and Screen
tools act on the selection; the editor canvas shows the result. To use two tools at once — Text
beside Effects, say — Alt+click or right-click a tab in the bottom dock, or use the split button
at the end of its tab strip. Colors, Gradient, Notepad, Viewer and Preview stay in the main pane.

## Save, share and export

Choose **File → Save** (Ctrl+S) to save an editable `.conspire`. Reopen it to check the result.
Use **File → Share Panel** when another person needs the panel with its supported referenced
images, fonts and icons embedded. Missing assets are reported; resolve them before sharing or exporting.

Choose **Build → Export Plugin**. The Export properties show the action, identity choice and
build result. When copying an existing panel, choose whether this is an update of the same plugin
or a new plugin with its own identity. A DAW uses this identity when reopening projects.

The installed Windows exporter produces VST3, CLAP and LV2 under **Documents/CONspire/Exports**,
including Lua/JavaScript support and prepared TypeScript. A CLAP arrives as a folder holding the
`.clap` and its panel, and an LV2 as its `.lv2` bundle with the panel inside: copy the whole folder
into your CLAP folder or LV2 path. Additional native/Python runtimes need the compiling exporter,
subject to its supported combinations.

Add the exported VST3 to your DAW's plugin search path, rescan, load it and save/reopen a test
project. Route MIDI in and out in the DAW. Incoming host MIDI reaches the panel's main device
role; scripts process it on the message thread, so this is control scripting, not sample-accurate
MIDI processing. MIDI/SysEx availability also depends on the plugin format and DAW.
