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
