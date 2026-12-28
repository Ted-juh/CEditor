import { mount } from 'svelte';
import MonitorHarness from './MonitorHarness.svelte';
import { midiMonitorEvents } from '../src/CE_Application/stores/deviceProfiles.js';
import { deviceRoleMappings, profileSources } from '../src/CE_Application/stores/deviceProfileStores.js';
import hydrasynth from '../../profiles/test/asm-hydrasynth.mo-device.json?raw';
import jp08 from '../../profiles/test/roland-jp-08.mo-device.json?raw';

// The MIDI tab with real profiles behind its device roles (monitorNames.mjs). Events are shaped as
// DeviceProfileService::appendMonitorEvent writes them, and pushed as the engine pushes them: the
// whole log, at most 500, every time.
window.__conspire__ = { backend: { emitEvent() {}, addEventListener() {} } };
const sources = { [JSON.parse(hydrasynth).id]: { source: hydrasynth }, [JSON.parse(jp08).id]: { source: jp08 } };
profileSources.set(sources);
let log = [];
let next = 0;
window.__monitor = {
  ids: { hydrasynth: JSON.parse(hydrasynth).id, jp08: JSON.parse(jp08).id },
  map(role, profileId, variables = {}) {
    deviceRoleMappings.update((m) => ({ ...m, [role]: { role, profileId, variables } }));
  },
  receive(role, hexes) {
    for (const hex of hexes) {
      next += 1;
      log.push({ eventId: next, timestamp: new Date(Date.UTC(2026, 11, 27, 10, 0, 0, next % 1000)).toISOString(),
        direction: 'in', deviceRole: role, messageType: 'cc', semantic: '', hex, status: 'received' });
    }
    log = log.slice(-500);
    midiMonitorEvents.set([...log]);
  },
  clearLog() { log = []; },
};
mount(MonitorHarness, { target: document.getElementById('host') });
