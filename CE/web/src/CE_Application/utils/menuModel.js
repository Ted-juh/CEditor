// menuModel.js — a control's own menu: the rows an author writes in the Core tab, and what a pick does.
//
// ce.ui.menu() is a menu a script opens. This is the same menu with nobody scripting it: the rows
// are data on the control (`Core.menu`) or on the panel (`panel.menu`), the surface opens them on a
// right-click or, for a menu button, on a click, and each row names what picking it does. Both are
// drawn by the one renderer (editor/ScriptMenu.svelte) from the one store (stores/scriptUi.js).
//
//   menu  { opens, title, width, density, accent, reset, rows }
//   row   { id, label, hint, shortcut, icon, iconName, action, target, value, run, enabled, danger, parent }
//         or { id, separator: true, parent }
//
// Rows are a flat list, as every other row list in the inspector is; a row in a submenu names the
// row it hangs under (`parent`), the way a dependent selector names its parent list. `id` is what a
// script is told was picked, and what `parent` refers to.
//
// Everything here is pure: what a control's value is, what its rows are and how a value is written
// arrive as functions, so the same code is driven by the surface and by a test.

export const MENU_OPENS = ['off', 'right-click', 'click', 'press', 'hover'];
/** The ways of opening that make the control a menu button: its menu hangs under it, the keyboard
 *  opens it, and a row of them is a menu bar. A right-click menu is a context menu instead. */
export const menuIsButton = (opens) => opens === 'click' || opens === 'press' || opens === 'hover';
export const MENU_ACTIONS = ['none', 'setValue', 'toggleValue', 'cycleValue', 'chooseValue', 'learn', 'script'];
/** Rows in a submenu of a submenu is the deepest a menu goes (scriptUi.js: MENU_MAX_DEPTH). */
export const MENU_LEVELS = 3;

/** How tall the rows are: for a small panel, the usual, or a finger. */
export const MENU_DENSITIES = ['compact', 'normal', 'roomy'];

export const MENU_DEFAULT = Object.freeze({ opens: 'off', title: '', width: 0, density: 'normal', accent: '', reset: false, rows: [] });

const text = (value) => (value == null ? '' : String(value).trim());
const isObject = (value) => !!value && typeof value === 'object' && !Array.isArray(value);

/** A menu as stored, read defensively: a document may carry half of one. */
export function readMenu(menu) {
  const m = isObject(menu) ? menu : {};
  const opens = MENU_OPENS.includes(m.opens) ? m.opens : 'off';
  const width = Number(m.width);
  return {
    opens,
    title: text(m.title),
    width: Number.isFinite(width) && width > 0 ? width : 0,
    density: MENU_DENSITIES.includes(m.density) ? m.density : 'normal',
    // The colour of the lit row and the tick, as the panel stores a colour; '' is the menu's own.
    accent: text(m.accent),
    reset: m.reset === true,
    rows: Array.isArray(m.rows) ? m.rows.filter(isObject) : [],
  };
}

/** Does this menu open at all: it is switched on and there is something to show. */
export function menuOpensOn(menu) {
  const m = readMenu(menu);
  if (m.opens === 'off') return 'off';
  return m.reset || m.rows.some((row) => row.separator !== true && text(row.label)) ? m.opens : 'off';
}

/* --- Editing ------------------------------------------------------------------------------- */

function freeId(rows, stem) {
  const taken = new Set(rows.map((row) => text(row.id)));
  for (let n = 1; ; n += 1) {
    const id = `${stem}${n}`;
    if (!taken.has(id)) return id;
  }
}

export function newRow(rows, parent = '') {
  return {
    id: freeId(rows, 'row'), label: 'New row', hint: '', shortcut: '', icon: '', iconName: '',
    action: 'none', target: '', value: '', run: '', enabled: true, danger: false, parent: text(parent),
  };
}

export function newSeparator(rows, parent = '') {
  return { id: freeId(rows, 'sep'), separator: true, parent: text(parent) };
}

/** A new row under the row at `index`, placed after the rows already under it. */
export function addRowUnder(rows, index) {
  const list = Array.isArray(rows) ? rows : [];
  const parent = list[index];
  if (!parent || parent.separator === true) return list;
  const under = (row) => {
    const seen = new Set();
    for (let up = text(row.parent); up && !seen.has(up); up = text(list.find((r) => text(r.id) === up)?.parent)) {
      if (up === text(parent.id)) return true;
      seen.add(up);
    }
    return false;
  };
  let at = index;
  list.forEach((row, i) => { if (i > index && under(row)) at = i; });
  return [...list.slice(0, at + 1), newRow(list, parent.id), ...list.slice(at + 1)];
}

/** The level a row sits at: 1 for the menu itself, 2 for a submenu, and so on. A parent that is
 *  missing, or a ring of parents, reads as the top: a row is never lost for a bad reference. */
export function rowLevel(rows, row) {
  let level = 1;
  let at = row;
  const seen = new Set();
  while (at && text(at.parent)) {
    if (seen.has(at)) return 1;
    seen.add(at);
    const up = rows.find((candidate) => candidate !== at && candidate.separator !== true && text(candidate.id) === text(at.parent));
    if (!up) break;
    level += 1;
    at = up;
  }
  return level;
}

function descendsFrom(rows, row, ancestor) {
  let at = row;
  const seen = new Set();
  while (at && text(at.parent) && !seen.has(at)) {
    seen.add(at);
    const up = rows.find((candidate) => candidate.separator !== true && text(candidate.id) === text(at.parent));
    if (up === ancestor) return true;
    at = up;
  }
  return false;
}

function depthBelow(rows, row, seen = new Set()) {
  if (seen.has(row) || row.separator === true || !text(row.id)) return 0;
  seen.add(row);
  const kids = rows.filter((candidate) => candidate !== row && text(candidate.parent) === text(row.id));
  return kids.length ? 1 + Math.max(...kids.map((kid) => depthBelow(rows, kid, seen))) : 0;
}

/**
 * The rows a row may hang under: any row that is not a separator, not itself, not one of its own
 * rows, and not so deep that this row (with what hangs under it) would pass the last level.
 */
export function parentChoices(rows, index, levels = MENU_LEVELS) {
  const row = rows[index];
  if (!row) return [];
  const below = row.separator === true ? 0 : depthBelow(rows, row);
  return rows.filter((candidate) => candidate !== row
    && candidate.separator !== true
    && text(candidate.id)
    && !descendsFrom(rows, candidate, row)
    && rowLevel(rows, candidate) + 1 + below <= levels);
}

/** Change one row. Renaming a row keeps the rows under it under it; an id already taken is refused. */
export function updateRow(rows, index, patch, levels = MENU_LEVELS) {
  const row = rows[index];
  if (!row) return rows;
  const next = { ...row, ...patch };
  let out = rows;
  if ('id' in patch) {
    const id = text(patch.id);
    if (!id || rows.some((other, i) => i !== index && text(other.id) === id)) return rows;
    next.id = id;
    out = rows.map((other) => (other !== row && text(other.parent) === text(row.id) && text(row.id) ? { ...other, parent: id } : other));
  }
  if ('parent' in patch) {
    const parent = text(patch.parent);
    next.parent = parent && parentChoices(rows, index, levels).some((choice) => text(choice.id) === parent) ? parent : '';
  }
  return out.map((other, i) => (i === index ? next : other));
}

/** Remove a row. What hung under it moves up to where it hung. */
export function removeRow(rows, index) {
  const row = rows[index];
  if (!row) return rows;
  return rows.filter((_, i) => i !== index)
    .map((other) => (row.separator !== true && text(row.id) && text(other.parent) === text(row.id)
      ? { ...other, parent: text(row.parent) } : other));
}

/** Move a row one place up (-1) or down (+1) in the list. The same list when it cannot move. */
export function moveRow(rows, index, direction) {
  const to = index + (direction < 0 ? -1 : 1);
  if (!rows[index] || to < 0 || to >= rows.length) return rows;
  const out = [...rows];
  [out[index], out[to]] = [out[to], out[index]];
  return out;
}

/**
 * Rows with what scripts have changed about them while the panel runs (ce.ui.menuRow): `patches`
 * maps a row's id to the fields it overrides. The document's rows are not touched.
 */
export function withRowState(rows, patches) {
  const list = Array.isArray(rows) ? rows : [];
  if (!patches || !patches.size) return list;
  return list.map((row) => {
    const patch = patches.get(text(row?.id));
    return patch ? { ...row, ...patch } : row;
  });
}

/**
 * The rows that have a key of their own (`shortcut`, as "Ctrl+N"), each with the ids from the top
 * of the list down to it. Pressing the key does what picking the row does, the menu shut.
 */
export function shortcutRows(rows) {
  const list = Array.isArray(rows) ? rows.filter((row) => row && typeof row === 'object') : [];
  const out = [];
  for (const row of list) {
    const keys = text(row.shortcut);
    if (row.separator === true || !keys || !text(row.label)) continue;
    const path = [text(row.id) || text(row.label)];
    const seen = new Set(path);
    for (let up = text(row.parent); up && !seen.has(up);) {
      const parent = list.find((candidate) => candidate.separator !== true && text(candidate.id) === up);
      if (!parent) break;
      path.unshift(up);
      seen.add(up);
      up = text(parent.parent);
    }
    out.push({ id: path.at(-1), keys, label: text(row.label), path });
  }
  return out;
}

/* --- What the menu shows ---------------------------------------------------------------------- */

/** A value as an author typed it: a number when it reads as one, else the text. */
export function typedValue(value) {
  if (typeof value !== 'string') return value;
  const trimmed = value.trim();
  if (trimmed !== '' && Number.isFinite(Number(trimmed))) return Number(trimmed);
  if (trimmed === 'true') return true;
  if (trimmed === 'false') return false;
  return trimmed;
}

/** Are two values the same choice: 1 and "1" are, 0.5 and 0.50000001 are, "A" and "a" are not. */
export function sameValue(a, b) {
  if (a == null || b == null) return false;
  const x = typedValue(a);
  const y = typedValue(b);
  if (typeof x === 'number' && typeof y === 'number') return Math.abs(x - y) < 1e-6;
  if (typeof x === 'boolean' || typeof y === 'boolean') return Number(x) === Number(y);
  return String(x) === String(y);
}

const wantsDefault = (value) => text(value) === '' || text(value).toLowerCase() === 'default';

/**
 * The menu as ce.ui.menu takes it, and what each row does.
 *
 * `world` answers for the panel:
 *   self            the name of the control whose menu this is ('' for the panel's)
 *   exists(name)    is there such a control
 *   valueOf(name)   its value now
 *   defaultOf(name) the value it resets to, undefined when it has none
 *   choicesOf(name) its value rows as [{ label, value, enabled }]
 *   learnedOf(name) the controller it follows as text ("CC 74"), '' for none (utils/menuLearn.js)
 *   learning()      the control waiting for a controller, '' when none is
 *
 * Returns { title, width, density, accent, items, runs }: `runs` maps a row's path (ids joined by "\n") to { action, target,
 * value, run }. A row whose target is gone is shown greyed: a menu with a hole where a row was is
 * harder to read than one that says the row cannot be used.
 */
export function buildMenu(menu, world) {
  const m = readMenu(menu);
  const self = text(world?.self);
  const runs = new Map();
  const targetOf = (row) => text(row.target) || self;
  const known = (name) => !!name && world.exists(name);

  const level = (parent, path, depth) => {
    const items = [];
    for (const row of m.rows) {
      // A row whose parent is missing belongs to the top, and one hung under itself to nowhere.
      const up = text(row.parent);
      const upRow = up ? m.rows.find((candidate) => candidate.separator !== true && text(candidate.id) === up && candidate !== row) : null;
      if ((upRow ? up : '') !== parent) continue;
      if (row.separator === true) { items.push({ separator: true }); continue; }
      const label = text(row.label);
      if (!label) continue;
      const id = text(row.id) || label;
      const here = [...path, id];
      const key = here.join('\n');
      const target = targetOf(row);
      const action = MENU_ACTIONS.includes(row.action) ? row.action : 'none';
      const item = {
        // A row with a key shows it where a hint goes, unless it has a hint of its own.
        id, label, hint: text(row.hint) || text(row.shortcut), icon: text(row.icon) || text(row.iconName),
        // `checked` on a row is a tick a script put there (ce.ui.menuRow); a value row ticks itself.
        enabled: row.enabled !== false, checked: row.checked === true,
        ...(row.danger === true ? { kind: 'danger' } : {}),
      };
      const kids = depth < MENU_LEVELS ? level(id, here, depth + 1) : [];
      if (kids.length) {
        item.items = kids;
      } else if (action === 'chooseValue') {
        const choices = known(target) ? world.choicesOf(target) : [];
        const current = known(target) ? world.valueOf(target) : undefined;
        item.items = depth < MENU_LEVELS ? choices.map((choice) => {
          const choiceId = String(choice.value);
          runs.set([...here, choiceId].join('\n'), { action: 'setValue', target, value: choice.value });
          return { id: choiceId, label: text(choice.label) || choiceId, enabled: choice.enabled !== false, checked: sameValue(current, choice.value) };
        }) : [];
        if (!item.items.length) item.enabled = false;
      } else {
        if (action === 'setValue') {
          if (!known(target) || (wantsDefault(row.value) && world.defaultOf(target) === undefined)) item.enabled = false;
          else if (!wantsDefault(row.value)) item.checked = sameValue(world.valueOf(target), row.value);
        } else if (action === 'toggleValue') {
          if (!known(target)) item.enabled = false;
          else item.checked = isOn(world.valueOf(target), world.choicesOf(target));
        } else if (action === 'cycleValue') {
          if (!known(target)) item.enabled = false;
        } else if (action === 'learn') {
          // Ticked while the control follows a controller, which the hint names; picking it then
          // lets the controller go.
          if (!known(target)) item.enabled = false;
          else {
            const follows = text(world.learnedOf?.(target));
            item.checked = follows !== '';
            if (!item.hint) item.hint = follows || (text(world.learning?.()).toLowerCase() === target.toLowerCase() ? 'waiting' : '');
          }
        } else if (action === 'script') {
          if (!text(row.run)) item.enabled = false;
        }
        runs.set(key, { action, target, value: row.value, run: text(row.run) });
      }
      items.push(item);
    }
    return items;
  };

  const items = level('', [], 1);
  if (m.reset) {
    const canReset = known(self) && world.defaultOf(self) !== undefined;
    runs.set('reset', { action: 'setValue', target: self, value: 'default' });
    items.unshift({ id: 'reset', label: 'Reset to default', enabled: canReset }, { separator: true });
  }
  return { title: m.title, width: m.width, density: m.density, accent: m.accent, items, runs };
}

/** Is a two-way value on: the second of two rows, a true, a number above nothing. */
function isOn(value, choices = []) {
  if (choices.length >= 2) return sameValue(value, choices[1].value);
  const v = typedValue(value);
  if (typeof v === 'boolean') return v;
  if (typeof v === 'number') return v > 0;
  return false;
}

/**
 * Do what a row does. `world` adds, to what buildMenu asks:
 *   rangeOf(name)        { min, max, step } for a control with a range, else null
 *   setValue(name, v)    write the value, as moving the control would
 *   runAction(ref, pick) run a script's named action
 *   learn(name)          wait for the next controller to move, and have it move the control
 *   forget(name)         let the control's controller go
 * Returns true when something was done.
 */
export function performMenuRow(run, pick, world) {
  if (!run || run.action === 'none') return false;
  const target = text(run.target);
  if (run.action === 'script') {
    if (!text(run.run)) return false;
    world.runAction(text(run.run), pick);
    return true;
  }
  if (!target || !world.exists(target)) return false;
  if (run.action === 'learn') {
    if (text(world.learnedOf?.(target))) world.forget?.(target);
    else world.learn?.(target);
    return true;
  }
  const current = world.valueOf(target);
  const choices = world.choicesOf(target).filter((choice) => choice.enabled !== false);
  const range = world.rangeOf(target);
  let next;
  if (run.action === 'setValue') {
    next = wantsDefault(run.value) ? world.defaultOf(target) : typedValue(run.value);
  } else if (run.action === 'toggleValue') {
    if (choices.length >= 2) next = sameValue(current, choices[0].value) ? choices[1].value : choices[0].value;
    else if (typeof typedValue(current) === 'boolean') next = !typedValue(current);
    else if (range) next = Number(current) > range.min ? range.min : range.max;
    else next = Number(current) > 0 ? 0 : 1;
  } else if (run.action === 'cycleValue') {
    if (choices.length) {
      const at = choices.findIndex((choice) => sameValue(current, choice.value));
      next = choices[(at + 1) % choices.length].value;
    } else if (typeof typedValue(current) === 'boolean') next = !typedValue(current);
    else if (range) {
      const step = range.step > 0 ? range.step : (range.max - range.min) || 1;
      const up = Number(current) + step;
      next = up > range.max + 1e-9 ? range.min : up;
    } else next = Number(current) > 0 ? 0 : 1;
  }
  if (next === undefined) return false;
  world.setValue(target, next);
  return true;
}
