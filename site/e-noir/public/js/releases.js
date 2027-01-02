// Reads the downloads from the public downloads repository's GitHub Releases.
// One release per program version, tagged <program>-v<version>, e.g. informant-v1.0.0.
// The files stay on GitHub; the site only links to them.
//
//   const { programs, error } = await loadReleases();
//   programs = { informant: { version, date, notesUrl, files: [{ name, url, size, os }] }, ... }

export const DOWNLOADS_REPO = 'Ted-juh/modus-operandi-downloads';
export const FORUM_URL = `https://github.com/${DOWNLOADS_REPO}/discussions`;

const osOf = (name) => {
  const n = name.toLowerCase();
  if (/\.(exe|msi)$|win/.test(n)) return 'Windows';
  if (/\.(dmg|pkg)$|mac/.test(n)) return 'macOS';
  if (/\.(appimage|deb|rpm|tar\.gz)$|linux/.test(n)) return 'Linux';
  return 'Other';
};
export const sizeText = (bytes) => (bytes / 1048576).toFixed(1) + ' MB';

export async function loadReleases(repo = DOWNLOADS_REPO) {
  const programs = {};
  try {
    const res = await fetch(`https://api.github.com/repos/${repo}/releases?per_page=100`,
      { headers: { Accept: 'application/vnd.github+json' } });
    if (res.status === 404) return { programs, error: null };   // no repository yet: nothing released
    if (!res.ok) throw new Error(`GitHub answered ${res.status}`);
    for (const r of await res.json()) {                       // newest first
      if (r.draft || r.prerelease) continue;
      const m = /^([a-z]+)-v(.+)$/i.exec(r.tag_name);
      if (!m) continue;
      const key = m[1].toLowerCase();
      if (programs[key]) continue;                            // keep only the newest of each program
      programs[key] = {
        version: m[2], date: r.published_at.slice(0, 10), notesUrl: r.html_url,
        files: r.assets.map((a) => ({ name: a.name, url: a.browser_download_url, size: a.size, os: osOf(a.name) })),
      };
    }
    return { programs, error: null };
  } catch (e) {
    return { programs, error: e.message };
  }
}
