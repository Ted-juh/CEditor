// The home page's monitor: example messages first, the visitor's own device after "Connect".
import { createMidiMonitor } from './midi-monitor.js';
import { FORUM_URL } from './releases.js';

document.querySelectorAll('a[data-forum]').forEach((a) => { a.href = FORUM_URL; });

const rows = document.getElementById('monitor-rows');
const stateEl = document.getElementById('monitor-state');
const connectBtn = document.getElementById('monitor-connect');
const pauseBtn = document.getElementById('monitor-pause');
const still = matchMedia('(prefers-reduced-motion: reduce)').matches;

const maxRows = () => (innerWidth < 640 ? 6 : innerHeight >= 1000 ? 11 : 9);
const cell = (cls, text) => { const td = document.createElement('td'); td.className = cls; td.textContent = text; return td; };
const trim = () => { while (rows.children.length > maxRows()) rows.firstElementChild.remove(); };
const note = (text) => {
  rows.replaceChildren();
  const tr = document.createElement('tr'); const td = cell('c-empty', text); td.colSpan = 6; tr.append(td); rows.append(tr);
};

// Example rows continue from the rows already in the HTML, so their times stay in order.
const toMs = (t) => { const [m, r] = t.split(':'); return m * 60000 + Math.round(parseFloat(r) * 1000); };
const toTime = (ms) => { const p = (n, w) => String(n).padStart(w, '0'); return `${p(Math.floor(ms / 60000), 2)}:${p(Math.floor(ms / 1000) % 60, 2)}.${p(ms % 1000, 3)}`; };
const lastStatic = rows.lastElementChild ? toMs(rows.lastElementChild.firstElementChild.textContent) : 0;

const STATE = {
  demo: 'Example messages, no device connected',
  idle: 'Examples paused, no device connected',
  asking: 'Waiting for the browser to allow MIDI',
  listening: 'Listening to your device',
  'no-devices': 'No MIDI device found',
  denied: 'The browser did not allow MIDI',
  unsupported: 'This browser has no Web MIDI',
};
const HINT = {
  listening: 'Play a note or turn a knob.',
  'no-devices': 'Plug in a MIDI device. It shows up here without a reload.',
  denied: 'Allow MIDI for this page in the browser, then connect again.',
  unsupported: 'Web MIDI works in Chrome, Edge and Firefox.',
};

let live = false, running = false, hover = false;
const monitor = createMidiMonitor({
  onMessage(msg) {
    if (msg.example && (live || hover)) return;
    if (!msg.example && rows.querySelector('.c-empty')) rows.replaceChildren();
    const tr = document.createElement('tr');
    tr.append(cell('c-time measured', msg.example ? toTime(toMs(msg.time) + lastStatic) : msg.time), cell('c-port measured', msg.port), cell('c-ch measured', msg.channel ?? ''),
      cell('c-type', msg.type), cell('c-detail measured', msg.detail), cell('c-hex measured', msg.hex));
    rows.append(tr); trim();
  },
  onState(state) {
    stateEl.textContent = STATE[state] || state;
    if (HINT[state]) { live = true; pauseBtn.hidden = true; note(HINT[state]); }
    connectBtn.removeAttribute('aria-busy');
    if (state === 'asking') connectBtn.setAttribute('aria-busy', 'true');
  },
});

const play = (on) => {
  running = on;
  if (on) monitor.demo(); else monitor.stop();
  pauseBtn.textContent = on ? 'Pause examples' : 'Play examples';
};
pauseBtn.addEventListener('click', () => play(!running));
connectBtn.addEventListener('click', () => { running = false; monitor.connect(); });
rows.addEventListener('pointerenter', () => { hover = true; });
rows.addEventListener('pointerleave', () => { hover = false; });

trim();
play(!still);
