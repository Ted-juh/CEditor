// Whether a panel's motion holds still: the system's word, unless the app's setting says play.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { get } from 'svelte/store';

import {
  reducedMotion, reducedMotionFrom, reducedMotionNow, setPanelMotionAlways, panelMotionAlways,
} from '../src/CE_Application/utils/motionPreference.js';
import { systemReducedMotion } from '../src/CE_Application/stores/reducedMotion.js';
import { playPanelMotionAlways, applyGeneralSettingsToRuntime, DEFAULT_GENERAL_SETTINGS } from '../src/CE_Application/stores/runtimePreferences.js';

const read = (path) => readFileSync(new URL(path, import.meta.url), 'utf8');

test('motion holds still only where the system asks and the app does not say otherwise', () => {
  assert.equal(reducedMotionFrom(false, false), false);
  assert.equal(reducedMotionFrom(false, true), false);
  assert.equal(reducedMotionFrom(true, false), true);
  assert.equal(reducedMotionFrom(true, true), false, 'the setting wins over the system');
});

test('with no window nothing asks for stillness, and the store is the one the old name gives out', () => {
  assert.equal(reducedMotionNow(), false);
  assert.equal(get(reducedMotion), false);
  assert.equal(systemReducedMotion, reducedMotion);
});

test('the setting reaches the preference from its store, whoever writes it', () => {
  assert.equal(DEFAULT_GENERAL_SETTINGS.playPanelMotionAlways, false, 'off unless set: the editor shows what a plug-in will');
  playPanelMotionAlways.set(true);
  assert.equal(panelMotionAlways(), true);
  applyGeneralSettingsToRuntime({ ...DEFAULT_GENERAL_SETTINGS });
  assert.equal(panelMotionAlways(), false, 'a restored session sets it back');
  setPanelMotionAlways(false);
});

test('no renderer asks the system itself: the setting could not reach one that did', () => {
  const asks = /matchMedia\(['"]\(prefers-reduced-motion/;
  const inCss = /@media \(prefers-reduced-motion/;
  for (const dir of ['../src/CE_Application/editor/', '../src/CE_Application/components/animation/', '../src/CE_Panel/components/']) {
    for (const name of readdirSync(new URL(dir, import.meta.url))) {
      if (!/\.(svelte|js)$/.test(name)) continue;
      const source = read(dir + name);
      assert.doesNotMatch(source, asks, `${name} reads the media query; ask reducedMotionNow()`);
      assert.doesNotMatch(source, inCss, `${name} stills by @media; hang the rule off html.ce-reduced-motion`);
    }
  }
});

test('a renderer that stills its motion asks the shared preference', () => {
  for (const name of ['CurveDisplayRenderer', 'EnvelopeRenderer', 'MeterRenderer', 'LcdDisplayRenderer', 'PixelDisplayRenderer', 'CrossfaderRenderer']) {
    const source = read(`../src/CE_Application/editor/${name}.svelte`);
    assert.match(source, /import \{ reducedMotionNow \} from '\.\.\/utils\/motionPreference\.js';/, name);
    assert.match(source, /function prefersReducedMotion\(\) \{ return reducedMotionNow\(\); \}/, name);
  }
});

test('the settings page offers it, and says what the system asks for', () => {
  const page = read('../src/CE_Application/settings/GeneralSettings.svelte');
  assert.match(page, /data-testid="panel-motion-always" checked=\{general\.playPanelMotionAlways\}/);
  assert.match(page, /setBool\('playPanelMotionAlways', event\)/);
  assert.match(page, /systemReducesMotion\(\)/);
});