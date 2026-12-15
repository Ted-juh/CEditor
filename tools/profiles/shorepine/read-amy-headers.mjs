// read-amy-headers.mjs — AMY's amy/headers.py (text) -> the default AMYboard patch's MIDI CC
// mappings as printed, decided nothing.
//
// headers.py generates the firmware's patch table. The AMYboard's default synth (patch 257) gets
// its controllers from one list in it, `amyboard_patch_cc_defs`: a line each, an `ic` wire command
// in quotes and what it controls in a comment:
//
//     'ic74,1,20,8000,0,i%iv0F%vZ',                      # VCF freq
//
// AMY's docs/api.md gives the fields of `ic`: C,L,N,X,O,CMD — the controller, whether the mapping
// is logarithmic, the values the controller's 0 and 127 come to, an offset, and the wire command run
// with the mapped value. CMD may hold commas of its own, so it is everything after the fifth.

const LIST = /^(\w+)\s*=\s*\[\s*$/;
const ROW = /^\s*'ic(\d+),([01]),([^,']*),([^,']*),([^,']*),([^']*)'\s*,?\s*#\s*(.*?)\s*$/;

/** The rows of the list called `name`: [{ line, cc, log, min, max, offset, command, name }], as printed. */
export function readCcDefs(text, name) {
  const lines = text.split(/\r?\n/);
  const start = lines.findIndex((l) => LIST.exec(l)?.[1] === name);
  if (start < 0) return [];
  const rows = [];
  for (let i = start + 1; i < lines.length && !/^\s*\]/.test(lines[i]); i++) {
    const m = ROW.exec(lines[i]);
    if (!m) continue;
    rows.push({ line: i + 1, cc: m[1], log: m[2], min: m[3], max: m[4], offset: m[5], command: m[6], name: m[7] });
  }
  return rows;
}
