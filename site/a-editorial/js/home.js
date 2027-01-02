// The monitor on the home page: lists what a connected MIDI device sends.
import { createMidiMonitor } from './midi-monitor.js';

const body = document.querySelector('#monitor tbody');
const caption = document.querySelector('#monitor caption');
const status = document.querySelector('#monitor-status');
const connect = document.querySelector('#connect');
const toggle = document.querySelector('#examples');
const ROWS = body.rows.length;

const TEXT = {
  idle: 'Examples paused.',
  demo: 'These are example messages. Connect a device to see your own.',
  asking: 'Your browser is asking if this page may use MIDI.',
  listening: 'Listening. Play a key or turn a knob.',
  'no-devices': 'No MIDI device found. Plug one in and this page will see it.',
  denied: 'The browser did not allow MIDI. Allow it in the site settings and try again.',
  unsupported: 'This browser has no Web MIDI. Try Chrome, Edge or Firefox.',
};

let live = false;
const addRow = (msg) => {
  if (!msg.example && !live) {            // first real message: the examples go
    live = true;
    body.replaceChildren();
    caption.textContent = 'From your device';
  }
  const tr = body.insertRow(0);
  for (const v of [msg.time, msg.channel ?? '', msg.type, msg.detail, msg.hex]) tr.insertCell().textContent = v;
  while (body.rows.length > ROWS) body.deleteRow(-1);
};

const mon = createMidiMonitor({
  onMessage: addRow,
  onState(state) {
    status.textContent = TEXT[state] || '';
    connect.setAttribute('aria-busy', state === 'asking');
    toggle.textContent = state === 'demo' ? 'Pause examples' : 'Play examples';
    toggle.hidden = state === 'listening' || state === 'asking';
    toggle.dataset.on = state === 'demo';
  },
});

connect.addEventListener('click', () => mon.connect());
toggle.addEventListener('click', () => (toggle.dataset.on === 'true' ? mon.stop() : mon.demo()));
toggle.hidden = false;
if (!matchMedia('(prefers-reduced-motion: reduce)').matches) mon.demo(1400);
