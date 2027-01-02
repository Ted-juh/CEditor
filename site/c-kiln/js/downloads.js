// Downloads page: fills each program's block from GitHub Releases.
// Until the repository has releases, every block keeps its "No downloads yet" text.
import './chrome.js';
import { loadReleases, sizeText } from './releases.js';

const el = (tag, cls, text) => { const n = document.createElement(tag); if (cls) n.className = cls; if (text) n.textContent = text; return n; };

const { programs } = await loadReleases();
document.querySelectorAll('[data-program]').forEach((block) => {
  const rel = programs[block.dataset.program];
  const files = rel ? rel.files.filter((f) => f.os === 'Windows' || f.os === 'Linux') : [];
  if (!files.length) return;
  const list = el('ul', 'dl__list');
  files.forEach((f) => {
    const a = el('a', 'btn btn--ghost btn--small', `${f.os}, ${sizeText(f.size)}`);
    a.href = f.url; a.title = f.name;
    const li = el('li'); li.append(a); list.append(li);
  });
  const meta = el('p', 'dl__meta', `Version ${rel.version}, ${rel.date}. `);
  const notes = el('a', 'link', 'Release notes'); notes.href = rel.notesUrl; meta.append(notes);
  block.querySelector('[data-files]').replaceChildren(list, meta);
});
