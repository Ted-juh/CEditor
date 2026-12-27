import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { chromiumLaunchOptions } from '../../web/browser-checks/chromiumLaunch.mjs';

const { chromium } = createRequire(new URL('../../web/package.json', import.meta.url))('playwright-core');
const html = await readFile(new URL('../web/index.html', import.meta.url), 'utf8');
const browser = await chromium.launch(chromiumLaunchOptions());
try {
  const errors = [];
  async function editor(restored) {
    const page = await browser.newPage({ viewport: { width: 340, height: 340 } });
    page.on('pageerror', error => errors.push(error.message));
    await page.evaluate(value => {
      window.changes = [];
      window.cutoffGesture = open => window.changes.push(open);
      window.setCutoff = next => window.changes.push(next);
      window.probeReady = () => window.showCutoff(value);
    }, restored);
    await page.setContent(html);
    assert.equal(await page.locator('output').textContent(), 'Cutoff ' + restored);
    assert.ok(await page.evaluate(() => document.body.scrollHeight <= innerHeight));
    return page;
  }
  const a = await editor(24);
  const b = await editor(72);
  await a.bringToFront();
  const dial = a.getByRole('slider');
  await dial.hover();
  await a.mouse.down();
  const box = await dial.boundingBox();
  await a.mouse.move(box.x + box.width / 2, box.y + box.height / 2 - 30);
  await a.mouse.up();
  assert.equal(await dial.getAttribute('aria-valuenow'), '54');
  await dial.press('End');
  await dial.press('ArrowUp');
  await dial.press('Home');
  await dial.press('ArrowDown');
  await dial.press('ArrowUp');
  await a.evaluate(() => window.showCutoff(91));
  assert.equal(await dial.getAttribute('aria-valuenow'), '91');
  const field = a.getByRole('textbox');
  await field.focus();
  await a.keyboard.type('a s d 123');
  await field.press('ArrowLeft');
  await field.press('Backspace');
  assert.equal(await field.inputValue(), 'a s d 13');
  assert.deepEqual(await a.evaluate(() => window.changes), [true, 54, false, 127, 0, 1]);
  assert.deepEqual(await b.evaluate(() => window.changes), []);
  assert.equal(await b.getByRole('slider').getAttribute('aria-valuenow'), '72');
  await dial.hover();
  await a.mouse.down();
  await a.evaluate(() => { window.cancelDrag(); window.showCutoff(76); });
  await a.mouse.move(box.x + 20, box.y + 20);
  await a.mouse.up();
  assert.equal(await dial.getAttribute('aria-valuenow'), '76');
  assert.deepEqual(await a.evaluate(() => window.changes.slice(6)), [true]);
  await a.setViewportSize({ width: 227, height: 227 }); // 340 physical pixels at 150%
  await a.waitForFunction(() => document.querySelector('input').getBoundingClientRect().bottom <= innerHeight);
  const bounds = await field.boundingBox();
  assert.ok(bounds.width > 180 && bounds.x + bounds.width <= 227);
  assert.deepEqual(errors, []);
  console.log('Editor passed: two views, restore, drag, keys, focus and no parameter echo.');
} finally {
  await browser.close();
}
