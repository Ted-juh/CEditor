# Components: each control's own animation presets, the Knob first

*Decided 2026-11-26 by the owner; both halves built the same day.*

The owner asked for animations on a component itself to become a showcase of their own, beside the
Film Festival, the Song Book and the rest: named **Components**, with a part for every kind of
control, starting with the knob — and then for "fly out numbers, the name of the component switching
with a value, that kind of stuff", and ticks "appearing in order, big first, then the smaller ones".
A mockup of eight panels of knob presets came out of that (a scratch page, not kept); this records
what was decided about it, what is built, and what waits.

## Decided (2026-11-26, the owner)

1. **All eight panels stay**: Numbers, Ticks, Touch, Turning, Attention, Gestures, Words, Together.
2. **Every preset is also in the editor's library**, under a **Knob** heading, applied as any other.
3. **A different control set for each panel**, so the presets are seen on knobs of eight looks.
4. **Build what works with the existing engine first, show it moving, then the new capabilities**:
   a stream of numbers, a delta, an odometer, choice names pushed the way you turn, ticks flying
   along their own line, a fan of ticks turning into place, and a detent felt once per step.

## The shape of it

- **A preset is data.** The knob's presets are ordinary animation presets
  (`utils/animationPresetFormat.js`), written in `utils/knobPresets.js`, ids `ce:knob:<name>` so none
  can meet one of yours (`ap_…`). Category Knob, the group as the first tag.
- **The library lists them** (`stores/animationPresetLibrary.js` `COMPONENT_PRESETS`;
  `components/animation/PresetLibrary.svelte`) under the component, by group, each with what plays
  it and what it does, a preview where it has one, and **Apply**. Applied, it is linked and the
  panel carries it, as yours are. It comes with CEditor, so a panel that carries one never offers to
  add it to your library; a panel carrying an older revision is offered **Update panel**.
- **The showcase is the presets on knobs.** `scripts/componentPanels.js` lays the knob's presets out,
  one panel a group, each knob wearing one preset applied as Apply applies it, captioned with its
  name, what plays it and one line of what you see. `CE/panels/Components/Knob/`, a folder a
  component; installed with the Components folder whole (CMake and the Windows installer).
- **Together** is scenes, not presets on one knob: Sweep in (the built-in scene preset **Knobs sweep
  in**), Wave (now built in too, **Knobs wave**) and Follow the leader (a scene with the first knob's
  value as its clock and its four followers' value clips, on a spring).

| Panel | Set | Why that set |
|---|---|---|
| Numbers | Graphite | a value arc, a plain dial the readout reads against |
| Ticks | Precision (`chronograph`) | thirteen big ticks and a second scale of small ones, and numbers |
| Touch | Edge Light | a cap with a gradient (Sheen), a lit ring (Glow) |
| Turning | Arc Line | the arc alone, so the way it moves is all there is to see |
| Attention | Touch Encoder | a thin arc whose sweeps read from across the panel |
| Gestures | Hex Drive | a hexagonal cap, so a spin can be seen |
| Words | Heritage | scale numbers round a cream dial |
| Together | Modern Flat (`diesel`) | an arc on every knob of the row |

## The catalogue

49 presets, and the Together scenes. *Phase 2* marks the ten that needed the engine to learn
something first, and what that was; all are built.

| Group | Preset | Plays on | What you see | |
|---|---|---|---|---|
| Numbers | Fly-out | let go | the value floats up off the pointer and fades | built |
| | Name ↔ value | while turning | the name Label pushes over to the value, and types the name back | built |
| | Decode | let go | the name Label shows the value while turning; let go, the name decodes back through glyphs | built |
| | Tip label | while turning | the value rides at the pointer's tip | built |
| | MAX stamp | at an end | MAX or MIN stamps on in red: two states with rules | built |
| | From the synth | MIDI in | a value from outside flashes the arc; your own turns do not | built |
| | Number stream | each step | every step throws its value out along the pointer | *phase 2:* words thrown |
| | Odometer | each step | only the digits that changed roll, in the cap, the way you turned | *phase 2:* an odometer |
| | Delta | let go | how far you turned it rises out of the dial, "+2.4", and fades | *phase 2:* the change as words |
| | Units | hover | the unit rolls in after the value | *phase 2:* an odometer on the words that changed |
| | Big number | press | the value fills the dial while you hold it | *phase 2:* the readout in the cap |
| | Choice names | each step | a stepped knob: the next name pushes in the way you turned | *phase 2:* the turn's direction |
| Ticks | Big, then small | panel opens | the big ticks in order, then the small ones, then the numbers | built |
| | Grow | panel opens | each tick pops in, in order, the big ones first | built |
| | Centre out | panel opens | from the top outward both ways, the big ones first | built |
| | Countdown | double-click | the ticks go out from the top end down as it resets, and come back | built |
| | Ripple | hover | a warm light runs round the ticks | built |
| | Burst | panel opens | each tick flies out from the centre along its own line | *phase 2:* a mark's own way from the centre |
| | Fly away | double-click | the ticks fly off along their lines as it resets, and fly back | *phase 2:* the same, and two effects taking turns |
| | Fan in | panel opens | the ticks turn into place round the dial, as a fan opens | *phase 2:* a mark turned about the dial |
| Touch | Lift | hover | the cap rises toward you | built |
| | Grip | press | the cap squeezes under the finger | built |
| | Glow | while turning | the cap's rim lights and the arc breathes | built |
| | Readout | while turning | the value shows, and lingers 0.6 s after | built |
| | Focus ring | keyboard focus | the value arc breathes while it has the keys | built |
| | Sheen | hover | a glint crosses the cap | built |
| Turning | Glide | turn | eases into each new value | built |
| | Snap | turn | lands at once | built |
| | Spring | turn | overshoots, then settles | built |
| | Overload | above 90% | the arc turns red: a state with a rule | built |
| | Modulated | always | the drawing wobbles round the value, as if an LFO were on it | built |
| | Detent | each step | the pointer pulses once a step | *phase 2:* a step as a trigger |
| Attention | Ring sweep, Rise to value, Fall to value | panel opens | value effects that hand back to the value | built |
| | Reach full | a script plays it | to full and back: "look here" | built |
| | Wiggle | hover | a small shake: "turn me" | built |
| | Beat pulse | transport beat | a pulse on each beat | built |
| Gestures | Reset flash | double-click | the pointer flashes as it goes home | built |
| | Spin | flick | the cap spins once and settles | built |
| | Notch | wheel | a light runs round the ticks the way you turned | built |
| | Pop | long press | the knob pops when the press is held | built |
| | Nudge | click | a small wiggle on each click | built |
| | Default stamp | double-click | the default value stamps on as it resets | built |
| Words | Scale types in, Numbers roll, Scale counts up | panel opens | the scale's numbers typed, rolled, popped in | built |
| | Readout doors | wheel or keys | each new value closes in like doors | built |
| | Shimmer | hover | a light runs along the numbers | built |

## Where it differs from the mockup, and why

Each of these was found by watching the preset play, not by reading the code.

- **Decode** went from the knob's scale on hover to the name Label on letting go. A reel scrambles
  real text through other glyphs, and a knob's scale numbers are SVG, where it can only roll each
  number up into place; and a Label has no hover of its own in Preview. On the Label, as the name
  comes back, it scrambles as the mockup drew it.
- **Reach full** is played by a script (the Attention panel's "Look here" plays it every four
  seconds), not by a click: a click on a knob also sets its value, and the sweep never showed.
- **Glow** lights the cap's rim and breathes the arc. Every knob already lights its arc while it is
  dragged (its own Dragging state), so an arc colour was a preset that did nothing.
- **Focus ring** breathes the value arc, and **Reset flash** lights the pointer: many sets draw no
  separate track for a ring to be.
- **Grow** pops each tick from its own centre, in order. Growing outward from the dial is the same
  engine work as the ticks' fly-out.
- **Units** and **Big number** moved to phase 2: one changes part of the words, the other needs the
  readout somewhere other than the pointer's tip.
- The ticks' **Fly-out** is **Burst**: the Numbers group already has a Fly-out (the readout), and two
  presets of one name under Knob would be one too many.
- **Delta** plays as the knob is let go, not on each change: the change since the last word, which
  is how far you turned it. On each step it would say the size of a step every time.
- **Odometer**, **Choice names** and **Units** have the readout in the cap, still, where a number
  that changes a digit at a time can be read; at the tip it moves while it rolls.

## As built: the first half (2026-11-26)

What the existing engine needed to carry the presets, each found by a preset that did not play:

- **The preset format keeps a state's rule** (`rule`, as a state stores it): Overload and MAX stamp
  are states that hold above 90% and at the ends. And a preset may set two knob settings it owns:
  the readout shown (`Behavior.showHandleLabels`) and a part's resting opacity
  (`Parts.labelCurrent.opacity`), the readout hidden until a state shows it. An older CEditor reads
  the preset and ignores both, as it ignores any field it does not know.
- **A Glide takes the glide's place.** A knob ships two glides, `pointerSlide` and `rangeSlide`; a
  preset whose transition of the same name moves the same things on the same change takes that
  animation's place rather than adding a second that ties with it (`animationPresetModel.js`
  `replacedBy`). Not one that already follows the same preset: applying a preset twice still adds a
  copy, as it always did, and an animation of another name is never taken.
- **A text effect on words the knob does not show is refused**, with the anatomy's own reason
  (`sliderWordsRefusal`), judged as the knob will be once the preset's own fields are set.
- **A script can define what the knobs carry.** `ce.panel.define(…, "Animations", …)` refused a text
  effect's own settings (effect, way, split, stagger, colour…) and a preset link, because no
  committed panel had held either on a control's own animation; `panelCollections.test.js`, which
  holds every committed panel's keys to what define takes, found it on these.
- **A knob's readout moves.** Its handle labels are HTML beside the drawing and took neither their
  part's keyframes nor its transitions (`SliderFamilyRenderer` `labelMotion`): Fly-out and the stamps
  played in the runtime and drew nothing.
- **A knob's plates scale and move as a whole.** A plate (housing, skirt, cap, insert) is sized by
  its width and ignored its part's `Layout.scale`, so Lift and Grip patched a number nothing drew;
  and a keyframe on the cap turned the paint inside a hexagon and left its outline still. Each plate
  is now drawn in a group that carries its scale and its motion about the dial's centre
  (`plateScaleStyle`), written only when there is either, so a knob without them draws as before.
  WebKitGTK 2.52 draws a scaled gradient cap and a scaled hexagon as Chromium does.
- **A name ↔ value Label swaps once.** Waiting for "the value" meant any text change whose new
  words were a value, so on a Label that swaps the two, every step of a turn pushed the new number in
  over the last and two were drawn at once. It now means the words becoming the value: on such a
  Label a value that changes is the value following the knob. A Label that shows only the value
  plays on each change, as before. This was the shipped recipe's behaviour too.

Verified locally:
- `test/knobPresets.test.js` (new): the catalogue; every preset survives its own file; each fits the
  default knob and a knob in its panel's set, and in the other sets fits or says what is missing;
  the name Label ones fit a Label only; a refusal for numbers a knob does not show; the glides
  replaced, a Spring after a Glide, the same preset twice; rules kept and matched; the readout
  presets; a value effect handing back; nothing looping that does not say so; the library path; the
  showcase panels carrying and wearing every preset.
- `test/scenePreset.test.js`: Knobs wave. `test/showcaseCollections.test.js` and
  `test/showcaseInstall.test.js`: the Knob folder written as the script says, reopened with its
  presets, installed with Components whole.
- The browser checks `knobShowcase` (new: ticks arriving, Lift, Tip label, the stamps, the swap,
  Snap and Glide, Ring sweep, Spin, Follow the leader, in Preview), `animationTab` (the library's
  Knob section, a built-in applied linked and one refused), `animationDesigner` (the third built-in
  scene preset), and the checks over the knob's drawing.
- Every panel recorded in Preview and checked frame by frame, and the plates in WebKitGTK.

Left out: Follow the leader as a library scene preset (a scene preset repeats one
slot over many controls; this one needs a leader and a slot per follower), and a value effect on a
knob's click (the click's own value change wins, which is worth a look of its own).

## As built: the second half (2026-11-26)

Ten presets, each on what it needed:

- **A step of the value is a trigger** (`valueStep`, keyframeAnimation.js): once each time the value
  comes to another step, while it is dragged too, as many steps as the control has
  (interactionRuntime.js `stepsOfControl`: a knob of five choices has four; one with no step, twenty)
  or the number the trigger names. The player keeps which way it turned (`turn`), and a text
  effect's **Direction** can be the turn's (`direction: 'turn'`, `turnDirection`): a push or a wipe
  carries the old word off and brings the next in from the right as the value rises; a roll or an
  odometer rolls up. The Animation tab offers it with **Steps**; its stage's Play walks the value up
  three steps and down two (animationPlayback.js).
- **Words thrown** (`kind: 'emit'`, keyframeAnimation.js EMIT): each time it plays, the value, or the
  change since the last word, flies out of the dial from the pointer's tip or the centre, along the
  pointer or up, and fades; several in the air at once. The renderer draws them
  (SliderFamilyRenderer `emittedWords`) and drops each once it has flown, whenever the player is next
  asked. The Animation tab's **Words** kind; ce.panel.define takes `shows`, `from`, `travel`, `size`.
  They fly within the knob's own box, as its readout does, so the showcase gives such a knob room.
- **An odometer** (textEffects.js): only the letters that changed since the words before roll, the
  two texts lined up from the right (a value grows on the left), or from the left when one begins
  with the other (a unit arriving after the value), on a knob's readout and on a Label alike: each
  remembers the words before they last changed (`wordsHistory`), so a redraw mid-roll leaves it be.
  In the Designer's library it is a Swap. **Fly** and **Fan**: on a knob's scale, each
  mark flies from the dial's centre along its own line, or out along it, and a fan turns each mark
  about the centre from the first one (anatomyWords.js `markGeometry`); on a Label, a fly rises from
  just below and a fan turns each letter.
- **The readout in the cap** (`Parts.labelCurrent.anchor: 'centre'`): the Labels tab's **Sits**,
  a preset field, and a part key ce.panel.define takes. While a readout shows there, a line or bar
  pointer starts two thirds of the way out, a tick at the rim, so the number is not struck through.
  Big number also steps the pointer aside while it is held.
- **Two effects on the same marks take turns** (textEffects.js `effectInTurn`): the last to have
  started plays, and a later one takes over from its own start. Two CSS animations on one mark
  cannot share it: an out fills both ways and an in backwards, so whichever is on top hides the other
  from the start, and an in's empty last frame is filled from the one beneath it. Fly away needed
  this, and so did the first half's **Countdown**, which only ever showed its ticks coming back.

Found on the way, and fixed:

- **A value effect could stop on its first frame.** CanvasControl drew a running value effect a
  frame at a time, and asked for the next frame only when the time it last drew changed. Chromium
  can hand two callbacks the same frame time, and the effect's start was on `performance.now()`, a
  little ahead of the frame's: so the clock stood still, nothing asked for another frame, and the
  knob stayed where the effect began. Ring sweep was drawn at 0 instead of its value about one panel
  open in three; it was so before this work too. The clock is `performance.now()` and always moves.
- **The knobShowcase check's flick** was 17.5 px a step, about 600 px/s when moves took 30 ms to
  arrive, which is the speed a flick needs: one run in three was no flick at all, before this work
  too. It flicks 32 px a step.
- **A component's own keyframes put its scoping class on every element it drew** when one of them
  had a percentage stop (Svelte 5), so the thrown words' flight is two `from`/`to` animations, a move
  and a fade.

Verified locally:
- Unit tests: `keyframeAnimation.test.js` (the step trigger, words thrown and landing, the turn),
  `textEffects.test.js` (the odometer, fly and fan, effects taking turns), `anatomyWords.test.js`
  (marks about the dial, words thrown and drawn, the clock they land by), `knobPresets.test.js`
  (the ten presets, applied), `animationPlayback.test.js` (Play on a step).
- Browser checks: `knobShowcase` (Fan in, Fly away taking turns, Number stream, Delta, the Odometer,
  Choice names both ways, Big number, Units, Detent), `animationTab` (the Words kind and Steps, the
  Knob section's 49).
- WebKitGTK 2.52 draws the fan about the dial's centre, the flights, the thrown words and the
  odometer as Chromium does, posed part-way through each.


## The Slider (2026-11-26)

The owner's next component after the Knob: the linear slider, read as a fader. Built on the Knob's
decisions as they stand (eight panels, every preset in the library under the component, a set a
panel, what plays today first), so nothing new was put to the owner; what differs is recorded here.

**Its presets** (`utils/sliderPresets.js`, ids `ce:slider:<name>`, category Slider) are the Knob's
groups, read for a control that travels along a line: its cap is the pointer (`pointerCurrent`), its
fill the arc (`bodyTrackFill`), its readout rides beside the cap, and its ticks, and the numbers it
prints with its big ticks (`Behavior.tickNumerals: 'value'`), stand along the track. Both components
are written with one kit (`utils/componentPresetKit.js`: the shapes, the triggers, the name ↔ value
and Decode recipes, and the catalogue they are built into); the Knob's came out byte for byte as
before. The library lists **Slider** after **Knob**.

| Group | Slider preset | How it differs from the Knob's |
|---|---|---|
| Numbers | Fly-out, Name ↔ value, Decode, Cap label, MAX stamp, From the synth, Number stream, Odometer, Delta, Units, Big number, Choice names | Cap label is the Knob's Tip label; words are thrown out beside the cap; Odometer, Units and Choice names read beside the cap (there is no cap to sit in); Choice names **rolls** up and down, the way a fader's choices go |
| Ticks | Big then small, Grow, Middle out, Countdown, Ripple, Burst, Fly away, **Unfold** | Middle out is Centre out; Burst flies each tick in from the side; Unfold is Fan in on a line: every tick slides up the track out of the first one |
| Touch | Lift, Grip, Glow, Readout, Focus ring, **Nod** | Lift and Grip move the cap through `Layout.lift`; Glow breathes the fill (a slider lights it while dragged already); Nod replaces Sheen, which a fader's drawn caps have no gradient for |
| Moving | Glide, Snap, Spring, Overload, Modulated, Detent | the Knob's Turning |
| Attention | Fill sweep, Rise to value, Fall to value, Reach full, Wiggle, Beat pulse | Fill sweep is Ring sweep |
| Gestures | Reset flash, **Throw**, Notch, Pop, Nudge, Default stamp | Throw replaces Spin: on a flick the drawing overshoots along the track and settles; Nudge shakes sideways |
| Words | Scale types in, Numbers roll, Scale counts up, Readout doors, Shimmer | on the numbers printed with the big ticks |

| Panel | Set | Why that set |
|---|---|---|
| Numbers | Soft, on its own light panel | a round cap and a fill the readout reads against; its readout is its label ink, which reads on its panel and not on a dark one |
| Ticks | Dual Scale (small ticks turned on) | a long scale of ticks, a billet cap |
| Touch | Broadcast | a console cap big enough to see it lift |
| Moving | Frost | a bold fill, so the way it moves is all there is, and yellow, so Overload's red reads (on Pop's coral it barely did) |
| Attention | Backlit | a glowing fill whose sweeps read from across the panel |
| Gestures | Carbon (ticks turned on) | an orange fill and ticks for Notch; a dark cap, so Reset flash's white reads; an orange readout for Default stamp (Anodised's, its cap colour, is near-black, so the stamp went on unseen) |
| Words | Blueprint | numbers printed up the scale |
| Together | Aerospace | a mixing desk's row of faders |

None is a set the Knob's panels use.

### As built

What a line needed, each found by watching a preset not play, or play wrong, in Preview:

- **A readout clears the cap.** On a vertical slider the readout was centred a fixed 22 px right of
  the cap, so a word ran under a wide fader cap ("Pulse" read "ulse"). It now starts just past the
  cap's edge and reads away from it (SliderFamilyRenderer `labelAnchors`, `align: start`); a
  horizontal slider's stays centred above it.
- **And clears the scale.** A vertical slider's ticks stand right of its track, and a numeral past
  each big tick that is one; Readout doors, on the Words panel, printed 0.51 over the scale's own 0.5.
  The readout starts past whichever reaches further, the cap or the scale (`scaleReach`: the ticks
  drawn outside or across the track, a numeral's text at its font size); ticks drawn inside leave it
  at the cap. It was as close before: centred 22 px right of the cap, it stood on the numbers too.
- **A fader cap lifts.** Lift and Grip patched a scale nothing drew on a linear cap. Not
  `Layout.scale`, though: every slider and knob ships states that patch its pointer's scale (1.08
  while it is the active handle, which a single value always is), never drawn on a fader cap, and
  drawing them would have enlarged every slider there is. A cap's **`Layout.lift`** is drawn as a
  scale about its centre, with its own transition (`capLiftStyle`), in a group round the cap that
  only a cap with a lift gets: no shipped state touches it, and Lift and Grip set it to 1 at rest (a
  preset field). Keyed on the field, not on a transform transition, which every slider's own glide
  is; and a cap without it is drawn straight into the SVG as before, which the component harness's
  cases rely on (they found the first version, which wrapped every cap). It is a transform to the
  Animation tab (`PART_PATH_BUCKETS`).
- **Words are thrown on a line.** The renderer threw words round a dial only. On a slider a word
  leaves the cap's outer edge (or the cap, `centre`) and flies away from the track, sideways on a
  vertical fader and up on a horizontal one, or up; beside a vertical cap it reads away from it, as
  the readout does.
- **Ticks fly and unfold on a line.** `markGeometry` takes a slider's marks with the points on the
  track they stand at: a fly comes in from 40 px out along the line from the track through the mark
  and goes out that way; a fan slides each mark from the first one's place (`--ce-fan-x/-y`, the fan's
  pose now a translate and a turn, which round a dial is the turn alone).
- **A gesture plays a value effect, and words.** A click, a flick or a long press played keyframes and
  text effects only; the Animation tab offers the Value and Words kinds every gesture, and those never
  played. Throw found it (`gestureEvents.js` `GESTURE_KINDS`).
- **Two panels' sets, changed after watching them.** Overload turns the fill red, and the Moving
  panel's Pop draws a coral fill, against which it barely showed; Frost's is yellow. A fader's
  readout is drawn beside the cap, on the panel, and was in the cap's colour (`{control.cap}`):
  Anodised's is near-black, a colour for its own light grey panel, and on the Gestures panel's dark
  ground Default stamp played and nobody could see it (the Knob's sits in the cap, where the cap's
  colour reads). Carbon's is orange, and its dark cap shows Reset flash's white, which Anodised's
  pale one hid. A test holds every readout a showcase fader shows to 3:1 against its panel's ground.
- **A fader readout colour in every set** (the owner's decision 9 in changeable-control-sets.md).
  Measured against each set's own panel, which is the ground a set is made for, 35 of the 79
  built-ins put the cap-coloured readout under 3:1 (an earlier count here, 28 of 69, measured every
  set against one dark ground, which is not the question). A set now holds `control.readout`, which
  reads on its panel as drawn, and a fader draws its readout in it; a knob too, and in its cap a
  knob's readout is lettered to read on the knob (decisions 9 and 10 there). Soft is a set for a light panel, so its readout is its dark label
  ink, and the Numbers panel, whose readouts are the point, is on Soft's own panel colour with dark
  captions; the other panels' sets read on their dark grounds as before.
- **The showcase's set check compared objects.** A panel stores its set as `{ id }`, and both
  components' tests put those in a `Set`, so two panels in one set always passed; the Slider's
  Numbers panel was in the Knob's Numbers set. Compared by id, and moved.

Verified locally:
- `test/sliderAnimationPresets.test.js` (new): the catalogue; every preset survives its file; each fits a
  fader, one in its panel's set, and in the other sets fits or says what is missing; Lift and Grip
  through `Layout.lift` and the shipped scale left alone; the readout presets; Unfold, Throw, the
  stream; loops; the library; the panels, a set each and none the Knob's; every readout a showcase
  fader shows reads against its panel's ground.
- `test/anatomyWords.test.js`: marks on a track, the readout past the cap and past the scale (its
  ticks, its numbers; ticks inside leave it at the cap), a cap's lift (and nothing
  at rest), words thrown beside a fader. `test/gestureEvents.test.js`: a value effect and words on a
  gesture.
- The browser check `sliderShowcase` (new): Unfold, Fly away, Lift and Grip (and no scale at rest),
  the readout past the cap, Number stream, Delta, Choice names both ways, Throw, Follow the leader.
  `animationTab`: the library's two sections.
- WebKitGTK 2.52 draws Unfold, the flights, a lifted cap, the readout and a thrown word as Chromium
  does, posed part-way through each.

## The Button (2026-11-26)

The owner's third component, and the first whose drawing the Knob's groups do not fit: a button has
no pointer, no fill and no readout, and most sets draw it as a device key built from parts (a
housing, a key, a symbol, an indicator lamp and a legend, `models/buttonDeviceParts.js`), a few as a
flat face (the Graphites, Ceramic) and two as an illustration (Iris, Satellite). Put to the owner
with a catalogue of eight groups, in two phases, and the owner chose both:

1. **What plays today**: motion of the whole button, which every one of the three drawings shows.
   Press, Attention and Gestures, and Together.
2. **What a key's parts need the engine to learn**: on a device key only the whole control moves
   today (`ButtonDeviceParts.svelte` takes no animation of its parts), so the lamp, the legend's
   words and the key itself cannot be animated apart from the rest. Light (the lamp), On/off (a
   toggle's latch), Words (the legend), Signals (sent, done, refused), a word thrown from a button,
   a hold's progress, and Together's Chase and Radio follow.

**Its presets** (`utils/buttonPresets.js`, ids `ce:button:<name>`, category Button), phase 1:

| Group | Presets |
|---|---|
| Press | Sink, Lift, Bounce back, Jelly, Tilt, Focus nod |
| Attention | Pulse, Breathe, Wiggle, Beat pulse, Look here, Alarm, Pop in |
| Gestures | Double flash, Pop, Nudge, Spin, Wheel bump |

Written with the Knob's and the Slider's kit; each entry names the kind of button the showcase puts
it on (`type`, `MomentaryButton` for all of these). Every one goes on a momentary button and a
toggle in every set the showcase uses. The library lists **Button** after **Slider**.

| Panel | Set | Why that set |
|---|---|---|
| Press | Tolex | a round cream cap on a dark tolex panel, whose sink and lift read |
| Attention | Pop | a paper slip with a hard shadow, which shows a pulse and a pop in |
| Gestures | Machined | a hex key with a lit lamp, whose turn shows in a spin |
| Together | Rackmount | a row of legend-bar keys, a drum machine's |

None is a set the Knob's or the Slider's panels use. Each panel is on its set's own panel colour,
since a key's legend is lettered for it; Machined's and Rackmount's are lightened (C4C8CE and
BFC2C6), because a mid grey under their finish leaves black at 5:1 at best and no coloured caption
at 4.5:1. Every caption reads at 4.96:1 or better on its panel as drawn.

### As built: phase 1

- **A preset's state no longer keeps what the button's type made.** Sink deepens a press, and on
  every button it pressed to 0.985, a pixel and a half on a 100 px key. A preset merges its states
  into the control's and keeps every value the control already sets, so that an author's number
  wins (`applyPresetPatch`, and the Animation tab's own presets in `animationPresets.js`), and every
  button is made with a Pressed state that scales to 0.985 (`componentTypes.js`
  `createButtonStates`). That 0.985 was kept as if somebody had chosen it. The Animation tab's
  **Press squish** has always done the same on a button: it asked for 0.94 and kept 0.985. A value
  still at what the type made the state with is now the type's, and gives way
  (`utils/authorsStateValue.js`); a value anyone has changed is kept, as before. No other showcase
  panel changed.
- **Together** plays Pop in (each key hidden until its turn, then grown in past its size), Wave (the
  keys rise in turn) and Ripple, a scene whose trigger is a click on the first key, a press passed
  along the row. The proposal's Chase and Radio follow light lamps and follow a toggle, which is
  phase 2.
- **Focus nod plays when Tab reaches the key.** Tab moves on from wherever focus is, and from the
  editor's own toolbar it walks a dozen of the editor's controls before it reaches the panel, so the
  manual says to click the panel first; from there the keys are tab stops in their order.
- A key is 200 by 100: the legend sits under the key in every set the showcase uses, and the key is
  large enough to see a sink of a tenth.

Verified locally:
- `test/buttonAnimationPresets.test.js` (new): the catalogue; every preset survives its file and
  fits a momentary button and a toggle in every set the showcase uses; a state's value replaces the
  type's and never an author's (Sink, and Lift and Tilt beside what is there); loops; the library;
  the panels, a set each and none the Knob's or the Slider's, Ripple on a click on the first key, a
  script for Look here; every caption at 4.5:1 on its panel as drawn. `test/animationPresets.test.js`:
  Press squish on a button. `test/showcaseCollections.test.js` now holds the Slider's and the
  Button's committed panels to their script as well (the Slider's were held by
  `export-showcases.mjs --check` only).
- The browser check `buttonShowcase` (new): Sink at 0.9 while held, Lift, Focus nod on Tab, Spin on
  a flick, Wheel bump, Pop in hidden until its turn, Ripple on a click. `animationTab`: the library's
  three sections.
- Every preset driven by hand in Preview, in Chromium; no drawing code changed, so WebKitGTK was not
  asked.

### As built: phase 2, a key's own parts

**The engine.** A device key drew its parts and played nothing on them: `ButtonDeviceParts.svelte`
took only the parts and whether the key was down, and the canvas handed `ControlAnatomy` only the
text effects of a knob's words. Now:

- A **keyframe animation on a part** (`Parts.indicator`, `Parts.key`, …) moves and fades it about
  its own centre, on a group of its own inside the part's travel, so a lamp that flares still rides
  a key that goes down.
- A **colour frame on a part** recolours every shape that part paints with (the shape channel,
  `--ce-kf-shape`), and no other part: every part sets all its channels, `none` where it has
  nothing, as the knob's parts do.
- A **state change eases a part's colour and opacity** on the part's own timing (a lamp that fades
  up as the toggle goes on). The fill is a style now, not an attribute, so a transition can reach
  it. A part's travel (`travelX`, `travelY`, `swing`) is still an SVG transform attribute, which no
  transition moves; a preset that wants a key to go over slowly cannot ask for it yet.
- The **legend plays a text effect** on its words, whole (SVG text has no letters to move one at a
  time), in a box of its own for a roll or a push.
- A **button's caption plays the control's own text effects**, whole, and its text colour frames
  (`--ce-kf-text`). On a key the caption is the only place the button's words are drawn, and no
  effect on them played before.
- **A preset on a part a set does not draw is refused, saying why**, judged as the panel's set
  draws the button (`keyPartsNotDrawn`, given the drawn control by the library). A button keeps its
  six parts hidden in the document whatever its set draws, so the stored control cannot say: a lamp
  preset on Graphite's flat face, or on Tolex's key, which has no lamp, is refused; on Stompbox's it
  goes on.

**The presets**, 23 more (41 in all):

| Group | Presets | On |
|---|---|---|
| Light | Lamp fade, Afterglow, Flare, Breathe while on, Beat blink, From the synth | the lamp |
| Switch | Kick, Key lights, Housing flash, Guard glow, Caption turns | the key, its plate, its guard, the caption |
| Words | Roll in, Push on press, O / I roll, Hover fade, Ink flash, Wipe | the caption, the legend |
| Signals | Sent, Refused, Pending, Done, Working, Alert | the lamp, the key, the caption |

"On/off" in the proposal is **Switch**: a slash cannot go in the panel's file name.

| Panel | Set | Why that set |
|---|---|---|
| Light | Stompbox | an amber lamp on the key that lights on a momentary button and a toggle alike |
| Switch | Bakelite | a rocker that tilts over, with a guard round it and a lamp that lights |
| Words | Neon | a toggle whose legend reads O and I, on a dark panel |
| Signals | Porcelain | a lamp on a light key, where green, amber and red read |

**Together** gains **Chase**: a light runs along the bars printed on the keys, a clip on each key's
`Parts.symbol`. A clip waiting for its turn shows its first frame, so its first frame names no
colour and the light comes on just after.

**Found while building it:**

- From the synth's stand-in script did not load: it named a variable `on`, which the script API
  already passes every script, and the console said "invalid redefinition of parameter name". The
  browser check now opens the Light and Signals panels with their scripts trusted and fails on any
  script error.
- **Left for the owner, then fixed at their word:** in three sets (Ivory, Pop, Atelier) a toggle's
  caption is white once it is on, on a light panel, and cannot be read (1.2 to 1.4:1). The type's
  Selected state letters the text in the set's inverse colour, made for a filled face; on a key the
  caption stands on the panel. The other 58 sets that draw a toggle as a key happen to have an
  inverse that reads there. See "A toggle's caption when on", below.
- **Not built in this half:** a word thrown from a button (emitted words were a knob's and a
  slider's, from a pointer a button does not have) and a hold's progress on a timed button. Both
  were in the proposal, and neither had an engine to play on. The owner asked for them next: see
  "What the second half left", below.

Verified locally:
- `test/buttonDeviceAnimation.test.js` (new) renders keys through `ControlAnatomy`: every part's
  channels `none` at rest and its shapes painting through them; a part's keyframes on its own group
  and its colour on it alone; a part's colour and opacity eased on its timing, and not its travel;
  the legend's words with an effect, in a box when it moves them; the caption with the control's
  effect, and its colour frames otherwise; a knob's caption untouched. All five fail on the
  renderer as it was.
- `test/buttonAnimationPresets.test.js`: seven groups; each key-part preset goes on its panel's set
  as drawn; refused on Graphite's flat face and on Tolex's lampless key, through the library too;
  loops; the panels, Chase on `Parts.symbol`, the scripts, a toggle that starts on.
- The browser check `buttonShowcase`: Lamp fade eases, Flare grows and whitens the lamp, From the
  synth flashes under its script and the script loads, Key lights eases, the O / I legend rolls, Ink
  flash colours the caption, Alert's script blinks the lamp red, Chase lights a few bars at a time.
  `animationTab`: the library's Button section in seven groups, 41 presets.
- Every second-half preset driven by hand in Preview, and its part read as it played.
- WebKitGTK 2.52 against Chromium, on live loops on a key's parts (a lamp that grows, a key that
  changes colour, a lamp that fades amber, a caption and a legend that roll): the same values
  computed through the loop in both, and drawn the same.

### As built: what the second half left (2026-11-27)

The owner: "Build what is not built yet." The two pieces the second half recorded as not built.

**Words thrown from a button.** Thrown words (the emit kind) were a knob's and a slider's: the
value, or how far it moved, from the pointer's tip. A button has neither a value to speak of nor a
pointer.

- An emit now also throws **words of its own** (`shows: 'words'`, `words` up to 24 characters:
  "+1", "SENT") or **a count** of how many times it has thrown (`shows: 'count'`), and neither
  needs a value (`keyframeAnimation.js`). A knob or a slider can say these too.
- On a button a word **rises from the key** (`from: 'centre'`) or from its top edge (`'tip'`), in its
  caption's colour and face, drawn by CanvasControl in a layer beside the control's content, not in
  it, so the box does not cut it off as it rises. Over a device key and a flat face alike.
- A button is offered the Words kind in the Animation tab, as words or a count, from the key or
  above it, always rising; a preset that throws the value is refused on a button, saying why.

**A timed button's hold.** A timed button marks itself `pending` while it is held to confirm (or
waits for its second click) and `executed` when it fires (`utils/timedButtonPreview.js`), but nothing
knew how far through the hold it was.

- A keyframe animation can now play on **`hold`**: from the moment the button is held, once, over
  exactly as long as that button must be held (or, for a double-click one, its wait for the next
  click), stopping where it is if the button is let go early. The runtime gives the entry the
  button's own hold time (`interactionRuntime.js`), so a preset need not know it: the same preset
  fills over 1.5 seconds on one button and 3 on another. Offered in the Animation tab on a timed
  button only, as "While held to confirm"; the stage's Play holds the button that long and lets it
  fire.
- A timed button has no state for having fired, so a preset that plays when it fires brings an
  Executed state with no look of its own, as presets bring states a control lacks.

**The presets**, 11 more (52 in all):

| Group | Presets |
|---|---|
| Thrown | +1, Count, Says so (ON and OFF), Sent word, Times two, Held |
| Hold | Lamp fills, Key fills, Swell, Tremble, Confirmed |

| Panel | Set | Why that set |
|---|---|---|
| Thrown | Switchboard | a caption that reads on a dark panel, which a thrown word takes the colour of |
| Hold | Hi-Fi | a key with a lamp that can fill, on a timed button |

Verified locally:
- `test/buttonThrownAndHold.test.js` (new): words of their own and a count, needing no value, a count
  counting; a button offered words or a count and refused the value, the Words kind starting from
  "+1", rising from the key; the hold trigger playing from the hold, over the button's own hold time
  (a double-click one's wait, slowed with the preview), one run while held, gone when let go early,
  again when held again; the preset's Executed state firing what plays then; the stage's Play
  holding for the button's hold; a slider saying words and counting.
- `test/buttonAnimationPresets.test.js`: nine groups; a timed button for the Hold group and only
  there; Thrown throwing words or a count, rising; Hold playing over the hold or as it fires, and
  bringing an Executed state exactly when it plays on one.
- `test/keyframeAnimation.test.js`: the trigger list and an emit's fields, with `hold` and `words`.
- The browser check `animationTab`: a timed button offered the Words kind, as words or a count from
  the key, and the hold trigger, which a knob is not offered; the library's nine Button groups.
- The browser check `buttonShowcase`: "+1" rising and fading on a click, Count counting 1, 2, 3; the
  lamp filling steadily over the hold, back as it was when let go early, OK thrown when it fires.
- Every new preset driven by hand in Preview. The hold draws through the same part animations
  WebKitGTK was checked on above; the thrown words are plain HTML with the slider's thrown words'
  CSS, and were not re-checked in WebKitGTK.

### A toggle's caption when on (2026-11-27)

The owner: "Fix the toggle caption in those three sets."

Every toggle is made with a Selected state that letters its caption in the set's inverse text
colour (`componentTypes.js` `createButtonStates`). That is for a flat face, which the same state
fills with the checked colour: the words sit on the fill. A set that draws the toggle as a key fills
no face; the caption stands on the panel beside the key, where the inverse colour is the one made
not to read. In Ivory, Pop and Atelier, light panels whose inverse text is white, the caption went
white as the toggle went on.

On a key, a Selected caption colour still at what the type made the state with is now dropped, and
the caption keeps its own colour on or off (`models/keyCaption.js`, applied in
`resolveControlFamily`). A colour an author chose is kept; a flat face, which fills, keeps the
inverse colour. Measured over every set: the caption changed colour as the toggle went on in those
three and no other, and it now changes in none. Ivory's, Pop's and Atelier's read at 12.0 to 13.6:1
on their panels, on or off.

It is in the family step rather than with the colours because Preview applies a control's states to
its family-patched self (a set may replace a state), and a caption colour a state has written there
is one nothing afterwards can take back: the first version, applied with the colours, gave the
right colour to a test that resolved in that order and left Preview's caption white.

Five starter panels store the change as data: Pop's (white to its caption's dark ink), and Arc Line,
Diesel, Recessed and Touch Encoder, whose inverse colour was already their caption's, so nothing
there looks different.

A toggle's Mixed state letters its caption the same way, and this first change left it for the
owner: on a key it read under 3:1 in 26 sets, and fixing it changes 33 sets' look.

Verified locally: `test/keyCaption.test.js` (new) holds every set's key caption the same colour on as
off, in Preview's order (family, states, colours) as well as the canvas's; Ivory's, Pop's and
Atelier's at 4.5:1 or better on their panels; a flat face untouched, Graphite's on caption still its
inverse; an author's colour kept; the stored control untouched. Three of its tests fail on the code
as it was. Seen in Preview: the three sets' toggles, off and on.

### A toggle's caption when mixed (2026-11-27)

The owner, shown every affected set at rest, mixed as it was and mixed with the rule: "Yes, apply
it."

The Mixed state is made the way Selected is, its caption in the set's inverse text colour for a face
it fills with the mixed colour, and on a key it went wrong in more sets than Selected did, since a
set's inverse text is so often its own panel's colour. Measured on each set's panel, in Preview:

| Before | Sets | Mixed caption before → after |
|---|---|---|
| Unreadable | 26 | 1.0 to 2.6:1 → 5.2 to 17.9:1. Most were the panel's own colour (Neon, Blueprint, Phosphor, Backlit at 1.00:1; Tolex 1.01:1): the word was simply gone |
| Weak | 3 | Flightdeck 3.38 → 4.16, Obsidian 3.47 → 4.05, Machined 3.88 → 4.02. No better than their caption at rest, which is itself about 4:1 on those panels: a matter for those sets' own caption colour, not for this rule |
| Readable | 4 | Rackmount 6.41 → 5.57, Console 6.83 → 6.21, Aerospace 14.31 → 14.83, Ember 17.22 → 16.11 |

So `keyCaption.js` drops a Mixed caption colour still at what the type made it with, as it does
Selected's, and the caption is one colour on, off and mixed. What is given up: Obsidian and
Aerospace tinted the mixed caption light cyan, a sign of the state in the word itself, and it is now
the caption's colour at rest. In every other set the colour Mixed gave the word was the panel's or
near it, so there was no sign to lose. The key and its lamp still show the state, as they do on.

46 starter panels store the change as data, one line each: Mixed's caption colour removed. 22 of
them are of the 33 sets and look different; in the other 24 the inverse colour was already the
caption's, and nothing there looks different.

Verified locally: `test/keyCaption.test.js` holds every key's caption the same mixed as off, in
Preview's order as well; all 26 that were unreadable at 4.5:1 or better on their panels; Graphite's flat face
still inverse when mixed; an author's mixed colour kept; the stored control untouched. Three of its
tests fail on the rule as it was. Seen in Preview: all 33 sets, at rest, mixed before and mixed
after.

### Left open (2026-11-27)

The owner asked for what still needs doing on the Button to be written down before the next
component. Everything asked for is built and verified locally; these were not done.

1. **Thrown words, on Linux.** A button's thrown words (+1, a count, ON and OFF, SENT, ×2, HELD) are
   drawn in a layer of their own beside the control's content (`CanvasControl.svelte`, `.key-words`),
   with the slider's thrown words' CSS, which WebKitGTK draws as Chromium does. The button's layer
   itself has not been watched in WebKitGTK. To do: open the Thrown panel in a WebKit2 4.1 `WebView`
   under Xvfb (CLAUDE.md, "WebKitGTK draws SVG differently", says how), click each key, and compare
   with Chromium.
2. **A toggle made to start on, in an exported plug-in.** Fixed in Preview by `ba23459`
   (animation-designer.md, "Corrected: the wipe, and a toggle made to start on"). The player uses
   the same surface and store (`Player.svelte` reuses `PanelPreviewSurface` and
   `stores/interactionPreview.js`), so the fix reaches it, but no exported plug-in has been clicked.
   To do: export a panel with Breathe while on or Key lights, load it in a host (or the standalone
   player), and switch the toggle off and on again.
3. **Three sets' captions at rest, for the owner.** In Flightdeck, Obsidian and Machined a key's
   caption reads at about 4.0 to 4.2:1 on its set's panel at rest, under the 4.5:1 the other sets
   reach, and so on and mixed too, since a key's caption is now one colour in every state. That is
   each set's own caption colour, not the Button's animation, and changing it changes those sets'
   look: the owner's call. The Button's panels are not in those sets, except Gestures in Machined,
   whose panel colour was lightened so its captions read (see the table above).
4. **Windows CI on `ba23459`.** Running when this was written. The run on `457bfe1` failed one
   browser check, `profileDesigner` (a device profile of 7,710 parameters, its last row reached by
   scrolling), which neither the Button nor the caption touches; the next run, on `9406d2d`, passed
   every job. If `ba23459` fails, it is read and reproduced here before anything is pushed again.

### Closed (2026-11-28)

The owner: "finish the meters and buttons, then we can move on." Each of the four, as it stands:

1. **Thrown words, on Linux: seen.** `browser-checks/webkitgtk/meterButtonParts.py` (new) runs the
   Thrown panel in a WebKit2 4.1 WebView under Xvfb and clicks its keys with xdotool: "+1" rises and
   fades, Count throws 1, 2, 3, as in Chromium, the same scenario run there side by side.
2. **A toggle made to start on, in an exported plug-in: clicked.** The Button Switch panel, exported as
   the app exports one (`prepare-export-panel.mjs`) and built as the standalone player on Linux
   (`CEditorPlayerVST_Standalone`): Key lights opens on, and goes off, on, off, on with four clicks.
   Its host parameter's default is on too (`exportParameters`: `defaultValue: 1`). Running it found a
   defect no other test could: the panel's title, "Button · Switch", read "Button Â· Switch". The
   Linux webview's pipe framed its messages in UTF-8 bytes (vendored patch 2) and read them back as
   Latin-1, one character a byte, so any non-ASCII text a panel carried came out garbled on Linux,
   both ways across the pipe. The vendored bridge now reads them with `String::fromUTF8`
   (JUCE/VENDORED.md, patch 2; `vendoredJucePatches.test.js` pins it); the title reads right.
3. **Captions: the owner chose to nudge each set's text colour**, not its panel. Measured again, four
   sets read under 4.5:1, Anodised among them (4.19), which the list above missed: Machined
   1B1D20 → 0F1012, Anodised 1B1D20 → 141518, Modular Metal (flightdeck) 202529 → 191D20, Obsidian
   E6F0FA → F9FCFE, each the least change that reads at 4.5:1 on the set's panel as its finish draws
   it. The text colour is every label's in the set, so every label there is a shade crisper; their
   readout takes the label colour now it reads. Modular Metal's comes from the dark-or-light ink the
   physical sets pick from the panel's colour, so it is named for that set alone
   (`physicalControlSets.js`, `PANEL_INK`). `keyCaption.test.js` holds every set's key caption at
   4.5:1 at rest; the shipped set files and three starters are regenerated.
4. **Windows CI on `ba23459`: passed**, and every run since.

## The Choice group (2026-11-27)

The owner's fourth component, chosen after the Button over the Meter, the LCD and the wheels: the
choice group (`RadioButtonGroup`, redesigned on this branch, [choice-group.md](choice-group.md)). Put
to the owner as a catalogue of eight panels in two phases, with a set for each; the owner chose both.

**What it draws.** One of five styles, the control's own (`Behavior.visualStyle`, not the set's):
segmented, buttons, radio, LED and tabs. CanvasControl places and resolves each option
(`choiceGroupLayout.js`, `choiceGroupStyle.js`) and `ChoiceGroup.svelte` draws them: a body, an
indicator (a ring and dot, a lamp, an underline) and a label. The control's interaction states are
its options' (hover, pressed, chosen, focused), evaluated for each option and patching that option.

**What plays today, and what does not.** Everything that moves the whole control: its keyframes
play on the group as on any control. Its value triggers fire: the runtime gives the chosen option's
place along the options as the value (`interactionRuntime.js`), so On change fires on a new choice
and Each step knows whether the choice went on or back. Nothing reaches an option on its own: no
keyframes, no eased change of look, no text effect on its label, and no thumb, since each option
paints its own body and the chosen one's simply appears where the last disappears.

1. **Phase 1, what plays today**: the whole group. Attention, and Choosing, which needed one thing
   the engine did not have: a keyframe animation that goes the way the step went (below).
2. **Phase 2, options as parts**: what needs the engine to animate one option, or something that
   travels between them. Thumb, The chosen, Appear, Hover, New options, and Together.

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Wiggle, Beat pulse, Look here, Pop in |
| Choosing | 1 | Lean (the group leans the way the choice went), Blink (once on any new choice), Tick (a knock at each new choice) |
| Thumb | 2 | Slide, Spring, Stretch (segmented and buttons); Underline glide (tabs); Dot hop (radio); Lamp run (LED: the light runs through the options between) |
| The chosen | 2 | Pop, Press in, Glow, Label roll, Ink flash, on the option just chosen |
| Appear | 2 | Cascade, Fan out from the chosen, Typewriter labels, Drop in |
| Hover | 2 | Lift, Spotlight (the others dim), Grow label |
| New options | 2 | When a dependent group's list changes: Roll over, Crossfade, Cascade the new ones |
| Together | 2 | Scenes over a row of groups: Cascade in, Ripple, Wave |

| Panel | Set | Why that set |
|---|---|---|
| Attention | Atelier | a black thumb on cream, bold enough to read a pulse from across the panel |
| Choosing | Ember | copper keys on a dark brown panel, whose lean and tick read in the buttons style |
| Thumb | Eurorack | a bright green thumb on brushed grey, the one most worth watching travel |
| The chosen | Chrome | a glossy blue thumb on navy, for a pop and a glow |
| Appear | Satellite | pale pill outlines on a blueprint grid, options that read as they arrive |
| Hover | Ceramic | a flat light face, where a lift and a spotlight show without a finish in the way |
| New options | Studio White | white keys with a teal thumb, words easy to watch change |
| Together | Receiver | blue on brushed silver, a hi-fi's row of selectors |

None is a set the Knob's, the Slider's or the Button's panels use. Chosen from Preview renders of
the five styles in each of the 40 sets none of them uses; Satellite and Gemstone drew alike, so Hover
went to Ceramic.

### As built: phase 1 (2026-11-27)

**Its presets** (`utils/choicePresets.js`, ids `ce:choice:<name>`, category Choice group), written
with the kit the Knob, the Slider and the Button use, each on a `RadioButtonGroup`. Every one goes on
a choice group in each of the five styles, as Atelier and Ember draw it. The library lists **Choice
group** after **Button**.

| Group | Presets |
|---|---|
| Attention | Pulse, Breathe, Wiggle, Beat pulse, Look here, Pop in |
| Choosing | Lean, Blink, Tick |

Two panels, `CE/panels/Components/Choice group/`: Attention in Atelier's segmented strip, Choosing
in Ember's keys, each on its set's own panel colour with captions at 4.5:1 or better as drawn.
Look here plays from a script, as the Button's does. Lean starts on its middle option, so it can
step either way.

**A keyframe animation that follows the turn.** Each step already knew which way the value went, and
a text effect could go that way; a keyframe animation could not, so a lean toward the next option
leaned the same way whichever option was chosen. A keyframe animation on Each step may now be set
to follow the turn (`followTurn`; in the Animation tab, **Step back: Mirrored**, under Steps): a
step back plays it mirrored side for side, every sideways move and turn the other way, from a rule
of its own (`keyframeAnimation.js` `mirroredEntry`). Up and down, size and fade stay as written.
On any other trigger it means nothing: On change does not know which way it went.

Verified locally:
- `test/choicePresets.test.js` (new): the catalogue, each preset surviving its own file and going on
  a group in every style; a choice is a step the way it went (the option's place along the options);
  Lean leans right going on and left going back, a rule of its own, and Tick the same both ways;
  nothing loops but Pulse and Breathe; the library; the panels, their sets (none another component's)
  and styles, the presets they carry, Look here's script; every caption at 4.5:1.
- The browser check `choiceShowcase` (new): Lean leans right toward a later option and left toward an
  earlier one, and settles; Blink dims and comes back; Tick knocks down; Pop in is hidden as Preview
  opens and grows in; Pulse keeps on; Look here jumps under its script; Beat pulse swells on the
  transport's beats. `animationTab`: the library's Choice group section, and Step back offered on Each
  step for keyframes, written as `followTurn`, and not on On change or for thrown words.
- Both panels seen in Preview.

### As built: phase 2 (2026-11-27)

**The options as parts.** A choice group now has five parts of its own, drawn from its rows rather
than stored under `Parts` (`choiceGroupLayout.js` `CHOICE_PARTS`): **Thumb** (`thumb`), the mark of
the choice; **Chosen option** and **Chosen label** (`chosen`, `chosenLabel`), the option just
chosen and its word; **Every option** and **Every label** (`option`, `optionLabel`). The Animation
tab's path bar, a preset's fit check and the target tree offer them on a choice group and on nothing
else, so a Slide preset applied to a knob is refused with "does not have: thumb".

- **The thumb** (`utils/choiceGroupMotion.js`). Unanimated, each option draws its own mark of being
  chosen, and a new choice moves it at once. Anything played on `Parts.thumb` draws the chosen
  option's mark apart, on a layer of its own, and the option draws itself as if not chosen: the
  strip's thumb or the chosen key's colour (segmented, buttons), under the words, over a key that
  stays a key (a strip's options have no face of their own); the radio's dot and the lit lamp over
  their rings, every lamp drawing unlit; the tab's underline. It stands as four edges, and a
  transition eases them: the edge ahead (as it travels) on the timing of `Parts.thumb.Layout.x`, the
  edge behind on that of `Parts.thumb.Layout.width`, the cross axis with the edge ahead. Equal
  timings slide it whole; a slower one behind stretches it toward the new option and draws it in.
  Keyframes on the thumb (Dot hop's hop, Lamp run's flare) play on that layer.
- **The chosen**: keyframes, colour frames and text effects on `chosen` or `chosenLabel` play on
  the chosen option alone. Glow flashes the face's fill, which a face painting a solid colour shows.
- **Every option, one after another** (`utils/optionStagger.js`). An animation on `option` or
  `optionLabel` may take **Each option** so many ms after the last (`optionStagger`, 0 to 2000) in
  an order (`optionOrder`: **In order**, **Last first**, **Out from the chosen**). The player writes
  one rule for all the options; each option carries its rank as custom properties
  (`--ce-rank-forward`, `-reverse`, `-chosen`), and the delay is `calc()` over the one the order
  reads, so the player never counts options. A staggered keyframe animation fills backwards, so an
  option waits unseen for its turn; a text effect's pieces add the option's delay to their own.
- **An option's motion in its states** (`choiceGroupStyle.js`). A state's options patch
  (`patches.segments.shared`) may now carry `whole.scale`, `whole.opacity` and `label.scale`; it
  applies to the option the state is about, eased by a transition on `Parts.option` or
  `Parts.optionLabel`. A new option signal, `peerHover` ("another option hovered" in the States tab),
  is true on every option but the one under the pointer: Spotlight's dimming. The timings come from
  every transition on those parts, whichever state they are written for, so an option eases back
  out as it eased in.
- **When its options change** (`optionsChange`). A group whose rows follow another group's choice
  (`Value.dependsOn`, rows tagged with `parentValue`) gets a new list when that choice changes.
  CanvasControl notices the list it draws is different and asks for a play, as a script asks with
  `ce.anim.play`, once per change: keyframes and text effects can wait for it. The trigger is
  offered on a choice group only.
- **Presets carry state motion**. A preset's state may carry its options patch (`segments`, the
  shared layer only: a preset names no group's rows), and applying it fills in what the group's
  state lacks without overwriting what an author set (`mergedSegments`).

The player draws with the same Preview surface (`Player.svelte` uses `PanelPreviewSurface`), so all
of it plays in the exported plug-in. A script's `define` takes `optionStagger` and `optionOrder`.

**Its presets**, 21 more, with the same kit and ids:

| Group | Presets |
|---|---|
| Thumb | Slide, Spring (an overshooting curve), Stretch (the edge ahead in 180 ms, the one behind in 420), Underline glide, Dot hop, Lamp run |
| The chosen | Pop, Press in, Glow, Label roll, Ink flash |
| Appear | Cascade, Fan out (from the chosen), Typewriter labels (each label after the one before), Drop in (the last first) |
| Hover | Lift, Spotlight, Grow label |
| New options | Roll over, Crossfade, Cascade the new |

Each is shown in the style its group reads best in (`knob: { 'Behavior.visualStyle': … }`), and
plays in every style that draws what it moves.

Six panels more: Thumb (Eurorack), The chosen (Chrome), Appear (Satellite), Hover (Ceramic),
New options (Studio White) and Together (Receiver), each on its set's panel colour, Eurorack's and
Receiver's lightened from the brushed metal so every caption reads at 4.5:1. New options puts a
**Section** group over three that depend on it; choose Filter and the three take LP, BP and HP,
each playing its preset over them. Together is three scenes over rows of five segmented groups:
**Cascade in** (each group 140 ms after the last as the panel opens), **Wave** (the groups rise in
turn, always) and **Ripple** (a pulse along the row from a click on the first).

Verified locally:
- `test/choiceGroupParts.test.js` (new): the parts on a choice group and not on a knob; the thumb's
  box in every style, its direction and its two edges' timings; the stagger's `calc()` and the rank
  variables, the fill held backwards, and a text effect's pieces staggered by option; an option's
  scale and fade from its state, and from `peerHover`; a preset's state motion surviving its file
  and leaving an author's alone; `optionsChange` as a trigger of both kinds.
  `test/choicePresets.test.js`: the catalogue's 30, the library's seven groups, the eight panels.
- The browser check `choiceShowcase`, extended: each thumb travels through the options between and
  ends on the chosen one, Stretch more than twice its width on the way, and Spring's four keys all
  keep their faces while the colour travels (the key it went to first drew none, a hole in the row,
  until the recording showed it); Pop and Press in scale the
  chosen option alone, Label roll rolls it in pieces, Ink flash changes its ink; Cascade, Fan out
  and Drop in arrive in their orders and Typewriter labels finishes the first word before the last
  begins; Lift and Grow label grow the hovered option only, Spotlight dims the others to 0.35; a new
  section gives the three groups its options and plays them in; Cascade in, Wave and Ripple each go
  along the row in turn. `animationTab`: the five places on a choice group, Each option and Order
  on every option and not on the whole group, written as `optionStagger` and `optionOrder`, and
  When its options change offered on a choice group and not on a timed button.
- In WebKitGTK 2.52: a `calc()` delay over a custom property resolves per option (0, 0.11, 0.22,
  0.33 s), each held unseen until its turn; a transition with one timing per edge eases the edge
  ahead in its 150 ms and the one behind over its 600, as in Chromium.

## The Meter (2026-11-27)

The owner's fifth component, chosen after the Choice group over the LCD display, the pitch and
mod wheels and the keyboard. Put to the owner as eight panels in two phases, with a set for each;
the owner chose both.

**What it draws.** A meter shows a level that arrives from elsewhere: a route, a binding on its
`level` port or raw MIDI, another control named by `Meter.valueSourceId`, or a script
(`ce.components.meter.value`); else its own `Meter.value` (PanelPreviewSurface's
`applyMeterValueSource`, which the player shares). Nothing moves one on its own. The plain look
(`MeterRenderer.svelte`) is a bar, LED segments or an arc, with zones, a peak marker, ticks and
scale labels. Most sets draw it as device parts instead (`models/meterDeviceParts.js`: housing,
face, track, scale, indicator, marker, cover, legend, lamp; a needle that swings, a bar that fills,
lamps that light, a clip lamp). It prints no reading of its own: its reading is a Label showing its
value (`utils/labelShows.js`).

**What plays today, and what does not.** Keyframes on the whole meter. Value effects
(`utils/valueDrawn.js`): what the level draws moves and is handed back, the reading and what the
meter reports staying the level. Text effects on its reading's Label, as its words change. A
gesture (a click, a double-click) on it. Not:
- its parts: they are offered as places, and nothing they are given plays (`ControlAnatomy.svelte`
  hands the meter's parts no animations);
- its level as its value: a plain control's value signal is read from its Behavior, which a meter
  has not got, so On change and Each step never hear it, and nothing hears a clip;
- anything over the pointer: a meter has no States (2026-12-08: it starts with quiet Hover, Pressed
  and Disabled now, so this one is open; hover-for-every-control.md);
- how a needle moves: a bar or needle jumps to each new level, its peak marker the only thing eased;
- one lamp of a row, or the peak marker, alone;
- a level in Preview with nothing connected.

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Knock (a click), Beat pulse, Look here, Pop in |
| Needle | 1 | Self-test (a full-scale sweep as the panel opens), Wake up, Beat kick, Tap sweep (a click), Shiver, Drop out (a double-click) |
| Readout | 1 | On its reading: Odometer, Reel, Roll, Push, Crossfade |
| Together | 1 | Scenes over rows of meters: Power-on, Spectrum, Chase, Beat bounce |
| Parts | 2 | Lamp flash, Face glow, Needle glow, Cover glint, Scale light-up |
| Level | 2 | Clip flash, Clip shake, Red wash, Peak flare, "OVER" thrown |
| Ballistics | 2 | VU, PPM, Bouncy, Lazy, Sticky peak |
| Segments | 2 | Cascade, Ripple, Sparkle, Peak drop |

Phase 2's engine work: a meter's parts that animate (as the Button's key parts do); its level as its
value, with triggers When it clips and When it crosses a level; a needle's ballistics (rise and fall
times, overshoot) as settings the Ballistics presets set; each lamp of a row, and the peak marker, a
part of its own, one after another as the Choice group's options are; and a test signal, so a meter
moves in Preview with nothing connected.

| Panel | Set | Why that set |
|---|---|---|
| Attention | Graphite Classic | the plain look: a bar in zones, segments and an arc, the meter every set starts from |
| Needle | Valve | a brown valve VU with its needle, where a sweep reads best |
| Readout | Ivory | a ruler and a pointer on cream: the reading under it reads plainly |
| Together | Phosphor | green lamps on black: a bank of them, an analyser |
| Parts | Anodised | a VU with a coloured scale, a lamp and a cover |
| Level | Carbon Pro | two rows of amber lamps, a clip worth seeing |
| Ballistics | Valve Console | a large cream VU, a needle worth watching move |
| Segments | Gimbal Ring | rows of lamps like a spectrum |

None is a set the Knob's, the Slider's, the Button's or the Choice group's panels use: chosen from
Preview renders of a meter, wide, in segments and as an arc, in each of the 32 sets none of them uses.

### As built: phase 1 (2026-11-27)

**Its presets** (`utils/meterPresets.js`, ids `ce:meter:<name>`, category Meter), with the kit the
other components' use. The library lists **Meter** after **Choice group**.

| Group | Presets |
|---|---|
| Attention | Pulse, Breathe, Knock, Beat pulse, Look here, Pop in |
| Needle | Self-test, Wake up, Beat kick, Tap sweep, Shiver, Drop out |
| Readout | Odometer, Reel, Roll, Push, Crossfade |

A meter had no States (it starts with quiet ones since 2026-12-08), so nothing waited for the pointer to be over it: what a hand plays, a click
(Knock, Tap sweep) or a double-click (Drop out) plays. A Needle preset is a value effect, refused on
a control that draws no value; each ends on the level. A Readout preset goes on the meter's reading,
a Label showing its value (`on: 'label'`), and plays on each new reading (`textChange`).

Four panels, `CE/panels/Components/Meter/`: Attention on Graphite Classic's plain bar, Needle on
Valve's VU, Readout on Ivory's ruler with each meter's reading under it, and Together in Phosphor.
Look here plays from a script. Readout's meters run from -48 to 0 dB, and a script stands in for a
signal, wandering each level every 1.2 s, so each reading changes and plays its effect; the panel's
scripts run once trusted. Together's rows are six meters side by side: Phosphor draws a meter as a
block of lamps of one shape, about 2.3 times as wide as tall, whatever the meter's box, so a tall
narrow one is a speck. Its scenes are value clips: Power-on as the panel opens, each meter 120 ms
after the last; Spectrum and Chase always; Beat bounce on the transport's beats.

Verified locally:
- `test/meterPresets.test.js` (new): the catalogue; each preset surviving its own file; every one
  going on a meter as each panel's set draws it, or on its reading; the Needle's refused on a button;
  each needle preset ending on the level; none waiting for a state; nothing looping but Pulse,
  Breathe and Shiver; the library; the panels, their sets (none another component's), what each
  meter or reading wears, Look here's script and Readout's signal; every caption at 4.5:1.
- The browser check `meterShowcase` (new): Self-test and Wake up move Valve's needle as Preview opens
  and hand it back; a click sends Tap sweep up and back to where it was, a double-click drops Drop out;
  Shiver keeps moving; Beat kick kicks on the transport's beats; Pop in is hidden as Preview opens and
  grows in; Pulse swells; a click knocks Knock; Look here jumps under its script; Beat pulse swells on
  the beats; each reading changes and starts its effect again with each new reading; Power-on reaches
  each meter of its row in turn; Spectrum and Chase keep moving; Beat bounce kicks its row.
  `animationTab`: the library's Meter section.
- All four panels watched in Preview.

**Found recording them, and fixed.**
- *A swap's words leaving were set flush left.* A Label that swaps its words (a reading, Name ↔
  value) draws the words leaving as a ghost while the new ones come in. The live words of a single
  line take their alignment from a style folded onto the line's span, and the ghost's lines were
  drawn without it: on a centred Label the old reading sat left of the new, "-8.9 dB-11.1 dB", in
  place of one fading over the other. The ghost now keeps each line's alignment and spacing from when
  its words were drawn (`CanvasControl.svelte`, `lineStyles`). Every swap on a centred or
  right-aligned Label had it; `meterShowcase` holds a crossfade's two readings centred on each other.
- *The Reel spun through letters.* A reel rolls through capitals, digits and signs unless it names its
  own; a reading's now rolls through digits.

**A guard, between the phases.** Asked whether animations are kept apart from what is sent when a
meter, a knob or a slider moves: they are, by design (`utils/valueDrawn.js`: a value effect "moves
the DRAWING, never the value"), and the browser check `noSendWhileAnimating` now holds it. A knob
bound to a CC wears value effects, a loop and a scene's value clip; a meter sweeps and shivers, and
since phase 2 a meter on a test signal clips every 2.4 s and plays all of Level, words thrown and all.
Three seconds of it send nothing that would reach a synth or a host (no MIDI, SysEx, device or host
parameter); then the knob turned by hand sends its CC, so the spy's silence means something.

### As built: phase 2 (2026-11-27)

**The engine.**
- *Its parts play.* `MeterDeviceParts.svelte` plays what is put on each part, as a key's parts do:
  keyframes inside the part's own turn (a needle's glow rides on the needle), colour frames through
  the shape channel, eased colour and opacity. A scale's numerals, drawn upright outside its turn,
  play what the scale plays.
- *Its level is the value its animations hear* (`CanvasControl.svelte`, `meterLevelSignals` in
  `utils/meterLayout.js`): On change and Each step play on it, and two triggers only a meter has:
  **When it clips**, as the level reaches the level its clip lamp lights at, else where its top zone
  starts, else full scale; and **When it crosses a level**, a line of its own, up, down or either
  way. Once a crossing: a level that sits on its line crosses again only after falling 2% under it,
  and the first sighting crosses nothing, so a panel opening loud has not clipped. A preset that
  plays on either is refused on anything but a meter. The level is heard, never sent.
- *Ballistics* (`utils/meterMotion.js`, the Meter tab's **Motion**): **Rise** and **Fall** in ms and
  **Overshoot**, a damped spring stiff as the rise going up and as the fall coming down, stepped
  implicitly in 4 ms steps so a 10 ms PPM stays steady. Only the drawing follows the needle
  (`Meter.__drawn`, read by the plain look, the parts and the value effects alike); the reading, its
  Label and the triggers keep the level as it arrives. Both at 0 (every meter till now), it jumps.
- *Every lamp* (`Parts.cell`, `models/meterDeviceParts.js` `METER_CELL_PART`): while something
  plays on it, an indicator that lights cells draws each lamp alone, each saying where it stands, and
  one animation reaches them one after another as the Choice group's options are
  (`utils/optionStagger.js`): along the row, from the top down, out from the level, or **Scattered**,
  a fourth order, a fixed shuffle that a choice group can use as well. No set gives its lamps a
  gradient, a finish or an image, so a lamp drawn alone in its flat colour looks as the row did.
- *A test signal* (**Test signal**: Programme, Sweep, Bursts) moves a meter in Preview while nothing
  else gives it a level. Every meter on one signal moves as one, so needles can be compared. The
  exported plug-in's surface is told not to play it (`Player.svelte`, `testSignals={false}`).
- *A meter throws words*, as a key does, rising from it or from above it; words of its own or a
  count, it having no pointer to throw a value from. Its thrown words wait for it to clip unless told.
- *A preset of settings alone.* Ballistics are settings of the meter, not animations, and a preset
  had to hold an animation. One may now hold settings only (`size: 'settings'`). It was set rather
  than linked, and so not carried by the panel, until settings had a link of their own: the control
  records which preset set what beside its animations (`utils/presetSettings.js`), and the panel
  carries the preset as it carries one an animation follows (animation-editor-handoff.md, item 2). A
  preset may set what these need and no more: the clip lamp on, a marker made the peak lamp, a
  needle's ballistics and the peak it holds.

**Its presets**, after phase 1's, each refused with its reason where the meter's set does not draw
the part it plays on (`meterPartsNotDrawn`, as `keyPartsNotDrawn` for a key):

| Group | Presets |
|---|---|
| Parts | Lamp flash (turns the clip lamp on), Face glow, Needle glow, Cover glint (a click), Scale light-up |
| Level | Clip flash, Clip shake, Red wash, Peak flare (past 80%), "OVER" thrown |
| Ballistics | VU (300/300 ms, 1.5% over), PPM (10/1700 ms), Bouncy (25% over), Lazy (900/1400 ms), Sticky peak (15/4000 ms) |
| Segments | Cascade, Ripple (out from the level as it clips), Sparkle (scattered, always), Peak drop |

**Four panels**, in the sets put to the owner, each meter on a test signal: Parts on Anodised,
Level on Carbon Pro, Ballistics on Valve Console (five needles, one Programme signal), Segments on
Gimbal Ring.

Where what was put to the owner met the sets as they are:
- *No set draws the clip lamp.* Anodised was chosen as "a VU with a lamp"; its VU has none, and no
  set draws the lamp a meter has. Lamp flash turns it on, and the Parts panel moves it inside the dial.
- *No set's marker shows the peak.* Gimbal Ring's second row of lamps lights with the reading. Peak
  drop makes the marker the peak lamp (`Parts.marker.source: 'peak'`) and drops it as the level falls
  back under 80%.
- *Sticky peak is a needle's.* Valve Console draws no peak marker, so Sticky peak is ballistics: a
  needle that catches each peak at once and lets go of it over four seconds.
- *Cover glint* plays on what a set draws as the cover: on Anodised, the needle's hub.

Verified locally:
- `test/meterMotion.test.js` (new): no motion until asked; each test signal on the scale and moving
  as it says; one signal, one level; a test signal's reading in the meter's own units; a needle at
  99% in about its rise time and past it by about its overshoot; a PPM up in a few frames and still
  on its way down half a second later; none, a jump; the drawing following the needle.
- `test/meterPartsPlay.test.js` (new): each lamp alone and lit up to the level; Every lamp offered
  on a meter and named in the picker; the sets that draw lamps; a preset on a part a set does not
  draw refused, unless it turns that part on; the renderer's wiring.
- `test/keyframeAnimation.test.js`: When it clips, once and again only after falling back; a level
  crossed up, down or either way; a meter's level and clip point. `test/meterPresets.test.js`: the
  seven groups, the phase 2 presets on their panels' sets, Level's and Segments' triggers, the
  ballistics as settings surviving their own file, every phase 2 meter on a test signal, Ballistics'
  one signal, every caption at 4.5:1 (Anodised's finish took the first ground under it).
- Browser checks: `meterShowcase` (now 23 checks) plays all four panels: the lamp flares at each clip,
  the face and needle light at their lines, the scale lights as the panel opens, a click glints the
  cover; each burst flashes, shakes, washes and throws "OVER"; five needles apart on one signal, the
  PPM above the lazy one; Cascade's lamps in order, Sparkle's scattered, Ripple out from the level,
  Peak drop at the fall. `noSendWhileAnimating` with a clipping meter. `animationTab`: the library's
  seven Meter groups.

**Found recording them, and fixed.**
- *Most bursts went unseen.* The Bursts test signal fell away from the top at once, above the clip
  point for some 24 ms. A meter's level is read once a frame, and at the twenty frames a second of a
  busy machine two bursts in four never clipped, so Ripple, which plays as the level clips, played
  once in ten seconds. A burst now holds at the top for 150 ms, as a loud hit does
  (`meterMotion.test.js` holds it there).
- *A white-hot needle vanished.* On Anodised's light face, Needle glow's white-hot needle all but
  disappeared at the moment it was to glow. It burns red-hot instead, which shows on a light face and
  a dark one.

**Words inside the meter (2026-11-28).** Asked whether text animations play on the words inside a
meter, "LEVEL" on its face: they did not. A text effect could be aimed at the legend, and the tab took
it, and nothing played; the same gap phase 2 closed for keyframes. Fourteen sets draw a legend: a word
(LEVEL, VU, SIGNAL) or the reading as figures in cells (Neon, Obsidian, Ladder); none draws its
scale's numbers until an author turns them on. Now (`utils/svgWords.js`, `MeterDeviceParts.svelte`):
- *The legend's word, a letter at a time.* SVG text has no letters to move on their own, which is why a
  key's legend played an effect only whole. A meter's is measured instead (and since, a key's too): the word is drawn whole and
  hidden, the browser says where it set each letter (`getStartPositionOfChar`), and each letter is
  drawn there as a piece of its own, typed, scattered or rolled along the word as a Label's are. A word
  at a time splits at the spaces; whole plays it as one. Until the letters are measured (the first
  frame) the word plays whole.
- *Figures in cells*, a piece a figure; *the scale's numbers*, a piece a number, round the scale, as a
  knob's are.
- A roll or a push is cut to a box about each piece. The words took their colour from the effect
  (`currentColor`) while it played on them, not from the part's colour frames; since 2026-11-28 they
  keep both (Finished, below).
- A text effect on a meter plays on When it clips and When it crosses a level too.

`svgWords.test.js` (new) holds the pieces, each letter where it was measured, the fall-back to whole,
words, figures and numbers, and the wiring.

*Then presets, a panel, and a key's legend* (the owner said yes to all three). The same pieces
(`utils/svgWords.js`, the measuring in `editor/measureLetters.js`) now play a key's legend a letter at
a time as well, centred on its key as it is drawn. None of the Button's presets changes: the two on a
legend (Roll on, Roll off) roll it whole. A **Words** group under Meter, after Segments:

| Preset | When | What |
|---|---|---|
| Type on | panel opens | its legend types itself in |
| Shimmer | always | a light runs along its legend |
| Shatter | as it clips | its legend bursts apart and gathers again |
| Roll call | level past 70% | its legend rolls up a letter at a time |
| Numbers in turn | panel opens | its scale's numbers, turned on, write themselves round the dial |

No set turns its scale's numbers on, so Numbers in turn does (`Parts.scale.numerals`, a field a
preset may now set), as Lamp flash turns on the lamp; a preset on the scale's words is refused where
the scale shows none and the preset does not turn them on. The panel, **Meter Words**, is in Reel, a
radio's dial with SIGNAL on it, which no other component's panel uses; its Numbers in turn meter reads
-60 to 0 dB, so its numbers are whole (on a 0 to 1 reading they are 0.08, 0.17, and crowd the dial).
Reel the effect, which spins through other letters in a Label, only rolled on SVG letters, so Roll call
rolls (and still does: since, Reel spins there too, but the preset the owner saw is a roll). `meterPresets.test.js` holds the group, its targets and triggers, the refusals and the panel;
`meterShowcase` plays the panel (Type on a letter at a time, Numbers in turn round the dial, Shimmer
looping, Shatter at the clips, Roll call past 70%) and types a key's legend a letter at a time.

Left open, then (all four done since, below): every lamp only on a meter drawn with parts; a value
effect past a needle's ballistics; the words in the effect's colour; Reel only rolling on SVG letters.

### Finished (2026-11-28)

The owner: "finish the meters and buttons, then we can move on."

- **Every lamp on the plain look.** A meter drawn plain (`MeterRenderer.svelte`: Graphite's and
  Ceramic's, or any meter set to Original parts) in LED segments has them as its lamps: while an
  animation or a colour frame is put on Every lamp, each segment is drawn as a lamp of its own with
  its place along the row, from the top and out from the level, so Cascade, Ripple and Sparkle reach
  them as they reach a parts meter's. A bar's segment moves as a box and lights through the paint
  channel; an arc's moves as a shape and lights through its stroke. Nothing playing, a segment is
  drawn as it always was. A preset on Every lamp is refused on a plain meter drawn as one bar, with
  how to give it segments (the Meter tab's Segments); no set draws the plain look in segments, so
  none of the showcase panels changes.
- **Value effects through the ballistics.** The effect says where the needle is going, the meter's
  spring how it gets there (`meterMotion.js`, `effectNeedleStep`, stepped once a frame by
  CanvasControl): a Self-test on a Lazy needle never catches its sweep, a PPM's leaps. As the effect
  ends the needle follows the meter's own drawn place till it rests on it, then hands back, so it
  never jumps. A meter with no ballistics draws the effect as it says.
- **The words keep their colour.** Words a part draws in SVG (a meter's legend and scale numbers, a
  key's legend) fill with the part's paint, colour frames and all, and an effect that colours them (a
  shimmer's light, a typewriter's arriving colour) plays on that fill: the keyframe player writes
  each text effect on a part with `fill` as well as `color`. Before, a meter's words took the
  effect's colour and lost the part's frames, and a key's kept the frames and lost the effect's
  colour.
- **Reel on SVG letters.** Each letter is a column, itself on top and the glyphs it rolls past under
  it, a line apart (`REEL_STEP`, 1.4 of the size), in a window of its own about a line high, and the
  column rolls down onto it in lines (`lh`) of the line-height the piece sets. On a meter's legend
  and scale numbers and a key's legend.
- **Seen in WebKitGTK.** `browser-checks/webkitgtk/meterButtonParts.py` (new; by hand, as
  `fontWorker.py` is) runs the editor in a WebKit2 4.1 WebView: Every lamp on Gimbal Ring and on the
  plain look's bar, column and arc; SIGNAL cut into letters where WebKit set the word whole, end to
  end; the words' colour and a shimmer on their fill; Reel on a meter's and a key's letters; thrown
  "+1", Count's 1, 2, 3 and a clipping meter's "OVER". Sixteen checks, the same sixteen pass in
  Chromium, and the pictures of the two agree.

Left as it is: until a legend's letters are measured (the first frame), a letter-by-letter effect
plays the word whole for that frame.

Verified locally: `meterPartsPlay.test.js` (the plain look's lamps, offered, refused as one bar, and
the renderer's wiring), `meterMotion.test.js` (a sweep on a lazy needle and a VU, handed back without a
jump), `svgWords.test.js` (the pieces' fill rules, a reel's columns), `keyCaption.test.js` and
`readoutColour.test.js` (the four sets). `meterShowcase` adds the plain look's lamps in Chromium, a
lazy needle lagging the Self-test it draws on a jumping one, and the words' colour and Reel on a
meter's and a key's letters; each new check fails on the code before it.

## The LCD display (2026-11-28)

The owner's sixth component, after "finish the meters and buttons, then we can move on". Asked first
whether it is wise to animate an LCD at all: yes, within narrower limits than a knob's, because an LCD
is where the eye goes to read a value or a name, and motion there competes with reading.

### What it is

- **What it draws.** A grid of character cells, 16 by 2 unless told otherwise, in one of three panel
  types: character (a monospace face, an optional dot-matrix look, eight glyphs an author draws),
  segment (7, 9, 14 or 16 segments: a VFD or an LED readout) or graphic (a free-pixel canvas). Under
  the characters, a backlight wash, faint unlit ghost cells, glass and optional scanlines, with
  brightness and contrast.
- **What it shows.** Lines with value tokens (`{value}`, `{pct}`, `{bar}`), or pages built of zones
  (a control's name, its value, a bar, a note, a menu), chosen by a selector, by overlays that time
  out, or by soft keys pressed on the screen; and a name field to edit (`utils/lcdZones.js`).
- **What moves already**, on its own frame clock (`LcdDisplayRenderer.svelte`): a long line scrolls
  (a loop or back and forth, forever or so many times), the text blinks, a cursor blinks, a pressed
  soft key inverts for 140 ms, and a graphic panel plays a layer of its own (Wave, Scanner, Rain,
  Starfield, Spinner, Plasma, or a GIF). Reduced motion holds the incidental ones still.
- **What the animation engine reaches.** Only the whole box: Pulse, Pop in and the rest play on it as
  on any control. It has no Text section for a text effect, no value for a value effect, and no parts:
  nothing reached its cells.
- **The sets.** Every set colours it and gives it one of six kinds of glass (backlit 22, glow 26,
  oled 9, reflective 4, scan 3, drafting 1: `models/displayDesigns.js`) in the set's bezel; every set
  draws the 16 by 2 character type. No set's starter panel has an LCD; GAIA's is the one shipped.

### Decided (2026-11-28, the owner)

- **Both phases, "like hardware".** The owner weighed the cheap way (its own motion as presets and the
  whole-box presets that already play) against effects in the screen, and chose the screen.
- **Detached from every control set.** Each showcase LCD wears one of the LCD's own palettes (Green
  STN, Amber, Blue / White, VFD Cyan, Red LED, OLED White, Black / Grey), written on the display, so
  no set's colours or glass reach it. The panels' other controls (a knob that drives a reading) are
  Graphite's, the factory look.
- **The rules every effect keeps.** It stays inside the cell grid: no letter leaves its cell. It uses
  the screen's own lit colour (the display notes rule out per-cell colour on purpose:
  `display-component-futures.md`, "Deliberately not proposed"). It plays once, when something happens,
  and it settles quickly; nothing loops over words being read but what the LCD already had (a scroll,
  a blink). Under reduced motion it jumps to its end.

### The catalogue

**Phase 1: what it can do already, as presets.** Settings, as the Meter's Ballistics are.

| Group | Presets |
|---|---|
| Motion | Marquee (a long line scrolls), Ping-pong (back and forth), Ticker once (twice across, then still), Blink, Cursor (a block cursor blinks) |
| Screens | Wave, Scanner, Rain, Starfield, Spinner, Plasma: a graphic panel's own layer; the preset turns the graphic panel on, as Lamp flash turns on the meter's lamp |

**Phase 2: in the screen.** New engine work, set as the display's own **Screen effects**.

| Group | When | Presets |
|---|---|---|
| Power | the panel opens | Power on (the backlight fades up, then the cells fill from the top), Self-test (a row of solid blocks a moment, as an HD44780 shows before it is set up), Warm up (dim to full over a second, as a VFD), Boot splash (a line of its own typed in and held, then the screen) |
| Change | its words change | Roll digits (only the characters that changed roll in their cells), Flash field (what changed inverts a moment), Type over (what changed is typed again, left to right), Ghosting (the old characters fade, as a slow LCD's), Decode (what changed flickers through other glyphs and settles) |
| Pages | its page changes | Wipe (column by column), Slide (in from the side, a column a step), Blank (a moment's blank between, as a clear), Dissolve (the cells in a scattered order) |
| Backlight | idle, or a message | Dim when idle (to 30% after ten seconds with nothing new; anything new wakes it), Flash on message (twice, as an overlay page comes up) |

A value turned without stopping rolls only the cells that change; Type over and Decode wait for it to
settle. A screen whose glass has no backlight (oled, reflective, drafting) refuses the Backlight
presets with the reason, as a meter's parts refuse what its set does not draw.

**Panels**, each LCD on a palette of its own: Motion and Screens; Power and Backlight; Change, with
knobs that drive what it reads; Pages, with soft keys on the screen.

### As built (2026-11-28)

- **The engine** (`utils/lcdEffects.js`, pure; `LcdDisplayRenderer.svelte` keeps the clock). Every
  way of setting a display up is one grid of characters by the time it is drawn, so the effects act
  there: lines and tokens, zones and pages, a menu, a name being edited, on a character, a segment
  and a graphic panel alike. A frame is characters, a dim and a flash; nothing else.
  - **Power** plays once, from the moment the panel opens in Preview or the plug-in. **Change**
    compares the screen at rest with the last one drawn and plays in the cells that differ, along
    each row's changed run; a row that scrolls is left out, and nothing plays while a name is being
    edited. A change within 180 ms of the last on its row (`QUIET_MS`) is a value being turned: a
    roll, a flash and a ghost play on it, a retype and a decode wait for it to settle. **Page**
    plays from the page last drawn to the new one, as a selector, an overlay or a soft key changes
    it. The **backlight** dims after the set seconds with nothing new (a change of its words or of
    its page wakes it) and flashes twice as an overlay comes up.
  - A graphic panel draws its cells into a bitmap, and a segment cell is segments, so each keeps to
    what a character alone can say: a roll changes at its middle, a flash blanks, a ghost is gone.
  - Only in Preview and the player (`live`), never on the editor's canvas, and not at all under
    reduced motion.
- **The settings** are the Screen tool's new **Screen effects** section (`DisplayEditor.svelte`):
  Power (and the splash's words), Change, Page, Dim After, Dim To, Message Flash. Scripts do not set
  them (`componentCoverage.test.js` says so for each): they are how the display looks, as its
  glass is; a script writes the screen and turns the page, and the effects play on that.
- **The presets** (`utils/lcdPresets.js`): 26, all settings, in the library under **LCD**, after the
  Meter. Three refusals (`lcdScreenRefuses`): a backlight preset on glass with none, a page effect on
  a display with no pages, a message flash on one with no overlay.
- **The panels** (`CE/panels/Components/LCD/`): five, not four. Motion and Screens became a panel
  each, as a graphic panel's layer and a scrolling line want different screens. Each LCD wears one
  of its own palettes, written on it; the panels are Graphite, which designs no display, so no set
  reaches them.
- **Found on the way.**
  - The dim and the flash were first drawn under the characters: the screen is a layer of its own
    (z-index 1), and a layer without one painted beneath it. The check measured the dim and the
    picture showed the words as bright as ever. Both now sit over the screen (z-index 2), as a
    backlight going down darkens what it lights; `lcdEffects.test.js` holds it.
  - A script cannot press SAVE. `set()` gives a momentary button a value, and a key is read by its
    being pressed, so the overlay never came. The panel's script turns Level now and then (to wake
    the idle screen); SAVE is pressed by hand, and the browser check clicks it.
  - At 1600 px the editor's side panel covered SAVE and the click landed on the tree: the check
    runs at 2200, and so does the WebKitGTK one.
  - Recording the GIFs, Type over and Decode never played after a knob was turned by hand. Each
    step of the turn came within 180 ms of the last, so each was skipped, and once the knob
    stopped nothing new came to play on. The script-driven checks had set one value at a time and
    never saw it. Now a row keeps what it said before the turn, and 180 ms after its last step a
    retype or a decode plays once, on everything the turn changed (`settledCells`, `fxSettle`).
    Two hand-turned checks in `lcdShowcase.mjs` hold it, and fail without it.
- **Verified.** `lcdEffects.test.js` (the frames, the change rules, the renderer's wiring) and
  `lcdPresets.test.js` (the catalogue, the refusals, the panels, every caption at 4.5:1 and every
  screen's words on its glass); `browser-checks/lcdShowcase.mjs` in Chromium, 18 checks; and
  `webkitgtk/lcdScreen.js` in WebKitGTK, 9 checks, with pictures: the dark over the characters, the
  flash a screen blend of the backlight's colour, rolling characters clipped by their cells, a page
  caught mid-slide. And in an exported plug-in: Power & Backlight built into the player's
  standalone on Linux, run under Xvfb. As it opened, Power on was dark and Self-test showed its
  row of blocks, then both settled; the idle screen dimmed after ten seconds; a click on SAVE brought
  SAVED up with two pulses of the backlight.

## The Keyboard (2026-11-28)

The owner's seventh component, chosen over the Pixel Display ("go with the keyboard first").

### What it is

- **What it draws** (`editor/KeyboardRenderer.svelte`, geometry in `utils/keyboardLayout.js` over the
  Zone Splitter's key maths). A piano's keys as flat rectangles, whites then blacks over them. A
  held key swaps to the held colour at once: nothing goes down, glows or fades. Keys out of the
  panel's key are shaded, keys a scale lock refuses are drawn dead, and the C keys carry their
  octave (C3, C4).
- **What plays it.** The pointer (a click, a glissando dragged across the keys, latch for a chord
  with one pointer) and the computer keyboard through `ce.keys` with the Keyboard as its target.
  Notes arriving on MIDI in do not light it, though the Chord Pad, the Note Ribbon and the Drum Pads
  echo them; no script command presses a key.
- **What the animation engine reaches.** Only the whole box: Pulse, Pop in and the rest apply (the
  preset adds the Animations section). It has no parts and no value, so nothing reaches a key;
  its states are quiet ones (2026-12-08), so an animation can wait for the pointer over the keyboard.
- **The sets.** Every set but Graphite dresses it (`models/instrumentDesigns.js`): ivory keys
  faintly tinted by the panel, sharps darkened by it, the held colour the set's accent (whichever
  of its accents reads best on the ivory), its case the set's frame round its display window.
  Graphite draws the factory look. No shipped panel has a Keyboard.

### Decided (2026-11-28, the owner)

- **Both phases.** Phase 1 alone is thin; phase 2 is where a keyboard shows what it is.
- **Echo is off unless asked for.** A synth that echoes what is played back to its MIDI out would
  light every key twice. The Echo preset turns it on; it only shows notes, and never sends one.
- **The demo plays in Preview only**, as the Meter's test signal does: never in an exported plug-in,
  and it lights keys without sending a note.
- **The rules carried over:** a preset on something the keyboard does not draw is refused with the
  reason; animations never send (the guard of `noSendWhileAnimating`); under reduced motion an
  effect jumps to its end.
- **Panels:** one a group, each in a set no other component's panel uses.

### The catalogue

**Phase 1: what plays on a keyboard today.**

| Group | Presets |
|---|---|
| Attention | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole keyboard |
| Playing | Latch chords, Scale guide (follows the panel's key, out-of-key keys shaded), Snap to key (quantize), Only in key (refuse): settings |

**Phase 2: in the keys, like hardware.** New engine work: the keys as parts an animation reaches
(the held keys, every key, the whites, the blacks); a held key that goes down and springs back;
triggers on a note played, a note let go and a chord held; Echo of MIDI in, show only; a Demo that
plays in Preview only; note and chord names thrown from the keys.

| Group | Presets |
|---|---|
| Travel | Dip, Spring back, Heavy action, Feather: how a key goes down and comes up |
| Light | Held glow, Velocity colour, Afterglow (a key fades after it is let go), Light guide (a strip of LEDs above the keys lit, as on a light-up keyboard), Rainbow (each note its own colour) |
| Notes in | Echo MIDI in, Demo phrase, Demo chords |
| Words | Note names, Chord names, thrown from the keys |
| Together | Power-on sweep, Scale reveal, Glissando trail, Ripple from the key pressed |

**Panels**, seven, one a group: Attention, Playing, Travel, Light, Notes in, Words, Together.

### As built (2026-11-29)

- **How a key goes down and lights** (`KeyboardRenderer.svelte`, `keyboardLook` in
  `utils/keyboardLayout.js`), drawing only: what a key sends is untouched. Each key is its own
  colour with its light laid over it, shown while it sounds and faded out over the afterglow, so at
  the defaults a key draws exactly as before. A **dip** gives each key a front lip that closes up as
  it goes down and a shadow from the keys behind, eased over its press and release times, a spring
  carrying it past rest on the way up. A glow of the held colour lies over the keys, so a white
  key's reaches past its neighbours; a light guide takes the splitter's header row for its lamps.
  All of it is opacity and transform transitions on SVG elements in an SVG, which WebKitGTK eases
  as Chromium does.
- **Notes it did not play.** Echo reads MIDI in as the Chord Pad and the Note Ribbon do. The Demo
  (`utils/keyboardDemo.js`) is an arpeggio in the keyboard's own key and I–V–vi–IV, each written
  here, not borrowed from a song. It runs on a clock of its own in the preview surface, gated on
  `testSignals` (false in an exported plug-in), and writes the session store and nothing else: not
  `playKeyboardKey`, which sends the note, raises onHit and fans the value out, and not
  `patchControlSession`, which sends the control's device bindings.
- **The keys as parts**, `pianoKey`, `heldKey` and `scaleKey` (Every key, Keys held, Keys in the
  key), not `key`, which is a button's: a button's preset must not find one here. Each key is ranked
  by its place along the keyboard, the key last gone down "the chosen", so the stagger the choice
  group and the meter's lamps use runs low to high or out from the key played.
- **Triggers** `noteOn`, `noteOff` and `chord` (three or more keys down, again as it changes), heard
  from the keys the keyboard shows down, played, echoed or demoed (CanvasControl gives them to the
  player as `signals.keysHeld`). The first frame only learns what is down. Refused on anything but a
  keyboard, with the reason.
- **Words thrown** `note` ("C4", from the top of its key) and `chord` ("Am7", over the keys), named
  by `utils/chordNames.js`: the chord naming moved out of `chordBuilder.js`, which loads the
  instrument host, so the exported player does not have to.
- **Found on the way.** A click on the keyboard's edge played note 0: the splitter's hit test
  answers -1 off the keys, and the preview took -1 for a key (keyboardLayout's `keyboardNoteAt` said
  it returned null). It does now; a unit test holds it, and the browser check, pressing on the edge,
  fails without it. A light guide's lamps would have made it a strip of note-0 buttons.
- **The panels** (`CE/panels/Components/Keyboard/`): seven, one a group, each in a set no other
  component's panel uses (Walnut, Console, Iris, Arcade, Cassette Deck, Brassworks, Kiln). Obsidian
  was first choice for Travel and Flightdeck for Together; Obsidian finishes its panel as light
  glass, under which the light captions could not be read, and Flightdeck's brushed grey left dark
  lettering at about 4.5:1, so both were changed. Playing's panel is in D minor, its keyboards
  following it.
- **Verified.** `keyboardShowcase.test.js` (the look, the demo, the parts, the triggers, the names
  thrown, the refusals, the catalogue, the panels and every caption at 4.5:1);
  `browser-checks/keyboardShowcase.mjs` in Chromium, 11 checks, among them that the demos and an echo
  send nothing; `webkitgtk/keyboardKeys.js` in WebKitGTK, 4 checks, with pictures.

## The Pixel Display (2026-11-29)

The owner's eighth component ("go with the pixel display"), the one the Keyboard went ahead of.

### What it is

- **What it draws** (`editor/PixelDisplayRenderer.svelte` over `editor/LcdGraphicCanvas.svelte`). A
  grid of dots, 128 by 64 unless told otherwise, composed afresh each frame: a layer of its own at
  the back (Wave, Scanner, Rain, Starfield, Spinner, Plasma, or a GIF or sprite sheet), a dithered
  image, and over them the elements an author places by the dot: words of a dozen kinds (a value,
  a name, a percentage, a note, a clock, an icon, a name to edit), bars, sliders and a needle, a
  synth's wave, a scope, an envelope, small animations and pixel art. Pages (layouts) chosen by a
  selector, by an overlay on a change, or by a script. Under the dots a backlight wash, ghosts,
  glass and scanlines; brightness and the backlight can follow a control.
- **What moves already.** Its layer or GIF; bars that ease and hold their peak; the wave and the
  scope; an element that blinks or scrolls a long line; the clock. A page change fades or slides the
  whole screen.
- **What the animation engine reaches.** Only the whole box. The elements are not parts, and
  nothing reaches a dot.
- **Not there.** None of the LCD's Screen effects (power, change, page, backlight). In Preview an
  element with nothing behind it sits at nothing.
- **The sets.** Every set but Graphite dresses it from its display window (`models/displayDesigns.js`:
  OLED, a VFD's glow, phosphor with scanlines, backlit, reflective, drafting). No shipped panel has
  one; the QA panels do.

### Decided (2026-11-29, the owner)

- **Both phases**, and the **Phosphor** group in.
- **The LCD's rules carry over**, in dots: nothing leaves the screen, nothing takes a colour the
  screen does not have, each effect plays once when something happens and settles; only in Preview
  and the plug-in, never on the editor's canvas; under reduced motion, none.
- **The test signal plays in Preview only**, as the Meter's does: never in an exported plug-in, and it
  sends nothing.
- **Panels:** one a group, Power and Backlight sharing one as on the LCD, each in a set no other
  component's panel uses, chosen for its glass.

### The catalogue

**Phase 1: what plays today, as presets.**

| Group | Presets |
|---|---|
| Attention | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole display |
| Screens | Wave, Scanner, Rain, Starfield, Spinner, Plasma, Colour plasma: its own layer |
| Pages | Fade, Slide: as its page changes |

**Phase 2: in the dots.** New engine work, set as the display's own Screen effects.

| Group | When | Presets |
|---|---|---|
| Power | the panel opens | Power on (the backlight, then the rows from the top), Self-test (every dot lit a moment), Warm up (dim to full, as a VFD), CRT on (a line opens out to the screen), Boot splash (words of its own typed in and held) |
| Change | an element's words change | Roll (only the characters that changed roll up a dot at a time), Flash (inverse a moment), Type over, Ghosting (the old dots fade), Decode, Dissolve (the changed dots in a scattered order) |
| Pages | its page changes | Wipe, Blank, Dissolve, Pixelate (coarse to fine), Cascade (its elements arrive one after another) |
| Elements | every element | Marquee, Blink, Smooth bars, Peak hold, Slide in, Bounce in, Test signal |
| Phosphor | always | Afterglow (a dot fades as it goes out: trails behind a needle or a scope), Refresh roll (a brighter band rolls down, as a filmed tube), Burn-in (dots lit a long while stay faintly when they go out) |
| Backlight | idle, or a message | Dim when idle, Flash on message |

**Panels**, seven: Attention (Atlas), Screens (Field), Elements (Prism Cap), Power & Backlight
(Helix), Change (Obsidian), Pages (Ladder), Phosphor (Digital Grid).

### As built (2026-11-29)

- **The engine** (`utils/pixelEffects.js`, pure). A Pixel Display is one frame of dots by the time
  it is drawn (`editor/LcdGraphicCanvas.svelte` composes it, a palette index a dot), and each
  element's words are a bitmap of their own before they are stamped in, so the effects act there and
  every element of every kind gets them. The canvas keeps their clock, running only while one plays,
  and says what plays on itself (`data-px-fx`, `-lit`, `-glowing`, `-sig`) for the checks to read.
  - **Power** plays from the first frame painted after the panel opens, not from the moment Preview
    begins: WebKitGTK under software rendering took half a second to paint the first frame, and a
    450 ms fade timed from before it was over before it was seen. Until then the screen is held
    where the effect starts, dark or at its first frame. The dims and the message's flash are layers
    over the glass (a backlight going down darkens what it lights), named by class: Svelte scopes a
    keyframes' name, so an inline `animation:` reached nothing and the first build's dark layers
    never lifted.
  - **Change** finds a character from the dots: the columns where the element's old and new words
    differ, widened to the columns both leave blank, which is where one glyph ends. Only those roll,
    flash, retype, ghost, scramble or dissolve; a line that scrolls and a name being edited play
    nothing. The LCD's turn rule holds: a retype, a decode and a dissolve wait 180 ms for a value
    turned without stopping to settle, then play once from what it said before the turn. A retype
    blanks a step first, so a single changed character is typed over too (the first build showed it
    at once, which the unit test caught).
  - **Page**: wipe, blank, dissolve and pixelate on the dots, from the frame last drawn. Fade and
    Slide stay the screen's CSS transition, as they were; a dot page effect takes over from them.
    Cascade, and the Arrive setting (slide in, bounce in), play in the renderer, on the elements,
    each in its turn by paint order, as a page shows and as the panel opens.
  - **Phosphor** is kept from frame to frame (`createPhosphor`): when each dot went out and in what
    colour. Afterglow fades it over its time and needs the next frame soon; a dot lit three seconds
    or more leaves a mark at 22% that heals over fifteen, redrawn only every 150 ms. Refresh roll is
    a band of the lit colour blended over the glass.
  - **Every element** settings (`scrollAll`, `blinkAll`, `smoothAll`, `peakAll`) reach elements the
    display gets later too, and any element's own setting still works.
  - **The test signal** is the Meter's (`meterTestLevel`), each element 1.37 s behind the one
    before; words with nothing behind them step to a new reading every 1.2 s. The preview surface
    sets `__testSignal` only where `testSignals` is on, which the exported player's is not.
- **The settings** are the Screen tool's **Screen effects** and **Every element** sections. Scripts
  do not set them (`componentCoverage.test.js` says why for each): a script writes the elements and
  turns the pages, and the effects play on that.
- **The presets** (`utils/pixelPresets.js`): 42, in the library under **Pixel Display**, after the
  Keyboard; 14 play on what was there (Attention, Screens, Fade, Slide) and 28 on the new engine.
  Refused, with the reason: the LCD's three (no backlight, no pages, no overlay), and a change of
  words with no words, Smooth bars and Peak hold with no bars, Marquee with no text given a width,
  the test signal where every element has a source.
- **The panels** (`CE/panels/Components/Pixel Display/`): seven, in Atlas, Field, Helix, Floating
  Halo, Ladder, Prism Cap and Digital Grid. Change was to be Obsidian: its glass finishes the panel
  mid-grey (#737477), where no caption colour reaches 4.5:1, so it took Floating Halo, the same OLED
  screen with a panel that holds its colour.
- **Found on the way.**
  - The first build of the panels shipped scripts with empty lists: the script was written when the
    panel's options were, before the tiles had made the knobs it turns, so every script turned
    nothing, and the Change panel never changed. A script is now made after the tiles, and
    `pixelPresets.test.js` checks every name a script calls is on its panel.
  - A wave's dot count never changes as it rolls, nor a peak marker's as it falls: the browser
    check reads a frame's signature, not its count of lit dots, to see them move.
- **Verified.** `pixelEffects.test.js` (the frames, the change rules, the arrivals, the phosphor,
  the test signal, the wiring) and `pixelPresets.test.js` (the catalogue, the files, the refusals,
  the panels, every element on its screen, every caption at 4.5:1); `browser-checks/pixelShowcase.mjs`
  in Chromium, 23 checks; `webkitgtk/pixelScreen.js` in WebKitGTK, 6 checks, with pictures: Power on
  held dark until painted and then lifted, the self-test's every dot, a message's flash and the
  refresh band blended over the glass, the six changes, a wipe and a pixelation, the afterglow's
  trails and a page burnt in behind the next.

## The Envelope (2026-11-29)

The owner's ninth component ("go with the envelope"), chosen from the Envelope, the XY pad, the
pitch and mod wheels and the step sequencer as the richest drawn control left.

### What it is

- **What it draws** (`editor/EnvelopeRenderer.svelte`, geometry in `utils/envelopeLayout.js`). A
  curve through breakpoints, each segment its own shape (linear, exponential, log, S, hold), over a
  grid and a fill, its points as dots, a dashed line at the sustain point, an optional loop region
  and an optional playhead, a dot and a line. A **linked** graph (GAIA's) takes its points from the
  A, D, S and R faders it names (`utils/linkedEnvelope.js`), letters them, and a drag moves the fader.
- **What moves already.** Only the playhead, and only while a control's value moves it
  (`phaseSourceId`): the envelope has no clock. Its points are dragged in Preview. A script hears
  `onStage` (attack, release, end) as the playhead crosses one.
- **What the animation engine reaches.** Only the whole box: no parts, no value; its states are
  quiet ones (2026-12-08), Dragging among them, so an animation can wait for a point being dragged.
- **The sets.** Every set colours it from its tokens (`models/controlSetCoverage.js`: the line in
  the accent, the fill in the field, the points in the cap colour, the sustain in the range colour,
  the playhead in the hot accent) and gives it a line width and point size. GAIA's nine graphs are
  linked to its faders; AN1x has its own; every set's starter panel has one.

### Decided (2026-11-29, the owner)

- **Both phases.**
- **Run on notes listens to the panel's own note controls and to MIDI in**, shown and never sent,
  and only where the setting is on: off unless asked for, as the Keyboard's Echo.
- **GAIA and AN1x are left as they are**; the showcase panels carry the new behaviour.
- **The rules carried over:** drawing only, never a value or a message sent (`noSendWhileAnimating`
  holds it); the Demo in Preview only, never in an exported plug-in; under reduced motion, an effect
  jumps to its end; a preset on what the envelope cannot show is refused with the reason.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole envelope |
| Play | 2 | Run on notes (attack and decay as a note starts, held at the sustain point, released as it ends, at the envelope's own times), Demo (notes in Preview), Loop while held, Legato |
| Trace | 2 | Comet (a fading trail along the curve), Glow dot, Level lines (to both axes), Sweep fill (the fill lit up to the playhead) |
| Stages | 2 | Light the stage (the segment playing), Point pulse (as each is passed), Sustain breath (while held), Stage names (thrown from their point) |
| Shape | 2 | Morph (a new shape eased into), Ghost (the old shape fading), Draw on (as the panel opens), Points in (one after another) |
| Edit | 2 | Grow under hand, Drag readout (time and level beside the point), Guides (to the axes while dragging) |

**Panels**, six, one a group: Attention (Balance), Play (Spool), Trace (Gemstone), Stages
(Crown), Shape (Tessera), Edit (Lever Dial).

### As built (2026-11-29)

- **The engine** (`utils/envelopeMotion.js`, pure). A voice per envelope: the notes held, when the
  note began, when it was let go. A fresh note starts it again from the beginning (with Legato, only
  from silence); the last one let go releases it from where it was, or from the sustain point if it
  had not reached it, as the level does. Held, the playhead runs at the envelope's own speed (`timeMax`
  is its width) and waits at the sustain point, or goes round the loop region it marks (or its first
  point to the sustain point) with Loop while held. Without a sustain point it runs to the end and
  stops. A segment's stage is its point's own name on a linked graph, else its shape: rising is
  attack, flat at nothing a delay, flat at a level a hold, falling a decay, past the sustain point the
  release. The Demo holds a long note to the sustain point with a second note over it (so Legato
  shows), a rest for the release, a short note let go early, and a rest, timed by the envelope's own
  times.
- **Where it runs.** In the preview surface (`editor/PanelPreviewSurface.svelte`), so the exported
  player runs it too: the notes held are the panel's keyboards (played, and their demos) and MIDI in,
  and the Demo only where `testSignals` is on, never in a plug-in. A clock runs while an envelope plays
  or a demo waits for its next note, and stops itself. Nothing is written to a session a binding sends
  from. Its own run takes the playhead (drawn only while it runs) and raises `onStage` with the stages
  above and `end`; driven by another control, it raises what it did before.
- **The drawing** (`editor/EnvelopeRenderer.svelte`). A comet's tail from the playhead's last
  320 ms; a glow as a radial gradient; level lines and the level; the fill swept to the playhead
  through a clip path. The segment playing lit, a ring pulsing out from a point passed, the sustain
  line and point breathing while held, a stage's name thrown, stacked clear of any still showing
  (a delay or a hold lasts a moment, and its name was drawn on the next one's). A morph mixes the curve sampled at 96
  places, eased out; a ghost is the line last drawn, held 300 ms and faded over 700. Draw on is a dash
  offset on a path of length 1 (`pathLength`); Points in scale each point about its own centre
  (`transform-box: fill-box`); both from the first painted frame, held at the start until then. Under
  the hand, the point pointed at and the one dragged grow, the readout is its time in ms and level in
  per cent (a linked graph's stage value), and guides go to both axes. All of it only with `live` (in
  Preview and the player), and none of it under reduced motion but the playhead.
- **Its own run's playhead** is drawn over the points and a size larger, with a dark edge: it waits
  on the sustain point, and was lost under it.
- **Refused, with the reason:** a trace on an envelope that draws no playhead; a stage on one that
  does not run; Sustain breath and Loop while held on one with no sustain point; the edit aids on one
  whose points cannot be dragged.
- **Trace moved from Laboratory to Gemstone.** Laboratory finishes its panel in a hammered metal, a
  live filter that WebKitGTK re-runs under anything that moves over it: the panel painted at 2 frames
  a second in Preview with four envelopes running, 60 with no finish. The finish's cost is its own
  matter, raised separately; the showcase should move.
- **Checked by** `test/envelopeMotion.test.js` (the voice, the stages, the demo, the shapes),
  `test/envelopePresets.test.js` (the catalogue, files, refusals, panels, captions at 4.5:1);
  `browser-checks/envelopeShowcase.mjs` in Chromium (24 checks, in runAll), and
  `webkitgtk/envelopeMotion.js` in WebKitGTK (7 checks, run by hand through `meterButtonParts.py`).

## The XY pad (2026-11-29)

The owner's tenth component ("Xy pad"), after the Envelope.

### What it is

- **What it draws** (`editor/JoystickRenderer.svelte`, geometry in `utils/joystickLayout.js`). A pad
  inset 8 px in its box, a grid, a crosshair through the puck, a mark and a letter (or a name) at
  each corner, and an optional line trail. It sends X and Y and the four corners' bilinear blends
  (`joystickPortValues`), each a port a binding can take, and can spring back to the middle on release.
- **What moves already.** The puck under the hand, the glide back, the line trail.
- **What the animation engine reaches.** Only the whole box.
- **A fault it had.** Each corner's letter was drawn 3 px in and its mark 5 px in: the letter sat on
  its mark.

### Decided (2026-11-29, the owner)

- **Both phases, and the corner fix.**
- **The Demo moves the drawn puck only**: never a value, never a message, in Preview only and never
  in an exported plug-in. A hand takes the puck over; let go, it stays where the hand left it for a
  moment (1.5 s) and the demo eases back in from there.
- **No elastic return.** The spring back stays the glide it was; Settle is drawn, not sent.
- **The rules carried over:** drawing only (`noSendWhileAnimating`); under reduced motion nothing
  moves but what a hand moves, while what is information (the readouts) still shows; a preset on
  what the pad cannot show is refused with the reason.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole pad |
| Puck | 2 | Grow under hand, Touch ripple, Held glow (breathing while held), Stretch (along a fast move), Settle (a bounce as it comes to rest) |
| Trail | 2 | Comet, Ribbon, Dots, Echo, Ink: kept by time, not by count |
| Field | 2 | Lit grid (the lines near the puck), Grid ripple (from a touch), Quadrant tint, Draw on (as the panel opens) |
| Corners | 2 | Corner weights (each mark grown by its share of the blend), Nearest corner (lit, its name thrown as it changes), Blend readout (in per cent) |
| Readout | 2 | Coordinates (beside the puck), Rulers (where the crosshair meets the edges), Values thrown (as the hand lets go), Axis names (its own, else what X and Y are bound to) |
| Demo | 2 | Circle, Figure eight, Scribble: in Preview, never in a plug-in |

**Panels**, seven: Attention (Compact Rack), Puck (Saddle), Trail (Recessed), Field (Chicken
Head), Corners (Fan), Readout (Leatherbound), Demo (Laboratory). The pads that show what moves have
a demo of their own; the ones under the hand wait for it.

### As built (2026-11-29)

- **The motion** (`utils/joystickMotion.js`, pure): the demo's paths, kept between 0.1 and 0.9 of
  the pad (the circle and the eight come round every 4.2 s), and how a hand takes one over; a trail
  kept by age (a comet 850 ms, ink 4 s, at most 240 points); the puck's stretch (along its way, up to
  1.45, keeping its area) and its settle; rings, glows and thrown words by time; the corner shares,
  the same numbers the ports send; and the axes' names: its own (`xName`, `yName`), else the bound
  parameter's or the CC's, else X and Y.
- **Where it runs.** The renderer keeps its own clock while something of it moves, and only with
  `live` (in Preview and the player). The preview surface tells it what the hand is doing
  (`__held`, `__hover`) and whether a demo may run (`__testSignals`, off in a plug-in). What it
  draws is `shownPos`, the demo's or the hand's: the value the ports send is the hand's and nothing
  else's, so a demo writes nothing (`joystickShowcase.mjs` binds a pad's X and counts the writes).
- **The drawing.** Draw on is a dash offset on paths of length 1 (`pathLength`), the frame first,
  then the lines one after another, the crosshair, and the puck popping in. The grid ripple is the
  grid redrawn through a mask filled with a radial gradient, both in user space; the held glow a
  radial gradient. Ink, comet and ribbon are segments whose width and opacity fall with age; dots are
  dropped 9 px apart; echoes are the puck where it was, 70 ms apart. The coordinates sit beside the
  puck where there is room and never off the pad; the axis names go along the top and down the right
  edge, the rulers along the bottom and the left.
- **The corners, fixed.** The marks stay 5 px in; the letters are set in past the largest the mark
  can grow (Corner weights grows it to 7, Nearest corner by 1.5 more).
- **Refused, with the reason:** the corner presets on a pad that hides its corners; Lit grid and
  Grid ripple on one with no grid; what a hand starts (Grow under hand, Touch ripple, Held glow, Grid
  ripple, Settle, Values thrown) on one that cannot be moved; Stretch on one that neither a hand nor a
  demo moves.
- **Trail moved from Obsidian to Recessed.** Obsidian finishes its panel in glass, which lightens
  it to about #737477: no caption colour reaches 4.5:1 on both that and the pads, so the set moved.
- **Its shadows are cast, not filtered.** A pad redraws itself every frame while it moves, and
  WebKitGTK re-ran the set's shadow and bevel filter over the whole of it each time: the Demo panel
  (Laboratory, three pads) painted 13 frames a second, Readout (Leatherbound) 17. The filter's paints
  depend on its source's alpha alone, and a pad's alpha is its background's shape and its own
  rectangle, which do not move; so they are cast from a still silhouette of those
  (`utils/shadowCast.js`, `components/ShadowCast.svelte`), outer under and inner over, and drawn
  once into bitmaps as the material's light is. Cast from live filtered silhouettes it was still 15:
  WebKit repaints whatever overlaps what moves, a still filtered layer included. With the bitmaps,
  62 on Demo, Readout, Corners and Field; Trail, five pads drawing their trails under no shadow at
  all, 54 to 59. In Chromium a pad matches the live filter to a corner pixel's
  antialiasing (at most 10 pixels a pad more than 16 levels off, a mean of 0.012 levels): the live
  filter's source stacks several half-covered edge pixels there, the silhouette one. Only the XY pad
  casts today; the meter, the LCD and the envelope also redraw themselves, and are candidates.
- **Found, not changed:** a multi-port source's fan-out (the XY pad's, the Macro's, the Orbit's)
  sends only device-parameter bindings, so a MIDI CC bound to a port is never sent.
- **Checked by** `test/joystickMotion.test.js` (the motion as numbers), `test/joystickPresets.test.js`
  (the catalogue, files, refusals, panels, captions at 4.5:1), `test/shadowCast.test.js` (when a pad
  casts, and from what); `browser-checks/joystickShowcase.mjs` in Chromium (in runAll), and
  `webkitgtk/joystickMotion.js` in WebKitGTK (16 checks and the frame rates, run by hand through
  `meterButtonParts.py`).

## The Step Sequencer (2026-11-29)

The owner's eleventh component, after the XY pad, chosen from the step sequencer, the pitch and mod
wheels, the drum pads and the crossfader.

### What it is

- **What it draws** (`editor/StepSequencerRenderer.svelte`, geometry and the walk in
  `utils/stepSequencerLayout.js`). Tracks down, steps across: a lit cell in its track's colour, its
  velocity as its opacity; a heavier line every so many steps; a muted track dimmed; and, while it
  runs, a translucent column behind the step playing. A set may shape the cells (porthole, petal, its
  own "physical" pads); the seven sets the showcase uses all do.
- **What moves already.** Only the playhead, and only while **Running**: the preview surface walks it,
  at its own tempo or the transport's, forward, reverse, ping-pong or random, sends each step's notes
  and raises `onStep` and `onCycle`.
- **What the hand could do.** Nothing in Preview: the pattern was edited in the inspector and the
  Designer only. No script verbs either.

### Decided (2026-11-29, the owner)

- **Both phases.**
- **A drawn-only Demo**: the playhead walks the pattern by itself in Preview, sends no note, fires no
  step and raises no `onStep`, never in an exported plug-in. Running still plays for real, and its
  playhead takes over. The showcase walks by the Demo, so opening it sends nothing.
- **Hand editing in Preview and the player**, as the Phrase's: a click switches a step, a drag paints
  a run (begun on a lit step, it rubs them out). **Editable**, on by default, turns it off.
- **The rules carried over:** drawing only (`noSendWhileAnimating`); under reduced motion nothing
  walks by itself and nothing flashes, while what is information (the step, bar and beat, velocity as
  height) still shows; a preset on what the sequencer cannot show is refused with the reason.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole sequencer |
| Playhead | 2 | Line (in place of the column), Glide (slides to the next step), Comet (the steps just played fading), Ring (an outline round each cell of the step) |
| Trigger | 2 | Flash, Pop, Ripple (a ring from each lit cell), Decay (over the note's length), Row light (the name of each row that plays) |
| Grid | 2 | Beat flash (the beat lines as they are reached), Downbeat (step one marked, glowing as it comes round), Cycle sweep (a wash across as it starts again), Velocity as height |
| Words | 2 | Step count, Notes thrown (by name, from their cells), Bar and beat (bar.beat.step, as a DAW counts) |
| Edit | 2 | Step pop (a step switched pops, or shrinks away), Paint trail (the run painted stays outlined) |
| Demo | 2 | Run |

24 presets: the proposal said 28, a sum of the same table got wrong. Grid's beat preset is **Beat
flash**, as Attention already has a Beat pulse and the two would share an id.

**Panels**, seven: Attention (Concave Studio), Playhead (Deep Flute), Trigger (Castellated), Grid
(Turret Stack), Words (Pinstripe), Edit (Coin Edge), Demo (Flightdeck, its panel lightened, as its
brushed metal finishes darker than a caption reads on). The seven sets no other component's panel
used and a caption could be read on; Obsidian was the eighth. Each sequencer plays a groove of its own;
Words plays a bass line on a root, a fifth and an octave, so its names read as notes. The Demo panel
walks Run three ways (forward, ping-pong, random), with rings: its set's shaped cells hide the column
playhead but for their gaps. Velocity as height keeps square cells against Turret Stack's shaped ones
(`Core.setOverrides`).

### As built (2026-11-29)

- **The motion** (`utils/stepSequencerMotion.js`, pure): the Demo's walk from its own tempo and
  direction, as the real run walks (ping-pong turning without repeating its ends; random from a walk
  drawn once per number of steps, a step 1 to n-1 places on, never the same twice); when it comes
  round; the glide between neighbours (a wrap or a random step jumps); the comet over four steps;
  each effect by time; the readouts' words; and which cells a pattern change switched.
- **Where it runs.** The renderer keeps its own clock while it walks or something fades, only with
  `live` (Preview and the player). It reads the real run's `__position` or walks the Demo itself, and
  remembers, by step, when each played: what flashes, pops, rings and lights is what the step played
  had lit, on tracks not muted. The preview surface tells it whether a Demo may walk (`__testSignals`)
  and nothing more; the hand's toggles are the pattern written whole, read from the control as it is
  now, so a run painted in one drag never undoes its own first step.
- **The drawing.** Flashes, ghosts and outlines over a cell are drawn in the cell's own shape; a pop
  scales the cell's group about its centre; a ripple is a ring from its centre. Step count and bar and
  beat sit in the lane of track names, at its top and foot (over the grid's corner when there is no
  lane). `data-seq-step`, `data-seq-demo` and `data-seq-pop` say what it draws, for the checks.
- **Refused, with the reason:** Step pop and Paint trail on a sequencer that is not Editable;
  Velocity as height on shaped cells; Beat flash where there are no beat lines. Nothing is refused for
  a sequencer's being stopped: Running is as often switched on by its port as saved.
- **Its shadows** are cast from a still silhouette as the XY pad's are (`CanvasControl`), where its
  background paints its box opaque. The showcase's panels measured filter none of it live.
- **WebKitGTK, measured:** Demo, Words and Edit 62 frames a second, Grid 59 to 61, Playhead 41 to
  50, Trigger 23 to 29. The cost is the sets' shaped cells: each draws its own shadow through an SVG filter
  (`PhysicalCell.svelte`), 240 on the Trigger panel, and WebKit re-runs every one a flash or a pop
  overlaps; without them, 51 and 62. Drawing each shape's shadow once, as the panel finish and the XY
  pad's shadows are, is the answer, raised separately: it is the cells' own, and the drum pads and
  chord pads share it.
- **Found, not changed:** the real run treats its first step from stopped as coming after the last,
  so reverse and ping-pong begin their first pass on the second-to-last step.
- **Checked by** `test/stepSequencerMotion.test.js` (the walk, the effects, the words, the edits as
  numbers) and `test/stepSequencerPresets.test.js` (the catalogue, files, refusals, panels never
  Running, captions at 4.5:1); `browser-checks/stepSequencerShowcase.mjs` in Chromium (in runAll),
  the Demo sending nothing to a wired synth and Running sending; and `webkitgtk/stepSequencerMotion.js`
  in WebKitGTK (6 checks and the frame rates, run by hand through `meterButtonParts.py`).

## The pitch and mod wheels (2026-11-30)

The owner's twelfth component, after the Step Sequencer, chosen from the pitch and mod wheels, the
drum pads, the crossfader and the chord pad and arp.

### What it is

- **What it draws** (`editor/RibbonRenderer.svelte`, geometry in `utils/ribbonLayout.js`). The two
  wheels are the Ribbon control in its wheel style, flat or realistic (`wheel3d`, its ridges rolling with
  the value): the pitch wheel bipolar and sprung to the centre, the mod wheel latching where it is left.
  The plain touch strip is the same control. A notch at the value, a centre line on a bipolar wheel, a
  glow while held, an optional readout and label.
- **What moves already.** The wheel under the hand and its spring back to rest (the shared spring,
  `utils/returnToRest.js`). The animation engine reaches the whole box.

### Decided (2026-11-30, the owner)

- **Both phases**, as proposed.
- **On the touch strip where they fit.** What turns a wheel (Rolling ridges, Lift) is refused on it;
  the rest play on it.
- **Sets reused**, each once among the wheel panels: every set had a showcase panel already (the two
  left were Obsidian, whose glass defeated caption contrast, and the retired Bellows). The rule for the
  wheels is that no two of their panels share a set.
- **The rules carried over:** drawing only, the Demo in Preview only and never in a plug-in, a hand
  taking it over; under reduced motion nothing moves, and what shows the value still does; a preset on
  what the wheel cannot show is refused with the reason.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole wheel |
| Wheel | 2 | Rolling ridges (a flat wheel's surface turns), Settle (a sprung wheel shudders arriving at rest), Lift (it rises while held), Detent tick (light passing the centre) |
| Light | 2 | Bend light (by how far from rest), Fill rail (beside it, to the value), Centre lamp (lit at rest), LED ladder |
| Readout | 2 | Semitones (of a bend range, ±2 by default), MIDI value (0–127, or a bend of ±8192), Values thrown (as the hand lets go) |
| Trace | 2 | Bend arc (beside it, from rest), Echo (the notch where it was), Ticks (a semitone apart, the nearest lit) |
| Demo | 2 | Vibrato, Swell, Sweep |

**Panels**, six: Attention (Classic Poly), Wheel (Ladder: its wheels are flat, which Rolling ridges
turns), Light (Performance), Readout (Workstation), Trace (Modern Flat), Demo (Precision). A tile is a
pair, a pitch wheel and a mod wheel wearing the same preset, or the pitch wheel alone where the mod
wheel refuses it (Settle, Centre lamp, Detent tick, Semitones). Most move by a Demo of their own; what
plays under the hand (Settle, Lift, Values thrown) and the lamp wait for it.

### As built (2026-11-30)

- **The motion** (`utils/wheelMotion.js`, pure): where a wheel rests (its spring's rest, null for a
  latching one); the Demo's paths (a vibrato that swells in and out about the centre, a swell, a sweep)
  and how a hand takes one over and gives it back after a pause, eased in from where the wheel is; the
  readout's words; the settle, the detent and the lift by time; the ticks, the LEDs and the echoes.
- **Where it runs.** The renderer keeps its own clock while the Demo runs or something fades, only in
  Preview and the player. What it draws is the Demo's value or the hand's, and what the ports send is
  the hand's alone (`wheelShowcase.mjs` binds a wheel's value and counts the writes). The preview
  surface tells it whether a Demo may run (`__testSignals`).
- **The drawing.** The rail, the lamp, the LEDs, the arc and the ticks sit in the 8 px either side of
  the wheel; the lift scales the wheel's body about its centre; the settle shakes the notch; the readout
  says its unit wherever it shows, the canvas included, as the readout always has, and the bend range
  is the readout's, not the synth's.
- **Refused, with the reason:** Settle, Centre lamp and Detent tick on a wheel with no spring;
  Semitones on one that does not bend both ways; Rolling ridges and Lift on a flat strip, and Rolling
  ridges on the realistic wheel, which rolls already; Lift and Values thrown where no hand can move it.
- **Its shadows are cast, not filtered,** as the XY pad's and the Step Sequencer's are, where its
  background paints its box opaque. Before, WebKitGTK re-ran the sets' shadow filters over the wheels as
  they moved: the Light panel drew 6 frames a second, 52 without them. With the casts, Readout 62,
  Wheel 44 to 51 (Ladder's wheels have no opaque background, so its filter stays), Trace 47, Light 46,
  Demo 44.
- **Checked by** `test/wheelMotion.test.js` and `test/wheelPresets.test.js`;
  `browser-checks/wheelShowcase.mjs` in Chromium (in runAll), the Demo silent to a bound parameter and
  the hand writing it; and `webkitgtk/wheelMotion.js` in WebKitGTK (6 checks and the frame rates, run by
  hand through `meterButtonParts.py`).

## The Drum Pads (2026-11-30)

The owner's thirteenth component, after the pitch and mod wheels, chosen from the drum pads, the
crossfader and the chord pad and arp.

### What it is

- **What it draws** (`editor/DrumPadsRenderer.svelte`, geometry in `utils/drumPadLayout.js`). A grid
  of fixed-note pads, the General MIDI kit by default (sixteen from the kick), pad 1 at the bottom left
  as on hardware: each pad's drum name, its note, an accent stripe, the choke group's digit and the roll
  marker; a pad sounding is lit in the hit colour; a header with the map and the last hit.
- **What moves already.** A pad lit while it sounds (held, a one-shot's gate, a toggle latched), its
  choke group cutting it, a roll restriking it, a flam's grace note, the corners' accents and ghosts,
  and the outline of a note echoed from the MIDI input. The animation engine reaches the whole box.

### Decided (2026-11-30, the owner)

- **Both phases**, the catalogue as proposed.
- **The rules carried over:** drawing only, the Demo in Preview only and never in a plug-in, a hand
  taking it over; under reduced motion nothing moves, and what is information still shows; a preset on
  what the grid cannot show is refused with the reason; no two of its panels share a set.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole grid |
| Strike | 2 | Flash (lights white and fades), Ripple (a ring from where it was struck), Press (sinks under the hit, springs back), Splash (light spills onto its neighbours) |
| Light | 2 | Velocity light (a held pad as bright as it was struck), Afterglow (warm a moment after), Heat (warms by how often, and cools), Choke snuff (a pad its choke group cuts pinched out) |
| Roll | 2 | Roll strobe (each restrike strobes), Flam (the grace note a ghost before the hit) |
| Words | 2 | Name thrown, Velocity thrown, Header ticker (the last hit slides in) |
| Demo | 2 | Rock, Breakbeat, Four on the floor |

**Panels**, six, each tile a four by four GM kit: Attention (Tolex), Strike (Console), Light (Backlit),
Roll (Machined), Words (Carbon), Demo (Neon), sets whose pads are square, as a drum machine's are, each
with a face of its own. All but Attention strike a groove of their own; the Light grids take their
velocity from where a pad is struck, the Roll Strobe grid's closed hat rolls while held, and the Flam
grid's lower-left corners flam, so a hand can play what the Demo shows.

### As built (2026-11-30)

- **The motion** (`utils/drumPadMotion.js`, pure): a strike's flash, ring, press and splash by time; the
  light by velocity, the afterglow, the heat that builds and cools, the snuff; a roll's strobe and a
  flam's ghost; the words thrown and the ticker; and the Demo: three grooves of two bars of sixteenths,
  each with accents, ghost notes, a roll, a flam and an open hat a closed one cuts, their drums found on
  the grid by General MIDI note or, where none is there, by place.
- **Where the strikes come from.** The preview surface numbers each strike it plays (a hit, a roll's
  restrike, a flam's grace note, a pad its choke group cut), with how hard and where on the pad
  (`DrumPads.__strikes`), for grids with motion only; the renderer draws each once, by its number. The
  Demo's strikes are made in the renderer from the groove and drawn the same way, its open hats cut by
  its closed ones through the grid's own choke groups; none of them reaches the surface, so none is
  sent (`drumPadShowcase.mjs` wires the MIDI out and counts no note through the Demo, then the kick's
  note when a hand strikes it). A hand's strike stops the groove; two seconds after the last, it plays
  again from its start. The preview surface tells the renderer whether a Demo may play
  (`__testSignals`).
- **The drawing.** Each light is laid over its pad in the pad's own shape (a rectangle, a chamfer, or
  the set's form), a press scales the pad and its words about its middle, a ring and a thrown word go
  over every pad, and the ticker slides inside a clip with an id of its own (`$props.id()`): the editor's
  canvas draws the same control, and a shared id resolved to the canvas's hidden copy, so nothing was
  clipped. With Velocity light a held pad is drawn unlit with the hit colour over it at its strength,
  so a ghost note is dim; the Demo holds a struck pad lit for 90 ms, and a drum that rings (an open
  hat, a cymbal) for 420 ms unless something cuts it.
- **Refused, with the reason:** what a strike shows on a grid no hand may play and no Demo strikes;
  without a Demo, Roll strobe where nothing rolls (a pad or a corner, and not a one-shot grid), Flam
  where no corner flams, Choke snuff where no two pads share a choke group, and Velocity light where
  every strike is as hard as the next; Header ticker where the header is hidden. The Demo rolls,
  flams, chokes and accents of its own, so with one, only the header is asked for.
- **Its shadows are cast, not filtered,** as the wheels' are, where its background paints its box
  opaque. In WebKitGTK every panel draws 62 frames a second in Preview, its grooves playing.
- **Checked by** `test/drumPadMotion.test.js` and `test/drumPadPresets.test.js`;
  `browser-checks/drumPadShowcase.mjs` in Chromium (in runAll), the Demo silent on the MIDI out and a
  hand's strike sent, a roll held by hand sending its restrikes; and `webkitgtk/drumPadMotion.js` in
  WebKitGTK (9 checks and the frame rates, run by hand through `meterButtonParts.py`).

## The Crossfader (2026-11-30)

The fourteenth component. The owner said "next components" after the Drum Pads; the Crossfader was the
simplest of the three left from the last choice (with the chord pad and arp), so it came first, with the
catalogue below as I proposed it and the rules carried over.

### What it is

- **What it draws** (`editor/CrossfaderRenderer.svelte`, geometry and gains in `utils/crossfaderLayout.js`).
  A groove, filled with the A side's colour up to the handle and the B side's after it, a centre detent
  line, the handle in one of five shapes, the two sides' names and, if asked, a bar for each side's gain
  under the fader's curve (equal power, linear or sharp).
- **What moves already.** The handle under the hand, snapping into the centre detent, and its spring
  back to rest (the shared spring, `utils/returnToRest.js`). The animation engine reaches the whole box.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole fader |
| Handle | 2 | Lift (grows while held), Detent snap (a tick of light through the centre), Settle (shudders arriving at its spring's rest), Scratch trail (ghosts where it was) |
| Blend | 2 | Side glow (each end lit by its gain), Gain meters (the fader's own bars), Blend wash (the two colours across it), Cut flash (a flash as it reaches an end) |
| Words | 2 | Percent, Decibels (each side's gain under the curve), Side thrown (a side's name as it is cut to) |
| Demo | 2 | Sweep, Cuts, Drift |

**Panels**, five: Attention (Graphite), Handle (Chrome), Blend (Aerospace), Words (Phosphor), Demo
(Gimbal Ring), sets whose A and B sides are two colours, so the blend shows. Most move by a Demo of their
own; Lift and Settle wait for a hand (Settle's fader springs to the centre).

### As built (2026-11-30)

- **The motion** (`utils/crossfaderMotion.js`, pure): where it rests, by its spring (none for a fader
  that latches, the default); the Demo's paths (a sweep resting at each end, cuts slammed between the
  ends in time, 18 ms each as a hand's are, a drift that never reaches an end) and how a hand takes one
  over and gives it back after a pause, eased in from where the handle is; the lift, the snap, the settle
  and a cut by time; the trail; the readout's words, decibels under the fader's own law.
- **Where it runs.** The renderer keeps its own clock while the Demo runs or something fades, only in
  Preview and the player. What it draws is the Demo's mix or the hand's; what its ports send is the
  hand's alone (`crossfaderShowcase.mjs` binds a fader's mix and counts the writes). The preview surface
  tells it whether a hand holds it (`__held`) and whether a Demo may move it (`__testSignals`).
- **The trail.** A cut crosses the whole track between two frames, so ghosts at the frames alone were
  two handles, not a streak: the trail keeps the sample a jump starts from (it thinned it away at first)
  and fills the path between with ghosts a fixed step apart. WebKitGTK's check caught it, where
  Chromium's happened to sample a slower move.
- **Detent snap** fires as the handle passes the centre, not only as it lands in it, as the wheels'
  detent tick does: a Demo sweeping through the centre shows it too.
- **The handle's parts stay the svg's own children.** The lift first scaled a group round them, and the
  component behaviour harness, which finds the handle as the svg's last rect, read the gain bars instead
  (two Crossfader cases failed); the transform now goes on each part, as the XY pad's grid had to stay
  `<line>`s for the same harness.
- **Refused, with the reason:** Detent snap on a fader with no detent; Settle on one with no spring; Lift
  and Settle on one no hand may move. The rest show where the handle is, which a script or the synth
  moves as well.
- **Its shadows are cast, not filtered,** as the wheels' are. In WebKitGTK every panel draws 62 frames a
  second in Preview, its handles moving.
- **Checked by** `test/crossfaderMotion.test.js` and `test/crossfaderPresets.test.js`;
  `browser-checks/crossfaderShowcase.mjs` in Chromium (in runAll), the Demo silent to a bound parameter
  and the hand writing it; and `webkitgtk/crossfaderMotion.js` in WebKitGTK (7 checks and the frame
  rates, run by hand through `meterButtonParts.py`).

## The Chord Pad and Arp (2026-11-30)

The fifteenth component, a pair as the pitch and mod wheels are: the Chord Pad, which plays chords from
a circle of fifths or a grid, and the Arpeggiator, which walks notes. The last of the three left at the
owner's choice of the wheels, taken on their "next components", with the catalogue below as I proposed
it and the rules carried over.

### What they are

- **The Chord Pad** (`editor/ChordPadRenderer.svelte`, `utils/chordPadLayout.js`): a circle of fifths
  (majors outside, their relative minors inside, the in-key chords lit) or a grid of the key's chords,
  each pad with its name and numeral, a header with the key and the chord held, and a piano strip of
  two octaves lighting the pitch classes sounding.
- **The Arp** (`editor/ArpRenderer.svelte`, `utils/arpLayout.js`): a lane of steps, one per note of its
  walk, each a block as tall as its note is high; the head ringed; rests dark; a header with its
  pattern, its source and its rate. It runs by default, and running, it plays.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole control, either |
| Chord | 2 | Bloom, Strum light (its keys low to high), Needle (in the wheel's hub), Voice lines (pad to keys): the Chord Pad |
| Walk | 2 | Glide, Comet, Step pop, Gate light (lit for its gate): the Arp |
| Words | 2 | Chord thrown, Roman thrown (the Chord Pad), Note thrown (the Arp) |
| Demo | 2 | Progression (the Chord Pad), Walk (the Arp) |

Three changed from the first proposal, each for a reason found in the code. **Wheel turn** (the circle
turning the chord held to the top) became **Needle**: the preview surface finds the pad under a hand by
the wheel's fixed geometry, so a turned wheel would have played the wrong chord. **Key glow** became
**Voice lines**: on the grid every pad is in the key, so there was nothing for it to pick out. The Arp's
**Octave lift** became **Gate light**: its blocks are drawn as tall as their notes already.

**Panels**, five: Attention (Ember; a Chord Pad with an Arp under it), Chord (Receiver), Walk (Reel),
Words (Valve), Demo (Laboratory; the progression on the wheel and on a grid, and the walk). Every Arp on
them is stopped, so nothing plays for real; the Chord Pads play by their Demo and a hand's chord plays.

### As built (2026-11-30)

- **The motion** (`utils/chordArpMotion.js`, pure): a bloom, a strummed chord's keys by time (each at the
  pad's own strum, or 70 ms apart for a block chord, so the order shows), the needle the short way
  round, the lines drawn out; the progression's chords found on the pad by numeral (or the in-key chords
  in turn where one is missing), a bar each at 96 bpm, let go just before the next as a hand would, and
  how a hand takes it over; the Arp's walk at its rate, the glide, the comet, the pop and the gate.
- **Where it runs.** Both renderers keep their own clocks only while something plays or fades, only in
  Preview and the player. The Chord Pad's Demo chord is drawn as held in the hand's place (`__held`),
  its notes lighting the strip as a hand's would; a hand's chord wins, and the Demo plays again two
  seconds after it lets go. The Arp's Demo walks only while it is not running; a Run's head is the real
  one. The preview surface tells each whether its Demo may play (`__testSignals`).
- **Behaviour checks count the Arp's rects by colour** (`behaviourColours.mjs`: four rests, the head's
  ring), so with no motion on it draws exactly what it drew; the glide's sliding ring replaces the head's
  only when Glide is on.
- **Refused, with the reason:** the Needle on a grid; Strum light and Voice lines where the piano strip
  is hidden; Roman thrown on a pad of single notes; what a chord shows on a pad no hand may play and no
  Demo plays; what a step shows on an Arp that neither runs nor walks by its Demo.
- **Their shadows are cast, not filtered.** In WebKitGTK every panel draws 62 frames a second in Preview.
- **Checked by** `test/chordArpMotion.test.js` and `test/chordArpPresets.test.js`;
  `browser-checks/chordArpShowcase.mjs` in Chromium (in runAll), the MIDI out wired and silent through
  both Demos, then a hand's F major sent; and `webkitgtk/chordArpMotion.js` in WebKitGTK (10 checks and
  the frame rates, a chord taken by xdotool, run by hand through `meterButtonParts.py`). Two of the
  Chromium check's first failures were the check's own: it clicked the header's "F" (the header names the
  chord held, and the Demo was holding F), and it took a key flashing in both octaves of the strip for
  two keys at once.

## The Note Ribbon (2026-11-30)

The sixteenth component, the owner's choice after the Chord Pad and Arp, from the Note Ribbon, the
Transport, the Matrix and the Looper, with the catalogue below as I proposed it and the rules carried
over.

### What it is

- **What it draws** (`editor/NoteRibbonRenderer.svelte`, `utils/noteRibbonLayout.js`). A strip of pitch
  (the inspector's Ribbon Keyboard): in scale-snap mode a zone per in-key note, in chromatic mode every
  semitone with the out-of-key ones sunk like black keys, in glide mode the same landmarks played
  continuously by pitch bend. Each zone its name, the root's ringed; a header with the key, the mode and
  the note under the finger (and its cents, gliding); a rail and a bubble where the finger is.
- **What moves already.** The rail and the bubble under the finger, a bead on the cross axis when that
  sends a CC, and zones outlined from the MIDI input. The animation engine reaches the whole box.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole strip |
| Touch | 2 | Zone glow, Trail, Ripple, Lift |
| Notes | 2 | Note thrown, Scale degrees (the one played lit), Interval ("M3 ↑"), Afterglow |
| Glide | 2 | Pitch bubble (the note, and its cents gliding, on the touch), Snap pull (to the zone's centre) |
| Demo | 2 | Melody, Glide, Arpeggio |

**Panels**, five: Attention (Chrome), Touch (Backlit), Notes (Carbon), Glide (Neon; the bubble's strip
glides, the pull's snaps), Demo (Rackmount; the Glide demo's strip glides). All but Attention's play by a
Demo finger of their own.

### As built (2026-11-30)

- **The motion** (`utils/noteRibbonMotion.js`, pure): the Demo's finger on the strip's own zones, its
  melody and arpeggio by scale degree from its lowest in-key zone (so in any key, mode or range), lifted
  between notes so each lands anew, and its glide continuous, by the strip's own pitch where it glides;
  how a hand takes it over; the glow, the trail, the ring, the lift and the pull by time; the interval as
  a musician writes it, the scale's degrees.
- **Where it runs.** The renderer keeps its own clock while the Demo plays or something fades, only in
  Preview and the player. The touch it draws is the hand's (`__touch`, from the preview surface) or the
  Demo's in its place, so the header names the Demo's note too; its notes are never sent. The preview
  surface tells it whether its Demo may play (`__testSignals`).
- **The checks read this drawing.** `behaviourNotes.mjs` finds the zones as the strip's `rect[rx="3"]`, by
  index, so the glow and the afterglow are drawn with rx 2; `behaviourColours.mjs` counts the
  touch-coloured lines before a finger lands, so the pull's thread is drawn only under a touch.
- **Refused, with the reason:** Snap pull on a strip that glides; what the touch shows on a strip no hand
  may play and no Demo plays. The degrees are drawn whatever plays.
- **Its shadows are cast, not filtered.** In WebKitGTK every panel draws 62 frames a second in Preview.
- **Checked by** `test/noteRibbonMotion.test.js` and `test/noteRibbonPresets.test.js`;
  `browser-checks/noteRibbonShowcase.mjs` in Chromium (in runAll), the MIDI out silent through the Demo
  and a hand's C3 sent; and `webkitgtk/noteRibbonMotion.js` in WebKitGTK (8 checks and the frame rates, a
  zone played by xdotool, run by hand through `meterButtonParts.py`).

## The Transport (2026-11-30)

The seventeenth component, the owner's choice after the Note Ribbon, from the Transport, the Matrix,
the Looper and the Macro, with the catalogue below as I proposed it and the rules carried over.

### What it is

- **What it draws** (`editor/TransportRenderer.svelte`, `utils/transportLayout.js`). A play button, the
  tempo, the signature (and the clock it follows, and its loop), the position as bar.beat.tick and a pip
  that flashes on the beat; a count-in turns the readout into a countdown and rings the button.
- **What moves already.** The readout and the pip, from the panel's one real clock (`stores/transport.js`,
  published on a timer), which every transport on the panel shows. Beat pulse, an Attention preset every
  component has, plays on that clock's beat.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole transport |
| Beat | 2 | Beat flash (harder on the one), Beat lamps (one a beat of the bar), Pendulum (a metronome's needle), Downbeat ring |
| Position | 2 | Bar odometer (the readout rolling over), Bar progress, Loop sweep, Count-in thrown |
| Tempo | 2 | Tempo pulse, Swing lean (the off-beats as late as the swing plays them) |
| Demo | 2 | Run, Count-in and run |

**Panels**, five: Attention (Graphite Classic), Beat (Console), Position (Blueprint; the loop goes round
two bars, the count-in counts one), Tempo (Valve; the second swings), Demo (Aerospace).

### As built (2026-11-30)

- **The Demo is a drawing of a clock, never the clock.** The renderer works its own beats out from the
  time since it began, at the transport's tempo, folded into its loop as the real clock folds, with a
  count-in first where asked (a bar where the transport counts none in), eight bars, then round again.
  It runs only while the real clock is idle and for two seconds after it stops; pressing Play runs the
  real one, which every transport on the panel then shows. `transportShowcase.mjs` holds that the real
  clock's store never starts and nothing is sent while the Demos run.
- **The motion** (`utils/transportMotion.js`, pure): the beat's phase, the flash (the downbeat's full,
  the others a little over half), the pendulum (at one end on each beat), the ring and the roll by time,
  the bar's and the loop's shares, the count-in's numbers (four to one in four), the tempo's pulse, and
  the bar's eighths under the swing (up to a triplet's two thirds at full swing).
- **The checks read this drawing.** `behaviourColours.mjs` counts the beat-coloured rings and words while
  the clock is idle and expects none, so nothing here draws one then: the lamps are fills, the ring is in
  the accent colour, and the count-in's numbers are thrown only while counting in.
- **Refused, with the reason:** Loop sweep with no loop of its own (or following another clock, which
  owns the position); Count-in thrown with no count-in (unless its Demo counts one in); Swing lean on a
  transport that plays straight; Bar odometer where the readout is hidden.
- **Its shadows are cast, not filtered.** In WebKitGTK every panel draws 61 to 62 frames a second.
- **Checked by** `test/transportMotion.test.js` and `test/transportPresets.test.js`;
  `browser-checks/transportShowcase.mjs` in Chromium (in runAll), the real clock idle and nothing sent
  through the Demos, then Play and Stop by a real pointer; and `webkitgtk/transportMotion.js` in
  WebKitGTK (8 checks and the frame rates, Play pressed by xdotool, run by hand through
  `meterButtonParts.py`).

## The Matrix (2026-11-30)

The eighteenth component, the owner's choice after the Transport, from the Matrix, the Looper, the
Macro and the Recorder, with the catalogue below as I proposed it and the rules carried over.

### What it is

- **What it draws** (`editor/MatrixRenderer.svelte`, `utils/matrixLayout.js`). A grid of sources (rows)
  by destinations (columns), each cell an amount shown as a bar from the middle, a fill or a dot, the
  names along the top and the left. All of it divs, never SVG: the behaviour checks count its cells,
  bars, fills, dots, zero lines and values, and expect no `svg`.
- **What moves already.** A cell under a hand, dragged up and down; the amounts a script or the synth
  sets (`ce.components.matrix.cell`). Beat pulse, an Attention preset every component has, plays on the
  transport's beat.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole matrix |
| Routes | 2 | Route pulse (a light along each route, faster the deeper), Cell glow, Source pulse (a lamp beside each source), Destination sum |
| Hand | 2 | Value thrown (as a hand lets go), Active halo (the cell held, its row and its column), Change flash (a cell set from outside) |
| Demo | 2 | Sweep (each route breathing), Patch (routes patched in one at a time) |

**Panels**, four: Attention (Broadcast), Routes (Iris; each sweeps its routes but Source pulse, which
moves by itself), Hand (Diesel; the Patch demo's hand plays the first two, the panel's script sets the
third, as a synth would), Demo (Satellite).

### As built (2026-11-30)

- **The Demo moves the amounts drawn, never the ones sent.** The renderer works them out from the time
  since it began: the Sweep breathes each route already patched between a quarter and all of its depth,
  never across zero; the Patch walks the grid's diagonals, one route at a time at ±0.75 by turns. It runs
  only while no hand holds a cell and for two seconds after one lets go. `matrixShowcase.mjs` holds that
  nothing is sent while it does.
- **The Patch demo's hand is drawn as a hand.** It drags each route in (380 ms), lets go, the route holds
  (1.1 s) and is pulled out, so the halo lights the cell it holds and the value it lets go of is thrown,
  as a person's would: the Hand presets show without a person. Change flash is the one a hand must not
  set off, a flash being for a cell set from outside, so it flashes only on jumps the real amounts make
  (more than 0.15 in a step) while no hand holds a cell and no Demo plays; its tile is set by a script.
- **A pulse carries on as its speed changes.** Its place along the route is advanced frame to frame by
  the time over the route's period (0.9 s at full depth, nearly 3 at none), not worked out from the
  clock, which under a Sweep made every pulse jump each frame; the showcase check counts the leaps, one a
  lap at most.
- **The motion** (`utils/matrixMotion.js`, pure): the two Demos and the Patch hand, the pulse's period
  and its path (along the row, then up the column), the glow by depth, each source's lamp at a rate of
  its own, the sums within ±1, a jump, a flash and a value thrown by time.
- **Refused, with the reason:** Value thrown and Active halo on a matrix no hand may change (not
  Editable); Destination sum and Source pulse on one that hides its labels, which they sit beside.
- **Its shadows are cast, not filtered.** In WebKitGTK every panel draws 62 to 63 frames a second.
- **Checked by** `test/matrixMotion.test.js` and `test/matrixPresets.test.js`;
  `browser-checks/matrixShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a cell
  taken and let go by a real pointer; and `webkitgtk/matrixMotion.js` in WebKitGTK (11 checks and the
  frame rates, a cell dragged by xdotool, run by hand through `meterButtonParts.py`).

## The Looper (2026-11-30)

The nineteenth component, the owner's choice after the Matrix, from the Looper, the Macro, the Recorder
and the Turing machine, with the catalogue below as I proposed it and the rules carried over.

### What it is

- **What it draws** (`editor/LooperRenderer.svelte`, `utils/looperLayout.js`). A stack of lanes, each a
  take: a value over the loop, recorded by pressing in the lane and moving across it, drawn as a filled
  curve, with a dot where the shared playhead crosses it. Not an audio looper: what a lane sends is a
  value, to whatever its port is bound to, on the loop's clock.
- **What moves already.** The playhead, from the loop's own clock in Preview and the player (or the
  transport's, synced); the dots on the takes with it; a take as it is recorded. Beat pulse, an
  Attention preset every component has, plays on the transport's beat.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole looper |
| Loop | 2 | Lap flash, Trail (a wash behind the playhead), Played lit (the part played this lap), Lap lamps |
| Curve | 2 | Bead glow, Readout (each lane's value), Peaks (a spark where a take turns), Level (what it sends) |
| Record | 2 | Rec glow (the lane rimmed in red), Pen (its tip and last stroke), Take swap (the old take fading) |
| Demo | 2 | Draw (a hand drawn as one records a lane at a time), Shapes (each take turning into the next) |

**Panels**, five: Attention (Graphite Studio), Loop (Reel; a lap every two and a half seconds), Curve
(Phosphor), Record (Cassette Deck; the Draw demo's hand records), Demo (Laboratory). Every looper runs
its loop with two takes in it, bound to nothing, so nothing is sent.

### As built (2026-11-30)

- **The Demo draws takes, never stores or sends them.** The renderer works them out from the time since
  it began: Draw's hand draws a shape across one lane in 1.6 s, lets it go, and the take plays 1.4 s
  before the hand moves to the next lane, a new shape each time round; Shapes holds each lane's shape
  3.2 s, the last second of it turning into the next, the lanes out of step. The lanes sent are the real
  ones. It runs only while no hand records and for two seconds after one lets go. `looperShowcase.mjs`
  holds that nothing is sent while it does.
- **Draw's hand is drawn as a hand.** While it draws, the lane is the one being recorded, so the rim, the
  pen and its stroke show as they would for a person, and the take it replaces fades as it lets go: the
  Record presets show without a person. A take swap is told from the takes themselves, a lane's take
  differing from the one drawn a moment before, not while it is being recorded, and not as the Demo
  hands over to the real takes or back.
- **The motion** (`utils/looperMotion.js`, pure): the Demo's shapes and its two timelines, a lap as the
  phase wraps, the flash, the lamps, the trail as slices behind the playhead (round the seam to the
  loop's end), where a take turns and whether the playhead passed it, the spark, the readout, the rim's
  pulse, the pen's last stroke, and the swap's ghost and flash by time.
- **The checks read the first lane-coloured path and the first line 1.5 wide.** So every layer is drawn
  after the takes and the shared playhead, and none of them is a line 1.5 wide.
- **Refused, with the reason:** what plays as the loop goes round (Lap flash, Trail, Played lit, Lap
  lamps) on a looper whose loop is stopped; Trail on one that hides its playhead; what plays as a take is
  recorded (Rec glow, Pen, Take swap) on one no hand may record on.
- **Under reduced motion** the playhead still moves (it is the loop's clock, not this), and the part
  played, the numbers, the levels and the lamps still say where it is; nothing else moves.
- **Its shadows are cast, not filtered.** In WebKitGTK the panels draw 57 to 62 frames a second.
- **Checked by** `test/looperMotion.test.js` and `test/looperPresets.test.js`;
  `browser-checks/looperShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a take
  recorded by a real pointer; and `webkitgtk/looperMotion.js` in WebKitGTK (14 checks and the frame
  rates, a take recorded by xdotool, run by hand through `meterButtonParts.py`).

## The Macro (2026-11-30)

The twentieth component. The owner asked for the rest at once, at full depth, without being asked which
next; the Macro came first, with the catalogue below and the rules carried over.

### What it is

- **What it draws** (`editor/MacroRenderer.svelte`, `utils/macroLayout.js`, `utils/macroKnob.js`). A
  knob, its caption and its value, and a lane for each slot it drives: the slot's name, a bar as far as
  the slot is driven, its value. In every set but Graphite the knob is the set's own Knob, hosted by the
  canvas under the Macro's drawing and turned by the Macro's value.
- **What moves already.** The knob under a hand, and the lanes with it; a value effect may draw it
  elsewhere for a moment. Beat pulse, an Attention preset every component has, plays on the transport's
  beat.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole macro |
| Knob | 2 | Ring glow, Ring ticks, Trail, Value thrown |
| Lanes | 2 | Flow (light along a lane as it moves), Cascade (each following the one above), Reach, Curve |
| Links | 2 | Wires (knob to lane, lit as it moves), End flash, Reverse marks (chevrons on a lane going back) |
| Demo | 2 | Sweep (end to end), Recall (a hand turning it place to place), Wander |

**Panels**, five, three tiles to a row (two where there are four), wider than the other showcases' tiles
since a macro's lanes want the room: Attention (Atlas), Knob (Chronograph), Lanes (Diesel), Links
(Concave Studio), Demo (Gemstone). Every macro's four slots are bound to nothing, so nothing is sent.

### As built (2026-11-30)

- **The Demo turns the knob drawn, never the Macro's value.** Sweep goes end to end from where the knob
  is, a lap every 5.2 s; Recall's hand turns it to a place in half a second, lets go, and holds it 1.3 s
  before the next; Wander drifts. Its numbers follow it, as they would under a hand, and nothing is
  sent; it runs only while no hand holds the knob and for two seconds after one lets go.
- **A set's knob turns with it.** The renderer hands the Demo's value up to the canvas (`demoValue`),
  which turns the hosted knob with it, as a hand: transitions off. With them on, a new value every
  frame restarted the knob's glide before it moved, and the knob stood still while the lanes swept:
  `macroShowcase.mjs` now reads the hosted knob's drawn value as well as the Macro's.
- **Cascade is drawn, not sent.** Each lane draws the turn as it was a moment before the one above did,
  from a short history of what was drawn; the numbers say where each lane really is.
- **A lane's move is stamped by the drawing's own clock.** Stamped a moment after it, every lane moving
  every frame read as a move still to come and Flow never showed; the check caught it.
- **The ring's ticks leave its top to the caption**, which sits over a set's knob.
- **All of it in one group**, `mcm`: the harness selects the pointer and the tracks as direct children
  of the Macro's svg, and none of these join them.
- **Refused, with the reason:** Value thrown on a macro no hand may turn; what plays on the lanes on one
  that shows none; Reverse marks on one whose lanes all go with the knob.
- **Its shadows are cast, not filtered.** In WebKitGTK the panels draw 53 to 62 frames a second; the
  Knob panel, four set knobs turning with their rings, about 41.
- **Checked by** `test/macroMotion.test.js` and `test/macroPresets.test.js`;
  `browser-checks/macroShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, the set's
  knob turning with them, a knob turned by a real pointer; and `webkitgtk/macroMotion.js` in WebKitGTK
  (14 checks and the frame rates, a knob turned by xdotool, run by hand through `meterButtonParts.py`).

## The Turing machine (2026-11-30)

The twenty-first component, after the Macro, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/TuringRenderer.svelte`, `utils/turingLayout.js`). A register of steps as
  bars, the step playing in the head's colour, a gate's light under each, and a word for how much it
  evolves ("evolve 25%", "locked").
- **What moves already.** The head, on the machine's own clock in Preview and the player (or the
  transport's, synced); the register itself, each step changing by chance as the head passes it, as
  much as its randomness says; the bars under a hand that paints them. Beat pulse, an Attention preset
  every component has, plays on the transport's beat.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole machine |
| Step | 2 | Head glow, Step flash, Trail (the steps just played), Value thrown |
| Chance | 2 | Change flash, Ghost (a changed step's old height), Lock (padlock and meter), Loop seam |
| Gate | 2 | Gate flash, Threshold, Gate ring |
| Demo | 2 | Seed (a hand drawing a new shape across), Drift (evolving, locked to wild and back) |

**Panels**, five: Attention (Arcade), Step (Broadcast), Chance (Prism Cap; Lock's machine drifts so its
lock moves), Gate (Iris), Demo (Tessera). Every machine runs its clock, bound to nothing, so nothing is
sent.

### As built (2026-11-30)

- **The Demo draws the register, never the one sent.** Seed's hand draws a shape across the steps from
  the left in 1.4 s, lets it play 1.8 s, then the next; Drift evolves the drawn register by its own
  clock, at the machine's rate, its chance going from locked to wild and back every 12 s. Drift is worked
  out from the time alone, each step's value that of its last change looked for back from now, so the
  same moment always draws the same register. It runs only while no hand paints the bars and for two
  seconds after one lets go: painting now marks the session (`turingHeld`), which the surface passes as
  `__held`. `turingShowcase.mjs` holds that nothing is sent while it draws.
- **A change is told from the register itself**: a step differing from a moment before while no hand
  paints and no Seed draws. The real evolution and Drift's both count.
- **Its rects are rounded by 3**, never the 2 by which the behaviour checks pick the bars and wells, and
  all of it is in one group, `tgm`.
- **Refused, with the reason:** what plays as the head steps on a machine whose clock is stopped; Change
  flash and Ghost on a locked loop, unless its Demo drifts; the gate's light and ring where the gate is
  hidden.
- **Its shadows are cast, not filtered.** In WebKitGTK every panel draws 60 to 61 frames a second.
- **Checked by** `test/turingMotion.test.js` and `test/turingPresets.test.js`;
  `browser-checks/turingShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, the bars
  painted by a real pointer; and `webkitgtk/turingMotion.js` in WebKitGTK (12 checks and the frame
  rates, the bars painted by xdotool, run by hand through `meterButtonParts.py`).

## The Recorder (2026-11-30)

The twenty-second component, after the Turing machine, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/RecorderRenderer.svelte`, `utils/noteRecorderLayout.js`). A piano roll of
  a take, its notes in the pass's colour (the newest pass in the record colour), a gutter of note names,
  a header with its state and how many notes, and a playhead.
- **What moves already.** The playhead, on its own clock or the transport's; the take as it is recorded
  from the input or the panel; the state as a click arms it. Playing back, it sends its notes: this is
  the one component so far whose every showcase tile has to keep its own take empty.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole recorder |
| Playback | 2 | Note flash, Head glow, Note thrown, Row light |
| Record | 2 | Rec pulse (a red rim, blinking while armed), Ink, Layers (older passes fading), Count-in |
| Take | 2 | Velocity (a stalk under each note), Contour, Loop seam |
| Demo | 2 | Play (a take played by itself), Record (counted in, recorded, played, overdubbed, played) |

**Panels**, five, three wide tiles to a row (two where there are four): Attention (Cassette Deck),
Playback (Receiver), Record (Console), Take (Blueprint), Demo (Spool).

### As built (2026-11-30)

- **The Demo plays a take of its own, never one played out.** Its take is a phrase in C minor and a
  second pass an octave up; Play loops it, Record counts a lap in (four beats), records the first pass as
  the playhead reaches each note (the one held drawn growing to the playhead), plays it, overdubs the
  second, plays both, and starts again from nothing. Every showcase recorder's own take is empty, so its
  playback sends nothing; `recorderShowcase.mjs` holds that nothing is sent while the Demos play.
- **A hand on the real recorder is its state:** armed, recording or overdubbing takes the Demo over; two
  seconds after it is idle again the Demo plays again.
- **Refused, with the reason:** what plays back where the recorder does not play, unless its Demo does;
  what plays as it records where no hand may arm it, unless its Demo records; Row light where the gutter
  is hidden; Count-in where it counts none in, unless its Demo does.
- **Its shadows are cast, not filtered.** In WebKitGTK the panels draw 45 to 56 frames a second, measured
  beside a verification run.
- **Checked by** `test/recorderMotion.test.js` and `test/recorderPresets.test.js`;
  `browser-checks/recorderShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a
  recorder armed and disarmed by a real pointer; and `webkitgtk/recorderMotion.js` in WebKitGTK (11
  checks and the frame rates, a recorder armed by xdotool, run by hand through `meterButtonParts.py`).

## The Orbit (2026-11-30)

The twenty-third component, after the Recorder, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/OrbitRenderer.svelte`, `utils/orbitLayout.js`). Satellites going round a
  hub on dotted rings, each with a spoke, a comet trail and a glow that grows with what it sends.
- **What moves already.** All of that, on the orbit's own clock in Preview and the player (or the
  transport's, synced); a satellite under a hand that drags it. It is the most moving component before
  any of this, so its catalogue draws what the motion means rather than more of it.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole orbit |
| Paths | 2 | Path arc, Lap flash, Hub pulse, Edge ticks |
| Output | 2 | Meters (what each sends), Peak spark, Shadow (on the axis it is read from), Scope |
| Links | 2 | Links (brighter the closer), Line-up (a flash from the hub where two line up) |
| Demo | 2 | Drag (a hand carrying a satellite to a new orbit at a time), Speed (swelling and slowing) |

**Panels**, five, four tiles to a row: Attention (Satellite), Paths (Gimbal Ring), Output (Dual Scale),
Links (Floating Halo), Demo (Leatherbound). Every orbit runs, bound to nothing, so nothing is sent.

### As built (2026-11-30)

- **The Demo moves the orbit drawn, never what it sends.** Drag's hand carries one satellite at a time
  to a new orbit in 0.8 s, the shorter way round, and leaves it there 2 s; Speed's phase is the integral
  of a rate swelling from a fifth to nearly twice the orbit's own and back every 8 s, so it never jumps.
- **A press anywhere on an orbit its Demo moves takes the Demo over.** The satellites it draws are not
  where the real ones are, so one could not be caught by the hit test; the surface now holds the press
  (`orbitTouch`, `__held`) until it lets go, and the real satellites are then there to be dragged. A press
  that misses on an orbit with no Demo passes through as before.
- **Its events are stamped by the time now, not the drawing's clock**, which runs only while something
  asks it to; stamped by it, a scope got one sample and never drew, and a lap could age past its flash
  before it was drawn. Writing the clock from the effect instead looped: in a Demo the phase and the
  satellites are worked out from it.
- **The line-up check holds a flash coming bright and fading**, not one gone: the default three line up so
  often that a flash is nearly always fading somewhere.
- **Refused, with the reason:** what plays as the satellites go round on a stopped orbit, unless its Demo
  speeds it; what lights a ring where the rings are hidden; what joins satellites where fewer than two
  are on.
- **Its shadows are cast, not filtered.** In WebKitGTK the Paths and Output panels, four orbits turning
  with their trails and these, draw 33 to 36 frames a second; the Demo panel, two, 60.
- **Checked by** `test/orbitMotion.test.js` and `test/orbitPresets.test.js`;
  `browser-checks/orbitShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, an orbit
  taken by a real pointer; and `webkitgtk/orbitMotion.js` in WebKitGTK (9 checks and the frame rates, an
  orbit taken by xdotool, run by hand through `meterButtonParts.py`).

## The Kinetic (2026-11-30)

The twenty-fourth component, after the Orbit, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/KineticRenderer.svelte`, `utils/kineticLayout.js`). A ball in a box, its
  physics stepped by the surface in Preview and the player (gravity, bounce, drag, a kick when it
  stalls), with a comet trail and a glow; it sends its x, its y, its speed and a gate on each bounce.
- **What moves already.** The ball, on its own clock; the ball under a hand that flings it.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole box |
| Ball | 2 | Squash, Heat, Ghosts, Arrow |
| Walls | 2 | Wall flash, Impact ring, Bounce count |
| Output | 2 | Crosshair (where x and y are read), Speed meter, Gate lamp |
| Demo | 2 | Fling (a hand throwing a ball of its own), Tilt (the box tipping side to side) |

**Panels**, five, four tiles to a row: Attention (Compact Rack), Ball (Neon), Walls (Castellated), Output
(Broadcast), Demo (Fan). Every box runs its ball, each launched its own way so no two play the same path
side by side, bound to nothing, so nothing is sent.

### As built (2026-11-30)

- **The Demo's ball is its own.** The renderer steps it a frame at a time with the box's own physics:
  Fling's hand reaches for it (0.3 s), carries it along a short arc (0.42 s), throws it the way the arc
  went and lets it fly (2.6 s); Tilt pulls it sideways as well as down as the box tips up to 63° either
  way every 6 s. The real ball goes on underneath, bound to nothing; the Demo's is never sent.
- **A hand on the box takes the Demo over**, as a press anywhere flings the real ball.
- **The squash is drawn about the ball's own centre**, the halo and the specular with it, and the
  WebKit scenario holds that it never leaves it; a wall it just hit flattens it for a moment.
- **Refused, with the reason:** what plays as the ball flies on a stopped box, unless its Demo flies its
  own; Wall flash where the walls are hidden.
- **Its shadows are cast, not filtered.** In WebKitGTK the panels draw 57 to 61 frames a second.
- **Checked by** `test/kineticMotion.test.js` and `test/kineticPresets.test.js`;
  `browser-checks/kineticShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a box
  taken by a real pointer; and `webkitgtk/kineticMotion.js` in WebKitGTK (8 checks and the frame rates, a
  box taken by xdotool, run by hand through `meterButtonParts.py`).

## The Constellation (2026-11-30)

The twenty-fifth component, after the Kinetic, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/ConstellationRenderer.svelte`, `utils/constellationLayout.js`). A preset
  library as a map of stars, each a patch; a probe that recalls the nearest star or morphs between them
  by inverse-distance weights, sending a value per target; lines between neighbouring stars; a soft colour
  field under each star. The probe can wander on its own clock.
- **What moves already.** The probe, wandering or under a hand; a star dragged to a new place.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole map |
| Probe | 2 | Trail, Ripple, Weights (a line to each star as heavy as it weighs), Recall flash |
| Stars | 2 | Twinkle, Halo (as big as each star's share), Name thrown |
| Output | 2 | Target bars (what it sends), Link pulse |
| Demo | 2 | Drift (the probe drifting over the map), Tour (a hand carrying it star to star) |

**Panels**, five, four tiles to a row: Attention (Chronograph), Probe (Phosphor), Stars (Blueprint),
Output (Diesel), Demo (Receiver). Every map but the Demo's lets its probe wander, each at its own pace, its
targets bound to nothing, so nothing is sent; the Demo's maps stand still under their Demos.

### As built (2026-11-30)

- **The Demo moves the probe drawn, not the one sent.** Drift follows the map's own wander path, slower
  (a lap in 14 s); Tour's hand lifts the probe in a short arc to a star (0.9 s), rests there (1.3 s), and
  goes on to another, round the map two stars at a time so it crosses it. The recall, the weights, the
  halos and the bars follow the probe as drawn; the targets do not.
- **A hand on the probe or a star takes the Demo over**, two seconds after it lets go the Demo moves the
  probe again.
- **Refused, with the reason:** what plays as the probe moves (Trail, Ripple, Recall flash, Name thrown)
  on a map nothing moves: not wandering, not editable, no Demo; Weights and Halo on a map that recalls the
  nearest star, which has no blend to draw; Link pulse where the links are hidden.
- **The field is a bitmap now.** Each star's soft glow was a circle blurred by a CSS filter, which
  WebKitGTK ran again for every repaint under the wandering probe: four maps wandering with no motion at
  all drew 36 frames a second there, 61 standing still. It is painted once per colour and size into an
  image (`fieldImage`), one per star as before; the same panel draws 47 with the field and 44 without it,
  so what is left is the wander's own repaint. With the Probe group's motion on all four, 39; the Stars,
  Output and Demo panels 52 to 60. Its shadows are cast.
- **Checked by** `test/constellationMotion.test.js` and `test/constellationPresets.test.js`;
  `browser-checks/constellationShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a
  map taken by a real pointer; and `webkitgtk/constellationMotion.js` in WebKitGTK (11 checks and the frame
  rates, a map taken by xdotool, run by hand through `meterButtonParts.py`). `behaviourMotion.mjs`'s
  field checks (one field per star, the map changing with it, a reopened map drawing it again) hold for
  the bitmaps.

## The Timbre (2026-11-30)

The twenty-sixth component, after the Constellation, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/TimbreRenderer.svelte`, `utils/timbreLayout.js`). A 2D sound map: named
  anchors on a pad, each a patch (a value per target) with a soft colour region; a puck that blends them
  by inverse-distance weights and sends each target's blend; axis names for the two perceptual
  directions; a corner readout of how many targets are MIDI-addressable.
- **What moves already.** The puck and the anchors, under a hand. Nothing moves by itself: a pad has no
  clock.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole pad |
| Puck | 2 | Trail, Ripple, Tint (its glow in the blend's colours), Crosshair (with where it reads) |
| Anchors | 2 | Weights (a line to each, as heavy as it weighs), Swell, Name thrown (the leader's) |
| Output | 2 | Target bars (what it sends), Blend ring (round the puck, shared by the weights) |
| Demo | 2 | Wander (from where the puck sits), Visit (a hand carrying it anchor to anchor) |

**Panels**, five, four tiles to a row, each 300 wide (the default anchors' names meet across a narrower
pad): Attention (Atelier), Puck (Neon), Anchors (Carbon), Output (Laboratory), Demo (Frost). With no clock,
every tile but Attention's moves its puck by a Wander demo, each from a place of its own; the targets are
bound to nothing, so nothing is sent.

### As built (2026-11-30)

- **The Demo moves the puck drawn, not the one sent.** Wander is a slow figure (7 s across, 5.2 s up)
  whose phases are worked back from where the puck sits, so it starts there and never jumps it; Visit's
  hand lifts the puck in a short arc to each anchor in turn (0.9 s) and rests it there (1.2 s). The
  weights, the tint, the ring and the bars follow the puck as drawn; the targets do not.
- **A hand on the puck or an anchor takes the Demo over**, two seconds after it lets go the Demo moves
  the puck again.
- **The ring is whole when one anchor holds it all.** An SVG arc that ends where it starts draws
  nothing, and the first Chromium run caught the ring vanishing whenever the puck sat on an anchor; a
  whole ring is drawn as two halves.
- **Refused, with the reason:** Trail, Ripple and Name thrown on a pad nothing moves (not editable, no
  Demo); Weights, Swell and Name thrown where the anchors are hidden; Target bars on a pad with no target;
  Blend ring on one with fewer than two anchors.
- **Its shadows are cast.** In WebKitGTK the panels draw 60 to 62 frames a second.
- **Checked by** `test/timbreMotion.test.js` and `test/timbrePresets.test.js`;
  `browser-checks/timbreShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a pad taken
  by a real pointer; and `webkitgtk/timbreMotion.js` in WebKitGTK (12 checks and the frame rates, a pad
  taken by xdotool, run by hand through `meterButtonParts.py`).

## The Router (2026-11-30)

The twenty-seventh component, after the Timbre, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/RouterRenderer.svelte`, `utils/routerLayout.js`). An expression router: a
  source chip (mod wheel, aftertouch, breath, a CC, a linked control) and its input bar, marked LIVE or
  TEST; a transfer curve the input is shaped by, with a dead-zone and a crosshair from input to output;
  destination lanes it fans the shaped value to, each with a depth and a range.
- **What moves already.** The input, as the controller sends it (or a linked control moves); the curve's
  nodes under a hand. In Preview, with no controller, nothing.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole router |
| Input | 2 | History (its last two seconds), Lamp, Value (0 to 127) |
| Curve | 2 | Trace, Light (the curve lit up to the input), Node flash |
| Lanes | 2 | Wires (lit by the flow), Peak hold, Glow |
| Demo | 2 | Sweep (a hand rolling the wheel), Breath (swelling and letting go) |

**Panels**, five, four tiles to a row, each 300 wide: Attention (Console), Input (Chrome), Curve
(Gemstone), Lanes (Chronograph), Demo (Atelier). With no controller in Preview, every tile but
Attention's has its input swept by a Demo, each from a test value of its own; the lanes are bound to
nothing, so nothing is sent.

### As built (2026-11-30)

- **The Demo moves the input drawn, not the one sent.** Sweep rolls it from where the test value sits to
  the top and back (4.2 s), with a hand drawn at the bar's edge; Breath draws in to a depth of its own
  (1.1 s), holds, lets go (0.9 s) and rests. The curve, the crosshair and the lanes follow the input as
  drawn; what the router fans out is the real input's.
- **A hand on a curve node, or a real controller driving it, takes the Demo over**; two seconds after
  the hand lets go the Demo moves the input again. A controller once seen keeps it: the input is then the
  controller's.
- **Refused, with the reason:** Light on a router with no curve; Node flash on a curve with no node
  between its ends; what draws on the lanes where no destination is enabled. Nothing is refused for want
  of movement: a real controller moves any router in Preview.
- **Its shadows are cast.** In WebKitGTK the panels draw 57 to 61 frames a second.
- **Checked by** `test/routerMotion.test.js` and `test/routerPresets.test.js`;
  `browser-checks/routerShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a node
  taken by a real pointer; and `webkitgtk/routerMotion.js` in WebKitGTK (12 checks and the frame rates, a
  node taken by xdotool, run by hand through `meterButtonParts.py`).

## The Phrase (2026-11-30)

The twenty-eighth component, after the Router, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/PhraseRenderer.svelte`, `utils/phraseLayout.js`). A step grid whose rows
  are scale degrees (or semitones, chromatic), the playing column lit, ties joined, maybe-notes hollow,
  ratchets ticked; a header with the key, the steps and the rate; a gutter of degree labels.
- **What moves already.** The playing column, on its own clock (or the Transport's); cells under a hand
  that paints them.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole grid |
| Play | 2 | Column glow, Note flash, Trail, Note thrown |
| Shape | 2 | Contour, Row light, Bar flash, Velocity |
| Demo | 2 | Compose (a hand painting a melody, then played), Transpose (the pattern up and down the scale) |

**Panels**, four, four tiles to a row: Attention (Eurorack), Play (Backlit), Shape (Machined), Demo
(Porcelain). Every phrase but the Demo's runs its own clock, each at its own pace, playing its pattern on
its channel; the Demo's stand stopped, drawing patterns of their own and walking heads of their own, so
they play nothing.

### As built (2026-11-30)

- **The Demo draws a pattern, never plays one.** Compose paints one of two melodies a note every 240 ms
  with a hand drawn on the cell, lets it play 4.2 s, then the other; each folded onto a smaller grid.
  Transpose moves the phrase's own pattern a degree every 1.6 s, up three and down two, notes off the
  grid left out. On a stopped phrase the Demo walks a head of its own at the phrase's rate; on a running
  one it draws over the phrase's own head.
- **A hand painting the grid takes the Demo over**: Preview marks the phrase held from the press to the
  release (`phraseHeld`), and two seconds after it lets go the Demo draws again. The first Chromium run
  pressed between two cells, where a phrase takes no press at all; the check presses a cell's centre.
- **Refused, with the reason:** what plays as the head steps on a stopped phrase, unless its Demo walks a
  head; Row light where the gutter is hidden; Bar flash on a phrase one bar long; Contour on a pattern of
  fewer than two notes, unless Compose paints its own.
- **Its shadows are cast.** In WebKitGTK the panels draw 59 to 62 frames a second.
- **Checked by** `test/phraseMotion.test.js` and `test/phrasePresets.test.js`;
  `browser-checks/phraseShowcase.mjs` in Chromium (in runAll), nothing played through the Demos, a cell
  painted by a real pointer; and `webkitgtk/phraseMotion.js` in WebKitGTK (11 checks and the frame rates,
  a cell painted by xdotool, run by hand through `meterButtonParts.py`). The Phrase has no script-verb
  family, so the coverage test has nothing of it to excuse.

## The Setlist (2026-11-30)

The twenty-ninth component, after the Phrase, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/SetlistRenderer.svelte`, `utils/setlistLayout.js`). A list of scenes, the
  current one highlighted and kept in view with something after it; each row's number, name, tempo and
  program; a header with the position, the scene and the footswitch's CC.
- **What moves already.** The highlight, as a hand clicks a row, the footswitch steps it, or a script
  goes to a scene. In Preview, with no pedal, only a click.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole list |
| Change | 2 | Slide, Flash, Name thrown, Lamp |
| Ahead | 2 | Up next, Progress, Tempo pulse (a dot beating at the scene's tempo) |
| Demo | 2 | Step (a foot on the pedal), Jump (a hand picking scenes) |

**Panels**, four, four tiles to a row: Attention (Gimbal Ring), Change (Frost), Ahead (Blueprint), Demo
(Receiver). Each tile is a set of seven songs with tempos and programs, on a song of its own; every tile
but Attention's is stepped by a Demo, so nothing is recalled.

### As built (2026-11-30)

- **The Demo moves the setlist drawn, never a scene recalled.** Step presses the pedal every 2.2 s (the
  footswitch's label lit while it is down) and goes round to the top at the end; Jump's hand reaches for
  a row 0.42 s before picking it, every 2 s, never the song it is on. The rows, the header and the
  overlays follow the scene as drawn; nothing is sent.
- **A hand on a row takes the Demo over**: Preview marks the setlist held from the press to the release
  (`setlistHeld`), and two seconds after it lets go the Demo moves it again. The surface's value source
  for the setlist, which passed it through untouched, now tells it whether its Demo may play.
- **Refused, with the reason:** what plays as the scene changes on a list of one, or on one nothing
  changes (not editable, no footswitch, no Demo); Lamp and Progress with the header hidden; Tempo pulse
  where no scene has a tempo, which the default scenes do not.
- **Its shadows are cast.** In WebKitGTK the panels draw 61 to 62 frames a second.
- **Checked by** `test/setlistMotion.test.js` and `test/setlistPresets.test.js`;
  `browser-checks/setlistShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a row
  clicked by a real pointer; and `webkitgtk/setlistMotion.js` in WebKitGTK (10 checks and the frame
  rates, a row clicked by xdotool, run by hand through `meterButtonParts.py`).

## The Harmoniser (2026-11-30)

The thirtieth component, after the Setlist, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/HarmoniserRenderer.svelte`, `utils/harmoniserLayout.js`). A keyboard that
  fits the sounding range, the played key in one colour and the notes the harmony added in another; the
  chord's name, the key and scale (or the memory shape) and the voicing in a header.
- **What moves already.** The keys, as notes are played from a keyboard or a key is clicked. In Preview,
  with no keyboard, only a click.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole keyboard |
| Chord | 2 | Bloom, Arcs, Name thrown, Intervals |
| Keys | 2 | Glow, Release (a chord let go fading), Note names |
| Demo | 2 | Melody (a hand playing a tune, harmonised), Scale (walked up and down) |

**Panels**, four, four tiles to a row: Attention (Ivory), Chord (Neon), Keys (Console), Demo (Heritage).
Every tile but Attention's plays a Melody by a Demo, each in a key of its own; nothing is sent.

### As built (2026-11-30)

- **The Demo plays notes drawn, never sent.** Melody plays fourteen scale degrees from the key's tonic
  (each held 0.62 s, a breath of 0.14 s between) with a hand drawn on the key; Scale walks an octave up
  and back a degree every 0.7 s. Each note's chord is the harmoniser's own (`chordForNote`), so what is
  drawn is what it would play, in its key, scale, voicing and size.
- **A key down takes the Demo over**: the harmoniser already knew which keys were held, a click's or a
  keyboard's; two seconds after the last is let go the Demo plays again.
- **Refused, with the reason:** Bloom, Arcs and Intervals on a memory shape of one note, which adds
  nothing. Nothing is refused for want of a player: a keyboard plays any harmoniser in Preview.
- **Note names and intervals sit inside the keys**, the names at the foot and the intervals above them:
  below the keyboard they would fall outside the control.
- **Its shadows are cast.** In WebKitGTK the panels draw 62 frames a second.
- **Checked by** `test/harmoniserMotion.test.js` and `test/harmoniserPresets.test.js`;
  `browser-checks/harmoniserShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a key
  pressed by a real pointer; and `webkitgtk/harmoniserMotion.js` in WebKitGTK (10 checks and the frame
  rates, a key pressed by xdotool, run by hand through `meterButtonParts.py`).

## The Split Zone (2026-11-30)

The thirty-first component, after the Harmoniser, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/SplitZoneRenderer.svelte`, `utils/splitZoneLayout.js`). A keyboard with
  the zone bands above it, one lane each so a layer shows as a stack; a strip of the owning zone's colour
  under each key; keys no zone claims marked; held keys lit; a header saying where each zone sends.
- **What moves already.** The keys, as a keyboard plays or a key is auditioned; the split points under a
  hand dragging them. In Preview, with no keyboard, only a click or a drag.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole splitter |
| Route | 2 | Lines, Band flash, Channel thrown, Landing (where a transposed note lands) |
| Zones | 2 | Edges (the split points), Tint, Counts |
| Demo | 2 | Play (a hand across the zones), Split (the split dragged back and forth) |

**Panels**, four, three wide tiles to a row (two where there are four): Attention (Studio White), Route
(Phosphor), Zones (Diesel), Demo (Chrome). Every tile but Attention's is played across its zones by a Demo,
each split at a note of its own (57 to 61); nothing is sent.

### As built (2026-11-30)

- **The Demo plays and drags drawn, never routes.** Play holds a note 0.4 s every 0.52 s, in each enabled
  zone in turn, at a place in its span that moves round a shape of its own, with a hand drawn on the key;
  Split swings every split point (one zone ending where the next begins) six semitones either side over
  4.4 s, each zone kept at least a note wide, a hand drawn on the split. The keys' zone colours and the
  bands follow the split as drawn; nothing is routed.
- **A key down or a split point held takes the Demo over**: the splitter already knew its held keys and
  its dragged edge; two seconds after the hand lets go the Demo moves again.
- **Refused, with the reason:** what shows the zones at work where no zone is on; Landing where no zone
  transposes (the default's bass zone goes down an octave, so it lands); Edges and Split where no two
  zones meet, as layers do not.
- **Its shadows are cast.** In WebKitGTK the panels draw 51 to 61 frames a second.
- **Checked by** `test/splitZoneMotion.test.js` and `test/splitZonePresets.test.js`;
  `browser-checks/splitZoneShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a key
  pressed by a real pointer; and `webkitgtk/splitZoneMotion.js` in WebKitGTK (10 checks and the frame
  rates, a key pressed by xdotool, run by hand through `meterButtonParts.py`).

## The Constraint (2026-11-30)

The thirty-second component, after the Split Zone, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/ConstraintRenderer.svelte`, `utils/constraintLayout.js`). A row of linked
  value bars and a rule badge (a sum to 100%, an order, a ratio, a mirror, or free), a dashed chain across
  their tops; drag one and the solver moves the others so the rule holds. Each bar is a port.
- **What moves already.** The bars, under a hand (or a script). In Preview nothing moves by itself.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole cell |
| Rule | 2 | Push (arrows on the bars pushed), Stack (a sum's shares), Chain pulse, Badge flash |
| Bars | 2 | Ghosts (the heights before a move), Glow (the driven bar), Deltas |
| Demo | 2 | Drag (the first bar swung), Cycle (each bar taken in turn) |

**Panels**, four, four tiles to a row: Attention (Tolex), Rule (Gemstone), Bars (Laboratory), Demo (Gimbal
Ring). Every tile but Attention's has its bars taken in turn by a Cycle demo, each under a rule of its own
(a sum for the Stack, which only a sum has); nothing is sent.

### As built (2026-11-30)

- **The Demo drags the bars drawn, through the cell's own solver.** Drag swings the first bar 0.35 either
  side of where it is (3.6 s a lap); Cycle reaches for a bar (0.3 s), drags it to a height of its own over
  1.5 s, lets go (0.5 s), and takes the next from where the last left them. Every frame is
  `applyConstraint` under the cell's rule, so the rule holds as drawn; the values sent are the real ones.
- **A hand on a bar takes the Demo over**; two seconds after it lets go the Demo moves them again. The
  surface's value source for the cell, which returned early unless a hand had dragged, now tells it
  whether its Demo may play.
- **What a move did is read against the heights before it.** A move begins when the bars change after a
  stillness of 0.3 s; the ghosts and the deltas are measured from there, and fade once the bars rest.
- **Refused, with the reason:** what shows the rule moving the others on a Free cell or one of a single
  member; Stack on any rule but a sum.
- **Its shadows are cast.** In WebKitGTK the panels draw 59 to 61 frames a second.
- **Checked by** `test/constraintMotion.test.js` and `test/constraintPresets.test.js`;
  `browser-checks/constraintShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a bar
  dragged by a real pointer; and `webkitgtk/constraintMotion.js` in WebKitGTK (10 checks and the frame
  rates, a bar dragged by xdotool, run by hand through `meterButtonParts.py`). `componentCoverage.test.js`
  knows the motion settings for look settings.

## The Numpad (2026-11-30)

The thirty-third component, after the Constraint, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/NumpadRenderer.svelte`, `utils/numpadLayout.js`). A readout over a 3×4
  keypad, 1 to 9 then Clear, 0, Enter; the entry while typing, the committed value after; a value out of
  range refused in red, not clamped.
- **What moves already.** A key's colour as it is held, the readout's text. Nothing by itself.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole pad |
| Keys | 2 | Press flash, Ripple, Digit flight (the digit flying up to the readout) |
| Display | 2 | Cursor, Commit flash (and a shake when refused), Roll, Range |
| Demo | 2 | Type (values and Enter), Mistype (one out of range, refused, cleared, retyped) |

**Panels**, four, five tiles to a row, 212 wide so the captions keep to two lines: Attention (Console),
Keys (Neon), Display (Phosphor), Demo (Carbon; Receiver's readout was dark on dark). Every tile but
Attention's types by a Demo, each over a range of its own; the Demo panel's Mistype tile is 0 to 127, so
its 200 and its 999 are refused; nothing is sent.

### As built (2026-11-30)

- **The Demo presses keys through the pad's own rules** (`numpadPress`): a key every 0.34 s, down for
  0.15 s, a value left showing 1.3 s after Enter. What the readout shows, the refusals included, is what
  the pad would do; nothing is committed or sent. The hand is drawn on the key it last pressed.
- **A key pressed takes the Demo over**; two seconds after it is let go the Demo types again. The surface's
  value source for the pad, which returned early unless a key had been pressed, now tells it whether its
  Demo may play.
- **The roll is clipped by a nested `<svg>`**, which WebKit measures by its content: its check reads the
  viewport's attributes instead. The ripple spreads past the pad's edge, so the pad's svg lets it.
- **Refused, with the reason:** what plays as keys are pressed on a pad that takes no presses (not
  editable, no Demo); what is drawn in the readout where it is hidden; Roll where the readout goes blank
  after Enter.
- **Its shadows are cast.** In WebKitGTK the panels draw 60 to 62 frames a second.
- **Checked by** `test/numpadMotion.test.js` and `test/numpadPresets.test.js`;
  `browser-checks/numpadShowcase.mjs` in Chromium (in runAll), nothing sent through the Demos, a key
  pressed by a real pointer; and `webkitgtk/numpadMotion.js` in WebKitGTK (10 checks and the frame rates,
  a key pressed by xdotool, run by hand through `meterButtonParts.py`).

## The Panic (2026-11-30)

The thirty-fourth component, after the Numpad, in the run of the rest at full depth.

### What it is

- **What it draws** (`editor/PanicRenderer.svelte`, `utils/panicLayout.js`). An emergency button: a
  red-bordered face, its label, a summary of what it sends (all channels or one, reset controllers,
  centre the bend); it flashes when fired, since the silence it causes cannot be seen.
- **What moves already.** The flash, on a press, on Esc, and on leaving the panel.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole button |
| Alarm | 2 | Hazard (stripes running round), Beacon, Scope ticks (the sixteen channels, lit for those it reaches) |
| Fire | 2 | Shockwave, Sweep (the channels lit in turn as it sends), Sent tick |
| Demo | 2 | Drill (a hand presses it now and then) |

**Panels**, four, four tiles to a row: Attention (Graphite Studio), Alarm (Stompbox), Fire (Flightdeck),
Demo (Switchboard). The Fire buttons and the Demo's are pressed by a Drill; the Scope ticks button
silences the drums only (channel 10, labelled DRUMS OFF), so its ticks show the difference.

### As built (2026-11-30)

- **The Drill presses the button drawn, never sends.** Every 3.2 s a hand drawn as a ring comes down over
  the button (0.5 s) and presses it; the button flashes as it would. The shockwave, the sweep and the tick
  play on a real press or Esc as on the Drill's.
- **A real press takes the Drill over** (and is sent: it is the real button); two seconds after its flash
  ends the Drill resumes. The surface's value source for the button, which returned early unless it was
  flashing, now tells it whether its Drill may play.
- **Nothing is refused.** Every Panic button fires on Esc, editable or not, so what plays as it fires
  always has something to play on.
- **Its shadows are cast.** In WebKitGTK the panels draw 55 to 61 frames a second.
- **Checked by** `test/panicMotion.test.js` and `test/panicPresets.test.js`;
  `browser-checks/panicShowcase.mjs` in Chromium (in runAll), nothing sent through the Drill, a real press
  taking over; and `webkitgtk/panicMotion.js` in WebKitGTK (9 checks and the frame rates, a press by
  xdotool, run by hand through `meterButtonParts.py`). `componentCoverage.test.js` knows the motion
  settings for look settings.
- **A stale count, fixed along the way.** The caption checks since the Constellation's had each asked for
  at least 48 captions, the Constellation's sixteen presets times three, whatever their own count; each
  asks for its own now, and the Panic's twelve were the first to fall under it.

## The Touch strip (2026-11-30)

The thirty-fifth component, after the Panic, and the last of the instruments in the run of the rest at
full depth.

### What it is

- **What it draws** (`editor/RibbonRenderer.svelte`, `utils/ribbonLayout.js`). The Ribbon control in its
  flat style: a strip with a notch at the value, a glow while held, an optional readout and label. The
  pitch and mod wheels are the same control in their wheel styles, and their motion
  (`utils/wheelMotion.js`, The pitch and mod wheels) was built to fit a strip where it could; what a
  finger does on a strip was left for here.
- **What moves already.** The value under the finger, its spring back if it has one, and the wheels'
  motion that fits a strip.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole strip |
| Touch | 2 | Touch rings (where a finger lands), Trail (as it slides), Glow (under the finger): the strip's own |
| Light | 2 | Bend light, Fill rail, LED ladder: the wheels' settings that fit a strip |
| Readout | 2 | MIDI value, Values thrown: the same |
| Demo | 2 | Tap (a finger landing at one place after another: the strip's own), Sweep (the wheels') |

**Panels**, five, four tiles to a row, each strip laid across: Attention (Graphite Studio), Touch (Neon),
Light (Phosphor), Readout (Blueprint), Demo (Atelier). Every tile but Attention's is touched by a Demo:
tapped where a finger lands or lifts, swept where it slides.

### As built (2026-11-30)

- **Three settings and a demo added to the wheels' motion**, not a motion of its own: `touchRings`,
  `fingerTrail`, `touchGlow` and the `tap` demo, in `wheelMotionOf`, the inspector's Motion fields and the
  section defaults. The Tap lands at eight places in turn, down 0.48 s at each, one every 0.76 s; the
  finger drawn is a ring on the strip's middle line. A tap lifted throws the value, as a hand's would.
- **Refused on a wheel.** Touch and the Tap demo play where a finger lands, and a wheel is turned, not
  touched at a place: `wheelRefuses` says so and names the Ribbon style. The wheels' own refusals on a
  flat strip (Rolling ridges, Lift) stand.
- **Sets that keep it a strip.** Carbon, Diesel and Edge Light restyle the Ribbon as a wheel, so a strip
  panel in one of them refused its own presets and would not export; the panels use sets that keep it
  flat.
- **Its shadows were cast already** (the wheels'). In WebKitGTK the panels draw 61 to 62 frames a second
  with three strips touched.
- **Checked by** `test/stripMotion.test.js` and `test/stripPresets.test.js` (and `wheelMotion.test.js`,
  which knows the new demo); `browser-checks/stripShowcase.mjs` in Chromium (in runAll), nothing sent
  through a Demo, a real finger taking over; and `webkitgtk/stripMotion.js` in WebKitGTK (10 checks and
  the frame rates, a finger by xdotool, run by hand through `meterButtonParts.py`).
  `componentCoverage.test.js` knows the three settings for motion, not look.
- **The notch is not the wheels'.** The WebKit scenario first measured the finger against `.wheel-notch`,
  which the flat strip does not draw under that class; it checks what sits on the strip against its
  middle line, inside its length, instead.

## The Label (2026-12-01)

The thirty-sixth component, and the first of the layout and text controls, which the owner asked for at
the same depth as the instruments ("Also layout and text controls").

### What it is

- **What it draws** (`editor/CanvasControl.svelte`, its text). Words on a plate: HTML, a span the width
  of the room the line is aligned in, its glyphs inside; drawn as SVG instead where the words have an
  outline, a glow or a gradient.
- **What moves already.** The whole box (the animation engine), and the words themselves: the text
  engine (`utils/textEffects.js`) types them in, explodes them, rolls them through a reel, and swaps them
  as they change, the old words leaving on a ghost. The knob's name Label was the first to use that.
- **No section of its own** until now, and no value: a Label sends nothing.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole label |
| Arrive | 1 | Typewriter, Explode, Reel, Part, Wipe, Shimmer: the text engine, as the panel opens |
| Change | 1 | Roll, Push, Crossfade, Decode: the text engine, as the words change |
| Ink | 2 | Underline (drawn on), Marker (swept on behind), Caret, Marquee (too long: scrolled across and back) |
| Demo | 2 | Words (changed one after another), Type (typed a letter at a time and taken back) |

**Panels**, five, four tiles to a row, each tile a Label of its own synth words on a faint plate:
Attention (Graphite Studio), Arrive (Neon), Change (Blueprint), Ink (Atelier), Demo (Phosphor). The
Change tiles and Ink's Underline and Marker are changed by a Words demo, the Caret's typed; the Marquee's
words are too long for it.

### As built (2026-12-01)

- **A section of its own, `Label`**, on the Label type only: the four switches, the demo, the Demo's words
  and the marker's colour, with an editor of its own (`sections/LabelEditor.svelte`). A document saved
  before it opens with the section at its defaults: a control is stored as a difference from its type.
- **The marks measure the words.** Placed against the words' span, the caret sat at the plate's right
  end: the span is the label layout's, not the words'. A hidden copy of the words in the same face missed
  too, since where the layout puts the line depends on more than the alignment. The overlay
  (`editor/LabelMotion.svelte`) reads a range over the glyphs against the span, scaled back to the
  label's own pixels (the zoom, a Pulse's scale), and places the underline, the marker and the caret from
  that, against the font's size about the line's middle. Measured after Svelte has drawn the new words
  (`tick()`), or the caret ran a letter behind a typed word; not while the text engine's pieces are moving
  (a Push), or the marks would follow them, so again each frame for a while after a change.
- **The marker behind the words** is `z-index: -1` in a span that isolates itself while it is drawn.
- **The Marquee turns wrapping off** (`Text.Multiline.wrapMode: 'none'`, in the preset), since words that
  wrap never overflow; it moves the words' span with the `translate` property, which composes with the
  transforms the span already has, from the words' start at the room's left to their end at its right,
  at 60 px a second, resting 1.2 s at each end.
- **The Demo says words through the control.** CanvasControl draws `labelDemoText` in place of the
  label's own, so the text engine sees the words change and plays its swaps, as it would for a script.
  An empty word in Type's gap is a zero-width space, so the words' span (and the caret on it) stays.
- **What takes the Demo over is words written to it**, since a Label takes no hand: its own words
  changing (a script, an edit) stop the Demo for two seconds after the last. The Preview surface's value
  source tells it whether it may play (`__testSignals`); a Demo on a label showing a control's words is
  refused, as is what is drawn along words that follow a curve.
- **Checked by** `test/labelMotion.test.js` and `test/labelPresets.test.js`;
  `browser-checks/labelShowcase.mjs` in Chromium (in runAll), nothing sent through a Demo, words written
  taking over, the marks measured against a range over the words; and `webkitgtk/labelMotion.js` in
  WebKitGTK (8 checks and the frame rates, run by hand through `meterButtonParts.py`): 59 to 62 frames a
  second.

## The Combobox (2026-12-01)

The thirty-seventh component, the second of the layout and text controls.

### What it is

- **What it draws** (`editor/CanvasControl.svelte`). A box with the chosen option's words and an arrow
  (a CSS triangle); its list is the Preview surface's (`editor/PanelPreviewSurface.svelte`,
  `.panel-combobox-menu`), floated under the box (`utils/floatingUi.js`).
- **What moves already.** The whole box (the animation engine), and its words: the shown option is
  text, so the text engine's swaps play on it as the choice changes.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole box |
| Choose | 1 | Roll, Push, Crossfade, Decode: the text engine, as the choice changes |
| Open | 2 | Arrow turn, Drop (the list, its rows one after another), Glide (one highlight block), Pick flash |
| Place | 2 | Dots (an option each, the chosen lit), Count (3/8) |
| Demo | 2 | Step (the next in turn), Jump (any other) |

**Panels**, five, four tiles to a row, each tile a combobox of a synth's options (waveforms, filter types,
voice modes, arp modes, reverbs): Attention (Graphite), Choose (Pop), Open (Frost), Place (Eurorack), Demo
(Ivory). The Choose tiles, Pick flash and Place's are chosen by a Step demo; the list's Arrow turn, Drop
and Glide wait for a hand.

### As built (2026-12-01)

- **A section of its own, `Combobox`**, on the Combobox type only: six switches and the demo, its
  editor's Motion section (`sections/ComboboxEditor.svelte`).
- **The overlay (`editor/ComboboxMotion.svelte`) draws over the box**: the flash, the dots, the count.
  The arrow turning is a class CanvasControl puts on the arrow while the surface says the list is open
  (`previewAriaExpanded`), with a transition only where motion is allowed, so under reduced motion it
  still turns, at once.
- **The list's motion is the surface's**, which draws the list: Drop is a CSS animation on it and one on
  each row, each row's delay a stagger later (`rowDelay`); Glide is one block under the rows, placed on
  the row the pointer is over or the keys focus, moved by a transition, the rows' own hover background
  off under it.
- **The Demo chooses through the control**: CanvasControl draws `comboboxDemoText` in place of the
  shown option, so the swaps play; nothing is sent, the value is the combobox's own. It goes on from the
  real choice; the list opened holds it, and two seconds after it closes (or a choice with the keys) it
  chooses again.
- **A list is kept inside the panel.** In the first Open panel, one row of tiles high, every list slid up
  over the box it hangs from, arrow and all: the placement flips and then shifts to stay visible, by
  design. The showcase panels have room under the row for a list to open below; the Chromium check holds
  that it does.
- **Refused:** the dots on more than twelve options (the Count instead), a Demo on fewer than two.
- **Checked by** `test/comboboxMotion.test.js` and `test/comboboxPresets.test.js`;
  `browser-checks/comboboxShowcase.mjs` in Chromium (in runAll), nothing sent through a Demo, the list
  opened by a hand taking over; and `webkitgtk/comboboxMotion.js` in WebKitGTK (7 checks and the frame
  rates, lists opened by xdotool, run by hand through `meterButtonParts.py`): 61 to 62 frames a second.

## The Listbox (2026-12-01)

The thirty-eighth component, the third of the layout and text controls.

### What it is

- **What it draws** (`editor/ListboxRenderer.svelte`, `utils/listboxLayout.js`). A list that stays open:
  rich rows (icon, subtitle, badge, swatch, headers), selection styles, zebra or cards, a scrollbar, a
  filter, a now-playing mark. Visual only: the Preview surface drives selection, scroll and hover.
- **What moves already**, its own settings: a hover animation on the row under the pointer (glow, slide,
  scale, icon reveal), the selection indicator sliding between rows (Animate), smooth scrolling,
  and faded edges.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole list |
| Hover | 1 | Glow, Slide, Scale, Icon: its own hover animation |
| Select | 1, 2 | Glide, Smooth scroll (its own); Pick flash, Pick pulse (new) |
| Rows | 2, 1 | Cascade (new); Fade edges (its own) |
| Demo | 2 | Browse (the highlight walked down, a pick now and then, scrolling), Jump |

**Panels**, five, four tiles to a row, each tile a bank of ten patches, more than it shows, a glyph each:
Attention (Frost), Hover (Neon), Select (Graphite Studio), Rows (Ivory), Demo (Phosphor). Hover's and
Select's are browsed by a Demo.

### As built (2026-12-01)

- **Four settings in the Listbox's own section** (`pickFlash`, `pickPulse`, `cascade`, `demo`), in its
  editor's new Motion section; the older ones are presets as they stand.
- **The Demo draws in the renderer**: it replaces the highlight, the pick and the scroll as drawn (not the
  surface's session), so what plays under the pointer and on a pick plays, and nothing is sent. Browse
  keeps the highlighted row in the middle of the view (`scrollToShow`); with a Smooth scroll the list
  glides there, otherwise it jumps. A pointer over the list (the surface's hover index) holds it, and two
  seconds after it leaves, or after a pick, it browses on from the real pick.
- **The flash and the pulse are laid over the picked row**, the cascade a CSS animation on each row with a
  stagger, filled backwards only, so the hover's own transforms are not held under it once it is done.
- **Frost draws its rows as cards** with the pick in a colour near theirs: on its panel the browsing could
  not be seen, so Frost shows Attention and Graphite Studio's bar the picks.
- **Refused:** what plays under the pointer on a list with Hover off; the Icon reveal on rows with no
  icons; the Glide and a Demo on a list that picks several.
- **Checked by** `test/listboxMotion.test.js` and `test/listboxPresets.test.js`;
  `browser-checks/listboxShowcase.mjs` in Chromium (in runAll), nothing sent through a Demo, a pointer
  taking over; and `webkitgtk/listboxMotion.js` in WebKitGTK (8 checks and the frame rates, run by hand
  through `meterButtonParts.py`): 61 to 62 frames a second. The scroll is checked once the highlight has
  rested 400 ms: a Smooth scroll is still gliding for 320 ms after a move.

## The Text input (2026-12-01)

The thirty-ninth component, the fourth of the layout and text controls.

### What it is

- **What it draws** (`editor/CanvasControl.svelte`). A native `<input>` on the control's plate: the
  browser draws the field, its words and its caret. Its placeholder is the Text section's words; its value
  is committed on Enter or on leaving it (`PanelPreviewSurface.svelte`, handleTextFieldKeyDown and blur).
- **What moves already.** The whole box (the animation engine); nothing of the field.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole field |
| Focus | 2 | Focus ring, Focus line, Float name (the placeholder floated above while there are words) |
| Type | 2 | Key flash, Count (letters), Commit flash |
| Demo | 2 | Type (a letter at a time, taken back), Words (one name after another) |

**Panels**, four, four tiles to a row, each a field named "Patch name": Attention (Pop), Focus (Blueprint),
Type (Graphite), Demo (Eurorack). A field moves only as it is typed in, so every tile but Attention's is
typed into by a Demo, each with names of its own.

### As built (2026-12-01)

- **A section of its own, `TextInput`**, on the Text input type only: six switches, the demo and the
  Demo's words, in its editor's Motion section (`sections/TextInputEditor.svelte`).
- **Drawn round the field** (`editor/TextInputMotion.svelte`): what is inside a native field is the
  browser's, so the ring, the line, the floated name, the flashes and the count are an overlay. The field's
  own handlers are composed, not replaced: CanvasControl notes focus, the keys struck and what a hand has
  typed before it commits, and passes them on.
- **The Demo types through the field's value**: CanvasControl puts `tiDemoText` in the field in place of the
  committed value. Nothing is sent, since only a commit sends and the Demo commits nothing; focus takes it
  over and gives the field its own value back, and two seconds after the field is left it types again. Its
  typing is the Label's (`typeAt`), at the same pace.
- **Under reduced motion** the transitions are off, not the marks: a hand's focus lights the ring at once.
- **Refused:** what plays as a hand types on a field no hand can type in (no keyboard, not focusable), with
  no Demo; Float name on a field with no placeholder.
- **The ring and the name hang past the field**, and a control's content box clips: the first pictures
  showed neither, though every check that measured them passed, since a box measured is not a box seen.
  The content hangs while either is on, as a slider's labels already did; both checks now read the clip.
- **The Demo has the keys while it has words in the field**, not the whole time it plays: lit from the
  first letter, let go in the gap between words, so the ring and the line show the typing, not the Demo.
- **Checked by** `test/textInputMotion.test.js` and `test/textInputPresets.test.js`;
  `browser-checks/textInputShowcase.mjs` in Chromium (in runAll), nothing sent through a Demo, a hand typing
  and taking over; and `webkitgtk/textInputMotion.js` in WebKitGTK (7 checks and the frame rates, a click
  into a field by xdotool, run by hand through `meterButtonParts.py`): 59 to 62 frames a second.

## The Number and the Range (2026-12-01)

The fortieth and forty-first components, the fifth and sixth of the layout and text controls: two
spinners on one engine, so one motion and one section between them.

### What it is

- **What it draws.** Parts (`editor/InteractivePartRenderer.svelte`), the Knob's and the Slider's engine:
  a Number is a `decrement`, a `valueField` and an `increment`; a Range a `lowField`, the two steppers and
  a `highField`, with the steppers acting on the active end. In Preview each field is a native `<input>`
  a hand can type a number into, its value the surface's (`previewValueField`, `previewEditableFields`).
- **What moves already.** The whole spinner (the animation engine) and its states. The text engine cannot
  play on the fields: in Preview they are native fields, whose letters it cannot cut.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole spinner |
| Count | 2 | Field flash, Old value (floating away the way it went), Edge glow (on that side) |
| Step | 2 | Step flash (the − or + it went by), Throw (+1), Bar (to the value; low to high) |
| Demo | 2 | Count (a few steps up and back; a Range's ends spread and close), Wander |

**Panels**, four each, four tiles to a row, each a spinner of a musical value with its own bounds (tempo,
transpose, velocity, octave; a key range, a velocity range, channels, bars): Number in Graphite Studio,
Neon, Blueprint and Phosphor; Range in Frost, Graphite, Eurorack and Ivory. Every tile but Attention's is
moved by a Demo.

### As built (2026-12-01)

- **The Count group was the text engine's first**, its odometer and reel on the fields, as on the Knob's
  readout. They never played: the first check found the fields empty to it, since in Preview they are
  inputs. What plays as the value changes is drawn round the field instead, an overlay
  (`editor/SpinnerMotion.svelte`) placed from the parts' offsets.
- **A section of its own, `Spinner`**, on both types: six switches and the demo.
- **The Demo draws through a copy of the session.** CanvasControl resolves the spinner again from a copy
  of its session holding the Demo's values, so its parts, its states and its fields follow while the
  session is never written and nothing is sent; the fields' values are the surface's, so it puts the
  Demo's numbers in their descriptors as well. The section is read from the control as the surface gives
  it, not as drawn, or the Demo would feed itself. Pressing takes it over; it starts again from the value
  the hand left.
- **Refused:** a Demo or the Bar on a spinner with no room between Min and Max.
- **Checked by** `test/spinnerMotion.test.js` and `test/spinnerPresets.test.js`;
  `browser-checks/spinnerShowcase.mjs` in Chromium (in runAll, one check for both), nothing sent through a
  Demo, a press taking over; and `webkitgtk/spinnerMotion.js` in WebKitGTK (9 checks and the frame rates,
  run by hand through `meterButtonParts.py`): 61 to 62 frames a second.

## The Progress bar (2026-12-01)

The forty-second component, the first of the last group of layout controls.

### What it is

- **What it draws.** The Meter's engine laid across (`editor/MeterRenderer.svelte`): a track with its fill
  clipped, or a row of segments, as the control set says; or, where the set draws it as a device (its
  parts, `models/meterDeviceParts.js`), that device instead, unless its form is Original parts.
- **What moves already.** The whole bar, and its level: a meter's test signal moves it in Preview.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole bar |
| Fill | 2 | Stripes (running along the fill), Shimmer (a light sweeping along it) |
| Done | 2 | Done flash, Marks (each quarter, lit as passed), Percent (on a chip at the fill's end) |
| Demo | 2 | Load (unevenly, held full, again), Stages (a quarter at a time) |

**Panels**, four, four tiles to a row, each a bar in its Original parts: Attention (Graphite Studio), Fill
(Neon), Done (Graphite), Demo (Eurorack). Every tile but Attention's is filled by a Demo.

### As built (2026-12-01)

- **A section of its own, `Progress`**, on the Progress bar only, its editor's Motion section.
- **The Demo is a test signal**: the surface gives the bar the Demo's level (`progressLevel`, two more
  kinds of `meterTestLevel`) where it gives a meter its test signal's, on the same ticker (which had to be
  told the Demo moves, or it stopped itself), so a value given to the bar takes it over by the meter's own
  rule.
- **Most sets draw the bar as a device.** The first check found no fill in Eurorack's bars: 64 of the 79
  built-in sets draw a Progress bar from its parts, not the meter renderer. What draws on the fill is refused
  there with the way out (Original parts), and the showcase's tiles are in their Original parts. On the
  renderer's own drawing it works on a track and on a row of segments alike: one snippet, a layer as long
  as the lit part for the stripes and the light, the marks and the chip along the row.
- **The percentage is on a chip.** Blueprint draws a 6 px row of segments; dark words inside it could not
  be read. The chip reads on any fill, past its end until near the end, then inside.
- **Refused:** what draws on the fill where a set draws the bar as a device; Percent on a bar that stands
  up; a Demo on a bar that shows a control's value.
- **Checked by** `test/progressMotion.test.js` and `test/progressPresets.test.js`;
  `browser-checks/progressShowcase.mjs` in Chromium (in runAll); and `webkitgtk/progressMotion.js` in
  WebKitGTK (4 checks and the frame rates, run by hand through `meterButtonParts.py`): 58 to 62 frames a
  second.

## The Shape (2026-12-01)

The forty-third component.

### What it is

- **What it draws** (`editor/ShapeRenderer.svelte`, `utils/shapePrimitives.js`). One SVG path in the
  control's box: a rectangle, an ellipse, a line corner to corner, or a polygon, filled and stroked.
- **What moves already.** The whole box (the animation engine). It is scenery: folded into the panel's
  still ground, since its type declares nothing that can change.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole shape |
| Line | 2 | Draw on (as the panel opens), March (dashes round it), Trace (a bright run along it) |
| Body | 2 | Spin, Ripple (rings of its outline), Glow |
| Demo | 2 | Morph (a circle, a triangle, a hexagon, a star, and back to its own) |

**Panels**, four, four tiles to a row, each a shape of its own kind and colours (a ring, a hexagon, a star,
a rounded plate, a triangle): Attention (Graphite Studio), Line (Blueprint), Body (Neon), Demo (Atelier).

### As built (2026-12-01)

- **In the Shape section itself**: six switches and the demo beside its kind and colours, the editor's new
  Motion section; no section of its own was needed.
- **CSS on copies of the one path**, measured one long (`pathLength`), so the dashes, the draw-on and the
  trace are fractions of the outline whatever its size; the spin is the `rotate` property on the svg itself,
  and the rings the `scale` property about the view box's centre, which composes with each copy's rotation
  attribute where a CSS `transform` would replace it. The only clock is the Morph's.
- **The path stays a direct child of the svg, its rotation on itself**, as it was before the motion: the
  first cut wrapped it in a group carrying the rotation, and the behaviour harness, which reads
  `svg.shape > path` and its `transform`, timed out on the Shape's case (b9, 2026-12-01).
- **A Shape with motion is not scenery**: `isScenery` keeps it live, as the Label's rule does; at its
  defaults it folds as before.
- **The Morph holds for a write**: a Shape takes no hand, so a change written to it (its kind, its colours)
  holds the Demo two seconds after the last.
- **Refused:** Ripple, Glow and Morph on a line, which has no outline.
- **Checked by** `test/shapeMotion.test.js` (the numbers, the catalogue, the refusal, the scenery rule, the
  panels); `browser-checks/shapeShowcase.mjs` in Chromium (in runAll); and `webkitgtk/shapeMotion.js` in
  WebKitGTK (5 checks and the frame rates): 60 to 62 frames a second.

## The Tab container (2026-12-01)

The forty-fourth component, the second of the layout controls.

### What it is

- **What it draws** (`editor/TabContainerRenderer.svelte`, `utils/tabContainerLayout.js`). A strip of tabs
  along one edge (or page buttons), and the page: a container whose children are those on the page showing
  (`Core.tabPageId`), the others not drawn, hit or selectable.
- **What moves already.** The whole box (the animation engine). The page is a bindable port (`pageIndex`):
  a tab clicked in Preview, a binding or a script changes it, and the strip's tab and the page jump to it.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole container, scaled less than a control |
| Strip | 2 | Slide (a bar gliding to the tab showing), Flash (the new tab), Ring (spreading from it) |
| Page | 2 | Slide in (from the side it went), Fade in, Name (thrown up over the page), Dots (a dot per page) |
| Demo | 2 | Tour (the pages in turn) |

**Panels**, four, four tiles to a row, each a container with three pages of its own (OSC: two knobs,
FILTER: three sliders, AMP: two buttons; nothing bound): Attention (Rackmount), Strip (Eurorack), Page
(Studio White), Demo (Flightdeck). All but Attention's are paged by the Tour, so each plays by itself.

### As built (2026-12-01)

- **In the TabContainer section itself**: seven switches and the demo, the editor's new Motion section; the
  Accent swatch is offered whenever any of it is on, since the bar, the flash and the dots take it.
- **An overlay over the container** (`editor/TabMotion.svelte`), after its children so the name is over the
  page: the bar a CSS transition, the flash, the ring and the name a clock run only while one fades.
- **The page comes in on the layer that holds its children** (`.children-origin`), by the Web Animations
  API: from the side it went along the strip (a later page from the right or below), faded up. No child is
  drawn twice or mounted again for it; the page's clip holds it.
- **The Demo's page is drawn, never written**: CanvasControl draws the container from a copy on the Demo's
  page (`TabContainer.pageIndex`), so the strip's tab and the children shown follow while the session is
  untouched and nothing is sent. A press anywhere on the container holds it (a tab, or a control on the
  page); two seconds after it lets go, or after a page set by a binding, it carries on from there.
- **Refused:** all but Attention on a container with one page; Slide, Flash and Ring with the strip hidden;
  Slide on a strip that is one button stepping through the pages (`cycleButton`).
- **The marks follow the page once it is drawn**, two frames on. A page change mounts the new page's
  controls, and in WebKitGTK that frame took up to 560 ms on the Strip panel (Eurorack's knobs, three
  containers changing at once): the bar's 300 ms glide, the flash and the fade were over before anything was
  painted. So the bar, the flash, the ring, the name and the dots start after the page has been drawn, and
  the page's entrance is made at once but paused on its first frame (`fill: backwards`), played then; the
  new page is never seen in its place before it comes in. The long frame is the mount's, a hand's page change
  costs the same, and held on one page the container runs at 61 frames a second.
- **Checked by** `test/tabMotion.test.js` (the numbers, the catalogue, the refusals, the panels);
  `browser-checks/tabContainerShowcase.mjs` in Chromium (in runAll, 13 checks); and
  `webkitgtk/tabContainerMotion.js` in WebKitGTK (10 checks, a tab clicked by xdotool): 61 frames a second held
  on a page, 22 to 37 across the Demo's page changes, the longest frame the mount's.

## The Scroll area (2026-12-01)

The forty-fifth component, the third of the layout controls.

### What it is

- **What it draws** (`editor/ScrollAreaRenderer.svelte`, `utils/scrollAreaLayout.js`). A clip over its
  children, moved by the scroll position, and a scrollbar on each axis with something past its edge. The
  extent is measured from the children, never set.
- **What moves already.** The whole box (the animation engine). The position is the wheel's, the bar's or a
  binding's (`scrollX`, `scrollY`), and the content jumps to it.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole area, scaled less than a control |
| Content | 2 | Glide (to where the wheel takes it), Spring (past an end, and back), Fade (at an edge with more) |
| Bar | 2 | Light (the thumb lit while it moves), Readout (how far, in the corner), Hint (a chevron) |
| Demo | 2 | Browse (a view at a time down and back, as a page key would), Drift (end to end) |

**Panels**, four, four tiles to a row, each an area holding twelve patch names, more than fits: Attention
(Cassette Deck), Content (Broadcast), Bar (Heritage), Demo (Phosphor). Content's, Light's and Readout's are
browsed by a Demo, so each plays by itself; Hint's is not, since it is there until the area is scrolled.

### As built (2026-12-01)

- **In the ScrollArea section itself**: six switches, the demo and an Accent colour (a set's accent, like
  the tab strip's), offered whenever any of it is on; the editor's new Motion section.
- **Where the content is drawn is the overlay's** (`editor/ScrollMotion.svelte`), handed to CanvasControl,
  which places the children and the thumb there: the glide's, the spring's and the Demo's positions are drawn
  while the session's stays the hand's or a binding's, and nothing is sent. The glide closes on its target by
  a time constant (70 ms), so a wheel notch arriving mid-glide carries on from where it is drawn.
- **Browse jumps**, as a page key would, and glides only with Glide on; arriving at an end it pushes on it, so
  a Spring springs back there. Drift starts from where the content was.
- **The fade is a mask on the clip** (`mask-image`, and `-webkit-mask-image` for WebKitGTK), only on the edges
  with more past them; not motion, so it stays under reduced motion.
- **A hand**: a press on it or the wheel over it holds the Demo; two seconds after, it carries on from the
  position the hand left. The wheel is listened for on the window, passively, so the surface's own wheel
  handler is untouched.
- **Refused:** all but Attention on an area whose content all fits along the way it scrolls; Light with no
  scrollbar (`scrollbarSize` 0).
- **Checked by** `test/scrollMotion.test.js` (the numbers, the catalogue, the refusals, the panels);
  `browser-checks/scrollAreaShowcase.mjs` in Chromium (in runAll, 15 checks); and
  `webkitgtk/scrollAreaMotion.js` in WebKitGTK (7 checks, a real wheel notch through xdotool), at 55 to 62
  frames a second.

## The Image (2026-12-01)

The forty-sixth component, the fourth of the layout controls.

### What it is

- **What it draws.** Nothing of its own: an Image is a box whose Background fill is a picture (`imageSrc`,
  fit by `imageFit`), which CanvasControl draws as the box's own CSS background (`absorbs-fill`).
- **What moves already.** The whole box (the animation engine), and a keyframe animation's colour channels
  on the fill. It is scenery: folded into the panel's still ground, since its type declares nothing that can
  change.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole picture |
| Picture | 2 | Drift (zooming and panning across), Develop (from grey, soft and pale), Reveal (wiped on) |
| Light | 2 | Sheen (sweeping across now and then), Tilt (toward the pointer, a glare where it is) |
| Demo | 2 | Look around (a hand going round, tilting it) |

**Panels**, four, four tiles to a row, each a picture of its own drawn as SVG by the panel script, so the
showcase carries no files (a sunset over a grid, peaks under stars, a waveform poster, a circuit, an aurora):
Attention (Gemstone), Picture (Pinstripe), Light (Chronograph), Demo (Flightdeck).

### As built (2026-12-01)

- **A section of its own**, `Image`, on the Image type (`sections: ['Background', 'Image', 'Effects']`), at
  its defaults nothing at all; QA-02 exempts it with the other motion sections, and the C++ colour table is
  regenerated for it.
- **The motion draws the picture itself** (`editor/ImageMotion.svelte`): a copy of the box's own fill in three
  nested layers, so the wipe (a clip-path), the develop (a filter and an opacity) and the drift (a transform)
  each animate one property on one element; the box stops drawing its own picture under it (`.img-own`,
  `background-image: none !important`), or a faded or wiped copy would show the original through.
- **The tilt is the box's**: a perspective rotation handed up to CanvasControl and put on the box, toward the
  side the pointer is on (up to 9 degrees), following it by a time constant, with a radial glare where it is.
  Listened for on the window, so the Preview surface's own pointer handling is untouched.
- **The Demo's hand is drawn** (a ring going round an ellipse inside the picture, once every 4.2 s) and tilts
  the picture whether Tilt is on or not; a real pointer over it takes over, and two seconds after it leaves,
  the hand carries on.
- **An Image with motion is not scenery**: `isScenery` keeps it live, as the Label's and the Shape's rule do.
- **Refused:** all but Attention on an Image with no picture.
- **Checked by** `test/imageMotion.test.js` (the numbers, the catalogue, the refusal, the scenery rule, the
  panels); `browser-checks/imageShowcase.mjs` in Chromium (in runAll, 12 checks, a real pointer); and
  `webkitgtk/imageMotion.js` in WebKitGTK (8 checks, the pointer moved by xdotool), at 62 frames a second.

## The Group and the Container (2026-12-01)

The forty-seventh component, the last of the layout controls, and with it the last of the showcase's list.

### What it is

- **What it draws.** A Container is a box that holds controls (`Children`), clipped or not; a Group is a
  Container with a title (`Text`, `Icon`, `ContentLayout`). Neither has a renderer of its own: the box is its
  Background, and what it holds is drawn by its children.
- **What moves already.** The whole box (the animation engine), and what it holds, each by its own motion.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Pop in, Beat pulse: the whole section, scaled less than a control |
| Frame | 2 | Trace (a light round the border), Brackets (drawn in at the corners), Glow (breathing) |
| Inside | 2 | Lit (while a hand is on something in it), Cascade (what it holds arriving one by one) |
| Demo | 2 | Spotlight (a light from control to control) |

**One set of presets for both types**, in the library under Group and Container: they share the section,
`Frame`, so each preset fits either (`presetDoesNotFit` asks only for the section).

**Panels**, four, four tiles to a row, each a section of a synth (OSC, FILTER, AMP, LFO, FX) holding three
knobs and a button, nothing bound: Attention (Valve Console), Frame (Compact Rack, on Containers), Inside
(Hi-Fi) and Demo (Laboratory), on Groups. Each tile's accent is its look's own, since some sets' accents are
too quiet on their own frames (Compact Rack's is a dull brass).

### As built (2026-12-01)

- **A section of its own**, `Frame`, on both types, beside `Effects`; at its defaults nothing at all. QA-02
  exempts it; the C++ colour table is regenerated for its accent, which follows a set's accent (the set files
  are regenerated with it) until an author chooses one.
- **An overlay over the frame and what it holds** (`editor/FrameMotion.svelte`), placed after the children:
  the light and the brackets an SVG of paths one long, dashed; the trace's halo a wider, fainter copy rather
  than a filter, which WebKitGTK would run again every frame the light moves.
- **The cascade is on what it holds**: each of the layer's own children (a control, or the still ground the
  scenery folds into) faded and lifted in by the Web Animations API, in reading order (rows top to bottom,
  each left to right), held on its first frame until its turn; nothing is drawn twice or mounted again.
- **Lit and the Demo follow a hand**: a press on anything inside lights the frame and holds the Spotlight;
  letting go fades the light (at once under reduced motion: it says where the hand is, so it stays) and, two
  seconds after, the ring carries on.
- **Refused:** Cascade and Spotlight on a frame that holds nothing.
- **Checked by** `test/frameMotion.test.js` (the numbers, the catalogue, the refusal, the panels);
  `browser-checks/frameShowcase.mjs` in Chromium (in runAll, 11 checks, a hand on a knob); and
  `webkitgtk/frameMotion.js` in WebKitGTK (5 checks, a press by xdotool), at 61 to 62 frames a second.

With the Group and the Container, every component on the list has its showcase: forty-seven, at the depth
the owner asked for.

## After the list (2026-12-01)

The animation editor was reviewed in the running app once the list was done, and two things the showcase
itself left wrong were found: the Motion sections of eight components (Label, Combobox, Text input, Number,
Range, Progress bar, Image, Group and Container) were given editors but no inspector tab, so they can only be
set by a preset; and the 515 presets that only set a component's settings leave no link and are not shown in
the Animation tab. Both, with the rest of what the editor needs next, are in
`docs/design/animation-editor-handoff.md`.

## The Menu Bar (2026-12-10)

The Menu Bar came after the list (it was added with main's menus), and had states and an Animations section
but no presets of its own: the library opened on nothing for it. It has them now.

### What it is

- **What it draws.** A row of titles across the top of a panel (`MenuBar`'s rows, `barTitles`), each opening a
  menu of its own; the title open or under the keys is drawn lit (`titleStyle`: a fill, an underline or a
  colour).
- **What moves already.** The whole bar (the animation engine). Nothing in the bar moved on its own.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Pulse, Breathe, Look here, Drop in, Beat pulse: the whole bar, scaled less than a control |
| Title | 2 | Slide (a line gliding to the title lit), Flash (over a title as it opens), Ring (spreading from it) |
| Demo | 2 | Tour (the titles lit in turn, as if opened, nothing opened) |

Nine presets. **Panels**, three, two tiles to a row, each a synth's bar (Patch, MIDI, View, Help, nothing
bound): Attention (Atelier), Title (Blueprint) and Demo (Neon), the last two with the Tour on so the Title
presets play without a hand.

### As built (2026-12-10)

- **Four settings on the `MenuBar` section**, `indicator`, `titleFlash`, `titleRipple` and `demo`; at their
  defaults nothing at all. Their tab is Menu bar's own, under Motion.
- **An overlay over the bar** (`editor/MenuBarMotion.svelte`), HTML, placed where the browser laid each title
  out (`[data-menubar-item]`): the line a box at the title's foot, gliding by a CSS transition; the flash and
  the ring a box each over the title, in the bar's accent (else its Lit colour). Nothing is filtered.
- **The Tour lights a title through the bar's own `lit`**, so the bar draws it as its keys would, and the
  flash and ring play on it as on a title opened. Only titles the bar shows take part. A press on the bar, or
  any menu opened or title lit by a hand or the keys, holds it; two seconds after, it carries on.
- **Refused:** every Title and Demo preset on a bar with no title that can be picked; the Tour on a bar with
  one; the Slide on a bar whose `titleStyle` is already an underline.
- **Checked by** `test/menuBarMotion.test.js` (the numbers, the catalogue, the refusals, the panels);
  `browser-checks/playerMenuBar.mjs` in Chromium (its `motion` case: the line under the title hovered, then
  the next, a click's flash and ring, the line gone with the menu); and `webkitgtk/menuBarMotion.js` in
  WebKitGTK (10 checks, a pointer and a
  click by xdotool), at 62 to 63 frames a second, with a menu open or not.

## The Curve Display (2026-12-14)

The Curve Display came in from a branch that left main before components had presets of their own (it was
merged on 2026-12-13), and had states and an Animations section but no motion and no presets: the library
opened on nothing for it, and the test that every type opens on a component of its own exempted it. The
owner chose to design it as the others were, and approved the list below.

### What it is

- **What it draws.** One of three things (`Curve.mode`): one filter's response with a dot at its cutoff, an
  equaliser's bands added together with a numbered dot each, or an oscillator's waveform over a few cycles
  with a dot for its width and level (`utils/curveLayout.js`). It holds no value a synth hears: its values
  are its own or follow other controls, and a drag of a dot moves those.
- **What moves already.** The whole display (the animation engine), and the curve as its values change.
  Nothing eased, lit or said anything about the change.

### The catalogue

| Group | Phase | Presets |
|---|---|---|
| Attention | 1 | Look here, Beat pulse: the whole display |
| Curve | 2 | Draw on, Morph, Ghost, Line glow |
| Dot | 2 | Grow under hand, Ripple, Guides, Drag readout |
| Filter | 2 | Peak glow, Cutoff line, Stop band |
| EQ | 2 | Band lit, Gain thrown, Flat tick |
| Wave | 2 | Scroll, Scan dot, Level breath |
| Demo | 2 | Sweep (a filter), Band tour (an equaliser), Shape cycle (a waveform) |

Twenty-two presets. **Panels**, seven, four tiles to a row, each tile set to draw what its preset shows:
Attention (Atelier), Curve (Blueprint), Dot (Chrome), Filter (Aerospace), EQ (Receiver), Wave (Phosphor)
and Demo (Neon). The Filter and EQ tiles are moved by their Demo so they play without a hand; the Dot
tiles wait for one; a script changes two filters' type (Morph, Ghost) and one waveform's level (Level
breath), which no Demo does.

### As built (2026-12-14)

- **Eighteen settings on the `Curve` section** (`utils/curveMotion.js`): sixteen switches, `morphMs` and
  `demo`; at their defaults nothing at all. Their tab is Curve's own, under Motion, where a mode's own
  switches show only in that mode.
- **Drawn by the renderer, on a clock of its own** (`editor/CurveDisplayRenderer.svelte`), only while a
  Demo runs, a waveform scrolls or something fades. Nothing is filtered: the line's glow is a wide stroke
  under it and the peak's a gradient, so WebKitGTK has no filter to rerun under what moves. Draw on is the
  curve's own clip let out from the left.
- **A change of shape is a change of what the curve is** (`curveShapeKey`): a filter's type or slope, an
  equaliser's kinds, a waveform. Morph mixes the two shapes as heights sampled across the plot, so two
  curves with different points morph; a waveform that scrolls is not eased, since its points are not where
  they are drawn.
- **A Demo moves the drawing, never a value.** The renderer lays the Demo's cutoff and resonance, band
  gain or shape over what it was given, so the display's stored values, its links and their controls are
  untouched and nothing is sent. Band tour takes each band from its own gain up, down through flat and
  back, with that band in hand, so Band lit, Gain thrown and Flat tick all play on it. A hand on a dot
  (`__held`) stops it; `DEMO_RESUME_MS` after the hand lets go it carries on.
- **The preview surface tells it three things** (`applyCurveValueSource`): whether a hand holds a dot
  (`curveHeld` in the control's session, set and cleared with the drag), which dot the pointer is over
  (`curveHover`, read on pointer move only while Grow is on) and whether a Demo may run (`testSignals`).
- **What happened is stamped later than the frame it is drawn in.** The effects note a change with the
  time it happened; the clock's `now` is the last frame's, a moment earlier. The fades treat a negative
  age as none, or a change that came every frame (a swept filter's line) was never lit.
- **Under reduced motion** nothing moves and no Demo runs, and what only says where the curve is, is
  still drawn: the stop band, the cutoff's line, the peak's light, the band in hand's bell, a dot grown
  under the hand, the guides and the drag readout. Found in the app on a Windows machine with Animation
  effects off (2026-12-14), where the Filter panel first showed three plain curves.
- **Refused** (`curveRefuses`): a Filter, EQ or Wave preset, or a Demo, on a display drawing something
  else, with the mode to set; what plays under the hand (the four Dot presets and Gain thrown) on a display
  that is not Editable or shows no dot.
- **Checked by** `test/curveMotion.test.js` (the numbers, the fields, the catalogue, the refusals, the
  panels) and `browser-checks/curveShowcase.mjs` in Chromium (every group, a hand taking a Demo over, no
  stored value changing, reduced motion).
- **Not run:** `webkitgtk/curveMotion.js`, the WebKitGTK scenario (every group but Attention, a real hand
  by xdotool, frame rates). It was written on Windows, where there is no WebKitGTK, so nothing here has
  been seen drawn or timed in WebKit; and the Curve Display has no script verbs for its motion (the fields are exempt in
  `componentCoverage.test.js`, as every component's are).
