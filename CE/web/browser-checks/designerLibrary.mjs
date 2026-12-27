/**
 * The Animation Designer and the components' own motion (docs/design/animation-editor-handoff.md, item 4),
 * on the Components showcase's Knob Touch panel, opened as File > Open opens it. Its knobs Lift, Grip and
 * Readout wear transitions only, which ease a state change and have no place on a scene's clock; Glow,
 * FocusRing and Sheen wear keyframes, which do.
 *
 *   - Controls' own lists Lift's transition, off the timeline, and gives it no scene; Glow's keyframes
 *     stay a scene, as they were.
 *   - Under Components, the library lists every component's built-in presets: with Grip picked on the
 *     stage it opens on Knob, and Knob › Glow goes on Grip as the Animation tab's library puts it on,
 *     linked; one undo takes it off.
 *   - "Animation tab" on an entry goes to the panel, its dock's Animation tab on that control.
 *
 *   node browser-checks/designerLibrary.mjs [screenshot-dir]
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

/** A control as the store has it, and whether the panel carries a preset. */
const stored = (id, presetId) => page.evaluate(async ({ id, presetId }) => {
  const { panels, activePanelId } = await window.__ceImport('/src/CE_Application/stores/panels.js');
  const get = (s) => { let v; s.subscribe((x) => { v = x; })(); return v; };
  const panel = get(panels).find((p) => p.id === get(activePanelId)) ?? get(panels).at(-1);
  const control = panel.controls.find((entry) => entry._children.Core.id === id);
  const nodes = Object.values(control._children.Animations?._children ?? {});
  return {
    linked: nodes.filter((node) => node?.preset?.id === presetId).map((node) => node.name),
    carried: (panel.animationPresets ?? []).some((preset) => preset.id === presetId),
  };
}, { id, presetId });
const words = async (selector) => (await page.locator(selector).first().innerText()).replace(/\s+/g, ' ').trim();

try {
  const text = readFileSync(new URL('../../panels/Components/Knob/Knob Touch.conspire', import.meta.url), 'utf8');
  const { ids, panelId } = await page.evaluate(async ({ text }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel, openAnimationDesigner } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, '/tmp/Knob Touch.conspire', null);
    addPanel(panel);
    openAnimationDesigner(panel.id);
    return { ids: Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id])), panelId: panel.id };
  }, { text });
  await kit.settle(1500);
  await shot('designer');

  const lift = await words(`[data-off-timeline="${ids.Lift}"]`);
  const liftScenes = await page.locator(`[data-scene^="own:${ids.Lift}:"]`).count();
  const glowScene = await page.locator(`[data-scene="own:${ids.Glow}:glow"]`).count();
  const glowOff = await words(`[data-off-timeline="${ids.Glow}"]`);
  check('Controls\' own lists Lift\'s transition off the timeline, with no scene; Glow\'s keyframes stay a scene', () => {
    // Its own glides (pointerSlide, rangeSlide, a knob's by default) are transitions too.
    assert.match(lift, /^Lift Transitions: (\w+, )*lift Animation tab$/);
    assert.equal(liftScenes, 0);
    assert.equal(glowScene, 1);
    assert.doesNotMatch(glowOff, /\bglow\b/, 'its keyframes are a scene, not off the timeline');
  });

  // Pick Grip on the stage: the pick layer is the panel at the stage's scale.
  const at = await page.evaluate(async ({ id, panelId }) => {
    const { panels } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    let list; panels.subscribe((x) => { list = x; })();
    const panel = list.find((p) => p.id === panelId);
    const t = panel.controls.find((c) => c._children.Core.id === id)._children.Transform;
    const box = document.querySelector('[data-pick]').getBoundingClientRect();
    const scale = box.width / panel.width;
    return { x: box.left + (t.x + t.width / 2) * scale, y: box.top + (t.y + t.height / 2) * scale };
  }, { id: ids.Grip, panelId });
  await page.mouse.click(at.x, at.y);
  await kit.settle(300);
  await page.locator('aside.lib .cats button', { hasText: /^Components$/ }).click();
  await kit.settle(700);
  await shot('designer-components');
  const first = await page.evaluate(() => {
    const section = document.querySelector('[data-designer-components] [data-builtin-component]');
    return { name: section?.dataset.builtinComponent, open: section?.querySelector('.tog')?.getAttribute('aria-expanded') };
  });
  const glowRow = page.locator('[data-designer-components] [data-builtin-preset="ce:knob:glow"]');
  const glowRefused = await glowRow.locator('[data-refused]').count();
  check('Components opens on Knob for the knob picked, and Knob › Glow fits it', () => {
    assert.deepEqual(first, { name: 'Knob', open: 'true' });
    assert.equal(glowRefused, 0);
  });
  assert.deepEqual((await stored(ids.Grip, 'ce:knob:glow')).linked, [], 'Grip wears no Glow before');
  await glowRow.locator('button', { hasText: /^Apply$/ }).click();
  await kit.settle(500);
  const applied = await stored(ids.Grip, 'ce:knob:glow');
  const note = await words('header .note');
  check('Apply puts Knob › Glow on Grip as the tab\'s library would: linked, carried, reported', () => {
    assert.deepEqual(applied.linked, ['glow']);
    assert.equal(applied.carried, true);
    assert.match(note, /Glow on Grip, linked/);
  });
  await page.evaluate(async () => { (await window.__ceImport('/src/CE_Application/stores/history.js')).undo(); });
  await kit.settle(500);
  const undone = await stored(ids.Grip, 'ce:knob:glow');
  check('one undo, in the Designer, takes it off again', () => {
    assert.deepEqual(undone.linked, []);
  });

  await page.locator(`[data-off-timeline="${ids.Lift}"] [data-open-animation-tab]`).click();
  await kit.settle(1200);
  const where = await page.evaluate(async () => {
    const { activeEditorTab } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    let tab; activeEditorTab.subscribe((x) => { tab = x; })();
    return { type: tab?.type, name: document.querySelector('.listcol .who b')?.textContent.trim() ?? '' };
  });
  check('"Animation tab" goes to the panel, its Animation tab on Lift', () => {
    assert.equal(where.type, 'panel');
    assert.equal(where.name, 'Lift');
  });
  await shot('designer-to-tab');
  console.log('designerLibrary: all checks passed');
} finally {
  await kit.close();
}
