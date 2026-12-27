/**
 * What an animation does when it is set off again while it still plays, and when the state that
 * holds it ends (utils/animationFollowUps.js), in the editor and in Preview with the real mouse,
 * read from the browser's own running animations (document.getAnimations()):
 *
 *   - The Animation tab asks each question only of an animation it applies to: a loop while hovered
 *     is asked what it does when the state ends (and how long a glide takes), a pop on a click what
 *     it does when clicked again; the answers are stored on the animation.
 *   - Finish the round: the pointer leaves a hover loop 1.1 s in and the browser carries on with the
 *     SAME animation, not restarted, now counting to the end of the pair it is in, then stops. This
 *     is the one that rests on the browser: changing a running CSS animation's count, nothing else,
 *     must not start it over.
 *   - Glide back: the loop gives way to a short animation from the pose it had reached.
 *   - Carry on from here: a second click during a pop starts one from the scale it had reached.
 *   - Finish, then once more: a second click changes nothing until the first pop ends, and then it
 *     plays again, though nothing else redraws the knob then.
 *   - A hover loop on the types that had no states (a Group, a Label, a Meter, a Keyboard), which
 *     start with quiet ones now: it plays under the pointer and stops when it leaves, and on the
 *     Group the same run goes on while the pointer is over a knob inside it.
 *   - And on those still ones nothing can be pressed: the Label and the Meter are no buttons and no
 *     Tab stops (the Meter, named for a screen reader, an image of that name), the Group a group,
 *     and Tab from the Label goes past the Meter to the Keyboard, which is a group a reader calls a
 *     piano keyboard, not a button.
 *
 *   node browser-checks/animationFollowUps.mjs
 */
import assert from 'node:assert/strict';
import { boot } from './behaviourKit.mjs';

const kit = await boot({ width: 1700, height: 1000 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };

const GLOW_MS = 800;
// At 4×, the two real clicks landed 687 ms apart even with a 100 ms wait.
// Keep the pop alive across both clicks so the second can inherit its pose.
const POP_MS = 1600;
const glow = (release, extra = {}) => ({
  _type: 'Animation', name: 'glow', enabled: true, kind: 'keyframes', duration: GLOW_MS, delay: 0, easing: 'linear', iterations: 'infinite',
  direction: 'alternate', release, trigger: { type: 'stateChange', from: ['*'], to: ['hover'] }, targets: [{ path: 'Transform' }],
  frames: [{ at: 0, opacity: 1 }, { at: 1, opacity: 0.6 }], ...extra,
});
const pop = (again) => ({
  _type: 'Animation', name: 'pop', enabled: true, kind: 'keyframes', duration: POP_MS, delay: 0, easing: 'linear', iterations: 1,
  again, trigger: { type: 'event', event: 'click' }, targets: [{ path: 'Transform' }],
  frames: [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.2 }, { at: 1, scale: 1 }],
});

/** The control's keyframe animations the browser is running, as it reports them. */
const running = () => page.evaluate(() => document.getAnimations()
  .filter((animation) => String(animation.animationName ?? '').startsWith('ce-kf-') && animation.playState === 'running')
  .map((animation) => {
    const timing = animation.effect.getTiming();
    const first = animation.effect.getKeyframes()[0] ?? {};
    return {
      name: animation.animationName, time: Number(animation.currentTime), duration: timing.duration, iterations: timing.iterations,
      scale: first.scale ?? null, opacity: first.opacity ?? null,
    };
  }));
const ofLength = (list, ms) => list.filter((animation) => animation.duration === ms);
const wait = (ms) => page.waitForTimeout(ms);

try {
  await kit.fresh();
  const id = await kit.make('Knob', { 'Transform.x': 300, 'Transform.y': 260, 'Transform.width': 160, 'Transform.height': 160 });
  await kit.set(id, { 'Animations.enabled': true, 'Animations.glow': glow('round'), 'Animations.pop': pop('carry'),
    'Animations.plus': { _type: 'Animation', name: 'plus', enabled: true, kind: 'emit', shows: 'words', words: '+1', duration: 500, delay: 0,
      trigger: { type: 'event', event: 'doubleClick' } } });

  // --- The tab ---------------------------------------------------------------------------------
  await page.evaluate(async (id) => { (await window.__ceImport('/src/CE_Application/stores/panels.js')).selectComponent(id); }, id);
  await kit.settle(400);
  await page.getByRole('button', { name: /DOCK/i }).first().click();
  await page.locator('[role="tab"]').filter({ hasText: /^\s*Animation$/ }).first().click();
  await kit.settle(900);
  // Waited for, not settled for: the tab loads its editor the first time it opens, which on a busy
  // machine (three checks at once) took longer than the settle above.
  const pick = async (name) => {
    const found = await page.waitForFunction((name) => {
      const row = [...document.querySelectorAll('.arow')].find((candidate) => candidate.querySelector('.nm')?.textContent.trim().split(/\s/)[0] === name);
      row?.click();
      return !!row;
    }, name, { timeout: 20_000 }).then(() => true, () => false);
    assert.ok(found, `the list has ${name}`);
    await kit.settle(300);
  };
  const options = (which) => page.evaluate((which) => [...document.querySelectorAll(`[${which}] select option`)].map((option) => option.textContent.trim()), which);
  const chosen = (which) => page.evaluate((which) => document.querySelector(`[${which}] select`)?.value ?? null, which);
  const stored = (name) => page.evaluate(async ({ id, name }) => {
    const { panels } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    let list; panels.subscribe((value) => { list = value; })();
    const find = (controls) => controls.find((control) => control._children.Core.id === id);
    const control = list.map((panel) => find(panel.controls ?? [])).find(Boolean);
    return JSON.parse(JSON.stringify(control._children.Animations._children[name]));
  }, { id, name });

  await pick('glow');
  const glowAsked = { again: await options('data-again'), release: await options('data-release'), value: await chosen('data-release') };
  await page.selectOption('[data-release] select', 'glide');
  await kit.settle(300);
  const glideRow = await page.locator('.r').filter({ hasText: /^\s*Glide/ }).count();
  const glideStored = (await stored('glow')).release;
  await page.selectOption('[data-release] select', 'round');
  await kit.settle(300);
  await pick('plus');
  const wordsAsked = { again: await options('data-again'), release: await options('data-release') };
  await pick('pop');
  const popAsked = { again: await options('data-again'), release: await options('data-release'), value: await chosen('data-again') };
  await page.selectOption('[data-again] select', 'queue');
  await kit.settle(300);
  const queueStored = (await stored('pop')).again;
  await page.selectOption('[data-again] select', 'carry');
  await kit.settle(300);
  check('the tab asks a hover loop what it does when its state ends, and a pop what it does when clicked again; each answer is stored', () => {
    assert.deepEqual(glowAsked, { again: [], release: ['Stop at once', 'Finish the round', 'Glide back'], value: 'round' });
    assert.equal(glideRow, 1, 'a glide back says how long it takes');
    assert.equal(glideStored, 'glide');
    assert.deepEqual(popAsked, { again: ['Start over', 'Let it finish', 'Carry on from here', 'Finish, then once more'], release: [], value: 'carry' });
    assert.equal(queueStored, 'queue');
    assert.deepEqual(wordsAsked, { again: ['Start over', 'Let it finish', 'Finish, then once more'], release: [] }, 'words thrown have no pose to carry on from');
  });
  await page.keyboard.press('Escape');

  // --- Preview, the real mouse -----------------------------------------------------------------
  await kit.preview(true);
  await kit.settle(600);
  const box = await page.locator(`[data-control-id="${id}"]`).first().boundingBox();
  const centre = { x: box.x + box.width / 2, y: box.y + box.height / 2 };
  const away = { x: box.x + box.width + 260, y: box.y + box.height + 160 };

  // Finish the round.
  await page.mouse.move(away.x, away.y);
  await wait(200);
  await page.mouse.move(centre.x, centre.y);
  await wait(1100);
  const looping = ofLength(await running(), GLOW_MS);
  // The browser can finish the pair while the mouse move travels back to
  // Node. Record the handoff on the page, before the pointer leaves.
  const release = await page.evaluateHandle(duration => {
    const run = { frames: [] };
    window.addEventListener('pointermove', () => {
      const start = performance.now();
      const sample = () => {
        const active = document.getAnimations()
          .filter(a => a.animationName?.startsWith('ce-kf-') && a.playState === 'running' && a.effect.getTiming().duration === duration)
          .map(a => ({ name: a.animationName, time: Number(a.currentTime), iterations: a.effect.getTiming().iterations }));
        run.frames.push(active);
        // Leave 300 ms after the observed pair ends, even on a late release.
        const finishing = active.find(a => Number.isFinite(a.iterations));
        if (finishing && !run.checkAfter) {
          run.checkAfter = performance.now() + finishing.iterations * duration - finishing.time + 300;
        }
        if (performance.now() - start < 2 * duration) requestAnimationFrame(sample);
        else run.done = true;
      };
      requestAnimationFrame(sample);
    }, { once: true, capture: true });
    return run;
  }, GLOW_MS);
  await page.mouse.move(away.x, away.y);
  await page.waitForFunction(run => run.done && (!run.checkAfter || performance.now() >= run.checkAfter), release, { timeout: 5000 });
  const recorded = await release.evaluate(run => run.frames);
  await release.dispose();
  const finishing = recorded.find(frame => frame.some(a => Number.isFinite(a.iterations))) ?? [];
  // Left in its second round (later on a busy machine): it counts to the end of the pair it is in.
  const rounds = finishing[0]?.iterations ?? 0;
  const over = ofLength(await running(), GLOW_MS);
  check('Finish the round: left 1.1 s in, the same animation goes on, not restarted, to the end of the pair, then stops', () => {
    assert.equal(looping.length, 1, `hovered: ${JSON.stringify(looping)}`);
    assert.equal(looping[0].iterations, Infinity);
    assert.equal(finishing.length, 1, `left: ${JSON.stringify(finishing)}`);
    assert.equal(finishing[0].name, looping[0].name, 'the same animation, by name');
    assert.ok(finishing[0].time > looping[0].time, `its clock went on (${looping[0].time} → ${finishing[0].time}), not back to 0`);
    assert.ok(rounds >= 2 && rounds % 2 === 0, `counting to the end of a back-and-forth: ${rounds}`);
    assert.ok(rounds * GLOW_MS > finishing[0].time, 'still in the pair it was in');
    assert.deepEqual(over, [], 'and then it stopped');
  });

  // Glide back.
  await kit.set(id, { 'Animations.glow': glow('glide', { releaseMs: 400 }) });
  await kit.settle(300);
  await page.mouse.move(centre.x, centre.y);
  await wait(1100);
  const before = ofLength(await running(), GLOW_MS);
  await page.mouse.move(away.x, away.y);
  await wait(60);
  const gliding = ofLength(await running(), 400);
  check('Glide back: the loop gives way to a short animation from the pose it had reached', () => {
    assert.equal(before.length, 1);
    assert.equal(gliding.length, 1, `left: ${JSON.stringify(gliding)}`);
    assert.ok(gliding[0].opacity > 0.6 && gliding[0].opacity < 1, `from where it was: ${gliding[0].opacity}`);
    assert.equal(gliding[0].iterations, 1);
  });
  await wait(500);
  await kit.set(id, { 'Animations.glow': { ...glow('stop'), enabled: false } });
  await kit.settle(300);

  // Carry on from here.
  await page.mouse.move(centre.x, centre.y);
  await wait(200);
  await page.mouse.down(); await page.mouse.up();
  await wait(POP_MS / 4);
  const first = ofLength(await running(), POP_MS);
  await page.mouse.down(); await page.mouse.up();
  await wait(30);
  const carried = ofLength(await running(), POP_MS);
  check('Carry on from here: clicked again during a pop, it starts again from the scale it had reached', () => {
    assert.equal(first.length, 1, `first: ${JSON.stringify(first)}`);
    assert.equal(first[0].scale, '1');
    assert.equal(carried.length, 1, `again: ${JSON.stringify(carried)}`);
    assert.notEqual(carried[0].name, first[0].name, 'a new run');
    const from = Number(carried[0].scale);
    assert.ok(from > 1.02 && from < 1.2, `from the pose, not from 1: ${carried[0].scale}`);
  });
  await wait(POP_MS + 200);

  // Finish, then once more. Use a longer pop here too: two clicks and two reads took
  // more than 400 ms on a busy runner, so the first had rightly ended and the second begun before the
  // read that wanted the first still going (CI, 2026-12-10).
  const QUEUE_MS = 1200;
  await kit.set(id, { 'Animations.pop': { ...pop('queue'), duration: QUEUE_MS } });
  await kit.settle(300);
  await page.mouse.down(); await page.mouse.up();
  await wait(100);
  const one = ofLength(await running(), QUEUE_MS);
  await page.mouse.down(); await page.mouse.up();
  await wait(60);
  const still = ofLength(await running(), QUEUE_MS);
  await wait(QUEUE_MS);
  const two = ofLength(await running(), QUEUE_MS);
  check('Finish, then once more: a second click changes nothing until the pop ends, and then it plays again', () => {
    assert.equal(one.length, 1);
    assert.equal(still.length, 1);
    assert.equal(still[0].name, one[0].name, 'the first goes on');
    assert.ok(still[0].time > one[0].time, 'not restarted');
    assert.equal(two.length, 1, `then: ${JSON.stringify(two)}`);
    assert.notEqual(two[0].name, one[0].name, 'once more, a run of its own');
    assert.ok(two[0].time < QUEUE_MS, 'begun when the first ended');
  });

  // A colour on its way to or from the control's own, carried on: it plays on from where it was. On a
  // Button, whose box paints its fill (a knob draws its own and takes no fill frames on the control).
  // A longer pop here too: read 30 ms after a click that lands past its middle, a
  // 400 ms fill had sometimes reached its end on a busy machine (2026-12-10), and had rightly stopped.
  const LONG_MS = 1200;
  await kit.preview(false);
  const button = await kit.make('Button', { 'Transform.x': 40, 'Transform.y': 40, 'Transform.width': 160, 'Transform.height': 60 });
  await kit.set(button, { 'Animations.enabled': true,
    'Animations.pop': { ...pop('carry'), duration: LONG_MS, frames: [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.2, fill: 'FFFF3040' }, { at: 1, scale: 1 }] } });
  await kit.preview(true);
  await kit.settle(600);
  const buttonBox = await page.locator(`[data-control-id="${button}"]`).first().boundingBox();
  await page.mouse.move(buttonBox.x + buttonBox.width / 2, buttonBox.y + buttonBox.height / 2);
  await wait(200);
  const paintRuns = () => page.evaluate(() => document.getAnimations()
    .filter((animation) => /^ce-kf-(paint|shape|stroke)-/.test(String(animation.animationName ?? '')) && animation.playState === 'running')
    // Where it is in its run: its clock less its delay, which is negative for one that starts partway.
    .map((animation) => ({ name: animation.animationName, time: Number(animation.currentTime) - Number(animation.effect.getTiming().delay) })));
  await page.mouse.down(); await page.mouse.up();
  await wait(300);
  const paintBefore = await paintRuns();
  // Past its middle, so the fill is on its way back from red to the Button's own colour.
  await wait(400);
  const late = ofLength(await running(), LONG_MS).filter((animation) => !/^ce-kf-(paint|shape|stroke|text|gradient|image)-/.test(animation.name));
  await page.mouse.down(); await page.mouse.up();
  await wait(30);
  const paintAfter = await paintRuns();
  const scaleAfter = ofLength(await running(), LONG_MS);
  check('Carry on from here, with a colour on its way back to the control\'s own: the scale starts from its pose, the colour plays on from where it was', () => {
    assert.ok(paintBefore.length >= 1, `the fill is playing: ${JSON.stringify(paintBefore)}`);
    assert.equal(late.length, 1, 'the first pop still going');
    assert.ok(late[0].time > LONG_MS / 2, `past its middle: ${late[0].time}`);
    assert.ok(paintAfter.length >= 1, `and plays on: ${JSON.stringify(paintAfter)}`);
    assert.ok(paintAfter.every((animation) => animation.time > LONG_MS / 2), `from where it was, not from 0: ${JSON.stringify(paintAfter)}`);
    const carried = scaleAfter.find((animation) => animation.scale !== null);
    assert.ok(carried && carried.time < LONG_MS / 2, `the scale's own run started at the click, the old one was past its middle: ${JSON.stringify(scaleAfter)}`);
    const from = Number(carried.scale);
    assert.ok(from > 1 && from < 1.2, `from its pose, on its way back down: ${carried.scale}`);
  });

  // --- A hover loop on the types that had no states (2026-12-08) --------------------------------
  // A Group, a Label, a Meter and a Keyboard started without States, so a loop keyed to Hover had
  // nothing to play on and never played. Each starts with quiet states now (models/componentTypes.js
  // QUIET_STATES_BY_TYPE). The real mouse on each plays the loop and taking it away stops it; on the
  // Group it plays on, the same run, while the pointer is over a knob inside it, as CSS has a
  // container hovered while any of its children is.
  await kit.preview(false);
  await kit.fresh();
  // All inside the panel, which a fresh one keeps small; the Group last: a control made while a
  // container is selected goes inside it.
  const quiet = {
    label: await kit.make('Label', { 'Transform.x': 340, 'Transform.y': 20, 'Transform.width': 160, 'Transform.height': 40 }),
    meter: await kit.make('Meter', { 'Transform.x': 340, 'Transform.y': 80, 'Transform.width': 50, 'Transform.height': 140 }),
    keyboard: await kit.make('Keyboard', { 'Transform.x': 20, 'Transform.y': 230, 'Transform.width': 420, 'Transform.height': 110 }),
  };
  const inner = await kit.make('Knob', { 'Transform.width': 90, 'Transform.height': 90 });
  quiet.group = await kit.make('Group', { 'Transform.x': 20, 'Transform.y': 20, 'Transform.width': 300, 'Transform.height': 190 });
  await page.evaluate(async ({ inner, group }) => {
    const { reparentControls } = await window.__ceImport('/src/CE_Application/stores/controls.js');
    reparentControls([{ id: inner, x: 190, y: 60 }], group);
  }, { inner, group: quiet.group });
  for (const id of Object.values(quiet)) await kit.set(id, { 'Animations.enabled': true, 'Animations.glow': glow('stop') });
  await kit.set(quiet.meter, { 'Core.screenReaderText': 'Input level' });
  const quietStates = await page.evaluate(async (ids) => {
    const { panels, activePanelId } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const get = (store) => { let value; store.subscribe((v) => { value = v; })(); return value; };
    const live = get(panels).find((panel) => panel.id === get(activePanelId));
    return Object.fromEntries(Object.entries(ids).map(([key, id]) => {
      const flat = (controls, out = []) => { for (const c of controls ?? []) { out.push(c); flat(Object.values(c?._children?.Children?._children ?? {}), out); } return out; };
      const control = flat(live.controls).find((entry) => entry._children.Core.id === id);
      return [key, Object.keys(control?._children?.States?._children ?? {})];
    }));
  }, quiet);
  await kit.preview(true);
  await kit.settle(700);
  /** The glow's runs on this control's own element (not a control inside it), as the browser reports them. */
  const glowOn = (id) => page.evaluate(({ id, ms }) => document.getAnimations()
    .filter((animation) => String(animation.animationName ?? '').startsWith('ce-kf-') && animation.playState === 'running'
      && animation.effect?.getTiming?.().duration === ms
      && animation.effect?.target?.closest?.('[data-control-id]')?.getAttribute('data-control-id') === id)
    .map((animation) => ({ name: animation.animationName, time: Number(animation.currentTime) })), { id, ms: GLOW_MS });
  const boxOf = async (id) => page.locator(`[data-control-id="${id}"]`).first().boundingBox();
  const far = { x: 1600, y: 940 };
  const hovered = {};
  for (const [key, id] of Object.entries(quiet)) {
    const b = await boxOf(id);
    await page.mouse.move(far.x, far.y);
    await wait(200);
    const before = await glowOn(id);
    // The Group by an empty corner, away from the knob; the rest by the middle.
    const at = key === 'group' ? { x: b.x + 24, y: b.y + b.height - 24 } : { x: b.x + b.width / 2, y: b.y + b.height / 2 };
    await page.mouse.move(at.x, at.y, { steps: 4 });
    await wait(450);
    const during = await glowOn(id);
    let overChild = null;
    if (key === 'group') {
      const k = await boxOf(inner);
      await page.mouse.move(k.x + k.width / 2, k.y + k.height / 2, { steps: 4 });
      await wait(300);
      overChild = await glowOn(id);
    }
    await page.mouse.move(far.x, far.y, { steps: 4 });
    await wait(250);
    hovered[key] = { before, during, overChild, after: await glowOn(id) };
  }
  check('a hover loop plays on a Group, a Label, a Meter and a Keyboard, which start with quiet states, and stops when the pointer leaves', () => {
    assert.deepEqual(quietStates, {
      label: ['Hover', 'Pressed', 'Disabled'],
      meter: ['Hover', 'Pressed', 'Disabled'],
      keyboard: ['Hover', 'Pressed', 'Focused', 'Disabled'],
      group: ['Hover', 'Pressed', 'Focused', 'Disabled'],
    });
    for (const [key, run] of Object.entries(hovered)) {
      assert.equal(run.before.length, 0, `${key}: nothing before the pointer came: ${JSON.stringify(run.before)}`);
      assert.equal(run.during.length, 1, `${key}: the loop plays under the pointer: ${JSON.stringify(run.during)}`);
      assert.equal(run.after.length, 0, `${key}: and stops when it leaves: ${JSON.stringify(run.after)}`);
    }
  });
  check('the Group stays hovered while the pointer is over the knob inside it: the same run goes on', () => {
    const { during, overChild } = hovered.group;
    assert.equal(overChild.length, 1, `over the knob: ${JSON.stringify(overChild)}`);
    assert.equal(overChild[0].name, during[0].name);
    assert.ok(overChild[0].time > during[0].time, `its clock went on (${during[0].time} → ${overChild[0].time}), not back to 0`);
  });

  // --- And none of the still ones is a button (2026-12-08) ---------------------------------------
  // Preview read a missing Behavior section as a trigger, so the live Label and the Meter were
  // role="button" with a Tab stop, and so was the Group (off the Tab order by its Mouse section).
  // Nothing on any of them can be pressed (utils/coreAccessibility.js roleWithNothingToOperate).
  const seen = (id) => page.evaluate((id) => {
    const el = document.querySelector(`[data-control-id="${id}"]`);
    return { role: el?.getAttribute('role') ?? null, tabindex: el?.getAttribute('tabindex') ?? null, label: el?.getAttribute('aria-label') ?? null,
      kind: el?.getAttribute('aria-roledescription') ?? null };
  }, id);
  const roles = { label: await seen(quiet.label), meter: await seen(quiet.meter), keyboard: await seen(quiet.keyboard),
    group: await seen(quiet.group), knob: await seen(inner) };
  await page.evaluate((id) => document.querySelector(`[data-control-id="${id}"]`)?.focus(), quiet.label);
  await page.keyboard.press('Tab');
  await wait(150);
  const tabbedTo = await page.evaluate(() => document.activeElement?.closest?.('[data-control-id]')?.getAttribute('data-control-id') ?? null);
  check('a Label, a Meter and a Group are no buttons and no Tab stops; Tab from the Label passes the Meter for the Keyboard', () => {
    assert.deepEqual({ role: roles.label.role, tabindex: roles.label.tabindex }, { role: null, tabindex: '-1' });
    assert.deepEqual(roles.meter, { role: 'img', tabindex: '-1', label: 'Input level', kind: null }, 'a meter its author named is read as an image of that name');
    assert.deepEqual({ role: roles.group.role, tabindex: roles.group.tabindex }, { role: 'group', tabindex: '-1' });
    assert.deepEqual({ role: roles.knob.role, tabindex: roles.knob.tabindex }, { role: 'slider', tabindex: '0' });
    assert.equal(roles.keyboard.tabindex, '0', 'the Keyboard has no Behavior section either and takes keys: it keeps its stop');
    assert.equal(tabbedTo, quiet.keyboard);
  });
  // The performance controls were buttons too (2026-12-10): "Keyboard, button". A group a reader
  // names by its kind (utils/coreAccessibility.js performanceKindOf); the knob is still a slider.
  check('the Keyboard is a group a reader calls a piano keyboard, not a button', () => {
    assert.deepEqual({ role: roles.keyboard.role, kind: roles.keyboard.kind }, { role: 'group', kind: 'piano keyboard' });
    assert.equal(roles.knob.kind, null);
  });

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('animationFollowUps: all checks passed');
} finally {
  await kit.close();
}
