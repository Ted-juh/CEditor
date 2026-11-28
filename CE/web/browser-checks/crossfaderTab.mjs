// The Crossfader tab's parts editor (sections/CrossfaderPartsEditor.svelte), driven in the real editor:
// Convert to Parts, the part chips, the handle's length in px and then in % (the handle keeps its size
// on screen), a fill that stops at a side's gain, the drop shadow, and Turn Parts Off.
//
// Run:  node browser-checks/crossfaderTab.mjs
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
  const id = await kit.make('Crossfader', { 'Transform.width': 300, 'Transform.height': 60, 'Crossfader.handleStyle': 'blade' });
  await page.evaluate(async (id) => {
    const { selectedComponentIds } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    selectedComponentIds.set(new Set([id]));
  }, id);
  await kit.settle(300);
  await props.locator('.tab-icon[title="Crossfader"]').click();
  // The tab's editor is loaded when it is first opened, and the dev server compiles it then.
  await props.getByRole('button', { name: 'Handle design' }).waitFor({ timeout: DEV_SERVER_FIRST_LOAD_MS });
  const expand = async () => {
    const collapsed = props.locator('.header-toggle[aria-expanded="false"]');
    while (await collapsed.count()) await collapsed.first().click();
  };
  await expand();
  const chips = props.getByRole('tablist', { name: 'Crossfader parts' });

  await step('before converting, the tab shows Convert to Parts and no part chips', async () => {
    assert.equal(await props.getByRole('button', { name: 'Convert to Parts' }).count(), 1);
    assert.equal(await chips.count(), 0);
  });

  await props.getByRole('button', { name: 'Convert to Parts' }).click();
  await chips.waitFor({ timeout: DEV_SERVER_FIRST_LOAD_MS });
  await kit.settle(300);
  await expand();

  await step('after converting, nine chips, a green dot on each part that is drawn', async () => {
    assert.equal(await chips.getByRole('tab').count(), 9);
    const drawn = await chips.locator('.dot.drawn').count();
    assert.equal(drawn, 7, 'all but the two gain bars');
    assert.equal(await props.getByRole('button', { name: 'Turn Parts Off' }).count(), 1);
  });

  await step('the Handle is chosen first: it moves with the handle, cannot fill, and is 12 px long', async () => {
    assert.equal(await props.getByRole('combobox', { name: 'Moves with' }).inputValue(), 'handle');
    assert.equal(await props.getByRole('combobox', { name: 'Fill', exact: true }).isDisabled(), true);
    assert.equal(await props.getByRole('textbox', { name: 'Length', exact: true }).inputValue(), '12');
    assert.equal(await props.getByRole('combobox', { name: 'Length unit' }).inputValue(), 'px');
  });

  await step('a new length in px draws the handle that long', async () => {
    const length = props.getByRole('textbox', { name: 'Length', exact: true });
    await length.fill('20'); await length.press('Enter'); await kit.settle(200);
    assert.equal((await part(id, 'handle'))._children.Layout.width, 20);
    const b = await box('handle');
    assert.ok(b && Math.abs(b.w - 20) < 0.1, `handle drawn ${b?.w} px long`);
  });

  await step('switching the length to % converts it, and the handle keeps its size', async () => {
    await props.getByRole('combobox', { name: 'Length unit' }).selectOption('percent');
    await kit.settle(200);
    const layout = (await part(id, 'handle'))._children.Layout;
    assert.equal(layout.widthUnit, 'percent');
    assert.ok(Math.abs(layout.width - (20 / 280) * 100) < 0.01, `stored ${layout.width}%`);
    const b = await box('handle');
    assert.ok(b && Math.abs(b.w - 20) < 0.05, `handle drawn ${b?.w} px long`);
  });

  await step('the drop shadow moves with Right', async () => {
    const right = props.getByRole('textbox', { name: 'Right', exact: true });
    await right.fill('5'); await right.press('Enter'); await kit.settle(200);
    const transform = await page.evaluate(() => document.querySelector('.canvas-control [data-part-shadow="handle"]')?.getAttribute('transform'));
    assert.equal(transform, 'translate(5 3)');
  });

  await step('the A Fill fills from the A end up to the handle, and can stop at the gain of side A', async () => {
    await chips.getByRole('tab', { name: 'A Fill' }).click();
    await kit.settle(150);
    assert.equal(await props.getByRole('combobox', { name: 'Moves with' }).inputValue(), 'travel');
    assert.equal(await props.getByRole('combobox', { name: 'Fill', exact: true }).inputValue(), 'start');
    assert.equal(await props.getByRole('combobox', { name: 'Fill up to' }).inputValue(), 'mix');
    const before = await box('fillA');
    await props.getByRole('combobox', { name: 'Fill up to' }).selectOption('gainA');
    await kit.settle(200);
    assert.equal((await part(id, 'fillA')).source, 'gainA');
    const after = await box('fillA');
    // At the centre, the A fill reaches the handle (half the travel); at A's equal-power gain, 0.707 of it.
    assert.ok(Math.abs(before.w - 140) < 0.5 && Math.abs(after.w - 280 * Math.SQRT1_2) < 0.5, `${before.w} then ${after.w}`);
  });

  await step('Turn Parts Off draws the crossfader from its handle style again', async () => {
    await props.getByRole('button', { name: 'Turn Parts Off' }).click();
    await kit.settle(250);
    assert.equal(await chips.count(), 0);
    assert.equal(await page.locator('.canvas-control [data-part]').count(), 0);
    assert.equal(await props.getByRole('button', { name: 'Convert to Parts' }).count(), 1);
  });

  await step('no page errors', async () => assert.deepEqual(kit.failures, []));
} finally {
  await kit.close();
}

console.log(results.join('\n'));
const failed = results.filter((line) => line.includes('FAIL')).length;
console.log(failed ? `crossfader tab: ${failed} failed` : 'crossfader tab: all checks passed');
process.exit(failed ? 1 : 0);
