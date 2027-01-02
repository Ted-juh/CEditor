import { loadReleases, sizeText } from './releases.js';

// Fills each program's block from the downloads repository's releases. With no release, or no
// answer from GitHub, the block keeps its "Not released yet" and the page says why.
const state = document.getElementById('dlstate');
const { programs, error } = await loadReleases();
let found = 0;
for (const block of document.querySelectorAll('[data-program]')) {
  const p = programs[block.dataset.program];
  if (!p) continue;
  found += 1;
  const ver = block.querySelector('[data-version]');
  ver.textContent = `Version ${p.version}, ${p.date}. `;
  const notes = document.createElement('a'); notes.href = p.notesUrl; notes.textContent = 'Release notes';
  ver.append(notes);
  const list = block.querySelector('[data-files]');
  for (const f of p.files) {
    const li = document.createElement('li');
    const a = document.createElement('a'); a.className = 'btn small'; a.href = f.url; a.textContent = `Download for ${f.os}`;
    const meta = document.createElement('span'); meta.textContent = `${f.name}, ${sizeText(f.size)}`;
    li.append(a, meta); list.append(li);
  }
  block.classList.add('has');
}
state.textContent = found ? '' : error
  ? 'The downloads could not be read from GitHub just now. Try again in a minute.'
  : 'Nothing is released yet. The downloads appear here when they are.';
state.hidden = !state.textContent;
