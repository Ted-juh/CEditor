/**
 * The animation preset library (components/animation/PresetLibrary.svelte) as 955 built-in presets need
 * it (docs/design/animation-editor-handoff.md, item 3), in the editor, from the dock's Animation tab:
 *
 *   - It opens on the selected control's own component, first and open, the others closed under their
 *     names: a Scroll area's library opens on Scroll area, not on the Knob's 49.
 *   - A search finds a preset in every component by its name, how it plays or what it does: "glide"
 *     finds Scroll area › Glide among the others, and says how many; on an empty area, why it will
 *     not go on (nothing past its edge to scroll to).
 *   - Each row says, before Apply, whether it goes on the control as its set draws it: a Tab container
 *     with one page shows the Strip presets dimmed with the reason (add a page), Apply off; with a second
 *     page they fit.
 *   - A preset of settings alone that fits shows on the control itself, moving, under its row: a copy
 *     with the preset laid in, ids of its own, no pointer reaching it.
 *
 *   node browser-checks/presetLibrary.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 1900, height: 1150 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

const select = (id) => page.evaluate(async (id) => { (await window.__ceImport('/src/CE_Application/stores/panels.js')).selectComponent(id); }, id);
/** Each built-in component the library lists: its name, open or not, and the rows it shows. */
const sections = () => page.evaluate(() => [...document.querySelectorAll('[data-builtin-component]')].map((section) => ({
  name: section.dataset.builtinComponent,
  open: section.querySelector('.tog')?.getAttribute('aria-expanded') === 'true',
  rows: [...section.querySelectorAll('[data-builtin-preset]')].map((row) => ({
    id: row.dataset.builtinPreset,
    refused: row.querySelector('[data-refused]')?.textContent.trim() ?? '',
    applyOff: [...row.querySelectorAll('button')].find((button) => button.textContent.trim() === 'Apply')?.disabled ?? null,
  })),
})));
async function openLibrary() {
  // Every type an animation can go on starts with an Animations section (2026-12-02); a control whose
  // section was removed is offered one again, which this would take.
  const give = page.locator('[data-give-animations]');
  if (await give.count()) { await give.first().click(); await kit.settle(500); }
  // The tab keeps the library open across controls; Library… toggles it.
  if (!(await page.locator('[data-builtin-search]').count())) await page.locator('button[data-library]').click();
  await kit.settle(700);
}
async function search(text) {
  await page.locator('[aria-label="Search the built-in presets"]').fill(text);
  await kit.settle(300);
}

try {
  const ids = await page.evaluate(async () => {
    const { addPanel, createPanel, selectComponent } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const { addControl, updateControlProperty } = await window.__ceImport('/src/CE_Application/stores/controls.js');
    addPanel(createPanel('Library'));
    // The Tab container first: added with the Scroll area selected, it would go inside it.
    const tabs = addControl('TabContainer')._children.Core.id;
    selectComponent(null);
    const scroll = addControl('ScrollArea')._children.Core.id;
    updateControlProperty(tabs, 'TabContainer.pages', [{ id: 'p0', label: 'Page 1' }]);
    selectComponent(scroll);
    return { scroll, tabs };
  });
  await kit.settle(800);
  await page.getByRole('button', { name: /DOCK/i }).first().click();
  await page.locator('[role="tab"]').filter({ hasText: /^\s*Animation$/ }).first().click();
  // The tab loads its editor the first time it opens; on a busy machine a settle is not enough.
  await page.waitForSelector('.listcol, [data-give-animations]', { timeout: 20_000 });
  await kit.settle(1000);

  await openLibrary();
  await shot('library-scroll-area');
  const opened = await sections();
  check('a Scroll area\'s library opens on Scroll area, first and open, the others closed', () => {
    assert.equal(opened[0].name, 'Scroll area');
    assert.equal(opened[0].open, true);
    assert.equal(opened[0].rows.length, 13);
    assert.deepEqual(opened.slice(1).filter((section) => section.open), []);
    assert.equal(opened.length, 47);
    assert.deepEqual(opened.slice(1).flatMap((section) => section.rows), [], 'a closed component draws no rows');
  });

  await search('glide');
  const found = await sections();
  const count = (await page.locator('[data-found]').innerText()).trim();
  check('"glide" finds Scroll area › Glide among the others, in every component, says how many, and why an empty area will not take it', () => {
    const all = found.flatMap((section) => section.rows.map((row) => row.id));
    assert.ok(all.includes('ce:scroll-area:glide'));
    assert.ok(all.includes('ce:knob:glide') && all.includes('ce:combobox:glide'), 'not only the control\'s own');
    assert.ok(found.every((section) => section.open), 'what is found is shown');
    assert.equal(count, `${all.length} presets`);
    // An area whose content all fits refuses what plays as it scrolls, and says so before Apply.
    assert.match(found.find((section) => section.name === 'Scroll area').rows.find((row) => row.id === 'ce:scroll-area:glide').refused, /put something past its edge/);
  });
  await search('');

  await select(ids.tabs);
  await kit.settle(500);
  // The tab stays on the control it was opened on until told to take the selection.
  await page.locator('button[aria-label="Use selection"]').first().click();
  await kit.settle(400);
  await openLibrary();
  await page.locator('[data-builtin-preset="ce:tab-container:slide"]').scrollIntoViewIfNeeded();
  await shot('library-one-page');
  const onePage = await sections();
  const strip = (list) => list[0].rows.filter((row) => ['ce:tab-container:slide', 'ce:tab-container:flash', 'ce:tab-container:ring'].includes(row.id));
  check('a Tab container with one page: its Strip presets dimmed with the reason, Apply off', () => {
    assert.equal(onePage[0].name, 'Tab container');
    assert.equal(strip(onePage).length, 3);
    for (const row of strip(onePage)) {
      assert.match(row.refused, /has one page: add a page/, row.id);
      assert.equal(row.applyOff, true, row.id);
    }
    const pulse = onePage[0].rows.find((row) => row.id === 'ce:tab-container:pulse');
    assert.equal(pulse.refused, '', 'what moves the whole container still fits');
  });

  await page.evaluate(async (id) => {
    const { updateControlProperty } = await window.__ceImport('/src/CE_Application/stores/controls.js');
    updateControlProperty(id, 'TabContainer.pages', [{ id: 'p0', label: 'Page 1' }, { id: 'p1', label: 'Page 2' }]);
  }, ids.tabs);
  await kit.settle(500);
  const twoPages = await sections();
  check('given a second page, they fit', () => {
    for (const row of strip(twoPages)) {
      assert.equal(row.refused, '', row.id);
      assert.equal(row.applyOff, false, row.id);
    }
  });
  // A preset of settings alone has no effect for a stand-in to show: its ▶ shows it on the control.
  const flashRow = '[data-builtin-preset="ce:tab-container:flash"]';
  await page.locator(`${flashRow} [data-settings-preview-toggle]`).click();
  await kit.settle(1200);
  const preview = await page.evaluate((row) => {
    const box = document.querySelector(`${row} [data-settings-preview]`);
    return box ? {
      copies: [...box.querySelectorAll('[data-control-id]')].map((el) => el.dataset.controlId),
      moving: !!box.querySelector('[data-tab-shown]'),
      handled: getComputedStyle(box.querySelector('.board')).pointerEvents,
    } : null;
  }, flashRow);
  const refusedToggles = await page.locator('[data-builtin-preset] [data-refused]').locator('xpath=..').locator('[data-settings-preview-toggle]').count();
  await shot('library-settings-preview');
  check('a preset of settings alone shows on the control itself, moving, from a copy no pointer reaches', () => {
    assert.ok(preview, 'the preview is under its row');
    assert.ok(preview.copies.length > 0 && preview.copies.every((id) => id.endsWith('__presetPreview')), 'drawn from a copy with ids of its own');
    assert.ok(!preview.copies.includes(ids.tabs), 'never the control itself');
    assert.equal(preview.moving, true, 'its motion is drawn');
    assert.equal(preview.handled, 'none');
    assert.equal(refusedToggles, 0, 'a refused preset offers no preview');
  });
  await page.locator(`${flashRow} [data-settings-preview-toggle]`).click();
  await kit.settle(300);
  assert.equal(await page.locator('[data-settings-preview]').count(), 0, 'pressed again, it closes');
  console.log('presetLibrary: all checks passed');
} finally {
  await kit.close();
}
