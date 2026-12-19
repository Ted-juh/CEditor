/**
 * The button tutorial, done by a hand in the real editor (layout/TutorialOverlay.svelte):
 *
 *   - offered once on a first start, and started from the offer
 *   - each step rings the thing to click, and the ring follows the clicks a step takes (the File
 *     menu, then New Panel, then the dialog's Create Panel)
 *   - where a step aims at one thing, a click elsewhere does nothing
 *   - each step moves on by itself when it is done: a panel made, a toggle added, named, coloured,
 *     given an on colour, bound to CC 64, turned on in Preview; the MIDI step by Next, Save skipped
 *     (no file dialog here), and Finish closes the layer
 *
 *   node browser-checks/tutorial.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { mkdirSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';
import { DOCK_STAGES } from '../src/CE_Application/tutorials/dockTour.js';

const shots = process.argv[2] || '';
if (shots) mkdirSync(shots, { recursive: true });
const kit = await boot({ width: 1500, height: 920 });
const { page } = kit;
// A browser a test drives is not offered the tutorial unless it asks (TutorialOverlay.svelte).
await page.addInitScript(() => { window.__ceOfferTutorial = true; });
await page.reload({ waitUntil: 'networkidle' });
await page.waitForSelector('.app', { timeout: 60000 });
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const shot = async (name) => { if (shots) await page.screenshot({ path: join(shots, `${name}.png`) }); };

/** The bubble's title and hint, and which element the ring is round. */
const state = () => page.evaluate(() => {
  const bubble = document.querySelector('.tutorial-bubble');
  const ring = document.querySelector('.tutorial-ring')?.getBoundingClientRect();
  return {
    open: !!bubble,
    offer: !!document.querySelector('.tutorial-bubble.offer'),
    title: bubble?.querySelector('.tb-title')?.textContent.replace('✓ ', '').trim() ?? '',
    count: bubble?.querySelector('.tb-count')?.textContent ?? '',
    hint: bubble?.querySelector('.tb-hint')?.textContent ?? '',
    ring: ring ? { x: ring.x + ring.width / 2, y: ring.y + ring.height / 2 } : null,
  };
});
/** Whether the ring is round the element a selector names. */
const ringedOn = (selector) => page.evaluate((selector) => {
  const ring = document.querySelector('.tutorial-ring')?.getBoundingClientRect();
  const el = [...document.querySelectorAll(selector)].find((e) => !e.closest('.tutorial-layer') && e.getBoundingClientRect().width > 0);
  if (!ring || !el) return false;
  const r = el.getBoundingClientRect();
  return Math.abs((ring.x + ring.width / 2) - (r.x + r.width / 2)) < 3 && Math.abs((ring.y + ring.height / 2) - (r.y + r.height / 2)) < 3;
}, selector);
const waitTitle = async (title, ms = 6000) => {
  const until = Date.now() + ms;
  while (Date.now() < until) { if ((await state()).title === title) return; await page.waitForTimeout(80); }
  throw new Error(`the tutorial did not reach "${title}": ${JSON.stringify(await state())}`);
};
const waitRing = async (selector, ms = 4000) => {
  const until = Date.now() + ms;
  while (Date.now() < until) { if (await ringedOn(selector)) return; await page.waitForTimeout(80); }
  throw new Error(`the ring is not round ${selector}: ${JSON.stringify(await state())}`);
};
const click = (selector) => page.locator(selector).first().click();
/** A value typed into a property cell's field and committed, as a person does. */
const typeInto = async (selector, value) => {
  const field = page.locator(selector).first();
  await field.click();
  await field.fill(value);
  await field.press('Enter');
};

// The offer, the first time the editor starts.
await page.waitForSelector('.tutorial-bubble.offer', { timeout: 6000 });
check('offered on a first start', () => {});
await shot('tutorial-0-offer');
await click('.tutorial-bubble.offer .tb-btn.primary');

await waitTitle('Start a panel');
await waitRing('[data-tour="menu-File"]');
check('step 1 rings the File menu', () => {});
await shot('tutorial-1-file-menu');

// A click away from the ring does nothing: the Edit menu stays shut.
await page.locator('[data-tour="menu-Edit"]').click({ force: true });
await page.waitForTimeout(250);
assert.equal(await page.locator('.dropdown').count(), 0, 'the Edit menu opened under the tutorial');
check('a click away from the ring is held back', () => {});

await click('[data-tour="menu-File"]');
await waitRing('[data-tour="menu-new-panel"]');
check('the ring moves to New Panel once the menu is open', () => {});
await click('[data-tour="menu-new-panel"]');
await waitRing('[data-tour="new-panel-create"]');
await shot('tutorial-1-dialog');
check('then to Create Panel, with the dialog lit round it', () => {});
await click('[data-tour="new-panel-create"]');

await waitTitle('Add a button');
await waitRing('[data-tour="insert-group-buttons"]');
await page.locator('[data-tour="insert-group-buttons"]').hover();
await waitRing('[data-tour="insert-ToggleButton"]');
await shot('tutorial-2-insert');
check('step 2 rings Buttons & Choices, then Toggle Button in its flyout', () => {});
await click('[data-tour="insert-ToggleButton"]');

await waitTitle('Name it');
const controlId = await page.evaluate(() => document.querySelector('[data-control-id]')?.getAttribute('data-control-id'));
const control = `[data-control-id="${controlId}"]`;
// Select it if it is not, then the Text tab, then the field.
if (await ringedOn(control)) await click(control);
await waitRing('[data-tab-id="text"]');
await click('[data-tab-id="text"]');
await waitRing('[data-tour="text-content"]');
await shot('tutorial-3-label');
await page.locator('[data-tour="text-content"]').fill('Hold');
await click('.text-edit-row .text-accept-btn');
check('step 3 leads to the Text tab and its field, and moves on once it is named', () => {});

await waitTitle('Give it a colour');
await waitRing('[data-tab-id="background"]');
await click('[data-tab-id="background"]');
await waitRing('[data-path="Background.Fill.colour"]');
await typeInto('[data-path="Background.Fill.colour"] input', 'FF2D6CDF');
check('step 4: the Background tab, its colour, done once the colour changes', () => {});

await waitTitle('A colour for on');
await waitRing('[data-tab-id="states"]');
await click('[data-tab-id="states"]');
await waitRing('[data-state-target="Selected"]');
await shot('tutorial-5-states');
await click('[data-state-target="Selected"]');
await waitRing('[data-tab-id="background"]');
await click('[data-tab-id="background"]');
await waitRing('[data-path="Background.Fill.colour"]');
await typeInto('[data-path="Background.Fill.colour"] input', 'FFF5B83D');
check('step 5: States, Selected, Background, its colour', () => {});

await waitTitle('Send MIDI');
assert.equal(await page.evaluate(async () => {
  const { stateEditScope } = await window.__ceImport('/src/CE_Application/stores/stateEditScope.js');
  let scope; stateEditScope.subscribe((v) => { scope = v; })();
  return scope?.mode ?? 'base';
}), 'base', 'the tabs went back to the button itself after the on colour');
await waitRing('[data-tab-id="devicebindings"]');
await click('[data-tab-id="devicebindings"]');
await waitRing('[data-tour="binding-add"]');
await click('[data-tour="binding-add"]');
await waitRing('[data-tour="binding-kind"]');
await page.locator('[data-tour="binding-kind"]').selectOption('midiControl');
await waitRing('[data-tour="binding-controller"]');
await shot('tutorial-6-binding');
await typeInto('[data-tour="binding-controller"]', '64');
check('step 6: Device, Add, Kind, Controller 64', () => {});

await waitTitle('Try it');
await waitRing('[data-tour="preview"]');
await click('[data-tour="preview"]');
await waitRing(control);
await click(control);
await shot('tutorial-7-on');
check('step 7: Preview, then the button turned on', () => {});

await waitTitle('See what it sends');
if ((await state()).hint.startsWith('Open the dock')) { await waitRing('[data-tour="toggle-display"]'); await click('[data-tour="toggle-display"]'); }
await waitRing('[data-tour="dock-tab-midi"]');
await click('[data-tour="dock-tab-midi"]');
await page.waitForSelector('[data-tour="dock-tab-midi"][aria-selected="true"]');
await page.waitForFunction(() => document.querySelector('.tb-hint')?.textContent.startsWith('With a synth'), null, { timeout: 3000 });
await page.waitForTimeout(300);
await waitRing('[data-tour="dock-tab-midi"]');
await shot('tutorial-8-monitor');
await click('.tutorial-bubble .tb-btn.primary');
check('step 8: the dock, its MIDI tab, then Next', () => {});

await waitTitle('Save it');
// No file dialog in a browser: skipped, as a person may.
await click('.tutorial-bubble .tb-btn:not(.primary):last-child');

await waitTitle('Make it a plug-in');
await waitRing('[data-tour="preview"]');
await click('[data-tour="preview"]');
await page.evaluate(async () => {
  const { clearSelection } = await window.__ceImport('/src/CE_Application/stores/panels.js');
  clearSelection();
});
await waitRing('[data-tab-id="export"]');
await click('[data-tab-id="export"]');
await page.waitForTimeout(300);
await shot('tutorial-10-export');
await click('.tutorial-bubble .tb-btn.primary');
await page.waitForTimeout(200);
check('step 10 ends on Finish, and the layer goes', () => {});
assert.equal((await state()).open, false);

// What the person made is still there: the panel, the button, named, coloured, bound.
const made = await page.evaluate(async (id) => {
  const get = (store) => { let v; store.subscribe((x) => { v = x; })(); return v; };
  const { panels } = await window.__ceImport('/src/CE_Application/stores/panels.js');
  const control = get(panels).flatMap((p) => p.controls ?? []).find((c) => c._children.Core.id === id);
  return {
    label: control?._children.Text.content,
    fill: control?._children.Background._children.Fill.colour,
    on: control?._children.States._children.Selected.patches.component['Background.Fill.colour'],
    cc: control?._children.DeviceBindings.bindings[0]?.controller,
  };
}, controlId);
check('the button is as the steps made it', () => assert.deepEqual(made, { label: 'Hold', fill: 'FF2D6CDF', on: 'FFF5B83D', cc: 64 }));

// The dock tour, from Help -> Tutorials: every tool of the dock opened in turn, each said what it is for.
await click('[data-tour="menu-Help"]');
await page.locator('.dropdown-item', { hasText: 'Tutorials' }).first().click();
await page.locator('.dropdown.submenu .dropdown-item', { hasText: 'A tour of the dock' }).first().click();
await waitTitle('A panel to look at').catch(() => {});
/** The dock tool the ring is round, if it is round one. */
const ringedTool = () => page.evaluate(() => {
  const ring = document.querySelector('.tutorial-ring')?.getBoundingClientRect();
  if (!ring) return '';
  const cx = ring.x + ring.width / 2;
  const cy = ring.y + ring.height / 2;
  for (const tab of document.querySelectorAll('[data-tour^="dock-tab-"]')) {
    const r = tab.getBoundingClientRect();
    if (Math.abs(r.x + r.width / 2 - cx) < 3 && Math.abs(r.y + r.height / 2 - cy) < 3) return tab.dataset.tour.slice('dock-tab-'.length);
  }
  return '';
});
const opened = [];
const titles = [];
const said = new Set();
for (let turn = 0; turn < 80; turn++) {
  const now = await state();
  if (!now.open) break;
  if (titles.at(-1) !== now.title) titles.push(now.title);
  said.add(now.hint);
  await page.waitForTimeout(250);
  const tool = await ringedTool();
  const active = await page.evaluate(() => document.querySelector('[data-tour^="dock-tab-"][aria-selected="true"]')?.dataset.tour.slice(9) ?? '');
  if (tool && tool !== active) {
    await click(`[data-tour="dock-tab-${tool}"]`);
    opened.push(tool);
    if (tool === 'routes') await shot('tutorial-dock-midi-stage');
    await page.waitForTimeout(250);
  } else if (await page.locator('.tutorial-bubble .tb-btn.primary').count()) {
    await click('.tutorial-bubble .tb-btn.primary');
    await page.waitForTimeout(300);
  } else {
    await page.waitForTimeout(300);
  }
}
check('the dock tour goes through its stages and ends', () => {
  assert.equal((opened.length && titles.at(-1)), 'Two at once', titles.join(' > '));
  assert.deepEqual(titles.filter((t) => !['A panel to look at', 'Open the dock'].includes(t)),
    ['How things look', 'Laying out the panel', 'Special controls', 'MIDI and the synth', 'Checking your work', 'Two at once']);
});
check('every tool of the dock was rung, opened, and said what it is for', () => {
  const tools = DOCK_STAGES.flatMap((stage) => stage.tools);
  assert.equal(tools.length, 22);
  const words = [...said].join(' ');
  assert.deepEqual(tools.filter((t) => !words.includes(t.says)).map((t) => t.id), []);
  // A tool already open as its stage begins is said and not rung; here none was.
  assert.deepEqual(tools.map((t) => t.id).filter((id) => !opened.includes(id)), []);
});
assert.equal((await state()).open, false);

// Connect your synth, with a synth the browser stands in for: a port, an input and a profile, as the
// app's native side would list them.
await page.evaluate(async () => {
  const device = await window.__ceImport('/src/CE_Application/stores/deviceProfiles.js');
  device.midiDestinations.set([{ id: 'previewOnly', type: 'previewOnly', name: 'Preview Only' }, { id: 'synth-out', type: 'hardwareOutput', name: 'Test Synth' }]);
  device.midiInputs.set([{ id: 'none', type: 'none', name: 'No MIDI Input' }, { id: 'synth-in', type: 'hardwareInput', name: 'Test Synth' }]);
  device.deviceProfiles.set([
    { id: 'test-cc-synth', name: 'Test CC Synth', manufacturer: 'Generic', parameterCount: 1 },
    { id: 'tutorial-synth', name: 'Tutorial Synth', manufacturer: 'Acme', parameterCount: 2 },
  ]);
  device.profileParameters.update((all) => ({ ...all, 'tutorial-synth': [
    { id: 'cutoff', name: 'Cutoff', group: 'Filter', type: 'integer', range: { min: 0, max: 127 }, default: 64 },
    { id: 'resonance', name: 'Resonance', group: 'Filter', type: 'integer', range: { min: 0, max: 127 }, default: 0 },
  ] }));
  const { startTutorial } = await window.__ceImport('/src/CE_Application/stores/tutorial.js');
  startTutorial('synth');
});
await waitTitle('Add a knob');
check('Connect your synth: a panel already in front is enough for the first step', () => {});
await page.locator('[data-tour="insert-group-values"]').hover();
await waitRing('[data-tour="insert-Knob"]');
await click('[data-tour="insert-Knob"]');

await waitTitle('Where the synth is');
if ((await state()).hint.startsWith('Open the dock')) { await waitRing('[data-tour="toggle-display"]'); await click('[data-tour="toggle-display"]'); }
await waitRing('[data-tour="dock-tab-ports"]');
await click('[data-tour="dock-tab-ports"]');
await waitRing('[data-tour="ports-output"]');
await shot('tutorial-synth-ports');
await page.locator('[data-tour="ports-output"]').selectOption('synth-out');
await waitTitle('Hearing it back');
await waitRing('[data-tour="ports-input"]');
await page.locator('[data-tour="ports-input"]').selectOption('synth-in');
check('Ports: the output, then the input', () => {});

await waitTitle('Which synth it is');
await waitRing('[data-tour="dock-tab-device"]');
await click('[data-tour="dock-tab-device"]');
await waitRing('[data-tour="device-profile"]');
await click('[data-tour="device-profile"] button');
await page.locator('.picker input[aria-label="Search profiles"]').fill('Tutorial');
await page.locator('.picker .row', { hasText: 'Tutorial Synth' }).first().click();
await waitRing('[data-tour="profile-use"]');
await shot('tutorial-synth-profile');
await click('[data-tour="profile-use"]');
check('Device: the profile picker, a synth chosen, Use for mainSynth', () => {});

await waitTitle('Give the knob a setting');
await waitRing('[data-tour="device-parameters"]');
await page.locator('[data-tour="device-parameters"] .parameter-row', { hasText: 'Cutoff' }).first().click();
check('the knob bound to Cutoff from the Device list', () => {});

await waitTitle('Let it send');
await waitRing('[data-tab-id="devicebindings"]');
await click('[data-tab-id="devicebindings"]');
await waitRing('[data-tour="binding-dryrun"]');
await shot('tutorial-synth-dryrun');
await click('[data-tour="binding-dryrun"] button');
check('Dry Run turned off on the Device tab', () => {});

await waitTitle('Turn it');
await waitRing('[data-tour="preview"]');
await click('[data-tour="preview"]');
const knob = await page.evaluate(async () => {
  const get = (s) => { let v; s.subscribe((x) => { v = x; })(); return v; };
  const { activePanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
  return get(activePanel).controls.find((c) => c._children.Core.controlType === 'Knob')._children.Core.id;
});
const knobSel = `[data-control-id="${knob}"]`;
await waitRing(knobSel);
const box = await page.locator(knobSel).first().boundingBox();
await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2);
await page.mouse.down();
for (let dy = 0; dy <= 80; dy += 8) await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2 - dy);
await page.mouse.up();
await waitTitle('Read the synth');
check('the knob turned in Preview', () => {});
await waitRing('[data-tour="device-sync"]');
await shot('tutorial-synth-sync');
await click('.tutorial-bubble .tb-btn.primary');
const synth = await page.evaluate(async (id) => {
  const get = (s) => { let v; s.subscribe((x) => { v = x; })(); return v; };
  const { activePanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
  const { deviceRoleMappings } = await window.__ceImport('/src/CE_Application/stores/deviceProfileStores.js');
  const b = get(activePanel).controls.find((c) => c._children.Core.id === id)._children.DeviceBindings.bindings[0];
  const m = get(deviceRoleMappings).mainSynth;
  return { out: m.midiDestination.id, in: m.midiInput.id, profile: m.profileId, parameter: b.parameterId, dryRun: b.dryRun };
}, knob);
check('the synth is connected as the steps left it', () => assert.deepEqual(synth, { out: 'synth-out', in: 'synth-in', profile: 'tutorial-synth', parameter: 'cutoff', dryRun: false }));
assert.equal((await state()).open, false);

assert.deepEqual(kit.failures, [], kit.failures.join('\n'));
await kit.close();
console.log('tutorial: the button tutorial runs from the offer to Finish, the dock tour from Help, and Connect your synth');
