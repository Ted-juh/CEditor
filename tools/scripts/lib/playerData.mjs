import { join } from 'node:path';
import { existsSync, readFileSync } from 'node:fs';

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
