import { createMidiMonitor } from './midi-monitor.js';

const rows = document.getElementById('rows'), state = document.getElementById('mstate');
const pause = document.getElementById('pause');
const TEXT = {
  demo: 'Example messages',
  asking: 'Your browser is asking for permission',
  listening: 'Listening. Play a key or turn a knob.',
  'no-devices': 'No MIDI device found',
  denied: 'The browser did not allow MIDI',
  unsupported: 'This browser has no MIDI. Try Chrome, Edge or Firefox.',
  idle: 'Paused',
};
let running = true;
const mon = createMidiMonitor({
  onState: (s) => { state.textContent = TEXT[s] || ''; },
  onMessage: (m) => {
    const li = document.createElement('li');
    const what = m.type === 'Control change' ? m.detail : [m.type, m.detail].filter(Boolean).join(' ');
    const cells = [['t', m.time], ['c', m.channel ? `ch ${m.channel}` : ''], ['m', what], ['h', m.hex.length > 17 ? m.hex.slice(0, 17) + '…' : m.hex]];
    for (const [c, v] of cells) { const s = document.createElement('span'); s.className = c; s.textContent = v; li.append(s); }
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

// The place behind the first screen changes: a bridge, a bank, a harbour, a petrol station.
const scenes = [...document.querySelectorAll('.scene .sc')];
if (scenes.length > 1 && !matchMedia('(prefers-reduced-motion: reduce)').matches) {
  let at = 0;
  setInterval(() => {
    scenes[at].classList.remove('on');
    at = (at + 1) % scenes.length;
    scenes[at].classList.add('on');
  }, 12000);
}
