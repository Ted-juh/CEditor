import { validateExportControlNames } from './exportControlNames.mjs';
import { join } from 'node:path';
import { existsSync, readFileSync } from 'node:fs';

// Match Parameter in PanelHost.h. Keep the first binding and its port position.
// Distinct keys sharing a host id need a rename before export.
export function playerDocument(panel) {
  if (!Array.isArray(panel.exportParameters)) return panel;
  validateExportControlNames(panel);
  const ids = new Map();
  const exportParameters = panel.exportParameters.filter(({ id }) => {
    if (typeof id !== 'string' || !id) throw new Error('Missing parameter id');
    let hash = 2166136261;
    for (const byte of Buffer.from(id)) hash = Math.imul(hash ^ byte, 16777619);
    const hostId = hash & 0x7fffffff;
    const first = ids.get(hostId);
    if (first === undefined) {
      ids.set(hostId, id);
      return true;
    }
    if (first !== id) throw new Error(`Parameter id collision between ${first} and ${id}. Rename one control.`);
    console.warn(`Skipping duplicate parameter ${id}, keeping the first binding`);
    return false;
  });
  return exportParameters.length === panel.exportParameters.length ? panel : { ...panel, exportParameters };
}

export function playerProfiles(panel, profileDir) {
  const profiles = Object.create(null);
  // Match playerDeviceTarget: explicit requirements take priority over saved mappings.
  // Earlier documents stored each role directly under deviceSession.
  const session = panel.deviceSession ?? {};
  const roles = new Map(Object.entries(session).filter(([, value]) => value?.profileId));
  for (const [role, mapping] of Object.entries(session.roleMappings ?? {}))
    if (mapping?.profileId) roles.set(role, mapping);
  for (const required of [...(panel.requiredProfiles ?? [])].reverse())
    if (required?.role && required.profileId) roles.set(required.role, required);
  if (!roles.size) roles.set('mainSynth', { profileId: 'roland-gaia' });
  for (const [role, mapping] of roles) {
    const id = mapping?.profileId;
    if (!profileDir || !id || !/^[a-z0-9._-]+$/i.test(id)) continue;
    const path = join(profileDir, id + '.mo-device.json');
    if (!existsSync(path)) { console.warn('Missing profile ' + id); continue; }
    const profile = JSON.parse(readFileSync(path, 'utf8'));
    if (profile.id !== id) throw new Error('Wrong profile in ' + path);
    profiles[role] = profile;
  }
  return profiles;
}

export function panelId(guid) {
  const key = String(guid ?? '').trim();
  if (!key) throw new Error('Export requires a persistent panel GUID.');
  // The wrapper derives its VST3 class ID from the CLAP ID. Neither may
  // change when a panel gets a new title or publisher.
  return 'org.conspire.panel.' + Buffer.from(key, 'utf8').toString('hex');
}
