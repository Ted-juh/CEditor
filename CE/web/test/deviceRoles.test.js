// deviceRoles.test.js — which synths a session is actually talking to.
//
// Several synths at once was never missing from the model. A device is a NAME: control bindings
// carry one, every send carries one, and the mappings are a map from name to profile-and-ports.
// What was missing is that every mapDeviceRole call in the UI passed one hardcoded constant,
// `mainSynth`, so that was the only device anything could configure.
//
// And the names in the data did not agree with it. All 189 of the GAIA panel's bindings name a
// device called `primary`. Sending one looks it up, finds nothing, and gives up with "Not sent:
// unresolved profile for primary" — so the panel could not reach a synth whichever port you picked,
// because the port was attached to a different name than its controls asked for.
//
// There are no slots and no fixed number of them. The name the user gives a device IS its identity,
// which is why renaming has to rewrite the bindings rather than update a label beside them.

import test from 'node:test';
import assert from 'node:assert/strict';
import { fileURLToPath } from 'node:url';

import {
  countRolesInControls, countRolesInPanels, deviceRoleRows, profileForDevice, renameRoleInControls, renameRoleInPanel, requiredProfileFor,
} from '../src/CE_Application/utils/deviceRoles.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { expandControl } from '../src/CE_Application/stores/documentShape.js';
import { readText } from './support/readText.mjs';

function bound(id, role, parameterId = 'p1') {
  const control = createControl('Knob', { Core: { id } });
  control._children.DeviceBindings.bindings = [{ kind: 'deviceParameter', port: 'value', deviceRole: role, parameterId }];
  return control;
}

test('roles are counted from the bindings, not guessed', () => {
  const counts = countRolesInControls([bound('a', 'primary'), bound('b', 'primary'), bound('c', 'drums')]);
  assert.deepEqual([...counts.entries()].sort(), [['drums', 1], ['primary', 2]]);
});

test('a binding with no role of its own is not counted', () => {
  // An unset role falls back to the default at send time; counting it as a device would invent one.
  const control = createControl('Knob', { Core: { id: 'a' } });
  control._children.DeviceBindings.bindings = [{ kind: 'deviceParameter', port: 'value', parameterId: 'p' }];
  assert.equal(countRolesInControls([control]).size, 0);

  control._children.DeviceBindings.bindings = [{ deviceRole: '   ', parameterId: 'p' }];
  assert.equal(countRolesInControls([control]).size, 0, 'a blank role is not a device');
});

test('roles are summed across every open panel', () => {
  const counts = countRolesInPanels([
    { controls: [bound('a', 'primary')] },
    { controls: [bound('b', 'primary'), bound('c', 'drums')] },
  ]);
  assert.deepEqual([...counts.entries()].sort(), [['drums', 1], ['primary', 2]]);
});

test('a role a panel binds to but nothing configured is listed, and flagged', () => {
  // The failure this exists for. Without it the role never appears in settings, so nobody can point
  // it at a port, so the panel's sends are dropped with no visible cause.
  const rows = deviceRoleRows(
    { mainSynth: { profileId: 'test-cc-synth' } },
    [{ controls: [bound('a', 'primary'), bound('b', 'primary')] }],
  );

  const primary = rows.find((row) => row.role === 'primary');
  assert.ok(primary, 'a role the panel binds to was left out of the settings list');
  assert.equal(primary.configured, false);
  assert.equal(primary.usedBy, 2);

  const main = rows.find((row) => row.role === 'mainSynth');
  assert.equal(main.configured, true);
  assert.equal(main.usedBy, 0, 'nothing binds to mainSynth in this panel');
});

test('nothing configured and nothing bound means no devices', () => {
  // No invented slots. A device exists because the user made one or a panel names one.
  assert.deepEqual(deviceRoleRows({}, []), []);
});

test('renaming a device renames every control that names it', () => {
  // The name IS the identity — there is no hidden id underneath — so a rename that left the
  // bindings alone would leave them asking for a device that no longer exists.
  const controls = [bound('a', 'primary'), bound('b', 'primary'), bound('c', 'drums')];
  const next = renameRoleInControls(controls, 'primary', 'Roland GAIA');

  assert.deepEqual(next.map((c) => c._children.DeviceBindings.bindings[0].deviceRole),
    ['Roland GAIA', 'Roland GAIA', 'drums']);
  assert.deepEqual(controls.map((c) => c._children.DeviceBindings.bindings[0].deviceRole),
    ['primary', 'primary', 'drums'], 'the original controls were mutated');
});

test('renaming reaches controls nested inside a container', () => {
  const child = bound('inner', 'primary');
  const container = createControl('Container', { Core: { id: 'box' } });
  container._children.Children = { _type: 'Children', _children: { inner: child } };

  const [next] = renameRoleInControls([container], 'primary', 'Juno');
  assert.equal(next._children.Children._children.inner._children.DeviceBindings.bindings[0].deviceRole, 'Juno');
});

test('renaming to a name nothing uses changes nothing, and says so by identity', () => {
  const controls = [bound('a', 'primary')];
  assert.equal(renameRoleInControls(controls, 'absent', 'x'), controls,
    'callers skip writing a panel they did not change, so an untouched array must come back as-is');
  assert.equal(renameRoleInControls(controls, 'primary', 'primary'), controls);
  assert.equal(renameRoleInControls(controls, 'primary', ''), controls);
});

test('configured roles keep their order and are not duplicated by usage', () => {
  const rows = deviceRoleRows(
    { mainSynth: { profileId: 'a' }, drums: { profileId: 'b' } },
    [{ controls: [bound('x', 'drums')] }],
  );
  assert.deepEqual(rows.map((row) => row.role), ['mainSynth', 'drums']);
  assert.equal(rows.find((row) => row.role === 'drums').usedBy, 1);
});

test('renaming reaches a panel\'s export parameters, not just its controls', () => {
  // The gap that would not have shown up in the editor at all. exportParameters name the device too
  // — 197 of them on the GAIA panel — and they are what an exported plugin binds to, so a rename
  // that stopped at the controls would break the export somewhere nothing on screen reports.
  const panel = {
    controls: [bound('a', 'old')],
    exportParameters: [{ id: 'p1', deviceRole: 'old' }, { id: 'p2', deviceRole: 'other' }],
    requiredProfiles: [{ role: 'old', profileId: 'x' }],
  };
  const next = renameRoleInPanel(panel, 'old', 'Juno-106');

  assert.equal(next.controls[0]._children.DeviceBindings.bindings[0].deviceRole, 'Juno-106');
  assert.deepEqual(next.exportParameters.map((e) => e.deviceRole), ['Juno-106', 'other']);
  assert.deepEqual(next.requiredProfiles.map((e) => e.role), ['Juno-106']);
  assert.equal(renameRoleInPanel(panel, 'absent', 'x'), panel, 'an untouched panel must come back as-is');
});

test('renaming leaves a custom component\'s part roles alone', () => {
  // Parts carry a `role` too — `cap`, `fill`, `pointer` — sharing nothing with devices but the word.
  // The GAIA panel has thousands of them, so a rename that matched `role` would rewrite the artwork.
  const knob = bound('k', 'old');
  knob._children.Parts = { _type: 'Parts', _children: { cap: { role: 'old' }, fill: { role: 'cap' } } };

  const [next] = renameRoleInControls([knob], 'old', 'Juno-106');
  assert.equal(next._children.DeviceBindings.bindings[0].deviceRole, 'Juno-106');
  assert.equal(next._children.Parts._children.cap.role, 'old', 'a part role was rewritten as if it were a device');
});

test('the GAIA panel names its device after the instrument', () => {
  // It used to say `primary` — a slot name, by accident. Nothing in the app could configure a device
  // by that name, so all 189 bindings resolved no mapping and failed with "Not sent: unresolved
  // profile for primary" whichever port was picked. Generated from make-gaia-panel.mjs, so this
  // guards the generator as much as the file.
  const panel = JSON.parse(readText(fileURLToPath(new URL('../../panels/Roland GAIA SH-01.conspire', import.meta.url))));
  const counts = countRolesInControls((panel.controls ?? []).map(expandControl));

  assert.deepEqual([...counts.keys()], ['Roland GAIA SH-01'], 'the panel names some other device');
  assert.equal(counts.get('Roland GAIA SH-01'), 278);
  // The linked envelopes now export their hardware bindings. Their local fold state and the
  // page selectors have no device role; the removed top_pages selector must not survive. The
  // patch-bank selector is nested inside bottom_pages and was invisible to the export until the
  // derivation walked the whole tree.
  const exported = new Set(panel.exportParameters.map((e) => e.deviceRole).filter(Boolean));
  assert.deepEqual([...exported], ['Roland GAIA SH-01'],
    'an exported parameter names a different device from the controls');
  assert.deepEqual(panel.exportParameters.filter((e) => !e.deviceRole).map(e => e.id), [
    ...[1, 2, 3].flatMap((tone) => [
      `tone${tone}_osc_pitchEnv_view.page`,
      `tone${tone}_filter_env_view.page`,
      `tone${tone}_amp_env_view.page`,
    ]),
    'bottom_pages.page',
    'patch_banks.page',
    // The arpeggiator's one binding is on its arpEndStep port. Until each channel took ITS binding
    // (exportParametersChannelBindings.test.js), all seven of its lanes carried it, so automating
    // the note or the gate in the exported plugin moved the synth's arp end step.
    ...['arpCurrentStep', 'arpStepCount', 'arpGate', 'arpNote', 'arpVelocity', 'arpPattern']
      .map((channel) => `arp_pattern_grid.${channel}`),
  ]);
  assert.deepEqual(panel.requiredProfiles.map((e) => e.role), ['Roland GAIA SH-01']);
});

// A device nothing has set up yet, chosen a port for in Settings → MIDI, was mapped to whichever
// profile was selected last. Opening the SH-201 panel after the AN1x's put its device on the AN1x
// profile: every binding resolved against the wrong synth, and the SH-201's read was never offered.
test('a new device starts on the profile its panel was made for', () => {
  const sh201 = {
    controls: [bound('k1', 'Roland SH-201', 'upper.filter.cutoff')],
    requiredProfiles: [{ role: 'Roland SH-201', profileId: 'roland-sh-201', version: '*' }],
  };
  const [row] = deviceRoleRows({}, [sh201]);
  assert.equal(row.requiredProfileId, 'roland-sh-201');
  assert.equal(requiredProfileFor([sh201], 'somewhere else'), '');

  const loaded = ['yamaha-an1x-dpd', 'roland-sh-201'];
  assert.equal(profileForDevice(row, loaded, 'yamaha-an1x-dpd'), 'roland-sh-201', 'not the one selected last');
  // A profile the device already has is kept: choosing a port changes the port, not the profile.
  const mapped = deviceRoleRows({ 'Roland SH-201': { profileId: 'roland-sh-201-custom' } }, [sh201])[0];
  assert.equal(profileForDevice(mapped, loaded, 'yamaha-an1x-dpd'), 'roland-sh-201-custom');
  // A panel made for a profile this machine does not have gets the fallback, not a dead mapping.
  assert.equal(profileForDevice(row, ['yamaha-an1x-dpd'], 'yamaha-an1x-dpd'), 'yamaha-an1x-dpd');
  assert.equal(profileForDevice({ requiredProfileId: '' }, loaded, 'generic-cc-dpd'), 'generic-cc-dpd');
});
