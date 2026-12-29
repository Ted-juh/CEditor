<script>
  import { getContext, untrack } from 'svelte';
  import { resolveInteractionContext } from '../utils/interactionRuntime.js';
  import SliderShapeFill from './SliderShapeFill.svelte';
  import { knobOutlinePath } from '../utils/knobOutlines.js';
  import { knobTrack } from '../utils/knobTrack.js';
  import { transitionDeclaration, colourTransitionVar } from '../utils/transitionCss.js';
  import { parseTiming } from '../utils/easing.js';
  import { RENDERED_FRAME, renderedCapSpec, renderedFrame, renderedLookSpec, renderedLooks, renderedTurn, requestRenderedLook } from '../utils/renderedLook.js';
  import { activeControlSet } from '../stores/controlSets.js';
  import { animationDeclaration, colourVariables } from '../utils/keyframeAnimation.js';
  import { resolveSliderSemanticParts } from '../utils/sliderEntityFactory.js';
  import { samePlain } from '../utils/keptIfSame.js';
  import { splitText, textEffectClips, textPieceStyles, odometerChanged, effectInTurn, wordsHistory } from '../utils/textEffects.js';
  import { markClipBox, markPieceStyles } from '../utils/anatomyWords.js';
  import { numberOr, clamp } from '../utils/primitives.js';
  import {
    formatSliderNumericValue,
    getSliderGeometry,
    getSliderOrientation,
    getSliderValueMode,
  } from '../utils/sliderBehavior.js';
  import {
    buildSliderHandleLabelAnchors,
    buildSliderTickStops,
    normalizeDegrees,
    resolveCircularArcSweep,
    resolveCircularPoint,
    resolveLinearPointerPoint,
    resolveLinearTrackFrame,
    sliderNormalizedToAngle,
  } from '../utils/sliderGeometry.js';

  let {
    control = null,
    runtime = null,
    width = 0,
    height = 0,
    partTransitions = null,
    partAnimations = null,
    // Keyframe colour channels per part, or null when the control has no colour frames.
    partColours = null,
    // What a value effect draws instead of the value, 0 to 1, or null (utils/valueDrawn.js, step 6).
    // It moves the drawing only: readouts and handle labels still say what the value is.
    drawnValue = null,
    // Text effects playing on the knob's own words, by part (utils/anatomyWords.js): its scale's
    // numbers and ticks, and the labels on its handles. The keyframe player's `texts`, or null.
    partTexts = null,
    // Words an `emit` animation threw (utils/keyframeAnimation.js EMIT): each flies out from the
    // pointer's tip, or the dial's centre, and fades. The keyframe player keeps them while they fly.
    emits = null,
    // The drawing cut to the box here, where the box it sits in lets the readout and the thrown
    // words hang past it (CanvasControl `labels-hang`): what was cut before is cut the same.
    clipDrawing = false,
    debug = false,
  } = $props();

  function argbToCss(value, fallback = 'rgba(255,255,255,1)') {
    const raw = String(value ?? '').replace(/^#/, '').trim();
    if (raw.length === 8) {
      const alpha = parseInt(raw.slice(0, 2), 16) / 255;
      const rgb = raw.slice(2);
      return `rgba(${parseInt(rgb.slice(0, 2), 16)}, ${parseInt(rgb.slice(2, 4), 16)}, ${parseInt(rgb.slice(4, 6), 16)}, ${alpha.toFixed(3)})`;
    }
    if (raw.length === 6) {
      return `#${raw}`;
    }
    return fallback;
  }

  function describeArcPath(radius, startAngle, sweepAngle, direction, center = null) {
    const safeSweep = clamp(Math.abs(numberOr(sweepAngle, 0)), 0, 359.999);
    const normalizedStart = normalizeDegrees(startAngle);
    const normalizedEnd = normalizeDegrees(direction === 'ccw'
      ? normalizedStart - safeSweep
      : normalizedStart + safeSweep);
    const start = resolveCircularPoint(width, height, normalizedStart, radius, center);
    const end = resolveCircularPoint(width, height, normalizedEnd, radius, center);
    const largeArcFlag = safeSweep > 180 ? 1 : 0;
    const sweepFlag = direction === 'ccw' ? 0 : 1;
    return `M ${start.x.toFixed(3)} ${start.y.toFixed(3)} A ${radius.toFixed(3)} ${radius.toFixed(3)} 0 ${largeArcFlag} ${sweepFlag} ${end.x.toFixed(3)} ${end.y.toFixed(3)}`;
  }

  function safeSvgId(value) {
    return String(value ?? 'slider').replace(/[^a-zA-Z0-9_-]/g, '_');
  }

  function lineBounds(x1, y1, x2, y2, strokeWidth) {
    const pad = (Math.max(1, numberOr(strokeWidth, 0)) / 2) + 1;
    return {
      x: Math.min(x1, x2) - pad,
      y: Math.min(y1, y2) - pad,
      width: Math.abs(x2 - x1) + (pad * 2),
      height: Math.abs(y2 - y1) + (pad * 2),
    };
  }

  function circleBounds(cx, cy, radius, strokeWidth = 0) {
    const pad = (Math.max(0, numberOr(strokeWidth, 0)) / 2) + 1;
    const outerRadius = Math.max(1, numberOr(radius, 0)) + pad;
    return {
      x: cx - outerRadius,
      y: cy - outerRadius,
      width: outerRadius * 2,
      height: outerRadius * 2,
    };
  }

  function arcBounds(center, radius, strokeWidth) {
    return circleBounds(numberOr(center?.x, 0), numberOr(center?.y, 0), radius, strokeWidth);
  }

  function partBorderWidth(part, fallback = 0) {
    const border = part?._children?.Background?._children?.Border ?? null;
    if (border?.enabled === false) return 0;
    return Math.max(0, numberOr(border?.thickness, fallback));
  }

  function partBorderColour(part, fallback = '#000000') {
    return argbToCss(part?._children?.Background?._children?.Border?.colour, fallback);
  }

  // One declaration for every renderer (utils/transitionCss.js). This used to be
  // `transition: all <one timing>`, which gave every property on a slider part — colour included —
  // whichever of transform, size or opacity was set first. Reduced motion and dragging are decided
  // upstream now, by the tracker in CanvasControl, for every control and not only sliders.
  function buildTransitionStyle(bucket) {
    if (!bucket) return '';
    return `${transitionDeclaration(bucket, { target: 'svg' })} ${colourTransitionVar(bucket.colour ?? null, { svg: true })}`.trim();
  }

  function textTransformForCase(caseMode) {
    const value = String(caseMode ?? 'normal').trim().toLowerCase();
    if (value === 'uppercase') return 'uppercase';
    if (value === 'lowercase') return 'lowercase';
    if (value === 'smallcaps') return 'none';
    return 'none';
  }

  function textDecorationForFont(font) {
    const lines = [];
    if (font?.underline === true) lines.push('underline');
    if (font?.strikethrough === true) lines.push('line-through');
    if (font?.overline === true) lines.push('overline');
    return lines.length ? lines.join(' ') : 'none';
  }

  function buildLabelShadow(textEffects, fallbackColour) {
    const shadows = [];
    if (textEffects?.shadowEnabled === true && String(textEffects?.shadowStyle ?? 'soft') === 'soft') {
      shadows.push([
        `${numberOr(textEffects?.shadowOffsetX, 1)}px`,
        `${numberOr(textEffects?.shadowOffsetY, 1)}px`,
        `${Math.max(0, numberOr(textEffects?.shadowBlur, 2))}px`,
        argbToCss(textEffects?.shadowColour, 'rgba(0,0,0,0.5)'),
      ].join(' '));
    }
    if (textEffects?.glowEnabled === true) {
      shadows.push([
        '0',
        '0',
        `${Math.max(0, numberOr(textEffects?.glowSize, 4))}px`,
        argbToCss(textEffects?.glowColour, argbToCss(fallbackColour, '#FFFFFF')),
      ].join(' '));
    }
    return shadows.join(', ');
  }

  function buildLabelFilter(textEffects) {
    if (textEffects?.blurEnabled === true) {
      return `blur(${Math.max(0, numberOr(textEffects?.blurAmount, 1))}px)`;
    }
    return '';
  }

  function highlightStop(stop, mode, startValue, currentValue, endValue) {
    if (mode === 'single') {
      return stop >= Math.min(startValue, currentValue) && stop <= Math.max(startValue, currentValue);
    }

    if (startValue <= endValue) {
      return stop >= startValue && stop <= endValue;
    }

    return stop >= startValue || stop <= endValue;
  }

  /**
   * A handle label's own motion: the keyframe animation on its part (a readout that floats up and
   * fades when the knob is let go) and its part's transitions (a readout a state shows, eased in).
   * It is HTML beside the drawing, so it takes the part's timing as any part's box does. Its colour
   * and opacity only: where it stands is the pointer's, which a transform transition would fight.
   */
  function labelMotion(partName) {
    if (!partName) return '';
    const bucket = partTransitions?.get?.(partName) ?? null;
    const timing = bucket ? transitionDeclaration({ transform: null, size: null, opacity: bucket.opacity, colour: bucket.colour }, { target: 'part' }) : '';
    return `${timing}${animationDeclaration(partAnimations?.get?.(partName) ?? null)}`.replace(/;$/, '');
  }

  function labelStyle(part, anchor, partName = '') {
    const text = part?._children?.Text ?? null;
    const fill = text?._children?.Fill ?? null;
    const font = text?._children?.Font ?? null;
    const effects = text?._children?.Effects ?? null;
    const shadow = buildLabelShadow(effects, fill?.colour ?? 'FFFFFFFF');
    const filter = buildLabelFilter(effects);
    return [
      `left:${numberOr(anchor?.x, 0)}px`,
      `top:${numberOr(anchor?.y, 0)}px`,
      anchor?.align === 'start' ? 'transform:translate(0, -50%)' : '',
      `color:${argbToCss(fill?.colour, '#FFFFFF')}`,
      `font-family:${JSON.stringify(font?.family ?? 'Arial')}`,
      `font-size:${numberOr(font?.size, 11)}px`,
      `font-weight:${numberOr(font?.weightValue, 600)}`,
      `font-style:${String(font?.style ?? 'Normal').trim().toLowerCase() === 'italic' ? 'italic' : 'normal'}`,
      `letter-spacing:${numberOr(font?.letterSpacing, 0)}px`,
      `word-spacing:${numberOr(font?.wordSpacing, 0)}px`,
      `text-transform:${textTransformForCase(font?.caseMode)}`,
      `font-variant-caps:${String(font?.caseMode ?? '').trim().toLowerCase() === 'smallcaps' ? 'small-caps' : 'normal'}`,
      `text-decoration-line:${textDecorationForFont(font)}`,
      `text-decoration-thickness:${Math.max(1, numberOr(font?.underlineThickness, 1))}px`,
      `text-shadow:${shadow || 'none'}`,
      `filter:${filter || 'none'}`,
      effects?.outlineEnabled === true ? `-webkit-text-stroke:${Math.max(0, numberOr(effects?.outlineThickness ?? effects?.outlineWidth, 1))}px ${argbToCss(effects?.outlineColour, '#000000')}` : '',
      `opacity:${numberOr(part?.opacity, 1)}`,
      labelMotion(partName),
    ].filter(Boolean).join(';');
  }

  function labelContent(part, fallback = '') {
    const authored = String(part?._children?.Text?.content ?? '').trim();
    return authored || fallback;
  }

  let behavior = $derived(control?._children?.Behavior ?? null);
  // Worked out again only when the control's Parts say something else. A value written to the knob is
  // a new control, its Parts a new object with the same contents (its control set is applied to it
  // afresh), and resolving them afresh was a deep copy of every part, and a new `parts`, so everything
  // drawn from them was worked out again, on every write: under a hand on Storm's sky, 200 ms of every
  // 4.6 s. Comparing them is cheaper than the copy, and far cheaper than what hangs off it. Kept here,
  // by this renderer alone: other callers may change what they are given.
  let partsSource = null;
  let partsResolved = null;
  let parts = $derived.by(() => {
    const source = control?._children?.Parts ?? null;
    if (partsResolved && (source === partsSource || samePlain(source, partsSource))) {
      partsSource = source;
      return partsResolved;
    }
    partsSource = source;
    partsResolved = resolveSliderSemanticParts(source);
    return partsResolved;
  });
  // The sizes it is drawn with and, for a knob, the circle it is drawn round: worked out in one
  // place (utils/knobTrack.js), which Preview's and the Test Bench's hit tests and Create Component
  // from Selection's layers ask too, so all four agree.
  let track = $derived(knobTrack({ behavior, parts: parts?._children }, width, height));
  // Edit mode has no runtime overlay; its geometry must still use authored values.
  let signals = $derived(runtime?.signals ?? resolveInteractionContext(control));
  let geometry = $derived(getSliderGeometry(behavior));
  let orientation = $derived(getSliderOrientation(behavior));
  let valueMode = $derived(getSliderValueMode(behavior));
  let targetValues = $derived({
    start: numberOr(signals?.startValueNormalized, 0),
    current: numberOr(signals?.currentValueNormalized, numberOr(signals?.valueNormalized, 0)),
    end: numberOr(signals?.endValueNormalized, 1),
  });

  // --- The value glide -------------------------------------------------------------------------
  // A pointer is drawn with SVG attributes (cx, x1, an arc's d), and CSS cannot transition an
  // attribute, so a "when the value changes" animation on pointerCurrent/Start/End — the default
  // Knob and Slider both ship one — did nothing on the controls it was written for. The glide moves
  // the DRAWN value along the same curve in JS instead. The tracker in CanvasControl only hands a
  // pointer a timing for a value change that is not a drag, so a drag still tracks the mouse 1:1.
  //
  // The track fill and selected range are drawn from the same value, so their size timing (the
  // defaults' rangeSlide) starts a glide too; the pointers' timing wins when both are set, because
  // one value cannot move on two curves.
  const VALUE_DRAWN_PARTS = ['pointerCurrent', 'pointerStart', 'pointerEnd', 'bodyTrackFill', 'bodySelectedRange'];

  function glideTimingFrom(transitions) {
    for (const name of VALUE_DRAWN_PARTS) {
      const bucket = transitions?.get?.(name);
      const timing = bucket?.transform ?? bucket?.size ?? null;
      if (timing) return parseTiming(timing);
    }
    return null;
  }

  const playerSettling = getContext('playerSettling');
  let glideTiming = $derived(glideTimingFrom(partTransitions));
  let glide = $state(null);
  let glideFrame = 0;
  let glideFrom = null;
  let glideTarget = null;

  const lerpValues = (a, b, t) => ({
    start: a.start + (b.start - a.start) * t,
    current: a.current + (b.current - a.current) * t,
    end: a.end + (b.end - a.end) * t,
  });
  const sameValues = (a, b) => !!a && !!b
    && Math.abs(a.start - b.start) < 1e-6 && Math.abs(a.current - b.current) < 1e-6 && Math.abs(a.end - b.end) < 1e-6;

  // Before the DOM updates, so the first frame of a glide draws where it starts, not where it ends.
  $effect.pre(() => {
    const next = targetValues;
    const timing = glideTiming;
    untrack(() => {
      // A re-render mid-glide that does not move the target — the pointer arriving, a state
      // patch — lets the glide run on. Restarting it would stretch it by a whole duration.
      if (glideFrame && glideTarget && sameValues(glideTarget, next)) return;
      const from = glide ?? glideFrom;
      glideFrom = next;
      glideTarget = next;
      if (glideFrame) { cancelAnimationFrame(glideFrame); glideFrame = 0; }
      if (playerSettling?.() || !timing || timing.duration + timing.delay <= 0 || !from || sameValues(from, next)
          || typeof requestAnimationFrame !== 'function') {
        glide = null;
        return;
      }
      const startedAt = performance.now();
      glide = from;
      const step = (now) => {
        const progress = Math.min(1, Math.max(0, (now - startedAt - timing.delay) / Math.max(1, timing.duration)));
        if (progress >= 1) { glide = null; glideFrame = 0; return; }
        glide = lerpValues(from, next, timing.ease(progress));
        glideFrame = requestAnimationFrame(step);
      };
      glideFrame = requestAnimationFrame(step);
    });
  });
  $effect(() => () => { if (glideFrame) cancelAnimationFrame(glideFrame); glideFrame = 0; });

  let normalizedValues = $derived(Number.isFinite(drawnValue)
    ? { ...(glide ?? targetValues), current: Math.max(0, Math.min(1, drawnValue)) }
    : (glide ?? targetValues));
  let rawValues = $derived({
    start: numberOr(signals?.startValueRaw, 0),
    current: numberOr(signals?.currentValueRaw, numberOr(signals?.valueRaw, 0)),
    end: numberOr(signals?.endValueRaw, 0),
  });
  let showTicks = $derived(track.showTicks);
  // Behavior.tickRadius: the scale's own radius, a percentage of the track's, where a knob prints
  // its scale away from its value arc (0, the default: on the track, either side of its width).
  let tickRadiusShare = $derived(track.tickRadiusShare);
  let showHandleLabels = $derived(behavior?.showHandleLabels === true);
  let trackBasePart = $derived(parts?._children?.bodyTrackBase ?? null);
  let trackFillPart = $derived(parts?._children?.bodyTrackFill ?? null);
  let selectedRangePart = $derived(parts?._children?.bodySelectedRange ?? null);
  let centerMarkerPart = $derived(parts?._children?.bodyCenterMarker ?? null);
  let pointerStartPart = $derived(parts?._children?.pointerStart ?? null);
  let pointerCurrentPart = $derived(parts?._children?.pointerCurrent ?? null);
  let pointerEndPart = $derived(parts?._children?.pointerEnd ?? null);
  let tickMajorPart = $derived(parts?._children?.tickMajor ?? null);
  let tickMinorPart = $derived(parts?._children?.tickMinor ?? null);
  // The labels riding the handles: the only text it draws. Its name, value and range ends are
  // Labels of their own beside it (utils/labelShows.js), and its track keeps no room for them.
  let labelParts = $derived({
    start: parts?._children?.labelStart ?? null,
    current: parts?._children?.labelCurrent ?? null,
    end: parts?._children?.labelEnd ?? null,
  });
  let trackThickness = $derived(track.trackThickness);
  let pointerCurrentSize = $derived(track.pointerCurrentSize);
  // The knob's body (utils/sliderEntityFactory.js `bodyCap`): a disc under the pointer, sized as a
  // percentage of the track's diameter or in px, drawn only when the part is visible and the
  // geometry is circular. A set turns it on; a document that never heard of it keeps its arc.
  let bodyCapPart = $derived(parts?._children?.bodyCap ?? null);
  // The knob's housing (utils/sliderEntityFactory.js `bodyHousing`): a plate under everything,
  // sized as the cap is, a percentage of the track's radius.
  let bodyHousingPart = $derived(parts?._children?.bodyHousing ?? null);
  let bodyHousingRadius = $derived.by(() => {
    if (geometry !== 'circular' || bodyHousingPart?.visible !== true) return 0;
    const size = Math.max(0, numberOr(bodyHousingPart?._children?.Layout?.width, 100));
    return String(bodyHousingPart?._children?.Layout?.widthUnit ?? 'percent') === 'px' ? size / 2 : circularMetrics.radius * (size / 100);
  });
  // The cap's and the housing's outline (utils/knobOutlines.js): a circle unless the part says
  // otherwise, turned with the value when the part `turns`.
  //
  // A plate seen in perspective (the sculpted synth set, models/directionKnobParts.js): `aspect` is
  // its height as a percentage of its width (an oval below 100) and `shiftY` moves it down, or up
  // below 0, by that percentage of the track's radius. Its outline is drawn at its own rotation,
  // squashed, then turned with the value and moved, so an oval ring turns as a gimbal does.
  function plateFrame(part) {
    return {
      aspect: Math.max(5, Math.min(400, numberOr(part?.aspect, 100))) / 100,
      shift: (circularMetrics.radius * numberOr(part?.shiftY, 0)) / 100,
    };
  }
  function outlineShapeFor(part, r) {
    const kind = String(part?.outline ?? 'circle');
    const turnDegrees = part?.turns === true ? sliderNormalizedToAngle(behavior, normalizedValues.current) + 90 : 0;
    const { aspect, shift } = plateFrame(part);
    const cx = circularCenter.x;
    const cy = circularCenter.y;
    if (aspect !== 1 || shift !== 0) {
      const d = kind === 'circle'
        ? `M${(cx - r).toFixed(2)} ${cy.toFixed(2)} a${r.toFixed(2)} ${r.toFixed(2)} 0 1 0 ${(2 * r).toFixed(2)} 0 a${r.toFixed(2)} ${r.toFixed(2)} 0 1 0 ${(-2 * r).toFixed(2)} 0 Z`
        : knobOutlinePath(kind, cx, cy, r, { count: part?.outlineCount, depth: part?.outlineDepth, rotation: numberOr(part?.outlineRotation, 0) });
      const transform = `translate(0 ${shift.toFixed(2)}) rotate(${turnDegrees.toFixed(2)} ${cx.toFixed(2)} ${cy.toFixed(2)}) `
        + `translate(${cx.toFixed(2)} ${cy.toFixed(2)}) scale(1 ${aspect.toFixed(4)}) translate(${(-cx).toFixed(2)} ${(-cy).toFixed(2)})`;
      // Its fill's box: the oval's own while it stays put, so a gradient runs across the oval; a
      // square that holds it at any angle while it turns.
      const half = r * Math.max(1, aspect);
      const bounds = part?.turns === true
        ? { x: cx - half - 1, y: cy + shift - half - 1, width: 2 * half + 2, height: 2 * half + 2 }
        : { x: cx - r - 1, y: cy + shift - r * aspect - 1, width: 2 * r + 2, height: 2 * r * aspect + 2 };
      return { kind: 'filled-path', d, transform, bounds };
    }
    const d = kind === 'circle' ? '' : knobOutlinePath(kind, cx, cy, r, {
      count: part?.outlineCount, depth: part?.outlineDepth, rotation: numberOr(part?.outlineRotation, 0) + turnDegrees,
    });
    return d
      ? { kind: 'filled-path', d }
      : { kind: 'circle', cx, cy, r };
  }
  let bodyCapRadius = $derived.by(() => {
    if (geometry !== 'circular' || bodyCapPart?.visible !== true) return 0;
    const layout = bodyCapPart?._children?.Layout ?? {};
    const size = Math.max(0, numberOr(layout.width, 72));
    return String(layout.widthUnit ?? 'percent') === 'px' ? size / 2 : circularMetrics.radius * (size / 100);
  });
  // The skirt (utils/sliderEntityFactory.js `bodySkirt`): a second plate between the housing and
  // the cap; the insert (`bodyInsert`): a disc set into the cap. Sized as the housing and the cap
  // are, a percentage of the track's radius or px.
  let bodySkirtPart = $derived(parts?._children?.bodySkirt ?? null);
  let bodyInsertPart = $derived(parts?._children?.bodyInsert ?? null);
  function plateRadius(part, fallback) {
    if (geometry !== 'circular' || part?.visible !== true) return 0;
    const layout = part?._children?.Layout ?? {};
    const size = Math.max(0, numberOr(layout.width, fallback));
    return String(layout.widthUnit ?? 'percent') === 'px' ? size / 2 : circularMetrics.radius * (size / 100);
  }
  let bodySkirtRadius = $derived(plateRadius(bodySkirtPart, 90));
  let bodyInsertRadius = $derived(plateRadius(bodyInsertPart, 45));
  // A plate's shadow: its own outline again, `shadowOffset` % of its radius lower, in
  // `shadowColour`, softened by `shadowBlur` % of its radius. None unless the part asks.
  function plateShadow(part, r) {
    const offset = numberOr(part?.shadowOffset, 0);
    if (!(r > 0) || !(offset > 0 || numberOr(part?.shadowBlur, 0) > 0)) return null;
    return { dy: r * offset / 100, blur: r * Math.max(0, numberOr(part?.shadowBlur, 0)) / 100, colour: argbToCss(part?.shadowColour, 'rgba(0,0,0,0.6)') };
  }
  // The scale numbers (`tickNumber`, Behavior.scaleNumberCount/From/To): evenly round the sweep,
  // `Layout.offsetX` % of the track's radius out from the centre.
  let tickNumberPart = $derived(parts?._children?.tickNumber ?? null);
  let scaleNumberCount = $derived(track.scaleNumberCount);
  let scaleNumberSize = $derived(track.scaleNumberSize);
  let scaleNumberReach = $derived(track.scaleNumberReach);
  function scaleNumberText(i) {
    const from = numberOr(behavior?.scaleNumberFrom, 0);
    const to = numberOr(behavior?.scaleNumberTo, 10);
    const value = from + ((to - from) * i) / Math.max(1, scaleNumberCount - 1);
    return String(Math.round(value * 100) / 100);
  }
  // How the current-value pointer is drawn on a circular track: the dot that rides the arc, or a
  // line / chicken-head drawn from the centre out along the value angle, over the cap.
  let pointerKind = $derived(track.pointerKind);
  let pointerReach = $derived(bodyCapRadius > 0 ? bodyCapRadius : circularMetrics.radius * 0.7);
  // On a linear track a cap (current, start or end) can be the original dot, a fader cap
  // ('bar': a rectangle with a groove), a console cap ('console': the bar with a sheen, the
  // long-throw desk fader), a billet block ('block': the bar with a sheen and an inset top
  // plate, the photographed fader), a lens ('lens': a domed dot lit from inside), a glass dot
  // ('glass': a dot in a halo), a ring, or a line. For the rectangular kinds the pointer's
  // Layout.width is its size ALONG the travel and Layout.height ACROSS the track, whatever the
  // orientation; for the round kinds Layout.width is the diameter. Each cap part may also ask for
  // `sheen` (the cylinder gradient), `shadow` (a drop shadow on the panel), `glow` (a halo in its
  // own colour), and name a `grooveColour` and a `plateColour`. See the boards in
  // docs/design/control-sets.md — these are their fader caps, kind by kind.
  const LINEAR_CAP_KINDS = ['dot', 'bar', 'console', 'block', 'lens', 'glass', 'ring', 'line'];
  function capKindOf(part) {
    const kind = String(part?.kind ?? 'dot').toLowerCase();
    return geometry === 'linear' && LINEAR_CAP_KINDS.includes(kind) ? kind : 'dot';
  }
  const RECT_CAP_KINDS = ['bar', 'console', 'block'];
  function capGeometry(part, point) {
    const kind = capKindOf(part);
    const along = Math.max(2, numberOr(part?._children?.Layout?.width, 20));
    const across = Math.max(2, numberOr(part?._children?.Layout?.height, 20));
    const vertical = orientation === 'vertical';
    if (kind === 'ring') {
      const ring = Math.max(2, across / 4);
      return { kind, r: Math.max(2, (along / 2) - (ring / 2)), stroke: ring };
    }
    if (kind === 'line') {
      const w = vertical ? across : along;
      const h = vertical ? along : across;
      return kind === 'line' && vertical
        ? { kind, x1: point.x - w / 2, y1: point.y, x2: point.x + w / 2, y2: point.y, stroke: along }
        : { kind, x1: point.x, y1: point.y - h / 2, x2: point.x, y2: point.y + h / 2, stroke: along };
    }
    if (!RECT_CAP_KINDS.includes(kind)) return { kind, r: along / 2 };
    const w = vertical ? across : along;
    const h = vertical ? along : across;
    const x = point.x - (w / 2);
    const y = point.y - (h / 2);
    const stroke = Math.max(1.5, Math.min(w, h) * 0.18);
    const rx = kind === 'block' ? Math.min(w, h) * 0.15 : Math.min(w, h) * 0.18;
    // The groove runs across the travel, the length of the cap less a margin at each end; on a
    // block it is shorter, the board's engraved line on the top plate.
    const margin = kind === 'block' ? Math.max(6, Math.min(w, h) * 0.4) : 3;
    const groove = vertical
      ? { x1: x + margin, y1: point.y, x2: x + w - margin, y2: point.y }
      : { x1: point.x, y1: y + margin, x2: point.x, y2: y + h - margin };
    const inset = Math.max(2, Math.min(w, h) * 0.15);
    const plate = { x: x + inset, y: y + inset, w: w - inset * 2, h: h - inset * 2, rx: Math.max(1, rx - 1) };
    return { kind, x, y, w, h, rx, stroke, groove, plate };
  }
  // `glow` and `shadow` are filters in the svg's defs; both need room beyond the shape.
  let capGlowId = $derived(maskIdFor('capGlow'));
  let capShadowId = $derived(maskIdFor('capShadow'));
  let capSheenId = $derived(maskIdFor('capSheen'));
  let capDomeId = $derived(maskIdFor('capDome'));
  let fillGlowId = $derived(maskIdFor('fillGlow'));
  // The track: a slot (an inner shadow along its upper edge, the fader's cut in the plate), a
  // corner radius below a pill's (the boards' square-ended tracks), and a fill inset from the
  // slot's edge (`bodyTrackFill.inset`, px each side — the lit boards' 4 px light in a 10 px
  // slot). None of these change a track that does not ask.
  let trackSlot = $derived(trackBasePart?.slot === true);
  let trackRadius = $derived.by(() => {
    const corners = trackBasePart?._children?.Background?._children?.Corners;
    const r = numberOr(corners?.radius, 999);
    return r < trackThickness / 2 ? Math.max(0, r) : null;
  });
  let fillInset = $derived(Math.max(0, Math.min(trackThickness / 2 - 1, numberOr(trackFillPart?.inset, 0))));
  let fillThickness = $derived(Math.max(1, trackThickness - fillInset * 2));
  let fillGlow = $derived(trackFillPart?.glow === true);
  // A square-ended track is a rect; a pill is the line it always was. Both as a shape for
  // SliderShapeFill and as the attributes of the plain strokes drawn around it.
  function trackShape(x1, y1, x2, y2, thickness) {
    if (trackRadius === null) return { kind: 'line', x1, y1, x2, y2, strokeWidth: thickness, lineCap: 'round' };
    const vertical = orientation === 'vertical';
    return vertical
      ? { kind: 'rect', x: x1 - thickness / 2, y: Math.min(y1, y2), width: thickness, height: Math.abs(y2 - y1), rx: trackRadius }
      : { kind: 'rect', x: Math.min(x1, x2), y: y1 - thickness / 2, width: Math.abs(x2 - x1), height: thickness, rx: trackRadius };
  }
  // A readout in the cap (Parts.labelCurrent.anchor `centre`, shown) has the middle of the dial: a
  // line or bar pointer starts no nearer than two thirds of the way out, a tick at the rim, so the
  // number or the choice is not struck through. A readout hidden at rest gives the room back.
  let capReadout = $derived(geometry === 'circular' && showHandleLabels && String(labelParts.current?.anchor ?? '') === 'centre'
    && numberOr(labelParts.current?.opacity, 1) > 0 && labelParts.current?.visible !== false);
  const pointerInner = (share) => {
    const r0 = pointerReach * (share / 100);
    return capReadout ? Math.max(r0, pointerReach * 0.66) : r0;
  };

  function radialPointerShape(kind) {
    const angle = (sliderNormalizedToAngle(behavior, normalizedValues.current) * Math.PI) / 180;
    const ux = Math.cos(angle);
    const uy = Math.sin(angle);
    const cx = circularCenter.x;
    const cy = circularCenter.y;
    const tip = pointerReach * (numberOr(pointerCurrentPart?._children?.Layout?.height, 88) / 100);
    const thick = Math.max(1, pointerCurrentSize);
    if (kind === 'capdot') {
      // A dot on the cap: width is its diameter, height its distance out, both % of the cap radius.
      const r = Math.max(1.5, pointerReach * (numberOr(pointerCurrentPart?._children?.Layout?.width, 26) / 200));
      return { dot: { cx: cx + ux * tip, cy: cy + uy * tip, r } };
    }
    if (kind === 'line') {
      // Layout.offsetX is where the line starts, as a % of the cap radius (30 unless the set says).
      const r0 = pointerInner(numberOr(pointerCurrentPart?._children?.Layout?.offsetX, 30));
      return { line: { x1: cx + ux * r0, y1: cy + uy * r0, x2: cx + ux * tip, y2: cy + uy * tip, width: thick } };
    }
    const px = -uy;
    const py = ux;
    if (kind === 'bar') {
      // A painted bar with square ends, from Layout.offsetX to Layout.height out, its width a % of
      // the cap radius as theirs are, so it keeps its proportions at any size. `taper` narrows the
      // tip by that % of the width (a wedge), a negative one widens it. A border is an edge round
      // it, outside the fill: two fine lines with no fill between them, or a dark rim round a bar.
      const r0 = pointerInner(numberOr(pointerCurrentPart?._children?.Layout?.offsetX, 30));
      const halfBase = Math.max(0.5, pointerReach * numberOr(pointerCurrentPart?._children?.Layout?.width, 12) / 200);
      const halfTip = halfBase * (1 - Math.max(-300, Math.min(100, numberOr(pointerCurrentPart?.taper, 0))) / 100);
      const quad = (grow) => [[r0 - grow, -halfBase - grow], [tip + grow, -halfTip - grow], [tip + grow, halfTip + grow], [r0 - grow, halfBase + grow]]
        .map(([r, side]) => `${(cx + ux * r + px * side).toFixed(2)},${(cy + uy * r + py * side).toFixed(2)}`)
        .join(' ');
      const edge = partBorderWidth(pointerCurrentPart, 0);
      const points = quad(0);
      const xy = points.split(' ').map((pair) => pair.split(',').map(Number));
      const xs = xy.map(([x]) => x);
      const ys = xy.map(([, y]) => y);
      return { bar: {
        points, edge: edge > 0 ? quad(edge / 2) : '', edgeWidth: edge,
        // A shaded bar (a lever in brushed metal) is filled as a part is, through its Background.
        shaded: pointerCurrentPart?._children?.Background?._children?.Fill?.gradientEnabled === true,
        d: `M${xy.map(([x, y]) => `${x} ${y}`).join(' L')} Z`,
        bounds: { x: Math.min(...xs) - 1, y: Math.min(...ys) - 1, width: Math.max(...xs) - Math.min(...xs) + 2, height: Math.max(...ys) - Math.min(...ys) + 2 },
      } };
    }
    if (kind === 'needle') {
      // A drafting needle: a taper from its full width at the centre to a point, with a short
      // tail behind the centre. Width is its base in px, height its reach as a % of the cap radius.
      const half = thick / 2;
      const tail = pointerReach * (numberOr(pointerCurrentPart?._children?.Layout?.offsetX, 25) / 100);
      const points = [[tip, 0], [0, half], [-tail, half * 0.3], [-tail, -half * 0.3], [0, -half]]
        .map(([r, s]) => `${(cx + ux * r + px * s).toFixed(2)},${(cy + uy * r + py * s).toFixed(2)}`)
        .join(' ');
      return { polygon: { points, stroke: 1 } };
    }
    // A chicken-head: a blunt taper that starts behind the centre and reaches past the cap.
    const back = -pointerReach * 0.28;
    const halfBase = thick / 2;
    const halfTip = Math.max(1, thick * 0.22);
    const points = [[back, -halfBase], [tip, -halfTip], [tip, halfTip], [back, halfBase]]
      .map(([r, s]) => `${(cx + ux * r + px * s).toFixed(2)},${(cy + uy * r + py * s).toFixed(2)}`)
      .join(' ');
    return { polygon: { points, stroke: Math.max(1, thick * 0.35) } };
  }
  let pointerStartSize = $derived(track.pointerStartSize);
  let pointerEndSize = $derived(track.pointerEndSize);
  let maxPointerSize = $derived(track.maxPointerSize);
  let majorTickLength = $derived(track.majorTickLength);
  let minorTickLength = $derived(numberOr(tickMinorPart?._children?.Layout?.height, numberOr(behavior?.minorTickLength, 7)));
  let tickStrokeWidth = $derived(numberOr(tickMajorPart?._children?.Layout?.width, 2));
  let minorTickStrokeWidth = $derived(numberOr(tickMinorPart?._children?.Layout?.width, 1));
  let centerMarkerWidth = $derived(numberOr(centerMarkerPart?._children?.Layout?.width, 2));
  let centerMarkerLength = $derived(numberOr(centerMarkerPart?._children?.Layout?.height, 18));
  let showCenterMarker = $derived(behavior?.showCenterMarker === true && Number.isFinite(Number(behavior?.centerValue)));
  let centerMarkerNormalized = $derived.by(() => {
    const min = numberOr(behavior?.min, 0);
    const max = Math.max(min, numberOr(behavior?.max, min + 1));
    const span = max - min;
    if (!(span > 0)) return 0.5;
    return clamp((numberOr(behavior?.centerValue, min) - min) / span, 0, 1);
  });
  let lineFrame = $derived(resolveLinearTrackFrame(behavior, width, height, trackThickness, maxPointerSize));
  let circularFitTight = $derived(track.tight);
  let circularMetrics = $derived({ centerX: track.centerX, centerY: track.centerY, radius: track.radius });
  let circularCenter = $derived({
    x: circularMetrics.centerX,
    y: circularMetrics.centerY,
  });
  let builtAnchors = $derived(buildSliderHandleLabelAnchors(behavior, width, height, normalizedValues, {
    trackThickness,
    pointerSize: maxPointerSize,
    circle: circularMetrics,
  }));
  // On a vertical slider a handle's readout starts just past its cap's edge and reads away from it
  // (`align: start`): centred a fixed 22 px out, a word ran under a wide fader cap ("Pulse" as
  // "ulse"). How far across a cap is: a bar's or a block's height, a round one's diameter.
  const capAcross = (part) => {
    const kind = capKindOf(part);
    const layout = part?._children?.Layout;
    return Math.max(2, numberOr(RECT_CAP_KINDS.includes(kind) || kind === 'line' ? layout?.height : layout?.width, 20));
  };
  // How far right of a vertical track's centre its scale reaches: ticks drawn outside the track, or
  // across it, and a numeral printed past each tick that is one (linearTickLine, tickShape). The
  // readout starts past it as it does past the cap: Readout doors, on a fader that printed its
  // values up the scale, put 0.51 over the scale's own 0.5.
  const NUMERAL_ADVANCE = 0.62;   // a bold digit's width, of its font size; a little over, to be clear
  let scaleReach = $derived.by(() => {
    if (geometry !== 'linear' || orientation !== 'vertical' || behavior?.showTicks !== true) return 0;
    const placement = String(behavior?.tickPlacement ?? 'outside').trim().toLowerCase();
    if (placement === 'inside') return 0;
    const reach = (kind, length, stops) => {
      if (!stops.length) return 0;
      const end = placement === 'cross' ? length / 2 : trackThickness / 2 + length;
      if (kind !== 'numeral') return end;
      const widest = Math.max(...stops.map((stop) => tickNumeral(stop).length));
      return end + length * 0.6 + (widest * Math.max(6, length * 1.4) * NUMERAL_ADVANCE) / 2;
    };
    return Math.max(reach(majorTickKind, majorTickLength, majorStopsShown), reach(minorTickKind, minorTickLength, tickStops.minor ?? []));
  });
  let labelAnchors = $derived.by(() => {
    if (geometry !== 'linear' || orientation !== 'vertical') return builtAnchors;
    const beside = (role, part) => {
      const point = linearPointerPoint(role);
      return { x: point.x + Math.max(capAcross(part) / 2, scaleReach) + 6, y: point.y, align: 'start' };
    };
    return { start: beside('start', pointerStartPart), current: beside('current', pointerCurrentPart), end: beside('end', pointerEndPart) };
  });
  let tickStops = $derived(buildSliderTickStops(behavior));
  // How a tick is drawn (utils/sliderEntityFactory.js): a line, a dot, the stop's numeral, or a
  // line engraved into the plate. And which major stops draw at all — every one, the two ends, or
  // the ends and the centre (Behavior.tickStops). Minor ticks draw between the majors shown.
  function tickKindOf(part) {
    const kind = String(part?.kind ?? 'line').toLowerCase();
    return ['dot', 'numeral', 'engraved'].includes(kind) ? kind : 'line';
  }
  let majorTickKind = $derived(tickKindOf(tickMajorPart));
  let minorTickKind = $derived(tickKindOf(tickMinorPart));

  // A plate whose look is 'rendered' (utils/renderedLook.js, piece E): its image, made from its own
  // properties and lit by the set's lamp, or null while it is being made (the plain fill draws then).
  function renderedPlate(part, r) {
    if (String(part?.look ?? '') !== 'rendered' || r <= 0) return null;
    const spec = renderedLookSpec(part, {
      colour: part?._children?.Background?._children?.Fill?.colour,
      topColour: part?.renderTopColour || null,
      lamp: $activeControlSet?.lamp,
    });
    const side = 2 * r * RENDERED_FRAME;
    const scale = typeof window !== 'undefined' ? Math.min(3, (window.devicePixelRatio || 1) * 1.5) : 1.5;
    const turn = part?.turns === true ? sliderNormalizedToAngle(behavior, normalizedValues.current) + 90 : 0;
    const url = requestRenderedLook($renderedLooks, spec, side * scale, renderedTurn(spec, turn));
    if (!url) return null;
    const { shift } = plateFrame(part);
    return { url, x: circularCenter.x - side / 2, y: circularCenter.y + shift - side / 2, side };
  }

  // A fader cap whose look is 'rendered' (utils/renderedLook.js): a block the cap's size, or a turned
  // body for a round cap, as an image centred where the cap is; null while it is made, and the cap is
  // drawn as it always was meanwhile.
  function renderedCap(part, point, g) {
    if (String(part?.look ?? '') !== 'rendered') return null;
    const spec = renderedCapSpec(part, {
      vertical: orientation === 'vertical',
      colour: part?._children?.Background?._children?.Fill?.colour,
      topColour: part?.renderTopColour || null,
      lamp: $activeControlSet?.lamp,
    });
    if (!spec) return null;
    const big = g.r !== undefined ? 2 * g.r : Math.max(g.w, g.h);
    const frame = renderedFrame(spec);
    const w = frame.w * big;
    const h = frame.h * big;
    const scale = typeof window !== 'undefined' ? Math.min(3, (window.devicePixelRatio || 1) * 1.5) : 1.5;
    const url = requestRenderedLook($renderedLooks, spec, Math.max(w, h) * scale, 0);
    if (!url) return null;
    return { url, x: point.x - w / 2, y: point.y - h / 2, w, h, ridged: spec.topKind === 'ridged' };
  }

  // Grooves on a plate (`grooves`, a count): fine lines in from its edge, `grooveLength` % of its
  // radius, `grooveWidth` px, `grooveColour`; Precision's knurling round its face. They turn with
  // the plate when it turns.
  function plateGrooves(part, r) {
    const count = Math.max(0, Math.round(numberOr(part?.grooves, 0)));
    if (!count || r <= 0) return [];
    const turn = part?.turns === true ? sliderNormalizedToAngle(behavior, normalizedValues.current) + 90 : 0;
    const { shift } = plateFrame(part);
    const inner = r * (1 - Math.max(0, Math.min(100, numberOr(part?.grooveLength, 15))) / 100);
    const cx = circularCenter.x;
    const cy = circularCenter.y + shift;
    return Array.from({ length: count }, (_, i) => {
      const a = ((i * 360) / count + turn) * Math.PI / 180;
      const sx = Math.sin(a);
      const cy0 = -Math.cos(a);
      return { x1: cx + sx * r, y1: cy + cy0 * r, x2: cx + sx * inner, y2: cy + cy0 * inner };
    });
  }

  // A second scale (Behavior.secondScaleRadius, % of the track's radius; secondScaleCount, its
  // divisions): Dual Scale's inner ring of ticks, long and short in turn, in from that radius,
  // drawn as the first scale's ticks are.
  let secondScale = $derived.by(() => {
    if (geometry !== 'circular') return [];
    const share = Math.max(0, numberOr(behavior?.secondScaleRadius, 0)) / 100;
    const count = Math.max(0, Math.round(numberOr(behavior?.secondScaleCount, 0)));
    if (!share || !count) return [];
    const base = circularMetrics.radius * share;
    return Array.from({ length: count + 1 }, (_, i) => {
      const major = i % 2 === 0;
      const length = major ? majorTickLength : minorTickLength;
      const angle = sliderNormalizedToAngle(behavior, i / count);
      const start = resolveCircularPoint(width, height, angle, base, circularCenter);
      const end = resolveCircularPoint(width, height, angle, base - length, circularCenter);
      // `rank`: its place among the second scale's ticks of its kind, long and short alternating.
      return { major, rank: Math.floor(i / 2), line: { x1: start.x, y1: start.y, x2: end.x, y2: end.y } };
    });
  });

  // A second bar on the pointer (pointerCurrent markFrom, markTo, markWidth: % of the cap's radius,
  // as the bar's own; markColour): Dual Scale's dark bar on its cap, turning with the value.
  let pointerMark = $derived.by(() => {
    if (geometry !== 'circular' || !pointerCurrentPart || pointerCurrentPart.visible === false) return null;
    const to = numberOr(pointerCurrentPart.markTo, 0);
    const from = numberOr(pointerCurrentPart.markFrom, 0);
    const widthShare = numberOr(pointerCurrentPart.markWidth, 0);
    if (!(to > from) || widthShare <= 0) return null;
    const angle = (sliderNormalizedToAngle(behavior, normalizedValues.current) * Math.PI) / 180;
    const ux = Math.cos(angle);
    const uy = Math.sin(angle);
    const half = Math.max(0.25, pointerReach * widthShare / 200);
    const r0 = pointerReach * from / 100;
    const r1 = pointerReach * to / 100;
    const cx = circularCenter.x;
    const cy = circularCenter.y;
    const points = [[r0, -half], [r1, -half], [r1, half], [r0, half]]
      .map(([r, side]) => `${(cx + ux * r - uy * side).toFixed(2)},${(cy + uy * r + ux * side).toFixed(2)}`).join(' ');
    return { points, colour: argbToCss(pointerCurrentPart.markColour, '#1C2226') };
  });

  // What a numeral tick prints: the stop's index, or the value at the stop in the readout's
  // format with its trailing zeros dropped — a dial reads 0 · 0.5 · 1, not 0.00 · 0.50 · 1.00;
  // the precision is the readout's, and a scale is not a readout.
  function tickNumeral(stop) {
    if (String(behavior?.tickNumerals ?? 'index') !== 'value') return String(stop.index ?? 0);
    const min = numberOr(behavior?.min, 0);
    const max = numberOr(behavior?.max, 1);
    const text = formatSliderNumericValue(behavior, min + (max - min) * numberOr(stop.normalized, 0));
    return text.replace(/(\.\d*?[1-9])0+(?!\d)|\.0+(?!\d)/g, '$1');
  }
  let majorStopsShown = $derived.by(() => {
    const mode = String(behavior?.tickStops ?? 'all').trim();
    const list = tickStops.major.map((stop, index) => ({ ...stop, index }));
    if (mode === 'ends') return list.filter((stop) => stop.index === 0 || stop.index === list.length - 1);
    if (mode === 'endsCentre') {
      const mid = (list.length - 1) / 2;
      return list.filter((stop) => stop.index === 0 || stop.index === list.length - 1 || Math.abs(stop.index - mid) < 0.75);
    }
    return list;
  });
  let minorStopsShown = $derived.by(() => {
    if (String(behavior?.tickStops ?? 'all').trim() === 'all') return tickStops.minor;
    const shown = new Set(majorStopsShown.map((stop) => stop.index));
    return tickStops.minor.filter((stop) => shown.has(Number(String(stop.key).split('_')[1])));
  });
  let activeHandleLabel = $derived(String(signals?.activeHandle ?? 'current'));

  // --- Text effects on the knob's own words (utils/anatomyWords.js) ------------------------------
  // A scale's numbers and ticks are drawn here, not as parts, so a text effect on Parts.tickNumber,
  // tickMajor or tickMinor plays here: one piece a mark, round the scale in order. The labels on the
  // handles are HTML and are cut as a Label's words are.
  // Several effects on one part play one at a time (textEffects.js effectInTurn): an out, then the
  // in that brings the words back. `turnClock` moves when the next one is due, to draw it.
  let turnClock = $state(0);
  const now = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
  const effectTurn = (partName) => {
    void turnClock;
    return effectInTurn(partTexts?.get?.(partName) ?? [], now());
  };
  const wordsEffect = (partName) => effectTurn(partName).item;
  let nextTurn = $derived(Math.min(...['tickNumber', 'tickMajor', 'tickMinor', 'labelStart', 'labelCurrent', 'labelEnd']
    .map((partName) => effectTurn(partName).next ?? Infinity)));
  // A thrown word is gone once it has flown (keyframeAnimation.js EMIT): the player forgets it the
  // next time it is asked, which after the last turn of the knob may be a while.
  const wordEnd = (word) => word.at + word.emit.delay + word.emit.duration + 100;
  let wordsInFlight = $derived.by(() => {
    void turnClock;
    const t = now();
    return (emits ?? []).filter((word) => t < wordEnd(word));
  });
  let nextLanding = $derived(Math.min(...wordsInFlight.map(wordEnd)));
  $effect(() => {
    const due = Math.min(nextTurn, nextLanding);
    if (!Number.isFinite(due)) return undefined;
    const timer = setTimeout(() => { turnClock += 1; }, Math.max(0, due - now()) + 4);
    return () => clearTimeout(timer);
  });

  /**
   * One effect over a scale's marks ({ label, box }, in order round it): each mark's style and, for a
   * roll or a push, the box it is clipped to. Null when no effect plays on the part.
   */
  function marksFx(partName, item, marks) {
    if (!item || !marks.length) return null;
    // Where each mark is round the dial, for an effect that moves it about the centre (fly, fan); on
    // a slider, where it is beside the track, and the point on the track it stands at.
    const points = marks.map((mark) => markCentre(mark.box));
    const around = geometry === 'circular'
      ? { centre: circularCenter, points }
      : { linear: true, points, origins: points.map(onTrack), normal: awayFromTrack };
    const styles = markPieceStyles(item.effect, marks.map((mark) => mark.label), { phase: item.phase, seedText: `${partName}:${item.name}`, at: item.at ?? null, geometry: around });
    const clips = textEffectClips(item.effect);
    return marks.map((mark, i) => ({ style: styles[i], clip: clips ? { id: maskIdFor(`${partName}Word${i}`), ...markClipBox(mark.box) } : null }));
  }

  /** The point on a slider's track nearest to `point`. */
  function onTrack(point) {
    const { x1, y1, x2, y2 } = lineFrame;
    const lx = x2 - x1;
    const ly = y2 - y1;
    const t = Math.max(0, Math.min(1, ((point.x - x1) * lx + (point.y - y1) * ly) / Math.max(1e-6, lx * lx + ly * ly)));
    return { x: x1 + lx * t, y: y1 + ly * t };
  }

  /** The middle of what a mark covers: a number's or a dot's centre, a tick line's midpoint. */
  const markCentre = (box) => (box?.x1 != null ? { x: (box.x1 + box.x2) / 2, y: (box.y1 + box.y2) / 2 } : { x: box?.x ?? 0, y: box?.y ?? 0 });

  /** What a tick of this kind covers, for its clip: a numeral's text, a dot, or the line itself. */
  function tickBox(kind, line, length, strokeWidth, label) {
    if (kind === 'numeral') return { text: label, x: line.x2 + (line.x2 - line.x1) * 0.6, y: line.y2 + (line.y2 - line.y1) * 0.6, size: Math.max(6, length * 1.4) };
    if (kind === 'dot') return { r: Math.max(1.5, length * 0.45), x: (line.x1 + line.x2) / 2, y: (line.y1 + line.y2) / 2 };
    return { ...line, width: strokeWidth };
  }

  /** A part's ticks as marks: the scale's, then the second scale's of the same kind. */
  function tickMarks(major) {
    const kind = major ? majorTickKind : minorTickKind;
    const length = major ? majorTickLength : minorTickLength;
    const strokeWidth = major ? tickStrokeWidth : minorTickStrokeWidth;
    const lineOf = (stop) => (geometry === 'linear'
      ? linearTickLine(stop.normalized, length)
      : circularTickLine(sliderNormalizedToAngle(behavior, stop.normalized), length));
    const label = (stop) => tickNumeral(stop);
    return [
      ...(major ? majorStopsShown : minorStopsShown).map((stop) => ({ label: label(stop), box: tickBox(kind, lineOf(stop), length, strokeWidth, label(stop)) })),
      ...secondScale.filter((tick) => tick.major === major).map((tick) => ({ label: '', box: tickBox(kind, tick.line, length, strokeWidth, '') })),
    ];
  }

  let numbersFx = $derived.by(() => {
    const item = wordsEffect('tickNumber');
    if (!item || geometry === 'linear' || scaleNumberCount < 2) return null;
    return marksFx('tickNumber', item, Array.from({ length: scaleNumberCount }, (_, i) => {
      const a = (sliderNormalizedToAngle(behavior, i / (scaleNumberCount - 1)) * Math.PI) / 180;
      const label = scaleNumberText(i);
      return { label, box: { text: label, size: scaleNumberSize, x: circularCenter.x + Math.cos(a) * circularMetrics.radius * scaleNumberReach, y: circularCenter.y + Math.sin(a) * circularMetrics.radius * scaleNumberReach } };
    }));
  });
  let majorFx = $derived.by(() => {
    const item = showTicks ? wordsEffect('tickMajor') : null;
    return item ? marksFx('tickMajor', item, tickMarks(true)) : null;
  });
  let minorFx = $derived.by(() => {
    const item = showTicks ? wordsEffect('tickMinor') : null;
    return item ? marksFx('tickMinor', item, tickMarks(false)) : null;
  });
  let wordClips = $derived([...(numbersFx ?? []), ...(majorFx ?? []), ...(minorFx ?? [])].map((fx) => fx.clip).filter(Boolean));

  // What each handle label said before it last changed, for an odometer: the letters that differ
  // roll and the rest stand still. Not reactive state: it is read where the words are cut, and a
  // change of words is what re-renders them.
  const labelHistory = new Map();
  function previousWords(partName, text) {
    if (!labelHistory.has(partName)) labelHistory.set(partName, wordsHistory());
    return labelHistory.get(partName)(text);
  }

  /** A handle label's words cut for an effect, each with its style; null when none plays on it. */
  function labelWords(partName, text) {
    const words = String(text ?? '');
    const before = previousWords(partName, words);
    const item = wordsEffect(partName);
    if (!item) return null;
    let pieces = splitText(words, item.effect.split);
    // An odometer rolls only what changed since the words before (utils/textEffects.js).
    if (item.effect.effect === 'odometer' && item.effect.split === 'letter') {
      const changed = odometerChanged(words, before);
      pieces = pieces.map((piece, i) => ({ ...piece, animated: piece.animated && changed[i] !== false }));
    }
    const styles = textPieceStyles(item.effect, pieces, { phase: item.phase, seedText: `${partName}:${item.name}`, at: item.at ?? null });
    return { pieces: pieces.map((piece, i) => ({ ...piece, style: styles[i] })), clips: textEffectClips(item.effect) };
  }

  // --- Emitted words (utils/keyframeAnimation.js EMIT) -------------------------------------------
  const valueAt = (normalized) => numberOr(behavior?.min, 0) + (numberOr(behavior?.max, 1) - numberOr(behavior?.min, 0)) * clamp(numberOr(normalized, 0), 0, 1);
  /**
   * What a word says: the value as the readout prints it, the change since the last word, signed,
   * words of its own, or how many it has thrown.
   */
  function emittedText(word) {
    if (word.emit.shows === 'words') return word.emit.words || '+1';
    if (word.emit.shows === 'count') return String(word.count ?? 1);
    if (word.emit.shows !== 'delta') return formatSliderNumericValue(behavior, valueAt(word.value));
    const span = numberOr(behavior?.max, 1) - numberOr(behavior?.min, 0);
    const change = (numberOr(word.value, 0) - numberOr(word.from, 0)) * span;
    const precision = Math.max(0, Math.min(6, Math.round(numberOr(behavior?.precision, 2))));
    return `${change >= 0 ? '+' : '\u2212'}${Math.abs(change).toFixed(precision)}`;
  }
  // Away from a slider's track: to the right of a vertical one, up from a horizontal one.
  let awayFromTrack = $derived(orientation === 'vertical' ? { x: 1, y: 0 } : { x: 0, y: -1 });
  /**
   * Where a word leaves from and which way it flies. Round a dial: from the pointer's tip (14 px past
   * the track) or the centre, along the pointer or up. On a slider: from the cap's outer edge, or the
   * cap itself (`centre`), away from the track or up; both where the cap is at the word's value.
   */
  function wordFlight(word) {
    const normalized = numberOr(word.value, 0);
    if (geometry === 'circular') {
      const angle = (sliderNormalizedToAngle(behavior, normalized) * Math.PI) / 180;
      const start = word.emit.from === 'centre'
        ? circularCenter
        : resolveCircularPoint(width, height, sliderNormalizedToAngle(behavior, normalized), circularMetrics.radius + 14, circularCenter);
      const way = word.emit.direction === 'up' ? { x: 0, y: -1 } : { x: Math.cos(angle), y: Math.sin(angle) };
      return { start, way };
    }
    const cap = resolveLinearPointerPoint(behavior, width, height, normalized, trackThickness, pointerCurrentSize);
    // Beside a vertical fader's cap a word starts just past its edge and reads away from it, as the
    // readout does; above a horizontal one it is centred over it.
    const beside = word.emit.from !== 'centre' && orientation === 'vertical';
    const out = word.emit.from === 'centre' ? 0 : capAcross(pointerCurrentPart) / 2 + (beside ? 6 : 10);
    const start = { x: cap.x + awayFromTrack.x * out, y: cap.y + awayFromTrack.y * out };
    return { start, way: word.emit.direction === 'up' ? { x: 0, y: -1 } : awayFromTrack, align: beside ? 'start' : 'centre' };
  }
  let emittedWords = $derived.by(() => {
    if (!wordsInFlight.length) return [];
    return wordsInFlight.map((word) => {
      const { start, way, align } = wordFlight(word);
      const [dx, dy] = [way.x * word.emit.travel, way.y * word.emit.travel];
      const colour = word.emit.colour ? argbToCss(word.emit.colour) : argbToCss(labelParts.current?._children?.Text?._children?.Fill?.colour, '#FFFFFF');
      return {
        id: word.id,
        text: emittedText(word),
        style: [
          `left:${start.x.toFixed(1)}px`, `top:${start.y.toFixed(1)}px`, `color:${colour}`, `font-size:${word.emit.size}px`,
          ...(align === 'start' ? ['transform:translate(0, -50%)'] : []),
          `--ce-emit-x:${dx.toFixed(1)}px`, `--ce-emit-y:${dy.toFixed(1)}px`,
          `animation-duration:${Math.round(word.emit.duration)}ms`, `animation-delay:${Math.round(word.emit.delay)}ms`,
          // The move eases as the animation says; the fade holds, then drops in the last part.
          `animation-timing-function:${word.emit.easing}, cubic-bezier(0.7, 0, 0.9, 0.45)`,
        ].join(';'),
      };
    });
  });
  const sliderInstanceId = $props.id();
  let sliderMaskSeed = $derived(safeSvgId(`${control?._children?.Core?.id ?? 'slider'}-${sliderInstanceId}`));
  let singleFillOrigin = $derived(String(behavior?.fillOrigin ?? 'min').trim().toLowerCase() === 'center' ? centerMarkerNormalized : 0);
  let selectionStart = $derived(valueMode === 'single' ? singleFillOrigin : normalizedValues.start);
  let selectionEnd = $derived(valueMode === 'single' ? normalizedValues.current : normalizedValues.end);
  let circularStartAngle = $derived(sliderNormalizedToAngle(behavior, selectionStart));
  let circularEndAngle = $derived(sliderNormalizedToAngle(behavior, selectionEnd));
  let circularSelectionSweep = $derived(resolveCircularArcSweep(behavior, circularStartAngle, circularEndAngle));
  let authoredCircularDirection = $derived(String(behavior?.direction ?? 'cw').trim().toLowerCase() === 'ccw' ? 'ccw' : 'cw');
  let singleFillDirection = $derived(normalizedValues.current >= selectionStart
    ? authoredCircularDirection
    : oppositeDirection(authoredCircularDirection));
  let singleFillSweep = $derived(Math.abs(normalizedValues.current - selectionStart) * numberOr(behavior?.sweepAngle, 270));
  let trackPath = $derived.by(() => {
    if (geometry !== 'circular') return '';
    return describeArcPath(
      circularMetrics.radius,
      numberOr(behavior?.startAngle, 135),
      numberOr(behavior?.sweepAngle, 270),
      authoredCircularDirection,
      circularCenter,
    );
  });
  let fillPath = $derived.by(() => {
    if (geometry !== 'circular') return '';
    return describeArcPath(
      circularMetrics.radius,
      circularStartAngle,
      valueMode === 'single'
        ? singleFillSweep
        : circularSelectionSweep,
      valueMode === 'single' ? singleFillDirection : authoredCircularDirection,
      circularCenter,
    );
  });

  function maskIdFor(name) {
    return `${sliderMaskSeed}-${name}`;
  }

  function linearPointerPoint(role) {
    const normalized = role === 'start'
      ? normalizedValues.start
      : role === 'end'
        ? normalizedValues.end
        : normalizedValues.current;
    const size = role === 'start'
      ? pointerStartSize
      : role === 'end'
        ? pointerEndSize
        : pointerCurrentSize;
    return resolveLinearPointerPoint(behavior, width, height, normalized, trackThickness, size);
  }

  function circularPointerPoint(role) {
    const normalized = role === 'start'
      ? normalizedValues.start
      : role === 'end'
        ? normalizedValues.end
        : normalizedValues.current;
    return resolveCircularPoint(width, height, sliderNormalizedToAngle(behavior, normalized), circularMetrics.radius, circularCenter);
  }

  function linearTickLine(normalized, length) {
    const point = resolveLinearPointerPoint(behavior, width, height, normalized, trackThickness, maxPointerSize);
    const placement = String(behavior?.tickPlacement ?? 'outside').trim().toLowerCase();

    if (orientation === 'vertical') {
      if (placement === 'inside') {
        return {
          x1: point.x - (trackThickness / 2),
          y1: point.y,
          x2: point.x - (trackThickness / 2) - length,
          y2: point.y,
        };
      }
      if (placement === 'cross') {
        return {
          x1: point.x - (length / 2),
          y1: point.y,
          x2: point.x + (length / 2),
          y2: point.y,
        };
      }
      return {
        x1: point.x + (trackThickness / 2),
        y1: point.y,
        x2: point.x + (trackThickness / 2) + length,
        y2: point.y,
      };
    }

    if (placement === 'inside') {
      return {
        x1: point.x,
        y1: point.y - (trackThickness / 2),
        x2: point.x,
        y2: point.y - (trackThickness / 2) - length,
      };
    }
    if (placement === 'cross') {
      return {
        x1: point.x,
        y1: point.y - (length / 2),
        x2: point.x,
        y2: point.y + (length / 2),
      };
    }
    return {
      x1: point.x,
      y1: point.y + (trackThickness / 2),
      x2: point.x,
      y2: point.y + (trackThickness / 2) + length,
    };
  }

  function circularTickLine(angle, length) {
    const placement = String(behavior?.tickPlacement ?? 'outside').trim().toLowerCase();
    const base = tickRadiusShare > 0 ? circularMetrics.radius * tickRadiusShare : circularMetrics.radius;
    const half = tickRadiusShare > 0 ? 0 : trackThickness / 2;
    let startRadius = base + half;
    let endRadius = startRadius + length;

    if (placement === 'inside') {
      startRadius = base - half;
      endRadius = startRadius - length;
    } else if (placement === 'cross') {
      startRadius = base - (length / 2);
      endRadius = base + (length / 2);
    }

    const start = resolveCircularPoint(width, height, angle, startRadius, circularCenter);
    const end = resolveCircularPoint(width, height, angle, endRadius, circularCenter);
    return {
      x1: start.x,
      y1: start.y,
      x2: end.x,
      y2: end.y,
    };
  }

  function centerMarkerLine() {
    if (!showCenterMarker) return null;
    if (geometry === 'circular') {
      const angle = sliderNormalizedToAngle(behavior, centerMarkerNormalized);
      const start = resolveCircularPoint(width, height, angle, circularMetrics.radius - (centerMarkerLength / 2), circularCenter);
      const end = resolveCircularPoint(width, height, angle, circularMetrics.radius + (centerMarkerLength / 2), circularCenter);
      return {
        x1: start.x,
        y1: start.y,
        x2: end.x,
        y2: end.y,
      };
    }

    const point = resolveLinearPointerPoint(behavior, width, height, centerMarkerNormalized, trackThickness, maxPointerSize);
    if (orientation === 'vertical') {
      return {
        x1: point.x - (centerMarkerLength / 2),
        y1: point.y,
        x2: point.x + (centerMarkerLength / 2),
        y2: point.y,
      };
    }

    return {
      x1: point.x,
      y1: point.y - (centerMarkerLength / 2),
      x2: point.x,
      y2: point.y + (centerMarkerLength / 2),
    };
  }

  // The track fill, selected range and pointers (VALUE_DRAWN_PARTS, above) are redrawn from the
  // value every frame of a drag or a glide; a CSS transform transition on them would fight that.
  // Their colour and opacity still follow the part's timing — a pointer that lights up on press
  // should glide into its colour.

  /**
   * `paint` says what this element paints with the part's colour — 'fill', 'stroke', 'both' or
   * nothing — so a keyframe colour frame recolours that and leaves a border or a sheen alone. A
   * masked fill (SliderShapeFill) paints through BackgroundRenderer, which reads the part's colour
   * from the custom property this sets.
   */
  function pointerStyleFor(partName, paint = '', { motion = true } = {}) {
    const bucket = partTransitions?.get?.(partName) ?? null;
    const channels = partColours ? (partColours.get(partName) ?? {}) : null;
    const extra = !channels ? [] : [
      ...(paint === 'fill' || paint === 'both' ? (channels.shape ?? []) : []),
      ...(paint === 'stroke' || paint === 'both' ? (channels.stroke ?? []) : []),
    ];
    // A keyframe animation on a part composes with whatever draws it: it uses the individual
    // transform properties, about the shape's own centre (utils/keyframeAnimation.js). A plate takes
    // its motion on the group round the whole of it instead (plateScaleStyle), so `motion: false`.
    const own = motion ? (partAnimations?.get?.(partName) ?? null) : null;
    const animation = `${animationDeclaration(own, { svg: true, extra })} ${channels ? colourVariables(channels) : ''}`.trim();
    if (VALUE_DRAWN_PARTS.includes(String(partName))) {
      return `${buildTransitionStyle(bucket ? { transform: null, size: null, opacity: bucket.opacity, colour: bucket.colour } : null)} ${animation}`.trim();
    }
    return `${buildTransitionStyle(bucket)} ${animation}`.trim();
  }

  /**
   * A plate's own scale and motion, about the dial's centre, on the group round the whole plate —
   * its fill, its outline, its border and its grooves together.
   *   - Its scale (the part's Layout.scale): what a Hover state that lifts the cap, or a Pressed one
   *     that squeezes it, patches. The plate's size is its width, which draws it; its scale is drawn
   *     on top, so a state can change it and the part's transform timing can ease it, as a part's
   *     box scales anywhere else.
   *   - Its keyframe animation (a cap that spins on a flick): here rather than on the fill, which
   *     turned the paint inside a hexagon's outline and left the outline where it was.
   * Nothing is written with neither, so a knob that never scales or moves its plates draws as it
   * always did.
   */
  function plateScaleStyle(part, role) {
    const scale = numberOr(part?._children?.Layout?.scale, 1);
    const timing = partTransitions?.get?.(role)?.transform ?? null;
    const motion = partAnimations?.get?.(role) ?? null;
    if (scale === 1 && !timing && !motion?.length) return undefined;
    return [
      `transform-origin:${circularCenter.x.toFixed(2)}px ${circularCenter.y.toFixed(2)}px`,
      scale !== 1 || timing ? `scale:${Number(scale.toFixed(4))}` : '',
      timing ? `transition:scale ${timing}` : '',
      motion?.length ? `animation:${motion.join(', ')}` : '',
    ].filter(Boolean).join(';');
  }

  /**
   * How far a fader cap stands out toward you (the part's Layout.lift, 1 by default: what a Hover
   * state that lifts it, or a Pressed one that squeezes it, patches), drawn as a scale about the
   * cap's centre, on a group round the whole cap. Not Layout.scale: every slider and knob ships
   * states that patch its pointer's scale (1.08 while it is the active handle, which a single value
   * always is), never drawn on a fader cap; drawing them now would enlarge every slider there is.
   * Only the scale, and its own transition: the cap's keyframes are on its pieces already
   * (pointerStyleFor), and as a part the value moves, it takes no transform transition there, which
   * would make it lag the value. Only a cap that has a lift at all (Lift and Grip set it to 1): the
   * value's own glide is a transform transition on every slider's pointers, so a timing alone would
   * wrap every cap there is.
   */
  function capLiftStyle(part, role, point) {
    const raw = part?._children?.Layout?.lift;
    if (raw === undefined || raw === null || raw === '') return undefined;
    const scale = numberOr(raw, 1);
    const timing = partTransitions?.get?.(role)?.transform ?? null;
    return [
      `transform-origin:${point.x.toFixed(2)}px ${point.y.toFixed(2)}px`,
      `scale:${Number(scale.toFixed(4))}`,
      timing ? `transition:scale ${timing}` : '',
    ].filter(Boolean).join(';');
  }

  function oppositeDirection(direction) {
    return direction === 'ccw' ? 'cw' : 'ccw';
  }
</script>

<!-- The control's own colour frames stop here: what is drawn inside belongs to its parts. -->
<div class="slider-family-renderer" style={partColours ? colourVariables(null) : undefined}>
  <!-- data-drawn: where the value is drawn, 0 to 1 — the value, gliding, or a value effect's (step 6). -->
  <svg class="slider-svg" class:clipped={clipDrawing} data-drawn={normalizedValues.current.toFixed(4)} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} width={width} height={height} aria-hidden="true">
    {#if wordClips.length}
      <!-- The boxes a roll or a push moves the scale's marks through, one a mark. -->
      <defs>
        {#each wordClips as clip (clip.id)}
          <clipPath id={clip.id}><rect x={clip.x} y={clip.y} width={clip.width} height={clip.height} /></clipPath>
        {/each}
      </defs>
    {/if}
    <!-- A knob's plate (housing, skirt, cap, insert): its shadow, its fill in its outline, its
         border. `mask` names its fill's mask; `role` the part the pointer styles follow. -->
    {#snippet bodyPlate(part, r, mask, borderFallback, role = mask)}
      {@const rendered = renderedPlate(part, r)}
      {@const shape = outlineShapeFor(part, r)}
      {@const shadow = plateShadow(part, r)}
      {@const op = numberOr(part?.opacity, 1)}
      <g data-plate={role} style={plateScaleStyle(part, role)}>
      {#if rendered}
        <image data-rendered-look={role} href={rendered.url} x={rendered.x} y={rendered.y} width={rendered.side} height={rendered.side}
          opacity={numberOr(part?.opacity, 1)} preserveAspectRatio="none" />
      {:else}
      {#if shadow}
        {#if shadow.blur > 0}
          <filter id={maskIdFor(`${mask}Shadow`)} x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation={(shadow.blur / 2).toFixed(2)} /></filter>
        {/if}
        <g data-plate-shadow={role} transform={`translate(0 ${shadow.dy.toFixed(2)})`} filter={shadow.blur > 0 ? `url(#${maskIdFor(`${mask}Shadow`)})` : undefined} opacity={op}>
          {#if shape.kind === 'circle'}
            <circle cx={shape.cx} cy={shape.cy} r={shape.r} fill={shadow.colour} />
          {:else}
            <path d={shape.d} fill={shadow.colour} fill-rule="evenodd" transform={shape.transform} />
          {/if}
        </g>
      {/if}
      <SliderShapeFill
        background={part?._children?.Background ?? null}
        bounds={shape.bounds ?? circleBounds(circularCenter.x, circularCenter.y, r)}
        shape={shape}
        maskId={maskIdFor(mask)}
        svgWidth={width}
        svgHeight={height}
        opacity={op}
        style={pointerStyleFor(role, '', { motion: false })}
      />
      {#if partBorderWidth(part, borderFallback) > 0}
        {#if shape.kind === 'circle'}
          <circle cx={shape.cx} cy={shape.cy} r={shape.r} fill="none" stroke={partBorderColour(part, '#333333')} stroke-width={partBorderWidth(part, borderFallback)} opacity={op} />
        {:else}
          <path d={shape.d} fill="none" stroke={partBorderColour(part, '#333333')} stroke-width={partBorderWidth(part, borderFallback)} opacity={op} transform={shape.transform} vector-effect={shape.transform ? 'non-scaling-stroke' : undefined} />
        {/if}
      {/if}
      {#each plateGrooves(part, r) as groove, i (i)}
        <line data-plate-groove={role} x1={groove.x1} y1={groove.y1} x2={groove.x2} y2={groove.y2}
          stroke={argbToCss(part?.grooveColour, '#253136')} stroke-width={Math.max(0.25, numberOr(part?.grooveWidth, 0.85))} opacity={op} />
      {/each}
      {/if}
      </g>
    {/snippet}

    {#snippet scaleNumber(i, a, fill, opacity, style)}
      <text data-scale-number data-word-piece={style ? '' : undefined}
        x={circularCenter.x + Math.cos(a) * circularMetrics.radius * scaleNumberReach}
        y={circularCenter.y + Math.sin(a) * circularMetrics.radius * scaleNumberReach}
        text-anchor="middle" dominant-baseline="central"
        font-size={scaleNumberSize}
        font-family={tickNumberPart?._children?.Text?._children?.Font?.family ?? 'Arial'}
        font-weight={numberOr(tickNumberPart?._children?.Text?._children?.Font?.weightValue, 400)}
        fill={fill}
        opacity={opacity}
        style={style}>{scaleNumberText(i)}</text>
    {/snippet}

    {#snippet tickMark(kind, line, colour, strokeWidth, length, opacity, label, fx = null)}
      {#if fx}
        <!-- In a text effect (utils/anatomyWords.js): the part's opacity on a group, so the effect's
             fades run to full and land on it; the mark paints with currentColor, so the effect's
             colour reaches it; clipped to a box about itself while a roll or a push moves it. -->
        <g opacity={opacity} clip-path={fx.clip ? `url(#${fx.clip.id})` : undefined}>
          <g data-word-piece style={`color:${colour};${fx.style}`}>
            {@render tickShape(kind, line, 'currentColor', strokeWidth, length, 1, label)}
          </g>
        </g>
      {:else}
        {@render tickShape(kind, line, colour, strokeWidth, length, opacity, label)}
      {/if}
    {/snippet}

    {#snippet tickShape(kind, line, colour, strokeWidth, length, opacity, label)}
      {#if kind === 'dot'}
        <circle data-tick cx={(line.x1 + line.x2) / 2} cy={(line.y1 + line.y2) / 2} r={Math.max(1.5, length * 0.45)} fill={colour} opacity={opacity} />
      {:else if kind === 'numeral'}
        <text data-tick x={line.x2 + (line.x2 - line.x1) * 0.6} y={line.y2 + (line.y2 - line.y1) * 0.6} text-anchor="middle" dominant-baseline="central"
          font-size={Math.max(6, length * 1.4)} font-weight="700" fill={colour} opacity={opacity}>{label}</text>
      {:else if kind === 'engraved'}
        <line x1={line.x1 + 0.6} y1={line.y1 + 0.8} x2={line.x2 + 0.6} y2={line.y2 + 0.8} stroke="#FFFFFF" stroke-width={strokeWidth} stroke-linecap="round" opacity={opacity * 0.35} />
        <line data-tick x1={line.x1} y1={line.y1} x2={line.x2} y2={line.y2} stroke={colour} stroke-width={strokeWidth} stroke-linecap="round" opacity={opacity} />
      {:else}
        <line data-tick x1={line.x1} y1={line.y1} x2={line.x2} y2={line.y2} stroke={colour} stroke-width={strokeWidth} opacity={opacity} />
      {/if}
    {/snippet}

    {#if geometry === 'linear'}
      <defs>
        <!-- The cylinder sheen across a fader cap: light along the near edge, shade along the
             far one, so a flat rectangle reads as a turned or milled block. -->
        <linearGradient id={capSheenId} x1="0" y1="0" x2={orientation === 'vertical' ? 1 : 0} y2={orientation === 'vertical' ? 0 : 1}>
          <stop offset="0" stop-color="#FFFFFF" stop-opacity="0.38" />
          <stop offset="0.45" stop-color="#FFFFFF" stop-opacity="0" />
          <stop offset="0.6" stop-color="#000000" stop-opacity="0" />
          <stop offset="1" stop-color="#000000" stop-opacity="0.4" />
        </linearGradient>
        <radialGradient id={capDomeId} cx="35%" cy="30%" r="70%">
          <stop offset="0" stop-color="#FFFFFF" stop-opacity="0.75" />
          <stop offset="0.5" stop-color="#FFFFFF" stop-opacity="0" />
          <stop offset="1" stop-color="#000000" stop-opacity="0.35" />
        </radialGradient>
        <filter id={capGlowId} x="-100%" y="-100%" width="300%" height="300%">
          <feGaussianBlur stdDeviation="4" />
        </filter>
        <filter id={fillGlowId} x="-20%" y="-300%" width="140%" height="700%">
          <feGaussianBlur stdDeviation="3" />
        </filter>
        <filter id={capShadowId} x="-60%" y="-60%" width="220%" height="220%">
          <feDropShadow dx="1" dy="2" stdDeviation="2" flood-color="#000000" flood-opacity="0.55" />
        </filter>
      </defs>
    {/if}

    <!-- One cap, whatever its kind and whichever handle it is: the part says how it is drawn. -->
    <!-- A fader cap, in a group that lifts it only when it is lifted (capLiftStyle): every other
         cap is drawn straight into the SVG, as it always was, which what finds a cap relies on. -->
    {#snippet linearCap(part, point, name)}
      {@const lift = capLiftStyle(part, name, point)}
      {#if lift}
        <g style={lift}>{@render capBody(part, point, name)}</g>
      {:else}
        {@render capBody(part, point, name)}
      {/if}
    {/snippet}

    {#snippet capBody(part, point, name)}
      {@const g = capGeometry(part, point)}
      {@const fill = argbToCss(part?._children?.Background?._children?.Fill?.colour, '#FFFFFF')}
      {@const border = partBorderColour(part, '#333333')}
      {@const borderWidth = partBorderWidth(part, 1)}
      {@const op = numberOr(part?.opacity, 1)}
      {@const groove = argbToCss(part?.grooveColour, border)}
      {@const plate = argbToCss(part?.plateColour, 'rgba(255,255,255,0.22)')}
      {@const styled = pointerStyleFor(name)}
      {@const styledFill = pointerStyleFor(name, 'fill')}
      <!-- data-pointer: which handle this is (start / current / end), on the element that outlines it. -->
      {@const handle = name.replace(/^pointer/, '').toLowerCase()}
      {@const rendered = g.kind === 'ring' || g.kind === 'line' ? null : renderedCap(part, point, g)}
      {#if rendered}
        <image data-rendered-look={name} href={rendered.url} x={rendered.x} y={rendered.y} width={rendered.w} height={rendered.h} opacity={op} preserveAspectRatio="none" style={styled} />
        {#if g.r !== undefined}
          <circle data-pointer={handle} cx={point.x} cy={point.y} r={g.r} fill="none" stroke="none" />
        {:else}
          <rect data-pointer={handle} x={g.x} y={g.y} width={g.w} height={g.h} rx={g.rx} fill="none" stroke="none" />
          <!-- The cap's line, where the value is, unless its top is ridged. -->
          {#if !rendered.ridged}
            <line x1={g.groove.x1} y1={g.groove.y1} x2={g.groove.x2} y2={g.groove.y2} stroke={groove} stroke-width={Math.max(1, g.kind === 'block' ? 2 : g.stroke)} stroke-linecap="round" opacity={op * (g.kind === 'block' ? 1 : 0.85)} style={styled} />
          {/if}
        {/if}
      {:else}
      {#if part?.glow === true}
        {#if g.r !== undefined}
          <circle cx={point.x} cy={point.y} r={g.r * 1.5} fill={fill} opacity={0.5 * op} filter={`url(#${capGlowId})`} style={styledFill} />
        {:else if g.w !== undefined}
          <rect x={g.x - 4} y={g.y - 4} width={g.w + 8} height={g.h + 8} rx={g.rx + 4} fill={fill} opacity={0.45 * op} filter={`url(#${capGlowId})`} style={styledFill} />
        {/if}
      {/if}
      {#if g.kind === 'ring'}
        <SliderShapeFill
          background={part?._children?.Background ?? null}
          bounds={circleBounds(point.x, point.y, g.r, g.stroke)}
          shape={{ kind: 'circle-stroke', cx: point.x, cy: point.y, r: g.r, strokeWidth: g.stroke }}
          maskId={maskIdFor(`${name}Ring`)}
          svgWidth={width}
          svgHeight={height}
          opacity={op}
          style={styled}
        />
        <circle data-pointer={handle} cx={point.x} cy={point.y} r={g.r + g.stroke / 2} fill="none" stroke="none" pointer-events="none" />
      {:else if g.kind === 'line'}
        <line data-pointer={handle} x1={g.x1} y1={g.y1} x2={g.x2} y2={g.y2} stroke={fill} stroke-width={g.stroke} stroke-linecap="round" opacity={op} style={pointerStyleFor(name, 'stroke')} />
      {:else if g.r !== undefined}
        {#if g.kind === 'glass'}
          <circle cx={point.x} cy={point.y} r={g.r * 1.5} fill={fill} opacity={0.18 * op} style={styledFill} />
        {/if}
        {#if part?.shadow === true}
          <circle cx={point.x} cy={point.y} r={g.r} fill="#000000" opacity={0.001} filter={`url(#${capShadowId})`} style={styled} />
        {/if}
        <SliderShapeFill
          background={part?._children?.Background ?? null}
          bounds={circleBounds(point.x, point.y, g.r)}
          shape={{ kind: 'circle', cx: point.x, cy: point.y, r: g.r }}
          maskId={maskIdFor(name)}
          svgWidth={width}
          svgHeight={height}
          opacity={op}
          style={styled}
        />
        {#if g.kind === 'lens' || part?.sheen === true}
          <circle cx={point.x} cy={point.y} r={g.r} fill={`url(#${capDomeId})`} opacity={op} style={styled} />
        {/if}
        <circle data-pointer={handle} cx={point.x} cy={point.y} r={g.r} fill="none" stroke={border} stroke-width={borderWidth} opacity={op} style={styled} />
        {#if g.kind === 'lens'}
          <!-- Lit from inside: a small source in the groove colour (the set's light), blurred, and its sharp core. -->
          <circle cx={point.x} cy={point.y} r={g.r * 0.6} fill={groove} opacity={0.9 * op} filter={`url(#${capGlowId})`} style={styled} />
          <circle cx={point.x} cy={point.y} r={g.r * 0.42} fill={groove} opacity={op} style={styled} />
          <circle cx={point.x} cy={point.y} r={g.r * 0.16} fill="#FFFFFF" opacity={0.9 * op} style={styled} />
        {/if}
      {:else}
        {#if part?.shadow === true}
          <rect x={g.x} y={g.y} width={g.w} height={g.h} rx={g.rx} fill="#000000" opacity={0.001} filter={`url(#${capShadowId})`} style={styled} />
        {/if}
        <SliderShapeFill
          background={part?._children?.Background ?? null}
          bounds={{ x: g.x, y: g.y, width: g.w, height: g.h }}
          shape={{ kind: 'rect', x: g.x, y: g.y, width: g.w, height: g.h, rx: g.rx }}
          maskId={maskIdFor(`${name}Bar`)}
          svgWidth={width}
          svgHeight={height}
          opacity={op}
          style={styled}
        />
        {#if g.kind !== 'bar' || part?.sheen === true}
          <rect x={g.x} y={g.y} width={g.w} height={g.h} rx={g.rx} fill={`url(#${capSheenId})`} opacity={op} style={styled} />
        {/if}
        {#if g.kind === 'block'}
          <rect x={g.plate.x} y={g.plate.y} width={g.plate.w} height={g.plate.h} rx={g.plate.rx} fill={plate} opacity={op} style={styled} />
          <rect x={g.plate.x} y={g.plate.y} width={g.plate.w} height={g.plate.h} rx={g.plate.rx} fill={`url(#${capSheenId})`} opacity={0.6 * op} style={styled} />
        {/if}
        <rect data-pointer={handle} x={g.x} y={g.y} width={g.w} height={g.h} rx={g.rx} fill="none" stroke={border} stroke-width={borderWidth} opacity={op} style={styled} />
        <line x1={g.groove.x1} y1={g.groove.y1} x2={g.groove.x2} y2={g.groove.y2} stroke={groove} stroke-width={Math.max(1, g.kind === 'block' ? 2 : g.stroke)} stroke-linecap="round" opacity={op * (g.kind === 'block' ? 1 : 0.85)} style={styled} />
      {/if}
      {/if}
    {/snippet}
    {#if geometry === 'linear'}
      {@const trackBase = trackShape(lineFrame.x1, lineFrame.y1, lineFrame.x2, lineFrame.y2, trackThickness)}
      {@const trackEdgeWidth = partBorderWidth(trackBasePart, 0)}
      {#if trackEdgeWidth > 0}
        <!-- The track's edge: the masked fill cannot stroke, so the border is a stroke beneath it. -->
        {#if trackBase.kind === 'line'}
          <line x1={trackBase.x1} y1={trackBase.y1} x2={trackBase.x2} y2={trackBase.y2} stroke={partBorderColour(trackBasePart, '#000000')} stroke-width={trackThickness + trackEdgeWidth * 2} stroke-linecap="round" opacity={numberOr(trackBasePart?.opacity, 1)} />
        {:else}
          <rect x={trackBase.x - trackEdgeWidth} y={trackBase.y - trackEdgeWidth} width={trackBase.width + trackEdgeWidth * 2} height={trackBase.height + trackEdgeWidth * 2} rx={trackBase.rx + trackEdgeWidth} fill={partBorderColour(trackBasePart, '#000000')} opacity={numberOr(trackBasePart?.opacity, 1)} />
        {/if}
      {/if}
      <SliderShapeFill
        background={trackBasePart?._children?.Background ?? null}
        bounds={lineBounds(lineFrame.x1, lineFrame.y1, lineFrame.x2, lineFrame.y2, trackThickness)}
        shape={trackBase}
        maskId={maskIdFor('bodyTrackBase')}
        svgWidth={width}
        svgHeight={height}
        opacity={numberOr(trackBasePart?.opacity, 1)}
        style={pointerStyleFor('bodyTrackBase')}
      />
      {#if trackSlot}
        <!-- The slot's inner shadow: the upper (or left) half of the track in shade, inset so it
             stays inside a pill's rounded ends. -->
        {@const vertical = orientation === 'vertical'}
        {@const q = trackThickness / 4}
        {@const along = trackRadius === null ? q : 0}
        <line
          x1={vertical ? lineFrame.x1 - q : Math.min(lineFrame.x1, lineFrame.x2) + along}
          y1={vertical ? Math.min(lineFrame.y1, lineFrame.y2) + along : lineFrame.y1 - q}
          x2={vertical ? lineFrame.x1 - q : Math.max(lineFrame.x1, lineFrame.x2) - along}
          y2={vertical ? Math.max(lineFrame.y1, lineFrame.y2) - along : lineFrame.y1 - q}
          stroke="#000000" stroke-width={trackThickness / 2} stroke-linecap={trackRadius === null ? 'round' : 'butt'} opacity={0.42 * numberOr(trackBasePart?.opacity, 1)} />
      {/if}
      {#if showCenterMarker}
        {@const centerLine = centerMarkerLine()}
        <line
          x1={centerLine?.x1}
          y1={centerLine?.y1}
          x2={centerLine?.x2}
          y2={centerLine?.y2}
          stroke={argbToCss(centerMarkerPart?._children?.Background?._children?.Fill?.colour, '#FFFFFF')}
          stroke-width={centerMarkerWidth}
          stroke-linecap="round"
          opacity={numberOr(centerMarkerPart?.opacity, 0.6)}
        />
      {/if}
      {#if valueMode === 'single'}
        {@const fillStartPoint = resolveLinearPointerPoint(behavior, width, height, selectionStart, trackThickness, pointerCurrentSize)}
        {@const currentPoint = linearPointerPoint('current')}
        {#if fillGlow}
          <line x1={fillStartPoint.x} y1={fillStartPoint.y} x2={currentPoint.x} y2={currentPoint.y} stroke={argbToCss(trackFillPart?._children?.Background?._children?.Fill?.colour, '#FFFFFF')} stroke-width={fillThickness * 1.8} stroke-linecap="round" opacity={0.55 * numberOr(trackFillPart?.opacity, 1)} filter={`url(#${fillGlowId})`} />
        {/if}
        <SliderShapeFill
          background={trackFillPart?._children?.Background ?? null}
          bounds={lineBounds(fillStartPoint.x, fillStartPoint.y, currentPoint.x, currentPoint.y, fillThickness)}
          shape={trackRadius === null ? {
            kind: 'line',
            x1: fillStartPoint.x,
            y1: fillStartPoint.y,
            x2: currentPoint.x,
            y2: currentPoint.y,
            strokeWidth: fillThickness,
            lineCap: 'round',
          } : trackShape(fillStartPoint.x, fillStartPoint.y, currentPoint.x, currentPoint.y, fillThickness)}
          maskId={maskIdFor('bodyTrackFill')}
          svgWidth={width}
          svgHeight={height}
          opacity={numberOr(trackFillPart?.opacity, 1)}
          style={pointerStyleFor('bodyTrackFill')}
        />
      {:else}
        {@const startPoint = linearPointerPoint('start')}
        {@const endPoint = linearPointerPoint('end')}
        <SliderShapeFill
          background={selectedRangePart?._children?.Background ?? null}
          bounds={lineBounds(startPoint.x, startPoint.y, endPoint.x, endPoint.y, trackThickness)}
          shape={{
            kind: 'line',
            x1: startPoint.x,
            y1: startPoint.y,
            x2: endPoint.x,
            y2: endPoint.y,
            strokeWidth: trackThickness,
            lineCap: 'round',
          }}
          maskId={maskIdFor('bodySelectedRange')}
          svgWidth={width}
          svgHeight={height}
          opacity={numberOr(selectedRangePart?.opacity, 1)}
          style={pointerStyleFor('bodySelectedRange')}
        />
      {/if}

      {#if showTicks}
        {#each minorStopsShown as stop, i (stop.key)}
          {@const tickLine = linearTickLine(stop.normalized, minorTickLength)}
          {@const highlighted = highlightStop(stop.normalized, valueMode, selectionStart, normalizedValues.current, selectionEnd)}
          {@render tickMark(minorTickKind, tickLine, argbToCss((highlighted && tickMinorPart?.activeColour) || tickMinorPart?._children?.Background?._children?.Fill?.colour, highlighted ? '#BFE0FF' : '#B0B0B0'), minorTickStrokeWidth, minorTickLength, highlighted ? 0.9 : numberOr(tickMinorPart?.opacity, 0.55), tickNumeral(stop), minorFx?.[i])}
        {/each}
        {#each majorStopsShown as stop, i (stop.key)}
          {@const tickLine = linearTickLine(stop.normalized, majorTickLength)}
          {@const highlighted = highlightStop(stop.normalized, valueMode, selectionStart, normalizedValues.current, selectionEnd)}
          {@render tickMark(majorTickKind, tickLine, argbToCss((highlighted && tickMajorPart?.activeColour) || tickMajorPart?._children?.Background?._children?.Fill?.colour, highlighted ? '#FFFFFF' : '#D0D0D0'), tickStrokeWidth, majorTickLength, highlighted ? 1 : numberOr(tickMajorPart?.opacity, 0.95), tickNumeral(stop), majorFx?.[i])}
        {/each}
      {/if}

      {#if valueMode !== 'single'}
        {@render linearCap(pointerStartPart, linearPointerPoint('start'), 'pointerStart')}
      {/if}

      {#if valueMode === 'single' || valueMode === 'band'}
        {@render linearCap(pointerCurrentPart, linearPointerPoint('current'), 'pointerCurrent')}
      {/if}

      {#if valueMode !== 'single'}
        {@render linearCap(pointerEndPart, linearPointerPoint('end'), 'pointerEnd')}
      {/if}
    {:else}
      {#if bodyHousingRadius > 0}
        {@render bodyPlate(bodyHousingPart, bodyHousingRadius, 'bodyHousing', 0)}
      {/if}
      {#if bodySkirtRadius > 0}
        {@render bodyPlate(bodySkirtPart, bodySkirtRadius, 'bodySkirt', 0)}
      {/if}
      <!-- A hidden track is not drawn (it was drawn whatever its `visible` said); its thickness still
           sets where the ticks start. -->
      {#if trackBasePart?.visible === false}
        <!-- hidden -->
      {:else if numberOr(behavior?.sweepAngle, 270) >= 359.5}
        <SliderShapeFill
          background={trackBasePart?._children?.Background ?? null}
          bounds={circleBounds(circularMetrics.centerX, circularMetrics.centerY, circularMetrics.radius, trackThickness)}
          shape={{
            kind: 'circle-stroke',
            cx: circularMetrics.centerX,
            cy: circularMetrics.centerY,
            r: circularMetrics.radius,
            strokeWidth: trackThickness,
          }}
          maskId={maskIdFor('bodyTrackBaseCircle')}
          svgWidth={width}
          svgHeight={height}
          opacity={numberOr(trackBasePart?.opacity, 1)}
          style={pointerStyleFor('bodyTrackBase')}
        />
      {:else}
        <SliderShapeFill
          background={trackBasePart?._children?.Background ?? null}
          bounds={arcBounds(circularCenter, circularMetrics.radius, trackThickness)}
          shape={{
            kind: 'path',
            d: trackPath,
            strokeWidth: trackThickness,
            lineCap: 'round',
          }}
          maskId={maskIdFor('bodyTrackBaseArc')}
          svgWidth={width}
          svgHeight={height}
          opacity={numberOr(trackBasePart?.opacity, 1)}
          style={pointerStyleFor('bodyTrackBase')}
        />
      {/if}
      {#if showCenterMarker}
        {@const centerLine = centerMarkerLine()}
        <line
          x1={centerLine?.x1}
          y1={centerLine?.y1}
          x2={centerLine?.x2}
          y2={centerLine?.y2}
          stroke={argbToCss(centerMarkerPart?._children?.Background?._children?.Fill?.colour, '#FFFFFF')}
          stroke-width={centerMarkerWidth}
          stroke-linecap="round"
          opacity={numberOr(centerMarkerPart?.opacity, 0.6)}
        />
      {/if}

      {#if fillPath && (valueMode === 'single' ? trackFillPart : selectedRangePart)?.visible !== false}
        <SliderShapeFill
          background={(valueMode === 'single' ? trackFillPart : selectedRangePart)?._children?.Background ?? null}
          bounds={arcBounds(circularCenter, circularMetrics.radius, trackThickness)}
          shape={{
            kind: 'path',
            d: fillPath,
            strokeWidth: trackThickness,
            lineCap: 'round',
          }}
          maskId={maskIdFor(valueMode === 'single' ? 'bodyTrackFillArc' : 'bodySelectedRangeArc')}
          svgWidth={width}
          svgHeight={height}
          opacity={numberOr(valueMode === 'single' ? trackFillPart?.opacity : selectedRangePart?.opacity, 1)}
          style={pointerStyleFor(valueMode === 'single' ? 'bodyTrackFill' : 'bodySelectedRange')}
        />
      {/if}

      {#if showTicks}
        {#each minorStopsShown as stop, i (stop.key)}
          {@const tickLine = circularTickLine(sliderNormalizedToAngle(behavior, stop.normalized), minorTickLength)}
          {@const highlighted = highlightStop(stop.normalized, valueMode, selectionStart, normalizedValues.current, selectionEnd)}
          {@render tickMark(minorTickKind, tickLine, argbToCss((highlighted && tickMinorPart?.activeColour) || tickMinorPart?._children?.Background?._children?.Fill?.colour, highlighted ? '#BFE0FF' : '#B0B0B0'), minorTickStrokeWidth, minorTickLength, highlighted ? 0.9 : numberOr(tickMinorPart?.opacity, 0.55), tickNumeral(stop), minorFx?.[i])}
        {/each}
        {#each majorStopsShown as stop, i (stop.key)}
          {@const tickLine = circularTickLine(sliderNormalizedToAngle(behavior, stop.normalized), majorTickLength)}
          {@const highlighted = highlightStop(stop.normalized, valueMode, selectionStart, normalizedValues.current, selectionEnd)}
          {@render tickMark(majorTickKind, tickLine, argbToCss((highlighted && tickMajorPart?.activeColour) || tickMajorPart?._children?.Background?._children?.Fill?.colour, highlighted ? '#FFFFFF' : '#D0D0D0'), tickStrokeWidth, majorTickLength, highlighted ? 1 : numberOr(tickMajorPart?.opacity, 0.95), tickNumeral(stop), majorFx?.[i])}
        {/each}
      {/if}

      {#if showTicks}
        {#each secondScale as tick, i (i)}
          {@render tickMark(tick.major ? majorTickKind : minorTickKind, tick.line,
            argbToCss((tick.major ? tickMajorPart : tickMinorPart)?._children?.Background?._children?.Fill?.colour, tick.major ? '#D0D0D0' : '#B0B0B0'),
            tick.major ? tickStrokeWidth : minorTickStrokeWidth, tick.major ? majorTickLength : minorTickLength,
            numberOr((tick.major ? tickMajorPart : tickMinorPart)?.opacity, tick.major ? 0.95 : 0.55), '',
            tick.major ? majorFx?.[majorStopsShown.length + tick.rank] : minorFx?.[minorStopsShown.length + tick.rank])}
        {/each}
      {/if}

      {#if scaleNumberCount >= 2}
        {#each Array.from({ length: scaleNumberCount }) as _, i (i)}
          {@const a = (sliderNormalizedToAngle(behavior, i / (scaleNumberCount - 1)) * Math.PI) / 180}
          {@const fill = argbToCss(tickNumberPart?._children?.Text?._children?.Fill?.colour, '#D0D0D0')}
          {@const fx = numbersFx?.[i]}
          {#if fx}
            <!-- In a text effect, as a tick is (tickMark, above). -->
            <g opacity={numberOr(tickNumberPart?.opacity, 1)} clip-path={fx.clip ? `url(#${fx.clip.id})` : undefined}>
              {@render scaleNumber(i, a, 'currentColor', undefined, `color:${fill};${fx.style}`)}
            </g>
          {:else}
            {@render scaleNumber(i, a, fill, numberOr(tickNumberPart?.opacity, 1), undefined)}
          {/if}
        {/each}
      {/if}

      {#if bodyCapRadius > 0}
        {@render bodyPlate(bodyCapPart, bodyCapRadius, 'bodyCapCircle', 1, 'bodyCap')}
      {/if}
      {#if bodyInsertRadius > 0}
        {@render bodyPlate(bodyInsertPart, bodyInsertRadius, 'bodyInsert', 1)}
      {/if}

      {#if valueMode !== 'single'}
        {@const startPoint = circularPointerPoint('start')}
        <SliderShapeFill
          background={pointerStartPart?._children?.Background ?? null}
          bounds={circleBounds(startPoint.x, startPoint.y, pointerStartSize / 2)}
          shape={{ kind: 'circle', cx: startPoint.x, cy: startPoint.y, r: pointerStartSize / 2 }}
          maskId={maskIdFor('pointerStartCircle')}
          svgWidth={width}
          svgHeight={height}
          opacity={numberOr(pointerStartPart?.opacity, 1)}
          style={pointerStyleFor('pointerStart')}
        />
        <!-- data-pointer: the handle it is, as a linear cap's outline says it. -->
        <circle data-pointer="start"
          cx={startPoint.x}
          cy={startPoint.y}
          r={pointerStartSize / 2}
          fill="none"
          stroke={partBorderColour(pointerStartPart, '#000000')}
          stroke-width={partBorderWidth(pointerStartPart, 1)}
          opacity={numberOr(pointerStartPart?.opacity, 1)}
          style={pointerStyleFor('pointerStart')}
        />
      {/if}

      {#if (valueMode === 'single' || valueMode === 'band') && pointerKind !== 'dot' && pointerCurrentPart?.visible !== false}
        {@const radial = radialPointerShape(pointerKind)}
        {#if radial.dot}
          <circle data-pointer="current"
            cx={radial.dot.cx}
            cy={radial.dot.cy}
            r={radial.dot.r}
            fill={argbToCss(pointerCurrentPart?._children?.Background?._children?.Fill?.colour, '#FFFFFF')}
            opacity={numberOr(pointerCurrentPart?.opacity, 1)}
            style={pointerStyleFor('pointerCurrent', 'fill')}
          />
        {:else if radial.bar}
          {#if radial.bar.edge}
            <polygon points={radial.bar.edge} fill="none" stroke={partBorderColour(pointerCurrentPart, '#202020')} stroke-width={radial.bar.edgeWidth} stroke-linejoin="miter" opacity={numberOr(pointerCurrentPart?.opacity, 1)} />
          {/if}
          {#if radial.bar.shaded}
            <SliderShapeFill
              background={pointerCurrentPart?._children?.Background ?? null}
              bounds={radial.bar.bounds}
              shape={{ kind: 'filled-path', d: radial.bar.d }}
              maskId={maskIdFor('pointerBar')}
              svgWidth={width}
              svgHeight={height}
              opacity={numberOr(pointerCurrentPart?.opacity, 1)}
              style={pointerStyleFor('pointerCurrent')}
            />
          {/if}
          <polygon data-pointer="current"
            points={radial.bar.points}
            fill={radial.bar.shaded ? 'transparent' : argbToCss(pointerCurrentPart?._children?.Background?._children?.Fill?.colour, '#FFFFFF')}
            opacity={numberOr(pointerCurrentPart?.opacity, 1)}
            style={pointerStyleFor('pointerCurrent', 'fill')}
          />
        {:else if radial.line}
          <line data-pointer="current"
            x1={radial.line.x1}
            y1={radial.line.y1}
            x2={radial.line.x2}
            y2={radial.line.y2}
            stroke={argbToCss(pointerCurrentPart?._children?.Background?._children?.Fill?.colour, '#FFFFFF')}
            stroke-width={radial.line.width}
            stroke-linecap="round"
            opacity={numberOr(pointerCurrentPart?.opacity, 1)}
            style={pointerStyleFor('pointerCurrent', 'stroke')}
          />
        {:else}
          <polygon data-pointer="current"
            points={radial.polygon.points}
            fill={argbToCss(pointerCurrentPart?._children?.Background?._children?.Fill?.colour, '#1C1A17')}
            stroke={argbToCss(pointerCurrentPart?._children?.Background?._children?.Fill?.colour, '#1C1A17')}
            stroke-width={radial.polygon.stroke}
            stroke-linejoin="round"
            opacity={numberOr(pointerCurrentPart?.opacity, 1)}
            style={pointerStyleFor('pointerCurrent', 'both')}
          />
        {/if}
        {#if pointerMark}
          <polygon data-pointer-mark points={pointerMark.points} fill={pointerMark.colour} opacity={numberOr(pointerCurrentPart?.opacity, 1)} style={pointerStyleFor('pointerCurrent', 'fill')} />
        {/if}
      {:else if (valueMode === 'single' || valueMode === 'band') && pointerKind === 'dot'}
        {@const currentCircularPoint = circularPointerPoint('current')}
        <SliderShapeFill
          background={pointerCurrentPart?._children?.Background ?? null}
          bounds={circleBounds(currentCircularPoint.x, currentCircularPoint.y, pointerCurrentSize / 2)}
          shape={{ kind: 'circle', cx: currentCircularPoint.x, cy: currentCircularPoint.y, r: pointerCurrentSize / 2 }}
          maskId={maskIdFor('pointerCurrentCircle')}
          svgWidth={width}
          svgHeight={height}
          opacity={numberOr(pointerCurrentPart?.opacity, 1)}
          style={pointerStyleFor('pointerCurrent')}
        />
        <circle data-pointer="current"
          cx={currentCircularPoint.x}
          cy={currentCircularPoint.y}
          r={pointerCurrentSize / 2}
          fill="none"
          stroke={partBorderColour(pointerCurrentPart, '#333333')}
          stroke-width={partBorderWidth(pointerCurrentPart, 1)}
          opacity={numberOr(pointerCurrentPart?.opacity, 1)}
          style={pointerStyleFor('pointerCurrent')}
        />
      {/if}

      {#if valueMode !== 'single'}
        {@const endPoint = circularPointerPoint('end')}
        <SliderShapeFill
          background={pointerEndPart?._children?.Background ?? null}
          bounds={circleBounds(endPoint.x, endPoint.y, pointerEndSize / 2)}
          shape={{ kind: 'circle', cx: endPoint.x, cy: endPoint.y, r: pointerEndSize / 2 }}
          maskId={maskIdFor('pointerEndCircle')}
          svgWidth={width}
          svgHeight={height}
          opacity={numberOr(pointerEndPart?.opacity, 1)}
          style={pointerStyleFor('pointerEnd')}
        />
        <!-- data-pointer: the handle it is, as a linear cap's outline says it. -->
        <circle data-pointer="end"
          cx={endPoint.x}
          cy={endPoint.y}
          r={pointerEndSize / 2}
          fill="none"
          stroke={partBorderColour(pointerEndPart, '#202020')}
          stroke-width={partBorderWidth(pointerEndPart, 1)}
          opacity={numberOr(pointerEndPart?.opacity, 1)}
          style={pointerStyleFor('pointerEnd')}
        />
      {/if}
    {/if}
  </svg>

  {#snippet handleLabel(partName, part, tip, text)}
    {@const words = labelWords(partName, text)}
    <!-- A handle label rides its pointer's tip, or sits in the cap (`anchor: centre`): the value in
         the middle of the knob while it is pressed, a stepped knob's choice. -->
    {@const anchor = String(part?.anchor ?? '') === 'centre' && geometry === 'circular' ? circularCenter : tip}
    {#if words}
      <!-- In a text effect: cut as a Label's words are, and clipped to itself for a roll or a push. -->
      <div class="slider-label" data-label-words style={`${labelStyle(part, anchor, partName)}${words.clips ? ';overflow:hidden' : ''}`}>{#each words.pieces as piece, i (i)}<span style={piece.style}>{piece.text}</span>{/each}</div>
    {:else}
      <div class="slider-label" style={labelStyle(part, anchor, partName)}>
        {text}
      </div>
    {/if}
  {/snippet}

  {#each emittedWords as word (word.id)}
    <div class="slider-label emit-word" data-emitted-word style={word.style}>{word.text}</div>
  {/each}

  {#if showHandleLabels && valueMode !== 'single'}
    {@render handleLabel('labelStart', labelParts.start, labelAnchors.start, labelContent(labelParts.start, formatSliderNumericValue(behavior, rawValues.start)))}
    {#if valueMode === 'band'}
      {@render handleLabel('labelCurrent', labelParts.current, labelAnchors.current, labelContent(labelParts.current, formatSliderNumericValue(behavior, rawValues.current)))}
    {/if}
    {@render handleLabel('labelEnd', labelParts.end, labelAnchors.end, labelContent(labelParts.end, formatSliderNumericValue(behavior, rawValues.end)))}
  {:else if showHandleLabels}
    {@render handleLabel('labelCurrent', labelParts.current, labelAnchors.current, labelContent(labelParts.current, formatSliderNumericValue(behavior, rawValues.current)))}
  {/if}

  {#if debug}
    <div class="slider-debug-chip">{geometry} / {valueMode} / {activeHandleLabel}</div>
  {/if}
</div>

<style>
  .slider-family-renderer {
    position: absolute;
    inset: 0;
    pointer-events: none;
    z-index: 2;
  }

  .slider-svg {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    overflow: visible;
  }
  .slider-svg.clipped { overflow: hidden; }

  .slider-label {
    position: absolute;
    transform: translate(-50%, -50%);
    white-space: nowrap;
    line-height: 1;
    letter-spacing: 0.08px;
    pointer-events: none;
    text-shadow: 0 1px 0 rgba(0, 0, 0, 0.25);
  }

  /* A word an emit animation threw: out from where it was thrown by --ce-emit-x/-y, growing a
     little, and fading after it has been read. Two animations, each from/to: a percentage stop in
     a component's keyframes puts its class on every element it draws (Svelte 5). */
  .emit-word {
    animation-name: ce-emit-word-move, ce-emit-word-fade;
    animation-fill-mode: both;
    font-weight: 700;
  }

  @keyframes ce-emit-word-move {
    from { translate: 0 0; scale: 0.85; }
    to { translate: var(--ce-emit-x, 0px) var(--ce-emit-y, -24px); scale: 1.12; }
  }

  @keyframes ce-emit-word-fade {
    from { opacity: 1; }
    to { opacity: 0; }
  }

  .slider-debug-chip {
    position: absolute;
    right: 4px;
    bottom: 4px;
    padding: 3px 6px;
    border-radius: 999px;
    background: rgba(9, 71, 113, 0.92);
    color: #FFF;
    font-size: 9px;
    line-height: 1;
    text-transform: uppercase;
    pointer-events: none;
  }
</style>
