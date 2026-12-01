/**
 * The Animation tab, driven in Chromium. Run with the rest: `npm run test:browser`.
 *
 * What it checks, in order of how badly it would hurt:
 *   - a target that animates nothing is marked on screen, and says which kind of nothing
 *   - two animations tying for one property are marked as a clash, and the loser says it loses
 *   - a trigger naming a state the control does not have is marked, and one click removes it
 *   - From/To are chips of the control's own states; Leaving and Origin write the trigger
 *   - removing a target writes the control, instead of asking you to hand-edit JSON
 *   - every easing is drawn as a real curve, and picking one writes it
 *   - the counts in the header and the list agree with the control
 *   - a rename is one undo step
 *   - there is no slider and no JSON box in the tab
 */
import { chromium } from 'playwright-core';
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { readFileSync } from 'node:fs';
import { extname, join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '../dist-scenery');
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.png': 'image/png' };

const server = createServer(async (req, res) => {
  try {
    const body = await readFile(join(ROOT, decodeURIComponent(req.url.split('?')[0])));
    res.writeHead(200, { 'content-type': TYPES[extname(req.url)] ?? 'application/octet-stream' });
    res.end(body);
  } catch { res.writeHead(404); res.end('not found'); }
});
await new Promise((resolve) => server.listen(0, resolve));

const executablePath = process.env.CHROMIUM_PATH ?? '/opt/pw-browsers/chromium-1194/chrome-linux/chrome';
const browser = await chromium.launch({ executablePath, args: ['--no-sandbox'] });
// The dock this tab lives in is wide and short: the owner's is about 1760 px across, and the dock
// opens 420 px tall for this tab, of which the tab strip takes some. The tab has to fit that.
const page = await browser.newPage({ viewport: { width: 1760, height: 390 } });
const failures = [];
page.on('pageerror', (error) => failures.push(String(error)));
page.on('console', (message) => {
  if (message.type() === 'error' && !/favicon/i.test(message.text()) && !/404 \(Not Found\)/.test(message.text())) {
    failures.push(message.text());
  }
});

await page.goto(`http://127.0.0.1:${server.address().port}/animationTab.html`);
await page.waitForFunction(() => window.__anim && document.querySelectorAll('.trow').length > 0);
await page.waitForTimeout(500);

const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const ev = (fn, arg) => page.evaluate(fn, arg);
const settle = () => page.waitForTimeout(320);

// --- The layout: one band and a strip, nothing below the fold ----------------------------------

const fit = await ev(() => window.__anim.tabScrolls());
const smallest = await ev(() => window.__anim.smallestText());
check('the tab fits the dock: neither it nor the page scrolls', () => {
  assert.deepEqual(fit, { tab: false, page: false });
});
check('and no text in it is under 12 px', () => {
  assert.ok(smallest >= 12, `the smallest text is ${smallest}px`);
});

// --- The dead targets, which is why the tab exists --------------------------------------------

const verdicts = await ev(() => window.__anim.targetVerdicts());
const dead = await ev(() => window.__anim.deadRows());
check('a target that animates nothing says so on the row', () => {
  assert.equal(verdicts.length, 5, `rows: ${verdicts.join(' | ')}`);
  assert.equal(dead.length, 2, `marked dead: ${dead.join(' | ')}`);
  assert.equal(verdicts.filter((v) => /does nothing/.test(v)).length, 2, verdicts.join(' | '));
});

check('and the two dead ones are the missing part and the text path', () => {
  assert.ok(dead.some((row) => /Text\.content/.test(row)), dead.join(' | '));
  assert.ok(dead.some((row) => /nosuchpart/.test(row)), dead.join(' | '));
  assert.ok(!dead.some((row) => /Background\.Fill\.colour/.test(row)), dead.join(' | '));
});

const working = verdicts.filter((v) => !/does nothing/.test(v));
check('and a target that works names what it animates — colour among them now', () => {
  // The fill colour target was this check's first dead one; the runtime animates colour now.
  assert.deepEqual(working.sort(), ['colour', 'opacity', 'transform']);
});

const notes = await ev(() => window.__anim.targetNotes());
check('and a colour target says what a fade cannot do', () => {
  assert.equal(notes.length, 1, notes.join(' | '));
  // Since the Paint engine (gradientPaint.js) a gradient glides; an image or a material still switches.
  assert.match(notes[0], /a gradient glides/);
  assert.match(notes[0], /An image or a material switches/);
});

const alarm = await ev(() => window.__anim.alarm());
check('the header counts the dead targets across every animation', () => {
  assert.match(alarm, /2 targets do nothing/);
});

// --- Editing the target list, which is a JSON box in the panel --------------------------------

const before = await ev(() => window.__anim.storedTargets('pressMotion'));
await ev(() => window.__anim.removeTarget(4));
await page.waitForTimeout(350);
const after = await ev(() => window.__anim.storedTargets('pressMotion'));
const rowsNow = await ev(() => window.__anim.targetCount());
check('removing a target writes the control — no JSON editing', () => {
  assert.equal(before.length, 5);
  assert.equal(after.length, 4, `left: ${after.join(', ')}`);
  assert.ok(!after.some((path) => /Text\.content/.test(path)), after.join(', '));
  assert.equal(rowsNow, 4, 'and the list redrew');
});

const alarmAfter = await ev(() => window.__anim.alarm());
check('and the dead count follows it down', () => {
  assert.match(alarmAfter, /1 target does nothing/);
});

// --- The easing curves ------------------------------------------------------------------------

const easings = await ev(() => window.__anim.easingNames());
const curves = await ev(() => window.__anim.easingCurves());
check('every easing is drawn: ten named curves, then custom and spring — the panel offers four', () => {
  assert.equal(easings.length, 12, `offered: ${easings.join(', ')}`);
  assert.ok(easings.includes('inQuad'), `the panel never offers inQuad: ${easings.join(', ')}`);
  assert.ok(easings.includes('outBack'), `the overshooting curves are drawn too: ${easings.join(', ')}`);
  assert.deepEqual(easings.slice(-2), ['custom', 'spring']);
  assert.equal(curves, 12, 'each one should have drawn a curve');
});

const linear = await ev(() => window.__anim.easingPathData('linear'));
const outCubic = await ev(() => window.__anim.easingPathData('outCubic'));
check('and the curves really differ — they are not twelve copies of one picture', () => {
  assert.equal(linear.length, 1);
  assert.notEqual(linear[0], outCubic[0], 'linear and outCubic drew the same path');
});

await ev(() => window.__anim.pickEasing('inQuad'));
await page.waitForTimeout(300);
check('picking a curve writes it to the control', async () => {});
assert.equal(await ev(() => window.__anim.storedEasing('pressMotion')), 'inQuad');
assert.equal(await ev(() => window.__anim.activeEasing()), 'inQuad');

await ev(() => window.__anim.pickEasing('custom'));
await settle();
const custom = await ev(() => window.__anim.storedAnimation('pressMotion'));
check('custom starts from the curve that was there, and opens the curve editor', async () => {});
assert.equal(custom.easing, 'custom');
assert.deepEqual(custom.bezier, [0.55, 0.085, 0.68, 0.53], 'inQuad\'s points');
assert.equal(await ev(() => window.__anim.bezierEditor()), true);

await ev(() => window.__anim.dragHandle(-40, -30));
await settle();
const dragged = await ev(() => window.__anim.storedAnimation('pressMotion'));
check('dragging a handle writes the new curve once, on release', () => {
  assert.equal(dragged.easing, 'custom');
  assert.ok(dragged.bezier[2] < custom.bezier[2], `x2 should move left: ${dragged.bezier}`);
  assert.ok(dragged.bezier[3] > custom.bezier[3], `y2 should move up: ${dragged.bezier}`);
  assert.deepEqual(dragged.bezier.slice(0, 2), custom.bezier.slice(0, 2), 'and the other handle stays');
});

await ev(() => window.__anim.pickEasing('spring'));
await settle();
const sprung = await ev(() => window.__anim.storedAnimation('pressMotion'));
check('spring writes its feel and shows its two cells; the drawn curve is kept for coming back', () => {
  assert.equal(sprung.easing, 'spring');
  assert.deepEqual(sprung.spring, { damping: 6, frequency: 12 });
  assert.deepEqual(sprung.bezier, dragged.bezier);
});
assert.deepEqual(await ev(() => window.__anim.springCells()), ['Damping', 'Bounce']);
assert.equal(await ev(() => window.__anim.bezierEditor()), false);

await ev(() => window.__anim.pickEasing('inQuad'));
await settle();
assert.equal(await ev(() => window.__anim.storedEasing('pressMotion')), 'inQuad');

// --- Adding a change, with the warning before the click ---------------------------------------

check('the row that asks what to add is closed until Add is pressed, and then stays open', async () => {});
assert.equal(await ev(() => window.__anim.addOpen()), false);
await ev(() => window.__anim.openAdd());
await settle();
assert.equal(await ev(() => window.__anim.addOpen()), true);

await ev(() => window.__anim.chooseChange('Fill colour'));
await page.waitForTimeout(300);
const warning = await ev(() => window.__anim.addWarning());
check('Fill colour, which this tab used to warn about before you added it, no longer warns', () => {
  // It was the reason the warning existed: the runtime had no colour bucket. It has one now.
  assert.equal(warning, '', `warning: ${warning}`);
});

await ev(() => window.__anim.chooseChange('Width'));
await page.waitForTimeout(300);
const noWarning = await ev(() => window.__anim.addWarning());
check('and it says nothing about a property that works', () => {
  assert.equal(noWarning, '', `unexpected warning: ${noWarning}`);
});

const countBefore = await ev(() => window.__anim.storedTargets('pressMotion'));
await ev(() => window.__anim.add());
await page.waitForTimeout(350);
const countAfter = await ev(() => window.__anim.storedTargets('pressMotion'));
check('adding writes a target the runtime accepts', () => {
  assert.equal(countAfter.length, countBefore.length + 1);
  assert.match(countAfter.at(-1), /Layout\.width$/);
});

// --- The animation list -----------------------------------------------------------------------

const names = await ev(() => window.__anim.animationNames());
check('every animation is listed, not one at a time in a dropdown', () => {
  assert.deepEqual(names, ['pressMotion', 'hoverGlow', 'pressEcho']);
});

const meta = await ev(() => window.__anim.animationMeta());
check('and each row says how long it runs', () => {
  assert.match(meta[0], /^90ms/);
  assert.match(meta[1], /^140ms/);
  assert.match(meta[2], /^60ms/);
});

// --- Clashes and unknown states, which triggers being real made possible ----------------------

const clashAlarm = await ev(() => window.__anim.clashAlarm());
const unknownAlarm = await ev(() => window.__anim.unknownAlarm());
const pressMarkers = await ev(() => window.__anim.rowMarkers('pressMotion'));
const echoMarkers = await ev(() => window.__anim.rowMarkers('pressEcho'));
const clashNotes = await ev(() => window.__anim.clashWarnings());
check('two animations tying for one part\'s scale on a press are a clash, and the earlier one loses', () => {
  assert.match(clashAlarm, /^1 clash$/);
  assert.ok(pressMarkers.includes('clash'), `pressMotion markers: ${pressMarkers.join(', ')}`);
  assert.ok(!echoMarkers.includes('clash'), 'the winner is not marked as losing');
  assert.equal(clashNotes.length, 1, clashNotes.join(' | '));
  assert.match(clashNotes[0], /Never plays on .* transform: pressEcho is later in the list and both answer pressed/);
});
check('a state the control does not have is counted in the header and marked on its row', () => {
  assert.match(unknownAlarm, /^1 unknown state$/);
  assert.ok(echoMarkers.includes('unknown'), `pressEcho markers: ${echoMarkers.join(', ')}`);
});

const toChips = await ev(() => window.__anim.chips('To'));
const fromChips = await ev(() => window.__anim.chips('From'));
check('From and To are chips of the control\'s own states, plus any and default', () => {
  assert.deepEqual(fromChips, ['any*', 'default', 'hover', 'pressed']);
  assert.deepEqual(toChips, ['any', 'default', 'hover', 'pressed*']);
});

await ev(() => window.__anim.toggleAnimation('hoverGlow'));
await page.waitForTimeout(300);
check('the dot switches one animation on without opening it', async () => {});
assert.equal(await ev(() => window.__anim.storedEnabled('hoverGlow')), true);

await ev(() => window.__anim.selectAnimation('hoverGlow'));
await page.waitForTimeout(350);
const rootTargets = await ev(() => window.__anim.targetVerdicts());
check('selecting the other animation shows its own targets', () => {
  assert.deepEqual(rootTargets, ['opacity'], `rows: ${rootTargets.join(' | ')}`);
});

// --- The stage: the control, live, with Play ----------------------------------------------------
// It is the Preview side of the fourth column now, not a box that is always there.

await ev(() => window.__anim.showSide('Preview'));
await settle();

check('the stage draws the armed control with the real renderer', async () => {});
assert.equal(await ev(() => window.__anim.stageControls()), 1);
check('and Play says what it will do', async () => {});
assert.match(await ev(() => window.__anim.playTitle()), /Play hoverGlow: default → hover → default again/);

await ev(() => window.__anim.clickPlay());
await page.waitForTimeout(450);
const playingLabel = await ev(() => window.__anim.stepLabel());
const playingTransition = await ev(() => window.__anim.stageTransition());
check('Play performs the trigger: the stage hovers, and hoverGlow\'s 140ms is on the control', () => {
  assert.equal(playingLabel, 'hover');
  assert.match(playingTransition.property, /opacity/);
  assert.ok(playingTransition.duration.split(', ').every((d) => d === '0.14s'), playingTransition.duration);
});
const lit = await ev(() => window.__anim.lamps());
check('and the lamp beside it lights as it fires', () => {
  assert.deepEqual(lit, ['hoverGlow']);
});
await page.waitForTimeout(1300);
check('and when it is done the stage is back where it started', async () => {});
assert.equal(await ev(() => window.__anim.stepLabel()), '');

await ev(() => window.__anim.toggleSlow());
await settle();
await ev(() => window.__anim.clickPlay());
await page.waitForTimeout(450);
const slowTransition = await ev(() => window.__anim.stageTransition());
check('Slow plays it at a quarter speed on the stage', () => {
  assert.ok(slowTransition.duration.split(', ').every((d) => d === '0.56s'), slowTransition.duration);
});
await ev(() => window.__anim.clickPlay());
await ev(() => window.__anim.toggleSlow());
await settle();

await ev(() => window.__anim.selectAnimation('pressEcho'));
await settle();
const echoTo = await ev(() => window.__anim.chips('To'));
const echoWarning = await ev(() => window.__anim.unknownWarning());
check('a misspelt state is shown as typed, marked, and explained', () => {
  assert.deepEqual(echoTo, ['any', 'default', 'hover', 'pressed*', 'presed*!']);
  assert.match(echoWarning, /“presed” is not a state of Big Knob/);
  assert.match(echoWarning, /\(hover, pressed\)/, 'and it lists the states there are');
});

await ev(() => window.__anim.clickChip('To', 'presed'));
await settle();
check('one click on it removes it', async () => {});
assert.deepEqual((await ev(() => window.__anim.storedTrigger('pressEcho'))).to, ['pressed']);
assert.equal(await ev(() => window.__anim.unknownAlarm()), '', 'and the header stops counting it');

await ev(() => window.__anim.clickChip('To', 'hover'));
await settle();
await ev(() => window.__anim.clickChip('To', 'pressed'));
await settle();
check('moving pressEcho to hover ends the clash', async () => {});
assert.deepEqual((await ev(() => window.__anim.storedTrigger('pressEcho'))).to, ['hover']);
assert.equal(await ev(() => window.__anim.clashAlarm()), '');
assert.ok(!(await ev(() => window.__anim.rowMarkers('pressMotion'))).includes('clash'));

await ev(() => window.__anim.clickChip('To', 'any'));
await settle();
check('choosing any clears the named states', async () => {});
assert.deepEqual((await ev(() => window.__anim.storedTrigger('pressEcho'))).to, ['*']);

await ev(() => window.__anim.clickSegment('Also when leaving', 'Snap back'));
await settle();
check('"Snap back" switches the reverse play off', async () => {});
assert.equal((await ev(() => window.__anim.storedTrigger('pressEcho'))).reverse, false);

await ev(() => window.__anim.clickSegment('Trigger', 'Value'));
await settle();
await ev(() => window.__anim.clickSegment('Origin', 'Outside'));
await settle();
check('a value trigger offers Origin, and Outside writes external', async () => {});
assert.equal((await ev(() => window.__anim.storedTrigger('pressEcho'))).type, 'valueChange');
assert.equal((await ev(() => window.__anim.storedTrigger('pressEcho'))).origin, 'external');
check('and Play says plainly when it cannot sweep a value', async () => {});
assert.equal(await ev(() => window.__anim.playDisabled()), true);
assert.match(await ev(() => window.__anim.stageWhy()), /cannot set this control's value/);

// --- Keyframes, the second kind -----------------------------------------------------------------

await ev(() => window.__anim.clickSegment('Kind', 'Keyframes'));
await settle();
const kf = await ev(() => window.__anim.storedAnimation('pressEcho'));
check('switching to Keyframes writes a pulse and keeps the trigger, which keyframes also answer', () => {
  assert.equal(kf.kind, 'keyframes');
  assert.equal(kf.frames.length, 3);
  assert.equal(kf.trigger.type, 'valueChange');
  assert.equal(kf.duration, 600, 'a 60ms loop would flicker, so it gets a pulse\'s length');
});
check('and the target list gives way to where it plays and its frames', async () => {});
assert.equal(await ev(() => window.__anim.targetListShown()), false);
assert.equal(await ev(() => window.__anim.frameRows()), 3);
assert.deepEqual(await ev(() => window.__anim.frameMarks()), ['0%', '50%', '100%']);

await ev(() => window.__anim.addFrame());
await settle();
check('adding a frame puts it in the widest gap', async () => {});
assert.deepEqual((await ev(() => window.__anim.storedAnimation('pressEcho'))).frames.map((f) => f.at), [0, 0.25, 0.5, 1]);

await ev(() => window.__anim.chooseSelect('Keyframe trigger', 'script'));
await settle();
check('a script-played animation can be played from the stage', async () => {});
assert.equal((await ev(() => window.__anim.storedAnimation('pressEcho'))).trigger.type, 'script');
assert.match(await ev(() => window.__anim.playTitle()), /^Play pressEcho now$/);
const partName = await ev(() => window.__anim.firstPart());
assert.equal(await ev((p) => window.__anim.stagePartAnimation(p), partName), 'none', 'nothing plays until asked');
await ev(() => window.__anim.clickPlay());
await page.waitForTimeout(120);
const running = await ev((p) => window.__anim.stagePartAnimation(p), partName);
check('and Play runs it on the part it is set to, as a CSS animation', () => {
  assert.match(running, /^ce-kf-[0-9a-z]+-a$/, running);
});
assert.deepEqual(await ev(() => window.__anim.lamps()), ['pressEcho'], 'and its lamp lights');
await ev(() => window.__anim.clickPlay());
await page.waitForTimeout(120);
check('Play again restarts it under its other name', async () => {});
assert.match(await ev((p) => window.__anim.stagePartAnimation(p), partName), /^ce-kf-[0-9a-z]+-b$/);

await ev(() => window.__anim.clickSegment('Kind', 'Transition'));
await settle();
const back = await ev(() => window.__anim.storedAnimation('pressEcho'));
check('and back to a transition, the frames are kept for next time', () => {
  assert.equal(back.kind, 'transition');
  assert.equal(back.frames.length, 4);
  assert.equal(back.trigger.type, 'stateChange', 'a script trigger is not one a transition answers');
});

// --- Making and unmaking an animation ----------------------------------------------------------

const namesBefore = await ev(() => window.__anim.storedNames());
await ev(() => window.__anim.typeNewName('fadeOut'));
await settle();
await ev(() => window.__anim.clickAdd());
await settle();
check('an animation can be created here — it used to need the properties panel', () => {
  assert.deepEqual(namesBefore, ['pressMotion', 'hoverGlow', 'pressEcho']);
});
assert.deepEqual(await ev(() => window.__anim.storedNames()), ['pressMotion', 'hoverGlow', 'pressEcho', 'fadeOut']);
assert.deepEqual(await ev(() => window.__anim.animationNames()), ['pressMotion', 'hoverGlow', 'pressEcho', 'fadeOut']);

await ev(() => window.__anim.typeNewName('fadeOut'));
await settle();
await ev(() => window.__anim.clickAdd());
await settle();
check('and a duplicate name is suffixed rather than silently doing nothing', async () => {});
assert.deepEqual(await ev(() => window.__anim.storedNames()), ['pressMotion', 'hoverGlow', 'pressEcho', 'fadeOut', 'fadeOut2']);

check('the Add button is dead until something is typed', async () => {});
assert.equal(await ev(() => window.__anim.addDisabled()), true);

await ev(() => window.__anim.beginRename('fadeOut2'));
await settle();
await ev(() => window.__anim.typeRename('fadeOut'));
await settle();
const clash = await ev(() => window.__anim.renameError());
check('a rename onto a name in use says so instead of losing one', () => {
  assert.match(clash, /already an animation called fadeOut/);
});

await ev(() => window.__anim.typeRename('fadeSlow'));
await settle();
await ev(() => window.__anim.clickRename());
await settle();
check('and a rename that works moves the animation, keeping what was in it', async () => {});
assert.deepEqual(await ev(() => window.__anim.storedNames()), ['pressMotion', 'hoverGlow', 'pressEcho', 'fadeOut', 'fadeSlow']);

// A rename is two writes (new key, drop old key). One undo has to take back both, or Ctrl+Z leaves
// the animation under both names, or under neither.
await ev(() => window.__anim.undo());
await settle();
check('one undo takes a rename back whole', async () => {});
assert.deepEqual(await ev(() => window.__anim.storedNames()), ['pressMotion', 'hoverGlow', 'pressEcho', 'fadeOut', 'fadeOut2']);
await ev(() => window.__anim.beginRename('fadeOut2'));
await settle();
await ev(() => window.__anim.typeRename('fadeSlow'));
await settle();
await ev(() => window.__anim.clickRename());
await settle();
assert.deepEqual(await ev(() => window.__anim.storedNames()), ['pressMotion', 'hoverGlow', 'pressEcho', 'fadeOut', 'fadeSlow']);

await ev(() => window.__anim.beginRename('fadeSlow'));
await settle();
await ev(() => window.__anim.typeRename('fade.slower'));
await settle();
await ev(() => window.__anim.clickRename());
await settle();
check('rename sanitizes path punctuation instead of nesting and deleting the animation', async () => {});
assert.deepEqual(await ev(() => window.__anim.storedNames()), ['pressMotion', 'hoverGlow', 'pressEcho', 'fadeOut', 'fadeslower']);

await ev(() => window.__anim.removeAnimation('fadeslower'));
await settle();
await ev(() => window.__anim.removeAnimation('fadeOut'));
await settle();
check('and deleting takes them back off', async () => {});
assert.deepEqual(await ev(() => window.__anim.storedNames()), ['pressMotion', 'hoverGlow', 'pressEcho']);

// --- Costs and presets (phase 5) ------------------------------------------------------------

await ev(() => window.__anim.selectAnimation('pressMotion'));
await settle();
const costs = await ev(() => window.__anim.costTags());
check('each working target says what it costs the browser, and a dead one says nothing', () => {
  // pressMotion: scale, fill colour, opacity, a missing part, and the width added earlier.
  assert.deepEqual(costs, ['cheap', 'paint', 'cheap', '', 'layout'], costs.join(' | '));
});

check('every preset is a button in the strip, and says what it does before you add it', async () => {});
assert.deepEqual(await ev(() => window.__anim.presetLabels()), ['Hover lift', 'Press squish', 'Fade when disabled', 'Blink while on', 'Beat pulse', 'Value glide', 'Gradient sheen', 'Name \u2194 value', 'Library\u2026']);
assert.match(await ev(() => window.__anim.presetHint('Hover lift')), /Grows a little under the pointer/);
await ev(() => window.__anim.addPreset('Hover lift'));
await settle();
const lifted = await ev(() => window.__anim.storedAnimation('hoverLift'));
const hoverState = await ev(() => window.__anim.storedState('Hover'));
check('adding it writes the animation AND the change it animates, into the state that was there', () => {
  assert.equal(lifted.trigger.to[0], 'hover');
  assert.equal(hoverState.patches.component['Transform.scale'], 1.04);
  assert.deepEqual(hoverState.when, { hover: true }, 'the Hover state keeps its own condition');
});
assert.match(await ev(() => window.__anim.presetReport()), /Hover lift added to Big Knob/);
assert.equal(await ev(() => window.__anim.selectedAnimation()), 'hoverLift', 'and the new animation is selected');
await ev(() => window.__anim.removeAnimation('hoverLift'));
await settle();

// The name <-> value swap is a recipe, not a preset: it writes the knob's name Label, not the knob.
await ev(() => window.__anim.addPreset('Name \u2194 value'));
await settle();
check('Name <-> value on a knob with no name Label says what to make first, and writes nothing', async () => {});
assert.match(await ev(() => window.__anim.presetReport()), /has no name Label to swap/);
assert.deepEqual(await ev(() => window.__anim.storedNames()), ['pressMotion', 'hoverGlow', 'pressEcho']);
await ev(() => window.__anim.addNameLabel());
await settle();
await ev(() => window.__anim.addPreset('Name \u2194 value'));
await settle();
const swapped = await ev(() => window.__anim.storedLabel());
check('with one, it writes the four swap effects onto the Label, which a Label has no section for', () => {
  assert.equal(swapped.shows, 'nameValue');
  assert.deepEqual(Object.keys(swapped.animations._children), ['valueIn', 'nameOut', 'valueOut', 'nameIn']);
  assert.ok(Object.values(swapped.animations._children).every((entry) => entry.kind === 'text'));
});
assert.match(await ev(() => window.__anim.presetReport()), /Knob Name now shows the name, and the value while Big Knob is touched/);
assert.deepEqual(await ev(() => window.__anim.storedNames()), ['pressMotion', 'hoverGlow', 'pressEcho'], 'and the knob itself is untouched');

// --- Debug --------------------------------------------------------------------------------------
// (The strip that laid every animation on one axis left the tab with the redesign; its arithmetic,
// timelineOf and retime, keeps its tests in animationModel.test.js.)

await ev(() => window.__anim.selectAnimation('pressEcho'));
await settle();
await ev(() => window.__anim.clickDebug());
await settle();
const dock = await ev(() => window.__anim.debugDock());
const echoStored = await ev(() => window.__anim.storedAnimation('pressEcho'));
const request = await ev(() => window.__anim.tabRequest());
check('Debug shows the animation as it is stored, in the Console tab', () => {
  assert.equal(dock.title, 'Animation Debug');
  assert.equal(dock.source, 'ctrl_anim:pressEcho');
  assert.deepEqual(JSON.parse(dock.text), echoStored);
  assert.deepEqual(request, { tab: 'console' });
});

// --- Reordering from the keyboard -------------------------------------------------------------

const rowOrder = () => ev(() => [...document.querySelectorAll('.trow')].map((row) => row.textContent.replace(/\s+/g, ' ').trim()));
// pressEcho, selected for the Debug check above, has one target; pressMotion has several.
await ev(() => window.__anim.selectAnimation('pressMotion'));
await settle();
const beforeKeys = await rowOrder();
await page.locator('.trow').first().focus();
await page.keyboard.press('Alt+ArrowDown');
await settle();
const afterKeys = await rowOrder();
const focusedRow = await ev(() => [...document.querySelectorAll('.trow')].indexOf(document.activeElement));
check('Alt+Down moves the focused target one place down, and focus goes with it', () => {
  assert.ok(beforeKeys.length >= 2, `rows: ${beforeKeys.join(' | ')}`);
  assert.deepEqual(afterKeys.slice(0, 2), [beforeKeys[1], beforeKeys[0]], afterKeys.join(' | '));
  assert.equal(focusedRow, 1);
});
await page.keyboard.press('Alt+ArrowUp');
await settle();
check('and Alt+Up puts it back', async () => {});
assert.deepEqual(await rowOrder(), beforeKeys);

// --- A change on the control itself ------------------------------------------------------------
// The Part picker used to list parts and nothing else, so a control with no parts of its own had a
// dead Add button and no way to animate at all. The control itself is a choice now.

// Since 2026-11-24 the row is a path bar, and the control itself is its first Where entry.
const partChoices = await ev(() => window.__anim.placeOptions());
check('the path bar\'s Where step starts with the control itself, then the control\'s parts by name', () => {
  assert.equal(partChoices[0], 'Whole control', partChoices.join(' | '));
  for (const part of ['background', 'track', 'fill', 'handle', 'label']) assert.ok(partChoices.includes(part), partChoices.join(' | '));
});
await ev(() => window.__anim.choosePart('Whole control'));
await settle();
const ownChoices = await ev(() => window.__anim.changeOptions());
check('and the Change list becomes the control\'s own properties', () => {
  assert.deepEqual(ownChoices.slice(0, 3), ['Scale', 'Rotation', 'Opacity'], ownChoices.join(' | '));
  assert.ok(!ownChoices.includes('Width'), 'the panel owns a control\'s size');
});
const targetsBeforeOwn = await ev(() => window.__anim.storedTargets('pressMotion'));
await ev(() => window.__anim.add());
await settle();
const targetsWithOwn = await ev(() => window.__anim.storedTargets('pressMotion'));
check('adding it writes a path on the control, not on a part', () => {
  assert.equal(targetsWithOwn.length, targetsBeforeOwn.length + 1);
  assert.equal(targetsWithOwn.at(-1), 'Transform.scale');
});
assert.equal(await ev(() => window.__anim.addDisabledNow()), false);
await ev(() => window.__anim.removeTarget(window.__anim.targetCount() - 1));
await settle();
assert.deepEqual(await ev(() => window.__anim.storedTargets('pressMotion')), targetsBeforeOwn);
await ev(() => window.__anim.choosePart(window.__anim.firstPart()));
await settle();

// --- The sequence kind ------------------------------------------------------------------------
// The third kind: a track per target along a time axis (utils/keyframeModel.js). Checked on an
// animation of its own, so nothing above depends on what switching kind writes.

await ev(() => window.__anim.typeNewName('seqDemo'));
await settle();
await ev(() => window.__anim.clickAdd());
await settle();
await ev(() => window.__anim.chooseChange('Scale'));
await settle();
await ev(() => window.__anim.add());
await settle();
await ev(() => window.__anim.chooseChange('Opacity'));
await settle();
await ev(() => window.__anim.add());
await settle();
assert.equal(await ev(() => window.__anim.selectedAnimation()), 'seqDemo');

await ev(() => window.__anim.pickKind('sequence'));
await page.waitForTimeout(500);
const seeded = await ev(() => window.__anim.storedKeyframes('seqDemo'));
const loopHold = await ev(() => window.__anim.storedLoopHold('seqDemo'));
const timelines = await ev(() => window.__anim.trackTimelines());
const labels = await ev(() => window.__anim.trackLabels());
check('switching to a sequence seeds each track with its authored value and draws the axis', () => {
  assert.equal(seeded.length, 2, `tracks: ${JSON.stringify(seeded)}`);
  assert.deepEqual(seeded[0].map(([t]) => t), [0], 'scale: one keyframe at 0');
  assert.deepEqual(loopHold, { loop: false, hold: true, duration: 1000 }, 'a new animation\'s 120 ms becomes a second');
  assert.equal(timelines, 1, 'the track timeline is mounted');
  assert.equal(labels.length, 2, labels.join(' | '));
  assert.match(labels[0], /Scale/);
});
assert.equal(await ev(() => window.__anim.storedKind('seqDemo')), 'sequence');

await ev(() => window.__anim.selectTrack(1));
await page.waitForTimeout(200);
await ev(() => window.__anim.addKeyframe());
await page.waitForTimeout(400);
const afterAdd = await ev(() => window.__anim.storedKeyframes('seqDemo'));
const box = await ev(() => window.__anim.keyframeBox());
check('a keyframe at the playhead lands on the selected track, holding the pose there, and is selected', () => {
  assert.equal(afterAdd[1].length, 1, `opacity track: ${JSON.stringify(afterAdd[1])}`);
  assert.deepEqual(afterAdd[1][0], [0, 1], 'at 0 ms, with the opacity the part has');
  assert.equal(box, true, 'its editor is open');
});
const posed = await ev(() => window.__anim.overlay());
check('the playhead poses the control on the canvas through the overlay store', () => {
  assert.ok(posed, 'an overlay exists while the playhead is on a sequence');
  assert.equal(posed[Object.keys(posed).find((k) => /opacity$/.test(k))], 1, JSON.stringify(posed));
});
await ev(() => window.__anim.deleteKeyframe());
await page.waitForTimeout(400);
assert.equal((await ev(() => window.__anim.storedKeyframes('seqDemo')))[1].length, 0, 'deleted');
await ev(() => window.__anim.play());
await page.waitForTimeout(250);
const playingText = await ev(() => window.__anim.playheadText());
check('play runs the playhead along the axis', () => {
  assert.ok(/^\d+ ms/.test(playingText), playingText);
  assert.ok(parseInt(playingText, 10) > 0, `playhead moved: ${playingText}`);
});
await ev(() => window.__anim.stop());
await page.waitForTimeout(100);

// The timeline with the real mouse. The ruler fits the length (axisScale): a 1 s sequence ends
// nine tenths of the way across, eight pixels in from the left. The playhead is the ruler's and
// the keyframes are the rows': neither moves the other. The owner asked for exactly that after a
// press on a row kept dragging the playhead along, and a drag on a keyframe moved the playhead.
const axis = await ev(() => window.__anim.axisRect());
const xAt = (ms) => axis.x + 8 + (ms * (axis.width - 8) * 0.9) / 1000;
const rulerY = axis.y + 16;            // the lower half of the ruler, not the orange cap
const lane = await ev(() => window.__anim.laneRect(0));
const rowY = lane.y + lane.height / 2;
assert.equal(Math.round(lane.x), Math.round(axis.x), 'a track\'s lane sits under the ruler');
assert.equal(Math.round(lane.width), Math.round(axis.width));
const playheadMs = async () => parseInt(await ev(() => window.__anim.playheadText()), 10);
const PAST_DOUBLE_CLICK = 900;         // the library reads two presses within 400 ms as one double-click

await page.mouse.click(xAt(300), rulerY);
await page.waitForTimeout(PAST_DOUBLE_CLICK);
const onRuler = await playheadMs();
check('a press on the ruler moves the playhead, anywhere along it', () => {
  assert.ok(Math.abs(onRuler - 300) <= 10, `playhead at ${onRuler} ms`);
});

await page.mouse.click(xAt(0), rowY);
await page.waitForTimeout(PAST_DOUBLE_CLICK);
check('a press on a keyframe selects it and leaves the playhead alone', async () => {});
assert.equal(await ev(() => window.__anim.keyframeBox()), true);
assert.equal(await playheadMs(), onRuler);

// The case that started it: the playhead sitting on the keyframe that is being dragged.
await page.mouse.click(xAt(0), rulerY);
await page.waitForTimeout(PAST_DOUBLE_CLICK);
assert.equal(await playheadMs(), 0);
await page.mouse.move(xAt(0), rowY);
await page.mouse.down();
await page.mouse.move(xAt(250), rowY, { steps: 5 });
await page.waitForTimeout(300);
// Still in the hand: nothing is written yet, and the readout already says where it is.
const midDragText = await ev(() => window.__anim.selectedKeyframeText());
const midDragStored = (await ev(() => window.__anim.storedKeyframes('seqDemo')))[0][0][0];
await page.mouse.move(xAt(500), rowY, { steps: 5 });
await page.mouse.up();
await page.waitForTimeout(PAST_DOUBLE_CLICK);
const afterDragText = await ev(() => window.__anim.selectedKeyframeText());
check('the selected keyframe\'s time is shown, and follows it while it is dragged', () => {
  const mid = parseInt(midDragText.replace(/\D+/, ''), 10);
  assert.match(midDragText, /^selected keyframe \d+ ms$/, midDragText);
  assert.ok(Math.abs(mid - 250) <= 10, `halfway through the drag it read ${midDragText}`);
  assert.equal(midDragStored, 0, 'while the document still had it at 0');
  assert.match(afterDragText, /^selected keyframe \d+ ms$/, afterDragText);
});
const draggedTrack = (await ev(() => window.__anim.storedKeyframes('seqDemo')))[0];
assert.equal(parseInt(afterDragText.replace(/\D+/, ''), 10), draggedTrack[0][0], 'and on release it reads what was written');
const afterDrag = await playheadMs();
check('dragging a keyframe the playhead sits on moves the keyframe, and the playhead stays', () => {
  assert.equal(draggedTrack.length, 1, JSON.stringify(draggedTrack));
  assert.ok(Math.abs(draggedTrack[0][0] - 500) <= 10, `the keyframe landed at ${draggedTrack[0][0]} ms`);
  assert.equal(draggedTrack[0][0] % 10, 0, 'on the 10 ms snap');
  assert.equal(afterDrag, 0, `the playhead moved to ${afterDrag} ms`);
});
const landed = draggedTrack[0][0];

await page.mouse.click(xAt(900), rowY);
await page.waitForTimeout(PAST_DOUBLE_CLICK);
check('a press on empty track deselects, and the playhead does not come to it', async () => {});
assert.equal(await ev(() => window.__anim.keyframeBox()), false);
assert.equal(await playheadMs(), 0);

// The wheel over the timeline. It used to slide the rows up inside their own box, taking the
// keyframes out of view; now it is the tab's, and the keyframe is where it was drawn.
await page.mouse.move(xAt(300), rowY);
await page.mouse.wheel(0, 240);
await page.waitForTimeout(500);
const axisAfterWheel = await ev(() => window.__anim.axisRect());
const xAfterWheel = (ms) => axisAfterWheel.x + 8 + (ms * (axisAfterWheel.width - 8) * 0.9) / 1000;
const laneAfterWheel = await ev(() => window.__anim.laneRect(0));
const rowAfterWheel = laneAfterWheel.y + laneAfterWheel.height / 2;
await page.mouse.click(xAfterWheel(landed), rowAfterWheel);
await page.waitForTimeout(PAST_DOUBLE_CLICK);
check('a wheel over the timeline does not scroll the keyframes out of their row', async () => {});
assert.equal(await ev(() => window.__anim.keyframeBox()), true, 'a click where the keyframe is drawn selected it');
assert.equal(await playheadMs(), 0);

await page.mouse.dblclick(xAfterWheel(landed), rowAfterWheel);
await page.waitForTimeout(500);
check('a double-click on a keyframe is the one way to send the playhead to it from a row', async () => {});
assert.equal(await playheadMs(), landed);

// The Change list used to end with "Channel: Knob Value"; in the path bar a value channel is its
// own place, Channels › Knob Value.
const options = await ev(() => window.__anim.placeOptions());
check('for a sequence the path bar offers the control\'s value channels as a place of their own', () => {
  assert.ok(options.includes('Channels'), options.join(' | '));
});
await ev(() => window.__anim.choosePart('Channels'));
await page.waitForTimeout(300);
const channelChoices = await ev(() => window.__anim.changeOptions());
check('under it, each channel by its label', () => {
  assert.ok(channelChoices.includes('Knob Value'), channelChoices.join(' | '));
});
await ev(() => window.__anim.chooseChange('Knob Value'));
await page.waitForTimeout(300);
const channelWarning = await ev(() => window.__anim.addWarning());
const partStep = await ev(() => window.__anim.partStepShown());
check('a channel is a whole path: there is no part step, and nothing warns', () => {
  assert.equal(channelWarning, '', channelWarning);
  assert.equal(partStep, false);
});
await ev(() => window.__anim.add());
await page.waitForTimeout(400);
const pathsNow = await ev(() => window.__anim.storedTargetPaths('seqDemo'));
check('adding it writes the channel path and seeds its track from the channel value', async () => {});
assert.ok(pathsNow.includes('ValueChannels.mainValue'), pathsNow.join(', '));
assert.deepEqual((await ev(() => window.__anim.storedKeyframes('seqDemo'))).at(-1), [[0, 0.5]]);

// Many tracks: the list scrolls inside its own box, the ruler stays, and the tab does not move.
// Back to a part first: the path bar stays where it was last put, which was Channels.
await ev(() => window.__anim.choosePart(window.__anim.firstPart()));
await page.waitForTimeout(200);
for (const label of ['Rotation', 'Opacity', 'Fill colour', 'Text colour', 'Width', 'Height', 'X position']) {
  await ev((l) => window.__anim.chooseChange(l), label);
  await page.waitForTimeout(200);
  await ev(() => window.__anim.add());
  await page.waitForTimeout(250);
}
const many = await ev(() => window.__anim.trackScroll());
check('with more tracks than fit, the track list scrolls inside its box and the ruler stays at the top', () => {
  assert.ok(many.tracks >= 10, `tracks: ${many.tracks}`);
  assert.equal(many.listScrolls, true, 'the rows are taller than their box');
  assert.equal(many.rulerPinned, true, 'the ruler is still at the top of the box when the list is scrolled to its end');
});
assert.deepEqual(await ev(() => window.__anim.tabScrolls()), { tab: false, page: false }, 'and the tab itself still does not scroll');

await ev(() => window.__anim.pickKind('transition'));
await page.waitForTimeout(350);
const deadAsTransition = await ev(() => window.__anim.deadRows());
check('switching back keeps the tracks, takes the pose off, and says a channel needs a sequence', () => {
  assert.ok(deadAsTransition.some((row) => /ValueChannels/.test(row)), deadAsTransition.join(' | '));
});
assert.equal((await ev(() => window.__anim.storedKeyframes('seqDemo')))[0].length, 1);
assert.equal(await ev(() => window.__anim.overlay()), null, 'no pose once the animation is no longer a sequence');
await ev(() => window.__anim.removeAnimation('seqDemo'));
await settle();

// --- Animation presets (step 4) --------------------------------------------------------------

await ev(() => window.__anim.selectAnimation('pressEcho'));
await settle();
await ev(() => window.__anim.openSavePreset());
await settle();
check('Save as preset opens the form, which says what the preset needs before it is saved', async () => {});
assert.equal(await ev(() => window.__anim.presetPanel()), 'save');
// pressEcho is a hover scale on the component's own part by now (the checks above changed it), so it
// needs that state and that part, and goes on a custom component that has one — said before saving.
const needs = await ev(() => window.__anim.saveNeeds());
assert.match(needs, /Needs the state Hover and the part background/, needs);
assert.match(needs, /a custom component with the same parts/, needs);
await ev(() => window.__anim.typeSaveName('Echo press'));
await settle();
await ev(() => window.__anim.clickSave());
await settle();
const savedPreset = (await ev(() => window.__anim.panelPresets()))[0];
check('saved: the panel carries it, your library keeps it, and the animation follows it', () => {
  assert.equal(savedPreset.name, 'Echo press');
  assert.deepEqual(Object.keys(savedPreset.animations), ['pressEcho']);
  assert.ok(savedPreset.states.Hover, 'with the state it plays on');
});
assert.equal((await ev(() => window.__anim.libraryPresets()))[0].id, savedPreset.id);
assert.equal(await ev(() => window.__anim.presetPanel()), null, 'the form closes');
assert.match((await ev(() => window.__anim.linkCard())).text, /Follows Echo press/);
assert.match(await ev(() => window.__anim.presetReport()), /Echo press saved to your library/);

await ev(() => window.__anim.editByHand('pressEcho', 'duration', 333));
await settle();
check('a setting changed here is an override, marked, with Revert', async () => {});
assert.deepEqual((await ev(() => window.__anim.linkCard())).overrides, ['duration']);
await ev(() => window.__anim.revertOverride('duration'));
await settle();
assert.deepEqual((await ev(() => window.__anim.linkCard())).overrides, []);
assert.equal((await ev(() => window.__anim.storedAnimation('pressEcho'))).duration, 600, 'back to the preset\'s');

await ev(() => window.__anim.openLibrary());
await settle();
check('the library lists it in Mine and in This panel, and Apply puts a linked copy on the control', async () => {});
assert.deepEqual(await ev(() => window.__anim.libraryRows()), { mine: ['Echo press'], panel: ['Echo press'] });
await ev((id) => window.__anim.libraryButton(id, 'Apply'), savedPreset.id);
await settle();
const copy = await ev(() => window.__anim.storedAnimation('pressEcho2'));
assert.equal(copy.preset.id, savedPreset.id);
assert.match(await ev(() => window.__anim.presetReport()), /on 1 control, linked/);

check('the Knob\'s, the Slider\'s, the Button\'s, the Choice group\'s, the Meter\'s, the LCD\'s and the Keyboard\'s built-in presets are listed under them, by group; one applies linked, one that needs a cap says it is refused before Apply', async () => {});
assert.deepEqual(await ev(() => window.__anim.builtinRows()), [{
  component: 'Knob', groups: ['Numbers', 'Ticks', 'Touch', 'Turning', 'Attention', 'Gestures', 'Words'], count: 49, first: 'Fly-out let go',
}, {
  component: 'Slider', groups: ['Numbers', 'Ticks', 'Touch', 'Moving', 'Attention', 'Gestures', 'Words'], count: 49, first: 'Fly-out let go',
}, {
  component: 'Button', groups: ['Press', 'Attention', 'Gestures', 'Light', 'Switch', 'Words', 'Signals', 'Thrown', 'Hold'], count: 52, first: 'Sink press',
}, {
  component: 'Choice group', groups: ['Attention', 'Choosing', 'Thumb', 'The chosen', 'Appear', 'Hover', 'New options'], count: 30, first: 'Pulse always',
}, {
  component: 'Meter', groups: ['Attention', 'Needle', 'Readout', 'Parts', 'Level', 'Ballistics', 'Segments', 'Words'], count: 41, first: 'Pulse always',
}, {
  component: 'LCD', groups: ['Motion', 'Screens', 'Power', 'Change', 'Pages', 'Backlight'], count: 26, first: 'Marquee a line too long',
}, {
  component: 'Keyboard', groups: ['Attention', 'Playing', 'Travel', 'Light', 'Notes in', 'Words', 'Together'], count: 27, first: 'Pulse always',
}, {
  component: 'Pixel Display', groups: ['Attention', 'Screens', 'Power', 'Change', 'Pages', 'Every element', 'Phosphor', 'Backlight'], count: 42, first: 'Pulse always',
}, {
  component: 'Envelope', groups: ['Attention', 'Play', 'Trace', 'Stages', 'Shape', 'Edit'], count: 24, first: 'Pulse always',
}, {
  component: 'XY pad', groups: ['Attention', 'Puck', 'Trail', 'Field', 'Corners', 'Readout', 'Demo'], count: 29, first: 'Pulse always',
}, {
  component: 'Step Sequencer', groups: ['Attention', 'Playhead', 'Trigger', 'Grid', 'Words', 'Edit', 'Demo'], count: 24, first: 'Pulse always',
}, {
  component: 'Pitch and mod wheels', groups: ['Attention', 'Wheel', 'Light', 'Readout', 'Trace', 'Demo'], count: 22, first: 'Pulse always',
}, {
  component: 'Drum Pads', groups: ['Attention', 'Strike', 'Light', 'Roll', 'Words', 'Demo'], count: 21, first: 'Pulse always',
}, {
  component: 'Crossfader', groups: ['Attention', 'Handle', 'Blend', 'Words', 'Demo'], count: 19, first: 'Pulse always',
}, {
  component: 'Chord Pad and Arp', groups: ['Attention', 'Chord', 'Walk', 'Words', 'Demo'], count: 18, first: 'Pulse always',
}, {
  component: 'Note Ribbon', groups: ['Attention', 'Touch', 'Notes', 'Glide', 'Demo'], count: 18, first: 'Pulse always',
}, {
  component: 'Transport', groups: ['Attention', 'Beat', 'Position', 'Tempo', 'Demo'], count: 17, first: 'Pulse always',
}, {
  component: 'Matrix', groups: ['Attention', 'Routes', 'Hand', 'Demo'], count: 14, first: 'Pulse always',
}, {
  component: 'Looper', groups: ['Attention', 'Loop', 'Curve', 'Record', 'Demo'], count: 18, first: 'Pulse always',
}, {
  component: 'Macro', groups: ['Attention', 'Knob', 'Lanes', 'Links', 'Demo'], count: 19, first: 'Pulse always',
}, {
  component: 'Turing machine', groups: ['Attention', 'Step', 'Chance', 'Gate', 'Demo'], count: 18, first: 'Pulse always',
}, {
  component: 'Recorder', groups: ['Attention', 'Playback', 'Record', 'Take', 'Demo'], count: 18, first: 'Pulse always',
}, {
  component: 'Orbit', groups: ['Attention', 'Paths', 'Output', 'Links', 'Demo'], count: 17, first: 'Pulse always',
}, {
  component: 'Kinetic', groups: ['Attention', 'Ball', 'Walls', 'Output', 'Demo'], count: 17, first: 'Pulse always',
}, {
  component: 'Constellation', groups: ['Attention', 'Probe', 'Stars', 'Output', 'Demo'], count: 16, first: 'Pulse always',
}, {
  component: 'Timbre', groups: ['Attention', 'Puck', 'Anchors', 'Output', 'Demo'], count: 16, first: 'Pulse always',
}, {
  component: 'Router', groups: ['Attention', 'Input', 'Curve', 'Lanes', 'Demo'], count: 16, first: 'Pulse always',
}, {
  component: 'Phrase', groups: ['Attention', 'Play', 'Shape', 'Demo'], count: 15, first: 'Pulse always',
}, {
  component: 'Setlist', groups: ['Attention', 'Change', 'Ahead', 'Demo'], count: 14, first: 'Pulse always',
}, {
  component: 'Harmoniser', groups: ['Attention', 'Chord', 'Keys', 'Demo'], count: 14, first: 'Pulse always',
}, {
  component: 'SplitZone', groups: ['Attention', 'Route', 'Zones', 'Demo'], count: 14, first: 'Pulse always',
}, {
  component: 'Constraint', groups: ['Attention', 'Rule', 'Bars', 'Demo'], count: 14, first: 'Pulse always',
}, {
  component: 'Numpad', groups: ['Attention', 'Keys', 'Display', 'Demo'], count: 14, first: 'Pulse always',
}, {
  component: 'Panic', groups: ['Attention', 'Alarm', 'Fire', 'Demo'], count: 12, first: 'Pulse always',
}, {
  component: 'Touch strip', groups: ['Attention', 'Touch', 'Light', 'Readout', 'Demo'], count: 15, first: 'Pulse always',
}, {
  component: 'Label', groups: ['Attention', 'Arrive', 'Change', 'Ink', 'Demo'], count: 21, first: 'Pulse always',
}, {
  component: 'Combobox', groups: ['Attention', 'Choose', 'Open', 'Place', 'Demo'], count: 17, first: 'Pulse always',
}, {
  component: 'Listbox', groups: ['Attention', 'Hover', 'Select', 'Rows', 'Demo'], count: 17, first: 'Pulse always',
}, {
  component: 'Text input', groups: ['Attention', 'Focus', 'Type', 'Demo'], count: 13, first: 'Pulse always',
}, {
  component: 'Number', groups: ['Attention', 'Count', 'Step', 'Demo'], count: 13, first: 'Pulse always',
}, {
  component: 'Range', groups: ['Attention', 'Count', 'Step', 'Demo'], count: 13, first: 'Pulse always',
}, {
  component: 'Progress bar', groups: ['Attention', 'Fill', 'Done', 'Demo'], count: 12, first: 'Pulse always',
}, {
  component: 'Shape', groups: ['Attention', 'Line', 'Body', 'Demo'], count: 12, first: 'Pulse always',
}, {
  component: 'Tab container', groups: ['Attention', 'Strip', 'Page', 'Demo'], count: 13, first: 'Pulse always',
}, {
  component: 'Scroll area', groups: ['Attention', 'Content', 'Bar', 'Demo'], count: 13, first: 'Pulse always',
}, {
  component: 'Image', groups: ['Attention', 'Picture', 'Light', 'Demo'], count: 11, first: 'Pulse always',
}, {
  component: 'Group and Container', groups: ['Attention', 'Frame', 'Inside', 'Demo'], count: 11, first: 'Pulse always',
}]);
// A custom component has no component of its own: every one is closed until opened. The one that needs
// a cap says so on its row, before Apply, and Apply is off for it.
await ev(() => window.__anim.openComponent('Knob'));
await settle();
const lift = await ev(() => window.__anim.builtinRow('ce:knob:lift'));
assert.match(lift.refused, /It moves a part this control does not have: bodyCap/);
assert.equal(lift.applyDisabled, true);
assert.equal((await ev(() => window.__anim.builtinRow('ce:knob:pop'))).refused, '');
await ev(() => window.__anim.libraryButton('ce:knob:pop', 'Apply'));
await settle();
assert.equal((await ev(() => window.__anim.storedAnimation('pop'))).preset.id, 'ce:knob:pop');
assert.ok((await ev(() => window.__anim.panelPresets())).some((preset) => preset.id === 'ce:knob:pop'), 'the panel carries it');
assert.equal(await ev(() => window.__anim.adoptNotice()), '', 'and nobody is offered to adopt a built-in');
await ev(() => window.__anim.removeAnimation('pop'));
await settle();

const [download] = await Promise.all([
  page.waitForEvent('download'),
  ev((id) => window.__anim.libraryButton(id, 'Export…'), savedPreset.id),
]);
const exported = JSON.parse(readFileSync(await download.path(), 'utf8'));
check('Export writes a .ceanim file of it', () => {
  assert.equal(download.suggestedFilename(), 'Echo press.ceanim');
  assert.equal(exported.format, 'ceditor-animation-preset');
  assert.equal(exported.id, savedPreset.id);
});

const imported = { ...exported, id: 'ap_fromafriend', name: 'From a file', revision: 1 };
const [chooser] = await Promise.all([page.waitForEvent('filechooser'), ev(() => window.__anim.importClick())]);
await chooser.setFiles({ name: 'From a file.ceanim', mimeType: 'application/json', buffer: Buffer.from(JSON.stringify(imported)) });
await page.waitForFunction(() => window.__anim.libraryPresets().some((preset) => preset.id === 'ap_fromafriend'));
check('Import brings a .ceanim file into your library', async () => {});
assert.deepEqual((await ev(() => window.__anim.libraryRows())).mine, ['Echo press', 'From a file']);
assert.match(await ev(() => window.__anim.presetReport()), /From a file added in your library/);

await ev((preset) => window.__anim.carryPreset(preset), { ...exported, id: 'ap_sharedpanel', name: 'Came with the panel' });
await settle();
check('a panel that carries a preset you lack offers it, and adds it when asked', async () => {});
assert.match(await ev(() => window.__anim.adoptNotice()), /carries 1 preset you do not have/);
await ev(() => window.__anim.clickAdopt());
await settle();
assert.ok((await ev(() => window.__anim.libraryPresets())).some((preset) => preset.id === 'ap_sharedpanel'));
assert.equal(await ev(() => window.__anim.adoptNotice()), '');
await ev(() => window.__anim.openLibrary());
await settle();
await ev(() => window.__anim.removeAnimation('pressEcho2'));
await settle();

// --- The loop budget ----------------------------------------------------------------------------

check('ten loops is within the budget: no chip', async () => {});
await ev(() => window.__anim.addLoops(10));
await settle();
assert.equal(await ev(() => window.__anim.loopAlarm()), '');
await ev(() => window.__anim.addLoops(11));
await settle();
check('eleven is over it: the tab says so, and the chip goes to a loop', async () => {});
assert.equal(await ev(() => window.__anim.loopAlarm()), 'Panel: 11 loops');
await ev(() => window.__anim.clickLoopAlarm());
await settle();
assert.deepEqual(await ev(() => window.__anim.tabRequest()), { tab: 'animation' });
const target = await ev(() => window.__anim.target());
assert.equal(target.kind, 'animation');
// The tab takes the focus it was handed and selects that animation: a loop.
assert.match(await ev(() => window.__anim.selectedAnimation()), /^loop\d+$/);
await ev(() => window.__anim.dropLoops());
await settle();
assert.equal(await ev(() => window.__anim.loopAlarm()), '');

// --- The Value kind (step 6): only on a control that draws a value ------------------------------

const customKinds = await ev(() => window.__anim.kindLabels());
await ev(() => window.__anim.selectKnob());
await settle();
await ev(() => window.__anim.addAnimationNamed('sweep'));
await settle();
const knobKinds = await ev(() => window.__anim.kindLabels());
await ev(() => window.__anim.pickKind('value'));
await settle();
const sweepNode = await ev(() => window.__anim.knobAnimation('sweep'));
const sweepRows = await ev(() => window.__anim.valueFrameRows());
check('a knob is offered the Value kind, and picking it makes a ring sweep on what its value draws', () => {
  assert.ok(!customKinds.includes('Value'), `not on a custom component: ${customKinds.join(', ')}`);
  assert.ok(knobKinds.includes('Value'), knobKinds.join(', '));
  assert.equal(sweepNode.kind, 'value');
  assert.deepEqual(sweepNode.targets, [{ path: 'Value' }]);
  assert.deepEqual(sweepNode.frames, [{ at: 0, value: 0 }, { at: 0.55, value: 1 }, { at: 1 }]);
  assert.equal(sweepNode.trigger.type, 'stateChange');
  assert.equal(sweepRows, 3, 'its frames, in the value editor');
});

// --- The Words kind and the step trigger (2026-11-26) --------------------------------------------

await ev(() => window.__anim.addAnimationNamed('stream'));
await settle();
await ev(() => window.__anim.pickKind('words'));
await settle();
const streamKept = await ev(() => window.__anim.knobAnimation('stream'));
const streamPane = await ev(() => window.__anim.emitPane());
const streamTriggers = await ev(() => window.__anim.triggerOptions());
await ev(() => window.__anim.chooseTrigger('valueStep'));
await settle();
const streamNode = await ev(() => window.__anim.knobAnimation('stream'));
const streamSteps = await ev(() => window.__anim.stepsCell());
const streamStepBack = await ev(() => window.__anim.stepBackRow());
await ev(() => window.__anim.clickSegment('Shows', 'How far it moved'));
await settle();
const deltaNode = await ev(() => window.__anim.knobAnimation('stream'));
await ev(() => window.__anim.chooseTrigger('event'));
await settle();
const noSteps = await ev(() => window.__anim.stepsCell());
check('a knob is offered the Words kind: words thrown on each step, the value or how far it moved', () => {
  assert.ok(knobKinds.includes('Words'), knobKinds.join(', '));
  assert.ok(!customKinds.includes('Words'), 'not on a custom component: it has no pointer to throw them from');
  assert.equal(streamKept.kind, 'emit');
  assert.equal(streamKept.trigger.type, 'stateChange', 'the trigger it had is kept, as the Value kind keeps it');
  assert.equal(streamNode.trigger.type, 'valueStep');
  assert.deepEqual([streamNode.shows, streamNode.from, streamNode.direction], ['value', 'tip', 'pointer']);
  assert.ok(streamPane, 'its own pane');
  assert.ok(streamTriggers.includes('valueStep') && !streamTriggers.includes('always'), streamTriggers.join(', '));
  assert.ok(streamSteps, 'a step trigger says how many steps');
  assert.equal(deltaNode.shows, 'delta');
  assert.ok(!noSteps, 'and only a step trigger');
  assert.ok(!streamTriggers.includes('hold'), 'a knob is never held to confirm');
  assert.ok(!streamStepBack, 'words thrown have a way of their own, not a mirror');
});

// --- A keyframe animation that follows the turn (2026-11-27) -------------------------------------

await ev(() => window.__anim.addAnimationNamed('lean'));
await settle();
await ev(() => window.__anim.pickKind('keyframes'));
await settle();
await ev(() => window.__anim.chooseTrigger('valueStep'));
await settle();
const leanOffered = await ev(() => window.__anim.stepBackRow());
await ev(() => window.__anim.clickSegment('On a step back', 'Mirrored'));
await settle();
const leanNode = await ev(() => window.__anim.knobAnimation('lean'));
await ev(() => window.__anim.chooseTrigger('valueChange'));
await settle();
const leanOnChange = await ev(() => window.__anim.stepBackRow());
check('a keyframe animation on Each step can be mirrored on a step back; on no other trigger', () => {
  assert.ok(leanOffered, 'Step back, under Steps');
  assert.equal(leanNode.kind, 'keyframes');
  assert.equal(leanNode.followTurn, true);
  assert.ok(!leanOnChange, 'On change does not know which way it went');
});

// --- A button's words, and a timed button's hold (2026-11-27) ------------------------------------

await ev(() => window.__anim.selectTimed());
await settle();
await ev(() => window.__anim.addAnimationNamed('thrown'));
await settle();
const timedKinds = await ev(() => window.__anim.kindLabels());
await ev(() => window.__anim.pickKind('words'));
await settle();
const thrownNode = await ev(() => window.__anim.timedAnimation('thrown'));
const thrownShows = await ev(() => window.__anim.segmentLabels('Shows'));
const thrownFrom = await ev(() => window.__anim.segmentLabels('From'));
const wordsField = await ev(() => window.__anim.wordsField());
await ev(() => window.__anim.clickSegment('Shows', 'A count'));
await settle();
const countNode = await ev(() => window.__anim.timedAnimation('thrown'));
const countField = await ev(() => window.__anim.wordsField());
check('a button is offered the Words kind: "+1", rising from the key; words of its own or a count', () => {
  assert.ok(timedKinds.includes('Words'), `kinds: ${timedKinds.join(', ')}`);
  assert.deepEqual([thrownNode.kind, thrownNode.shows, thrownNode.words, thrownNode.from, thrownNode.direction], ['emit', 'words', '+1', 'centre', 'up']);
  assert.equal(thrownNode.trigger.type, 'stateChange', 'the trigger it had is kept, as on a knob');
  assert.deepEqual(thrownShows, ['Words', 'A count'], 'no value to throw');
  assert.deepEqual(thrownFrom, ['The key', 'Above it']);
  assert.ok(wordsField, 'the words, to write');
  assert.equal(countNode.shows, 'count');
  assert.ok(!countField, 'a count has no words to write');
});

await ev(() => window.__anim.addAnimationNamed('filling'));
await settle();
await ev(() => window.__anim.pickKind('keyframes'));
await settle();
const holdTriggers = await ev(() => window.__anim.triggerOptions());
await ev(() => window.__anim.chooseTrigger('hold'));
await settle();
const holdNode = await ev(() => window.__anim.timedAnimation('filling'));
check('a timed button is offered the hold: a keyframe animation that plays while it is held to confirm', () => {
  assert.ok(holdTriggers.includes('hold'), `triggers: ${holdTriggers.join(', ')}`);
  assert.equal(holdNode.trigger.type, 'hold');
});

// --- A choice group's options as parts (2026-11-27) ----------------------------------------------

const knobTriggers = holdTriggers;
await ev(() => window.__anim.selectChoice());
await settle();
await ev(() => window.__anim.addAnimationNamed('cascade'));
await settle();
await ev(() => window.__anim.pickKind('keyframes'));
await settle();
const choiceTriggers = await ev(() => window.__anim.triggerOptions());
const choiceParts = await ev(() => window.__anim.playsOnOptions());
const wholeStagger = await ev(() => window.__anim.hasRow('Each option'));
assert.ok(await ev(() => window.__anim.playOn('Every option')), `plays on: ${choiceParts.join(' | ')}`);
await settle();
const optionStagger = await ev(() => window.__anim.hasRow('Each option'));
const orderBefore = await ev(() => window.__anim.hasRow('Order'));
await ev(() => window.__anim.typeOptionStagger(90));
await settle();
const orderAfter = await ev(() => window.__anim.hasRow('Order'));
await ev(() => window.__anim.clickSegment('Option order', 'Out from the chosen'));
await settle();
await ev(() => window.__anim.chooseTrigger('optionsChange'));
await settle();
const cascadeNode = await ev(() => window.__anim.choiceAnimation('cascade'));
check('a choice group\'s options are places a keyframe animation plays on: the thumb, the chosen, every option and label', () => {
  for (const label of ['Thumb', 'Chosen option', 'Every option', 'Chosen label', 'Every label']) assert.ok(choiceParts.includes(label), choiceParts.join(' | '));
});
check('on every option it can take them one after another, in an order; not on the whole group', () => {
  assert.ok(!wholeStagger, 'the whole group is one thing');
  assert.ok(optionStagger, 'Each option, so many ms later');
  assert.ok(!orderBefore && orderAfter, 'an order once there is a stagger to order');
  assert.deepEqual(cascadeNode.targets, [{ path: 'Parts.option' }]);
  assert.equal(cascadeNode.optionStagger, 90);
  assert.equal(cascadeNode.optionOrder, 'fromChosen');
});
check('"when its options change" is offered on a choice group, and on nothing else', () => {
  assert.ok(choiceTriggers.includes('optionsChange'), choiceTriggers.join(', '));
  assert.equal(cascadeNode.trigger.type, 'optionsChange');
  assert.ok(!knobTriggers.includes('optionsChange'), `a timed button: ${knobTriggers.join(', ')}`);
});

// --- The rules --------------------------------------------------------------------------------

check('there is not one slider in the tab', async () => {});
assert.equal(await ev(() => window.__anim.sliderCount()), 0);

check('and not one JSON box either — that is the thing this tab replaces', async () => {});
assert.equal(await ev(() => window.__anim.jsonBoxes()), 0);

if (failures.length) {
  console.error('\nconsole/page errors:\n' + failures.join('\n'));
  await browser.close();
  server.close();
  process.exit(1);
}

console.log('\nanimation tab: all checks passed');
await browser.close();
server.close();
