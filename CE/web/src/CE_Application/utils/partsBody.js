// partsBody.js — the part that is a control's body, where the control is drawn with its parts.
//
// A colour frame on a control (a keyframe animation playing on the control itself, utils/
// keyframeAnimation.js) paints the control's own face: `.control-content`, BackgroundRenderer's
// layer. A meter or a button its set draws with its parts (models/meterDeviceParts.js,
// models/buttonDeviceParts.js) has no such face. editor/ControlAnatomy.svelte draws it instead, and
// every part sets its own colour channels, `none` where it has nothing, so that a part's pulse does
// not leak into the others. So the control's own fill frames had nothing to paint: a hover glow on a
// meter that changed its colour changed nothing, and the Animations tab did not say so. Measured in
// Preview, 2026-12-09: the same frame aimed at the meter's indicator, or a Console button's key,
// did paint.
//
// Now the control's fill frames paint the part that stands for the control, the one its own face
// would have been: a meter's case (its housing, else its face, its track, its indicator), a button's
// key (else its housing). The Animations tab names that part under the frames.
//
// A knob or a slider has no face at all (no Background section), and its set draws it with its
// rendered parts (editor/InteractivePartRenderer.svelte), each of which sets its own channels too.
// Measured in Preview, 2026-12-10: a colour frame on the whole knob or slider changed no pixel in
// Ember, Graphite or Phosphor, while the same frame on its cap, housing or track did. So a knob's
// fill frames paint its cap (else its housing, skirt or track: Graphite's knob has no housing and
// Phosphor's no cap), and a slider's its track. A form drawn in code paints its housing itself
// (ControlAnatomy's `data-body`).

import { anatomyForm } from '../models/controlAnatomy.js';
import { meterDeviceDrawn } from '../models/meterDeviceParts.js';
import { buttonDeviceDrawn } from '../models/buttonDeviceParts.js';

const METER_BODY = ['housing', 'face', 'track', 'indicator'];
const BUTTON_BODY = ['key', 'housing'];
const RENDERED_BODY = {
  Knob: ['bodyCap', 'bodyHousing', 'bodySkirt', 'bodyTrackBase'],
  Slider: ['bodyTrackBase', 'bodyTrackFill'],
};
const BODY_LABELS = {
  bodyCap: 'cap', bodyHousing: 'housing', bodySkirt: 'skirt', bodyTrackBase: 'track', bodyTrackFill: 'value arc',
};

/**
 * The part a colour frame on `control` (as it is drawn, its set applied) paints, or '' where the
 * control has a face of its own to paint: it is not drawn with its parts, or a form names how it
 * is drawn in code.
 */
export function bodyPartOf(control) {
  const core = control?._children?.Core ?? {};
  if (anatomyForm(core.controlType, core.controlForm)) return '';
  const parts = control?._children?.Parts?._children ?? {};
  const order = meterDeviceDrawn(control) ? METER_BODY : buttonDeviceDrawn(control) ? BUTTON_BODY
    : control?._children?.Background ? null : RENDERED_BODY[core.controlType] ?? null;
  return order?.find((name) => parts[name]?.visible === true) ?? '';
}

/** A body part's name as the Animations tab says it: `bodyCap` is the cap. */
export function bodyPartLabel(name) {
  return BODY_LABELS[name] ?? String(name ?? '');
}
