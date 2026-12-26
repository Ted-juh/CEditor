// The editor's side of the local profile engine: where a profile's source comes from when a caller
// has none to hand (the loaded profile's, in profileSources), and when the local engine is used
// instead of the C++ one. Kept out of deviceProfileLocalEngine.js so that the engine imports nothing
// of the editor's, and INFOrmant's page can use it.
import { get } from 'svelte/store';
import { isJuceAvailable } from '../bridge/bridge.js';
import { profileSources } from './deviceProfileStores.js';
import { parseProfileJSON } from './deviceProfileLocalEngine.js';

/** The source given, or else the loaded profile's. */
export function profileSourceText(profileId, source = '') {
  return String(source || get(profileSources)?.[profileId]?.source || '');
}

export function parseProfileSourceText(profileId, source = '') {
  return parseProfileJSON(profileSourceText(profileId, source));
}

export function localProfileMode(profileId, source = '') {
  return !isJuceAvailable() || !!String(source ?? '').trim() || get(profileSources)?.[profileId]?.localDraft === true;
}
