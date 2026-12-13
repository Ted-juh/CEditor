/**
 * The Menu Bar component in a real browser, in the real Player (utils/menuBarModel.js).
 *
 * One control with several titles, each dropping the panel's one menu under itself. On the
 * playerInbound harness's faked bridge, with the 'bar' panel: File (a row with an icon and a hint,
 * a row that sets a knob, a submenu), Edit (two rows a script answers), Panic (a title with no
 * rows, so a plain item) and Locked (greyed).
 *
 *   drawn      the bar is a menubar of four titles, the greyed one says so
 *   opens      a click on a title drops its menu under that title, the title lit and expanded; a
 *              second click closes it
 *   across     with a menu open, moving to the next title opens that one
 *   rows       a row sets a control and the script hears onMenuPick with the title in `menu` and at
 *              the head of `path`; a row in a submenu sets another control
 *   plain      a title with no rows runs its own action at a click, and opens nothing
 *   greyed     a greyed title does nothing
 *   keys       Tab reaches the bar; Right, Left, Home and End choose a title; Enter opens it with
 *              the first row lit; Left and Right go along the bar with a menu open; Escape gives
 *              the bar the keyboard back, the title still lit
 *   script     ce.ui.menuRow ticks a row, greys and renames another and renames a title, and says
 *              false for a row or a control that is not there; ce.ui.menuOpen opens a title's menu
 *              from a shortcut
 *   shortcut   a row's own key does what picking it does with the menu shut, and the row shows the
 *              key; a title's key opens its menu, or runs a plain title; a key under a greyed title
 *              does nothing; a key a script gave a row works the same; a title's key that its
 *              label cannot show is in a tip under it, for the pointer at rest and the keyboard
 *   press      a bar that opens on press: press a title, drag to a row, let go picks it; its
 *              titles sit at the right, and the lit row is in the bar's accent
 *   hover      a bar that opens on hover: resting on a title opens it, the next title takes over,
 *              and it closes after the pointer leaves both; its menus are as wide as it says
 *   set        under a control set the bar and its menus are the set's: a menu is a light sheet with
 *              dark text on a light set, its lit row in the set's accent, and the lit title too
 *   overflow   a bar too narrow for its titles shows those that fit and then "»", whose menu is the
 *              rest with their own menus under them; a row there does what it does on a wide bar
 *              and says the same to the script; Right goes from the last title to "»" and round; a
 *              hidden title's key opens its menu under "»"; a plain title in the list runs
 *   deep       three levels under "»" near the panel's edge: the third is over neither row that led
 *              to it and inside the panel, and its row is reached; a label longer than the menu
 *              travels on the lit row
 *   cut        a bar too narrow for its first title cuts it short, and its text travels while lit
 *
 * Run by `npm run test:browser` (after the scenery build, as playerInbound is).
 */
import { chromium } from 'playwright-core';
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '../dist-scenery');
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.png': 'image/png', '.wasm': 'application/wasm' };

const server = createServer(async (req, res) => {
  try {
    const body = await readFile(join(ROOT, decodeURIComponent(req.url.split('?')[0])));
    res.writeHead(200, { 'content-type': TYPES[extname(req.url)] ?? 'application/octet-stream' });
    res.end(body);
  } catch {
    res.writeHead(404);
    res.end('not found');
  }
});
await new Promise((resolve) => server.listen(0, resolve));

const executablePath = process.env.CHROMIUM_PATH ?? '/opt/pw-browsers/chromium-1194/chrome-linux/chrome';
const browser = await chromium.launch({ executablePath });
const page = await browser.newPage({ viewport: { width: 900, height: 700 } });
const errors = [];
page.on('pageerror', (e) => errors.push(String(e)));

const trace = () => page.evaluate(() => window.__player.trace());
async function until(check, what) {
  for (let n = 0; n < 100; n += 1) {
    if (await check()) return;
    await new Promise((r) => setTimeout(r, 50));
  }
  assert.fail(`${what}\n${(await trace()).join('\n')}`);
}
const count = async (line) => (await trace()).filter((l) => l === line).length;
const said = async (line) => (await count(line)) > 0;

/** The middle of a control, on the screen. */
const middleOf = (id) => page.evaluate((controlId) => {
  const box = document.querySelector(`[data-control-id="${controlId}"]`).getBoundingClientRect();
  return { x: box.left + box.width / 2, y: box.top + box.height / 2, left: box.left, right: box.right, bottom: box.bottom, width: box.width };
}, id);
/** The menu's levels as they are on screen: where each is, and what its rows say. */
const menu = () => page.evaluate(() => [...document.querySelectorAll('.script-menu.placed')].map((el) => {
  const box = el.getBoundingClientRect();
  return {
    left: box.left, top: box.top, right: box.right, bottom: box.bottom, width: box.width,
    title: el.querySelector('.menu-title')?.textContent ?? '',
    rows: [...el.querySelectorAll('.menu-row')].map((row) => ({
      id: row.dataset.id,
      label: row.querySelector('.label').textContent,
      hint: row.querySelector('.hint')?.textContent ?? '',
      ticked: row.getAttribute('aria-checked') === 'true',
      off: row.getAttribute('aria-disabled') === 'true',
      on: row.classList.contains('on'),
    })),
    rules: el.querySelectorAll('.menu-rule').length,
  };
}));
const surface = () => page.evaluate(() => {
  const box = document.querySelector('.panel-surface').getBoundingClientRect();
  return { left: box.left, top: box.top, right: box.right, bottom: box.bottom };
});
const rowPoint = (level, id) => page.evaluate(([l, rowId]) => {
  const row = document.querySelectorAll('.script-menu.placed')[l].querySelector(`.menu-row[data-id="${rowId}"]`);
  const box = row.getBoundingClientRect();
  return { x: box.left + box.width / 2, y: box.top + box.height / 2 };
}, [level, id]);
const rightClick = async (id) => {
  const at = await middleOf(id);
  await page.mouse.click(at.x, at.y, { button: 'right' });
  return at;
};
const shown = async (levels = 1) => until(async () => (await menu()).length === levels, `${levels} level(s) of the menu are on screen`);
const gone = async () => until(async () => (await menu()).length === 0, 'the menu is gone');


const pause = (ms) => new Promise((r) => setTimeout(r, ms));
const titleBox = (id) => page.evaluate((titleId) => {
  const el = document.querySelector(`[data-menubar-item="${titleId}"]`);
  if (!el) return null;
  const box = el.getBoundingClientRect();
  return {
    x: box.left + box.width / 2, y: box.top + box.height / 2, left: box.left, right: box.right, bottom: box.bottom,
    label: el.querySelector('.label').textContent, lit: el.classList.contains('lit'),
    expanded: el.getAttribute('aria-expanded'), off: el.getAttribute('aria-disabled') === 'true',
    popup: el.getAttribute('aria-haspopup'),
  };
}, id);
const titles = () => page.evaluate(() => [...document.querySelectorAll('[data-menubar-item]')].map((el) => el.querySelector('.label').textContent));
// A press within a tenth of a second of the one that closed a title's menu is taken for the same
// press, so a click waits as long as a hand would.
const clickTitle = async (id) => { await pause(160); const at = await titleBox(id); await page.mouse.click(at.x, at.y); return at; };
const pickRow = async (level, id) => { const at = await rowPoint(level, id); await page.mouse.click(at.x, at.y); };
const value = (id) => page.evaluate((controlId) => window.__player.value(controlId), id);
/** What Preview says about the bar's focus: its Focused state, and the keyboard's ring. */
const barFocus = () => page.evaluate(() => ({
  focused: window.__player.session('Bar')?.focused === true,
  ring: document.querySelector('[data-control-id="Bar"]').classList.contains('preview-keyboard-focus'),
}));
const focused = () => page.evaluate(() => document.activeElement?.getAttribute('data-control-id') ?? '');
async function load(variant) {
  await page.evaluate((v) => window.__player.load(v), variant);
  await page.waitForFunction(() => !!document.querySelector('[data-menubar-item="file"]'), null, { timeout: 30000 });
}

let failed = false;
try {
  await page.goto(`http://127.0.0.1:${server.address().port}/playerInbound.html`);
  await page.waitForFunction(() => !!window.__player, null, { timeout: 20000 });
  await load('bar');
  await until(() => said('BAR READY'), 'the scripts ran');

  // drawn
  assert.deepEqual(await titles(), ['File', 'Edit', 'Panic', 'Locked']);
  assert.equal(await page.evaluate(() => document.querySelector('[data-control-id="Bar"]').getAttribute('role')), 'menubar');
  assert.equal((await titleBox('file')).popup, 'menu');
  assert.equal((await titleBox('panic')).popup, null, 'a title with no rows promises no menu');
  assert.ok((await titleBox('locked')).off);
  assert.deepEqual(await page.evaluate(() => [...document.querySelectorAll('[data-menubar-item]')].map((el) => el.querySelector('.label u')?.textContent ?? '')), ['', 'E', 'P', ''],
    'a title whose key is Alt and a letter of its label has that letter underlined');
  console.log('PASS drawn');

  // opens
  let file = await clickTitle('file');
  await shown();
  let levels = await menu();
  assert.deepEqual(levels[0].rows.map((row) => row.label), ['New', 'Cutoff low', 'Recent']);
  assert.equal(levels[0].rows[0].hint, 'Ctrl+N');
  assert.equal(levels[0].rules, 1);
  assert.ok(Math.abs(levels[0].left - file.left) < 3 && levels[0].top >= file.bottom - 1 && levels[0].top < file.bottom + 8, 'the menu hangs under its title');
  assert.equal(await page.evaluate(() => !!document.querySelector('.script-menu.placed .menu-row[data-id="new"] .row-icon')), true, 'a row draws its icon');
  file = await titleBox('file');
  assert.ok(file.lit && file.expanded === 'true', 'the open title is lit and says it is expanded');
  await clickTitle('file');
  await gone();
  assert.equal((await titleBox('file')).expanded, 'false');
  console.log('PASS opens');

  // across
  await clickTitle('file');
  await shown();
  let edit = await titleBox('edit');
  await page.mouse.move(edit.x, edit.y, { steps: 4 });
  await until(async () => (await menu())[0]?.rows[0]?.id === 'sync', 'moving to Edit opened Edit');
  levels = await menu();
  assert.ok(Math.abs(levels[0].left - edit.left) < 3, 'under Edit');
  assert.ok((await titleBox('edit')).lit && !(await titleBox('file')).lit);
  file = await titleBox('file');
  await page.mouse.move(file.x, file.y, { steps: 4 });
  await until(async () => (await menu())[0]?.rows[0]?.id === 'new', 'and back to File');
  console.log('PASS across');

  // rows
  await pickRow(0, 'low');
  await gone();
  await until(async () => (await value('cutoff')) === 10, 'the row set the knob');
  await until(() => said('BAR file low file/low Cutoff low'), 'onMenuPick is told the title and the row');
  await clickTitle('file');
  await shown();
  let at = await rowPoint(0, 'recent');
  await page.mouse.move(at.x, at.y);
  await shown(2);
  await pickRow(1, 'first');
  await until(async () => (await value('tempo')) === 90, 'a row in a submenu set another knob');
  await until(() => said('BAR file first file/recent/first Tempo to 90'), 'with its whole path');
  console.log('PASS rows');

  // plain
  await clickTitle('panic');
  await until(() => said('PANIC panic'), 'a title with no rows ran its action');
  await until(() => said('BAR panic panic panic Panic'), 'and onMenuPick heard the title');
  assert.equal((await menu()).length, 0);
  console.log('PASS plain');

  // greyed
  await clickTitle('locked');
  await pause(250);
  assert.equal((await menu()).length, 0, 'a greyed title opens nothing');
  console.log('PASS greyed');

  // keys
  await page.mouse.move(700, 600);
  await page.evaluate(() => document.querySelector('[data-control-id="Bar"]').focus());
  await page.keyboard.press('ArrowRight');
  await until(async () => (await titleBox('file')).lit, 'Right lights the first title');
  await page.keyboard.press('ArrowRight');
  await until(async () => (await titleBox('edit')).lit, 'and the next');
  await page.keyboard.press('End');
  await until(async () => (await titleBox('panic')).lit, 'End goes to the last title that can be picked');
  await page.keyboard.press('ArrowRight');
  await until(async () => (await titleBox('file')).lit, 'Right goes round, past the greyed one');
  await page.keyboard.press('ArrowLeft');
  await until(async () => (await titleBox('panic')).lit, 'and Left back');
  await page.keyboard.press('Home');
  await until(async () => (await titleBox('file')).lit, 'Home goes to the first');
  await page.keyboard.press('Enter');
  await shown();
  levels = await menu();
  assert.deepEqual(levels[0].rows.map((row) => row.on), [true, false, false], 'the first row is lit');
  await page.keyboard.press('ArrowRight');
  await until(async () => (await menu())[0]?.rows[0]?.id === 'sync', 'Right at the top of a menu opens the next title');
  assert.ok((await menu())[0].rows[0].on);
  await page.keyboard.press('ArrowLeft');
  await until(async () => (await menu())[0]?.rows[0]?.id === 'new', 'Left the one before');
  await page.keyboard.press('Escape');
  await gone();
  assert.equal(await focused(), 'Bar', 'Escape gives the bar the keyboard back');
  // A bar the pointer was last on and the keys then worked is Focused, as a key on any control
  // makes it: the keys a bar takes for itself used to say nothing.
  assert.deepEqual(await barFocus(), { focused: true, ring: true }, 'and Preview says the keyboard is on it');
  await page.keyboard.press('ArrowRight');
  await until(async () => (await titleBox('edit')).lit, 'and the arrows carry on from the title that was open');
  await page.keyboard.press('ArrowDown');
  await shown();
  await page.keyboard.press('Escape');
  await gone();
  // A title the pointer opened leaves the bar unfocused; keys that then close its menu give the bar
  // the keyboard, and Preview says so.
  await page.evaluate(() => document.activeElement?.blur?.());
  await until(async () => !(await barFocus()).focused, 'a bar the focus left is not Focused');
  await clickTitle('file');
  await shown();
  assert.deepEqual(await barFocus(), { focused: false, ring: false }, 'a title the pointer opened is not the keyboard');
  await page.keyboard.press('ArrowDown');
  await page.keyboard.press('Escape');
  await gone();
  assert.equal(await focused(), 'Bar');
  await until(async () => (await barFocus()).focused, 'the keys that closed its menu give the bar the keyboard');
  assert.ok((await barFocus()).ring, 'with the ring');
  console.log('PASS keys');

  // script
  assert.ok(await said('NO ROW false') && await said('NO BAR false') && await said('NO TITLE false') && await said('NO MENU false'), 'what is not there is refused');
  await page.keyboard.press('Control+b');
  await until(() => said('OPEN true'), 'the shortcut asked for the menu');
  await shown();
  levels = await menu();
  assert.deepEqual(levels[0].rows.map((row) => [row.label, row.ticked, row.off]), [['Sync', false, false], ['Set tempo', false, false]]);
  assert.ok(levels[0].rows[0].on, 'a menu a script opened starts on its first row');
  await page.keyboard.press('Enter');
  await until(() => said('BAR edit sync edit/sync Sync'), 'the row was picked');
  await until(async () => (await titleBox('edit')).label === 'Edit*', 'the script renamed the title');
  await clickTitle('edit');
  await shown();
  levels = await menu();
  assert.deepEqual(levels[0].rows.map((row) => [row.label, row.ticked, row.off, row.hint]),
    [['Sync', true, false, 'Alt+S'], ['Tempo follows the host', false, true, 'sync']], 'the script ticked one row, and greyed and renamed the other');
  await pickRow(0, 'sync');
  await until(async () => (await titleBox('edit')).label === 'Edit', 'and put it all back');
  await clickTitle('edit');
  await shown();
  assert.deepEqual((await menu())[0].rows.map((row) => [row.label, row.ticked, row.off]), [['Sync', false, false], ['Set tempo', false, false]]);
  await page.keyboard.press('Escape');
  await gone();
  console.log('PASS script');

  // shortcut
  await clickTitle('file');
  await shown();
  assert.equal((await menu())[0].rows[1].hint, 'Alt+L', 'a row shows its key where a hint goes');
  await page.keyboard.press('Escape');
  await gone();
  await page.evaluate(() => window.__player.cc('B0 66 40'));
  await until(async () => (await value('cutoff')) !== 10, 'the knob was moved off 10');
  const before = await count('BAR file low file/low Cutoff low');
  await page.keyboard.press('Alt+l');
  await until(async () => (await value('cutoff')) === 10, 'the row\'s key set the knob');
  await until(async () => (await count('BAR file low file/low Cutoff low')) === before + 1, 'and onMenuPick heard it as a pick');
  assert.equal((await menu()).length, 0, 'with no menu opened');
  await page.keyboard.press('Alt+e');
  await until(async () => (await menu())[0]?.rows[0]?.id === 'sync', 'a title\'s key opens its menu');
  assert.ok((await menu())[0].rows[0].on, 'first row lit');
  await page.keyboard.press('Escape');
  await gone();
  const panics = await count('PANIC panic');
  await page.keyboard.press('Alt+p');
  await until(async () => (await count('PANIC panic')) === panics + 1, 'a plain title\'s key runs it');
  // A key a script gave a row (ce.ui.menuRow, shortcut) is the row's as one written on it is.
  assert.ok(await said('KEYED true'));
  await page.keyboard.press('Alt+t');
  await until(() => said('BAR edit tempoRow edit/tempoRow Set tempo'), 'a key a script gave a row picks it');
  await page.keyboard.press('Alt+k');
  await pause(200);
  assert.ok(!(await trace()).some((line) => line.includes('never')), 'a key under a greyed title does nothing');
  // A title's key that is no letter of its label cannot be underlined there, so a tip under the
  // title says it once the pointer has rested there; a title whose key is underlined has none.
  const tip = () => page.evaluate(() => { const el = document.querySelector('.bar-tip'); if (!el) return null; const box = el.getBoundingClientRect(); return { text: [...el.children].map((c) => c.textContent), top: box.top, left: box.left }; });
  const overTitle = async (id) => { const at = await titleBox(id); await page.mouse.move(at.x, at.y, { steps: 2 }); return at; };
  // (The keyboard is still on Panic from its key above, and the lit title is the one a tip is for.)
  await page.focus('[data-control-id="Bar"]');
  await page.keyboard.press('Escape');
  const fileAt = await overTitle('file');
  assert.equal(await tip(), null, 'not at once');
  await until(async () => !!(await tip()), 'the tip comes when the pointer has rested');
  const shownTip = await tip();
  assert.deepEqual(shownTip.text, ['File', 'Alt+1']);
  assert.ok(shownTip.top >= fileAt.bottom && Math.abs(shownTip.left - fileAt.left) < 3, 'under its title');
  await overTitle('edit');
  await pause(700);
  assert.equal(await tip(), null, 'Edit shows Alt+E in its label');
  // The keyboard gets it too, at once; and an open menu has none.
  await page.focus('[data-control-id="Bar"]');
  await page.keyboard.press('Home');
  await until(async () => (await tip())?.text[1] === 'Alt+1', 'the keyboard on File shows its key');
  await page.keyboard.press('Enter');
  await shown();
  assert.equal(await tip(), null, 'no tip over an open menu');
  await page.keyboard.press('Escape');
  await gone();
  await page.keyboard.press('Escape');
  console.log('PASS shortcut');

  // press
  await load('barPress');
  const bar = await middleOf('Bar');
  let locked = await titleBox('locked');
  assert.ok(Math.abs(locked.right - bar.right) < 6, 'titles aligned right end at the bar\'s right edge');
  file = await titleBox('file');
  await page.mouse.move(file.x, file.y);
  await page.mouse.down();
  await shown();
  at = await rowPoint(0, 'low');
  await page.mouse.move(at.x, at.y, { steps: 5 });
  await until(async () => (await menu())[0].rows[1].on, 'the row under the dragged pointer is lit');
  const litColour = await page.evaluate(() => getComputedStyle(document.querySelector('.script-menu.placed .menu-row.on')).backgroundColor);
  assert.match(litColour, /224[, ]+160[, ]+48|0\.878/, `in the bar's accent (${litColour})`);
  assert.ok(await page.evaluate(() => document.querySelector('.script-menu.placed').classList.contains('roomy')), 'and its rows are roomy');
  await page.mouse.up();
  await gone();
  await until(async () => (await value('cutoff')) === 10, 'letting go over the row picked it');
  console.log('PASS press');

  // hover
  await load('barHover');
  await page.mouse.move(700, 600);
  file = await titleBox('file');
  await page.mouse.move(file.x, file.y, { steps: 3 });
  await shown();
  assert.ok(Math.abs((await menu())[0].width - 240) < 2, 'the menu is as wide as the bar says');
  edit = await titleBox('edit');
  await page.mouse.move(edit.x, edit.y, { steps: 3 });
  await until(async () => (await menu())[0]?.rows[0]?.id === 'sync', 'the next title takes over');
  at = await rowPoint(0, 'tempoRow');
  await page.mouse.move(at.x, at.y, { steps: 6 });
  await pause(500);
  assert.equal((await menu()).length, 1, 'it stays while the pointer is in the menu');
  await page.mouse.move(700, 600, { steps: 4 });
  await gone();
  console.log('PASS hover');

  // set
  const sheet = () => page.evaluate(() => {
    const el = document.querySelector('.script-menu.placed');
    const style = getComputedStyle(el);
    const lit = el.querySelector('.menu-row.on');
    const rgb = (text) => (text.match(/[\d.]+/g) ?? []).slice(0, 3).map(Number);
    return { themed: el.dataset.themed ?? '', bg: rgb(style.backgroundColor), text: rgb(style.color), lit: lit ? getComputedStyle(lit).backgroundColor : '' };
  });
  await page.mouse.move(700, 600);
  await clickTitle('file');
  await shown();
  const own = await sheet();
  assert.equal(own.themed, '', 'with no set to say otherwise a menu keeps its own look');
  assert.deepEqual(own.bg, [32, 32, 32]);
  await page.keyboard.press('Escape');
  await gone();
  await load('barSet');
  await clickTitle('file');
  await shown();
  await page.keyboard.press('ArrowDown');
  await until(async () => (await menu())[0].rows.some((entry) => entry.on), 'a row is lit');
  const themed = await sheet();
  const luma = ([r, g, b]) => r * 0.2126 + g * 0.7152 + b * 0.0722;
  assert.equal(themed.themed, 'light', 'Tolex\'s cream field makes a light sheet');
  assert.ok(luma(themed.bg) > 180 && luma(themed.text) < 80, `light sheet, dark text (${themed.bg} / ${themed.text})`);
  // The lit row is a mix, which the browser reports as color(srgb r g b / a) with channels 0 to 1.
  const [r, g, b] = (themed.lit.replace(/^color\(srgb/, '').match(/[\d.]+/g) ?? []).map(Number).map((c) => (/^color\(srgb/.test(themed.lit) ? c * 255 : c));
  assert.ok(r > g + 40 && r > b + 40, `the lit row is in the set's red accent, not the menu's blue (${themed.lit})`);
  const litTitle = await page.evaluate(() => getComputedStyle(document.querySelector('[data-menubar-item="file"]')).backgroundColor.match(/[\d.]+/g).map(Number));
  assert.ok(litTitle[0] > litTitle[2] + 60, `and so is the lit title (${litTitle})`);
  await page.keyboard.press('Escape');
  await gone();
  console.log('PASS set');

  {
  // overflow
  const MORE = '\u0001more';
  await load('barNarrow');
  await until(() => said('BAR READY'), 'the scripts ran');
  await until(async () => (await titles()).length === 2, 'the bar settled on what fits');
  assert.deepEqual(await titles(), ['File', '»'], 'File fits; the rest are under »');
  const whole = await middleOf('Bar');
  const moreBox = await titleBox(MORE);
  assert.ok(moreBox.right <= whole.right + 0.5, '» is inside the bar');
  assert.equal(moreBox.popup, 'menu');
  await clickTitle(MORE);
  await shown();
  assert.deepEqual((await menu())[0].rows.map((entry) => [entry.id, entry.off, entry.hint]), [['edit', false, 'Alt+E'], ['panic', false, 'Alt+P'], ['locked', true, '']], 'the titles that did not fit, with their keys, the greyed one greyed');
  assert.equal((await titleBox(MORE)).lit, true);
  const heard = await count('BAR edit sync edit/sync Sync');
  const editRow = await rowPoint(0, 'edit');
  await page.mouse.move(editRow.x, editRow.y);
  await shown(2);
  assert.deepEqual((await menu())[1].rows.map((entry) => entry.id), ['sync', 'tempoRow'], 'a hidden title\'s own menu hangs under it');
  await pickRow(1, 'sync');
  await gone();
  await until(async () => (await count('BAR edit sync edit/sync Sync')) === heard + 1, 'the script heard the same pick a wide bar gives');
  // A plain title in the list does what it does on the bar.
  const ran = await count('PANIC panic');
  await clickTitle(MORE);
  await shown();
  await pickRow(0, 'panic');
  await gone();
  await until(async () => (await count('PANIC panic')) === ran + 1, 'Panic ran from the list');
  assert.ok(await said('BAR panic panic panic Panic'));
  // The keyboard: File, then », then round; Enter on » opens the list.
  await page.focus('[data-control-id="Bar"]');
  await page.keyboard.press('Home');
  await until(async () => (await titleBox('file')).lit, 'Home lights File');
  await page.keyboard.press('ArrowRight');
  await until(async () => (await titleBox(MORE)).lit, 'Right goes to »');
  await page.keyboard.press('ArrowRight');
  await until(async () => (await titleBox('file')).lit, 'and round to File');
  await page.keyboard.press('End');
  await page.keyboard.press('Enter');
  await shown();
  assert.equal((await menu())[0].rows[0].on, true, 'opened from the keyboard, the first row is lit');
  await page.keyboard.press('Escape');
  await gone();
  assert.equal((await titleBox(MORE)).lit, true, 'Escape leaves the keyboard on »');
  // A hidden title's own key: its menu, under ».
  await page.keyboard.press('Alt+e');
  await shown();
  const dropped = (await menu())[0];
  assert.deepEqual(dropped.rows.map((entry) => entry.id), ['sync', 'tempoRow']);
  assert.ok(Math.abs(dropped.left - (await titleBox(MORE)).left) < 3, 'it drops where the title is: under »');
  await page.keyboard.press('Escape');
  await gone();
  }
  console.log('PASS overflow');

  // deep
  await page.evaluate(() => window.__player.load('barDeep'));
  await page.waitForFunction(() => !!document.querySelector('[data-menubar-item="go"]'), null, { timeout: 30000 });
  await until(async () => (await titles()).join() === 'Go,»', 'Go fits and the rest are under »');
  await clickTitle('\u0001more');
  await shown();
  const fileRow = await rowPoint(0, 'file');
  await page.mouse.move(fileRow.x, fileRow.y, { steps: 3 });
  await shown(2);
  const recentRow = await rowPoint(1, 'recent');
  await page.mouse.move(recentRow.x, recentRow.y, { steps: 3 });
  await shown(3);
  const deep = await page.evaluate(() => {
    const rect = (el) => { const b = el.getBoundingClientRect(); return { left: b.left, top: b.top, right: b.right, bottom: b.bottom }; };
    const levels = [...document.querySelectorAll('.script-menu.placed')];
    return { levels: levels.map(rect), open: levels.slice(0, 2).map((el) => rect(el.querySelector('.menu-row.open'))), panel: rect(document.querySelector('.panel-surface')) };
  });
  const meets = (a, b) => a.left < b.right - 1 && a.right > b.left + 1 && a.top < b.bottom - 1 && a.bottom > b.top + 1;
  const third = deep.levels[2];
  assert.ok(!meets(third, deep.open[0]) && !meets(third, deep.open[1]), `the third level is over neither row that led to it (${JSON.stringify(deep)})`);
  assert.ok(third.left >= deep.panel.left && third.right <= deep.panel.right && third.bottom <= deep.panel.bottom, 'and inside the panel');
  assert.ok(deep.levels[1].right <= deep.panel.right, 'as the second is');
  // A label longer than the menu is cut with an ellipsis, and travels on the row that is lit.
  const newRow = await rowPoint(1, 'new');
  const labelState = () => page.evaluate(() => { const l = document.querySelectorAll('.script-menu.placed')[1].querySelector('.menu-row[data-id="new"] .label'); return { cut: l.scrollWidth > l.clientWidth + 1, travels: l.classList.contains('travels'), x: l.querySelector('.label-text').getBoundingClientRect().left }; });
  const unlit = await labelState();
  assert.ok(unlit.cut && !unlit.travels, `the long row is cut, and still while it is not lit (${JSON.stringify(unlit)})`);
  await page.mouse.move(newRow.x, newRow.y, { steps: 3 });
  await until(async () => { const now = await labelState(); return now.travels && now.x < unlit.x - 5; }, 'lit, its label travels');
  // The row three levels down is reached and does what it says.
  await page.mouse.move(recentRow.x, recentRow.y, { steps: 3 });
  await shown(3);
  await pickRow(2, 'first');
  await gone();
  await until(async () => (await value('tempo')) === 90, 'the row three levels down set the tempo');
  assert.ok(await said('BAR file first file/recent/first Tempo to 90'));
  console.log('PASS deep');

  // cut
  await load('barCut');
  await until(async () => (await titles()).length === 2, 'the bar settled on what fits');
  const cut = await page.evaluate(() => {
    const el = document.querySelector('[data-menubar-item="file"]');
    const bar = el.closest('.menubar').getBoundingClientRect();
    return { cut: el.classList.contains('cut'), right: el.getBoundingClientRect().right, bar: bar.right, text: el.querySelector('.label').getBoundingClientRect().width, width: el.getBoundingClientRect().width };
  });
  assert.equal(cut.cut, true, 'the first title shows though it does not fit');
  assert.ok(cut.right < cut.bar && cut.text > cut.width, `cut to the room there is, the text longer than it (${JSON.stringify(cut)})`);
  const labelLeft = () => page.evaluate(() => document.querySelector('[data-menubar-item="file"] .label').getBoundingClientRect().left);
  const still = await labelLeft();
  await page.focus('[data-control-id="Bar"]');
  await page.keyboard.press('Home');
  await until(async () => (await labelLeft()) < still - 5, 'lit, the text travels so the rest of it can be read');
  console.log('PASS cut');

  // motion: a line sliding to the title lit, a flash and a ring as a menu opens; the Tour never in a plug-in
  await load('barMotion');
  await until(() => page.evaluate(() => !!document.querySelector('[data-control-id="Bar"] .mbm')), 'the bar draws its motion');
  const overlay = () => page.evaluate(() => {
    const el = document.querySelector('[data-control-id="Bar"] .mbm');
    const line = el.querySelector('.mbm-line');
    const box = line?.getBoundingClientRect();
    return {
      demo: el.dataset.menubarDemo, playing: el.dataset.menubarPlaying, shown: el.dataset.menubarShown,
      line: line ? { on: !line.classList.contains('mbm-line-off'), left: box.left, right: box.right, top: box.top } : null,
      flash: !!el.querySelector('.mbm-flash'), ring: !!el.querySelector('.mbm-ring'),
    };
  });
  await pause(1500);
  assert.deepEqual(await overlay(), { demo: 'tour', playing: '0', shown: '', line: null, flash: false, ring: false },
    'a Tour on, and still nothing lit: a plug-in never plays the Demo');
  const under = async (id) => {
    const title = await titleBox(id);
    const now = await overlay();
    return now.line?.on && Math.abs(now.line.left - title.left) < 8 && Math.abs(now.line.right - title.right) < 8
      && now.line.top >= title.bottom - 4 && now.line.top <= title.bottom + 3;
  };
  let at2 = await titleBox('file');
  await page.mouse.move(at2.x, at2.y);
  await until(() => under('file'), 'the line under the title the pointer is on');
  at2 = await titleBox('panic');
  await page.mouse.move(at2.x, at2.y, { steps: 4 });
  await until(() => under('panic'), 'and it follows the pointer along the bar');
  assert.equal((await overlay()).flash, false, 'a title only lit does not flash');
  const flashed = page.evaluate(() => new Promise((resolve) => {
    const el = document.querySelector('[data-control-id="Bar"] .mbm');
    const seen = { flash: false, ring: false };
    const look = () => { seen.flash ||= !!el.querySelector('.mbm-flash'); seen.ring ||= !!el.querySelector('.mbm-ring'); };
    const watch = new MutationObserver(look);
    watch.observe(el, { childList: true, subtree: true });
    setTimeout(() => { watch.disconnect(); look(); resolve(seen); }, 1200);
  }));
  await clickTitle('file');
  await shown();
  assert.deepEqual(await flashed, { flash: true, ring: true }, 'the title whose menu opens flashes, and a ring spreads from it');
  await until(async () => !(await overlay()).flash && !(await overlay()).ring, 'both fade and are gone');
  assert.ok(await under('file'), 'the line is under the open title');
  await page.keyboard.press('Escape');
  await gone();
  await page.mouse.move(700, 600);
  await until(async () => (await overlay()).line?.on === false, 'with nothing lit the line goes');
  console.log('PASS motion');

  assert.deepEqual(errors, [], `page errors:\n${errors.join('\n')}`);
} catch (error) {
  failed = true;
  console.error(String(error?.stack ?? error));
} finally {
  await browser.close();
  server.close();
}
if (failed) process.exit(1);
console.log('playerMenuBar: all checks passed');
