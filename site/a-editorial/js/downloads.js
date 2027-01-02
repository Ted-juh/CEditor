// Fills each program's block on the downloads page from GitHub Releases.
// While the repository has no releases (or does not exist), every block keeps "No downloads yet".
import { loadReleases, sizeText } from './releases.js';

const el = (tag, text, cls) => { const n = document.createElement(tag); if (text) n.textContent = text; if (cls) n.className = cls; return n; };

const { programs } = await loadReleases();
for (const box of document.querySelectorAll('[data-program]')) {
  const p = programs[box.dataset.program];
  if (!p || !p.files.length) continue;
  const head = el('p', `Version ${p.version}`, 'none');
  const meta = el('span', `Released ${p.date}. `, 'label');
  const notes = el('a', 'Release notes on GitHub');
  notes.href = p.notesUrl;
  meta.append(notes);
  const list = el('ul', '', 'file-list');
  for (const f of p.files) {
    const li = el('li', '', 'file');
    const a = el('a', f.name);
    a.href = f.url;
    li.append(a, el('span', f.os), el('span', sizeText(f.size)));
    list.append(li);
  }
  box.replaceChildren(head, meta, list);
}
