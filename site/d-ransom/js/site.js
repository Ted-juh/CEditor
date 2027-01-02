import { createMidiMonitor } from './midi-monitor.js';
document.documentElement.classList.add('js');

// Cut-out letters. The heading stays plain text for screen readers.
document.querySelectorAll('[data-ransom]').forEach((h) => {
  const text = h.textContent.trim();
  h.setAttribute('aria-label', text);
  h.textContent = '';
  let n = 0;
  for (const word of text.split(' ')) {
    const w = document.createElement('span'); w.className = 'w'; w.setAttribute('aria-hidden', 'true');
    for (const ch of word) {
      const l = document.createElement('span');
      const k = (ch.charCodeAt(0) * 7 + n * 13 + word.length * 3) % 8;
      l.className = `l s${k} r${(n * 3 + ch.charCodeAt(0)) % 5}`;
      l.textContent = ch; w.append(l); n++;
    }
    h.append(w);
  }
});

// The drawers of the cabinet.
const tabs = [...document.querySelectorAll('.tab')];
const show = (id) => {
  tabs.forEach((t) => t.setAttribute('aria-selected', String(t.dataset.for === id)));
  document.querySelectorAll('.drawer').forEach((d) => d.classList.toggle('on', d.id === id));
};
tabs.forEach((t) => t.addEventListener('click', () => show(t.dataset.for)));
show('stake');

// Proof of life: the MIDI monitor.
const rows = document.getElementById('rows'), state = document.getElementById('mstate');
const pause = document.getElementById('pause');
const TEXT = {
  demo: 'Example messages. Connect a MIDI device to see your own.',
  asking: 'Your browser is asking for permission.',
  listening: 'Listening. Play a key or turn a knob.',
  'no-devices': 'No MIDI device found. Plug one in.',
  denied: 'The browser did not allow MIDI.',
  unsupported: 'This browser has no MIDI. Try Chrome, Edge or Firefox.',
  idle: 'Paused.',
};
let running = true;
const mon = createMidiMonitor({
  onState: (s) => { state.textContent = TEXT[s] || ''; },
  onMessage: (m) => {
    const li = document.createElement('li');
    const what = m.type === 'Control change' ? m.detail : [m.type, m.detail.replace('velocity', 'vel')].filter(Boolean).join(' ');
    for (const [c, v] of [['t', m.time], ['m', (m.channel ? `ch ${m.channel} ` : '') + what], ['h', m.hex.length > 14 ? m.hex.slice(0, 14) + '…' : m.hex]]) {
      const s = document.createElement('span'); s.className = c; s.textContent = v; li.append(s);
    }
    rows.prepend(li);
    while (rows.children.length > 6) rows.lastChild.remove();
  },
});
document.getElementById('connect').addEventListener('click', () => mon.connect());
pause.addEventListener('click', () => {
  running = !running; pause.textContent = running ? 'Pause' : 'Resume';
  running ? mon.demo() : mon.stop();
});
if (!matchMedia('(prefers-reduced-motion: reduce)').matches) mon.demo(); else { running = false; pause.textContent = 'Show examples'; }
