# When an animation is set off again, and when its state ends

*Decided and built, 2026-12-02.* Two questions the Animation tab asks of each animation they apply to:
what it does when it is set off again while it still plays, and what it does when the state that
holds it ends. Each answer is one setting on the animation (`again`, `release`), read by both players.
Unset, each is what the runtime always did, so no saved panel and no exported plug-in moves
differently for having been made before.

The code: `utils/animationFollowUps.js` (the settings, what is offered where),
`utils/keyframePose.js` (where a CSS keyframe run has got to), `utils/keyframeAnimation.js`
`createKeyframePlayer` (keyframes, played by CSS), `utils/keyframePlayer.js` (sequences, played by
anime.js). Tests: `test/animationFollowUps.test.js`; `browser-checks/animationFollowUps.mjs` in
Preview with the real mouse.

## What was found

Asked how animations deal with many triggers in a row, the runtime was read and then driven with a
fake clock (2026-12-02). It had a fixed answer for each case, and four of them were rough:

| Case | What happened |
|---|---|
| A one-shot set off again (a pop clicked twice) | Started over from its first frame: a pop at 1.2× jumped back to 1× |
| A value change while its animation played | Ignored, on purpose (MIDI would restart it every frame); the second turn got nothing |
| A loop while hovered, pointer leaves mid-cycle | Removed that frame: the control snapped back |
| A sequence held in a state, state ends | Its pose removed in one step |

A transition was never rough: CSS carries an interrupted transition on from wherever it has got to,
and `transitionSelection.js` keeps a transition in flight when a drag follows a press.

## What was decided

The owner was given the options for each and asked for all three steps to be built. The answers:

**Set off again** (`again`): a keyframe animation that plays once each time (not one that loops in a
state, plays all the time, or plays while held), and a sequence a state starts that does not loop.

| Value | Label | What it does |
|---|---|---|
| `restart` | Start over | Back to the first frame. Unset, on every trigger but a value change |
| `finish` | Let it finish | Set off while it plays, it ignores it. Unset, on a value change |
| `carry` | Carry on from here | Starts again from the pose it has reached, then the rest of its frames |
| `queue` | Finish, then once more | Plays to its end, then once more if it was set off meanwhile, however often |

**State ends** (`release`, and `releaseMs` for a glide): a keyframe animation that loops while in a
state, and a sequence a named state starts.

| Value | Label | What it does |
|---|---|---|
| `stop` | Stop at once | As it always did. Unset |
| `round` | Finish the round (a sequence that does not loop: Play to the end) | The cycle it is in plays out; back and forth, the pair, so it ends where it began |
| `glide` | Glide back | From wherever it is to the control at rest, over `releaseMs` (150 ms unset, 20 to 2000), on `outQuad` |
| `reverse` | Play backwards | Sequences only: back along its own track from where it is to its start |

The built-in presets were left as they are: whether any of them should carry an answer (hover loops
finishing their round, pops carrying on) is the owner's call, since panels whose animations are
still linked to a preset would follow it.

## How each is built

**Keyframes (CSS).** A run is a list of *pieces*, each an `animation` of its own on the element: the
entry as it always played (mirrored on a step back), or what a follow-up gave the run instead.

- A gesture on the control (a click, a long press) reaches the player as a play request, as a
  script's `ce.anim.play` does, so the setting is followed there too; but only when it is chosen.
  Unset, a request starts the run over as it always did, though a value change unset lets it finish:
  a script playing a value-change animation that is already running is not ignored for having been
  saved before the setting existed.
- *Let it finish* and *Finish, then once more* only decide whether a trigger starts a run. A run
  remembered for its end needs waking then, since the player only runs when its control is drawn:
  the player reports `wakeAt`, and `CanvasControl.svelte` sets a timer for it.
- *Carry on from here* samples the pose (`keyframePose.js runPoseAt`) and starts a piece from it to
  the frames after the first. With more than one iteration, a second piece plays the rest of the
  count from where the first would have reached, `alternate-reverse` when it alternates.
- *Finish the round* keeps the same animation name and changes only its iteration count, from
  `infinite` to the rounds begun (made even when it alternates). The browser goes on with the running
  animation rather than starting it again; that is what the browser check measures, with
  `document.getAnimations()`, in Chromium. Back in the state before the round is over, the count goes
  back to `infinite` and it never stopped.
- *Glide back* starts one piece from the sampled pose to an empty last frame, so each property runs
  to the element's own value, as CSS draws past the last frame that sets it.

The pose is drawn the way CSS draws it: per property, between the frames that set it, the timing
function applied to each stretch on its own, the element's own value before the first and after the
last; an offset with both axes (CSS writes `translate` with both). A colour between a frame and the
element's own colour is not known to the player, so it is left out of the pose and that colour runs
from the element's own, as CSS does.

**Sequences (anime.js).** *Carry on* builds the run from the pose the overlay holds (each track's
first keyframe replaced by it). *Finish, then once more* plays again from the timeline's
`onComplete`. A release pauses the timeline and drives it a frame at a time by seeking (`drive`, its
clock replaceable in tests with `useFrames`): on to the end, back to the start, or along a glide
timeline from the pose to each track's authored value (`animationModel.js baseValueAt`). A release
is not the sequence playing: set off again during one, it starts, from the release's pose when it
carries on, so hovering back in mid-glide never jumps.

## What it does not cover

- **Text effects, a value's drawn motion and thrown words** are not asked. A value change still lets
  each finish unless told otherwise, as before.
- **Scenes** restart on a trigger, as before; the same question could be put to a scene later.
- **Script moves** (`ce.anim.to`) already carry on from the current value when replaced.
- **WebKitGTK** (the app on Linux) was not measured for *Finish the round*'s live change of count.
  The specification says a change to any animation property but its name applies to the running
  animation, and WebKit follows it, but only Chromium was run here.
- A sequence glides back to the **authored** value of each track. Where a state the control is still
  in sets the same property, it glides to the authored value and the state's value takes over at the
  end.
- A keyframe animation staggered over a choice group's options has no one pose: it is not offered
  *Carry on* or *Glide back*.
