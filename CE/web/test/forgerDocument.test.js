// forgerDocument.test.js — Forger's one component (src/Forger/forgerDocument.js): a knob made from a
// starter, edited, saved as a component file and opened again; and the library folder adding only
// what the library does not hold (stores/componentLibraryFolder.js).

import test from 'node:test';
import assert from 'node:assert/strict';
import { get } from 'svelte/store';

import {
  componentFileText, componentPackage, forgerControl, forgerDocument, forgerFile, forgerModified,
  markSavedTo, newComponent, openComponentText,
} from '../src/Forger/forgerDocument.js';
import { updateControlProperty } from '../src/CE_Application/stores/controls.js';
import { componentDocuments } from '../src/CE_Application/stores/componentWorkspace.js';
import { newPackagesFromFolder } from '../src/CE_Application/stores/componentLibraryFolder.js';
import { customComponentPackageId } from '../src/CE_Application/utils/customComponentPackage.js';

test('a knob made, edited, saved and opened again in Forger comes back as it was saved', () => {
  newComponent('starter.circularTickSlider');
  assert.equal(get(componentDocuments).length, 1);
  assert.equal(get(forgerModified), false);
  const id = get(forgerControl)._children.Core.id;

  updateControlProperty(id, 'Transform.width', 180);
  assert.equal(get(forgerModified), true, 'an edit is unsaved');

  const pkg = componentPackage({ name: 'My Knob', version: '1.2.0' });
  const text = componentFileText(pkg.envelope);
  markSavedTo('/somewhere/My Knob-1.2.0.mo-component.json', '1.2.0');
  assert.equal(get(forgerModified), false);

  newComponent('starter.blankCanvas');
  assert.equal(get(componentDocuments).length, 1, 'one component open at a time');

  const opened = openComponentText(text, '/somewhere/My Knob-1.2.0.mo-component.json');
  assert.equal(opened.ok, true);
  assert.equal(get(componentDocuments).length, 1);
  assert.equal(get(forgerDocument).name, 'My Knob');
  assert.equal(get(forgerControl)._children.Transform.width, 180);
  assert.equal(get(forgerFile).version, '1.2.0');
  assert.equal(get(forgerModified), false);

  const folder = { packages: [{ fileName: 'My Knob-1.2.0.mo-component.json', text }, { fileName: 'again.json', text }] };
  assert.equal(newPackagesFromFolder(folder, []).length, 1, 'the same package twice is added once');
  assert.equal(newPackagesFromFolder(folder, [{ id: customComponentPackageId(pkg.envelope) }]).length, 0, 'one the library holds is not added');
});
