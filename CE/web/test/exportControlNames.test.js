import test from 'node:test';
import assert from 'node:assert/strict';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { createPanel, deserializePanel, serializePanel } from '../src/CE_Application/stores/panelModel.js';
import { serializePanelForExport } from '../src/CE_Application/stores/panels.js';
import { preparePanelForExport } from '../src/CE_Application/stores/panelExportPreparation.js';
import { exportFormFor } from '../../../tools/scripts/lib/exportDocument.mjs';
import { playerDocument } from '../../../tools/scripts/lib/playerData.mjs';

function knob(id, name = 'tone.Cutoff') {
  return createControl('Knob', { Core: { id, name } });
}

test('ambiguous controls still load and save, but both export paths identify the knob to rename', async () => {
  const panel = createPanel('Two filters');
  panel.controls = [knob('filterA'), knob('filterB')];
  const saved = serializePanel(panel);
  const reopened = deserializePanel(saved);
  assert.deepEqual(reopened.controls.map(c => c._children.Core.name), ['tone.Cutoff', 'tone.Cutoff']);
  const reason = /tone\.Cutoff.*filterA.*filterB.*Rename.*filterB/;
  await assert.rejects(preparePanelForExport(serializePanelForExport(reopened)), reason);
  await assert.rejects(exportFormFor(JSON.parse(saved)), reason);
});

test('a prepared payload with a single surviving lane still cannot target two controls across containers', () => {
  const group = createControl('Group', { Core: { id: 'group', name: 'Filter' } });
  group._children.Children = { _children: { filterB: knob('filterB') } };
  const payload = { documentForm: 'export', controls: [knob('filterA'), group],
    exportParameters: [{ id: 'legacy', controlName: 'tone.Cutoff', path: 'tone.Cutoff.value' }] };
  assert.throws(() => playerDocument(payload), /tone\.Cutoff.*filterA.*filterB.*Rename.*filterB/);
  group._children.Children._children.filterB._children.Core.name = 'tone.Resonance';
  assert.equal(playerDocument(payload), payload);
});

test('duplicate names outside the exported lanes do not block an unrelated parameter', () => {
  const panel = { controls: [knob('x'), knob('y'), knob('z', 'Level')],
    exportParameters: [{ id: 'Level.value', controlName: 'Level', path: 'Level.value' }] };
  assert.equal(playerDocument(panel), panel);
});
