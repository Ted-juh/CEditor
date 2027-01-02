// Fills each program's block from GitHub Releases. With no repository or no release yet,
// the block keeps the line it already has in the HTML: "No downloads yet."
import { loadReleases, sizeText, FORUM_URL } from './releases.js';

document.querySelectorAll('a[data-forum]').forEach((a) => { a.href = FORUM_URL; });

const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; };

const { programs } = await loadReleases();
document.querySelectorAll('[data-program]').forEach((box) => {
  const p = programs[box.dataset.program];
  const files = p ? p.files.filter((f) => f.os === 'Windows' || f.os === 'Linux') : [];
  if (!files.length) return;

  const meta = el('p', 'dl__meta');
  meta.append('Version ', el('span', 'measured', p.version), ', released ', el('span', 'measured', p.date), '. ');
  const notes = el('a', 'link', 'Release notes'); notes.href = p.notesUrl; meta.append(notes);

  const rows = files.sort((a, b) => b.os.localeCompare(a.os)).map((f) => {
    const row = el('div', 'dl__file');
    const get = el('a', 'btn btn--small', 'Download'); get.href = f.url;
    get.setAttribute('aria-label', `Download ${f.name} for ${f.os}`);
    row.append(el('span', 'dl__os', f.os), el('span', 'measured', f.name), el('span', 'measured', sizeText(f.size)), get);
    return row;
  });
  box.replaceChildren(meta, ...rows);
});
