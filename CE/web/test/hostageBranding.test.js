import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';

const read = (relative) => fs.readFileSync(new URL(relative, import.meta.url), 'utf8');
const view = read('../src/CE_Application/sections/InstrumentHostView.svelte');
const logo = read('../src/CE_Application/components/HostageLogo.svelte');
const cmake = read('../../../CMakeLists.txt');
const ctrl49Page = read('../../../tools/ctrl49/Hostage_MultiKnob.lua');

test('the Hostage header separates identity, mode, transport and emergency action', () => {
  assert.match(view, /import HostageLogo from '\.\.\/components\/HostageLogo\.svelte'/);
  assert.match(view, /class="host-brand"[\s\S]*<HostageLogo \/>/);
  assert.match(logo, /<svg[\s\S]*viewBox="0 0 348 72"[\s\S]*role="img"/);
  assert.match(logo, /wordmark-outline">HO<\/tspan><tspan class="wordmark-accent">ST<\/tspan>/,
    'the small header mark must preserve the outlined letters and filled orange ST');
  assert.doesNotMatch(view, /\.host-logo\s*\{/,
    'the header must not resize and negatively position the old padded raster');
  assert.match(view, /PLUG-IN HOST · LIVE STAGE/);
  assert.match(view, /class="host-mode"[\s\S]*class="host-command-area"/);
  assert.match(view, /class="host-transport-group"[\s\S]*data-testid="host-transport"/);
  assert.match(view, /class="host-global-actions"[\s\S]*class="panic"/);
  assert.match(view, /@media \(max-width: 1400px\)\s*\{[^}]*\.host-header[^}]*\}\s*\.host-command-area\s*\{[^}]*grid-column: 1 \/ -1/,
    'the command area must wrap as a unit instead of crushing the transport');
});

test('plug-in scanning moved from global chrome into the Library utility', () => {
  const headerEnd = view.indexOf('</header>');
  const library = view.indexOf('<HostLibraryPanel');
  assert.ok(headerEnd >= 0 && library > headerEnd);
  assert.doesNotMatch(view.slice(0, headerEnd), /data-testid="host-scan"/);
  const libraryPanel = read('../src/CE_Application/sections/HostLibraryPanel.svelte');
  assert.match(libraryPanel, /data-testid="host-scan"[\s\S]{0,160}Scan plug-ins/);
});

test('Hostage is the runtime name, and the editor has no Hostage tab since HoSTage left it', () => {
  assert.match(read('../host.html'), /<title>Hostage<\/title>/);
  assert.doesNotMatch(read('../src/CE_Application/stores/panels.js'), /name: 'Hostage'/);
  assert.doesNotMatch(read('../src/CE_Application/editor/TabBar.svelte'), /instrumentHost/);
  assert.doesNotMatch(read('../src/CE_Application/layout/MenuBar.svelte'), /Hostage/);
});
