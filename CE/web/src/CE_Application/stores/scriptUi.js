// scriptUi.js — what a script has told the person using the panel, and what it has asked them.
//
// Three lifetimes, deliberately different. A NOTIFICATION is an event: it appears, it expires, it
// is gone. A STATUS is a state: it stays until the script changes or clears it. A DIALOG is a
// QUESTION: it stays until it is answered, and answering it runs a callback. Collapsing any two of
// them would mean either a state that vanishes, an event that never does, or a question nobody
// can answer.
//
// Panel view only, and nothing here is persisted — a message shown to somebody is not part of the
// document, the same rule drawings and generated controls follow.

import { writable, get } from 'svelte/store';

/** Live notifications, newest last: [{ id, message, kind, expiresAt }] */
export const scriptNotifications = writable([]);

/** The script-set status line: { message, kind }. `message` is '' when nothing has set one.
 *  `kind` matches a notification's, because a state can be a warning too — a status saying
 *  "Device not responding" in the same grey as "Ready" is a warning nobody sees. */
export const scriptStatus = writable({ message: '', kind: 'info' });

const KINDS = new Set(['info', 'warn', 'error']);
/** A kind as a script wrote it, in any case: "Warn" is "warn". null when it is none of the three. */
const kindOf = (kind) => {
  const word = typeof kind === 'string' ? kind.trim().toLowerCase() : '';
  return KINDS.has(word) ? word : null;
};
let nextId = 1;

/** Add a notification. `duration` is how long it lives; 0 or less means until dismissed. */
export function notify(message, { kind = 'info', duration = 3000 } = {}) {
  const text = String(message ?? '').trim();
  if (!text) return null;
  const id = nextId++;
  const ms = Number(duration);
  const entry = {
    id,
    message: text,
    kind: kindOf(kind) ?? 'info',
    expiresAt: Number.isFinite(ms) && ms > 0 ? Date.now() + ms : null,
    // When it was last (re)set, so update() can give a timed message the rest of its life back
    // rather than guessing how long it originally had.
    setAt: Date.now(),
  };
  scriptNotifications.update((list) => [...list, entry]);
  return id;
}

/** Take a message back. No id at all clears every one — "stop saying things" is a real request,
 *  and making a script remember six ids to make it would be busywork. Returns how many went. */
export function dismissNotification(id) {
  let removed = 0;
  scriptNotifications.update((list) => {
    const keep = id == null ? [] : list.filter((n) => n.id !== id);
    removed = list.length - keep.length;
    return keep;
  });
  return removed;
}

/**
 * Replace a LIVE notification's text, in place.
 *
 * This is what makes progress possible. Without it, "Sending dump… 40%" means dismissing and
 * re-notifying, which flickers and moves the toast to the bottom of the stack every time — so in
 * practice people stack ten toasts instead. Updating restarts the expiry too: a message that just
 * changed has just become relevant again.
 *
 * Returns false when that notification is already gone, which is how a script knows its progress
 * message was dismissed by hand and it should stop updating it.
 */
export function updateNotification(id, message, { kind, duration } = {}) {
  const text = String(message ?? '').trim();
  if (!text) return false;
  let found = false;
  scriptNotifications.update((list) => list.map((n) => {
    if (n.id !== id) return n;
    found = true;
    const ms = duration === undefined ? null : Number(duration);
    return {
      ...n,
      message: text,
      kind: kindOf(kind) ?? n.kind,
      expiresAt: ms === null
        // No duration given: keep a sticky message sticky, and give a timed one its full life back.
        ? (n.expiresAt == null ? null : Date.now() + Math.max(0, n.expiresAt - (n.setAt ?? Date.now())))
        : (Number.isFinite(ms) && ms > 0 ? Date.now() + ms : null),
      setAt: Date.now(),
    };
  }));
  return found;
}

/** Drop everything that has outlived its duration. Driven by whoever renders the toasts. */
export function expireNotifications(now = Date.now()) {
  scriptNotifications.update((list) => list.filter((n) => n.expiresAt == null || n.expiresAt > now));
}

export function setStatus(message, { kind = 'info' } = {}) {
  const text = String(message ?? '').trim();
  scriptStatus.set({ message: text, kind: text ? (kindOf(kind) ?? 'info') : 'info' });
}

/* ------------------------------------------------------------------------------ dialogs */
// One at a time, and never queued. A queue would let a script in a loop stack a hundred modals in
// front of somebody with no way out; refusing the second call leaves the script to decide what to
// do about it, which is the only party that knows.
//
// The callback is the answer, and it runs EXACTLY ONCE — on a choice, on a dismissal, or on panel
// teardown. "Exactly once" is the whole contract: a script that opens a dialog and cleans up in the
// callback must never be left holding cleanup that will not happen.

/** The open dialog, or null: { id, ask, title, message, buttons, kind, default, value, placeholder,
 *  items, multiple }. `ask` is "choice" | "text" | "list" — the SHAPE of the question, which is what
 *  decides whether the answer is a label, a string, or a selection. */
export const scriptDialog = writable(null);

// Held outside the store on purpose — a function is not view state, and putting it in a store that
// a component reads makes it far too easy to serialise or clone it by accident.
let pending = null;   // { id, onChoice, answered }

/**
 * Open a dialog. Returns its id, or null when there is already one open.
 *
 * `ask` is the SHAPE of the question, and the shape decides what the answer is:
 *   · "choice" — buttons. The answer is the chosen LABEL. (The original, and the default.)
 *   · "text"   — a field. The answer is the STRING, which is what the app itself uses the
 *                browser's prompt() for when it renames a note.
 *   · "list"   — a picker. The answer is the chosen ITEM, or a LIST of them when `multiple`.
 *
 * Three shapes rather than three verbs' worth of machinery: one dialog is open at a time whatever
 * it is asking, one callback contract, one teardown. `onChoice` is called with the answer, or
 * undefined for a dismissal — the same "exactly once" promise as before.
 */
export function openDialog(opts, onChoice) {
  if (pending) return null;
  const o = opts && typeof opts === 'object' ? opts : {};
  const ask = ['choice', 'text', 'list'].includes(o.ask) ? o.ask : 'choice';
  const buttons = (Array.isArray(o.buttons) ? o.buttons : [])
    .map((b) => String(b ?? '').trim()).filter(Boolean);
  const items = (Array.isArray(o.items) ? o.items : [])
    .map((i) => String(i ?? '').trim()).filter(Boolean);
  const title = String(o.title ?? '').trim();
  const message = String(o.message ?? '').trim();
  if (!title && !message) return null;   // a dialog asking nothing is a modal with no question
  // …and a list with nothing in it is a picker with nothing to pick, which is the same mistake.
  if (ask === 'list' && !items.length) return null;

  // Text and list dialogs need a way to say "yes" and a way to say "no", and those are not the
  // question — so they get a fixed pair rather than the caller's buttons. One less thing to get
  // wrong, and it keeps Escape/backdrop meaning the same thing in all three shapes.
  const settle = ask === 'choice'
    ? (buttons.length ? buttons : ['OK'])
    : [String(o.accept ?? 'OK').trim() || 'OK', String(o.cancel ?? 'Cancel').trim() || 'Cancel'];

  const id = nextId++;
  pending = { id, onChoice: typeof onChoice === 'function' ? onChoice : null, answered: false };
  scriptDialog.set({
    id,
    ask,
    title: title || message,
    message: title ? message : '',
    buttons: settle,
    kind: kindOf(o.kind) ?? 'info',
    default: settle.includes(o.default) ? o.default : settle[0],
    value: String(o.value ?? ''),
    placeholder: String(o.placeholder ?? ''),
    items,
    multiple: ask === 'list' && o.multiple === true,
    // Which item starts selected. A name rather than an index, because the caller gave names.
    selected: ask === 'list' && items.includes(o.default) ? o.default : (items[0] ?? ''),
  });
  return id;
}

/**
 * Settle the open dialog. `label` is the chosen button, or undefined for a dismissal.
 * Safe to call twice: the second call does nothing, so a click racing a teardown cannot
 * answer the same question twice.
 */
export function answerDialog(label) {
  const p = pending;
  if (!p || p.answered) return false;
  p.answered = true;
  pending = null;
  scriptDialog.set(null);
  // Cleared BEFORE the callback runs, so a callback that opens another dialog gets to.
  //
  // An array survives as an array: a `multiple` list answers with a SELECTION, and String()-ing it
  // would hand the script "a,b" — a string that looks like an answer and cannot be indexed. Every
  // other shape answers with one string, which is the contract a button label always had.
  const answer = label == null ? undefined
    : (Array.isArray(label) ? label.map((v) => String(v)) : String(label));
  if (p.onChoice) p.onChoice(answer);
  return true;
}

/* -------------------------------------------------------------------------------- menus */
// A menu is a question too, with one difference from a dialog: it is not modal, so a second one
// REPLACES the first instead of being refused. A menu under the pointer that would not open
// because another was still up somewhere is a click that did nothing. The one it replaces is
// answered with nothing first, so "exactly once" holds for menus as it does for dialogs.

/** The open menu, or null: { id, title, width, density, accent, at, owner, keyboard, press, items }. `at` is { x, y } in the panel's own
 *  coordinates, or { controlId } for a menu that drops down under a control. An item is
 *  { separator: true } or { id, label, checked, enabled, hint, icon, danger, path, items }. */
export const scriptMenu = writable(null);

export const MENU_MAX_ROWS = 500;
export const MENU_MAX_DEPTH = 3;
/** How tall a menu's rows are (utils/menuModel.js: MENU_DENSITIES). */
export const MENU_ROW_SIZES = ['compact', 'normal', 'roomy'];

let pendingMenu = null;   // { id, onPick, answered }

// Where the pointer last was on the panel, in the panel's coordinates: where a menu opens when
// its script does not say. The surface showing the panel keeps it current.
let pointerAt = { x: 0, y: 0 };
export function noteMenuPointer(x, y) {
  if (Number.isFinite(x) && Number.isFinite(y)) pointerAt = { x, y };
}

const isTable = (value) => !!value && typeof value === 'object' && !Array.isArray(value);
const textOf = (value) => (value == null ? '' : String(value).trim());

/**
 * A script's rows as the menu draws them. Returns { items, rows } or { problem }.
 *
 * A row is text ("Bank A") or a table. What cannot be a row is a mistake worth a word rather than a
 * row quietly missing: a script that builds its menu from a list would otherwise ship a menu one
 * entry short. Separators at the top, at the bottom and doubled are dropped without one; they are
 * what a loop that adds "a separator, then a group" leaves behind.
 */
export function normalizeMenuItems(list, depth = 1, path = [], most = MENU_MAX_DEPTH) {
  if (!Array.isArray(list)) return { problem: 'the items are not a list' };
  if (depth > most) return { problem: `a submenu is ${depth} levels down, and ${most} is the most` };
  const items = [];
  let rows = 0;
  for (const raw of list) {
    if (isTable(raw) && raw.separator === true) {
      if (items.length && !items.at(-1).separator) items.push({ separator: true });
      continue;
    }
    const table = isTable(raw);
    if (!table && (raw == null || typeof raw === 'object' || typeof raw === 'function')) {
      return { problem: 'a row is neither text nor a table' };
    }
    const label = textOf(table ? raw.label : raw);
    if (!label) return { problem: 'a row has no label' };
    const id = table && textOf(raw.id) ? textOf(raw.id) : label;
    const item = {
      id,
      label,
      checked: table && raw.checked === true,
      enabled: !(table && raw.enabled === false),
      hint: table ? textOf(raw.hint) : '',
      // An icon by its name or id in the icon library; the menu looks it up when it draws the row.
      icon: table ? textOf(raw.icon) : '',
      danger: table && textOf(raw.kind).toLowerCase() === 'danger',
      path: [...path, id],
      items: null,
    };
    rows += 1;
    if (table && raw.items != null) {
      const inner = normalizeMenuItems(raw.items, depth + 1, item.path, most);
      if (inner.problem) return inner;
      // A submenu with nothing in it cannot be opened or picked: a row that only looks alive.
      if (!inner.items.length) item.enabled = false;
      item.items = inner.items;
      rows += inner.rows;
    }
    items.push(item);
  }
  while (items.length && items.at(-1).separator) items.pop();
  if (rows > MENU_MAX_ROWS) return { problem: `it has ${rows} rows, and ${MENU_MAX_ROWS} is the most` };
  return { items, rows };
}

/**
 * Open a menu. Returns { id } or { problem }; a problem means nothing was opened and nothing was
 * replaced. `opts.at` arrives resolved by the caller: { x, y }, { controlId } or nothing, which is
 * where the pointer last was.
 */
export function openMenu(opts, onPick, { levels = MENU_MAX_DEPTH } = {}) {
  const o = isTable(opts) ? opts : {};
  // `levels` is the surface's to give, not a script's: a Menu Bar's "»" hangs whole menus under
  // the titles that did not fit, which is one level more than any menu a script may ask for.
  const read = normalizeMenuItems(o.items, 1, [], levels);
  if (read.problem) return { problem: read.problem };
  if (!read.items.length) return { problem: 'it has no rows' };
  answerMenu(undefined);
  const id = nextId++;
  pendingMenu = { id, onPick: typeof onPick === 'function' ? onPick : null, answered: false };
  const width = Number(o.width);
  scriptMenu.set({
    id,
    title: textOf(o.title),
    width: Number.isFinite(width) && width > 0 ? width : 0,
    density: MENU_ROW_SIZES.includes(o.density) ? o.density : 'normal',
    // The lit row's colour as CSS reads it, '' for the menu's own. The caller has checked it.
    accent: textOf(o.accent),
    // Opened by a press that is still down: letting go over a row picks it.
    press: o.press === true,
    at: isTable(o.at) ? o.at : { ...pointerAt },
    // The control whose own menu this is (an authored menu), '' for one a script opened.
    owner: textOf(o.owner),
    // The title of a Menu Bar this menu hangs under, '' for a menu that is a whole control's.
    ownerPart: textOf(o.ownerPart),
    // Opened from the keyboard: the first row is lit, and the keyboard goes back to the owner.
    keyboard: o.keyboard === true,
    items: read.items,
  });
  return { id };
}

/**
 * Settle the open menu: `item` is the row picked, as the store holds it, or undefined when it was
 * closed without one. Safe to call twice, and with a row of a menu already gone (`menuId`).
 */
export function answerMenu(item, menuId) {
  const p = pendingMenu;
  if (!p || p.answered || (menuId != null && menuId !== p.id)) return false;
  p.answered = true;
  pendingMenu = null;
  lastClosedMenu = { owner: get(scriptMenu)?.owner ?? '', part: get(scriptMenu)?.ownerPart ?? '', at: nowMs() };
  scriptMenu.set(null);
  // Cleared before the callback runs, so a callback that opens another menu gets to.
  if (p.onPick) p.onPick(item ? { id: item.id, label: item.label, path: [...item.path] } : undefined);
  return true;
}

export function menuOpen() { return pendingMenu != null; }

// Whose menu closed last, and when. A press on a menu button whose menu is open closes it (any
// press outside a menu does), and the click that follows must not open it again.
const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
let lastClosedMenu = { owner: '', part: '', at: 0 };
export function lastMenuClosed() { return lastClosedMenu; }

/* What scripts have changed about the rows of authored menus while the panel runs (ce.ui.menuRow):
 * control name (lower case) -> Map(row id -> { label, hint, enabled, checked }). View state, as a
 * message is: it is gone with the panel and never written to the document. */
export const menuRowStates = writable(new Map());

export function setMenuRowState(controlName, rowId, patch) {
  const name = textOf(controlName).toLowerCase();
  const id = textOf(rowId);
  if (!name || !id) return false;
  menuRowStates.update((all) => {
    const next = new Map(all);
    const rows = new Map(next.get(name) ?? []);
    rows.set(id, { ...(rows.get(id) ?? {}), ...patch });
    next.set(name, rows);
    return next;
  });
  return true;
}

/** The row changes of one control, or null. */
export function menuRowStateOf(all, controlName) {
  return all?.get?.(textOf(controlName).toLowerCase()) ?? null;
}

/* A script asking for an authored menu to be opened (ce.ui.menuOpen). The surface showing the
 * panel is what can open one, under the control it belongs to, so the request is left here for it:
 * { controlId, part, n }, `n` telling one request from the same one made again. */
export const menuOpenRequest = writable(null);
let menuOpenCount = 0;
export function requestMenuOpen(controlId, part = '') {
  menuOpenCount += 1;
  menuOpenRequest.set({ controlId: textOf(controlId), part: textOf(part), n: menuOpenCount });
}

/** Is a dialog on screen right now? Exposed to scripts through ce.ui.state(): dialog() returning
 *  false could mean "nobody to ask" or "one already open", and those want different handling. */
export function dialogOpen() { return pending != null; }

/** What is on screen, as a script sees it. One read rather than three, the same shape ce.time's
 *  timers() and ce.panel's entries() settled on. */
export function uiSnapshot() {
  const status = get(scriptStatus);
  return {
    status: status.message,
    statusKind: status.kind,
    notifications: get(scriptNotifications)
      .map((n) => ({ id: n.id, message: n.message, kind: n.kind, sticky: n.expiresAt == null })),
    dialog: pending != null,
    menu: pendingMenu != null,
  };
}

/** Panel teardown: a message about a panel that is gone is worse than no message. */
export function clearScriptUi() {
  scriptNotifications.set([]);
  scriptStatus.set({ message: '', kind: 'info' });
  // The open question is dismissed rather than dropped. A callback that never runs is the one
  // failure mode this API cannot afford — a script waiting on an answer would wait forever.
  answerDialog(undefined);
  answerMenu(undefined);
  menuRowStates.set(new Map());
  menuOpenRequest.set(null);
}

export function currentNotifications() { return get(scriptNotifications); }
