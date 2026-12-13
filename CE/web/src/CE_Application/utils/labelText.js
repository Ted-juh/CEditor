// labelText.js — the words a Label that shows something of another control reads
// (utils/labelShows.js says what it can show and of which control).
//
// Worked out from the control's live value where something runs (Preview, the player and the
// plug-in: PanelPreviewSurface's applyLabelShowsSource), and from the control as it is authored on
// the editor's canvas. It reads the interaction runtime for a control's printed value, which is why
// it is apart from labelShows.js: the model must stay loadable without the runtime.

import { formatSliderNumericValue, getSliderResolvedValues, isSliderBehavior } from './sliderBehavior.js';
import { resolveInteractionContext } from './interactionRuntime.js';
import { controlsById, labelShows, labelSourceId } from './labelShows.js';
import { wheelMotionOf, readoutText as wheelReadoutText } from './wheelMotion.js';
import { crossfaderMotionOf } from './crossfaderMotion.js';
import { crossfaderGains } from './crossfaderLayout.js';

const num = (value, fallback = 0) => {
  const n = Number(value);
  return Number.isFinite(n) ? n : fallback;
};

/**
 * A ribbon's, pitch wheel's or mod wheel's value (0..1) as its Label prints it and as the wheel throws
 * it (editor/RibbonRenderer.svelte): in the unit its Readout names (utils/wheelMotion.js: as set, -1
 * to 1 while bipolar; semitones over its bend range; the MIDI value), to its Precision.
 */
export function ribbonValueText(ribbon, value) {
  const r = ribbon ?? {};
  const motion = wheelMotionOf(r);
  const places = Math.min(6, Math.max(0, Math.round(num(r.valuePrecision, 2))));
  return wheelReadoutText(motion.readoutUnit, Math.max(0, Math.min(1, num(value, 0.5))), { bipolar: r.bipolar === true, bendRange: motion.bendRange, precision: places });
}

/** The word a crossfader names an end by ('a' or 'b'): Crossfader.labelA and labelB, which scripts set. */
export function crossfaderEndWord(crossfader, side) {
  const x = crossfader ?? {};
  return side === 'b' ? String(x.labelB ?? 'B') : String(x.labelA ?? 'A');
}

/**
 * How lit a Label showing `shows` of `source` is drawn where something runs, 0..1, or null for as it
 * is: a crossfader's A and B Labels, each by its side's gain, while its Side glow is on
 * (utils/crossfaderMotion.js). The fader draws the light at its ends; the words are its Labels'.
 */
export function shownLight(source, shows) {
  const kids = source?._children ?? {};
  if (String(kids.Core?.controlType ?? '') !== 'Crossfader' || (shows !== 'start' && shows !== 'end')) return null;
  const x = kids.Crossfader ?? {};
  if (!crossfaderMotionOf(x).sideGlow) return null;
  const mix = Math.max(0, Math.min(1, num(x.__mix !== undefined ? x.__mix : x.mix, 0.5)));
  const gains = crossfaderGains(mix, x.law);
  const gain = shows === 'start' ? gains.a : gains.b;
  return gain > 0.01 ? 0.5 + 0.5 * Math.max(0, Math.min(1, gain)) : null;
}

/**
 * The words a Label showing `shows` of `source` reads, `session` being the source's live session
 * (null where nothing runs: the editor's canvas, which reads the control as authored).
 */
export function shownText(source, shows, session = null) {
  if (!source || !shows) return '';
  if (shows === 'nameValue') return shownText(source, shownAs(shows, session), session);
  const kids = source._children ?? {};
  const behavior = kids.Behavior ?? {};
  const type = String(kids.Core?.controlType ?? '');
  if (shows === 'name') return String(kids.Core?.name ?? '');
  // A ribbon, pitch wheel or mod wheel: its caption (Ribbon.label, which scripts set) and its value in
  // the unit its Readout names (ribbonValueText), live where it is touched. It draws neither.
  if (kids.Ribbon && (type === 'Ribbon' || type === 'PitchWheel' || type === 'ModWheel')) {
    const r = kids.Ribbon;
    if (shows === 'text') return String(r.label ?? '');
    if (shows === 'value') {
      return ribbonValueText(r, r.__value !== undefined ? r.__value : r.value);
    }
    return '';
  }
  if (shows === 'text') return String(kids.Text?.content ?? '');
  // A crossfader's two ends: the words it names them by (Crossfader.labelA and labelB), which scripts
  // set (ce.components.crossfader.labelA). It draws no words of its own.
  if (type === 'Crossfader') {
    const x = kids.Crossfader ?? {};
    if (shows === 'start') return crossfaderEndWord(x, 'a');
    if (shows === 'end') return crossfaderEndWord(x, 'b');
    return '';
  }
  // A meter's value as its readout printed it: prefix, figures, suffix.
  if (kids.Meter && (type === 'Meter' || type === 'ProgressBar')) {
    const meter = kids.Meter;
    const places = Math.min(6, Math.max(0, Math.round(num(meter.valuePrecision, 0))));
    const print = (value) => `${meter.valuePrefix ?? ''}${num(value, 0).toFixed(places)}${meter.valueSuffix ?? ''}`;
    if (shows === 'value') {
      const live = session?.valueOverrideEnabled === true ? session.valueOverride : (meter.__value ?? meter.value);
      return print(live);
    }
    if (shows === 'min') return print(meter.valueMin ?? 0);
    if (shows === 'max') return print(meter.valueMax ?? 1);
    if (shows === 'unit') return String(meter.valueSuffix ?? '').trim();
    return '';
  }
  if (isSliderBehavior(behavior)) {
    if (shows === 'unit') return String(behavior.unit ?? '').trim();
    if (shows === 'min') return formatSliderNumericValue(behavior, num(behavior.min, 0));
    if (shows === 'max') return formatSliderNumericValue(behavior, num(behavior.max, 1));
    if (shows === 'start' || shows === 'end') {
      return formatSliderNumericValue(behavior, getSliderResolvedValues(behavior, session)[shows]);
    }
  }
  if (shows === 'unit') return String(behavior.unit ?? '').trim();
  if (shows === 'value' || shows === 'start' || shows === 'end') {
    const signals = resolveInteractionContext(source, session ?? {});
    const key = shows === 'start' ? 'startValueDisplay' : (shows === 'end' ? 'endValueDisplay' : 'valueDisplay');
    return String(signals?.[key] ?? signals?.valueDisplay ?? '');
  }
  if (shows === 'min' || shows === 'max') {
    const value = behavior[shows];
    return value === undefined || value === null ? '' : String(value);
  }
  return '';
}

/**
 * Which of its two texts a "name, value while touched" Label shows now: 'value' while its control
 * is pressed or dragged, else 'name'. For any other Label, what it shows. The Preview writes it on
 * the Label's text as `shownAs`, so a text swap knows which text has just arrived.
 */
export function shownAs(shows, session = null) {
  if (shows !== 'nameValue') return shows || '';
  return session?.pressed === true || session?.dragging === true ? 'value' : 'name';
}

// One index per panel tree: a store update replaces the array, so the old index goes with it.
const indexes = new WeakMap();
function indexOf(panelControls) {
  if (!Array.isArray(panelControls)) return new Map();
  let index = indexes.get(panelControls);
  if (!index) {
    index = controlsById(panelControls);
    indexes.set(panelControls, index);
  }
  return index;
}

/**
 * The words `label` reads on the editor's canvas, the control it shows found among `panelControls`;
 * null for its own words: when it shows nothing, or the control it shows is not on the panel (a Label
 * pasted into another panel, a control deleted by a script).
 */
export function authoredShownText(label, panelControls) {
  const shows = labelShows(label);
  if (!shows) return null;
  const id = labelSourceId(label);
  const source = id ? indexOf(panelControls).get(id) : null;
  return source ? shownText(source, shows, null) : null;
}
