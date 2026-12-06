// menuBarModel.js — the Menu Bar component: a strip of titles, each dropping a menu.
//
// A row of menu buttons (utils/menuModel.js, Opens = click) already works as a bar. This is the
// bar as ONE control: one thing to place, style and script, whose titles are laid out for you and
// whose rows are edited in one list.
//
// Its rows are the menu's own row list (menuModel.js), one level taller: a row with no parent is a
// TITLE on the bar, and the rows under it are its menu, three levels deep as any menu is. So the
// same cards edit it, the same model builds each menu, and a script addresses a row by its id.
//
//   MenuBar { opens, density, accent, menuWidth, itemPadding, gap, align, fontSize, bold,
//             fontFamily, titleStyle, titleRadius, textColour, litColour, litTextColour, rows }
//
// A title with no rows under it is a plain item: picking it does what its own action says, the
// way a bar's "Help" or "Panic" does without a menu.
//
// Pure, as menuModel.js is.

import { MENU_DENSITIES, MENU_LEVELS } from './menuModel.js';

/** Titles, then a menu of three levels under each. */
export const MENU_BAR_LEVELS = MENU_LEVELS + 1;
export const MENU_BAR_OPENS = ['click', 'press', 'hover'];
export const MENU_BAR_ALIGN = ['left', 'center', 'right'];
/** How the lit title is drawn: a filled box, a frame, a line under it, or a filled capsule. */
export const MENU_BAR_TITLE_STYLES = ['fill', 'outline', 'underline', 'pill'];

const text = (value) => (value == null ? '' : String(value).trim());
const isObject = (value) => !!value && typeof value === 'object' && !Array.isArray(value);
const numberIn = (value, min, max, fallback) => {
  const n = Number(value);
  return Number.isFinite(n) ? Math.min(max, Math.max(min, n)) : fallback;
};

/** The section as stored, read defensively. */
export function readMenuBar(section) {
  const s = isObject(section) ? section : {};
  return {
    opens: MENU_BAR_OPENS.includes(s.opens) ? s.opens : 'click',
    density: MENU_DENSITIES.includes(s.density) ? s.density : 'normal',
    accent: text(s.accent),
    menuWidth: numberIn(s.menuWidth, 0, 2000, 0),
    itemPadding: numberIn(s.itemPadding, 0, 60, 10),
    gap: numberIn(s.gap, 0, 60, 2),
    align: MENU_BAR_ALIGN.includes(s.align) ? s.align : 'left',
    fontSize: numberIn(s.fontSize, 6, 48, 12),
    bold: s.bold === true,
    fontFamily: text(s.fontFamily),
    titleStyle: MENU_BAR_TITLE_STYLES.includes(s.titleStyle) ? s.titleStyle : 'fill',
    titleRadius: numberIn(s.titleRadius, 0, 40, 3),
    textColour: text(s.textColour) || 'FFDDDDDD',
    litColour: text(s.litColour) || 'FF3A5A80',
    litTextColour: text(s.litTextColour) || 'FFFFFFFF',
    rows: Array.isArray(s.rows) ? s.rows.filter(isObject) : [],
  };
}

const isTop = (rows, row) => {
  const up = text(row.parent);
  return !up || !rows.some((candidate) => candidate !== row && candidate.separator !== true && text(candidate.id) === up);
};

/**
 * Where a title's key shows in its label: a title whose key is Alt and a letter or digit that its
 * label has is drawn with that character underlined, the way a menu bar says "Alt+F opens File".
 * The index of the character, or -1 for a key that is not in the label or is not of that kind.
 */
export function mnemonicAt(label, shortcut) {
  const key = /^alt\+([a-z0-9])$/i.exec(text(shortcut))?.[1];
  return key ? String(label ?? '').toLowerCase().indexOf(key.toLowerCase()) : -1;
}

/**
 * The titles on the bar, left to right: the rows with no parent that have a label. A separator at
 * the top is a gap between two groups of titles. `hasMenu` says whether rows hang under it, and
 * `shortcut` and `mnemonic` are the title's own key and where it shows in the label.
 */
export function barTitles(rows) {
  const list = Array.isArray(rows) ? rows.filter(isObject) : [];
  const out = [];
  for (const row of list) {
    if (!isTop(list, row)) continue;
    if (row.separator === true) {
      if (out.length && !out.at(-1).separator) out.push({ separator: true, id: text(row.id) });
      continue;
    }
    const label = text(row.label);
    if (!label) continue;
    const id = text(row.id) || label;
    const shortcut = text(row.shortcut);
    out.push({
      id, label, icon: text(row.icon) || text(row.iconName), enabled: row.enabled !== false,
      shortcut, mnemonic: mnemonicAt(label, shortcut),
      hasMenu: list.some((candidate) => candidate !== row && text(candidate.parent) === id && (candidate.separator === true || text(candidate.label))),
    });
  }
  while (out.length && out.at(-1).separator) out.pop();
  return out;
}

/**
 * One title's menu, as menuModel.buildMenu takes it: the rows under the title, with those that hung
 * directly under it now at the top. null for a title that is not there.
 */
export function barMenu(section, titleId) {
  const bar = readMenuBar(section);
  const id = text(titleId);
  const title = bar.rows.find((row) => row.separator !== true && isTop(bar.rows, row) && (text(row.id) || text(row.label)) === id);
  if (!title) return null;
  const under = new Set([id]);
  const rows = [];
  // A row belongs to the menu when its chain of parents reaches the title; the list is flat and in
  // any order, so the set is grown until nothing more joins it.
  for (let grew = true; grew;) {
    grew = false;
    for (const row of bar.rows) {
      if (row === title || rows.includes(row) || !under.has(text(row.parent))) continue;
      rows.push(row);
      if (row.separator !== true && text(row.id)) under.add(text(row.id));
      grew = true;
    }
  }
  const inOrder = bar.rows.filter((row) => rows.includes(row))
    .map((row) => (text(row.parent) === id ? { ...row, parent: '' } : row));
  return { opens: 'click', title: '', width: bar.menuWidth, density: bar.density, accent: bar.accent, reset: false, rows: inOrder };
}

/** The title after or before `titleId` that can be opened or picked, round the ends. '' for none. */
export function nextTitle(rows, titleId, direction) {
  const titles = barTitles(rows).filter((title) => !title.separator && title.enabled);
  if (!titles.length) return '';
  const at = titles.findIndex((title) => title.id === text(titleId));
  if (at < 0) return titles[direction < 0 ? titles.length - 1 : 0].id;
  return titles[(at + (direction < 0 ? -1 : 1) + titles.length) % titles.length].id;
}

/** The rows a new Menu Bar starts with: enough to see a bar, a menu, a separator and a submenu. */
export function starterBarRows() {
  const row = (fields) => ({ hint: '', shortcut: '', icon: '', iconName: '', action: 'none', target: '', value: '', run: '', enabled: true, danger: false, parent: '', ...fields });
  return [
    row({ id: 'file', label: 'File' }),
    row({ id: 'new', label: 'New', shortcut: 'Alt+N', parent: 'file' }),
    row({ id: 'open', label: 'Open…', parent: 'file' }),
    { id: 'sep1', separator: true, parent: 'file' },
    row({ id: 'recent', label: 'Recent', parent: 'file' }),
    row({ id: 'recent1', label: 'First patch', parent: 'recent' }),
    row({ id: 'edit', label: 'Edit' }),
    row({ id: 'undo', label: 'Undo', parent: 'edit' }),
    row({ id: 'redo', label: 'Redo', parent: 'edit' }),
    row({ id: 'help', label: 'Help' }),
  ];
}
