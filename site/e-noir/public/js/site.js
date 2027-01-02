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

// The socket's face shows the programs of the category you point at.
document.documentElement.classList.add('js');
const face = document.getElementById('face');
const catLinks = [...document.querySelectorAll('.cats a')];
const socks = [...document.querySelectorAll('svg.sock')].map((svg) => ({
  wires: [...svg.querySelectorAll('.wires path')], pins: [...svg.querySelectorAll('.pin')],
}));
let shown = -1, swap = 0;
const fill = (i) => {
  const group = document.querySelector(catLinks[i].getAttribute('href'));
  const files = [...group.querySelectorAll('.file')];
  face.textContent = '';
  face.classList.toggle('many', files.length > 2);
  const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text) e.textContent = text; return e; };
  face.append(el('p', 'fc', catLinks[i].querySelector('.cn').textContent));
  if (!files.length) face.append(el('p', 'fn', 'Nothing released yet.'));
  for (const f of files) {
    const a = el('a'); const page = f.querySelector('h4 a'); a.href = page ? page.getAttribute('href') : '#' + f.id;
    a.append(el('b', '', f.querySelector('h4').textContent));
    const line = el('span');
    line.append(el('em', '', f.querySelector('.what').textContent), el('i', '', f.querySelector('.price').textContent.replace(/, or .*/, ' / Pro')));
    line.firstChild.style.fontStyle = 'normal';
    a.append(line); face.append(a);
  }
};
const choose = (i) => {
  if (i === shown) return;
  shown = i;
  catLinks.forEach((a, k) => a.classList.toggle('on', k === i));
  for (const s of socks) {
    s.wires.forEach((w, k) => w.classList.toggle('on', k === i));
    s.pins.forEach((p, k) => p.classList.toggle('on', k === i));
  }
  clearTimeout(swap); face.classList.add('out');
  swap = setTimeout(() => { fill(i); face.classList.remove('out'); }, 160);
};
// With a mouse, pointing chooses and a click goes to the index. On a touch screen a tap chooses,
// and the program names in the socket are the way on.
const touch = matchMedia('(hover: none)');
catLinks.forEach((a, i) => {
  a.addEventListener('pointerenter', () => choose(i));
  a.addEventListener('focus', () => choose(i));
  a.addEventListener('click', (e) => { if (touch.matches) { e.preventDefault(); choose(i); } });
});
if (catLinks.length) { fill(0); shown = -1; choose(0); }
