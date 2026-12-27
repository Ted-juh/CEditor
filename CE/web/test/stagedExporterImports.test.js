// stagedExporterImports.test.js — the exporter an installed CONspire runs finds every file it imports.
//
// package-installer.ps1 copies a few web helpers beside the exporter (tools/scripts/shared), because an
// installed app has no CE/web/src. The rename gave those helpers an import of ../product.js that the
// staging did not copy, and the installed exporter stopped at its first line; only a Windows test that
// stages for real (exportValidation.test.js) saw it. This one reads the list the packager stages, lays
// the files out as it does, and imports them, so the same mistake fails on any platform.

import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, mkdirSync, copyFileSync, readFileSync, writeFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const REPO = fileURLToPath(new URL('../../../', import.meta.url));
const SOURCE = path.join(REPO, 'CE/web/src/CE_Application');

function stagedHelpers() {
  const packager = readFileSync(path.join(REPO, 'tools/scripts/package-installer.ps1'), 'utf8');
  const list = packager.match(/foreach \(\$helper in @\(([^)]*)\)\)/);
  assert.ok(list, 'package-installer.ps1 names the helpers it stages');
  return [...list[1].matchAll(/"([^"]+)"/g)].map((m) => m[1].replaceAll('\\', '/'));
}

function relativeImports(file) {
  const text = readFileSync(file, 'utf8');
  return [...text.matchAll(/(?:from|import)\s*\(?\s*['"](\.{1,2}\/[^'"]+)['"]/g)].map((m) => m[1]);
}

test('every file a staged helper imports is staged too, where the import looks for it', () => {
  const staged = new Set(stagedHelpers());
  for (const helper of staged) {
    for (const spec of relativeImports(path.join(SOURCE, helper))) {
      const target = path.posix.normalize(path.posix.join(path.posix.dirname(helper), spec));
      assert.ok(staged.has(target), `${helper} imports ${spec}, which package-installer.ps1 does not stage`);
    }
  }
});

test('the staged helpers load where export-panel-template.mjs looks for them, away from the checkout', async () => {
  const root = mkdtempSync(path.join(tmpdir(), 'conspire-staged-helpers-'));
  try {
    const shared = path.join(root, 'tools/scripts/shared');
    for (const helper of stagedHelpers()) {
      mkdirSync(path.dirname(path.join(shared, helper)), { recursive: true });
      copyFileSync(path.join(SOURCE, helper), path.join(shared, helper));
    }
    writeFileSync(path.join(shared, 'package.json'), '{"type":"module"}');

    const template = readFileSync(path.join(REPO, 'tools/scripts/export-panel-template.mjs'), 'utf8');
    const lookedFor = template.match(/path\.join\(HERE, '([^']+)', name\)/);
    assert.ok(lookedFor, 'export-panel-template.mjs says where an installed helper is');
    const helperPath = (name) => path.join(root, 'tools/scripts', lookedFor[1], name);

    const { deriveIdentity } = await import(pathToFileURL(helperPath('exportIdentity.js')).href);
    const { identityInputsFromPanel } = await import(pathToFileURL(helperPath('panelIdentityInputs.js')).href);
    assert.equal(typeof deriveIdentity, 'function');
    assert.equal(typeof identityInputsFromPanel, 'function');
  } finally {
    rmSync(root, { recursive: true, force: true });
  }
});
