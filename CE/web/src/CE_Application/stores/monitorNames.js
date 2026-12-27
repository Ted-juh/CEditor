/**
 * Parameter names for the MIDI tab: "VCO 1 Octave = 8'" beside "CC 74", for what a device sends.
 *
 * Plan step 8.3. INFOrmant names a message from the profile chosen for its input; CONspire already
 * knows each device's profile through its device role, so it names from that, and a second profile
 * picker that could disagree with the panel is not needed. The naming itself is INFOrmant's
 * (Informant/profileNames.js), and the index is the one the Player and MIDI learn already share
 * (inboundIndexCache.js), so the three cannot read one message three ways.
 *
 * The monitor keeps NRPN memory of its own for each role, apart from the session's: the session
 * reads what arrives to follow knobs on the panel, and its reader must not be stepped twice for one
 * message. Read each message once, in the order it arrived (shared/midiMonitorList.js sees to that).
 * A role whose profile, input or variables change starts afresh, as the session's reader does.
 */
import { get } from 'svelte/store';
import { createNamer } from '../../Informant/profileNames.js';
import { DEFAULT_DEVICE_ROLE } from './deviceConstants.js';
import { deviceRoleMappings, profileSources } from './deviceProfileStores.js';
import { inboundIndexFor } from './inboundIndexCache.js';

/**
 * nameOf(bytes, role) → { name, value, … } | { plumbing: true } | null, for createMonitorRows.
 * `mappings` and `sources` are for tests; the tab reads the live stores.
 */
export function createMonitorNamer({ mappings = () => get(deviceRoleMappings), sources = () => get(profileSources) } = {}) {
  const held = new Map();   // role -> { entry, owner, namer }

  function nameOf(bytes, deviceRole) {
    const role = String(deviceRole || DEFAULT_DEVICE_ROLE);
    const mapping = mappings()?.[role];
    const profileId = String(mapping?.profileId ?? '');
    if (!profileId) return null;
    const entry = inboundIndexFor(profileId, sources()?.[profileId]?.source ?? '');
    if (!entry?.index || !entry.profile) return null;   // the source has not arrived yet
    const variables = mapping?.variables ?? {};
    const owner = JSON.stringify([profileId, mapping?.midiInput?.id ?? '', variables]);
    let own = held.get(role);
    if (!own || own.entry !== entry || own.owner !== owner) {
      own = { entry, owner, namer: createNamer(entry) };
      held.set(role, own);
    }
    return own.namer.name(bytes, role, variables);
  }

  return { nameOf, forget: () => held.clear() };
}
