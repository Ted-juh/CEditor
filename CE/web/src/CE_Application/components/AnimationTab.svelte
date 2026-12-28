<script>
  /**
   * The Animation tab.
   *
   * Candidate 8 of the display-panel plan. See docs/design/animation-tab-design.md.
   *
   * Two things to know before editing this file.
   *
   * FIRST, the tab exists because the editor let you build animations that never run and said
   * nothing. Its first version caught targets the runtime ignores (Fill colour and Text colour,
   * until the runtime grew a colour bucket). The animation overhaul made triggers real, which
   * brought two new ways to be silently wrong: a From/To naming a state the control does not have,
   * and two animations tying for one property so the earlier never plays. The tab names all three.
   * utils/animationModel.js has the rules, and its test runs the real runtime to check them.
   *
   * SECOND, THIS IS THE ONLY EDITOR. The properties panel's Animations rows are gone; what is left
   * there (sections/AnimationsEditor.svelte) is a summary with the same counts and the way in here.
   * The panel builds its search box from the rows it draws, so allAnimationFieldLabels() feeds the
   * search the fields this tab edits.
   *
   * THIRD, THERE ARE TWO KINDS WITH KEYFRAMES IN THEM, and they are not the same thing. `keyframes`
   * (utils/keyframeAnimation.js) is one list of frames played by CSS on one part: a pulse, a blink.
   * `sequence` (utils/keyframeModel.js) is a track per target along a time axis, played by anime.js
   * over the document's values — the only kind that reaches a value channel or a filmstrip frame,
   * and the one a value trigger scrubs. They were built on two branches under one name; the merge
   * kept both. The Frames editor belongs to the first, the track timeline to the second.
   *
   * FOURTH, THE LAYOUT IS ONE BAND AND A STRIP, AND IT DOES NOT SCROLL. The dock this tab lives in
   * is wide and short (about 420 px when it opens), and the first layout stacked a stage, a track
   * list, a timeline, a keyframe form and a second timeline under each other in 8 to 10 px type,
   * so most of the tab was below the fold. The owner's words were "quite shitty, not user
   * friendly, too small letters" and "way too much scrolling to the bottom". So: four columns
   * side by side (which animation, its settings, what it does, the thing in hand), every easing
   * and preset in a strip along the bottom, type at 13 to 14 px, and a list that can grow (the
   * tracks, the animations) scrolling inside its own box. The mockup that was agreed is the
   * Design artifact "Animation tab redesign"; docs/design/animation-tab-design.md has the record.
   *
   * The Animation sections in Display and PixelDisplay are a different feature — playing a GIF or
   * sprite sheet on a dot-matrix screen — and have nothing to do with this one. The candidate list
   * grouped them by name.
   */
  import { onDestroy, onMount, untrack } from 'svelte';
  import Plus from 'lucide-svelte/icons/plus';
  import Play from 'lucide-svelte/icons/play';
  import Square from 'lucide-svelte/icons/square';
  import Trash2 from 'lucide-svelte/icons/trash-2';
  import Crosshair from 'lucide-svelte/icons/crosshair';
  import X from 'lucide-svelte/icons/x';
  import ClipboardPaste from 'lucide-svelte/icons/clipboard-paste';
  import AnimationList from './animation/AnimationList.svelte';
  import TargetList from './animation/TargetList.svelte';
  import PathBar from './animation/PathBar.svelte';
  import TextEffectEditor from './animation/TextEffectEditor.svelte';
  import { TEXT_TRIGGER_LABELS, TEXT_TRIGGER_TYPES, nameValueSwapPatch } from '../utils/textEffects.js';
  import { labelShows } from '../utils/labelShows.js';
  import { attachmentsOf } from '../utils/attachedLabels.js';
  import { flattenTargets, targetSteps, targetTree } from '../utils/targetPaths.js';
  import { FLICK_DIRECTIONS, LONG_PRESS_MS, MOTION_EVENTS } from '../utils/stateMotion.js';
  import {
    AGAIN_LABELS, AGAIN_TITLES, GLIDE_LIMITS, RELEASE_TITLES, againChoices, releaseChoices, releaseLabel,
  } from '../utils/animationFollowUps.js';
  import EasingCurve from './animation/EasingCurve.svelte';
  import StateChips from './animation/StateChips.svelte';
  import AnimationStage from './animation/AnimationStage.svelte';
  import BezierEditor from './animation/BezierEditor.svelte';
  import FramesEditor from './animation/FramesEditor.svelte';
  import ValueFramesEditor from './animationDesigner/ValueFramesEditor.svelte';
  import PresetLinkCard from './animation/PresetLinkCard.svelte';
  import MotionBlock from './animation/MotionBlock.svelte';
  import { motionSummary } from '../models/componentMotion.js';
  import { settingsLinks } from '../utils/presetSettings.js';
  import PresetLibrary from './animation/PresetLibrary.svelte';
  import { panelLoopSummary, panelLoopLines, showNextLoop } from '../stores/loopBudgetStore.js';
  import SequenceTimeline from './animation/SequenceTimeline.svelte';
  import * as anime from '../utils/animeTimeline.js';
  import { addKeyframe, removeKeyframe, removeKeyframes, shiftKeyframes, updateKeyframe, normalizeKeyframes, keyframesDuration, sampleKeyframes, isColourTarget } from '../utils/keyframeModel.js';
  import { scrubKeyframes, clearKeyframeScrub, playKeyframesPreview } from '../utils/keyframePlayer.js';
  import { setDebugDock } from '../stores/debugDock.js';
  import { displayTabRequest } from '../stores/displayTab.js';
  import { animationActivity } from '../stores/animationActivity.js';
  import { animationClipboard, copyAnimationToClipboard } from '../stores/animationClipboard.js';
  import NumberCell from '../properties/NumberCell.svelte';
  import Segmented from '../properties/Segmented.svelte';
  import PropertySelect from '../properties/PropertySelect.svelte';
  import PropertyText from '../properties/PropertyText.svelte';
  import { isTimedButtonBehavior } from '../utils/timedButtonPreview.js';
  import { choicePartNames } from '../utils/choiceGroupLayout.js';
  import { KEY_ORDER_LABELS, LAMP_ORDER_LABELS, OPTION_ORDERS, OPTION_ORDER_LABELS } from '../utils/optionStagger.js';
  import { LEVEL_TRIGGER_TYPES, NOTE_TRIGGER_TYPES } from '../utils/keyframeAnimation.js';
  import { keyboardPartNames, KEYBOARD_PARTS } from '../utils/keyboardLayout.js';
  import { METER_CELL_PART, METER_DEVICE_TYPES, meterPartNames } from '../models/meterDeviceParts.js';
  import { drawnForInspector } from '../models/controlSetFamilies.js';
  import { activeControlSet, controlSetSources } from '../stores/controlSets.js';
  import { bodyPartOf, bodyPartLabel } from '../utils/partsBody.js';
  import { activePanel, selectedComponentIds, openAnimationDesigner } from '../stores/panels.js';
  import Maximize2 from 'lucide-svelte/icons/maximize-2';
  import { getSection } from '../stores/controls.js';
  import { useForgerHost } from '../forgerHost.js';
  import { ANIMATION_PRESETS, PRESET_BY_ID, presetPatch, presetBlockedBecause } from '../utils/animationPresets.js';
  import { flatControls } from '../utils/containment.js';
  import {
    editorTarget,
    activateEditorTarget,
    armEditorTargetIfIdle,
    clearEditorTarget,
    targetOfKind,
    takeEditorTargetFocus,
  } from '../stores/editorTarget.js';
  import {
    readAnimations,
    animationsEnabled,
    describeTargets,
    addTarget,
    removeTarget,
    moveTarget,
    OFFERED_PROPERTIES,
    OFFERED_ROOT_PROPERTIES,
    TRIGGER_TYPES,
    EASING_CHOICES,
    CUSTOM_EASING,
    SPRING_EASING,
    SPRING_LIMITS,
    easingPatch,
    cleanSpring,
    animationKindsFor,
    VALUE_KIND,
    EMIT_KIND,
    throwsFromKey,
    SEQUENCE_KIND,
    EASING_NAMES,
    offeredTargetsFor,
    resolvedPartsOf,
    baseValueAt,
    sequenceTargetStatus,
    KEYFRAME_TRIGGER_TYPES,
    KEYFRAME_TRIGGER_LABELS,
    keyframeTargets,
    kindPatch,
    targetStatus,
    newAnimationShape,
    animationsPatch,
    cleanAnimationName,
    uniqueAnimationName,
    renameBlockedBecause,
    controlStateNames,
    triggerStateChoices,
    unknownTriggerStates,
    findClashes,
    clashesFor,
    partNamesKnownTo,
    deadTargetTotal,
    neutralValueAt,
    trackIndexOf,
    scriptsPlayingAnimation,
    moveAnimation,
    orderIsFixedFor,
    duplicateAnimation,
    pasteAnimationPatch,
    VALUE_ORIGINS,
    animationDebugPayload,
  } from '../utils/animationModel.js';

  // The program this tab is in (forgerHost.js). In Forger it always targets the one component open
  // there; in CONspire it stays on the control it was armed with, on the panel.
  const forgerHost = useForgerHost();
  const { updateControlProperty, removeControlNode, applyControlPatch } = forgerHost;
  const beginHistoryTransaction = forgerHost.beginUndoGroup;
  const commitHistoryTransaction = forgerHost.commitUndoGroup;
  const followsControl = forgerHost.animationFollowsControl === true;
  const hostControl = forgerHost.currentControl;

  let mine = $derived(targetOfKind($editorTarget, 'animation'));
  let panelControls = $derived(flatControls($activePanel?.controls ?? []));

  let control = $derived(
    followsControl
      ? $hostControl ?? null
      : mine?.controlId
        ? panelControls.find((entry) => entry._children?.Core?.id === mine.controlId) ?? null
        : null
  );

  let controlId = $derived(control?._children?.Core?.id ?? '');
  let controlName = $derived(control?._children?.Core?.name || control?._children?.Core?.controlType || '');
  let section = $derived(getSection(control, 'Animations'));
  // Its own parts, and a choice group's drawn from its rows (the thumb, the chosen option, every option).
  let partNames = $derived([...Object.keys(getSection(control, 'Parts')?._children ?? {}), ...choicePartNames(control), ...meterPartNames(control), ...keyboardPartNames(control)]);
  // A choice group's own trigger: its list of options changed (a group that depends on another's choice).
  let choiceOffered = $derived(choicePartNames(control).length > 0);
  // A meter's own triggers: its level reaching where it clips, or crossing a line (the Meter, phase 2).
  let levelOffered = $derived(METER_DEVICE_TYPES.has(String(control?._children?.Core?.controlType ?? '')));
  // A keyboard's own: a key going down, a key let go, a chord (the Keyboard showcase).
  let notesOffered = $derived(String(control?._children?.Core?.controlType ?? '') === 'Keyboard');
  // Playing on every option or every label, it can take them one after another.
  let selectedPartName = $derived(String(selected?.part ?? (selected?.animation?.targets?.[0]?.path ?? '').replace(/^Parts\./, '')));
  // Or on every lamp of a meter (models/meterDeviceParts.js METER_CELL_PART): one after another too.
  let lampsStagger = $derived(levelOffered && selectedPartName === METER_CELL_PART);
  // Or on a keyboard's keys: one after another along it, or out from the key last pressed.
  let keysStagger = $derived(notesOffered && KEYBOARD_PARTS.includes(selectedPartName));
  let staggerOffered = $derived((choiceOffered && ['option', 'optionLabel'].includes(selectedPartName)) || lampsStagger || keysStagger);

  let rows = $derived(control ? readAnimations(control) : []);
  let allOn = $derived(control ? animationsEnabled(control) : true);

  let wantedName = $state('');
  let selectedName = $derived(rows.some((row) => row.name === wantedName) ? wantedName : (rows[0]?.name ?? ''));
  let selected = $derived(rows.find((row) => row.name === selectedName) ?? null);

  // The control's own motion (models/componentMotion.js: a Tab container's Slide is a setting of its
  // section, not an animation) and the presets whose settings it follows (utils/presetSettings.js),
  // shown beside its animations, so that a control that moves is never said to have none. The Motion
  // row is chosen for the control it was chosen on; with no animations, it is all there is to show.
  let motion = $derived(control ? motionSummary(control) : { sections: [], count: 0 });
  let settingsFollowed = $derived(Object.keys(settingsLinks(control)).length);
  let hasMotion = $derived(motion.sections.length > 0 || settingsFollowed > 0);
  let motionFor = $state('');
  let showMotion = $derived(hasMotion && (motionFor === controlId || !rows.length));
  let countWords = $derived(`${rows.length} ${rows.length === 1 ? 'animation' : 'animations'}${motion.count ? `, ${motion.count} motion ${motion.count === 1 ? 'setting' : 'settings'}` : ''}`);

  let sequence = $derived(selected?.kind === SEQUENCE_KIND);
  // A transition that plays when a state is left rather than entered (`trigger.leaving`).
  let leavingTrigger = $derived(!sequence && selected?.triggerType === 'stateChange' && selected?.trigger?.leaving === true);
  // For "does this part exist" on a sequence, generator-made parts count: a filmstrip's frame
  // lives on one, and the document never holds it.
  let knownPartNames = $derived(sequence ? sequencePartNames : partNames);
  let targets = $derived(selected ? describeTargets(selected, knownPartNames, { control }) : []);
  // The counts ask the same question the track rows do, with the same parts: a sequence's frame
  // track on a generator-made part was fine on its row and "does nothing" in the header.
  let sequencePartNames = $derived(rows.some((row) => row.kind === SEQUENCE_KIND)
    ? partNamesKnownTo(control, { sequence: true })
    : partNames);
  let deadCount = $derived(deadTargetTotal(control, rows));

  // Triggers name states by the control's own States keys; anything else never matches.
  let stateNames = $derived(control ? controlStateNames(control) : []);
  let stateChoices = $derived(triggerStateChoices(stateNames));
  let unknownStates = $derived(selected ? unknownTriggerStates(selected, stateNames) : []);
  let unknownFrom = $derived(unknownStates.filter((name) => selected?.from.includes(name)));
  let unknownTo = $derived(unknownStates.filter((name) => selected?.to.includes(name)));
  let unknownCount = $derived(rows.reduce((sum, row) => sum + unknownTriggerStates(row, stateNames).length, 0));

  // Two animations tying for one property: the later always plays, the earlier never does there.
  let clashes = $derived(findClashes(rows, partNames));
  let selectedClashes = $derived(selected ? clashesFor(selected.name, clashes) : []);

  let keyframes = $derived(selected?.kind === 'keyframes');
  // Set off again while it plays, and its state ending (utils/animationFollowUps.js): asked only of an
  // animation they apply to, each answer shown as it plays (the setting, or what it is when unset).
  let againOffered = $derived(selected ? againChoices(selected) : []);
  let releaseOffered = $derived(selected ? releaseChoices(selected) : []);
  let againShown = $derived(againOffered.includes(selected?.again) ? selected.again : (againOffered[0] ?? 'restart'));
  let releaseShown = $derived(releaseOffered.includes(selected?.release) ? selected.release : 'stop');
  let textKind = $derived(selected?.kind === 'text');
  // What a knob's or slider's value draws (step 6): offered on a control that draws one.
  let valueKind = $derived(selected?.kind === VALUE_KIND);
  // Words thrown from the pointer (phase 2 of the Components' Knob): a knob or slider only.
  let emitKind = $derived(selected?.kind === EMIT_KIND);
  // A button throws words from its key: words of its own or a count, rising; it has no value or pointer.
  let fromKey = $derived(throwsFromKey(control));
  // The hold trigger is a timed button's: no other control is ever held to confirm.
  let holdOffered = $derived(isTimedButtonBehavior(control?._children?.Behavior));
  let kinds = $derived.by(() => {
    const list = animationKindsFor(control);
    return valueKind && !list.includes(VALUE_KIND) ? [...list, VALUE_KIND] : list;
  });
  // Whether the place a keyframe animation plays on paints a fill gradient: its frames then offer
  // the gradient's turn and shift (FramesEditor, utils/gradientPaint.js).
  let paintsGradient = $derived.by(() => {
    if (!keyframes) return false;
    const path = String(selected?.targets?.[0]?.path ?? '');
    const partName = path.startsWith('Parts.') ? path.split('.')[1] : '';
    const owner = partName ? resolvedPartsOf(control)?.[partName] : control;
    const fill = owner?._children?.Background?._children?.Fill;
    return fill?.gradientEnabled === true && !!fill?.gradient;
  });
  // A meter, button, knob or slider its set draws with its parts has no face of its own: a keyframe
  // animation on the control colours the part that stands for it (utils/partsBody.js), named under the frames.
  let fillBody = $derived.by(() => {
    if (!keyframes || String(selected?.targets?.[0]?.path ?? '').startsWith('Parts.')) return '';
    if (!(selected?.frames ?? []).some((frame) => frame?.fill !== undefined)) return '';
    return bodyPartOf(drawnForInspector(control, $activeControlSet, $controlSetSources));
  });
  // …and whether it paints an image, whose pan, zoom and spin its frames can then move.
  let paintsImage = $derived.by(() => {
    if (!keyframes) return false;
    const path = String(selected?.targets?.[0]?.path ?? '');
    const partName = path.startsWith('Parts.') ? path.split('.')[1] : '';
    const owner = partName ? resolvedPartsOf(control)?.[partName] : control;
    const fill = owner?._children?.Background?._children?.Fill;
    return fill?.imageEnabled === true && !!fill?.imageSrc;
  });
  const KIND_LABELS = { transition: 'Transition', keyframes: 'Keyframes', sequence: 'Sequence', text: 'Text', value: 'Value', emit: 'Words' };
  const KIND_TITLES = {
    transition: 'Eases between two styles when something changes',
    keyframes: 'Plays a shape of its own on one part — a pulse, a blink — looping, on the beat, or from a script',
    sequence: 'Tracks along a time axis, one per change, each with its own keyframes; a value trigger scrubs it',
    text: 'Real words, whole or a piece at a time: typewriter, explode, roll, push, wipe, crossfade, shimmer',
    value: 'What the value draws — its arc, its pointer — moved for a moment, then handed back to the value: a ring sweep',
    emit: 'Words thrown: from a knob\'s or a slider\'s pointer as the value steps, or rising from a button\'s key as it plays',
  };

  const ORIGIN_LABELS = { any: 'Any', user: 'Mine', external: 'Outside' };
  const ORIGIN_TITLES = {
    any: 'Every change of the value',
    user: 'Only while the pointer or keyboard is on the control — a drag is never animated either way',
    external: 'Only changes from outside: MIDI coming back, host automation, a script',
  };

  // The row that asks what to add (a part, and what to change on it) is closed until Add is
  // pressed, and then stays open until Done: adding three tracks in a row is the common case.
  let adding = $state(false);
  // The fourth column shows the thing in hand, or the control itself, live.
  let side = $state('details');

  let rawTargetIndex = $state(-1);
  let targetIndex = $derived(rawTargetIndex >= 0 && rawTargetIndex < targets.length ? rawTargetIndex : -1);

  // What the "add a change" row is set to: one target, picked with the path bar
  // (animation/PathBar.svelte) as Knob01 › Body › Cap › Scale. It replaced two flat lists, "On"
  // (every part by its internal name, then "The control itself") and "Change"; the owner asked for
  // the control or any part of it to be easy to pick (2026-11-24). The choices are the same ones:
  // the path bar is built from offeredTargetsFor and writes with buildTarget.
  let pendingTarget = $state(null);
  // The control's own entries, value channels and filmstrip frames included: what a track's label
  // is looked up in.
  let offered = $derived(offeredTargetsFor(control, selected?.kind, { onControl: true }));
  let addChoices = $derived(flattenTargets(targetTree(control, selected?.kind)));
  // Until something is picked: the first part's first property, where the old "On" list began; a
  // control with no parts of its own starts on the control itself, which is all it has.
  let targetForAdd = $derived(
    addChoices.find((item) => item.target.path === pendingTarget?.path)?.target
      ?? addChoices.find((item) => item.target.path.startsWith('Parts.'))?.target
      ?? addChoices[0]?.target
      ?? null
  );
  // Tell the user before they add it, not after.
  let addStatus = $derived(!targetForAdd ? { works: false, detail: 'This control offers nothing to change.' } : sequence
    ? sequenceTargetStatus(targetForAdd, knownPartNames, { triggerType: selected?.triggerType ?? 'stateChange' })
    : targetStatus(targetForAdd, partNames));
  // A sequence has one track per thing it changes. A second on the same path would pose it too,
  // and the later of the two silently won.
  let addDuplicate = $derived(sequence && selected && targetForAdd ? trackIndexOf(selected.targets, targetForAdd.path) : -1);

    // Arm from the selection only when NOTHING is armed — not merely when nothing of this kind is.
  // A target of another kind means another tab is being opened right now, and stealing it is how
  // the properties panel's opener buttons looked broken. See stores/editorTarget.js.
onMount(() => {
    if (followsControl || mine) return;
    const first = [...($selectedComponentIds ?? [])][0];
    if (first) armEditorTargetIfIdle('animation', first);
  });

  function armFromSelection() {
    const first = [...($selectedComponentIds ?? [])][0];
    if (first) activateEditorTarget('animation', first);
  }

  function setProp(prop, value) {
    if (!controlId || !selectedName) return;
    updateControlProperty(controlId, `Animations.${selectedName}.${prop}`, value);
  }

  /** Several fields of the selected animation in one write — one undo step, one re-render. */
  function setProps(patch) {
    if (!controlId || !selectedName || !selected) return;
    updateControlProperty(controlId, `Animations.${selectedName}`, { ...selected.animation, ...patch });
  }

  /** The animation as it is stored, in the Console tab's debug pane — and the tab, so it is seen. */
  function debugSelected() {
    if (!selected) return;
    setDebugDock(animationDebugPayload(controlId, selected));
    displayTabRequest.set({ tab: 'console' });
  }

  const EASING_TITLES = {
    [CUSTOM_EASING]: 'Draw your own curve: two control points you drag',
    [SPRING_EASING]: 'A spring that overshoots and settles; set how stiff and how bouncy',
  };

  function writeTargets(next) {
    if (!controlId || !selectedName) return;
    updateControlProperty(controlId, `Animations.${selectedName}.targets`, next);
  }

  // --- Sequences: the time axis, the playhead on the canvas, and one keyframe at a time ----------

  let axisLength = $derived(sequence ? keyframesDuration(selected.animation) : 0);
  let tracks = $derived(sequence
    ? targets.map((row) => ({ label: trackLabel(row), path: row.path, keyframes: normalizeKeyframes(row.target), works: row.status.works, detail: row.status.detail ?? '' }))
    : []);
  // The axis cannot end before its last keyframe (keyframesDuration), so a Length typed shorter
  // than that was stored and changed nothing on screen. It stops at the last keyframe instead.
  let lastKeyframeTime = $derived(tracks.reduce((last, track) => Math.max(last, track.keyframes.at(-1)?.time ?? 0), 0));
  let playhead = $state(0);
  let selectedKeyframe = $state(null); // { track, index }: the one whose time and value show
  // The others selected with it (Shift or Ctrl and a click, Ctrl+A). Never holds the one above.
  let moreKeyframes = $state([]);
  // An opener can name the animation to show: the Values tab's Open on a ce.anim.play row does.
  $effect(() => {
    if (!mine?.focus) return;
    const name = takeEditorTargetFocus();
    if (name) untrack(() => { wantedName = name; rawTargetIndex = -1; selectOnly(null); });
  });
  let keyframeAt = $derived.by(() => {
    if (!sequence || !selectedKeyframe) return null;
    const target = selected.targets[selectedKeyframe.track];
    const frames = target ? normalizeKeyframes(target) : [];
    const keyframe = frames[selectedKeyframe.index];
    if (keyframe && selectedKeyframe.time != null && keyframe.time !== selectedKeyframe.time) return null;
    return keyframe ? { ...selectedKeyframe, target, keyframe, colour: isColourTarget(target) } : null;
  });
  const sameKey = (a, b) => !!a && !!b && a.track === b.track && a.index === b.index;
  // A selection is a place in a track, and it also remembers the time it found there. An undo, or
  // an edit made anywhere else, can leave a different keyframe in that place; held by position
  // alone the selection then sat on a keyframe nobody had picked, and Delete took it. One whose
  // time no longer matches is not selected any more.
  const stamp = (at) => (at ? { track: at.track, index: at.index, time: tracks[at.track]?.keyframes[at.index]?.time } : null);
  // The same, read from targets about to be written: what the tab derives from the document is
  // not always caught up in the same breath as the write.
  const stampIn = (at, targetsNow) => (at ? { track: at.track, index: at.index, time: normalizeKeyframes(targetsNow[at.track])[at.index]?.time } : null);
  const holds = (at) => {
    const keyframe = at ? tracks[at.track]?.keyframes[at.index] : null;
    return !!keyframe && (at.time == null || at.time === keyframe.time);
  };
  /** Every selected keyframe that is still there, the one in hand last. */
  let selectedKeys = $derived.by(() => {
    if (!sequence) return [];
    const others = moreKeyframes.filter((at) => holds(at) && !sameKey(at, selectedKeyframe));
    return holds(selectedKeyframe) ? [...others, selectedKeyframe] : others;
  });

  function selectOnly(at) {
    selectedKeyframe = at && at.time != null ? at : stamp(at);
    moreKeyframes = [];
  }

  /** Shift or Ctrl and a click: in if it was out, out if it was in. */
  function toggleKeyframe(at) {
    if (sameKey(at, selectedKeyframe)) {
      selectedKeyframe = moreKeyframes.at(-1) ?? null;
      moreKeyframes = moreKeyframes.slice(0, -1);
    } else if (moreKeyframes.some((other) => sameKey(other, at))) {
      moreKeyframes = moreKeyframes.filter((other) => !sameKey(other, at));
    } else {
      if (selectedKeyframe) moreKeyframes = [...moreKeyframes, selectedKeyframe];
      selectedKeyframe = stamp(at);
    }
  }

  function selectAllKeyframes() {
    const all = tracks.flatMap((track, trackIndex) => track.keyframes.map((keyframe, index) => ({ track: trackIndex, index, time: keyframe.time })));
    selectedKeyframe = all.at(-1) ?? null;
    moreKeyframes = all.slice(0, -1);
  }

  /** The selection as { trackIndex: [indexes] }. */
  const byTrack = (keys) => keys.reduce((map, at) => ({ ...map, [at.track]: [...(map[at.track] ?? []), at.index] }), {});

  let playing = $state(false);
  let stopPreview = null;
  // The definition the preview was started with. It plays that one to the end, so an edit made
  // meanwhile was not seen until Stop; an edit stops it, and the pose at the playhead is the new one.
  let playedAnimation = null;
  $effect(() => {
    const now = selected?.animation;
    if (untrack(() => playing) && now !== playedAnimation) untrack(stopPlaying);
  });
  // The keyframe in the hand, while it is being dragged: { track, index, time }. The document is
  // written once, on release, so this is what the readouts show until then.
  let draggedKeyframe = $state(null);
  // The selected keyframe's time, live. The transport's other number is the playhead's, and the
  // "Keyframe at … ms" button says where a NEW one would go; neither says where this one is.
  let selectedKeyframeTime = $derived(
    draggedKeyframe && keyframeAt && draggedKeyframe.track === keyframeAt.track && draggedKeyframe.index === keyframeAt.index
      ? draggedKeyframe.time
      : (keyframeAt?.keyframe.time ?? null)
  );

  function trackLabel(row) {
    const [, partName, ...rest] = row.path.startsWith('Parts.') ? row.path.split('.') : ['', '', row.path];
    const whole = offered.find((entry) => entry.scope === 'control' && entry.path === row.path);
    if (whole) return whole.label;
    if (!partName) {
      const own = OFFERED_ROOT_PROPERTIES.find((e) => e.path === row.path);
      return own ? `${own.label} · control` : row.path;
    }
    const entry = OFFERED_PROPERTIES.find((e) => e.path === rest.join('.'));
    return `${entry?.label ?? rest.join('.')} · ${partName}`;
  }

  /** The canvas shows the pose at the playhead, in any view. */
  function scrubTo(ms) {
    playhead = Math.max(0, Math.round(ms));
    if (controlId && selected && sequence) scrubKeyframes(controlId, selectedName, selected.animation, playhead);
  }

  function stopPlaying() {
    stopPreview?.();
    stopPreview = null;
    playing = false;
  }

  function togglePlay() {
    if (!controlId || !selected || !sequence) return;
    if (playing) {
      stopPlaying();
      scrubTo(playhead);
      return;
    }
    playing = true;
    playedAnimation = selected.animation;
    stopPreview = playKeyframesPreview(controlId, selectedName, selected.animation, {
      ontime: (ms) => { playhead = Math.round(ms); },
      ondone: () => { playing = false; stopPreview = null; },
    });
  }

  function writeTrack(trackIndex, nextTarget) {
    writeTargets(selected.targets.map((target, index) => (index === trackIndex ? nextTarget : target)));
  }

  /** A keyframe on the selected track at the playhead, holding whatever the pose there is. */
  function addKeyframeAtPlayhead() {
    if (!selected || !sequence) return;
    const trackIndex = targetIndex >= 0 ? targetIndex : 0;
    const target = selected.targets[trackIndex];
    if (!target) return;
    const pose = sampleKeyframes(anime, selected.animation, playhead);
    const value = pose[target.path] ?? baseValueAt(control, target.path) ?? neutralValueAt(target.path);
    const next = addKeyframe(target, { time: playhead, value });
    writeTrack(trackIndex, next);
    selectOnly({ track: trackIndex, index: normalizeKeyframes(next).findIndex((k) => k.time === playhead), time: playhead });
    rawTargetIndex = trackIndex;
    // The new keyframe is the thing in hand: show its time and value, not the preview.
    side = 'details';
  }

  /** The keyframe in hand, or every selected one when there are several: one write, one undo step. */
  function deleteSelectedKeyframe() {
    if (selectedKeys.length > 1) {
      const gone = byTrack(selectedKeys);
      const step = beginHistoryTransaction();
      writeTargets(selected.targets.map((target, index) => (gone[index] ? removeKeyframes(target, gone[index]) : target)));
      commitHistoryTransaction(step);
      selectOnly(null);
      return;
    }
    if (!keyframeAt) return;
    writeTrack(keyframeAt.track, removeKeyframe(keyframeAt.target, keyframeAt.index));
    selectOnly(null);
  }

  /**
   * Every selected keyframe moved by the same amount, or none of them: a group keeps its shape, so
   * if one would go before 0 or land on a keyframe that is staying, the whole move is refused
   * (shiftKeyframes). Returns whether it moved.
   */
  function shiftSelectedKeyframes(delta) {
    if (!selected || !delta) return false;
    const groups = byTrack(selectedKeys);
    const next = [...selected.targets];
    const landed = {};
    for (const [track, indexes] of Object.entries(groups)) {
      const result = shiftKeyframes(next[track], indexes, delta);
      if (!result.moved) return false;
      next[track] = result.target;
      indexes.forEach((index, i) => { landed[`${track}:${index}`] = result.indexes[i]; });
    }
    writeTargets(next);
    const follow = (at) => stampIn({ track: at.track, index: landed[`${at.track}:${at.index}`] ?? at.index }, next);
    moreKeyframes = moreKeyframes.map(follow);
    if (selectedKeyframe) selectedKeyframe = follow(selectedKeyframe);
    return true;
  }

  // Keyframes copied from this tab's timeline: what track each was on, how far after the first of
  // them, and what it holds. Paste puts them back on the same tracks, starting at the playhead.
  let keyframeClipboard = $state([]);
  let keyframeNote = $state('');

  function copyKeyframes() {
    if (!selectedKeys.length) return;
    const items = selectedKeys.map((at) => ({ path: tracks[at.track].path, ...tracks[at.track].keyframes[at.index] }));
    const first = Math.min(...items.map((item) => item.time));
    keyframeClipboard = items.map((item) => ({ path: item.path, offset: item.time - first, value: item.value, easing: item.easing }));
    keyframeNote = `${items.length === 1 ? '1 keyframe' : `${items.length} keyframes`} copied. Ctrl+V pastes at the playhead.`;
  }

  function pasteKeyframes() {
    if (!selected || !sequence || !keyframeClipboard.length) return;
    const next = [...selected.targets];
    const pasted = [];
    let missing = 0;
    let replaced = 0;
    for (const item of keyframeClipboard) {
      const track = trackIndexOf(next, item.path);
      if (track < 0) { missing += 1; continue; }
      // A track holds one keyframe at a time, so a paste onto one takes its place: say so.
      if (normalizeKeyframes(next[track]).some((k) => k.time === Math.max(0, Math.round(playhead + item.offset)))) replaced += 1;
      next[track] = addKeyframe(next[track], { time: playhead + item.offset, value: item.value, easing: item.easing });
      pasted.push({ track, time: playhead + item.offset });
    }
    if (!pasted.length) { keyframeNote = 'This sequence has none of the tracks those keyframes came from.'; return; }
    const step = beginHistoryTransaction();
    writeTargets(next);
    commitHistoryTransaction(step);
    const found = pasted.map((at) => ({ track: at.track, index: normalizeKeyframes(next[at.track]).findIndex((k) => k.time === at.time) }));
    selectedKeyframe = stampIn(found.at(-1) ?? null, next);
    moreKeyframes = found.slice(0, -1).map((at) => stampIn(at, next));
    keyframeNote = `${pasted.length === 1 ? '1 keyframe' : `${pasted.length} keyframes`} pasted at ${playhead} ms${replaced ? `; ${replaced} took the place of ${replaced === 1 ? 'a keyframe' : 'keyframes'} already there` : ''}${missing ? `; ${missing} had no track here` : ''}.`;
  }

  function patchSelectedKeyframe(patch) {
    if (!keyframeAt) return;
    const result = updateKeyframe(keyframeAt.target, keyframeAt.index, patch);
    // Read before the write: once the keyframe has another time the selection no longer holds it,
    // until the line after says where it went.
    const track = keyframeAt.track;
    writeTrack(track, result.target);
    selectOnly(result.index >= 0 ? { track, index: result.index, time: result.target.keyframes[result.index]?.time } : null);
    if (patch.time != null) scrubTo(patch.time);
  }

  /** The timeline dragged some keyframes; each lands where it was dropped, as one store write. */
  function moveKeyframes(moves) {
    if (!selected) return;
    // One of several selected keyframes was dragged or nudged: they all go, by as much.
    const lead = moves.length === 1 ? moves[0] : null;
    if (lead && selectedKeys.length > 1 && selectedKeys.some((at) => sameKey(at, lead))) {
      const from = tracks[lead.track]?.keyframes[lead.index]?.time;
      if (from != null && !shiftSelectedKeyframes(lead.time - from)) {
        keyframeNote = 'Not moved: one of them would land on a keyframe that is staying, or before 0.';
      } else keyframeNote = '';
      return;
    }
    const next = [...selected.targets];
    let follow = null;
    for (const move of moves) {
      const target = next[move.track];
      if (!target) continue;
      const result = updateKeyframe(target, move.index, { time: move.time });
      next[move.track] = result.target;
      if (selectedKeyframe?.track === move.track && selectedKeyframe?.index === move.index) follow = { track: move.track, index: result.index };
    }
    writeTargets(next);
    // The selection follows the keyframe; the playhead does not. It moves from the ruler only.
    if (follow) selectedKeyframe = stampIn(follow, next);
  }

  // While a sequence is open, the canvas shows its pose at the playhead — on arrival, after every
  // edit (the scrub rebuilds when the definition changes), and as the playhead moves. Anything
  // else open on the control takes the pose off again. While playing, the preview owns the
  // overlay and this stays out of its way.
  $effect(() => {
    if (!controlId) return;
    if (playing) return;
    if (!sequence || !selected) {
      clearKeyframeScrub(controlId);
      return;
    }
    scrubKeyframes(controlId, selectedName, selected.animation, playhead);
  });

  // Another animation in hand: whatever was playing stops, and the playhead and the keyframe
  // selection, which were the last animation's, start again. Selecting from the list used to leave
  // a looping preview running on the canvas with its Stop button gone, and the playhead where the
  // last animation had it — "1500 ms of 1000".
  $effect(() => {
    selectedName;
    untrack(() => { stopPlaying(); playhead = 0; selectOnly(null); keyframeNote = ''; });
  });

  // Another control, or the tab closing, takes the pose off the one before. This depends on the
  // id alone, so it does not run (and clear what the effect above just posed) on every edit.
  $effect(() => {
    const id = controlId;
    // What was said or half-typed about the last control is not about this one.
    untrack(() => { presetReport = ''; renameNote = ''; renaming = ''; pendingTarget = null; });
    return () => {
      stopPlaying();
      if (id) clearKeyframeScrub(id);
    };
  });
  onDestroy(() => { stopPlaying(); if (controlId) clearKeyframeScrub(controlId); });

  function add() {
    if (!selected) return;
    if (!targetForAdd) return;
    const target = { ...targetForAdd, properties: [...(targetForAdd.properties ?? [])] };
    // On a sequence a new track starts with one keyframe holding the authored value, as the kind
    // switch seeds, so adding it changes nothing on screen until a second one.
    if (sequence) {
      const already = trackIndexOf(selected.targets, target.path);
      if (already >= 0) { rawTargetIndex = already; return; }
      const base = baseValueAt(control, target.path);
      target.keyframes = base === undefined ? [] : [{ time: 0, value: base, easing: 'outQuad' }];
    }
    writeTargets(addTarget(selected.targets, target));
    rawTargetIndex = selected.targets.length;
  }

  function drop(index) {
    if (!selected) return;
    writeTargets(removeTarget(selected.targets, index));
    rawTargetIndex = -1;
    // A keyframe is selected by its track's index, and every track below the removed one has just
    // moved up: left alone, the selection landed on the track that slid into its place, and Delete
    // keyframe then deleted from that one.
    const up = (at) => (at.track > index ? { ...at, track: at.track - 1 } : at);
    moreKeyframes = moreKeyframes.filter((at) => at.track !== index).map(up);
    if (selectedKeyframe) selectedKeyframe = selectedKeyframe.track === index ? (moreKeyframes.at(-1) ?? null) : up(selectedKeyframe);
    moreKeyframes = moreKeyframes.filter((at) => !sameKey(at, selectedKeyframe));
  }

  /** Where the row at `index` is once the row at `from` has moved to `to`. */
  function indexAfterMove(index, from, to) {
    if (index === from) return to;
    if (from < to && index > from && index <= to) return index - 1;
    if (to < from && index >= to && index < from) return index + 1;
    return index;
  }

  function reorder(from, to) {
    if (!selected) return;
    const count = selected.targets.length;
    if (!count) return;
    const a = Math.max(0, Math.min(count - 1, Math.round(from)));
    const b = Math.max(0, Math.min(count - 1, Math.round(to)));
    if (a === b) return;
    writeTargets(moveTarget(selected.targets, a, b));
    // The selected track and the selected keyframe go with their rows, not with the row numbers.
    if (rawTargetIndex >= 0) rawTargetIndex = indexAfterMove(rawTargetIndex, a, b);
    if (selectedKeyframe) selectedKeyframe = { ...selectedKeyframe, track: indexAfterMove(selectedKeyframe.track, a, b) };
    moreKeyframes = moreKeyframes.map((at) => ({ ...at, track: indexAfterMove(at.track, a, b) }));
  }

  // --- Making and unmaking an animation --------------------------------------------------------
  // This used to stay in the properties panel, which is fine while the panel still draws it and a
  // gap the moment it does not. The shape is animationModel's, so both surfaces make the same thing.
  let newName = $state('');
  let renaming = $state('');
  let renameDraft = $state('');
  let renameError = $derived(
    renaming ? renameBlockedBecause(rows.map((row) => row.name), renaming, renameDraft) : ''
  );

  function addAnimation() {
    if (!controlId) return;
    const name = uniqueAnimationName(rows.map((row) => row.name), newName);
    if (!name) return;
    applyControlPatch(controlId, animationsPatch(control, { [name]: newAnimationShape(name) }), { pin: true });
    newName = '';
    wantedName = name;
    rawTargetIndex = -1;
  }

  function removeAnimation(name) {
    if (!controlId || !name) return;
    removeControlNode(controlId, `Animations.${name}`);
    if (wantedName === name) wantedName = '';
    rawTargetIndex = -1;
  }

  // What the list has to say about the last thing done in it: the scripts that still play an
  // animation under the name it had before a rename, where a copy went.
  let renameNote = $state('');

  /** The section's children written back whole, as an undo step of its own: order is kept. */
  function writeChildren(children) {
    const step = beginHistoryTransaction();
    updateControlProperty(controlId, 'Animations', { ...section, _children: children });
    commitHistoryTransaction(step);
  }

  /** The order of the list is who wins a clash, so it is the author's to set. */
  function reorderAnimation(name, toIndex) {
    if (!controlId || !section) return;
    const next = moveAnimation(section._children, name, toIndex);
    if (next !== section._children) { writeChildren(next); renameNote = ''; return; }
    const fixed = orderIsFixedFor(section._children);
    if (fixed.length && Object.keys(section._children).indexOf(name) !== toIndex) {
      renameNote = `Not moved: ${fixed.join(', ')} ${fixed.length === 1 ? 'is a name' : 'are names'} of digits alone, which always ${fixed.length === 1 ? 'comes' : 'come'} first. Rename ${fixed.length === 1 ? 'it' : 'them'} to set the order.`;
    }
  }

  function duplicateOne(name) {
    if (!controlId || !section) return;
    const result = duplicateAnimation(section._children, name);
    if (!result.name) return;
    writeChildren(result.children);
    wantedName = result.name;
    renameNote = '';
  }

  function copyOne(name) {
    const source = rows.find((row) => row.name === name)?.animation;
    if (!source) return;
    copyAnimationToClipboard(source, controlName);
    renameNote = `${name} copied. Paste it here, or point the tab at another control and paste it there.`;
  }

  function pasteOne() {
    const clip = $animationClipboard;
    if (!controlId || !clip) return;
    const result = pasteAnimationPatch(control, clip.animation);
    if (!result.patch) { renameNote = `Cannot paste: ${result.reason}.`; return; }
    const step = beginHistoryTransaction();
    applyControlPatch(controlId, result.patch);
    commitHistoryTransaction(step);
    wantedName = result.name;
    renameNote = `Pasted as ${result.name}.`;
  }

  // The other controls in the selection: where "copy to the selected controls" goes.
  let otherSelectedIds = $derived([...($selectedComponentIds ?? [])].filter((id) => id !== controlId));

  /** The selected animation onto every other selected control, as one undo step. */
  function copyToSelection() {
    if (!selected || !otherSelectedIds.length) return;
    const step = beginHistoryTransaction();
    const done = [];
    const skipped = [];
    for (const id of otherSelectedIds) {
      const target = panelControls.find((entry) => entry._children?.Core?.id === id);
      const label = target?._children?.Core?.name || id;
      const result = pasteAnimationPatch(target, selected.animation, { unlessSame: true });
      if (!result.patch) { skipped.push(`${label} (${result.reason})`); continue; }
      applyControlPatch(id, result.patch);
      done.push(label);
    }
    commitHistoryTransaction(step);
    renameNote = [
      done.length ? `${selected.name} copied to ${done.length === 1 ? done[0] : `${done.length} controls`}.` : '',
      skipped.length ? `Skipped ${skipped.join('; ')}.` : '',
    ].filter(Boolean).join(' ');
  }

  function beginRename(name) {
    renaming = name;
    renameDraft = name;
    renameNote = '';
  }

  function commitRename() {
    const from = renaming;
    const to = cleanAnimationName(renameDraft);
    renaming = '';
    if (!controlId || !from || renameBlockedBecause(rows.map((row) => row.name), from, to)) return;
    if (to === from) return;
    // An animation is a keyed child, and the order of the keys is the order of the list — which is
    // also who wins a clash, the later one. So a rename rebuilds the children with the new key
    // where the old one was; writing the new key and dropping the old sent the animation to the
    // end of the list and quietly handed it every clash it used to lose. `name` travels inside
    // the value too and has to follow. The transaction makes it an undo step of its own; without
    // one the write joins whatever edit was still waiting on history's debounce.
    const children = section?._children ?? {};
    if (!children[from] || typeof children[from] !== 'object') return;
    const renamed = Object.fromEntries(Object.entries(children).map(([key, value]) => (
      key === from ? [to, { ...value, name: to }] : [key, value]
    )));
    writeChildren(renamed);
    wantedName = to;
    // A script plays an animation by name, and the rename does not reach into scripts.
    const users = scriptsPlayingAnimation($activePanel?.scripts, from);
    renameNote = users.length
      ? `${users.length === 1 ? `The script ${users[0]} still plays` : `${users.length} scripts (${users.join(', ')}) still play`} it as “${from}”. Change the name there too.`
      : '';
  }

  // --- Presets -----------------------------------------------------------------------------------
  // A preset is an animation AND the state change it animates (utils/animationPresets.js). It goes on
  // the armed control, or on every selected control at once — one undo step either way.
  let presetReport = $state('');
  // The preset library or the save form (components/animation/PresetLibrary.svelte), or nothing.
  let presetPanel = $state('');

  /** A control without an Animations section (a Label) is given an empty one, so it can have some. */
  function giveAnimations() {
    if (!controlId || !control) return;
    const step = beginHistoryTransaction();
    applyControlPatch(controlId, animationsPatch(control, {}), { pin: true });
    commitHistoryTransaction(step);
  }
  let selectionIds = $derived([...($selectedComponentIds ?? [])]);
  // What the library's Apply puts a preset on: every selected control, else the one the tab is on.
  let presetTargets = $derived(selectionIds.length > 1 ? selectionIds : (controlId ? [controlId] : []));

  /**
   * The name ↔ value swap (utils/textEffects.js nameValueSwapPatch): on the armed Label if it shows a
   * control's name or value, else on the Label showing the armed control's name. The Label is where
   * the words are; a knob draws none of its own.
   */
  function addNameValueSwap() {
    if (!controlId) return;
    const byId = (id) => panelControls.find((entry) => entry._children?.Core?.id === id);
    let label = ['name', 'value', 'nameValue'].includes(labelShows(control)) ? control : null;
    if (!label) {
      const attached = (attachmentsOf(panelControls).get(controlId) ?? []).map(byId).filter(Boolean);
      label = attached.find((entry) => labelShows(entry) === 'nameValue')
        ?? attached.find((entry) => labelShows(entry) === 'name') ?? null;
    }
    if (!label) {
      presetReport = `${controlName || 'This control'} has no name Label to swap. Give it one (a Label that shows its name), then use Name ↔ value again.`;
      return;
    }
    const id = label._children.Core.id;
    const { patch, names } = nameValueSwapPatch(label, animationsPatch);
    const step = beginHistoryTransaction();
    applyControlPatch(id, patch);
    commitHistoryTransaction(step);
    const labelName = label._children.Core.name || id;
    presetReport = `${labelName} now shows the name, and the value while ${controlName || 'the control'} is touched: ${names.join(', ')}.`;
  }

  function addPreset(presetId, toSelection = false) {
    const preset = PRESET_BY_ID[presetId];
    if (!preset || !controlId) return;
    // On the armed control alone, say why it cannot go on rather than doing nothing.
    if (!toSelection) {
      const blocked = presetBlockedBecause(control, preset);
      if (blocked) { presetReport = blocked; return; }
    }
    const ids = toSelection ? selectionIds : [controlId];
    const step = beginHistoryTransaction();
    const added = [];
    const skipped = [];
    for (const id of ids) {
      const target = panelControls.find((entry) => entry._children?.Core?.id === id);
      const result = presetPatch(target, presetId);
      const label = target?._children?.Core?.name || id;
      if (!result.patch) { skipped.push(`${label} (${result.reason})`); continue; }
      applyControlPatch(id, result.patch);
      added.push(label);
      if (id === controlId) wantedName = result.name;
    }
    commitHistoryTransaction(step);
    presetReport = [
      added.length ? `${preset.label} added to ${added.length === 1 ? added[0] : `${added.length} controls`}.` : '',
      skipped.length ? `Skipped ${skipped.join('; ')}.` : '',
    ].filter(Boolean).join(' ');
  }

  // --- The easing strip ----------------------------------------------------------------------------
  // Every curve, always on screen. What a click sets depends on the kind: a transition or a
  // keyframes animation has one easing; a sequence has one per keyframe, the curve it arrives
  // with, and only the named curves (a keyframe stores a name).
  let activeEasing = $derived(sequence ? (keyframeAt?.keyframe.easing ?? '') : (selected?.easing ?? ''));
  let easingNote = $derived(!selected
    ? 'no animation selected'
    : sequence ? (selectedKeys.length > 1 ? `into the ${selectedKeys.length} selected keyframes` : keyframeAt ? 'into the selected keyframe' : 'select a keyframe first') : 'of this animation');

  function easingApplies(name) {
    if (!selected) return false;
    return !sequence || (!!keyframeAt && EASING_NAMES.includes(name));
  }

  /** What a thumbnail draws: the animation's own curve when it is the one in use, else the default of that name. */
  function easingShape(name, on) {
    if (EASING_NAMES.includes(name)) return name;
    if (on && selected && !sequence) return selected.animation;
    return easingPatch(selected && !sequence ? selected : { animation: {}, easing: 'outQuad' }, name);
  }

  function pickEasing(name) {
    if (!easingApplies(name)) return;
    if (sequence) {
      if (selectedKeys.length > 1) {
        // An easing is not a time, so nothing re-sorts and every index stays where it is.
        const groups = byTrack(selectedKeys);
        writeTargets(selected.targets.map((target, index) => (groups[index]
          ? groups[index].reduce((next, at) => updateKeyframe(next, at, { easing: name }).target, target)
          : target)));
      } else if (keyframeAt.keyframe.easing !== name) patchSelectedKeyframe({ easing: name });
      return;
    }
    if (selected.easing !== name) setProps(easingPatch(selected, name));
    // Custom and spring have settings of their own, in the details column.
    if (name === CUSTOM_EASING || name === SPRING_EASING) side = 'details';
  }

  function toggleAll() {
    if (!controlId) return;
    updateControlProperty(controlId, 'Animations.enabled', !allOn);
  }

  const titleCase = (value) => String(value).replace(/\b\w/g, (c) => c.toUpperCase());
</script>

{#snippet addbox()}
  <div class="addbox">
    <div class="addpath">
      <PathBar {control} kind={selected?.kind} value={targetForAdd}
               onchange={(target) => { pendingTarget = target; }} />
    </div>
    <button type="button" class="addbtn" disabled={!targetForAdd || addDuplicate >= 0} onclick={add}
            title={addDuplicate >= 0 ? 'This sequence already has that track' : ''}>
      <Plus size={13} /> {sequence ? 'Add this track' : 'Add this change'}
    </button>
    <button type="button" class="mk quiet" onclick={() => { adding = false; }}>Done</button>
    {#if addDuplicate >= 0}
      <p class="hint">This sequence already has a track for that. Add its keyframes there.</p>
    {:else if targetForAdd && !addStatus.works}
      <p class="warn">
        <b>{titleCase(targetSteps(targetForAdd).at(-1) ?? targetForAdd.path)} does nothing.</b>
        {addStatus.detail}
      </p>
    {/if}
  </div>
{/snippet}

<div class="anim-tab">
  {#if !control}
    <div class="empty">
      <strong>Nothing armed.</strong>
      <p>
        Select a control on the canvas, then use the button below. This tab stays on the control you
        open it with, so it will not change under you while you work.
      </p>
      <button type="button" class="arm" disabled={!($selectedComponentIds?.size)} onclick={armFromSelection}>
        {($selectedComponentIds?.size) ? 'Edit the selected control’s animations' : 'Select a control first'}
      </button>
    </div>
  {:else if !section}
    <div class="empty" class:withmotion={hasMotion}>
      <!-- A control with no Animations section can still move by its own motion (a Scroll area's Glide
           switched on in its tab): that is said, and shown, rather than that it has nothing. -->
      <strong>{controlName} has no animations{motion.count ? ', and moves by its own motion' : ''}.</strong>
      <p>This tab edits a control's Animations section. A Label starts without one: give it one to put a text effect or an animation preset on its words.</p>
      <button type="button" class="arm" data-give-animations onclick={giveAnimations}>Give it animations</button>
      {#if !followsControl}
        <button type="button" class="arm" onclick={armFromSelection}>Use the selection</button>
      {/if}
      {#if hasMotion}
        <div class="emptymotion" data-motion-column>
          <MotionBlock {control} onreport={(text) => { presetReport = text; }} />
        </div>
      {/if}
    </div>
  {:else}
    <div class="band">

      <!-- 1. Which animation -->
      <aside class="col listcol">
        <div class="who" class:counted={motion.count > 0}>
          <b title={controlName}>{controlName}</b>
          <em data-animation-count>{countWords}</em>
          {#if !followsControl && !($selectedComponentIds?.has?.(controlId))}
            <i class="stale" title="Not the control that is selected now — the tab stays where you opened it">not selected</i>
          {/if}
          {#if !followsControl}
          <span class="headtools">
            <!-- The full editor, its own tab: scenes across controls, a timeline, the stage. -->
            <button type="button" class="ic" data-open-designer disabled={$activePanel?.id == null}
                    onclick={() => openAnimationDesigner($activePanel?.id)}
                    title="Open Diversion (animations): this panel's scenes and every animation on one timeline, in a tab of its own"
                    aria-label="Open Diversion (animations)"><Maximize2 size={14} /></button>
            <button type="button" class="ic" disabled={!($selectedComponentIds?.size)} onclick={armFromSelection}
                    title="Use selection: point this tab at the control that is selected now" aria-label="Use selection"><Crosshair size={14} /></button>
            <button type="button" class="ic" onclick={clearEditorTarget} title="Clear: stop editing this control" aria-label="Clear"><X size={14} /></button>
          </span>
          {/if}
        </div>
        {#if deadCount || clashes.length || unknownCount || $panelLoopSummary.over}
          <div class="alarms">
            {#if $panelLoopSummary.over}
              <!-- The panel's loops over the budget (utils/loopBudget.js). A click goes to each in turn. -->
              <button type="button" class="alarm loops" data-loop-alarm onclick={showNextLoop}
                      title={`More than ${$panelLoopSummary.budget} things on this panel keep moving; each open plug-in window draws them all.\n${$panelLoopLines.join('\n')}\nClick to go to each in turn.`}>
                Panel: {$panelLoopSummary.count} loops
              </button>
            {/if}
            {#if deadCount}
              <span class="alarm" role="status">
                {deadCount} {deadCount === 1 ? 'target does' : 'targets do'} nothing
              </span>
            {/if}
            {#if clashes.length}
              <span class="alarm clashes" role="status"
                    title={clashes.map((clash) => `${clash.loser} never plays where ${clash.winner} does: ${clash.why}`).join('\n')}>
                {clashes.length} {clashes.length === 1 ? 'clash' : 'clashes'}
              </span>
            {/if}
            {#if unknownCount}
              <span class="alarm unknown" role="status" title="A trigger names a state this control does not have, so it never matches">
                {unknownCount} unknown {unknownCount === 1 ? 'state' : 'states'}
              </span>
            {/if}
          </div>
        {/if}

        {#if hasMotion}
          <button type="button" class="motionrow" class:on={showMotion} aria-pressed={showMotion} data-motion-row
                  title="Its own motion: the settings of its section that move it, and the presets that set them"
                  onclick={() => { motionFor = controlId; }}>
            <b>Motion</b>
            <span>{motion.count ? `${motion.count} on` : 'nothing on'}{settingsFollowed ? ` · ${settingsFollowed} ${settingsFollowed === 1 ? 'preset' : 'presets'}` : ''}</span>
          </button>
        {/if}

        <div class="listwrap">
          <AnimationList
            {rows}
            {control}
            {partNames}
            {sequencePartNames}
            {stateNames}
            {clashes}
            fired={$animationActivity[controlId] ?? null}
            selectedName={showMotion ? '' : selectedName}
            emptyNote={motion.count ? 'No animations: it moves by its own motion, above. Name one below to add one.' : undefined}
            onselect={(name) => { wantedName = name; motionFor = ''; rawTargetIndex = -1; selectOnly(null); }}
            onrename={beginRename}
            onremove={removeAnimation}
            onreorder={reorderAnimation}
            onduplicate={duplicateOne}
            oncopy={copyOne}
            ontoggle={(row) => {
              if (controlId) updateControlProperty(controlId, `Animations.${row.name}.enabled`, !row.enabled);
            }}
          />
        </div>

        <div class="newrow">
          {#if renaming}
            <input class="txt" type="text" value={renameDraft} aria-label="New name"
                   onfocus={(event) => event.currentTarget.select()}
                   onchange={(event) => { renameDraft = event.currentTarget.value; }}
                   oninput={(event) => { renameDraft = event.currentTarget.value; }}
                   onkeydown={(event) => { if (event.key === 'Enter') commitRename(); if (event.key === 'Escape') renaming = ''; }} />
            <button type="button" class="mk" disabled={!!renameError} onclick={commitRename}>Rename</button>
            <button type="button" class="mk quiet" onclick={() => { renaming = ''; }}>Cancel</button>
          {:else}
            <input class="txt" type="text" value={newName} placeholder="new animation" aria-label="New animation name"
                   onfocus={(event) => event.currentTarget.select()}
                   oninput={(event) => { newName = event.currentTarget.value; }}
                   onkeydown={(event) => { if (event.key === 'Enter') addAnimation(); }} />
            <button type="button" class="mk go" disabled={!newName.trim()} onclick={addAnimation}>
              <Plus size={13} /> Add
            </button>
            {#if $animationClipboard}
              <button type="button" class="ic paste" onclick={pasteOne} aria-label="Paste animation"
                      title={`Paste ${$animationClipboard.animation?.name ?? 'the copied animation'}${$animationClipboard.from ? `, copied from ${$animationClipboard.from}` : ''}`}>
                <ClipboardPaste size={14} />
              </button>
            {/if}
          {/if}
        </div>
        {#if renameError}<p class="renerr">{renameError}</p>{:else if renameNote}<p class="renerr note">{renameNote}</p>{/if}

        <div class="listfoot">
          <label class="allon">
            <span>All animations</span>
            <span class="allseg"><Segmented options={[{ value: false, label: 'Off' }, { value: true, label: 'On' }]}
                       value={allOn} ariaLabel="All animations" onchange={toggleAll} /></span>
          </label>
          {#if selected && otherSelectedIds.length}
            <button type="button" class="mk tosel" onclick={copyToSelection}
                    title={`Copy ${selected.name} onto the other ${otherSelectedIds.length === 1 ? 'selected control' : `${otherSelectedIds.length} selected controls`}, as one undo step`}>
              To {otherSelectedIds.length} selected
            </button>
          {/if}
        </div>
      </aside>

      {#if showMotion}
        <!-- Its own motion, and the presets whose settings it follows -->
        <section class="col motioncol" data-motion-column>
          <MotionBlock {control} onreport={(text) => { presetReport = text; }} />
        </section>
      {:else if selected}
        <!-- 2. Its settings: timing on the left, what starts it on the right -->
        <section class="col setcol">
          <div class="setbox">
            {#if selected.animation?.preset}
              <PresetLinkCard {controlId} name={selected.name} node={selected.animation} onreport={(text) => { presetReport = text; }} />
            {/if}
            <div class="r kindrow">
                <span class="lab" title="A transition eases between two styles when something changes; keyframes play a shape of their own on one part; a sequence runs a track per change along a time axis">Kind</span>
                <Segmented options={kinds.map((value) => ({ value, label: KIND_LABELS[value], title: KIND_TITLES[value] }))}
                           value={kinds.includes(selected.kind) ? selected.kind : 'transition'} ariaLabel="Kind"
                           onchange={(value) => { stopPlaying(); selectOnly(null); setProps(kindPatch(selected, value, control)); }} />
            </div>
            <div class="grpcol">
              <div class="grp">Timing</div>
              <div class="r">
                <label for="anim-dur" title={sequence ? 'How long the axis runs. Never shorter than its last keyframe.' : ''}>{sequence ? 'Length' : (textKind ? 'Each piece' : 'Duration')}</label>
                <div class="cell"><NumberCell label="ms" value={sequence ? axisLength : selected.duration} min={sequence ? 100 : 0} step={10}
                  onchange={(value) => setProp('duration', Math.max(sequence ? Math.max(100, lastKeyframeTime) : 0, Math.round(value)))} /></div>
              </div>
              {#if sequence}
                <div class="r">
                  <span class="lab">Repeat</span>
                  <Segmented options={[{ value: 'off', label: 'Once' }, { value: 'on', label: 'Loop' }]}
                             value={selected.loop ? 'on' : 'off'} ariaLabel="Loop"
                             onchange={(value) => setProp('loop', value === 'on')} />
                </div>
                <div class="r">
                  <span class="lab" title="When it reaches the end while the state that started it is still there">At the end</span>
                  <Segmented options={[{ value: 'hold', label: 'Hold last' }, { value: 'return', label: 'Return' }]}
                             value={selected.hold ? 'hold' : 'return'} ariaLabel="After"
                             onchange={(value) => setProp('hold', value === 'hold')} />
                </div>
              {:else}
                <div class="r">
                  <label for="anim-delay">Delay</label>
                  <div class="cell"><NumberCell label="ms" value={selected.delay} min={0} step={10}
                    onchange={(value) => setProp('delay', Math.max(0, Math.round(value)))} /></div>
                </div>
                {#if staggerOffered}
                  <!-- On a choice group's every option or label: each this many ms after the last
                       (utils/optionStagger.js), in this order. -->
                  <div class="r">
                    <span class="lab">{keysStagger ? 'Each key' : lampsStagger ? 'Each lamp' : 'Each option'}</span>
                    <div class="cell"><NumberCell label="ms later" value={selected.animation.optionStagger ?? 0} min={0} max={2000} step={10}
                      onchange={(value) => setProp('optionStagger', Math.max(0, Math.min(2000, Math.round(value))))} /></div>
                  </div>
                  {#if (selected.animation.optionStagger ?? 0) > 0}
                    <div class="r">
                      <span class="lab">Order</span>
                      <Segmented options={OPTION_ORDERS.map((value) => ({ value, label: (keysStagger ? KEY_ORDER_LABELS : lampsStagger ? LAMP_ORDER_LABELS : OPTION_ORDER_LABELS)[value] }))}
                                 value={selected.animation.optionOrder ?? 'forward'} ariaLabel="Option order"
                                 onchange={(value) => setProp('optionOrder', value)} />
                    </div>
                  {/if}
                {/if}
              {/if}
              {#if keyframes || valueKind}
                <div class="r">
                  <span class="lab">Repeat</span>
                  <Segmented options={[{ value: 'count', label: 'Count' }, { value: 'infinite', label: 'Loop' }]}
                             value={selected.iterations === 'infinite' ? 'infinite' : 'count'} ariaLabel="Repeat"
                             onchange={(value) => setProp('iterations', value === 'infinite' ? 'infinite' : 1)} />
                </div>
                {#if selected.iterations !== 'infinite'}
                  <div class="r">
                    <span class="lab">Times</span>
                    <div class="cell"><NumberCell label="×" value={selected.iterations} min={1} step={1}
                      onchange={(value) => setProp('iterations', Math.max(1, Math.round(value)))} /></div>
                  </div>
                {/if}
                {#if keyframes}
                  <div class="r">
                    <span class="lab">Direction</span>
                    <Segmented options={[{ value: 'normal', label: 'Forward' }, { value: 'alternate', label: 'Back and forth' }]}
                               value={selected.direction} ariaLabel="Direction"
                               onchange={(value) => setProp('direction', value)} />
                  </div>
                {/if}
              {/if}
              {#if textKind}
                <div class="r">
                  <span class="lab">Repeat</span>
                  <Segmented options={[{ value: 'once', label: 'Once' }, { value: 'infinite', label: 'Loop' }]}
                             value={selected.iterations === 'infinite' ? 'infinite' : 'once'} ariaLabel="Repeat"
                             onchange={(value) => setProp('iterations', value === 'infinite' ? 'infinite' : 1)} />
                </div>
              {/if}
              <span class="dbgrow">
                <button type="button" class="dbg" onclick={debugSelected}
                        title="Show this animation as it is stored, in the Console tab's debug pane">Debug</button>
                <button type="button" class="dbg" data-save-preset onclick={() => { presetPanel = 'save'; }}
                        title="Save this animation, or all of this control's, as an animation preset of your own">Save as preset…</button>
              </span>
            </div>

            <div class="grpcol">
              <div class="grp">Runs when</div>
              {#if keyframes || textKind || valueKind || emitKind}
                <div class="r">
                  <span class="lab">Trigger</span>
                  <!-- A value animation "all the time" would never let the value be seen, and words
                       "all the time" would never be thrown: not offered. -->
                  <PropertySelect options={(textKind ? TEXT_TRIGGER_TYPES : KEYFRAME_TRIGGER_TYPES.filter((type) => !(valueKind || emitKind) || type !== 'always'))
                                    .filter((type) => type !== 'hold' || holdOffered || selected.triggerType === 'hold')
                                    .filter((type) => type !== 'optionsChange' || choiceOffered || selected.triggerType === 'optionsChange')
                                    .filter((type) => !LEVEL_TRIGGER_TYPES.includes(type) || levelOffered || selected.triggerType === type)
                                    .filter((type) => !NOTE_TRIGGER_TYPES.includes(type) || notesOffered || selected.triggerType === type)
                                    .map((value) => ({ value, label: (textKind ? TEXT_TRIGGER_LABELS : KEYFRAME_TRIGGER_LABELS)[value] ?? KEYFRAME_TRIGGER_LABELS[value] }))}
                                  value={selected.triggerType} ariaLabel="Keyframe trigger"
                                  onchange={(value) => setProps({ trigger: {
                                    ...(selected.animation.trigger ?? {}),
                                    type: value,
                                    ...(value === 'event' && !selected.animation.trigger?.event ? { event: 'click' } : {}),
                                  } })} />
                </div>
                {#if selected.triggerType === 'valueStep'}
                  <!-- How many steps the range is cut into: 0, the control's own (its step size). -->
                  <div class="r">
                    <span class="lab">Steps</span>
                    <div class="cell"><NumberCell label="0: its own" value={selected.animation.trigger?.steps ?? 0} min={0} max={400} step={1}
                      onchange={(value) => setProp('trigger.steps', Math.max(0, Math.min(400, Math.round(value))))} /></div>
                  </div>
                  {#if selected.kind === 'keyframes'}
                    <!-- A step back plays it mirrored, side for side (keyframeAnimation.js mirroredEntry). -->
                    <div class="r">
                      <span class="lab">Step back</span>
                      <Segmented options={[{ value: false, label: 'Same' }, { value: true, label: 'Mirrored' }]}
                                 value={selected.animation.followTurn === true} ariaLabel="On a step back"
                                 onchange={(value) => setProp('followTurn', value === true)} />
                    </div>
                  {/if}
                {/if}
                {#if selected.triggerType === 'stateChange'}
                  <div class="r top">
                    <span class="lab">In</span>
                    <StateChips choices={stateChoices} value={selected.to} unknown={unknownTo} ariaLabel="To"
                                onchange={(next) => setProp('trigger.to', next)} />
                  </div>
                  {#if selected.iterations !== 'infinite'}
                    <div class="r top">
                      <span class="lab">From</span>
                      <StateChips choices={stateChoices} value={selected.from} unknown={unknownFrom} ariaLabel="From"
                                  onchange={(next) => setProp('trigger.from', next)} />
                    </div>
                  {/if}
                  <p class="hint">{selected.iterations === 'infinite'
                    ? 'Loops while the control is in one of these states.'
                    : 'Plays once each time the control enters one of these states.'}</p>
                  {#if unknownStates.length}
                    <p class="warn unknownwarn">
                      <b>{unknownStates.length === 1 ? `“${unknownStates[0]}” is not a state` : `${unknownStates.length} names are not states`} of {controlName}.</b>
                      A trigger only matches the control's own States{stateNames.length ? ` (${stateNames.join(', ')})` : ''}.
                    </p>
                  {/if}
                {:else if selected.triggerType === 'valueChange'}
                  <div class="r">
                    <label for="anim-kf-source">Source</label>
                    <input class="txt" id="anim-kf-source" type="text" value={selected.source}
                           onfocus={(event) => event.currentTarget.select()}
                           onchange={(event) => setProp('trigger.source', event.currentTarget.value)} />
                  </div>
                  <div class="r">
                    <span class="lab">Origin</span>
                    <Segmented options={VALUE_ORIGINS.map((value) => ({ value, label: ORIGIN_LABELS[value], title: ORIGIN_TITLES[value] }))}
                               value={selected.origin} ariaLabel="Origin"
                               onchange={(value) => setProp('trigger.origin', value)} />
                  </div>
                  <p class="hint">Plays once per change, and never during a drag.</p>
                {:else if selected.triggerType === 'beat'}
                  <div class="r">
                    <span class="lab">Every</span>
                    <div class="cell"><NumberCell label="beats" value={selected.trigger.every} min={1} step={1}
                      onchange={(value) => setProp('trigger.every', Math.max(1, Math.round(value)))} /></div>
                  </div>
                  <p class="hint">Plays on every {selected.trigger.every === 1 ? 'beat' : `${selected.trigger.every}th beat`} while the transport runs.</p>
                {:else if selected.triggerType === 'clip'}
                  <p class="hint">Plays each time the level reaches where the meter clips: the level its clip lamp lights at, else where its top zone starts, else full scale. Not again until it has fallen back.</p>
                {:else if selected.triggerType === 'level'}
                  <div class="r">
                    <span class="lab">Level</span>
                    <div class="cell"><NumberCell label="% of the scale" value={Math.round((selected.animation.trigger?.at ?? 0.9) * 100)} min={0} max={100} step={1}
                      onchange={(value) => setProp('trigger.at', Math.max(0, Math.min(100, Math.round(value))) / 100)} /></div>
                  </div>
                  <div class="r">
                    <span class="lab">Crossing</span>
                    <Segmented options={[{ value: 'up', label: 'Up' }, { value: 'down', label: 'Down' }, { value: 'both', label: 'Either way' }]}
                               value={selected.animation.trigger?.way ?? 'up'} ariaLabel="Crossing"
                               onchange={(value) => setProp('trigger.way', value)} />
                  </div>
                  <p class="hint">Plays each time the meter's level crosses this line the way chosen.</p>
                {:else if selected.triggerType === 'event'}
                  {@const gesture = MOTION_EVENTS.find((entry) => entry.id === selected.animation.trigger?.event) ?? MOTION_EVENTS[0]}
                  <div class="r">
                    <span class="lab">Event</span>
                    <PropertySelect options={MOTION_EVENTS.map((entry) => ({ value: entry.id, label: entry.label }))}
                                    value={gesture.id} ariaLabel="Event"
                                    onchange={(value) => setProp('trigger.event', value)} />
                  </div>
                  {#if gesture.id === 'flick'}
                    <div class="r">
                      <span class="lab">Direction</span>
                      <Segmented options={FLICK_DIRECTIONS.map((value) => ({ value, label: value === 'any' ? 'Any' : { left: '←', right: '→', up: '↑', down: '↓' }[value], title: value }))}
                                 value={selected.animation.trigger?.direction ?? 'any'} ariaLabel="Flick direction"
                                 onchange={(value) => setProp('trigger.direction', value)} />
                    </div>
                  {:else if gesture.id === 'longPress'}
                    <div class="r">
                      <span class="lab">Hold</span>
                      <div class="cell"><NumberCell label="ms" value={selected.animation.trigger?.hold ?? LONG_PRESS_MS} min={150} step={50}
                        onchange={(value) => setProp('trigger.hold', Math.max(150, Math.round(value)))} /></div>
                    </div>
                  {/if}
                  <p class="hint">Plays on each {gesture.label.toLowerCase()} on the control, in Preview and in the plug-in. A gesture the control already uses is shared, never taken.</p>
                {:else if selected.triggerType === 'textChange'}
                  {@const waits = (selected.to ?? []).find((state) => state === 'value' || state === 'name') ?? 'any'}
                  <div class="r">
                    <span class="lab">Waits for</span>
                    <Segmented options={[{ value: 'any', label: 'Any words' }, { value: 'value', label: 'The value' }, { value: 'name', label: 'The name' }]}
                               value={waits} ariaLabel="Waits for"
                               onchange={(value) => setProp('trigger.to', value === 'any' ? ['*'] : [value])} />
                  </div>
                  <p class="hint">Plays when the words change: "in" on the words that arrive, "out" on the ones that leave. A Label showing "Name, value while touched" swaps them as the knob is pressed and let go.</p>
                {:else if selected.triggerType === 'script'}
                  <p class="hint">Played by a script — <code>ce.anim.play("{controlName}", "{selected.name}")</code> — or with Play in the Preview.</p>
                {:else}
                  <p class="hint">Plays all the time the control is shown in Preview.</p>
                {/if}
              {:else}
                <div class="r">
                  <label for="anim-trigger">Trigger</label>
                  {#if sequence}
                    <Segmented options={TRIGGER_TYPES.map((value) => ({ value, label: value === 'stateChange' ? 'State' : 'Value' }))}
                               value={selected.triggerType} ariaLabel="Trigger"
                               onchange={(value) => setProp('trigger.type', value)} />
                  {:else}
                    <!-- Leaving plays when a From state is left (`trigger.leaving`): the States tab's
                         Leaving slot. A choice here rather than a row of its own: the tab never scrolls. -->
                    <Segmented options={[{ value: 'stateChange', label: 'State' }, { value: 'leaving', label: 'Leaving' }, { value: 'valueChange', label: 'Value' }]}
                               value={leavingTrigger ? 'leaving' : selected.triggerType} ariaLabel="Trigger"
                               onchange={(value) => setProps({ trigger: {
                                 ...(selected.animation?.trigger ?? {}),
                                 type: value === 'valueChange' ? 'valueChange' : 'stateChange',
                                 leaving: value === 'leaving',
                                 ...(value === 'leaving' ? { reverse: false } : {}),
                               } })} />
                  {/if}
                </div>
                {#if selected.triggerType === 'stateChange'}
                  <div class="r top">
                    <span class="lab">From</span>
                    <StateChips choices={stateChoices} value={selected.from} unknown={unknownFrom} ariaLabel="From"
                                onchange={(next) => setProp('trigger.from', next)} />
                  </div>
                  <div class="r top">
                    <span class="lab">To</span>
                    <StateChips choices={stateChoices} value={selected.to} unknown={unknownTo} ariaLabel="To"
                                onchange={(next) => setProp('trigger.to', next)} />
                  </div>
                  {#if sequence}
                    <p class="hint">Plays each time the control enters a To state.</p>
                  {:else if leavingTrigger}
                    <p class="hint">Plays when the control leaves a From state, for a To state (* is any).</p>
                  {:else}
                    <div class="r">
                      <span class="lab" title="Play it backwards when a To state is left — how a hover lift settles">Leaving</span>
                      <Segmented options={[{ value: false, label: 'Snap back' }, { value: true, label: 'Play back' }]}
                                 value={selected.reverse} ariaLabel="Also when leaving"
                                 onchange={(value) => setProp('trigger.reverse', value)} />
                    </div>
                  {/if}
                  {#if unknownStates.length}
                    <p class="warn unknownwarn">
                      <b>{unknownStates.length === 1 ? `“${unknownStates[0]}” is not a state` : `${unknownStates.length} names are not states`} of {controlName}.</b>
                      A trigger only matches the control's own States{stateNames.length ? ` (${stateNames.join(', ')})` : ''}, so this part of it never plays.
                    </p>
                  {/if}
                {:else}
                  <div class="r">
                    <label for="anim-source">Source</label>
                    <input class="txt" id="anim-source" type="text" value={selected.source}
                           onfocus={(event) => event.currentTarget.select()}
                           onchange={(event) => setProp('trigger.source', event.currentTarget.value)} />
                  </div>
                  {#if sequence}
                    <p class="hint">Follows the value instead of playing: at 30% of its range the control shows the pose 30% along the axis.</p>
                  {:else}
                    <div class="r">
                      <span class="lab">Origin</span>
                      <Segmented options={VALUE_ORIGINS.map((value) => ({ value, label: ORIGIN_LABELS[value], title: ORIGIN_TITLES[value] }))}
                                 value={selected.origin} ariaLabel="Origin"
                                 onchange={(value) => setProp('trigger.origin', value)} />
                    </div>
                  {/if}
                {/if}
              {/if}
              {#if againOffered.length}
                <!-- Set off again while it still plays (utils/animationFollowUps.js `again`). -->
                <div class="r" data-again>
                  <span class="lab" title="What it does when it is set off again while it still plays">Set off again</span>
                  <PropertySelect options={againOffered.map((value) => ({ value, label: AGAIN_LABELS[value] }))}
                                  value={againShown} ariaLabel="If set off again while still playing"
                                  onchange={(value) => setProp('again', value)} />
                </div>
                <p class="hint" data-again-hint>{AGAIN_TITLES[againShown]}.</p>
              {/if}
              {#if releaseOffered.length}
                <!-- When the state that holds it ends (`release`), and how long a glide back takes. -->
                <div class="r" data-release>
                  <span class="lab" title="What it does when the state that holds it ends">State ends</span>
                  <PropertySelect options={releaseOffered.map((value) => ({ value, label: releaseLabel(value, selected) }))}
                                  value={releaseShown} ariaLabel="When its state ends"
                                  onchange={(value) => setProp('release', value)} />
                </div>
                {#if releaseShown === 'glide'}
                  <div class="r">
                    <span class="lab">Glide</span>
                    <div class="cell"><NumberCell label="ms" value={selected.releaseMs} min={GLIDE_LIMITS[0]} max={GLIDE_LIMITS[1]} step={10}
                      onchange={(value) => setProp('releaseMs', Math.max(GLIDE_LIMITS[0], Math.min(GLIDE_LIMITS[1], Math.round(value))))} /></div>
                  </div>
                {/if}
                <p class="hint" data-release-hint>{releaseShown === 'round' && sequence && !selected.loop ? 'Plays on to its end, then stops' : RELEASE_TITLES[releaseShown]}.</p>
              {/if}
              {#each selectedClashes as clash (clash.other + clash.role)}
                <p class="warn clashwarn" class:wins={clash.role === 'wins'}>{clash.text}</p>
              {/each}
            </div>
          </div>
        </section>

        <!-- 3. What it does: tracks, changes or frames, by kind -->
        <section class="col editcol">
          {#if keyframes}
            <div class="pane">
              <div class="panehead">
                <b>Frames</b>
                <span class="count">{selected.frames.length}</span>
                <div class="playson">
                  <span>Plays on</span>
                  <!-- A keyframe animation plays on a place, not a property: the path bar's
                       place and part, the same picker the other kinds add a change with. -->
                  <PathBar {control} kind="keyframes" compact value={keyframeTargets(selected.part)[0]}
                           onchange={(target) => setProp('targets', [{ path: target.path }])} />
                </div>
              </div>
              <div class="panebody">
                {#if targets.some((entry) => !entry.status.works)}
                  <p class="warn">{targets.find((entry) => !entry.status.works).status.detail}</p>
                {/if}
                <FramesEditor frames={selected.frames} gradient={paintsGradient} image={paintsImage} onchange={(next) => setProp('frames', next)} />
                <p class="hint">Scale, turn, move and fade, and two colours: fill recolours a solid fill, a shape or a line; text, its text. A gradient or an image keeps its own colours.</p>
                {#if fillBody}
                  <p class="hint" data-fill-body={fillBody}>Drawn with its parts, this control has no face of its own: fill colours its {bodyPartLabel(fillBody)}. Play it on another part to colour that one.</p>
                {/if}
              </div>
            </div>
          {:else if textKind}
            <div class="pane">
              <div class="panehead">
                <b>Text effect</b>
              </div>
              <div class="panebody">
                {#if targets.some((entry) => !entry.status.works)}
                  <p class="warn">{targets.find((entry) => !entry.status.works).status.detail}</p>
                {/if}
                <TextEffectEditor row={selected} {control} onpatch={(patch) => setProps(patch)} />
              </div>
            </div>
          {:else if emitKind}
            <div class="pane">
              <div class="panehead">
                <b>Words thrown</b>
              </div>
              <div class="panebody" data-emit-animation>
                <div class="r">
                  <span class="lab">Shows</span>
                  <Segmented options={[
                    ...(fromKey ? [] : [{ value: 'value', label: 'The value' }, { value: 'delta', label: 'How far it moved' }]),
                    ...(notesOffered ? [{ value: 'note', label: 'The note' }, { value: 'chord', label: 'The chord' }] : []),
                    { value: 'words', label: 'Words' }, { value: 'count', label: 'A count' },
                  ]}
                             value={selected.animation.shows ?? (fromKey ? 'words' : 'value')} ariaLabel="Shows" onchange={(value) => setProps(value === 'words' && !String(selected.animation.words ?? '').trim() ? { shows: value, words: '+1' } : { shows: value })} />
                </div>
                {#if (selected.animation.shows ?? (fromKey ? 'words' : 'value')) === 'words'}
                  <div class="r">
                    <span class="lab">Words</span>
                    <div class="cell" data-emit-words><PropertyText value={selected.animation.words ?? ''} placeholder="+1" ariaLabel="Words thrown"
                      commit={(value) => setProp('words', String(value ?? '').trim().slice(0, 24))} /></div>
                  </div>
                {/if}
                <div class="r">
                  <span class="lab">From</span>
                  <Segmented options={fromKey
                    ? [{ value: 'centre', label: levelOffered ? 'The meter' : 'The key' }, { value: 'tip', label: 'Above it' }]
                    : [{ value: 'tip', label: 'The pointer’s tip' }, { value: 'centre', label: 'The centre' }]}
                             value={selected.animation.from ?? (fromKey ? 'centre' : 'tip')} ariaLabel="From" onchange={(value) => setProp('from', value)} />
                </div>
                <div class="r">
                  <span class="lab">Flies</span>
                  {#if fromKey}
                    <span class="note">Up</span>
                  {:else}
                    <Segmented options={[{ value: 'pointer', label: 'Along the pointer' }, { value: 'up', label: 'Up' }]}
                               value={selected.animation.direction ?? 'pointer'} ariaLabel="Flies" onchange={(value) => setProp('direction', value)} />
                  {/if}
                  <div class="cell"><NumberCell label="px" value={selected.animation.travel ?? 36} min={0} max={400} step={2}
                    onchange={(value) => setProp('travel', Math.max(0, Math.min(400, Math.round(value))))} /></div>
                </div>
                <div class="r">
                  <span class="lab">Size</span>
                  <div class="cell"><NumberCell label="px" value={selected.animation.size ?? 12} min={6} max={72} step={1}
                    onchange={(value) => setProp('size', Math.max(6, Math.min(72, Math.round(value))))} /></div>
                </div>
                {#if fromKey}
                  <p class="hint">Each time it plays, the words — or how many times it has played — rise from {controlName} and fade. Several can be in the air at once.</p>
                {:else}
                  <p class="hint">Each time it plays, {controlName}'s value — or how far it moved since the last word — flies out and fades. Several can be in the air at once. On a step trigger, one word a step, while it is turned too.</p>
                {/if}
              </div>
            </div>
          {:else if valueKind}
            <div class="pane">
              <div class="panehead">
                <b>Where the value is drawn</b>
                <span class="count">{selected.valueFrames.length}</span>
              </div>
              <div class="panebody" data-value-animation>
                {#if targets.some((entry) => !entry.status.works)}
                  <p class="warn">{targets.find((entry) => !entry.status.works).status.detail}</p>
                {/if}
                <ValueFramesEditor frames={selected.valueFrames} onchange={(next) => setProp('frames', next)} />
                <p class="hint">It moves the drawing, not the value: nothing is sent, and the readout still says what the value is. It ends on the value, and while {controlName} is turned it shows where it is turned to.</p>
              </div>
            </div>
          {:else if sequence}
            <div class="transport">
              <button type="button" class="mk go" class:on={playing} onclick={togglePlay} title={playing ? 'Stop' : 'Play on the canvas'} aria-label={playing ? 'Stop' : 'Play'}>
                {#if playing}<Square size={13} />{:else}<Play size={13} />{/if} {playing ? 'Stop' : 'Play'}
              </button>
              <span class="time" aria-live="off" title="Where the playhead is">{playhead} ms <s>of {axisLength}</s></span>
              <button type="button" class="mk" disabled={!targets.length} onclick={addKeyframeAtPlayhead} title="Add a keyframe to the selected track at the playhead">
                <Plus size={13} /> Keyframe at {playhead} ms
              </button>
              {#if selectedKeys.length > 1}
                <span class="kfat" aria-live="off" title="Drag one and they all move. Delete removes them all. Ctrl+C copies them.">
                  <i aria-hidden="true"></i> {selectedKeys.length} keyframes selected
                </span>
              {:else if selectedKeyframeTime !== null}
                <span class="kfat" class:moving={!!draggedKeyframe} aria-live="off" title="Where the selected keyframe is. It follows the keyframe while you drag it.">
                  <i aria-hidden="true"></i> selected keyframe {selectedKeyframeTime} ms
                </span>
              {/if}
              {#if keyframeNote}<span class="kfnote" role="status" title={keyframeNote}>{keyframeNote}</span>{/if}
            </div>
            <SequenceTimeline
              {tracks}
              duration={axisLength}
              time={playhead}
              selected={holds(selectedKeyframe) ? selectedKeyframe : null}
              alsoSelected={moreKeyframes.filter(holds)}
              oncopy={copyKeyframes}
              onpaste={pasteKeyframes}
              onselectall={selectAllKeyframes}
              selectedTrack={targetIndex}
              {adding}
              addrow={addbox}
              ontime={scrubTo}
              onmove={moveKeyframes}
              ondrag={(at) => { draggedKeyframe = at; }}
              onselect={(at, { toggle = false } = {}) => {
                keyframeNote = '';
                if (toggle && at) toggleKeyframe(at); else selectOnly(at);
                if (at) { rawTargetIndex = at.track; side = 'details'; }
              }}
              onselecttrack={(index) => { rawTargetIndex = index; }}
              onremove={drop}
              onreorder={reorder}
              ontoggleadd={() => { adding = !adding; }}
              ondelete={(at) => { if (!selectedKeys.some((other) => sameKey(other, at))) selectOnly(at); deleteSelectedKeyframe(); }}
            />
          {:else}
            <div class="pane">
              <div class="panehead">
                <b>What it eases</b>
                <span class="count">{targets.length}</span>
                <button type="button" class="addtoggle" class:on={adding} aria-expanded={adding}
                        title="Add a change: pick a part and what to ease" onclick={() => { adding = !adding; }}>
                  <Plus size={13} aria-hidden="true" /> Add
                </button>
              </div>
              {#if adding}{@render addbox()}{/if}
              <div class="panebody">
                <TargetList
                  rows={targets}
                  selectedIndex={targetIndex}
                  onselect={(index) => { rawTargetIndex = index; }}
                  onremove={drop}
                  onreorder={reorder}
                />
              </div>
            </div>
          {/if}
        </section>

        <!-- 4. The thing in hand, or the control itself -->
        <aside class="col sidecol">
          <div class="sideswitch">
            <Segmented options={[{ value: 'details', label: 'Details' }, { value: 'preview', label: 'Preview', title: 'The control, live: hover, press and drag it, or Play' }]}
                       value={side} ariaLabel="Side panel" onchange={(value) => { side = value; }} />
          </div>
          {#if side === 'preview'}
            <AnimationStage {control} row={selected} />
          {:else if selectedKeys.length > 1}
            <div class="kfbox">
              <p class="where"><i aria-hidden="true"></i> {selectedKeys.length} keyframes</p>
              <p class="note">Drag one and they all move, or nudge them with the arrow keys. The Easing strip sets the curve each arrives with. Ctrl+C copies them; Ctrl+V pastes at the playhead.</p>
              <button type="button" class="mk danger" onclick={deleteSelectedKeyframe}><Trash2 size={13} /> Delete {selectedKeys.length} keyframes</button>
            </div>
          {:else if keyframeAt}
            <div class="kfbox">
              <p class="where"><i aria-hidden="true"></i> {tracks[keyframeAt.track]?.label ?? 'Keyframe'}</p>
              <div class="r">
                <label for="kf-time">Time</label>
                <div class="cell"><NumberCell label="ms" value={selectedKeyframeTime ?? keyframeAt.keyframe.time} min={0} step={10}
                  onchange={(value) => patchSelectedKeyframe({ time: Math.max(0, Math.round(value)) })} /></div>
              </div>
              <div class="r">
                <label for="kf-value">Value</label>
                {#if keyframeAt.colour}
                  <input class="txt" id="kf-value" type="text" value={keyframeAt.keyframe.value} aria-label="Colour, AARRGGBB"
                         onfocus={(event) => event.currentTarget.select()}
                         onchange={(event) => patchSelectedKeyframe({ value: event.currentTarget.value })} />
                {:else}
                  <div class="cell"><NumberCell label="" value={keyframeAt.keyframe.value} step={1}
                    onchange={(value) => patchSelectedKeyframe({ value })} /></div>
                {/if}
              </div>
              <div class="r">
                <span class="lab" title="The curve it arrives with. Pick it in the Easing strip below.">Arrives</span>
                <span class="val">{keyframeAt.keyframe.easing}</span>
              </div>
              <button type="button" class="mk danger" onclick={deleteSelectedKeyframe}><Trash2 size={13} /> Delete keyframe</button>
            </div>
          {:else if !sequence && selected.easing === CUSTOM_EASING}
            <div class="curvebox">
              <BezierEditor points={selected.curve.points} onchange={(points) => setProps({ easing: CUSTOM_EASING, bezier: points })} />
              <p class="hint">A script's ce.anim moves the same way given these four as its curve:
                <code>{selected.curve.points.map((v) => Math.round(v * 1000) / 1000).join(', ')}</code>.</p>
            </div>
          {:else if !sequence && selected.easing === SPRING_EASING}
            <div class="curvebox">
              <div class="r">
                <span class="lab" title="How quickly the bounce dies away">Damping</span>
                <div class="cell"><NumberCell label="damp" value={selected.curve.damping} step={0.5}
                  min={SPRING_LIMITS.damping[0]} max={SPRING_LIMITS.damping[1]}
                  onchange={(value) => setProps({ easing: SPRING_EASING, spring: cleanSpring({ ...selected.curve, damping: value }) })} /></div>
              </div>
              <div class="r">
                <span class="lab" title="How many times it swings before it settles">Bounce</span>
                <div class="cell"><NumberCell label="freq" value={selected.curve.frequency} step={1}
                  min={SPRING_LIMITS.frequency[0]} max={SPRING_LIMITS.frequency[1]}
                  onchange={(value) => setProps({ easing: SPRING_EASING, spring: cleanSpring({ ...selected.curve, frequency: value }) })} /></div>
              </div>
              <p class="hint">A script's ce.anim moves the same way with curve <code>"spring"</code>,
                damping <code>{selected.curve.damping}</code> and frequency <code>{selected.curve.frequency}</code>.</p>
            </div>
          {:else}
            <p class="note">{sequence
              ? 'Click a keyframe to edit its time and value here. The playhead moves from the ruler only; double-click a keyframe to send the playhead to it.'
              : 'Pick an easing in the strip below. Custom and spring open their settings here.'}</p>
          {/if}
        </aside>
      {:else}
        <section class="col editcol">
          <p class="note">No animation selected. Name one on the left and add it, or pick a preset below.</p>
        </section>
      {/if}
    </div>

    <!-- The strip: every easing, and the presets -->
    <div class="strip">
      <div class="striplab">
        <b>Easing</b>
        <span>{easingNote}</span>
      </div>
      <div class="easings" role="group" aria-label="Easing">
        {#each EASING_CHOICES as name (name)}
          {@const on = easingApplies(name) && activeEasing === name}
          <button type="button" class="easing" class:on class:off={!easingApplies(name)}
                  aria-pressed={on}
                  title={easingApplies(name) ? (EASING_TITLES[name] ?? `Use ${name}`) : easingNote}
                  onclick={() => pickEasing(name)}>
            <EasingCurve easing={easingShape(name, on)} active={on} width={58} height={34} label={`${name} easing curve`} />
            <span>{name}</span>
          </button>
        {/each}
      </div>
      <div class="sep" aria-hidden="true"></div>
      <div class="striplab presetlab">
        <b>Presets</b>
        {#if presetReport}
          <span class="report" title={presetReport}>{presetReport}</span>
        {:else}
          <span class="hint">{selectionIds.length > 1 ? `Shift+click: all ${selectionIds.length} selected` : 'adds an animation'}</span>
        {/if}
      </div>
      <div class="presets" role="group" aria-label="Presets">
        {#each ANIMATION_PRESETS as entry (entry.id)}
          <button type="button" class="preset" title={entry.summary}
                  onclick={(event) => addPreset(entry.id, event.shiftKey && selectionIds.length > 1)}>{entry.label}</button>
        {/each}
        <button type="button" class="preset" data-recipe="nameValue"
                title="On a knob's name Label (or the Label itself): the name, and the value while the knob is touched — pushed in, then the name typed back"
                onclick={addNameValueSwap}>Name ↔ value</button>
        <button type="button" class="preset library" data-library aria-pressed={presetPanel === 'library'}
                title="Your animation presets and this panel's: apply, import, export"
                onclick={() => { presetPanel = presetPanel === 'library' ? '' : 'library'; }}>Library…</button>
      </div>
    </div>
    {#if presetPanel}
      <PresetLibrary mode={presetPanel} {control} selectedName={selected?.name ?? ''} targets={presetTargets}
                     onclose={() => { presetPanel = ''; }} onreport={(text) => { presetReport = text; }} />
    {/if}
  {/if}
</div>

<style>
  /* One band and a strip, sized to the dock: nothing here scrolls the tab itself. A column that
     is too tall for a short dock scrolls on its own, and the track list scrolls inside its box.
     Type is 13 to 14 px and never under 12; the old tab's labels were 8 to 10. */
  .anim-tab {
    position: relative;
    height: 100%;
    display: flex;
    flex-direction: column;
    min-height: 0;
    overflow: hidden;
    background: #0F1215;
    color: #E8EEF3;
    font: 400 13px/1.35 'IBM Plex Sans', system-ui, sans-serif;
    --pp-field-height: 30px;
    --pp-field-font: 13px;
    --pp-field-label-font: 12px;
    --pp-segment-font: 13px;
    --pp-field-steps: 16px;
    --pp-field-radius: 6px;
    --pp-field-bg: #12161A;
    --pp-field-border: #3A434D;
    --pp-field-fg: #E8EEF3;
  }

  .band { flex: 1; min-height: 0; display: flex; }
  .col { box-sizing: border-box; min-height: 0; min-width: 0; padding: 10px 12px; overflow: hidden auto; scrollbar-color: #4A5560 transparent; }

  /* 1. the list */
  .motioncol { flex: 1 1 640px; background: #171B1F; }
  .emptymotion { width: min(860px, 100%); margin-top: 14px; text-align: left; }
  .empty.withmotion { max-width: 900px; overflow: auto; }
  .motionrow { display: flex; align-items: baseline; justify-content: space-between; gap: 8px; width: 100%; padding: 6px 9px; border: 1px solid #2B323A; border-radius: 6px; background: #1B2126; color: #C3D0DA; font: 400 12px/1.3 'IBM Plex Sans', system-ui, sans-serif; text-align: left; cursor: pointer; }
  .motionrow b { font-weight: 600; color: #E8F4FF; }
  .motionrow:hover { border-color: #3E5A73; }
  .motionrow.on { border-color: #2A8FD6; background: #13212D; }
  .listcol { flex: 0 0 256px; display: flex; flex-direction: column; gap: 8px; border-right: 1px solid #2B323A; background: #151A1E; }
  .who { display: flex; align-items: center; gap: 8px; min-width: 0; white-space: nowrap; }
  .who b { font-size: 15px; font-weight: 600; color: #E8EEF3; min-width: 0; overflow: hidden; text-overflow: ellipsis; }
  .who em { font-style: normal; font-size: 12px; color: #AEB9C4; }
  /* With its motion counted the count is too long to share the line: it goes under the name. */
  .who.counted { flex-wrap: wrap; row-gap: 2px; }
  .who.counted em { order: 2; flex-basis: 100%; }
  .headtools { margin-left: auto; display: flex; gap: 2px; flex: none; }
  .ic {
    width: 26px; height: 26px; display: flex; align-items: center; justify-content: center; padding: 0;
    border: 1px solid transparent; border-radius: 5px; background: transparent; color: #AEB9C4; cursor: pointer;
  }
  .ic:hover:not(:disabled) { border-color: #3A434D; color: #E8EEF3; }
  .ic:disabled { opacity: 0.4; cursor: default; }
  .who .stale { font-style: normal; font-size: 12px; color: #F6D58A; border: 1px solid #7A5C16; border-radius: 4px; padding: 0 5px; }
  .alarms { display: flex; flex-wrap: wrap; gap: 4px; }
  .alarm {
    font-size: 12px; font-weight: 600; color: #1A1206; background: #E5A029;
    padding: 2px 7px; border-radius: 4px; white-space: nowrap;
  }
  button.alarm { border: 0; font-family: inherit; line-height: inherit; cursor: pointer; }
  .listwrap { flex: 1; min-height: 60px; display: flex; flex-direction: column; }
  .newrow { display: flex; gap: 6px; }
  .newrow .txt { flex: 1; }
  .renerr { margin: 0; font-size: 12px; color: #F6D58A; }
  .renerr.note { color: #AEB9C4; }
  .ic.paste { flex: none; align-self: center; }
  .mk.tosel { margin-left: auto; white-space: nowrap; }
  .kfnote { min-width: 0; color: #AEB9C4; font-size: 12px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .listfoot { display: flex; align-items: center; gap: 6px; }
  .allon { display: flex; align-items: center; justify-content: space-between; gap: 8px; font-size: 13px; color: #AEB9C4; flex: 1; min-width: 0; }
  .allseg { display: flex; flex: 0 0 84px; }

  /* 2. settings */
  /* It gives way before the editor does: on a narrow window it is one column that scrolls itself. */
  .setcol { flex: 0 2 620px; min-width: 290px; border-right: 1px solid #2B323A; background: #171B1F; container-type: inline-size; }
  .setbox { display: grid; grid-template-columns: minmax(0, 0.8fr) minmax(0, 1.2fr); gap: 6px 18px; align-items: start; }
  /* Narrow: timing above, then what starts it. The column scrolls itself. */
  @container (max-width: 520px) { .setbox { grid-template-columns: minmax(0, 1fr); } }
  .kindrow { grid-column: 1 / -1; }
  .grpcol { display: flex; flex-direction: column; gap: 6px; min-width: 0; }
  .grp { font-size: 12px; font-weight: 600; color: #AEB9C4; }
  .r { display: grid; grid-template-columns: 68px minmax(0, 1fr); align-items: center; gap: 8px; min-height: 30px; }
  .r.top { align-items: start; }
  .r.top > .lab { padding-top: 6px; }
  .r label, .r .lab { font-size: 13px; color: #AEB9C4; }
  .cell { display: flex; min-width: 0; }
  .r .val { font: 400 13px/1 'IBM Plex Mono', ui-monospace, monospace; color: #E8EEF3; }
  .txt {
    box-sizing: border-box; min-width: 0; width: 100%; height: 30px; padding: 0 8px;
    border: 1px solid #3A434D; border-radius: 6px; background: #12161A; color: #E8EEF3;
    font: 400 13px/1 'IBM Plex Sans', system-ui, sans-serif; outline: none;
  }
  .txt:focus { border-color: #7CC4FF; }
  .hint { margin: 0; font-size: 12px; line-height: 1.4; color: #AEB9C4; }
  .hint code { font-family: 'IBM Plex Mono', ui-monospace, monospace; color: #E8EEF3; }
  .note { margin: 0; font-size: 13px; line-height: 1.45; color: #AEB9C4; }
  .warn {
    margin: 0; padding: 6px 8px; font-size: 12px; line-height: 1.4;
    border: 1px solid #7A5C16; border-radius: 6px; background: #2E2410; color: #F6D58A;
  }
  .warn b { font-weight: 600; color: #FFF1C9; }
  .warn.clashwarn.wins { border-color: #2B323A; background: #171B1F; color: #AEB9C4; }
  .dbg {
    align-self: flex-start; height: 24px; padding: 0 8px; border: 1px solid #3A434D; border-radius: 5px;
    background: transparent; color: #AEB9C4; font: 400 12px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer;
  }
  .dbg:hover { color: #E8EEF3; border-color: #5B6670; }
  .dbgrow { display: flex; gap: 6px; flex-wrap: wrap; }
  .preset.library { border-color: #2E5677; background: #16314A; color: #D6ECFF; }
  .preset.library[aria-pressed='true'] { border-color: #5AA9E6; }

  /* buttons */
  .mk {
    display: inline-flex; align-items: center; justify-content: center; gap: 6px;
    height: 30px; padding: 0 12px; flex: none;
    border: 1px solid #3A434D; border-radius: 6px; background: #1E2328; color: #E8EEF3;
    font: 500 13px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer; white-space: nowrap;
  }
  .mk:hover:not(:disabled) { border-color: #5B6670; }
  .mk:disabled { opacity: 0.45; cursor: default; }
  .mk.go { border-color: #2E7D6B; background: #10362F; color: #BFF3E6; }
  .mk.go:hover:not(:disabled) { border-color: #3DDBB4; }
  .mk.on { border-color: #F5B83D; color: #F5B83D; }
  .mk.quiet { border-color: transparent; background: transparent; color: #AEB9C4; padding: 0 8px; }
  .mk.quiet:hover:not(:disabled) { color: #E8EEF3; border-color: #3A434D; }
  .mk.danger { border-color: #8A3B3B; background: #331818; color: #FFC9C9; }
  .addtoggle {
    display: inline-flex; align-items: center; gap: 5px; height: 26px; padding: 0 10px; margin-left: auto;
    border: 1px solid #2E7D6B; border-radius: 6px; background: #10362F; color: #BFF3E6;
    font: 500 13px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer;
  }
  .addtoggle:hover { border-color: #3DDBB4; }
  .addtoggle.on { background: #17493F; }

  /* 3. the editor */
  .editcol { flex: 1 1 520px; min-width: 380px; display: flex; flex-direction: column; gap: 8px; overflow: hidden; }
  .transport { display: flex; align-items: center; gap: 12px; flex: none; min-width: 0; }
  .transport .time { font: 400 14px/1 'IBM Plex Mono', ui-monospace, monospace; color: #E8EEF3; white-space: nowrap; }
  .transport .time s { text-decoration: none; color: #AEB9C4; margin-left: 4px; }
  /* The selected keyframe's own time: the red of a selected diamond, so it is read as that one. */
  .kfat { margin-left: auto; display: inline-flex; align-items: center; gap: 7px; font-size: 13px; color: #AEB9C4; font-variant-numeric: tabular-nums; white-space: nowrap; }
  .kfat i, .kfbox .where i { width: 8px; height: 8px; background: #FF6B6B; outline: 2px solid #FFFFFF; transform: rotate(45deg); flex: 0 0 auto; }
  .kfat.moving { color: #E8EEF3; }

  .pane { flex: 1; min-height: 0; display: flex; flex-direction: column; border: 1px solid #2B323A; border-radius: 8px; background: #12161A; overflow: hidden; }
  .panehead { flex: none; display: flex; align-items: center; gap: 8px; height: 32px; padding: 0 6px 0 12px; border-bottom: 1px solid #2B323A; background: #171B1F; font-size: 13px; }
  .panehead b { font-weight: 600; }
  .panehead .count { color: #AEB9C4; }
  .panebody { flex: 1; min-height: 0; overflow: hidden auto; padding: 8px; display: flex; flex-direction: column; gap: 8px; scrollbar-color: #4A5560 #12161A; }
  .playson { margin-left: auto; display: flex; align-items: center; gap: 8px; font-size: 13px; color: #AEB9C4; min-width: 0; }
  .playson > span { white-space: nowrap; }

  .addbox { display: flex; flex-wrap: wrap; align-items: flex-start; gap: 6px 10px; padding: 6px 12px; border-bottom: 1px solid #2B323A; background: #1A2026; }
  .addpath { flex: 1 1 420px; min-width: 0; font-size: 13px; color: #AEB9C4; }
  .addbtn {
    display: inline-flex; align-items: center; gap: 6px; height: 30px; padding: 0 12px;
    border: 1px solid #2E7D6B; border-radius: 6px; background: #10362F; color: #BFF3E6;
    font: 500 13px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer; white-space: nowrap;
  }
  .addbtn:hover:not(:disabled) { border-color: #3DDBB4; }
  .addbtn:disabled { opacity: 0.45; cursor: default; }
  .addbox .warn { flex: 1 1 100%; }

  /* 4. details / preview */
  .sidecol { flex: 0 0 256px; display: flex; flex-direction: column; gap: 10px; border-left: 1px solid #2B323A; background: #151A1E; }
  .sideswitch { display: flex; flex: none; }
  .kfbox, .curvebox { display: flex; flex-direction: column; gap: 7px; }
  .kfbox .r, .curvebox .r { grid-template-columns: 64px minmax(0, 1fr); }
  .kfbox .where { margin: 0; display: flex; align-items: center; gap: 8px; font-size: 13px; color: #AEB9C4; min-width: 0; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }

  /* the strip */
  .strip {
    flex: none; height: 78px; box-sizing: border-box; display: flex; align-items: center; gap: 14px;
    padding: 0 12px; border-top: 1px solid #2B323A; background: #151A1E; overflow: auto hidden; scrollbar-color: #4A5560 transparent;
  }
  .striplab { flex: 0 0 136px; display: flex; flex-direction: column; gap: 2px; min-width: 0; }
  .striplab b { font-size: 14px; font-weight: 600; }
  .striplab span { font-size: 12px; line-height: 1.25; color: #AEB9C4; max-height: 2.5em; overflow: hidden; }
  .striplab .report { color: #BFF3E6; }
  .presetlab { flex-basis: 150px; }
  .easings { display: flex; gap: 5px; flex: none; }
  .easing {
    width: 70px; height: 62px; box-sizing: border-box; padding: 3px 0 2px;
    display: flex; flex-direction: column; align-items: center; justify-content: space-between;
    border: 1px solid #2B323A; border-radius: 6px; background: #171B1F; color: #E8EEF3;
    font: 400 12px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer;
  }
  .easing:hover { border-color: #5B6670; }
  .easing.on { border-color: #5AA9E6; background: #173A5A; }
  .easing.off { color: #8A96A3; cursor: default; }
  .easing.off :global(svg) { opacity: 0.4; }
  .easing :global(.curve) { border: 0; background: transparent; }
  .sep { flex: 0 0 1px; align-self: stretch; margin: 10px 0; background: #2B323A; }
  .presets { flex: 1 1 300px; min-width: 300px; display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 5px; }
  .preset {
    height: 28px; padding: 0 8px; border: 1px solid #3A434D; border-radius: 6px; background: #1E2328; color: #E8EEF3;
    font: 400 13px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer; white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
  }
  .preset:hover { border-color: #5B6670; }

  /* nothing armed */
  .empty { margin: auto; max-width: 440px; padding: 16px; text-align: center; display: flex; flex-direction: column; gap: 10px; align-items: center; }
  .empty strong { font-size: 15px; font-weight: 600; }
  .empty p { margin: 0; font-size: 13px; line-height: 1.5; color: #AEB9C4; }
  .arm {
    height: 32px; padding: 0 14px; border: 1px solid #2E7D6B; border-radius: 6px; background: #10362F; color: #BFF3E6;
    font: 500 13px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer;
  }
  .arm:disabled { opacity: 0.45; cursor: default; }
</style>
