/** The profiles Interrogator lists, and the id a new one gets. */

/** Every profile the service knows, by maker then name, narrowed by a search over name, maker and id. */
export function profileChoices(profiles, search = '') {
  const words = String(search).toLowerCase().split(/\s+/).filter(Boolean);
  return (profiles ?? [])
    .filter((entry) => entry?.id)
    .map((entry) => ({
      id: String(entry.id),
      name: String(entry.name || entry.id),
      manufacturer: String(entry.manufacturer ?? ''),
      localDraft: entry.localDraft === true,
    }))
    .filter((entry) => {
      const haystack = `${entry.name} ${entry.manufacturer} ${entry.id}`.toLowerCase();
      return words.every((word) => haystack.includes(word));
    })
    .sort((a, b) => a.manufacturer.localeCompare(b.manufacturer) || a.name.localeCompare(b.name));
}

/**
 * A file-safe id for a new profile, from its name: "Roland JX-3P" -> "roland-jx-3p", and
 * "roland-jx-3p-2" when that is taken. The service saves it as <id>.mo-device.json.
 */
export function newProfileId(name, takenIds = []) {
  const base = String(name).toLowerCase().normalize('NFKD').replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '') || 'device';
  const taken = new Set((takenIds ?? []).map(String));
  if (!taken.has(base)) return base;
  for (let n = 2; ; n += 1) if (!taken.has(`${base}-${n}`)) return `${base}-${n}`;
}
