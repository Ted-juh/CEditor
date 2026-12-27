/**
 * A control's own motion in the Animation tab (components/animation/MotionBlock.svelte), on the Components
 * showcase's Tab container Strip panel, opened as File > Open opens it. The container named Slide wears
 * the Slide preset (TabContainer.indicator) and is paged by its Tour demo: it moves, and has no animation.
 * Before the Motion block the tab said "No animations yet" of it, the inspector "0 animations", and the
 * library's This panel "uses none" (docs/design/animation-editor-handoff.md, items 1 and 2).
 *
 *   - The inspector's Animations summary and the tab count its motion, list what is on in the
 *     inspector's words, and do not say it has nothing; the tab says where else it is edited.
 *   - Turned off in the tab, Slide is off in the inspector's Pages tab: one write, one undo step.
 *   - The preset it follows marks the change as an override, and Revert puts it back, still linked.
 *   - This panel carries the preset and counts what follows it.
 *   - Remove takes the preset's setting off and its link with it, leaving the Tour the preset did not set;
 *     one undo brings both back.
 *
 *   node browser-checks/motionBlock.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 1900, height: 1150 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };
const SLIDE = 'ce:tab-container:slide';

/** The container's TabContainer section and its settings links, as the store has them. */
const stored = (id) => page.evaluate(async (id) => {
  const { panels, activePanelId } = await window.__ceImport('/src/CE_Application/stores/panels.js');
  const get = (s) => { let v; s.subscribe((x) => { v = x; })(); return v; };
  const panel = get(panels).find((p) => p.id === get(activePanelId));
  const control = panel.controls.find((entry) => entry._children.Core.id === id);
  return JSON.parse(JSON.stringify({ section: control._children.TabContainer, links: control._children.Animations?.presetSettings ?? null }));
}, id);
const history = (verb) => page.evaluate(async (verb) => { (await window.__ceImport('/src/CE_Application/stores/history.js'))[verb]?.(); }, verb);
/** What each switch labelled `label` shows, inside the Motion block or (outside) anywhere else. */
const switches = (label, outside) => page.evaluate(({ label, outside }) => [...document.querySelectorAll('[role="group"]')]
  .filter((cell) => cell.querySelector('.property-label')?.textContent.trim() === label)
  .filter((cell) => !cell.closest('[data-motion-block]') === outside)
  .map((cell) => cell.querySelector('[role="switch"]')?.getAttribute('aria-checked')), { label, outside });
const words = async (selector) => (await page.locator(selector).first().innerText()).replace(/\s+/g, ' ').trim();
const rail = (name) => page.locator(`[role="tablist"][aria-label$="Property sections"] [role="tab"][aria-label="${name}"]`).first();
const slideSwitch = () => page.locator('[data-motion-block] [role="group"]')
  .filter({ has: page.locator('.property-label', { hasText: /^Slide$/ }) }).locator('[role="switch"]').first();

try {
  const text = readFileSync(new URL('../../panels/Components/Tab container/Tab container Strip.conspire', import.meta.url), 'utf8');
  const slide = await page.evaluate(async ({ text }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel, selectComponent } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, '/tmp/Tab container Strip.conspire', null);
    addPanel(panel);
    const id = panel.controls.find((c) => c._children.Core.name === 'Slide')?._children.Core.id;
    selectComponent(id);
    return id;
  }, { text });
  assert.ok(slide, 'the panel has a container named Slide');
  await kit.settle(800);

  await rail('Animations').click();
  await kit.settle(500);
  const summary = await words('.summary');
  check('the inspector\'s Animations summary counts its motion and does not say it has none', () => {
    assert.match(summary, /0 animations, 2 motion settings/);
    assert.match(summary, /Slide, Demo: Tour · on its Pages tab/);
    assert.doesNotMatch(summary, /No animations yet/);
  });

  await page.getByRole('button', { name: /DOCK/i }).first().click();
  await page.locator('[role="tab"]').filter({ hasText: /^\s*Animation$/ }).first().click();
  // The tab loads its editor the first time it opens; on a busy machine a settle is not enough.
  await page.waitForSelector('.listcol, [data-give-animations]', { timeout: 20_000 });
  await kit.settle(1200);
  await shot('motion-block');
  const list = await words('.listcol');
  const on = await words('[data-motion-block] [data-motion-on]');
  const where = await words('[data-motion-block] button.where');
  check('the tab counts it, lists what is on, and says where else it is edited', () => {
    assert.match(list, /0 animations, 2 motion settings/);
    assert.match(list, /Motion 2 on · 1 preset/);
    assert.doesNotMatch(list, /No animations yet/);
    assert.equal(on, 'Slide, Demo: Tour');
    assert.equal(where, 'Also on its Pages tab');
  });

  await slideSwitch().click();
  await kit.settle(400);
  await history('flushHistory');
  const off = await stored(slide);
  const override = await page.locator(`[data-settings-link="${SLIDE}"] [data-setting="TabContainer.indicator"].override`).count();
  await rail('Pages').click();
  await kit.settle(600);
  const inspectorOff = await switches('Slide', true);
  check('Slide turned off in the tab is off in the inspector\'s Pages tab, and marked as changed here', () => {
    assert.equal(off.section.indicator, false);
    assert.deepEqual(inspectorOff, ['false']);
    assert.equal(override, 1);
  });
  await history('undo');
  await kit.settle(400);
  const undone = await stored(slide);
  const inspectorOn = await switches('Slide', true);
  check('one undo step puts it back, in both', () => {
    assert.equal(undone.section.indicator, true);
    assert.deepEqual(inspectorOn, ['true']);
  });

  await slideSwitch().click();
  await kit.settle(300);
  await history('flushHistory');
  await page.locator(`[data-settings-link="${SLIDE}"] [data-setting="TabContainer.indicator"] button`).first().click();
  await kit.settle(300);
  const reverted = await stored(slide);
  check('Revert puts the preset\'s setting back, still linked', () => {
    assert.equal(reverted.section.indicator, true);
    assert.ok(reverted.links?.[SLIDE]);
  });

  await page.locator('button[data-library]').click();
  await kit.settle(900);
  const carried = await words(`[data-panel-preset="${SLIDE}"]`).catch(() => '');
  check('This panel carries Slide and counts what follows it', () => {
    assert.match(carried, /Slide/);
    assert.match(carried, /1 follower/);
  });
  await page.locator('.top button[aria-label="Close"]').first().click();
  await kit.settle(400);

  await history('flushHistory');
  await page.locator(`[data-settings-link="${SLIDE}"] [data-remove-settings]`).first().click();
  await kit.settle(400);
  await history('flushHistory');
  const removed = await stored(slide);
  check('Remove takes the preset\'s setting off and its link with it; the Tour it did not set stays', () => {
    assert.equal(removed.section.indicator, false);
    assert.equal(removed.section.demo, 'tour');
    assert.equal(removed.links?.[SLIDE], undefined);
  });
  await history('undo');
  await kit.settle(300);
  const back = await stored(slide);
  check('one undo brings the setting and the link back', () => {
    assert.equal(back.section.indicator, true);
    assert.ok(back.links?.[SLIDE]);
  });
  await shot('motion-block-after');
  console.log('motionBlock: all checks passed');
} finally {
  await kit.close();
}
