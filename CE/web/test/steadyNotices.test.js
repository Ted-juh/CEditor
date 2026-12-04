// steadyNotices.test.js — HoSTage's messages and the Stage's trouble move nothing when they come and go.
//
// HoSTage's error and its five-second "Saved…" were rows above the keyboard: the keyboard and the
// rack dropped by their height when one came, and came back up five seconds after every save. They
// float over the workspace now, at its top right, beside a utility drawer when one is open. The
// Stage's trouble was a row only while something was wrong, sized by what it said, so the hero, the
// controls and the rig moved under a performer's hands; its row is kept now, one height with
// trouble and without (the owner chose that over a layer, which would cover part of the stage).
// sounds.mjs holds the keyboard still through saves and an error; stageScreen.mjs holds the stage
// still through trouble, long trouble, wide and narrow. scriptTrustBanner.test.js has the editor's
// two notices, which went over the canvas for the same reason.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { render } from 'svelte/server';

import StageTrouble from '../src/CE_Application/sections/stage/StageTrouble.svelte';

const src = (path) => readFileSync(new URL(`../src/CE_Application/${path}`, import.meta.url), 'utf8');
const rule = (source, selector) => new RegExp(`${selector.replace(/[.]/g, '\\.')}\\s*\\{([^}]*)\\}`).exec(source)?.[1] ?? '';

test('HoSTage: the error and the saved message float over the workspace, beside an open drawer', () => {
  const view = src('sections/InstrumentHostView.svelte');
  const stack = /<div class="host-notices"[^>]*>([\s\S]*?)\n {4}<\/div>\n {2}\{\/if\}/.exec(view)?.[1] ?? '';
  assert.match(stack, /<div class="host-error" role="alert">/, 'the error is in the floating stack');
  assert.match(stack, /data-testid="host-save-notice"/, 'so is the saved message');
  assert.match(stack, /aria-label="Dismiss the error"/);
  assert.equal(view.match(/class="host-error"/g).length, 1, 'and nowhere else');
  assert.match(view, /class:beside-drawer=\{utilityDrawerOpen\}/);
  assert.match(view, /const utilityDrawerOpen = \$derived\(!!activeUtility && \(activeUtility !== 'library' \|\| buildWorkspace !== 'rack'\)\);/);
  assert.match(view, /\{#if activeUtility && \(activeUtility !== 'library' \|\| buildWorkspace !== 'rack'\)\}\s*<aside class="utility-drawer"/,
    'the drawer opens on the same condition');
  const css = rule(view, '.host-notices');
  assert.match(css, /position:\s*absolute/);
  assert.match(css, /pointer-events:\s*none/, 'the space between them is the workspace\'s');
  assert.doesNotMatch(rule(view, '.host-error'), /margin/, 'no longer a row with its margins');
  assert.match(rule(view, '.host-notices.beside-drawer'), /right:\s*calc\(clamp\(380px, 40vw, 560px\) \+ 14px\)/,
    'left of the drawer, which is clamp(380px, 40vw, 560px) wide');
  assert.match(rule(view, '.utility-drawer'), /width:\s*clamp\(380px, 40vw, 560px\);/);
});

test('Stage: the trouble row is kept and one height, with trouble and without', () => {
  const clear = render(StageTrouble, { props: { troubles: [] } }).body;
  assert.match(clear, /data-testid="stage-trouble-slot"/);
  assert.match(clear, /data-testid="stage-trouble-clear"/);
  assert.match(clear, /No trouble reported/);
  assert.doesNotMatch(clear, /role="alert"/, 'nothing to alert about');

  const text = 'C3 has been down for 32 s and the keyboard has sent nothing since: a lost note-off.';
  const troubled = render(StageTrouble, { props: { troubles: [
    { key: 'midi:c3', severity: 3, kind: 'note', title: 'Stuck note · C3', text, actions: [{ kind: 'panic', label: 'Silence everything' }] },
    { key: 'midi:e2', severity: 2, kind: 'note', title: 'Held note · E2', text: 'E2 has been held a while.', actions: [] },
  ] } }).body;
  assert.match(troubled, /data-testid="stage-trouble-slot"/, 'the same slot');
  assert.match(troubled, /role="alert" data-testid="stage-trouble"/);
  assert.match(troubled, new RegExp(`title="Stuck note · C3\\. ${text.replace(/[.]/g, '\\.')}"`), 'the whole of it in the tooltip');
  assert.match(troubled, /and 1 more/);

  const trouble = src('sections/stage/StageTrouble.svelte');
  assert.match(rule(trouble, '.trouble-slot'), /height:\s*64px/, 'its height is the slot\'s');
  assert.match(rule(trouble, '.trouble'), /height:\s*100%[\s\S]*flex-wrap:\s*nowrap[\s\S]*overflow:\s*hidden/);
  assert.match(rule(trouble, '.text'), /-webkit-line-clamp:\s*2/, 'cut to fit');
  assert.match(rule(trouble, '.actions'), /overflow-x:\s*auto/, 'the fixes scroll rather than wrap');
  assert.match(trouble, /@media \(max-width: 760px\) \{ \.trouble-slot \{ height: 100px; \} \}/, 'two lines on a narrow stage');
  const stage = src('sections/StageView.svelte');
  assert.match(stage, /\.stage :global\(\.trouble-slot\) \{ grid-area: trouble; \}/);
  assert.match(stage, /\.hero, \.next-card, \.notes-card, \.set-rail \{ min-height: auto; \}/,
    'narrow, the panels take what they hold rather than spill over the trouble row');
});
