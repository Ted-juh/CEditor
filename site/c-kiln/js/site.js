// Home page: the MIDI monitor in the hero, the pinned pictures of the crew, and the slider.
import './chrome.js';
import { createMidiMonitor } from './midi-monitor.js';

// 1. The monitor
const box = document.querySelector('[data-monitor]');
if (box) {
  const rows = box.querySelector('[data-monitor-rows]');
  const state = box.querySelector('[data-monitor-state]');
  const connect = box.querySelector('[data-monitor-connect]');
  const pause = box.querySelector('[data-monitor-pause]');
  const MAX = rows.children.length;
  const still = matchMedia('(prefers-reduced-motion: reduce)').matches;
  let live = false, playing = false, hover = false, focus = false, held = still;

  // Example rows carry on from the times already in the page, 0.9 s apart.
  let exampleMs = 6300;
  const exampleTime = () => {
    exampleMs += 900;
    const p = (n, w) => String(n).padStart(w, '0');
    return `${p(Math.floor(exampleMs / 60000), 2)}:${p(Math.floor(exampleMs / 1000) % 60, 2)}.${p(exampleMs % 1000, 3)}`;
  };
  const cell = (cls, text) => { const td = document.createElement('td'); td.className = cls; td.textContent = text; return td; };
  const TEXT = {
    asking: 'Asking the browser for MIDI access.',
    listening: 'Listening. Play a key or turn a knob.',
    'no-devices': 'No MIDI device found. Plug one in and it shows up here.',
    denied: 'The browser did not allow MIDI access.',
    unsupported: 'This browser has no Web MIDI. Try Chrome, Edge or Firefox.',
    demo: 'Example messages. No device connected.',
    idle: 'Example messages, paused. No device connected.',
  };

  const mon = createMidiMonitor({
    onMessage(msg) {
      if (!msg.example && !live) { live = true; rows.replaceChildren(); }   // real messages replace the examples
      const tr = document.createElement('tr');
      tr.append(cell('c-time', msg.example ? exampleTime() : msg.time), cell('c-from', msg.example ? 'Example' : msg.port),
        cell('c-ch', msg.channel ?? ''), cell('c-msg', [msg.type, msg.detail].filter(Boolean).join(' ')), cell('c-hex', msg.hex));
      rows.prepend(tr);
      while (rows.children.length > MAX) rows.lastElementChild.remove();
    },
    onState(s) {
      state.textContent = TEXT[s] || '';
      if (s === 'listening' || s === 'no-devices') {
        connect.hidden = s === 'listening';
        pause.hidden = true;
        if (!live) rows.replaceChildren();
      }
    },
  });

  const sync = () => {
    if (pause.hidden) return;
    const run = !held && !hover && !focus;
    if (run && !playing) { playing = true; mon.demo(1500); }
    if (!run && playing) { playing = false; mon.stop(); }
    pause.textContent = held ? 'Play examples' : 'Pause examples';
  };
  pause.addEventListener('click', () => { held = !held; sync(); });
  connect.addEventListener('click', () => { playing = false; mon.connect(); });
  box.addEventListener('pointerenter', () => { hover = true; sync(); });
  box.addEventListener('pointerleave', () => { hover = false; sync(); });
  box.addEventListener('focusin', () => { focus = true; sync(); });
  box.addEventListener('focusout', () => { focus = false; sync(); });
  sync();
}

// 2. The crew: on a wide screen the pictures move to one place that stays while the text scrolls
const crew = document.querySelector('[data-crew]');
if (crew) {
  const stage = crew.querySelector('[data-crew-stage]');
  const members = [...crew.querySelectorAll('.member')];
  const proofs = members.map((m) => m.querySelector('.proof'));
  const wide = matchMedia('screen and (min-width: 60rem)');   // on paper every picture stays beside its text
  const show = (i) => proofs.forEach((p, n) => p.classList.toggle('is-on', n === i));
  const io = new IntersectionObserver((entries) => {
    entries.forEach((e) => { if (e.isIntersecting) show(members.indexOf(e.target)); });
  }, { rootMargin: '-45% 0px -45% 0px' });
  const place = () => {
    crew.classList.toggle('is-pinned', wide.matches);
    proofs.forEach((p, i) => (wide.matches ? stage : members[i]).append(p));
    members.forEach((m) => (wide.matches ? io.observe(m) : io.unobserve(m)));
    if (wide.matches && !proofs.some((p) => p.classList.contains('is-on'))) show(0);
  };
  wide.addEventListener('change', place);
  place();
}

// 3. Before and after: the slider writes the value and the Roland checksum into the message
const range = document.querySelector('[data-ba-range]');
if (range) {
  const out = document.querySelector('[data-ba-value]');
  const bytes = document.querySelector('[data-ba-hex] b');
  const hex = (n) => n.toString(16).toUpperCase().padStart(2, '0');
  const write = () => {
    const v = Number(range.value);
    const sum = 0x10 + 0x00 + 0x01 + 0x0c + v;               // address and value
    out.textContent = v;
    bytes.textContent = `${hex(v)} ${hex((128 - (sum % 128)) % 128)}`;
  };
  range.addEventListener('input', write);
  write();
}
