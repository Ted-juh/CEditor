// hostageCreator.test.js — Build product in the creator (docs/design/hostage-creator-editor-player.md,
// step 5).
//
// The host builds a product itself (ProductBuilder.h; testProductBuilder, testBuildProductCommand
// and testCreatorLicence in CE/tests/InstrumentHostServiceTests.cpp). This file holds the page to
// what the host reports, the creator's installer to the developer's (build-host-product.mjs: the
// same switches, in the same order, for the same script), and CONspire and its own installer to the
// parts that let it build with nothing else installed.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { get } from 'svelte/store';

import {
  emptyCreator, normalizeCreator, creatorCanBuild, normalizeHostState,
  buildHostProduct, hostBuild, installCreatorLicence, hostLastError,
} from '../src/CE_Application/stores/instrumentHost.js';
import { editorOnlyCommand } from '../src/CE_Application/utils/hostageRole.js';
import { stageCommandAllowed } from '../src/CE_Application/utils/stageLock.js';
import {
  normalizeProject, isccArgs, TEMPLATE_DEFINES,
} from '../../../tools/scripts/build-host-product.mjs';

const repo = (...parts) => readFileSync(new URL(`../../../${parts.join('/')}`, import.meta.url), 'utf8');
const source = (file) => readFileSync(new URL(`../src/CE_Application/${file}`, import.meta.url), 'utf8');

test('the page is told what the creator can build, and whether it may', () => {
  assert.deepEqual(normalizeCreator(undefined), emptyCreator());
  const ready = normalizeCreator({
    available: true, standalone: true, vst3: true, helpers: true, installer: true, licence: { required: false },
  });
  assert.equal(creatorCanBuild(ready), true);
  assert.equal(creatorCanBuild({ ...ready, busy: true }), false, 'one build at a time');
  assert.equal(creatorCanBuild({ ...ready, helpers: false }), false, 'every product needs the scanner and the worker');
  assert.equal(creatorCanBuild({ ...ready, standalone: false, vst3: false }), false, 'nothing to build from');
  assert.equal(creatorCanBuild({ ...ready, installer: false }), true, 'without Inno Setup it builds the folder');

  const gated = { ...ready, licence: { required: true, licensed: false, licensee: '', detail: '' } };
  assert.equal(creatorCanBuild(gated), false, 'a build with the vendor\'s key waits for a Creator licence');
  assert.equal(creatorCanBuild({ ...gated, licence: { ...gated.licence, licensed: true } }), true);
  assert.equal(creatorCanBuild(emptyCreator()), false, 'a HoSTage program is not the creator');

  const last = normalizeCreator({ last: { ok: true, folder: '/out/Night Rack 2.0.0', installer: '' } }).last;
  assert.deepEqual(last, { ok: true, name: '', folder: '/out/Night Rack 2.0.0', installer: '', message: '' });
  assert.equal(normalizeHostState({ creator: { available: true } }).creator.available, true);
});

test('only the editor builds, or holds a Creator licence, and not under Stage Lock', () => {
  for (const cmd of ['buildHostProduct', 'installCreatorLicence', 'removeCreatorLicence']) {
    assert.equal(editorOnlyCommand({ cmd }), true, `${cmd} is the editor's`);
    assert.equal(stageCommandAllowed(true, cmd), false, `${cmd} waits for Stage Lock to come off`);
  }
});

test('in the preview, a build ends as one without Inno Setup does, and asks for no licence', () => {
  buildHostProduct();
  const build = get(hostBuild);
  assert.equal(build.done, true);
  assert.equal(build.ok, true);
  assert.match(build.lines.at(-1), /Built as a folder, without an installer: Inno Setup 6 was not found/);

  hostLastError.set('');
  installCreatorLicence('{}');
  assert.match(get(hostLastError), /does not ask for a Creator licence/);
});

test('the Project utility is the creator\'s, says what it needs, and asks for a licence when the build does', () => {
  const view = source('sections/InstrumentHostView.svelte');
  assert.match(view, /hostUtilities\.filter\(\(u\) => !\(u\.id === 'project' && \(player \|\| !creator\.available\)\)\)/,
    'a product or a player has no Project utility: it makes players');
  assert.match(view, /data-testid="host-build-elsewhere">\s*Products are built in HoSTage itself/,
    'and says where products are made if it is reached anyway');
  assert.match(view, /data-testid="host-build"\s+disabled=\{!creatorCanBuild\(creator\)\}/);
  assert.match(view, /\{#if creator\.licence\.required\}/, 'the licence box is there only when the build asks');
  assert.match(view, /onclick=\{\(\) => \{ installCreatorLicence\(creatorLicenceText\); creatorLicenceText = ''; \}\}/);
});
