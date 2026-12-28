import '../src/assets/fonts/panelFonts.css';
import { mount } from 'svelte';
import { get } from 'svelte/store';
import GaiaPagesHarness from './GaiaPagesHarness.svelte';
import GaiaEnvelopeDesignHarness from './GaiaEnvelopeDesignHarness.svelte';
import { updateControlProperty } from '../src/CE_Application/stores/controls.js';
import { deserializePanel } from '../src/CE_Application/stores/panelModel.js';
import { panels, addPanel, setActivePanel } from '../src/CE_Application/stores/panels.js';
import { flatControls } from '../src/CE_Application/utils/containment.js';
import { tabGeometry, tabRect, tabPages } from '../src/CE_Application/utils/tabContainerLayout.js';
import { panelPreviewSessions, createInteractionPreviewSession, setPreviewModeEnabled, updatePanelPreviewSession } from '../src/CE_Application/stores/interactionPreview.js';
import * as runtime from '../src/CE_Application/scripting/panelRuntime.js';
import { deviceRoleMappings, profileSources } from '../src/CE_Application/stores/deviceProfileStores.js';
import profile from '../../profiles/test/roland-gaia-sh01.mo-device.json';
import { syncDeviceParameterToPanelPreview } from '../src/CE_Application/utils/deviceBindingSync.js';
import { deviceParameterValues } from '../src/CE_Application/stores/deviceParameterValues.js';
import { initDeviceProfileBridge, mapDeviceRole } from '../src/CE_Application/stores/deviceProfileSession.js';
import { gaiaExpectedArpValues } from '../src/CE_Application/utils/gaiaSyncStatus.js';
import { sceneryMarkupStats } from '../src/CE_Application/utils/sceneryMarkupCache.js';
window.__conspire__ = undefined;
// Checks written against the drawn boxes, by the name of the section each became.
const SECTION_NAMES = {
  'box_ARPEGGIO': 'arp_arpeggio',
  'box_ARPEGGIO PATTERN': 'arp_arpeggio_pattern',
  'box_D BEAM': 'system_d_beam',
  'box_DISTORTION': 'effects_distortion',
  'box_EFFECTS / OUTPUT': 'effects_output',
};
window.__gaia = {
  preparationStats: sceneryMarkupStats,
  preview: setPreviewModeEnabled,
  mountEnvelopeDesignCheck() { mount(GaiaEnvelopeDesignHarness,{target:document.getElementById('host'),props:{panelId:window.__gaia.panel.id}}); },
  editModelChannel(name,value) { updateControlProperty(window.__gaia.id(name),'ValueChannels.value.currentValue',value); },
  async load(url, { fullApp = false, monitor = false, preview = true, approve = true } = {}) {
    const panel=deserializePanel(await (await fetch(url)).text(),'gaia.conspire','gaia');
    panels.set([]); addPanel(panel); setActivePanel(panel.id);
    const controls=flatControls(panel.controls);
    if (!fullApp) panelPreviewSessions.set(Object.fromEntries(controls.map(c=>[c._children.Core.id,createInteractionPreviewSession(c)])));
    document.body.style.background='#'+panel.bgColour.slice(2);
    if (fullApp) {
      const { default: App } = await import('../src/App.svelte');
      mount(App, { target: document.getElementById('host') });
      const { displayTabRequest } = await import('../src/CE_Application/stores/displayTab.js');
      const { showDisplayPanel } = await import('../src/CE_Application/stores/panelVisibility.js');
      showDisplayPanel.set(true);
      displayTabRequest.set({ tab: 'midi' });
    } else {
      mount(GaiaPagesHarness,{ target:document.getElementById('host'), props:{panelId:panel.id} });
      if (monitor) {
        const { default: MidiMonitor } = await import('../src/CE_Application/components/MidiMonitorTab.svelte');
        const target = document.createElement('div');
        target.style.cssText = 'position:fixed;bottom:0;left:0;right:0;height:300px';
        document.body.append(target);
        mount(MidiMonitor, { target });
      }
    }
    deviceRoleMappings.set({ 'Roland GAIA SH-01': { profileId: profile.id } });
    profileSources.set({ [profile.id]: { source: JSON.stringify(profile) } });
    runtime.initPanelRuntime();
    // A panel's scripts run once its author has approved them (the security pass: the editor never
    // infers trust from the document). The editor asks; the harness answers yes, as an author
    // opening their own panel does. Without it no panel script ran here at all, and every check
    // that reads a script's work (bank names, arpeggio captions, the names scan) failed as if the
    // scripts were broken. `approve: false` keeps the blocked panel reachable.
    if (approve) runtime.approveCurrentPanelScripts();
    // Exercise ordinary editor preview, not the script-editor override or a manual Run.
    setPreviewModeEnabled(preview);
    window.__gaia.panel=panel;
    window.__gaia.controls=controls;
    return {width:panel.width,height:panel.height};
  },
  // Names lost their dots (utils/controlNames.js: a dot becomes an underscore), and the checks are
  // written with the parameter ids they were named after. Either spelling finds the control.
  // The drawn section boxes became real sections (section-tree.mjs), named after their title.
  id(name) {
    const find = n => window.__gaia.controls.find(c=>c._children.Core.name===n)?._children.Core.id;
    const n = SECTION_NAMES[name] ?? name;
    return find(n) ?? find(String(n).replace(/\./g, '_'));
  },
  // Where a Tab Container draws its tab `index`, as the centre point relative to the control, from
  // the same geometry the renderer uses — page buttons, a narrowed strip or a tab row with actions
  // beside it all land on the right spot.
  tabCenter(name, index) {
    const c = window.__gaia.controls.find(x => x._children.Core.id === window.__gaia.id(name));
    const t = c._children.Transform;
    const r = tabRect(tabGeometry(t.width, t.height, c), index, tabPages(c).length);
    return { x: r.x + r.w / 2, y: r.y + r.h / 2 };
  },
  session(name) { return get(panelPreviewSessions)[window.__gaia.id(name)]; },
  // Map a device role as Settings → MIDI does. Here rather than by importing the session store from
  // the page: once the panel's scripts start, the sandbox's lockdown refuses import() in evaluated code.
  mapRole(role, profileId, options) { return mapDeviceRole(role, profileId, options); },
  receive(bytes) { runtime.deliverSysexForTesting({ hex: bytes.map(b=>b.toString(16).padStart(2,'0')).join(' ') }); },
  actions() { return runtime.registeredActions(); },
  endStep(value) { syncDeviceParameterToPanelPreview('Roland GAIA SH-01', 'arp.endStep', value); },
  parameterValues() { return get(deviceParameterValues); },
  installFeedbackTestBackend() {
    const listeners = new Map(), sent = [];
    // Isolated browser fixture only. Nothing here connects to physical MIDI.
    window.__conspire__ = { backend: {
      addEventListener(name, fn) { const list = listeners.get(name) ?? []; list.push(fn); listeners.set(name, list); return { name, fn }; },
      removeEventListener(token) { listeners.set(token.name, (listeners.get(token.name) ?? []).filter(fn => fn !== token.fn)); },
      emitEvent(name, payload) { sent.push({ name, payload }); window.__gaia.onFeedbackSend?.(name, payload); },
    } };
    window.__gaia.feedbackEvent = (name, payload) => { for (const fn of listeners.get(name) ?? []) fn(payload); };
    window.__gaia.feedbackSent = () => sent;
  },
  feedbackConnect() {
    initDeviceProfileBridge();
    const output = { type: 'midiOutput', id: 'TEST-GAIA-OUT', name: 'Simulated GAIA output' };
    const input = { type: 'midiInput', id: 'TEST-GAIA-IN', name: 'Simulated GAIA input' };
    window.__gaia.feedbackPorts = { output, input };
    window.__gaia.feedbackEvent('midiDestinationsListed', { destinations: [output] });
    window.__gaia.feedbackEvent('midiInputsListed', { inputs: [input] });
    window.__gaia.feedbackEvent('deviceTransportCapabilities', { canSendSysex: true, canReceiveSysex: true });
    deviceRoleMappings.update(m => ({ ...m, 'Roland GAIA SH-01': { ...m['Roland GAIA SH-01'], midiDestination: output, midiInput: input } }));
  },
  expectedArp() {
    const grid = window.__gaia.controls.find(c => c._children.Core.name === 'arp_pattern_grid');
    return gaiaExpectedArpValues(grid, window.__gaia.session('arp_pattern_grid').customValues).expected;
  },
};
