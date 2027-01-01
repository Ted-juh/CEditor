<script>
  /**
   * The CTRL49's screen, in the app.
   *
   * Runs the display page the app uploads to the keyboard (tools/ctrl49/Hostage_MultiKnob.lua —
   * the same file, bundled, not a copy) on the bytes the broker built for the keyboard, so what
   * is drawn here is what the device draws. It works with no keyboard at all: the broker still
   * pages and paints, and the controls here press the keyboard's own buttons through it — Page
   * Left/Right, the eight encoders (drag or scroll on a knob, or the steppers), the encoder
   * switches (click a knob) and the pads. The keyboard, when there is one, follows along.
   *
   * Seven more pages can follow the performance page once asked for here — CUE (the setlist read
   * mid-show), LIVE (the keys as played and the focused part's arp lane), LAYERS (every part's zone over the keys), METERS (every part's level and fader),
   * SOUNDCHECK (the set, checked), DISCOVER
   * (what you own and have never opened, nearest to what you load) and CHANGES (the focused
   * part's sound against its saves) — each drawn by one call (set_cue, set_live, set_layers, set_meters,
   * set_check, set_discover, set_changes) where a knob page takes two. Their encoders are labelled from the
   * same bytes.
   *
   * The page and its images are loaded on demand, so a build that cannot reach them (a test
   * harness serving only CE/web) loses this card and nothing else.
   */
  import { onDestroy } from 'svelte';
  import skinNames from '../../../../../tools/ctrl49/live_skin_names.json';
  import Pencil from 'lucide-svelte/icons/pencil';
  import Settings from 'lucide-svelte/icons/settings';
  import ChevronLeft from 'lucide-svelte/icons/chevron-left';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';
  import { ctrl49Screen, hostSurface, hostState, surfaceInput, setPartMixer, setBusLevel, setReturnLevel, setMonitorSend, setMasterLevel, setControlSlotValue, surfaceStatusText,
           showControlPage, addEnvelopePage, removeControlPage, renameControlPage, showSurfaceStagePage, layersOnSurface, soundcheckOnSurface, discoverOnSurface, cueOnSurface, changesOnSurface,
           metersOnSurface, liveOnSurface, setControlScreenSkin, setScreenLayout } from '../stores/instrumentHost.js';
  import { layoutFromAssignments } from '../screen/screenLayout.js';
  import { stageSlots } from '../screen/ctrl49StageSlots.js';
  import { createCtrl49Screen } from '../screen/ctrl49Runtime.js';
  import { readLayersPayload, readSoundcheckPayload, readDiscoverPayload, readCuePayload, readChangesPayload,
           channelPads, readChannelPayload, metersNudgeVolume, readMetersPayload, readLivePayload, readRackStateExtension, ARP_MODE_NAMES } from '../screen/ctrl49Payloads.js';

  import {groups,controllerPages} from '../screen/controllerPages.js';
  import DeskTalkbackButton from './DeskTalkbackButton.svelte';
  import ControllerPageManager from './ControllerPageManager.svelte';
  import { readEffectPads } from '../screen/ctrl49EffectPage.js';
  let {onManage = null} = $props();
  const navRows = $derived(controllerPages($hostState));
  const navGroup = $derived($ctrl49Screen.activeGroup ?? (kind==='chooser' ? $ctrl49Screen.chooserGroup : navRows.find(r=>r.id===(kind==='control'?$ctrl49Screen.pageId:kind))?.group ?? (kind==='help' || kind==='browse' ? 3 : 0)));
  const KIND = { chain:'Chain', practice:'Practice', chooser:'Page shortcuts', presets: 'Presets', rack: 'Rack', control: 'Controls', performance: 'Clips & Scenes', browse: 'Sound browser',
                 layers: 'Layers', soundcheck: 'Soundcheck', discover: 'Discover', cue: 'Cue', changes: 'Changes',
                 meters: 'Mixer', live: 'Live', eq: 'Master EQ', help: 'Help' };
  const stageFooter = { layers: true, changes: true, cue: true, soundcheck: true, discover: true };
  const DRAG_STEP = 4;                   // pixels of drag per encoder detent

  let canvas = $state();
  let runtime = $state(null);
  let failure = $state('');
  let hoverSlot = $state(-1);
  let editingSlot = $state(-1);

  $effect(() => {
    if (!canvas) return;
    let cancelled = false;
    let made = null;
    (async () => {
      const [lua, strip, logo, skins, neon] = await Promise.all([
        import('../../../../../tools/ctrl49/Hostage_MultiKnob.lua?raw'),
        import('../../../../../tools/ctrl49/knob_strip.png?url'),
        import('../../../../../tools/ctrl49/hostage_logo.png?url'),
        import('../../../../../tools/ctrl49/live_knobs.png?url'),
        import('../../../../../tools/ctrl49/live_neon.png?url'),
      ]);
      // The object ids the broker uploads them under before binding the page.
      return createCtrl49Screen(canvas, { lua: lua.default, assets: { 0x0200: strip.default, 0x0210: logo.default, 0x0220: skins.default,
          0x0240: neon.default },
                                          redrawOnAsk: true });
    })()
      .then((s) => { if (cancelled) s.dispose(); else { made = s; runtime = s; } })
      .catch((e) => { if (!cancelled) failure = `The screen could not be drawn: ${e?.message ?? e}`; });
    return () => { cancelled = true; made?.dispose(); runtime = null; };
  });

  onDestroy(() => runtime?.dispose());

  // The splash while the keyboard is starting up, as the keyboard itself shows it, and before the
  // broker has said anything at all.
  const stage = $derived($ctrl49Screen.call !== '');
  const splash = $derived(!$ctrl49Screen.received
                          || (stage ? $ctrl49Screen.payload.length === 0 : $ctrl49Screen.labels.length === 0)
                          || $hostSurface.state === 'connecting');

  $effect(() => {
    const screen = $ctrl49Screen;
    const showSplash = splash;
    if (!runtime) return;
    try {
      runtime.call('init', []);
      runtime.call('set_skin', [$hostState.surfacePages?.skin ?? 0]);
      if (showSplash) {
        runtime.call('set_mode', [0]);
      } else {
        runtime.call('set_mode', [1]);
        if (screen.call) {
          runtime.call(screen.call, screen.payload);
        } else {
          runtime.call('set_labels', screen.labels);
          runtime.call('set_values', screen.values);
        }
      }
      runtime.call('draw', []);
      failure = '';
    } catch (e) {
      failure = `The display page failed: ${e?.message ?? e}`;
    }
  });

  // What the encoders do on a stage page, read back out of the payload the page draws: the
  // focused part's zone on LAYERS, the song on SOUNDCHECK. An encoder the page does not use is
  // left blank, and its steppers off.
  // Stage functions also label the large controller drawing.
  // The eight labels and values, read back out of the same payloads the page draws:
  // set_labels [titleLen][title][8 x [len][label]], set_values [active][v0..v7], and on a
  // control page each value as the plug-in writes it after that.
  const slots = $derived.by(() => {
    if (stage) return stageSlots($ctrl49Screen);
    const { labels, values } = $ctrl49Screen;
    const written = readRackStateExtension(values)?.texts;
    const out = [];
    let at = 1 + (labels[0] ?? 0);
    for (let i = 0; i < 8; i++) {
      const length = labels[at] ?? 0;
      const label = String.fromCharCode(...labels.slice(at + 1, at + 1 + length));
      at += 1 + length;
      out.push({ label, value: values[1 + i] ?? 0, text: written?.[i] || String(values[1 + i] ?? 0), unused: false });
    }
    return out;
  });
  const activeSlot = $derived($ctrl49Screen.values[0] ?? 0);

  // Which knob is under the pointer, in the page's own 480x272 coordinates (knob_pos in the Lua:
  // four columns 118 px apart from x 31, two rows from y 32 and 150, each knob 64 px plus label).
  function slotAt(event) {
    const box = canvas.getBoundingClientRect();
    const x = ((event.clientX - box.left - canvas.clientLeft) * 480) / canvas.clientWidth;
    const y = ((event.clientY - box.top - canvas.clientTop) * 272) / canvas.clientHeight;
    if ($ctrl49Screen.call === 'set_module') {
      const bytes = $ctrl49Screen.payload;
      const title = String.fromCharCode(...bytes.slice(1, 1 + bytes[0]));
      const compact = ['VELOCITY','EXPRESSION','KEY','ECHO','STRUM','HUMANIZE','CHANCE','NOTE LENGTH','LATCH','MPE'].includes(title);
      const row = compact ? 46 : 69;
      if (x < 6 || x >= 478 || (x-6)%118 >= 113 || y < 32 || y >= 32+2*row || (y-32)%row >= row-(compact ? 3 : 5)) return -1;
      return Math.floor((x-6)/118) + 4*Math.floor((y-32)/row);
    }
    if ($ctrl49Screen.call === 'set_effect') return y>=188 && y<244 && x>=4 && x<476 && !slots[Math.floor((x-4)/59)]?.unused ? Math.floor((x-4)/59) : -1;
    if ($ctrl49Screen.call === 'set_chain') return y>=182 && y<247 && x>=4 && x<476 ? Math.floor((x-4)/118)+(y>=214?4:0) : -1;
    if ($ctrl49Screen.call === 'set_feedback') return -1;
    if ($ctrl49Screen.call === 'set_channel') {
      if (x<6 || x>=478 || y<31 || y>=173 || (x-6)%118>=112 || (y-31)%74>=68) return -1;
      return Math.floor((x-6)/118)+4*Math.floor((y-31)/74);
    }
    if ($ctrl49Screen.pageKind === 'meters') {
      const slot = Math.floor((x - 4) / 52);
      const view = readMetersPayload($ctrl49Screen.payload);
      if (slot < 0 || slot > 8 || (slot < 8 && !view.strips[slot]?.id)) return -1;
      return y >= 60 && y <= 199 && (x-4)%52 < 50 ? slot : -1;
    }
    if ($ctrl49Screen.pageKind === 'live' && y >= 210 && y < 247 && x >= 4 && x < 476) {
      const slot = Math.floor((x - 4) / 59);
      return slots[slot]?.unused ? -1 : slot;
    }
    if (stage && stageFooter[kind] && y >= 248 && y < 270 && x >= 4 && x < 476) {
      const slot = Math.floor((x - 4) / 59);
      return slots[slot]?.unused ? -1 : slot;
    }
    if (activePage?.envelopeLayout) {
      if (x < 4 || x >= 476 || y < 158 || y >= 247) return -1;
      return Math.floor((x - 4) / 118) + (y >= 204 ? 4 : 0);
    }
    if ($ctrl49Screen.call === 'set_graphic_eq') {
      return !$ctrl49Screen.payload[4] && x>=34 && x<474 && y>=48 && y<=239 ? Math.floor((x-34)*Math.min(8,$ctrl49Screen.payload[13]||8)/440) : -1;
    }
    if ($ctrl49Screen.pageKind === 'eq' && x >= 8 && x < 472 && y >= 30 && y < 246) {
      const slot = Math.floor((x - 8) / 118) + (y >= 138 ? 4 : 0);
      return slots[slot]?.unused ? -1 : slot;
    }
    if (stage) return -1;
    if ($ctrl49Screen.pageKind === 'control' && $hostState.surfacePages?.skin === 4) {
      const col = Math.floor((x - 8) / 118);
      if (y < 24 || y >= 252 || col < 0 || col > 3 || (x - 8) % 118 >= 110) return -1;
      return (y >= 138 ? 4 : 0) + col;
    }
    if (y < 28 || x < 12 || x > 468) return -1;
    const col = Math.max(0, Math.min(3, Math.floor((x - 13) / 118)));
    const row = y < 146 ? 0 : 1;
    return row * 4 + col;
  }

  const turn = (slot, detents, shift = false) => {
    const frequency = shift && channel && slot >= 2 && slot <= 5;
    if (frequency) surfaceInput(58,127);
    for (let i = 0; i < Math.min(127, Math.abs(detents)); i++)
      surfaceInput(11 + slot, detents > 0 ? 0x01 : 0x7f);
    if (frequency) surfaceInput(58,0);
  };

  function deskFader(slot) {
    if ($ctrl49Screen.call !== 'set_meters') return null;
    if (desk?.mixId) {
      const id=desk.mixId;
      const mix=$hostState.rack.returns.find(r=>r.returnId===id && r.outputPair>0);
      if (!mix) return null;
      if (slot===8) return {level:mix.level,write:level=>setReturnLevel(id,level)};
      const part=$hostState.rack.parts.find(p=>p.partId===desk.strips[slot]?.id);
      return part && {level:part.sends.find(s=>s.returnId===id)?.level ?? 0,write:level=>setMonitorSend(part.partId,id,level)};
    }
    if (slot === 8) return { level:$hostState.product.daw.masterLevel, write:setMasterLevel };
    const row = readMetersPayload($ctrl49Screen.payload).strips[slot];
    if (!row?.id) return null;
    const rack = $hostState.rack;
    if (row.kind === 0) {
      const part = rack.parts.find(p => p.partId === row.id);
      return part && { level:part.volume, write:volume => setPartMixer(row.id,{volume}) };
    }
    const bus = row.kind === 1;
    const chain = bus ? rack.buses.find(b => b.busId === row.id) : rack.returns.find(r => r.returnId === row.id);
    return chain && { level:chain.level, write:level => (bus ? setBusLevel : setReturnLevel)(row.id,level) };
  }

  // A wheel notch is one detent, as on the hardware; a trackpad's stream of small deltas adds up
  // to detents rather than firing one per event.
  let wheelRest = 0;
  function onWheel(event) {
    const slot = slotAt(event);
    if (slot < 0) return;
    event.preventDefault();
    wheelRest += event.deltaMode === 0 ? event.deltaY / 40 : event.deltaY;
    const detents = Math.max(-8, Math.min(8, Math.trunc(wheelRest)));
    if (detents === 0) return;
    wheelRest -= detents;
    const fader = deskFader(slot);
    if (fader) fader.write(metersNudgeVolume(fader.level,-detents));
    else turn(slot, -detents,event.shiftKey);
  }

  $effect(() => {
    if (!canvas) return;
    canvas.addEventListener('wheel', onWheel, { passive: false });
    return () => canvas.removeEventListener('wheel', onWheel);
  });

  // Drag on a knob, up to turn it up. A press that does not move is the encoder's switch, which
  // makes it the active one — the same two things the hardware knob does.
  let drag = null;
  function knobDown(event) {
    if (event.button !== 0) return;
    const box = canvas.getBoundingClientRect();
    const x = (event.clientX - box.left - canvas.clientLeft) * 480 / canvas.clientWidth;
    const y = (event.clientY - box.top - canvas.clientTop) * 272 / canvas.clientHeight;
    if (live?.zones.length && x >= 8 && x < 472 && y >= 30 && y < 120) {
      const step = Math.floor((x - 8) / 29);
      turn(0, step - live.cursor);
      event.preventDefault();
      return;
    }
    if ((kind === 'rack' || kind === 'presets') && x >= 6 && x < 474 && y >= 36) {
      const row = Math.floor((y - 36) / 38);
      const [cursor, count] = $ctrl49Screen.payload;
      if (row < count && (y - 36) % 38 < 35) {
        if (row !== cursor) surfaceInput(34, (row - cursor + 128) % 128);
        else surfaceInput(33, 127);
        event.preventDefault();
      }
      return;
    }
    const slot = slotAt(event);
    if (slot < 0) return;
    drag = { slot, fader:deskFader(slot), lastY: event.clientY, moved: false };
    canvas.setPointerCapture(event.pointerId);
    event.preventDefault();
  }
  function knobMove(event) {
    if (!drag) { hoverSlot = slotAt(event); return; }
    const detents = Math.trunc((drag.lastY - event.clientY) / DRAG_STEP);
    if (detents === 0) return;
    drag.lastY -= detents * DRAG_STEP;
    drag.moved = true;
    if (drag.fader) {
      drag.fader.level = metersNudgeVolume(drag.fader.level,detents);
      drag.fader.write(drag.fader.level);
    } else turn(drag.slot, detents,event.shiftKey);
  }
  function knobUp(event) {
    if (!drag) return;
    if (!drag.moved && event.type === 'pointerup' && !stage) surfaceInput(19 + drag.slot, 127);
    drag = null;
    if (canvas.hasPointerCapture(event.pointerId)) canvas.releasePointerCapture(event.pointerId);
  }

  // The value between a stepper's − and +: drag it up or down to turn, or click it and type.
  let valueDrag = null;
  function valueDown(event, slot) {
    if (event.button !== 0 || editingSlot === slot) return;
    valueDrag = { slot, lastY: event.clientY, moved: false };
    event.currentTarget.setPointerCapture(event.pointerId);
    event.preventDefault();
  }
  function valueMove(event) {
    if (!valueDrag) return;
    const detents = Math.trunc((valueDrag.lastY - event.clientY) / DRAG_STEP);
    if (detents === 0) return;
    valueDrag.lastY -= detents * DRAG_STEP;
    valueDrag.moved = true;
    turn(valueDrag.slot, detents,event.shiftKey);
  }
  function valueUp(event) {
    if (!valueDrag) return;
    const { slot, moved } = valueDrag;
    valueDrag = null;
    if (event.currentTarget.hasPointerCapture?.(event.pointerId)) event.currentTarget.releasePointerCapture(event.pointerId);
    if (!moved && !stage) editingSlot = slot;
  }

  const focusAndSelect = (node) => { node.focus(); node.select(); };

  function commitValue(slot, text) {
    editingSlot = -1;
    const target = Math.max(0, Math.min(127, Math.round(Number(text))));
    if (!Number.isFinite(Number(text)) || String(text).trim() === '') return;
    const current = slots[slot]?.value ?? 0;
    if (target === current) return;
    // On a control page the slot is set outright; anywhere else the keyboard's own relative
    // turns are the only thing that means anything, so it is turned there.
    if ($ctrl49Screen.pageKind === 'control' && $ctrl49Screen.pageId)
      setControlSlotValue($ctrl49Screen.pageId, `s${slot + 1}`, target / 127);
    else
      turn(slot, target - current);
  }

  // A Shift-click is the keyboard's Shift held over the pad (LIVE: the lane ends at that step).
  function pad(index, shift = false) {
    if (shift) surfaceInput(58, 127);
    surfaceInput(1 + index, 100);
    surfaceInput(1 + index, 0);
    if (shift) surfaceInput(58, 0);
  }

  function onKeydown(event) {
    if (event.key === 'ArrowLeft') { surfaceInput(39, 127); event.preventDefault(); }
    else if (event.key === 'ArrowRight') { surfaceInput(40, 127); event.preventDefault(); }
  }

  // The keyboard's own status, and whether this card is also what the keyboard shows.
  const surfaceStatus = $derived(surfaceStatusText($hostSurface));
  const status = $derived($hostSurface.state === 'connected' ? 'Showing on the keyboard too'
                          : `${surfaceStatus.short} — shown here only`);

  // The stage pages are off until asked for; SOUNDCHECK needs the setlists the edition may not have.
  const pagesOn = $derived($hostState.surfacePages ?? { layers: false, soundcheck: false, discover: false, cue: false, changes: false,
                                                        meters: false, live: false });
  // The pads do nothing on LAYERS and SOUNDCHECK; on DISCOVER each auditions the row beside it,
  // and on CUE pad 1 goes to the song E1 picked.
  const live = $derived($ctrl49Screen.pageKind === 'live' ? readLivePayload($ctrl49Screen.payload) : null);
  const firstStep = $derived(live && live.cursor >= 8 ? 8 : 0);
  const practicePads = ['Play / stop','Restart','Wait','Loop','Left hand','Right hand','Both hands','Back'];
  const modulePads=$derived.by(()=>{
    if($ctrl49Screen.call==='set_effect') return readEffectPads($ctrl49Screen.payload);
    if($ctrl49Screen.call!=='set_module') return null;
    const bytes=$ctrl49Screen.payload;
    let i=0;
    for(let n=0;n<9;++n) i+=1+(bytes[i]??0);
    const pads=[];
    while(i<bytes.length && pads.length<8){
      const length=bytes[i++];
      const name=String.fromCharCode(...bytes.slice(i,i+length));
      i+=length;
      const flags=bytes[i++];
      pads.push({name,on:!!(flags&1),hint:!!(flags&2)});
    }
    return pads;
  });
  const channel = $derived($ctrl49Screen.call === 'set_channel' ? readChannelPayload($ctrl49Screen.payload) : null);
  const desk = $derived($ctrl49Screen.call === 'set_meters' ? readMetersPayload($ctrl49Screen.payload) : null);
  const finder = $derived($ctrl49Screen.call === 'set_feedback');
  const finderPads = ['Apply notch','Remove notch','','','','','','Back'];
  const rowLabel = $derived($ctrl49Screen.call === "set_effect" ? "Effect switches" : $ctrl49Screen.pageKind === "chain" ? "Pattern steps" : finder ? 'Feedback finder controls' : channel ? 'Channel controls' : desk?.mixId ? 'Monitor mix controls' : $ctrl49Screen.pageKind === 'lineCheck' ? 'Line check' : live ? 'Sequencer steps' : $ctrl49Screen.pageKind === 'practice' ? 'Practice controls' : 'Performance pads');
  const cue = $derived($ctrl49Screen.pageKind === 'cue' ? readCuePayload($ctrl49Screen.payload) : null);
  const cuePads = $derived(cue ? [cue.pickedSong && 'Go to song', cue.pickedSection && 'Go to section', cue.sectionBars > 0 && (cue.staying ? 'Go on' : 'Stay here'),
    ...cue.tracks.map((t) => `${t.name}${t.state === 2 ? ' · You' : ''}`)] : []);
  const padIdle = (index) => modulePads ? !modulePads[index]?.name : finder ? !finderPads[index] || (index === 0 && !$hostState.product.daw.feedbackHz) || (index === 1 && !$hostState.product.daw.feedbackNotchHz) : channel ? !channelPads[index] : desk?.mixId ? index !== 7 && !desk.mixNames[index] : stage && !($ctrl49Screen.pageKind === 'chain' || $ctrl49Screen.pageKind === 'lineCheck' || $ctrl49Screen.pageKind === 'practice' || $ctrl49Screen.pageKind === 'discover' || $ctrl49Screen.pageKind === 'live'
                                       || cuePads[index]);
  const setlists = $derived(($hostState.licence?.features ?? [])
    .find((f) => f.feature === 'scenesAndSetlists')?.allowed !== false);
  const pages = $derived($hostState.rack?.pages ?? []);
  const kind = $derived($ctrl49Screen.pageKind);
  const activePage = $derived(kind === 'control' ? pages.find(p => p.pageId === $ctrl49Screen.pageId) : null);
  let strip = $state();
  let editingPage = $state('');
  let draft = $state('');
  let removing = $state('');
  $effect(() => { if (removing && removing !== activePage?.pageId) removing = ''; });
  let managing = $state(false);
  $effect(() => {
    const id = activePage?.pageId;
    if (!strip || !id) return;
    const button = [...strip.children].find(el => el.dataset.page === id);
    if (button) {
      const rect = button.getBoundingClientRect(), view = strip.getBoundingClientRect();
      if (rect.left < view.left) strip.scrollLeft += rect.left - view.left;
      else if (rect.right > view.right) strip.scrollLeft += rect.right - view.right;
    }
  });
  function finishRename() {
    const page = pages.find(p => p.pageId === editingPage);
    editingPage = '';
    if (page && draft.trim() && draft.trim() !== page.name) renameControlPage(page.pageId, draft.trim());
  }
  const enablePage = { cue: cueOnSurface, live: liveOnSurface, layers: layersOnSurface, meters: metersOnSurface,
                       soundcheck: soundcheckOnSurface, discover: discoverOnSurface, changes: changesOnSurface };
  const optionalKinds = ['cue', 'live', 'layers', 'meters', 'soundcheck', 'discover', 'changes'];
  const HINT = {
    presets: 'Scroll with the big dial or Up/Down. Press the dial to open a group or load a preset. Browse opens the menu. Left goes back one level.',
    eq: 'Cursors or E1 select a band. E2 frequency, E3 gain, E4 width Q, E5 output. Turn E6 right to enable, left to bypass.',
    help: 'Shift + Setup opens or closes Help. Main opens the rack.',
    rack: 'Use the cursor or big dial to highlight a rack part. Press the dial to select it. Control returns to your last control page.',
    layers: 'Encoder 1 picks the part; 2–6 set its lowest and highest key, transpose and velocity range.',
    soundcheck: 'Encoder 1 walks the set; encoder 8 checks it again.',
    live: 'Octave takes four detents per octave (−10 to +10). Click a step to select it. Drag or scroll its controls below the keys. Encoder 1 picks a step; 2–5 set its velocity, octave, ratchets and chance; 6–8 the gate, rate and mode. Blue B1–B8 below the faders toggle steps. The drum pads play their rack assignments. Shift-click a step to set the pattern length.',
    meters: 'F1–F8 adjust the eight strips. VOL adjusts Main. Drag or scroll a fader here to change its level. Encoders pan input and instrument strips. Bank Left and Right switch banks. Turn the big dial to select a strip and press it to open. Hold Shift and press the dial for Feedback Finder.',
    cue: 'Encoder 1 picks a song; pad 1 goes to it. Encoder 2 picks a section; pad 2 goes there. Pad 3 stays in this one. Pads 4 to 8: the song plays a track, or you do. Shift + Page steps the set from any page.',
    changes: 'Encoder 1 listens between the save and now, 2 picks a change, 3 puts it back (the other way takes it back), 4 walks back through the saves.',
    discover: 'Encoder 1 picks, 2 reaches further, 3 keeps to one kind, 4 keeps a sound as a favourite. Pad N plays row N.',
  };
</script>

<section class="ctrl49-screen" data-testid="ctrl49-screen-card" aria-label="CTRL49 screen">
  <div class="head">
    <strong>CTRL49 screen</strong>
    <label>CTRL49 theme
      <select value={$hostState.surfacePages?.skin ?? 0}
              onchange={(e) => setControlScreenSkin(Number(e.currentTarget.value))}>
        {#each skinNames as name, index}<option value={index}>{name}</option>{/each}
      </select>
    </label>
    <!-- A page's own screen: its controls laid out as dials and bars where they were placed,
         in place of the eight knobs every page gets. Step one makes the layout from what is
         assigned; placing by hand comes with the Controller's Screen tab. -->
    {#if activePage && !activePage.envelopeLayout && !$hostState.player && !$hostState.stageLocked}
      <div class="layout-tools" role="group" aria-label="Screen layout" data-testid="ctrl49-layout-tools">
        {#if activePage.screenLayout}
          <button type="button" title="Show this page as the standard eight knobs again"
                  onclick={() => setScreenLayout(activePage.pageId, null)}>Standard screen</button>
        {/if}
        <button type="button" disabled={!layoutFromAssignments(activePage)}
                title="Draw a dial for each assigned encoder and a bar for each assigned fader"
                onclick={() => setScreenLayout(activePage.pageId, layoutFromAssignments(activePage))}>{activePage.screenLayout ? 'Lay out again' : 'Lay out screen'}</button>
      </div>
    {/if}
    <span class="status" class:live={$hostSurface.state === 'connected'} data-testid="ctrl49-screen-status">{status}</span>
  </div>

  <div class="body">
    <!-- The screen is worked like the keyboard's: knobs dragged or scrolled, pages changed with
         the arrow keys. That is role="application", not "img": an image role lets a screen reader
         keep the arrow keys for itself. Svelte counts <canvas> as interactive and any role on it
         as a step down, which is not so here. -->
    <!-- svelte-ignore a11y_no_interactive_element_to_noninteractive_role -->
    <canvas bind:this={canvas} width="480" height="272" data-testid="ctrl49-screen-canvas"
            tabindex="0" role="application" onkeydown={onKeydown}
            aria-label={`CTRL49 display, ${KIND[$ctrl49Screen.pageKind]} page ${$ctrl49Screen.pageIndex + 1} of ${$ctrl49Screen.pageCount}. Drag or scroll on a knob to turn it; arrow keys change page.`}
            onpointerdown={knobDown} onpointermove={knobMove} onpointerup={knobUp} onpointercancel={knobUp}
            onpointerleave={() => { if (!drag) hoverSlot = -1; }}
            class:over-knob={hoverSlot >= 0}></canvas>

    <div class="controls">
      <div class="pager">
        <button type="button" title="Page Left" aria-label="Page Left" data-testid="ctrl49-page-left"
                onclick={() => surfaceInput(39, 127)}><ChevronLeft size={16} /></button>
        <span class="page" data-testid="ctrl49-page">
          {#if activePage}<b>{$ctrl49Screen.pageIndex + 1} / {pages.length}</b> <em>{activePage.name}</em>
          {:else}{kind === 'presets' ? 'Browse' : KIND[kind]}{/if}
        </span>
        <button type="button" title="Page Right" aria-label="Page Right" data-testid="ctrl49-page-right"
                onclick={() => surfaceInput(40, 127)}><ChevronRight size={16} /></button>
        <span class="group-label nav-label" aria-current={navGroup===0 ? "true" : undefined}>A · Controls</span>
        {#if pages.length}
        <div class="page-strip" bind:this={strip} role="group" aria-label="Control pages">
          {#each navRows.filter(r=>r.group===0).map(r=>pages.find(p=>p.pageId===r.id)) as p (p.pageId)}
            <button data-page={p.pageId} aria-pressed={activePage?.pageId === p.pageId}
                    onclick={() => showControlPage(p.pageId)}>{p.name}</button>
          {/each}
        </div>
          {#if editingPage}
            <input aria-label="Control page name" bind:value={draft} use:focusAndSelect onblur={finishRename}
                   onkeydown={(e) => { if (e.key === 'Enter') finishRename(); if (e.key === 'Escape') editingPage = ''; }} />
          {:else if activePage && !$hostState.player && !$hostState.stageLocked}
            <button aria-label="Rename selected control page" title="Rename selected control page"
                    onclick={() => { editingPage = activePage.pageId; draft = activePage.name; }}><Pencil size={14} /></button>
          {/if}
        {/if}
        {#if !$hostState.player && !$hostState.stageLocked}
          <div class="adsr-tools" role="group" aria-label="ADSR pages">
            <button type="button" aria-label="Add ADSR page" title="Add ADSR page (Shift + Control)" onclick={addEnvelopePage}>+</button>
            <button type="button" aria-label="Remove selected ADSR page" disabled={!activePage?.envelopeLayout}
                    title={activePage?.envelopeLayout ? 'Remove '+activePage.name : 'Select an ADSR page to remove it'}
                    onclick={() => removing = activePage.pageId}>−</button>
            <span>ADSR</span>
          </div>
          {#if removing && removing === activePage?.pageId}
            <div class="adsr-tools" role="group" aria-label="Confirm ADSR removal">
              <button type="button" onclick={() => { const id = removing; removing = ''; removeControlPage(id); }}>Remove {activePage.name}?</button>
              <button type="button" onclick={() => removing = ''}>Cancel</button>
            </div>
          {/if}
        {/if}
      </div>

      <div class="page-tools" role="group" aria-label="Stage pages">
        {#each groups.slice(1) as name,index}
          {@const g = index+1}
          <div class="nav-cluster"><span class="group-label nav-label" aria-current={navGroup===g ? "true" : undefined}>{name}</span>
          {#each navRows.filter(r=>r.group===g && g>0) as r}
            <button aria-pressed={kind===r.id} disabled={r.locked} onclick={()=>r.id==='rack'?surfaceInput(35,127):r.id==='presets'?surfaceInput(36,127):showSurfaceStagePage(r.id)}>{r.name}</button>
          {/each}</div>
        {/each}
        {#if !$hostState.player && !$hostState.stageLocked}
        <button title="Manage pages" aria-label="Manage pages" onclick={()=>onManage ? onManage(navGroup) : managing=!managing}><Settings size={14}/> Manage pages</button>
        {/if}
      </div>
      {#if managing}<ControllerPageManager initialGroup={navGroup} close={()=>managing=false}/>{/if}

      <div class="encoders" role="group" aria-label="Encoders">
        {#each slots as s, slot}
          <div class="encoder" class:active={!splash && !stage && activeSlot === slot} class:hover={hoverSlot === slot}
               class:unused={s.unused}>
            <span class="label" title={s.label || `Encoder ${slot + 1}`}>{s.label || `Encoder ${slot + 1}`}</span>
            <div class="stepper">
              <button type="button" aria-label={`Encoder ${slot + 1} down`} title="Turn down" disabled={s.unused}
                      onclick={e => turn(slot, -1,e.shiftKey)}>−</button>
              {#if editingSlot === slot && !stage}
                <input type="text" inputmode="numeric" class="value" value={s.value} use:focusAndSelect
                       aria-label={`Encoder ${slot + 1} value`} data-testid={`ctrl49-encoder-${slot + 1}-input`}
                       onkeydown={(e) => { if (e.key === 'Enter') commitValue(slot, e.currentTarget.value); if (e.key === 'Escape') editingSlot = -1; }}
                       onblur={(e) => { if (editingSlot === slot) commitValue(slot, e.currentTarget.value); }} />
              {:else}
                <span class="value" role="spinbutton" tabindex="0" aria-valuemin={stage ? undefined : 0}
                      aria-valuemax={stage ? undefined : 127} aria-valuenow={stage ? undefined : s.value}
                      aria-valuetext={stage ? s.text : undefined}
                      aria-label={stage ? `Encoder ${slot + 1}, ${s.label || 'unused'} — drag to turn`
                                        : `Encoder ${slot + 1} value — drag, or click to type`}
                      title={stage ? 'Drag up or down to turn' : 'Drag up or down, or click to type'}
                      data-testid={`ctrl49-encoder-${slot + 1}-value`}
                      onpointerdown={(e) => valueDown(e, slot)} onpointermove={valueMove} onpointerup={valueUp}
                      onkeydown={(e) => {
                        if (e.key === 'Enter' && !stage) editingSlot = slot;
                        else if (e.key === 'ArrowUp') { turn(slot, 1); e.preventDefault(); }
                        else if (e.key === 'ArrowDown') { turn(slot, -1); e.preventDefault(); }
                      }}>{s.text}</span>
              {/if}
              <button type="button" aria-label={`Encoder ${slot + 1} up`} title="Turn up" disabled={s.unused}
                      data-testid={`ctrl49-encoder-${slot + 1}-up`} onclick={e => turn(slot, 1,e.shiftKey)}>+</button>
            </div>
          </div>
        {/each}
      </div>

      {#if kind==='chain'}
        <div class="desk-navigation">
          <button onclick={()=>surfaceInput(29,127)}>Previous module page</button>
          <button onclick={()=>surfaceInput(31,127)}>Next module page</button>
          <button onclick={()=>surfaceInput(30,127)}>Previous steps</button>
          <button onclick={()=>surfaceInput(32,127)}>Next steps</button>
        </div>
      {/if}
      {#if desk}
        <div class="desk-navigation">
          <button aria-label="Previous desk bank" onclick={() => surfaceInput(29,127)}>‹</button>
          <span>{desk.bank}{desk.bankTotal > 8 ? ` · ${desk.bankFirst+1}–${desk.bankFirst+desk.strips.length}` : ''}</span>
          <button aria-label="Next desk bank" onclick={() => surfaceInput(31,127)}>›</button>
          {#if desk.mixId}
            <button aria-label="Previous monitor mix" onclick={()=>surfaceInput(34,127)}>Previous mix</button>
            <button aria-label="Next monitor mix" onclick={()=>surfaceInput(34,1)}>Next mix</button>
          {:else}
            <button onclick={() => surfaceInput(34,127)}>Previous strip</button>
            <button onclick={() => surfaceInput(34,1)}>Next strip</button>
            <button onclick={() => surfaceInput(33,127)}>Open strip</button>
          {/if}
        </div>
      {/if}
      {#if !desk || desk.mixId}
      <span class="group-label">{rowLabel}</span>
      <div class="pads" role="group" aria-label={rowLabel}>
        {#each Array(8) as _, index}
          {@const step = live?.steps[firstStep + index]}
          {@const enabled = step && step.velocity > 0}
          {#if desk?.mixId && index===6}
            <DeskTalkbackButton mixId={desk.mixId} owner="screen" />
          {:else}
          <button type="button" class="pad" disabled={padIdle(index) || (live && !live.zones.length)}
                  class:step-on={(live && enabled) || (channel && index < 5 && (channel.flags & (1<<index)) !== 0)}
                  aria-pressed={channel && index < 5 ? !!(channel.flags & (1<<index)) : live && step ? enabled : undefined}
                  title={padIdle(index) ? 'The pads do nothing on this page'
                         : $ctrl49Screen.pageKind === 'discover' ? `Audition row ${index + 1}`
                         : $ctrl49Screen.pageKind === 'cue' ? (index > 2 ? 'Who plays this track: the song or you' : cuePads[index])
                         : $ctrl49Screen.pageKind === 'live' ? 'Click: this step on or off. Shift-click: the pattern ends here'
                         : `Pad ${index + 1}`}
                  onclick={(event) => pad(index, event.shiftKey)}>
            {#if live}
              {firstStep + index + 1} · {step ? (enabled ? 'On' : 'Off') : 'Outside pattern'}
            {:else if modulePads}{modulePads[index]?.name || '—'}{modulePads[index]?.on ? ' · On' : modulePads[index]?.hint ? ' · Next?' : ''}
            {:else if finder}{finderPads[index] || '—'}
            {:else if channel}{channelPads[index] || '—'}
            {:else if desk?.mixId}{index===7 ? 'Back to desk' : desk.mixNames[index] || '—'}
            {:else if cue}{cuePads[index] || '—'}
            {:else if kind === 'lineCheck'}{['OK','Identify','Skip','Again','Back'][index] || '—'}
            {:else if kind === 'practice'}{practicePads[index]}
            {:else}
              {index + 1}
            {/if}
          </button>
          {/if}
        {/each}
      </div>

      {/if}

      <p class="hint" data-testid="ctrl49-hint">{activePage?.envelopeLayout ? 'In Surface, assign Attack to E1, Decay to E2, Sustain to E3 and Release to E4. Drag a value here to edit it.' : $ctrl49Screen.call==='set_graphic_eq' ? 'Match a fader to its marker to adjust gain. Bank Left/Right selects frequencies. Press the dial for presets and band count.' : desk?.mixId ? 'F1–F8 set sends to the selected mix. Encoders pan those sends. VOL adjusts the mix master.' : channel ? 'Shift and turn E3–E6 to change band frequency. The pads switch processing sections, Listen and return to the desk.' : HINT[$ctrl49Screen.pageKind]
        ?? 'Drag or scroll on a knob on the screen to turn it; click it to select it.'}</p>
    </div>
  </div>

  {#if surfaceStatus.detail && $hostSurface.state !== 'connected'}
    <p class="failure" role="status" data-testid="ctrl49-status-detail">{surfaceStatus.detail}</p>
  {/if}
  {#if $hostSurface.deviceError}
    <p class="failure" role="status" data-testid="ctrl49-device-error">
      {$hostSurface.deviceError}{$hostSurface.deviceRefusals > 1 ? ` (${$hostSurface.deviceRefusals} refusals this connection)` : ''}
    </p>
  {/if}
  {#if failure}
    <p class="failure" role="alert" data-testid="ctrl49-screen-failure">{failure}</p>
  {/if}
</section>

<style>
  .desk-navigation { display:flex; align-items:center; gap:0.35rem; flex-wrap:wrap; }
  .nav-cluster {display:flex;align-items:center;flex-wrap:wrap;gap:.3rem;padding-right:.5rem}
  .ctrl49-screen .nav-label {
    flex: none; padding: 4px 8px; margin: 0; border-inline-start: 4px solid transparent;
    border-radius: 3px; line-height: 1.3; font-size: 12px; font-weight: 600;
  }
  .ctrl49-screen .nav-label[aria-current="true"] {
    border-inline-start-color: var(--host-accent, #ff9408);
    background: var(--host-accent-surface, #382b1b);
    color: var(--host-text, #edf5fa);
  }
  .ctrl49-screen {
    flex: none; display: flex; flex-direction: column; gap: 10px; padding: 12px;
    border: 1px solid var(--host-line, #2d343e); border-radius: var(--host-radius-panel, 8px);
    background: var(--host-surface, #171b21); color: var(--host-text, #d7dde6);
  }
  .head { display: flex; align-items: center; gap: 12px; flex-wrap: wrap; }
  .head label { display: inline-flex; align-items: center; gap: 6px; font-size: 12px; }
  .ctrl49-screen .head select {
    appearance: none;
    box-sizing: border-box;
    min-height: 0;
    height: 22px;
    padding: 0 22px 0 6px;
    font: inherit;
    color: var(--host-text, #d9e0e6);
    background: var(--host-field, #12171b) url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='10' height='6' viewBox='0 0 10 6'%3E%3Cpath d='m1 1 4 4 4-4' fill='none' stroke='%23aab5be' stroke-width='1.5'/%3E%3C/svg%3E") right 6px center / 10px 6px no-repeat;
  }
  .head strong { font-size: 13px; }
  .status { font-size: 12px; color: var(--host-text-dim, #8791a0); }
  .status.live { color: #8fd0a4; }
  .body { display: flex; gap: 20px; flex-wrap: wrap; align-items: flex-start; }
  canvas {
    width: 100%; max-width: 480px; aspect-ratio: 480 / 272; height: auto; touch-action: none;
    border-radius: 6px; border: 6px solid #050608; background: #07090d; box-sizing: content-box;
  }
  canvas.over-knob { cursor: ns-resize; }
  canvas:focus-visible { outline: 2px solid var(--host-accent, #ff9408); outline-offset: 2px; }
  .controls { flex: 1 1 440px; min-width: 0; display: flex; flex-direction: column; gap: 10px; }
  .pager { display: flex; align-items: center; gap: 8px; }
  .page { font-size: 12px; color: var(--host-text-dim, #8791a0); min-width: 130px; text-align: center; }
  .page b { color: var(--host-text, #d7dde6); font-weight: 600; }
  .page em { font-style: normal; margin-left: 6px; }
  button {
    font: inherit; font-size: 12px; min-height: 26px; padding: 2px 8px; cursor: pointer;
    display: inline-flex; align-items: center; justify-content: center;
    border: 1px solid var(--host-line, #2d343e); border-radius: var(--host-radius-control, 5px);
    background: var(--host-surface-raised, #1d2229); color: inherit;
  }
  button:hover { border-color: var(--host-accent, #ff9408); }
  /* Encoders and pads share one four-column grid, as on the keyboard: pad N sits under
     encoder N's column, and both fill whatever width the card has. */
  .encoders, .pads { display: grid; grid-template-columns: repeat(4, minmax(104px, 1fr)); gap: 8px 12px; }
  .encoder { display: flex; flex-direction: column; gap: 3px; min-width: 0; padding: 4px; border-radius: 6px; border: 1px solid transparent; }
  .encoder.hover { background: var(--host-surface-raised, #1d2229); }
  .encoder.active { border-color: var(--host-accent, #ff9408); }
  .label { font-size: 11px; color: var(--host-text-dim, #8791a0); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .encoder.active .label { color: var(--host-text, #d7dde6); }
  .stepper { display: grid; grid-template-columns: 30px 1fr 30px; gap: 4px; align-items: stretch; }
  .stepper button { padding: 0; min-height: 28px; }
  .value {
    display: flex; align-items: center; justify-content: center; min-width: 0; min-height: 28px;
    box-sizing: border-box; padding: 0 4px; font: inherit; font-size: 12px; font-variant-numeric: tabular-nums;
    border: 1px solid var(--host-line, #2d343e); border-radius: var(--host-radius-control, 5px);
    background: #0f1216; color: var(--host-text, #d7dde6); cursor: ns-resize; user-select: none; touch-action: none;
  }
  input.value { width: 100%; text-align: center; cursor: text; user-select: text; outline: none; border-color: var(--host-accent, #ff9408); }
  span.value:focus-visible { outline: 2px solid var(--host-accent, #ff9408); outline-offset: 1px; }
  .group-label { font-size: 11px; color: var(--host-text-dim, #8791a0); margin-bottom: -4px; }
  .pad { min-height: 34px; padding: 0; }
  .ctrl49-screen .pads button.step-on {
    --host-surface-raised: #245783;
    --host-surface-hover: #306b9b;
    --host-line: #75b8eb;
    --host-text: #fff;
    background: var(--host-surface-raised); color: var(--host-text); border-color: var(--host-line);
  }
  .layout-tools { display: inline-flex; flex: none; align-items: center; gap: 4px; }
  .adsr-tools { display: inline-flex; flex: none; align-items: center; gap: 4px; }
  .adsr-tools span { margin-left: 2px; }
  .page-tools, .page-strip { display: flex; align-items: center; gap: 6px; }
  .page-tools { flex-wrap: wrap; }
  .page-tools .group-label { margin: 0; }
  .page-strip { overflow-x: auto; min-width: 0; }
  .pager > button, .pager > .page { flex: none; }
  .pager input { min-width: 4em; width: 9em; }
  .page-strip button { flex: none; white-space: nowrap; }
  .ctrl49-screen .page-strip button[aria-pressed="true"], .ctrl49-screen .page-tools button[aria-pressed="true"] {
    box-shadow: inset 0 -2px #ed9e4b;
    border-color: var(--host-accent, #ff9408); background: var(--host-accent-surface, #2a2116);
  }
  button:disabled { opacity: .4; cursor: default; }
  button:disabled:hover { border-color: var(--host-line, #2d343e); }
  .encoder.unused .label { opacity: .4; }
  .hint { margin: 0; font-size: 11px; color: var(--host-text-dim, #8791a0); }
  .failure { margin: 0; font-size: 12px; color: #ffb4b4; }
</style>
