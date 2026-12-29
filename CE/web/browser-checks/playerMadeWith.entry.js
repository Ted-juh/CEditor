/**
 * A panel exported from CONspire's Free edition says "Made with CONspire" each time it opens; a Pro
 * export says nothing (Player.svelte, exportEdition). The bridge is faked only as far as the Player
 * uses it, as in playerInbound.entry.js.
 */
import { mount } from 'svelte';
import Player from '../src/Player.svelte';
import { createPanel } from '../src/CE_Application/stores/panelModel.js';

const listeners = new Map();
let nextToken = 1;
window.__conspire__ = {
  backend: {
    emitEvent() {},
    addEventListener(name, fn) {
      if (!listeners.has(name)) listeners.set(name, new Map());
      const token = nextToken++;
      listeners.get(name).set(token, fn);
      return token;
    },
    removeEventListener(token) {
      for (const map of listeners.values()) map.delete(token);
    },
  },
};
const fire = (name, payload) => {
  for (const fn of [...(listeners.get(name)?.values() ?? [])]) fn(payload);
};

window.__player = {
  // The export stamp CONspire writes (src/Licence.h): { edition, order }, or none at all.
  load(stamp) {
    const panel = { ...createPanel(), panelGuid: 'made-with', name: 'made with', width: 400, height: 200, controls: [] };
    if (stamp) panel.exportEdition = stamp;
    fire('loadPanel', { panel });
  },
};

mount(Player, { target: document.getElementById('host') });
