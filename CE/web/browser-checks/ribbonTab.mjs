// The Ribbon tab's parts editor (sections/RibbonPartsEditor.svelte), driven in the real editor on a
// pitch wheel: Convert to Parts, the part chips, the Ridges section (a fixed count draws that many grip
// lines), when a part shows (the glow only while touched), growing a part past its box, and Turn
// Parts Off.
//
// Run:  node browser-checks/ribbonTab.mjs
import assert from 'node:assert/strict';
import { boot } from './behaviourKit.mjs';
import { DEV_SERVER_FIRST_LOAD_MS } from './chromiumLaunch.mjs';

const kit = await boot({ controlSet: 'graphite' });
const { page } = kit;
const props = page.locator('.properties-panel');
const results = [];
const step = async (name, fn) => {
  try { await fn(); results.push(`  ok  ${name}`); } catch (error) { results.push(`  FAIL ${name}\n       ${error.message.split('\n')[0]}`); }
};
const part = (id, name) => page.evaluate(async ({ id, name }) => {
  const { panels } = await window.__ceImport('/src/CE_Application/stores/panels.js');
  let value; panels.subscribe((v) => { value = v; })();
  const control = value.flatMap((p) => p.controls ?? []).find((c) => c._children.Core.id === id);
  return control?._children?.Parts?._children?.[name] ?? null;
}, { id, name });
const box = (name) => page.evaluate((name) => {
  const path = document.querySelector(`.canvas-control [data-part="${name}"] > path:not([data-part-shadow])`);
  if (!path) return null;
  const b = path.getBBox();
  return { x: b.x, y: b.y, w: b.width, h: b.height };
}, name);

try {
  await kit.fresh();
  const id = await kit.make('PitchWheel', { 'Transform.width': 44, 'Transform.height': 170, 'Ribbon.style': 'wheel3d' });
  await page.evaluate(async (id) => {
    const { selectedComponentIds } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    selectedComponentIds.set(new Set([id]));
  }, id);
  await kit.settle(300);
  await props.locator('.tab-icon[title="Ribbon"]').click();
  // The tab's editor is loaded when it is first opened, and the dev server compiles it then.
  await props.getByRole('button', { name: 'Convert to Parts' }).waitFor({ timeout: DEV_SERVER_FIRST_LOAD_MS });
  const expand = async () => {
    const collapsed = props.locator('.header-toggle[aria-expanded="false"]');
    while (await collapsed.count()) await collapsed.first().click();
  };
  const chips = props.getByRole('tablist', { name: 'Ribbon parts' });

  await step('before converting, the tab shows Convert to Parts and no part chips', async () => {
    assert.equal(await chips.count(), 0);
  });

  await props.getByRole('button', { name: 'Convert to Parts' }).click();
  await chips.waitFor({ timeout: DEV_SERVER_FIRST_LOAD_MS });
  await kit.settle(300);
  await expand();

  await step('after converting, nine chips and a green dot on each part a realistic wheel draws', async () => {
    assert.equal(await chips.getByRole('tab').count(), 9);
    assert.equal(await chips.locator('.dot.drawn').count(), 8, 'all but the strip\'s fill');
    assert.equal(await props.getByRole('combobox', { name: 'Style' }).count(), 0, 'the style field is hidden');
  });

  await step('the Ridges section: a fixed count draws that many grip lines', async () => {
    await chips.getByRole('tab', { name: 'Ridges' }).click();
    await kit.settle(150);
    await expand();
    const count = props.getByRole('textbox', { name: 'Count', exact: true });
    assert.equal(await count.inputValue(), '0', 'automatic');
    await count.fill('12'); await count.press('Enter'); await kit.settle(200);
    assert.equal((await part(id, 'ridges')).patternCount, 12);
    // A line and its highlight per ridge, less those within 2% of the ends.
    const lines = await page.locator('.canvas-control [data-part="ridges"] line').count();
    assert.ok(lines > 0 && lines <= 24 && lines % 2 === 0, `${lines} lines`);
  });

  await step('the glow shows only while touched; set to Always it draws at rest', async () => {
    await chips.getByRole('tab', { name: 'Glow' }).click();
    await kit.settle(150);
    await expand();
    assert.equal(await props.getByRole('combobox', { name: 'Shows' }).inputValue(), 'only');
    assert.equal(await page.locator('.canvas-control [data-part="glow"]').count(), 0, 'not drawn at rest');
    await props.getByRole('combobox', { name: 'Shows' }).selectOption('always');
    await kit.settle(200);
    assert.equal((await part(id, 'glow')).touch, 'always');
    assert.equal(await page.locator('.canvas-control [data-part="glow"]').count(), 1, 'drawn at rest now');
  });

  await step('Grow Across makes the bezel wider by twice the value', async () => {
    await chips.getByRole('tab', { name: 'Bezel' }).click();
    await kit.settle(150);
    await expand();
    const before = await box('bezel');
    const grow = props.getByRole('textbox', { name: 'Grow Across', exact: true });
    assert.equal(await grow.inputValue(), '2');
    await grow.fill('5'); await grow.press('Enter'); await kit.settle(200);
    const after = await box('bezel');
    assert.ok(Math.abs(after.w - before.w - 6) < 0.1, `${before.w} then ${after.w}`);
  });

  await step('Turn Parts Off draws the wheel from its style again', async () => {
    await props.getByRole('button', { name: 'Turn Parts Off' }).click();
    await kit.settle(250);
    assert.equal(await chips.count(), 0);
    assert.equal(await page.locator('.canvas-control [data-part]').count(), 0);
  });

  await step('no page errors', async () => assert.deepEqual(kit.failures, []));
} finally {
  await kit.close();
}

console.log(results.join('\n'));
const failed = results.filter((line) => line.includes('FAIL')).length;
console.log(failed ? `ribbon tab: ${failed} failed` : 'ribbon tab: all checks passed');
process.exit(failed ? 1 : 0);
