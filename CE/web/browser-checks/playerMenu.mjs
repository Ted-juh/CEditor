/**
 * ce.ui.menu and onContextMenu in a real browser, in the real Player.
 *
 * The Player, not the editor, on purpose: the menu is drawn inside the panel surface so that an
 * exported plug-in has it, and the Player shows a panel through that surface and nothing else. On
 * the playerInbound harness's faked bridge, with the 'menu' panel: its knobs, a script that opens a
 * menu on every right-click, and a shortcut (Ctrl+M) that drops one down under the tempo knob.
 *
 *   opens      a right-click raises onContextMenu with where it was, and the menu opens there,
 *              inside the panel, with its title, its tick, its hint and its greyed row
 *   submenu    pointing at a row with rows of its own opens them beside it; a click picks, and the
 *              script is given the id and the path from the top
 *   escape     Escape closes it, and the script is told nothing was picked
 *   keys       the arrows move past the separator, Right opens the submenu, Enter picks
 *   greyed     a click on a greyed row does nothing; a press elsewhere closes the menu
 *   edge       a menu opened at the right edge stays inside the panel
 *   replaces   a second right-click closes the first menu, telling its script, and opens another
 *   drops      Ctrl+M opens a menu under the tempo knob, as wide as it; a letter and Enter pick
 *   keyboard   the menu key on a focused control raises onContextMenu from the control's middle
 *
 * And a control's own menu (utils/menuModel.js), on the 'own' panel, which has no script at all:
 *
 *   own        a right-click on the knob opens its authored rows under a reset row; a pick sets the
 *              value, the row that holds the value is ticked, and the reset row puts it back
 *   target     a row in a submenu sets another control
 *   button     a click on a menu button drops its menu under it and a second click closes it; with
 *              one open, pointing at the next menu button opens that one
 *   barKeys    Enter on a focused menu button opens its menu with the first row lit and says so to
 *              a screen reader; Right and Left go along the bar; Escape gives the button the
 *              keyboard back; Down opens it too
 *   learn      a MIDI learn row waits for the next controller, which then moves the knob; the row
 *              is ticked and names the controller, and picking it again lets the controller go
 *   press      a menu button that opens on press: press, drag to a row and let go picks it; let
 *              go on the button and the menu stays; the lit row is in the menu's accent colour
 *   hover      one that opens on hover opens when the pointer rests on it, stays while the pointer
 *              crosses to the menu, and closes after it leaves both
 *   panel      a right-click where no control has a menu of its own opens the panel's
 *   heard      with scripts, onMenuPick is told the row, and a row runs a named action
 *   kept       onContextMenu is asked first: the control's menu opens when it returns nothing, and
 *              stays shut when it returns true
 *   panelPick  a row of the panel's menu is told to onPanelMenuPick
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

let failed = false;
try {
  await page.goto(`http://127.0.0.1:${server.address().port}/playerInbound.html`);
  await page.waitForFunction(() => !!window.__player, null, { timeout: 20000 });
  await page.evaluate(() => window.__player.load('menu'));
  await page.waitForFunction(() => document.querySelectorAll('[data-control-id]').length >= 6, null, { timeout: 30000 });
  await until(() => said('MENU READY'), 'the scripts ran');

  // opens: a right-click is heard, and the menu opens where the pointer is.
  const press = await rightClick('tempo');
  await until(async () => (await trace()).some((l) => /^CONTEXT \d+,\d+ mouse$/.test(l)), 'the right-click raised onContextMenu');
  assert.ok(await said('OPENED true'));
  await shown();
  let levels = await menu();
  const panel = await surface();
  assert.equal(levels[0].title, 'Knob');
  assert.deepEqual(levels[0].rows.map((row) => row.label), ['Reset', 'Locked', 'Response', 'Remove']);
  assert.equal(levels[0].rules, 1, 'one dividing line, between Locked and Response');
  assert.deepEqual(levels[0].rows.map((row) => row.ticked), [false, true, false, false]);
  assert.equal(levels[0].rows[1].hint, 'L');
  assert.deepEqual(levels[0].rows.map((row) => row.off), [false, false, false, true]);
  assert.ok(Math.abs(levels[0].left - press.x) < 3 && Math.abs(levels[0].top - press.y) < 3, 'its corner is at the pointer');
  assert.ok(levels[0].right <= panel.right && levels[0].bottom <= panel.bottom, 'and it is inside the panel');
  console.log('PASS opens');

  // submenu: pointing at Response opens its rows beside it; a click picks one.
  let at = await rowPoint(0, 'curve');
  await page.mouse.move(at.x, at.y);
  await shown(2);
  levels = await menu();
  assert.deepEqual(levels[1].rows.map((row) => row.label), ['Linear', 'Exponential']);
  assert.ok(levels[1].left >= levels[0].right - 6, 'the submenu is beside its row, to the right');
  at = await rowPoint(1, 'exp');
  await page.mouse.click(at.x, at.y);
  await until(() => said('PICK exp curve/exp'), 'the script is given the row and its path');
  await gone();
  console.log('PASS submenu');

  // escape: closed without a pick, and the script is told so.
  await rightClick('tempo');
  await shown();
  await page.keyboard.press('Escape');
  await until(async () => (await count('PICK none')) === 1, 'Escape answers with nothing');
  await gone();
  console.log('PASS escape');

  // keys: down three times lands on Response, past the separator; Right opens it; Enter picks.
  await rightClick('tempo');
  await shown();
  for (let n = 0; n < 3; n += 1) await page.keyboard.press('ArrowDown');
  await until(async () => (await menu())[0].rows.find((row) => row.on)?.id === 'curve', 'the highlight is on Response');
  await page.keyboard.press('ArrowRight');
  await shown(2);
  assert.equal((await menu())[1].rows.find((row) => row.on)?.id, 'lin', 'Right goes into the submenu, on its first row');
  await page.keyboard.press('ArrowLeft');
  await shown(1);
  await page.keyboard.press('ArrowRight');
  await shown(2);
  await page.keyboard.press('Enter');
  await until(() => said('PICK lin curve/lin'), 'Enter picks the highlighted row');
  await gone();
  console.log('PASS keys');

  // greyed: a greyed row cannot be picked; a press on the panel closes the menu.
  await rightClick('tempo');
  await shown();
  at = await rowPoint(0, 'gone');
  await page.mouse.click(at.x, at.y);
  await new Promise((r) => setTimeout(r, 150));
  assert.equal((await menu()).length, 1, 'the menu is still open');
  assert.equal((await trace()).some((l) => l.startsWith('PICK gone')), false);
  await page.mouse.click(panel.left + 4, panel.bottom - 4);
  await until(async () => (await count('PICK none')) === 2, 'a press elsewhere answers with nothing');
  await gone();
  console.log('PASS greyed');

  // edge: opened at the right edge of the panel, it stays inside.
  const edgeKnob = await page.evaluate(() => {
    const boxes = [...document.querySelectorAll('[data-control-id]')].map((el) => ({ id: el.getAttribute('data-control-id'), right: el.getBoundingClientRect().right }));
    return boxes.sort((a, b) => b.right - a.right)[0].id;
  });
  const edge = await middleOf(edgeKnob);
  await page.mouse.click(edge.right - 2, edge.y, { button: 'right' });
  await shown();
  levels = await menu();
  assert.ok(levels[0].right <= panel.right, `the menu ends inside the panel (${levels[0].right} > ${panel.right})`);
  at = await rowPoint(0, 'curve');
  await page.mouse.move(at.x, at.y);
  await shown(2);
  levels = await menu();
  assert.ok(levels[1].right <= panel.right && levels[1].left >= panel.left, 'and so does its submenu, opened the other way');
  assert.ok(levels[1].left < levels[0].left, 'which is to the left of its row');
  console.log('PASS edge');

  // replaces: another right-click with a menu open closes it, tells its script, and opens the next.
  const before = await count('PICK none');
  await rightClick('tempo');
  await until(async () => (await count('PICK none')) === before + 1, 'the first menu is answered with nothing');
  await shown();
  await page.keyboard.press('Escape');
  await gone();
  console.log('PASS replaces');

  // drops: a menu under a control, at least as wide as it; a letter goes to its row.
  await page.keyboard.press('Control+m');
  await shown();
  levels = await menu();
  const tempo = await middleOf('tempo');
  assert.deepEqual(levels[0].rows.map((row) => row.label), ['Alpha', 'Beta', 'Gamma']);
  assert.ok(Math.abs(levels[0].left - tempo.left) < 3, 'its left edge is the knob\'s');
  assert.ok(levels[0].top >= tempo.bottom && levels[0].top - tempo.bottom < 8, 'and it starts just under the knob');
  assert.ok(levels[0].width >= tempo.width - 1, 'it is at least as wide as the knob');
  await page.keyboard.press('g');
  await until(async () => (await menu())[0].rows.find((row) => row.on)?.label === 'Gamma', 'G goes to Gamma');
  await page.keyboard.press('Enter');
  await until(() => said('DROP Gamma'), 'Enter picks it');
  await gone();
  console.log('PASS drops');

  // keyboard: the menu key reaches a focused control as a contextmenu event with no click behind it.
  const contexts = (await trace()).filter((l) => l.startsWith('CONTEXT ')).length;
  await page.evaluate(() => {
    const el = document.querySelector('[data-control-id="tempo"]');
    el.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, cancelable: true, button: 0, detail: 0, clientX: 1, clientY: 1 }));
  });
  await until(async () => (await trace()).filter((l) => l.startsWith('CONTEXT ')).length === contexts + 1, 'the menu key raised onContextMenu');
  const last = (await trace()).filter((l) => l.startsWith('CONTEXT ')).at(-1);
  assert.match(last, / key$/, 'and says it came from the keyboard');
  await shown();
  levels = await menu();
  assert.ok(Math.abs(levels[0].left - tempo.x) < 3 && Math.abs(levels[0].top - tempo.y) < 3, 'the menu opens at the middle of the control');
  await page.keyboard.press('Escape');
  await gone();
  console.log('PASS keyboard');

  /* --- A control's own menu: rows authored in its Core tab, no script anywhere. ------------- */
  const value = (id) => page.evaluate((controlId) => window.__player.value(controlId), id);
  const pickRow = async (level, id) => { const at = await rowPoint(level, id); await page.mouse.click(at.x, at.y); };
  await page.evaluate(() => window.__player.load('own'));
  await page.waitForFunction(() => document.querySelectorAll('[data-control-id]').length >= 8, null, { timeout: 30000 });

  // own: a right-click opens the knob's rows, the reset row first; a pick sets the value.
  await rightClick('cutoff');
  await shown();
  levels = await menu();
  assert.equal(levels[0].title, 'Cutoff');
  assert.deepEqual(levels[0].rows.map((r) => r.id), ['reset', 'low', 'high', 'other', 'mine', 'learn']);
  assert.equal(levels[0].rules, 2, 'a line under the reset row and the authored one');
  assert.equal(levels[0].rows.find((r) => r.id === 'high').hint, 'H');
  await pickRow(0, 'high');
  await gone();
  await until(async () => Number(await value('cutoff')) === 100, 'picking High set the knob to 100');
  await rightClick('cutoff');
  await shown();
  levels = await menu();
  assert.deepEqual(levels[0].rows.filter((r) => r.ticked).map((r) => r.id), ['high'], 'the row whose value the knob holds is ticked');
  await pickRow(0, 'reset');
  await gone();
  await until(async () => Number(await value('cutoff')) !== 100, 'the reset row put the knob back');
  console.log('PASS own');

  // target: a row in a submenu sets another control.
  await rightClick('cutoff');
  await shown();
  const other = await rowPoint(0, 'other');
  await page.mouse.move(other.x, other.y);
  await shown(2);
  await pickRow(1, 'tempoUp');
  await gone();
  await until(async () => Number(await value('tempo')) === 90, 'the submenu row set the tempo knob');
  console.log('PASS target');

  // button: a click on a menu button drops its menu under it; a second click closes it.
  const file = await middleOf('File');
  await page.mouse.click(file.x, file.y);
  await shown();
  levels = await menu();
  assert.deepEqual(levels[0].rows.map((r) => r.id), ['new', 'low']);
  assert.ok(levels[0].top >= file.bottom - 1 && Math.abs(levels[0].left - file.left) < 3, 'the menu hangs under the button');
  // icons: both rows draw the icon the panel carries, one found by id and one by name, as a mask
  // in the row's own colour, 14 pixels square.
  const icons = await page.evaluate(() => [...document.querySelectorAll('.script-menu.placed .menu-row')].map((row) => {
    const icon = row.querySelector('span.row-icon');
    const box = icon?.getBoundingClientRect();
    return icon ? { mask: /^url\("data:image\/svg/.test(getComputedStyle(icon).maskImage || getComputedStyle(icon).webkitMaskImage), width: Math.round(box.width), height: Math.round(box.height), ink: getComputedStyle(icon).backgroundColor === getComputedStyle(row).color } : null;
  }));
  assert.deepEqual(icons, [{ mask: true, width: 14, height: 14, ink: true }, { mask: true, width: 14, height: 14, ink: true }], 'each row shows its icon');
  if (process.env.CEDITOR_MENU_SHOT) await page.screenshot({ path: process.env.CEDITOR_MENU_SHOT });
  await page.mouse.click(file.x, file.y);
  await gone();
  await new Promise((r) => setTimeout(r, 150));
  assert.equal((await menu()).length, 0, 'and the click that closed it did not open it again');
  // bar: with one open, pointing at the next menu button opens that one.
  await page.mouse.click(file.x, file.y);
  await shown();
  const edit = await middleOf('Edit');
  await page.mouse.move(edit.x, edit.y);
  await until(async () => (await menu())[0]?.rows[0]?.id === 'undo', 'pointing at Edit opened its menu');
  // Edit's rows are roomy, File's the usual height.
  const rowHeight = () => page.evaluate(() => Math.round(document.querySelector('.script-menu.placed .menu-row').getBoundingClientRect().height));
  assert.equal(await rowHeight(), 32, 'a roomy menu has taller rows');
  await page.mouse.move(file.x, file.y);
  await until(async () => (await menu())[0]?.rows[0]?.id === 'new', 'and back again');
  assert.ok(await rowHeight() < 32, 'and the usual rows are shorter');
  await pickRow(0, 'low');
  await gone();
  await until(async () => Number(await value('cutoff')) === 10, 'a menu button row set the knob');
  console.log('PASS button');

  // barKeys: the keyboard on a menu button, and along a bar of them.
  const focusOn = (id) => page.evaluate((controlId) => document.querySelector(`[data-control-id="${controlId}"]`).focus(), id);
  const focused = () => page.evaluate(() => document.activeElement?.getAttribute?.('data-control-id') ?? '');
  const aria = (id) => page.evaluate((controlId) => {
    const el = document.querySelector(`[data-control-id="${controlId}"]`);
    return [el.getAttribute('aria-haspopup'), el.getAttribute('aria-expanded')].join(' ');
  }, id);
  assert.equal(await aria('File'), 'menu false', 'a menu button says it has a menu, shut');
  await focusOn('File');
  await page.keyboard.press('Enter');
  await shown();
  levels = await menu();
  assert.equal(levels[0].rows.find((r) => r.on)?.id, 'new', 'Enter opens the menu with its first row lit');
  assert.equal(await aria('File'), 'menu true', 'and the button says it is open');
  await page.keyboard.press('ArrowRight');
  await until(async () => (await menu())[0]?.rows.find((r) => r.on)?.id === 'undo', 'Right goes to the next menu button, first row lit');
  assert.equal(await aria('File'), 'menu false');
  await page.keyboard.press('ArrowRight');
  await until(async () => (await menu())[0]?.rows.find((r) => r.on)?.id === 'new', 'and round to the first again');
  await page.keyboard.press('ArrowLeft');
  await until(async () => (await menu())[0]?.rows.find((r) => r.on)?.id === 'undo', 'Left goes the other way');
  await page.keyboard.press('Escape');
  await gone();
  assert.equal(await focused(), 'Edit', 'Escape leaves the keyboard on the button whose menu was open');
  await page.keyboard.press('ArrowDown');
  await shown();
  assert.equal((await menu())[0].rows.find((r) => r.on)?.id, 'undo', 'Down opens it too');
  await page.keyboard.press('Escape');
  await gone();
  await focusOn('File');
  await page.keyboard.press('Space');
  await shown();
  await page.keyboard.press('ArrowDown');
  await page.keyboard.press('Enter');
  await gone();
  await until(async () => Number(await value('cutoff')) === 10, 'Space, Down, Enter picked the second row');
  console.log('PASS barKeys');

  // learn: the row waits for a controller, and that controller then moves the knob.
  await rightClick('cutoff');
  await shown();
  await pickRow(0, 'learn');
  await gone();
  await rightClick('cutoff');
  await shown();
  assert.equal((await menu())[0].rows.find((r) => r.id === 'learn').hint, 'waiting', 'the row says it is waiting');
  await page.keyboard.press('Escape');
  await gone();
  await page.evaluate(() => window.__player.cc('B0 4A 7F'));
  // The knob's own range is 0 to 1: the controller's 127 is its top and 0 its bottom.
  await until(async () => Number(await value('cutoff')) === 1, 'the controller that moved first now moves the knob, to its top');
  await page.evaluate(() => window.__player.cc('B0 4A 00'));
  await until(async () => Number(await value('cutoff')) === 0, 'and to its bottom');
  await page.evaluate(() => window.__player.cc('B0 4B 7F'));
  await new Promise((r) => setTimeout(r, 150));
  assert.equal(Number(await value('cutoff')), 0, 'another controller does not move it');
  await rightClick('cutoff');
  await shown();
  let learnRow = (await menu())[0].rows.find((r) => r.id === 'learn');
  assert.equal(learnRow.hint, 'CC 74');
  assert.equal(learnRow.ticked, true, 'the row is ticked and names the controller');
  await pickRow(0, 'learn');
  await gone();
  await page.evaluate(() => window.__player.cc('B0 4A 7F'));
  await new Promise((r) => setTimeout(r, 150));
  assert.equal(Number(await value('cutoff')), 0, 'picked again, the controller is let go');
  console.log('PASS learn');

  // press: down on the button opens the menu, up over a row picks it.
  const pressBtn = await middleOf('Press');
  await page.mouse.move(pressBtn.x, pressBtn.y);
  await page.mouse.down();
  await shown();
  let p2 = await rowPoint(0, 'p2');
  await page.mouse.move(p2.x, p2.y, { steps: 4 });
  await until(async () => (await menu())[0].rows.find((r) => r.on)?.id === 'p2', 'the row under the held pointer is lit');
  const lit = await page.evaluate(() => getComputedStyle(document.querySelector('.script-menu.placed .menu-row.on')).backgroundColor);
  assert.match(lit, /224[, ]+160[, ]+48|0\.878/, `the lit row is in the accent colour (${lit})`);
  await page.mouse.up();
  await gone();
  await until(async () => Number(await value('tempo')) === 80, 'letting go over a row picked it');
  await page.mouse.move(pressBtn.x, pressBtn.y);
  await page.mouse.down();
  await page.mouse.up();
  await shown();
  await new Promise((r) => setTimeout(r, 150));
  assert.equal((await menu()).length, 1, 'letting go on the button leaves the menu open');
  await pickRow(0, 'p1');
  await gone();
  await until(async () => Number(await value('tempo')) === 70, 'and a click on a row then picks it');
  await page.mouse.move(pressBtn.x, pressBtn.y);
  await page.mouse.down(); await page.mouse.up();
  await shown();
  await page.mouse.down(); await page.mouse.up();
  await gone();
  await new Promise((r) => setTimeout(r, 150));
  assert.equal((await menu()).length, 0, 'a press on the button with its menu open closes it');
  console.log('PASS press');

  // hover: resting on the button opens the menu; it stays while the pointer goes to it, and
  // closes once the pointer has left both.
  const hoverBtn = await middleOf('Hover');
  await page.mouse.move(hoverBtn.x, hoverBtn.y, { steps: 3 });
  await shown();
  assert.deepEqual((await menu())[0].rows.map((r) => r.id), ['h1']);
  const h1 = await rowPoint(0, 'h1');
  await page.mouse.move(h1.x, h1.y, { steps: 6 });
  await new Promise((r) => setTimeout(r, 450));
  assert.equal((await menu()).length, 1, 'the menu stays while the pointer is on it');
  const away = await surface();
  await page.mouse.move(away.right - 20, away.top + 150, { steps: 6 });
  await gone();
  console.log('PASS hover');

  // panel: a right-click where no control has a menu opens the panel's.
  const box = await surface();
  await page.mouse.click(box.right - 20, box.top + 140, { button: 'right' });
  await shown();
  assert.deepEqual((await menu())[0].rows.map((r) => r.id), ['about']);
  await page.keyboard.press('Escape');
  await gone();
  await rightClick('tempo');
  await shown();
  assert.deepEqual((await menu())[0].rows.map((r) => r.id), ['about'], 'on a control with no menu of its own, too');
  await page.keyboard.press('Escape');
  await gone();
  console.log('PASS panel');

  // heard: with scripts, a pick is told to onMenuPick, and a row runs a named action.
  await page.evaluate(() => window.__player.load('ownHeard'));
  await until(() => said('OWN READY'), 'the scripts ran');
  await rightClick('cutoff');
  await shown();
  await pickRow(0, 'mine');
  await until(() => said('PICKED mine mine Script row'), 'onMenuPick heard the row');
  await rightClick('cutoff');
  await shown();
  const more = await rowPoint(0, 'other');
  await page.mouse.move(more.x, more.y);
  await shown(2);
  await pickRow(1, 'shout');
  await until(() => said('SHOUT shout'), 'the row ran its action');
  await until(() => said('PICKED shout other/shout Shout'), 'and onMenuPick heard it with its path');
  console.log('PASS heard');

  // kept: the script is asked first, and what it returns decides whether the control's menu opens.
  assert.ok(await said('OWN CONTEXT false'), 'onContextMenu heard the right-clicks above, and the menu opened');
  const cut = await middleOf('cutoff');
  await page.keyboard.down('Shift');
  await page.mouse.click(cut.x, cut.y, { button: 'right' });
  await page.keyboard.up('Shift');
  await until(() => said('OWN CONTEXT true'), 'onContextMenu heard the shifted right-click');
  await new Promise((r) => setTimeout(r, 250));
  assert.equal((await menu()).length, 0, 'a handler that returns true keeps the control\'s menu shut');
  console.log('PASS kept');

  // panelPick: the panel's own menu tells the panel's scripts.
  const bare = await surface();
  await page.mouse.click(bare.right - 20, bare.top + 140, { button: 'right' });
  await shown();
  await pickRow(0, 'about');
  await until(() => said('PANEL PICKED about About this panel'), 'onPanelMenuPick heard the row');
  console.log('PASS panelPick');

  assert.deepEqual(errors, [], `page errors:\n${errors.join('\n')}`);
} catch (error) {
  failed = true;
  console.error(String(error?.stack ?? error));
} finally {
  await browser.close();
  server.close();
}
if (failed) process.exit(1);
console.log('playerMenu: all checks passed');
