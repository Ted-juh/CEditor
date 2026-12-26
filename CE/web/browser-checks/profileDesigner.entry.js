/**
 * The Device Profile Designer opened on the profile the page's query names (`?profile=<engine id>`),
 * in a real browser. Without the engine, the page stands in for it: it reads the profile's file and
 * hands its source over as the engine would (profileSources), and the Designer converts it into the
 * profile's DPD model. A hand-made DPD profile opens from the bundled library as it always has.
 */
import { mount } from 'svelte';
import DeviceProfileDesignerV2 from '../src/CE_Application/editor/DeviceProfileDesignerV2.svelte';
import { latestMidiInputMessage, profileSources } from '../src/CE_Application/stores/deviceProfiles.js';
import * as historyService from '../src/CE_Application/stores/history.js';

// Edit > Undo, as the app's menu and Ctrl+Z call it.
window.__undo = () => historyService.undo();

// What a synth on the device's MIDI input sends, as the engine hands it over (midiInputMessage).
window.__synthSends = (hex) => latestMidiInputMessage.set({ ok: true, deviceRole: 'mainSynth', messageType: 'cc', hex, timestampSeconds: performance.now() / 1000 });

const query = new URLSearchParams(location.search);
const profileId = query.get('profile') ?? '';

// `&synth=1`: a synth on the device role's port, standing in for the app's MIDI out. What the
// Designer sends is kept in __sentToSynth, and each message is answered with what the check has put
// in __answerBook under its hex, a moment later, as SysEx from the synth's input. A check that needs
// a synth with memory (one that takes a change) puts a function in __synth: given what was sent, it
// returns the replies, and the answer book is not read.
let midiOut = null;
if (query.get('synth') === '1') {
  window.__sentToSynth = [];
  window.__answerBook = {};
  midiOut = (payload) => {
    window.__sentToSynth.push(payload.message);
    const replies = (window.__synth ? window.__synth(payload.message) : window.__answerBook[payload.message]) ?? [];
    setTimeout(() => {
      for (const hex of replies) {
        latestMidiInputMessage.set({ ok: true, deviceRole: payload.deviceRole, messageType: 'sysex', hex, timestampSeconds: performance.now() / 1000 });
      }
    }, 30);
  };
}
mount(DeviceProfileDesignerV2, { target: document.getElementById('host'), props: { profileId, midiOut, host: { history: historyService } } });
fetch(`./profiles/${profileId}.ceditor-device.json`)
  .then((response) => (response.ok ? response.text() : null))
  .then((source) => {
    if (source) profileSources.update((sources) => ({ ...sources, [profileId]: { profileId, source } }));
  })
  .finally(() => { window.__designerMounted = true; });
