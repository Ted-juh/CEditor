/**
 * Picking several notes at once, the same in the piano roll, on the drum grid and for chord boxes:
 * a box round them, then move, copy, paste, repeat or delete. The editor tells what its notes are
 * and how they are written (its `sheet`); this keeps which ones are picked.
 *
 * sheet: { kind, id(), notes(), fits(note), perBeat(pitch), row(pitch), x(note), base(),
 *          build(steps, remove, put), show(steps), send(steps, from), rise?(up, far), at?, key? }
 * note:  { index, pitch, length, step }. What `pitch` is, is the sheet's business: a drum's row.
 */
export const picking = $state({ tool: 'draw', clip: null, notice: '' });
/** The editors on the page, for a paste that is asked for in the song above them. */
const open = new Set();
export function pasteNotes() {
  const editor = [...open].find((picks) => picks.sheet.kind === picking.clip?.kind);
  if (editor) editor.paste();
  return !!editor;
}

const NAMES = { notes: 'Notes', drums: 'Drum steps', chords: 'Chords' };
const keyOf = (note) => `${note.index}/${note.pitch}`;
const towardZero = (n) => n - Math.sign(n);

export class NotePicks {
  keys = $state([]);
  box = $state(null);          // { x0, x1, y0, y1 }: across 0..1, down in rows
  spot = $state(-1);           // where a paste goes: the empty place that was clicked last
  #drag = null;

  constructor(sheet) { this.sheet = sheet; }
  /** For an $effect: this editor is on the page until the function it returns is called. */
  register() { open.add(this); return () => open.delete(this); }

  get dragging() { return !!this.#drag; }
  has(note) { return this.keys.includes(this.#key(note)); }
  #key(note) { return (this.sheet.key ?? keyOf)(note); }
  picked() { return this.sheet.notes().filter((note) => this.has(note)); }
  get count() { return this.picked().length; }
  clear() { this.keys = []; this.box = null; this.spot = -1; }

  // ---- the pointer: `at` is { x 0..1, column, row, pitch }, `hit` the note under it ------------
  /** Whether a press is for picking; when not, the editor draws with it. */
  down(event, at, hit) {
    picking.notice = '';
    const more = event.ctrlKey || event.metaKey;
    const group = hit && this.keys.length > 1 && this.has(hit);
    if (picking.tool === 'draw' && !event.shiftKey && !group) { this.clear(); return false; }
    const before = this.keys;
    this.spot = -1;
    if (event.shiftKey || !hit) {
      this.keys = event.shiftKey || more ? before : [];
      this.#drag = { kind: 'box', at, hit, before: this.keys, x: event.clientX, y: event.clientY };
      return true;
    }
    const had = this.has(hit);
    if (!had) this.keys = more ? [...before, this.#key(hit)] : [this.#key(hit)];
    this.#drag = { kind: hit.edge ? 'length' : 'move', at, hit, had, more, from: this.sheet.base(), notes: this.picked(), x: event.clientX, y: event.clientY };
    this.sheet.hear?.([hit]);
    return true;
  }

  move(event, at) {
    const drag = this.#drag;
    if (!drag) return false;
    if (!drag.moved && Math.hypot(event.clientX - drag.x, event.clientY - drag.y) < 4) return true;
    drag.moved = true;
    if (drag.kind === 'box') {
      const box = { x0: Math.min(drag.at.x, at.x), x1: Math.max(drag.at.x, at.x), y0: Math.min(drag.at.row, at.row), y1: Math.max(drag.at.row, at.row) };
      this.box = box;
      const inside = this.sheet.notes().filter((note) => {
        const [from, to] = this.sheet.x(note), row = this.sheet.row(note.pitch);
        return to > box.x0 && from < box.x1 && row + 1 > box.y0 && row < box.y1;
      }).map((note) => this.#key(note));
      this.keys = [...new Set([...drag.before, ...inside])];
    } else if (drag.kind === 'length') {
      const by = Math.round(at.column - drag.at.column);
      drag.put = drag.notes.map((note) => ({ ...note, length: Math.max(1, Math.round(note.length) + by) }));
      this.#preview(drag, drag.notes);
    } else {
      drag.put = this.#shifted(drag.notes, Math.round(at.column - drag.at.column), at.pitch - drag.at.pitch);
      this.#preview(drag, event.ctrlKey || event.metaKey ? [] : drag.notes);
    }
    return true;
  }
  #preview(drag, remove) {
    drag.next = this.sheet.build(drag.from, remove, drag.put);
    this.sheet.show(drag.next);
    this.keys = drag.put.map((note) => this.#key(note));
  }

  up(event) {
    const drag = this.#drag;
    if (!drag) return false;
    this.#drag = null;
    this.box = null;
    if (event.type === 'pointercancel') { if (drag.from) this.sheet.show(null); return true; }
    if (drag.moved) { if (drag.next) this.sheet.send(drag.next, drag.from); return true; }
    const own = drag.hit && this.#key(drag.hit);
    if (drag.kind === 'box') {
      if (own) this.keys = this.keys.includes(own) ? this.keys.filter((key) => key !== own) : [...this.keys, own];
      else this.spot = Math.floor(drag.at.column);
    } else if (drag.more) { if (drag.had) this.keys = this.keys.filter((key) => key !== own); }
    else this.keys = [own];
    return true;
  }

  // ---- the keys --------------------------------------------------------------------------------
  /** Whether the key was for the notes. */
  key(event) {
    if (event.altKey) return false;
    const far = event.shiftKey;
    const rise = (up) => this.sheet.rise?.(up, far) ?? up * (far ? 12 : 1);
    const does = event.ctrlKey || event.metaKey
      ? { a: () => this.all(), c: () => this.copy(), x: () => this.cut(), v: () => this.paste(), d: () => this.repeat() }[event.key.toLowerCase()]
      : this.keys.length && { Delete: () => this.remove(), Backspace: () => this.remove(), Escape: () => this.clear(),
          ArrowLeft: () => this.shift(-1, 0, far), ArrowRight: () => this.shift(1, 0, far),
          ArrowUp: () => this.shift(0, rise(1)), ArrowDown: () => this.shift(0, rise(-1)) }[event.key];
    if (!does) return false;
    event.preventDefault();
    event.stopPropagation();
    picking.notice = '';
    does();
    return true;
  }

  all() { this.keys = this.sheet.notes().map((note) => this.#key(note)); }
  #edit(remove, put) {
    const from = this.sheet.base();
    this.sheet.send(this.sheet.build(from, remove, put), from);
    this.keys = put.map((note) => this.#key(note));
  }
  /** As far as they all fit. */
  #shifted(notes, by, rise) {
    const all = (b, r) => notes.every((note) => this.sheet.fits({ ...note, index: note.index + b, pitch: note.pitch + r }));
    while (rise && !all(0, rise)) rise = towardZero(rise);
    while (by && !all(by, rise)) by = towardZero(by);
    return notes.map((note) => ({ ...note, index: note.index + by, pitch: note.pitch + rise }));
  }
  shift(by, rise, far = false) {
    const notes = this.picked();
    if (!notes.length) return;
    const put = this.#shifted(notes, far ? by * this.sheet.perBeat(notes[0].pitch) : by, rise);
    if (put.every((note, i) => note.index === notes[i].index && note.pitch === notes[i].pitch)) return;
    this.sheet.hear?.(put.slice(0, 1));
    this.#edit(notes, put);
  }
  remove() { const notes = this.picked(); if (notes.length) this.#edit(notes, []); }

  /** In beats, so they land right on a grid with other steps. */
  #taken() {
    const notes = this.picked().map((note) => {
      const perBeat = this.sheet.perBeat(note.pitch);
      return { ...note, beat: note.index / perBeat, beats: note.length / perBeat };
    });
    if (!notes.length) return null;
    const start = Math.min(...notes.map((n) => n.beat)), end = Math.max(...notes.map((n) => n.beat + n.beats));
    // They repeat on a whole beat, unless they are shorter than one.
    const step = 1 / this.sheet.perBeat(notes[0].pitch);
    const span = end - start < 1 - 1e-6 ? Math.ceil((end - start) / step - 1e-6) * step : Math.ceil(end - start - 1e-6);
    return { kind: this.sheet.kind, from: this.sheet.id(), start, span, notes: $state.snapshot(notes) };
  }
  copy() { const clip = this.#taken(); if (clip) picking.clip = clip; return !!clip; }
  cut() { if (this.copy()) { picking.clip.cut = true; this.remove(); } }
  repeat() {
    const clip = this.#taken();
    if (clip) this.#put(clip, clip.start + clip.span);
  }
  /** At the place that was clicked; else after the ones copied here, or where they were in their own block. */
  paste() {
    const { clip } = picking;
    if (!clip) return;
    if (clip.kind !== this.sheet.kind) { picking.notice = `${NAMES[clip.kind] ?? 'Blocks'} cannot be pasted here.`; return; }
    const here = clip.from === this.sheet.id();
    const at = this.spot >= 0 ? this.spot / this.sheet.perBeat(clip.notes[0].pitch) : here && !clip.cut ? clip.start + clip.span : clip.start;
    if (this.#put(clip, at)) { Object.assign(clip, { start: at, from: this.sheet.id(), cut: false }); this.spot = -1; }
  }
  #put(clip, at) {
    const put = clip.notes.map((note) => {
      const own = this.sheet.at?.(note) ?? note;
      const perBeat = this.sheet.perBeat(own.pitch);
      return { ...own, index: Math.round((at + note.beat - Math.min(...clip.notes.map((n) => n.beat))) * perBeat), length: note.beats * perBeat };
    }).filter((note) => this.sheet.fits(note));
    if (!put.length) { picking.notice = 'There is no room for them here. Click an empty place with Select, or make the block longer.'; return false; }
    if (put.length < clip.notes.length) picking.notice = `${clip.notes.length - put.length} did not fit in this block.`;
    this.#edit([], put);
    return true;
  }
}
