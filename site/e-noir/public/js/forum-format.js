// The row of formatting buttons above a text box. Each one types the signs the forum reads:
// **bold**, *italic*, `code`, > quote, - list, 1. list, [words](link), ``` code block ```.
// Preview shows the text as the forum will show it: the server makes it, with the code that makes
// the post itself. Without this script there are no buttons, and the signs can still be typed by hand.
const BUTTONS = [
  ['B', 'Bold (Ctrl+B)', 'bold'], ['I', 'Italic (Ctrl+I)', 'italic'], ['Link', 'Link', 'link'], ['Quote', 'Quote', 'quote'],
  ['List', 'List', 'list'], ['1. List', 'Numbered list', 'numbers'], ['Code', 'Code in a line', 'code'], ['Code block', 'Code block', 'block'],
];

/** Put signs around the selection; with nothing selected, around a word to type over. */
function wrap(box, before, after, word) {
  const { selectionStart: a, selectionEnd: b, value } = box;
  const inner = value.slice(a, b) || word;
  box.setRangeText(before + inner + after, a, b, 'end');
  box.setSelectionRange(a + before.length, a + before.length + inner.length);
}

/** Start every selected line with a sign, as a block of its own between blank lines. */
function lines(box, sign) {
  const { value } = box;
  const a = value.lastIndexOf('\n', box.selectionStart - 1) + 1;
  const end = value.indexOf('\n', box.selectionEnd);
  const b = end < 0 ? value.length : end;
  const rows = (value.slice(a, b) || 'text').split('\n').filter((row) => row.trim());
  const text = rows.map((row, i) => (typeof sign === 'function' ? sign(i) : sign) + row).join('\n');
  const above = a > 0 && value.slice(0, a).trim() && !value.slice(0, a).endsWith('\n\n') ? '\n' : '';
  const below = value.slice(b).trim() && !value.slice(b).startsWith('\n\n') ? '\n' : '';
  box.setRangeText(above + text + below, a, b, 'end');
  box.setSelectionRange(a + above.length, a + above.length + text.length);
}

const ACTIONS = {
  bold: (box) => wrap(box, '**', '**', 'bold'),
  italic: (box) => wrap(box, '*', '*', 'italic'),
  code: (box) => wrap(box, '`', '`', 'code'),
  quote: (box) => lines(box, '> '),
  list: (box) => lines(box, '- '),
  numbers: (box) => lines(box, (i) => `${i + 1}. `),
  block: (box) => wrap(box, '```\n', '\n```', 'code'),
  link(box) {
    const { selectionStart: a, selectionEnd: b, value } = box;
    const words = value.slice(a, b) || 'words';
    box.setRangeText(`[${words}](https://)`, a, b, 'end');
    // The address is selected, ready to be typed or pasted over.
    box.setSelectionRange(a + words.length + 3, a + words.length + 11);
  },
};

for (const box of document.querySelectorAll('textarea[data-markup]')) {
  const bar = document.createElement('div');
  bar.className = 'fbuttons';
  bar.setAttribute('role', 'toolbar');
  bar.setAttribute('aria-label', 'Formatting');
  const act = (kind) => { box.focus(); ACTIONS[kind](box); box.dispatchEvent(new Event('input', { bubbles: true })); };
  for (const [text, title, kind] of BUTTONS) {
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = text;
    button.title = title;
    button.dataset.kind = kind;
    // Keep the selection in the text box when a button is pressed with the mouse.
    button.addEventListener('mousedown', (e) => e.preventDefault());
    button.addEventListener('click', () => act(kind));
    bar.append(button);
  }
  // Preview: the text box gives way to the post as it will look, until Write is pressed.
  const view = document.createElement('div');
  view.className = 'fpreview pbody';
  view.hidden = true;
  const toggle = document.createElement('button');
  toggle.type = 'button';
  toggle.className = 'preview';
  toggle.textContent = 'Preview';
  toggle.addEventListener('click', async () => {
    if (!view.hidden) {
      view.hidden = true; box.hidden = false; toggle.textContent = 'Preview';
      for (const b of bar.querySelectorAll('button[data-kind]')) b.disabled = false;
      box.focus();
      return;
    }
    view.style.minHeight = `${box.offsetHeight}px`;
    view.textContent = 'One moment.';
    box.hidden = true; view.hidden = false; toggle.textContent = 'Write';
    for (const b of bar.querySelectorAll('button[data-kind]')) b.disabled = true;
    try {
      const sent = new FormData();
      sent.set('body', box.value);
      const answer = await fetch('/forum/preview', { method: 'POST', body: sent });
      if (!answer.ok) throw new Error(String(answer.status));
      // What comes back is made by the forum: the text escaped, and only the forum's own tags.
      view.innerHTML = await answer.text() || '<p class="gone">Nothing to preview yet.</p>';
      const files = [...(box.form.querySelector('input[name=pictures]')?.files || [])];
      if (files.length) {
        const row = document.createElement('div');
        row.className = 'pics';
        for (const file of files) { const img = document.createElement('img'); img.src = URL.createObjectURL(file); img.alt = ''; const frame = document.createElement('a'); frame.append(img); row.append(frame); }
        view.append(row);
      }
    } catch {
      view.textContent = 'The preview could not be made. Your text is still here: press Write.';
    }
  });
  bar.append(toggle);
  box.before(bar);
  box.after(view);
  box.addEventListener('keydown', (e) => {
    if (!(e.ctrlKey || e.metaKey) || e.altKey || e.shiftKey) return;
    const kind = { b: 'bold', i: 'italic' }[e.key.toLowerCase()];
    if (kind) { e.preventDefault(); act(kind); }
  });
}
