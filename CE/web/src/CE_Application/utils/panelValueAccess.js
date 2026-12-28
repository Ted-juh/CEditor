// panelValueAccess.js — reading and writing one exported parameter's live value.
//
// EVERY value feature needs the same two functions, and until now only the Player had them, inline
// and private. Snapshots, morph, Patch Diff and the Randomizer are all "read all the values / write
// all the values" over the same set, and four private copies of the read would be four chances to
// disagree about where a value lives.
//
// THREE PLACES A VALUE CAN LIVE, one per export door, and they are genuinely different:
//
//   sectionValues[Section][field]   a field on the component's OWN section — an Arp's rate, a
//                                   joystick's x. See utils/sectionValueOverrides.js.
//   customValues[leaf]              a CustomComponent value channel.
//   valueOverride / checked         the plain Behavior value, which is what most controls have.
//
// A channel may itself be called "value". Use the same control metadata and path parsing as the
// Player so a snapshot reads and writes the field the knob displays.

import { hostParameterLeaf, isValueChannel } from './playerParameterSession.js';
import { flatControls } from './containment.js';
import { sectionValueOf, sectionValuePatch } from './sectionValueOverrides.js';

export const parameterLeaf = hostParameterLeaf;

/** Which door this parameter goes through: 'section' | 'channel' | 'behavior'. */
export function parameterDoor(parameter, control = null) {
  if (parameter?.section && parameter?.field) return 'section';
  const leaf = parameterLeaf(parameter);
  return leaf !== 'value' || isValueChannel(control, leaf) ? 'channel' : 'behavior';
}

/**
 * The value a control currently holds, in the parameter's own units.
 *
 * `undefined` — never a fallback number — when the session has not been touched. A snapshot that
 * recorded 0 for every untouched control would recall a panel to zero rather than to where it was,
 * which is the difference between "capture" and "reset".
 */
export function readParameterValue(session, parameter, control = null) {
  if (!session || !parameter) return undefined;

  switch (parameterDoor(parameter, control)) {
    case 'section': {
      const raw = sectionValueOf(session.sectionValues, parameter.section, parameter.field);
      const n = Number(raw);
      return Number.isFinite(n) ? n : undefined;
    }
    case 'channel': {
      const n = Number(session.customValues?.[parameterLeaf(parameter)]);
      return Number.isFinite(n) ? n : undefined;
    }
    default: {
      let raw;
      if (session.currentValueOverrideEnabled) raw = session.currentValueOverride;
      else if (session.valueOverrideEnabled) raw = session.valueOverride;
      else if (typeof session.checked === 'boolean') raw = session.checked ? 1 : 0;
      const n = Number(raw);
      return Number.isFinite(n) ? n : undefined;
    }
  }
}

/**
 * The session patch that writes a value back.
 *
 * Takes the EXISTING session for the section case, because a component can have several exported
 * fields — an Arp has four — and writing one must not clear the other three.
 */
export function writeParameterPatch(parameter, value, session = null, control = null) {
  switch (parameterDoor(parameter, control)) {
    case 'section':
      return {
        sectionValues: sectionValuePatch(session?.sectionValues, parameter.section, parameter.field, value),
      };
    case 'channel':
      return { customValues: { [parameterLeaf(parameter)]: value } };
    default:
      return { valueOverrideEnabled: true, valueOverride: value };
  }
}

/**
 * The control a parameter drives, resolved by name or by the id prefix of its path.
 *
 * Over the whole tree: an exported parameter can belong to a control inside a container, and a
 * top-level scan answered '' for it — so snapshots, morph and the Randomizer skipped it silently.
 */
export function controlForParameter(parameter, panel) {
  const wanted = String(parameter?.controlName ?? String(parameter?.id ?? '').split('.')[0] ?? '');
  if (!wanted) return null;
  for (const control of flatControls(panel?.controls ?? [])) {
    const core = control?._children?.Core;
    if (!core) continue;
    if (core.id === wanted || core.name === wanted) return control;
  }
  return null;
}

export function controlIdForParameter(parameter, panel) {
  return String(controlForParameter(parameter, panel)?._children?.Core?.id ?? '');
}

/** Clamp into the parameter's declared range, which is what every writer here owes the control. */
export function clampToParameter(parameter, value) {
  const min = Number(parameter?.min ?? 0);
  const max = Number(parameter?.max ?? 1);
  const n = Number(value);
  if (!Number.isFinite(n)) return min;
  return Math.min(Math.max(n, Math.min(min, max)), Math.max(min, max));
}
