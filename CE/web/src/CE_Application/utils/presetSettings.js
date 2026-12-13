/**
 * presetSettings.js — the settings a preset set on a control, and which preset set them.
 *
 * A preset's `fields` are a component's own settings (`TabContainer.indicator`, `Label.marker`), and
 * applying it writes them straight into the control's sections. An animation a preset adds carries its
 * link on itself (animationPresetModel.js LINK_KEY); a setting has no node to carry one. So the control
 * keeps a record of them, on its Animations section but not among its animations, whose nodes are what
 * every reader of animations walks (the transition catalogue, the keyframe player, the scene list, the
 * script API; docs/design/animation-editor-handoff.md, item 2, has the survey that chose this place):
 *
 *   Animations.presetSettings = { <preset id>: { revision, fields: { 'TabContainer.indicator': true, … } } }
 *
 * `fields` is what the preset set, at the revision the control follows. It is what Remove holds the
 * control to (a setting still as the preset left it goes back to its type's default; one changed since is
 * the author's, the rule utils/authorsStateValue.js keeps for states), what an override is measured
 * from, and what a newer revision is laid over. Nothing that plays reads it, and an export leaves it
 * out (withoutSettingsLinks).
 */
import { valueAtPath } from '../stores/controlTreeUtils.js';
import { pristineValueAt } from '../stores/documentShape.js';
import { SECTION_DEFAULTS } from '../models/sectionDefaults.js';

/** The key on the Animations section. An animation may not take this name (animationModel.js). */
export const SETTINGS_LINK_KEY = 'presetSettings';

const isPlain = (value) => value !== null && typeof value === 'object' && !Array.isArray(value);
const deepCopy = (value) => (value === undefined ? undefined : JSON.parse(JSON.stringify(value)));

/** Two JSON values alike, whatever the order of their keys. */
export function sameSetting(left, right) {
  if (left === right) return true;
  if (Array.isArray(left) || Array.isArray(right)) {
    return Array.isArray(left) && Array.isArray(right) && left.length === right.length
      && left.every((item, index) => sameSetting(item, right[index]));
  }
  if (!isPlain(left) || !isPlain(right)) return false;
  const keys = Object.keys(left);
  return keys.length === Object.keys(right).length && keys.every((key) => Object.hasOwn(right, key) && sameSetting(left[key], right[key]));
}

/** What the control has at a preset's path: its own value, or its type's default where it holds none. */
export function settingNow(control, path) {
  const value = valueAtPath(control, path);
  return value !== undefined ? value : pristineValueAt(control?._children?.Core?.controlType, path);
}

/** Every preset whose settings this control follows: `{ id: { revision, fields } }`. */
export function settingsLinks(control) {
  const map = control?._children?.Animations?.[SETTINGS_LINK_KEY];
  if (!isPlain(map)) return {};
  return Object.fromEntries(Object.entries(map).filter(([, link]) => isPlain(link) && isPlain(link.fields)));
}

/** The link to one preset's settings, or null. */
export function settingsLink(control, id) {
  return settingsLinks(control)[id] ?? null;
}

/**
 * The patch that leaves `links` as the control's record. No links: no key at all, so a control that
 * follows none is saved, exported and fingerprinted exactly as it was before there were links.
 */
export function settingsLinksPatch(control, links) {
  const any = Object.keys(links).length > 0;
  const section = control?._children?.Animations;
  if (section) {
    if (any) return { [`Animations.${SETTINGS_LINK_KEY}`]: deepCopy(links) };
    if (!Object.hasOwn(section, SETTINGS_LINK_KEY)) return {};
    const { [SETTINGS_LINK_KEY]: _gone, ...rest } = section;
    return { Animations: rest };
  }
  if (!any) return {};
  return { Animations: { ...deepCopy(SECTION_DEFAULTS.Animations), _children: {}, [SETTINGS_LINK_KEY]: deepCopy(links) } };
}

/**
 * A preset application's patch with the link its settings leave (animationPresetModel.js
 * applyPresetPatch). A preset of no settings leaves none. Applied again, the link is replaced.
 */
export function withSettingsLink(control, patch, preset) {
  if (!Object.keys(preset?.fields ?? {}).length) return patch;
  const links = { ...settingsLinks(control), [preset.id]: { revision: preset.revision ?? 1, fields: deepCopy(preset.fields) } };
  // A control with no Animations section gets one in the same patch (animationModel.js
  // animationsPatch): the record goes on that.
  if (isPlain(patch.Animations)) return { ...patch, Animations: { ...patch.Animations, [SETTINGS_LINK_KEY]: links } };
  return { ...patch, ...settingsLinksPatch(control, links) };
}

/** The paths of a link the control holds differently now: its overrides. */
export function settingsOverrides(control, link) {
  return Object.keys(link?.fields ?? {}).filter((path) => !sameSetting(settingNow(control, path), link.fields[path])).sort();
}

/** Settings put back to what the preset set: Revert (some paths) and Clear overrides (all). */
export function revertSettingsPatch(control, link, paths = settingsOverrides(control, link)) {
  return Object.fromEntries(paths.filter((path) => Object.hasOwn(link.fields, path)).map((path) => [path, deepCopy(link.fields[path])]));
}

/** The settings left as they are, following nothing: Detach. */
export function detachSettingsPatch(control, id) {
  const { [id]: _gone, ...rest } = settingsLinks(control);
  return settingsLinksPatch(control, rest);
}

/**
 * Remove: each setting the preset set that the control still holds as it set it goes back to the
 * type's default, and the link goes. A setting changed since is the author's and stays; so does one
 * another preset the control follows set to the same value.
 */
export function removeSettingsPatch(control, id) {
  const links = settingsLinks(control);
  const link = links[id];
  if (!link) return {};
  const type = control?._children?.Core?.controlType;
  const others = Object.entries(links).filter(([other]) => other !== id).map(([, entry]) => entry);
  const patch = {};
  for (const [path, value] of Object.entries(link.fields)) {
    if (!sameSetting(settingNow(control, path), value)) continue;
    if (others.some((other) => Object.hasOwn(other.fields, path) && sameSetting(other.fields[path], value))) continue;
    const fallback = pristineValueAt(type, path);
    if (fallback !== undefined) patch[path] = deepCopy(fallback);
  }
  return { ...patch, ...detachSettingsPatch(control, id) };
}

/**
 * The control brought up to a newer version of the preset (`after`): each setting it still holds as
 * the version it followed set it takes the new one, one the new version no longer sets goes back to
 * the default, and what the author changed stays. A setting new in `after` is taken.
 */
export function followNewSettingsPatch(control, after) {
  const links = settingsLinks(control);
  const link = links[after?.id];
  if (!link) return {};
  const type = control?._children?.Core?.controlType;
  const next = after.fields ?? {};
  const patch = {};
  for (const path of new Set([...Object.keys(link.fields), ...Object.keys(next)])) {
    if (Object.hasOwn(link.fields, path) && !sameSetting(settingNow(control, path), link.fields[path])) continue;
    if (Object.hasOwn(next, path)) patch[path] = deepCopy(next[path]);
    else {
      const fallback = pristineValueAt(type, path);
      if (fallback !== undefined) patch[path] = deepCopy(fallback);
    }
  }
  return { ...patch, ...settingsLinksPatch(control, { ...links, [after.id]: { revision: after.revision ?? 1, fields: deepCopy(next) } }) };
}

/** The preset with its settings as this control has them, a revision on: Apply to preset. */
export function presetWithSettings(preset, control) {
  const fields = Object.fromEntries(Object.keys(preset.fields ?? {}).map((path) => [path, deepCopy(settingNow(control, path))]));
  return { ...deepCopy(preset), revision: (preset.revision ?? 1) + 1, fields };
}

/** How many of these controls follow each preset's settings: `Map(id → count)`. */
export function settingsFollowerCounts(controls) {
  const counts = new Map();
  for (const control of controls ?? []) {
    for (const id of Object.keys(settingsLinks(control))) counts.set(id, (counts.get(id) ?? 0) + 1);
  }
  return counts;
}

/**
 * Every one of these controls that follows `after.id`'s settings, brought to `after`: `[{ controlId,
 * patch }]`, the writes one undo step makes.
 */
export function settingsFollowersUpdate(controls, after) {
  const writes = [];
  for (const control of controls ?? []) {
    if (!settingsLink(control, after?.id)) continue;
    writes.push({ controlId: control._children.Core.id, patch: followNewSettingsPatch(control, after) });
  }
  return writes;
}

function controlWithoutLinks(control) {
  if (!isPlain(control)) return control;
  let next = control;
  const section = control._children?.Animations;
  if (isPlain(section) && Object.hasOwn(section, SETTINGS_LINK_KEY)) {
    const { [SETTINGS_LINK_KEY]: _gone, ...rest } = section;
    next = { ...control, _children: { ...control._children, Animations: rest } };
  }
  const kids = next._children?.Children?._children;
  if (isPlain(kids)) {
    const mapped = Object.fromEntries(Object.entries(kids).map(([key, child]) => [key, controlWithoutLinks(child)]));
    next = { ...next, _children: { ...next._children, Children: { ...next._children.Children, _children: mapped } } };
  }
  return next;
}

/**
 * The panel as an exported plug-in takes it: no control's settings links, and none of the presets the
 * panel carries for settings alone. Nothing in a plug-in applies a preset or follows one; the only
 * presets it reads are the ones a script can play as an effect (ce.anim.effect), and settings are not
 * one. So following a preset's settings changes nothing a plug-in is built from: a panel exports as it
 * would with the same settings set by hand.
 */
export function withoutSettingsLinks(panel) {
  if (!panel) return panel;
  const presets = Array.isArray(panel.animationPresets)
    ? panel.animationPresets.filter((preset) => Object.keys(preset?.animations ?? {}).length > 0)
    : panel.animationPresets;
  return {
    ...panel,
    controls: (panel.controls ?? []).map(controlWithoutLinks),
    ...(Array.isArray(panel.animationPresets) ? { animationPresets: presets } : {}),
  };
}
