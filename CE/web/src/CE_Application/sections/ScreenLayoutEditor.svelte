<script>
  // The Controller's Screen tab: where a control page's dials, bars, values, pads, envelope,
  // meters, labels and lines sit on the CTRL49's screen, set by hand.
  // docs/design/hostage-screen-layout.md, steps two and three.
  //
  // What is under the pointer is the real thing: the canvas runs the keyboard's own page program
  // on the layout as it is being dragged, in the keyboard's theme, so what is placed here is what
  // the keyboard draws. The boxes over it are only handles. Every rule about where a widget may
  // go is in screen/screenLayout.js; this file turns pointer and keys into those calls and sends
  // the result to the host when the pointer lets go.
  //
  // A widget is the face of a hardware control. Selecting one selects that control in the
  // Controller, so the Assignment panel beside this is the widget's too, and a parameter dropped
  // on a widget is assigned to its control by the same code a drop on the drawing uses.
  import { onDestroy } from 'svelte';
  import Trash2 from 'lucide-svelte/icons/trash-2';
  import { createCtrl49Screen } from '../screen/ctrl49Runtime.js';
  import { controlPageScreen, setScreenLayout } from '../stores/instrumentHost.js';
  import {
    SCREEN_WIDTH, SCREEN_HEIGHT, SCREEN_UNIT, MAX_WIDGETS, MAX_WIDGET_LABEL, LAYOUT_TEMPLATES, WIDGET_DEFAULT_SIZE,
    ENVELOPE_STAGES, MAX_METER_PART, SWITCH_COUNT, stripTiles, switchFace, sanitizeLayout, slotForControl, meterPartName, addWidget, removeWidget, changeWidget, moveWidget, resizeWidget, widgetAt,
  } from '../screen/screenLayout.js';

  let {
    page,                       // the control page being laid out
    number = 1, count = 1,      // its place among the pages, for the page's own footer
    skin = 0,                   // the CTRL49 theme
    controls = [],              // what the keyboard has: [{ controlId, kind, index, label }]
    parts = [],                 // the rack's parts, in order: what a meter can read
    pages = [],                 // the rack's control pages: where a switch on a page strip goes
    targetControlId = '',       // the control a dragged parameter is over
    paramDragging = false,      // a parameter is being dragged from the list
    onselect = () => {},        // (control | null): the widget selected shows this control
    onparamover = () => {},     // (event, control): a native drag is over a widget
    onparamdrop = () => {},     // (event, control): and was dropped on one
  } = $props();

  const KINDS = [
    { id: 'dial', name: 'Dial', hint: 'A control as a knob, with its name and value' },
    { id: 'bar', name: 'Bar', hint: 'A control as a fader: upright when taller than wide' },
    { id: 'value', name: 'Value', hint: 'A control\'s value as large text' },
    { id: 'pad', name: 'Pad', hint: 'A pad or a button as a tile, lit while it is on' },
    { id: 'envelope', name: 'Envelope', hint: 'Four controls drawn as one attack, decay, sustain and release' },
    { id: 'meter', name: 'Meter', hint: 'The level of the master or of a part, left and right' },
    { id: 'label', name: 'Label', hint: 'Words: a heading, or the page\'s name' },
    { id: 'divider', name: 'Line', hint: 'A line between groups: flat when wider than tall' },
    { id: 'strip', name: 'Page strip', hint: 'The switches above the pads, each with the page it goes to, lit on this page' },
  ];
  // The runs of switches a page strip can show.
  const STRIP_RUNS = [
    { first: 1, count: SWITCH_COUNT, name: 'Switches S1–S8' },
    { first: 1, count: 4, name: 'Switches S1–S4' },
    { first: 5, count: 4, name: 'Switches S5–S8' },
  ];
  // The looks one control can be given, and the widgets that are the face of one.
  const LOOKS = ['dial', 'bar', 'value', 'pad'];
  // What a meter shows here, where nothing is playing: the keyboard has the rack's own levels.
  const SAMPLE_LEVEL = [104, 92];
  const HANDLES = ['nw', 'n', 'ne', 'e', 'se', 's', 'sw', 'w'];

  let stage = $state();
  let canvas = $state();
  let runtime = $state(null);
  let failure = $state('');
  let noRoom = $state('');      // the kind last refused for want of a free place
  let draft = $state(null);             // the layout while a gesture or a save is under way
  let selected = $state(-1);
  let guides = $state([]);
  let placing = $state(null);           // a widget being dragged in from the strip
  let gesture = null;
  let draftTimer;
  let swallowClick = false;

  const kept = $derived(sanitizeLayout(page?.screenLayout));
  const shown = $derived(draft ?? kept);
  const widgets = $derived(shown?.widgets ?? []);
  const widget = $derived(widgets[selected] ?? null);

  // The host's answer ends the draft: what it kept is what is shown. A layout the host refused
  // (Stage Lock, a player) leaves the state as it was, so the draft goes by itself as well.
  $effect(() => { void page?.screenLayout; if (!gesture) draft = null; });
  let lastPage = '';
  $effect(() => {
    const id = page?.pageId ?? '';
    if (id !== lastPage) { lastPage = id; selected = -1; draft = null; }
  });
  $effect(() => { if (selected >= widgets.length) selected = -1; });

  const find = (control) => (control
    ? controls.find((c) => c.kind === control.kind && c.index === control.index) ?? null : null);
  // The control a widget stands for in the Controller: its own, an envelope's first stage, or a
  // page strip's first switch.
  const controlOf = (w) => find(w?.kind === 'strip' ? { kind: 'switch', index: w.first ?? 1 }
    : (w?.control ?? w?.controls?.find(Boolean)));
  const controlName = (control) => {
    if (!control) return '';
    if (control.kind === 'switch') return `Switch S${control.index}`;
    if (control.kind === 'fader') return control.index === 8 ? 'Master fader' : `Fader ${control.index + 1}`;
    return `${control.kind[0].toUpperCase()}${control.kind.slice(1)} ${control.index + 1}`;
  };
  const shortName = (control) => (control.kind === 'fader' && control.index === 8 ? 'M'
    : control.kind === 'switch' ? `S${control.index}` : `${control.kind[0].toUpperCase()}${control.index + 1}`);
  // What each switch of a strip does here: "S3 → Amp env".
  const stripFaces = (w) => stripTiles(w).map((tile) => ({ index: tile.index,
    face: switchFace(slotForControl(page, { kind: 'switch', index: tile.index }), page, pages) }));
  const assignedName = (control) => {
    const slot = slotForControl(page, control);
    return slot?.assigned ? (slot.displayName || slot.shortLabel || 'assigned') : '';
  };
  // The controls a widget can be the face of: the ones the runtime reaches.
  const ORDER = ['encoder', 'fader', 'pad', 'button', 'switch'];
  const reachable = $derived(controls.filter((c) => ORDER.includes(c.kind) && c.index >= 0)
    .sort((a, b) => (a.kind === b.kind ? a.index - b.index : ORDER.indexOf(a.kind) - ORDER.indexOf(b.kind))));
  const choices = $derived(reachable.filter((c) => c.kind === 'encoder' || c.kind === 'fader'));
  // A pad tile shows what is pressed; a dial, a bar, a value and a stage what is turned or slid.
  const choicesFor = (kind) => (kind === 'pad' ? reachable.filter((c) => ['pad', 'button', 'switch'].includes(c.kind)) : choices);
  const key = (control) => (control ? `${control.kind}/${control.index}` : '');
  const fromKey = (value) => { const [kind, index] = value.split('/'); return kind ? { kind, index: Number(index) } : null; };
  const meterKey = (source) => (source?.kind === 'part' ? `part/${source.index}` : 'master');

  function select(index) {
    selected = index;
    onselect(controlOf(widgets[index]));
  }

  function commit(layout, select_ = selected) {
    draft = layout;
    setScreenLayout(page.pageId, layout);
    clearTimeout(draftTimer);
    draftTimer = setTimeout(() => { if (!gesture) draft = null; }, 1500);
    if (select_ !== selected) select(select_);
  }

  // --- the keyboard's own drawing, under the handles -----------------------------------------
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
      return createCtrl49Screen(canvas, { lua: lua.default, redrawOnAsk: true,
        assets: { 0x0200: strip.default, 0x0210: logo.default, 0x0220: skins.default, 0x0240: neon.default } });
    })()
      .then((s) => { if (cancelled) s.dispose(); else { made = s; runtime = s; } })
      .catch((e) => { if (!cancelled) failure = `The screen could not be drawn: ${e?.message ?? e}`; });
    return () => { cancelled = true; made?.dispose(); runtime = null; };
  });

  $effect(() => {
    if (!runtime || !page) return;
    // The selected widget's encoder is lit as the one turned last, which is how the keyboard
    // marks a knob; 127 is no encoder.
    const lit = widget?.control?.kind === 'encoder' ? widget.control.index : 127;
    const { labels, values } = controlPageScreen({ ...page, screenLayout: shown },
                                                 { active: lit, number, count, parts, pages, levelOf: () => SAMPLE_LEVEL });
    try {
      runtime.call('init', []);
      runtime.call('set_skin', [skin]);
      runtime.call('set_mode', [1]);
      runtime.call('set_labels', labels);
      runtime.call('set_values', values);
      runtime.call('draw', []);
      failure = '';
    } catch (e) {
      failure = `The display page failed: ${e?.message ?? e}`;
    }
  });

  onDestroy(() => { clearTimeout(draftTimer); runtime?.dispose(); });

  // --- the pointer -----------------------------------------------------------------------------
  function toScreen(event) {
    const box = stage.getBoundingClientRect();
    return { x: ((event.clientX - box.left) * SCREEN_WIDTH) / box.width,
             y: ((event.clientY - box.top) * SCREEN_HEIGHT) / box.height,
             inside: event.clientX >= box.left && event.clientX < box.right && event.clientY >= box.top && event.clientY < box.bottom };
  }

  function beginMove(event, index) {
    if (event.button !== 0 || !event.isPrimary) return;
    select(index);
    const point = toScreen(event);
    const w = widgets[index];
    gesture = { type: 'move', id: event.pointerId, index, dx: point.x - w.x, dy: point.y - w.y, base: shown, moved: false,
                x: event.clientX, y: event.clientY };
    event.currentTarget.setPointerCapture(event.pointerId);
  }

  function beginResize(event, index, handle) {
    if (event.button !== 0 || !event.isPrimary) return;
    event.stopPropagation();
    gesture = { type: 'resize', id: event.pointerId, index, handle, base: shown, moved: false, x: event.clientX, y: event.clientY };
    event.currentTarget.setPointerCapture(event.pointerId);
  }

  function moveGesture(event) {
    if (!gesture || event.pointerId !== gesture.id) return;
    // A click that wobbles is still a click: nothing moves until the pointer has gone somewhere.
    if (!gesture.moved && Math.hypot(event.clientX - gesture.x, event.clientY - gesture.y) < 3) return;
    gesture.moved = true;
    const point = toScreen(event);
    const result = gesture.type === 'move'
      ? moveWidget(gesture.base, gesture.index, point.x - gesture.dx, point.y - gesture.dy, { free: event.altKey })
      : resizeWidget(gesture.base, gesture.index, gesture.handle, point.x, point.y, { free: event.altKey });
    draft = result.layout;
    guides = result.guides;
  }

  function endGesture(event) {
    if (!gesture || event.pointerId !== gesture.id) return;
    const done = gesture;
    gesture = null;
    guides = [];
    if (done.moved && draft) commit(draft);
  }

  function cancelGesture() {
    gesture = null;
    guides = [];
    draft = null;
  }

  function keyOnWidget(event, index) {
    const step = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[event.key];
    const w = widgets[index];
    if (step) {
      event.preventDefault();
      const [dx, dy] = [step[0] * SCREEN_UNIT, step[1] * SCREEN_UNIT];
      // Shift and an arrow: its size, by its bottom right corner.
      const result = event.shiftKey
        ? resizeWidget(shown, index, 'se', w.x + w.w + dx, w.y + w.h + dy, { free: true })
        : moveWidget(shown, index, w.x + dx, w.y + dy, { free: true });
      commit(result.layout);
    } else if (event.key === 'Delete' || event.key === 'Backspace') {
      event.preventDefault();
      remove(index);
    } else if (event.key === 'Escape') {
      if (gesture) cancelGesture(); else select(-1);
    }
  }

  // --- adding, changing, removing ----------------------------------------------------------------
  // A widget takes a control nothing is assigned to before one that already does something.
  const controlsToFill = () => {
    const empty = choices.filter((c) => !slotForControl(page, c)?.assigned);
    return empty.length ? [...empty, ...choices.filter((c) => !empty.includes(c))] : choices;
  };

  function add(kind, at) {
    const made = addWidget(shown, kind, { at, controls: reachable,
      nameOf: (c) => { const slot = slotForControl(page, c); return slot?.assigned ? slot.displayName || slot.shortLabel || '' : ''; } });
    noRoom = made?.noRoom ? KINDS.find((k) => k.id === kind)?.name ?? kind : '';
    if (!made || made.noRoom) return null;
    commit(made.layout, made.index);
    return made.layout.widgets[made.index];
  }

  function remove(index) {
    commit(removeWidget(shown, index), -1);
  }

  function change(fields) {
    if (selected < 0) return;
    commit(changeWidget(shown, selected, fields));
    if ('control' in fields || 'controls' in fields) onselect(controlOf(fields));
  }

  function changeStage(at, control) {
    const controls_ = [...(widget?.controls ?? [null, null, null, null])];
    controls_[at] = control;
    change({ controls: controls_ });
  }

  function start(template) {
    const made = template.make(page);
    if (made) commit(made, -1);
  }

  // From the strip: a click puts the widget where there is room, a drag where it is let go.
  function beginPlacing(event, kind) {
    if (event.button !== 0 || !event.isPrimary) return;
    placing = { kind, id: event.pointerId, x0: event.clientX, y0: event.clientY, x: event.clientX, y: event.clientY, active: false };
    event.currentTarget.setPointerCapture(event.pointerId);
  }
  function movePlacing(event) {
    if (!placing || event.pointerId !== placing.id) return;
    const active = placing.active || Math.hypot(event.clientX - placing.x0, event.clientY - placing.y0) >= 4;
    placing = { ...placing, x: event.clientX, y: event.clientY, active };
  }
  function endPlacing(event) {
    if (!placing || event.pointerId !== placing.id) return;
    const done = placing;
    placing = null;
    if (!done.active) return;                 // a click: the button's own handler adds it
    swallowClick = true;
    setTimeout(() => { swallowClick = false; }, 0);
    const point = toScreen(event);
    if (point.inside) add(done.kind, point);
  }
  function clickKind(kind) {
    if (swallowClick) { swallowClick = false; return; }
    add(kind);
  }

  /** The control a parameter dropped on a widget is for: its own, or, on an envelope, the stage
      that quarter of it is (attack on the left, release on the right). Null where it has none. */
  function dropControl(w, x) {
    if (w.kind === 'envelope') {
      const at = Math.max(0, Math.min(3, Math.floor(((x - w.x) * 4) / w.w)));
      return find(w.controls?.[at]);
    }
    if (w.kind === 'strip') {
      const tile = stripTiles(w).find((t) => x >= t.x && x < t.x + t.w + 4) ?? stripTiles(w).at(-1);
      return find({ kind: 'switch', index: tile.index });
    }
    return find(w.control);
  }
  const dropOn = (event, w) => dropControl(w, toScreen(event).x);

  /** A parameter let go over the screen: the control it is for. Over a widget, that widget's;
      over nothing, a new dial there on a control with nothing assigned. Null outside the screen
      or with no room left. The Controller assigns the parameter to what this returns. */
  export function controlForDrop(clientX, clientY) {
    if (!stage || !page) return null;
    const point = toScreen({ clientX, clientY });
    if (!point.inside) return null;
    const hit = widgetAt(shown, point.x, point.y);
    if (hit >= 0) return dropControl(widgets[hit], point.x);
    const made = addWidget(shown, 'dial', { at: point, controls: controlsToFill() });
    if (!made) return null;
    commit(made.layout, made.index);
    return controlOf(made.layout.widgets[made.index]);
  }

  const percent = (value, of) => `${(value / of) * 100}%`;
  const box = (w) => `left:${percent(w.x, SCREEN_WIDTH)};top:${percent(w.y, SCREEN_HEIGHT)};width:${percent(w.w, SCREEN_WIDTH)};height:${percent(w.h, SCREEN_HEIGHT)}`;
  const title = (w) => {
    if (w.kind === 'label') return `Label: ${w.text || `the page's name (${page.name})`}`;
    if (w.kind === 'divider') return 'A line';
    if (w.kind === 'strip') return `Page strip: ${stripFaces(w).map(({ index, face }) => `S${index} ${face.name || 'free'}`).join(', ')}`;
    if (w.kind === 'meter') return `Meter: ${w.source.kind === 'master' ? 'the master' : meterPartName(parts[w.source.index], w.source.index) || 'a part the rack has not got'}`;
    if (w.kind === 'envelope') {
      const stages = ENVELOPE_STAGES.map((stage, i) => `${stage} ${w.controls[i] ? controlName(w.controls[i]) : 'none'}`);
      return `Envelope: ${stages.join(', ')}`;
    }
    const control = controlOf(w) ?? w.control;
    if (!control) return `${w.kind}, showing nothing`;
    return `${controlName(control)} as a ${w.kind}: ${assignedName(control) || 'nothing assigned'}`;
  };
</script>

<svelte:window onpointermove={movePlacing} />

<div class="screen-editor" data-testid="screen-layout-editor">
  <div class="strip" role="toolbar" aria-label="Screen widgets">
    <span class="lead">Add</span>
    {#each KINDS as kind (kind.id)}
      <button type="button" class="kind" data-testid={`screen-add-${kind.id}`} title={`${kind.hint}. Click, or drag onto the screen.`}
              disabled={widgets.length >= MAX_WIDGETS}
              onpointerdown={(e) => beginPlacing(e, kind.id)} onpointerup={endPlacing} onpointercancel={() => (placing = null)}
              onclick={() => clickKind(kind.id)}>
        <i class={`glyph ${kind.id}`} aria-hidden="true"></i>{kind.name}</button>
    {/each}
    <label class="start">Start from
      <select data-testid="screen-start" value="" onchange={(e) => {
        const template = LAYOUT_TEMPLATES.find((t) => t.id === e.currentTarget.value);
        e.currentTarget.value = '';
        if (template) start(template);
      }}>
        <option value="" disabled>choose…</option>
        {#each LAYOUT_TEMPLATES as template (template.id)}
          <option value={template.id} disabled={!template.make(page)} title={template.hint}>{template.name}</option>
        {/each}
      </select>
    </label>
    {#if kept}
      <button type="button" data-testid="screen-standard" title="Show this page as the standard eight knobs again"
              onclick={() => commit(null, -1)}>Standard screen</button>
    {/if}
    <span class="count" data-testid="screen-count">{widgets.length} of {MAX_WIDGETS}</span>
  </div>

  <div class="stage-wrap">
    <!-- The handles are buttons over a canvas: the group is what a screen reader meets, and each
         widget says what it shows. -->
    <div class="stage" bind:this={stage} data-screen-stage role="group" aria-label={`The keyboard's screen for ${page.name}`}
         class:dropping={paramDragging}
         ondragover={(e) => { if (paramDragging) { e.preventDefault(); if (e.dataTransfer) e.dataTransfer.dropEffect = 'copy'; } }}
         ondrop={(e) => { e.preventDefault(); onparamdrop(e, controlForDrop(e.clientX, e.clientY)); }}>
      <canvas bind:this={canvas} width={SCREEN_WIDTH} height={SCREEN_HEIGHT} data-testid="screen-layout-canvas"></canvas>
      <!-- svelte-ignore a11y_click_events_have_key_events, a11y_no_static_element_interactions -->
      <div class="deselect" onclick={() => select(-1)}></div>
      {#each widgets as w, index (index)}
        {@const control = controlOf(w)}
        <div class="widget" class:selected={selected === index} class:target={control && targetControlId === control.controlId}
             class:empty={['dial', 'bar', 'value', 'pad'].includes(w.kind) && !assignedName(control ?? w.control)}
             role="button" tabindex="0" aria-pressed={selected === index} aria-label={title(w)} title={title(w)}
             data-testid={`screen-widget-${index}`} data-widget-kind={w.kind}
             data-surface-control={control?.controlId ?? undefined}
             style={box(w)}
             onpointerdown={(e) => beginMove(e, index)} onpointermove={moveGesture} onpointerup={endGesture} onpointercancel={cancelGesture}
             onkeydown={(e) => keyOnWidget(e, index)}
             ondragover={(e) => { const over = dropOn(e, w); if (over) { e.stopPropagation(); onparamover(e, over); } }}
             ondrop={(e) => { const over = dropOn(e, w); if (over) { e.preventDefault(); e.stopPropagation(); onparamdrop(e, over); } }}>
          {#if w.control}<span class="tag">{shortName(w.control)}</span>{/if}
          {#if w.kind === 'strip'}<span class="tag">S{w.first}–S{w.first + w.count - 1}</span>{/if}
          {#if w.kind === 'envelope'}
            <span class="stages" aria-hidden="true">
              {#each w.controls as stage, at (at)}
                <span class:lit={stage && find(stage) && targetControlId === find(stage).controlId}>{stage ? shortName(stage) : '–'}</span>
              {/each}
            </span>
          {/if}
          {#if selected === index}
            {#each HANDLES as handle (handle)}
              <!-- svelte-ignore a11y_no_static_element_interactions (Shift and an arrow sizes the widget from the keys) -->
              <i class={`handle ${handle}`} data-testid={`screen-handle-${handle}`}
                 onpointerdown={(e) => beginResize(e, index, handle)} onpointermove={moveGesture} onpointerup={endGesture}
                 onpointercancel={cancelGesture}></i>
            {/each}
          {/if}
        </div>
      {/each}
      {#each guides as guide (guide.axis + guide.at)}
        <i class={`guide ${guide.axis}`} style={guide.axis === 'x' ? `left:${percent(guide.at, SCREEN_WIDTH)}` : `top:${percent(guide.at, SCREEN_HEIGHT)}`}></i>
      {/each}
      {#if !shown}
        <div class="standard-note" data-testid="screen-standard-note">
          <strong>This page shows the standard eight knobs.</strong>
          <span>Give it a screen of its own: add a widget above, or start from</span>
          <span class="starts">
            {#each LAYOUT_TEMPLATES as template (template.id)}
              <button type="button" disabled={!template.make(page)} title={template.hint} onclick={() => start(template)}>{template.name}</button>
            {/each}
          </span>
        </div>
      {/if}
    </div>
  </div>

  {#if failure}<p class="failure" data-testid="screen-layout-failure">{failure}</p>{/if}
  {#if noRoom}<p class="no-room" data-testid="screen-no-room" role="status">No room for a {noRoom.toLowerCase()} on this screen: drag it onto
    the screen where you want it, or make room by moving, sizing or removing something.</p>{/if}

  <div class="inspector" data-testid="screen-widget-inspector">
    {#if widget}
      {#if widget.kind === 'label'}
        <label>Words
          <input type="text" maxlength={MAX_WIDGET_LABEL} value={widget.text ?? ''} placeholder={`${page.name} (the page's name)`}
                 data-testid="screen-widget-text" onchange={(e) => change({ text: e.currentTarget.value.trim() })} />
        </label>
      {:else if widget.kind === 'divider'}
        <span class="hint">A line between groups. Make it taller than wide and it stands upright.</span>
      {:else if widget.kind === 'meter'}
        <label>Shows
          <select data-testid="screen-widget-source" value={meterKey(widget.source)}
                  onchange={(e) => { const [kind, index] = e.currentTarget.value.split('/');
                                     change({ source: kind === 'part' ? { kind, index: Number(index) } : { kind: 'master' } }); }}>
            <option value="master">Master</option>
            {#each parts.slice(0, MAX_METER_PART) as part, index (part.partId ?? index)}
              <option value={`part/${index}`}>{index + 1} · {meterPartName(part, index)}</option>
            {/each}
            {#if widget.source.kind === 'part' && !parts[widget.source.index]}
              <option value={meterKey(widget.source)} disabled>Part {widget.source.index + 1} (not in the rack)</option>
            {/if}
          </select>
        </label>
        <label>Name
          <input type="text" maxlength={MAX_WIDGET_LABEL} value={widget.text ?? ''} placeholder="the source's"
                 data-testid="screen-widget-text" onchange={(e) => change({ text: e.currentTarget.value.trim() })} />
        </label>
      {:else if widget.kind === 'strip'}
        <label>Shows
          <select data-testid="screen-widget-strip-run" value={`${widget.first}/${widget.count}`}
                  onchange={(e) => { const [first, count] = e.currentTarget.value.split('/').map(Number); change({ first, count }); }}>
            {#each STRIP_RUNS as run (run.name)}
              <option value={`${run.first}/${run.count}`}>{run.name}</option>
            {/each}
          </select>
        </label>
        <span class="strip-faces" data-testid="screen-strip-faces">
          {#each stripFaces(widget) as { index, face } (index)}
            <span class:free={!face.assigned} class:on={face.on}>S{index} {face.assigned ? `→ ${face.name}` : 'free'}</span>
          {/each}
        </span>
        <span class="hint">Give a switch its page under Pads: select the switch above a pad, or use the page map in Manage pages.</span>
      {:else if widget.kind === 'envelope'}
        {#each ENVELOPE_STAGES as stage, at (stage)}
          <label>{stage}
            <select data-testid={`screen-widget-stage-${stage.toLowerCase()}`} value={key(widget.controls[at])}
                    onchange={(e) => changeStage(at, fromKey(e.currentTarget.value))}>
              <option value="">none</option>
              {#each choices as control (control.controlId)}
                <option value={key(control)}>{controlName(control)}{assignedName(control) ? ` · ${assignedName(control)}` : ''}</option>
              {/each}
            </select>
          </label>
        {/each}
        <label>Name
          <input type="text" maxlength={MAX_WIDGET_LABEL} value={widget.text ?? ''} placeholder="none"
                 data-testid="screen-widget-text" onchange={(e) => change({ text: e.currentTarget.value.trim() })} />
        </label>
      {:else}
        <label>Shows
          <select data-testid="screen-widget-control" value={key(widget.control)}
                  onchange={(e) => change({ control: fromKey(e.currentTarget.value) })}>
            {#if !widget.control}<option value="" disabled>nothing</option>{/if}
            {#each choicesFor(widget.kind) as control (control.controlId)}
              <option value={key(control)}>{controlName(control)}{assignedName(control) ? ` · ${assignedName(control)}` : ''}</option>
            {/each}
          </select>
        </label>
        {#if widget.kind !== 'pad'}
          <div class="looks" role="group" aria-label="Drawn as">
            <span>As</span>
            {#each KINDS.filter((k) => LOOKS.includes(k.id) && k.id !== 'pad') as kind (kind.id)}
              <button type="button" aria-pressed={widget.kind === kind.id} data-testid={`screen-look-${kind.id}`}
                      onclick={() => change({ kind: kind.id })}>{kind.name}</button>
            {/each}
          </div>
        {/if}
        <label>Name
          <input type="text" maxlength={MAX_WIDGET_LABEL} value={widget.text ?? ''} placeholder="the parameter's"
                 data-testid="screen-widget-text" onchange={(e) => change({ text: e.currentTarget.value.trim() })} />
        </label>
      {/if}
      <span class="where">{widget.x}, {widget.y} · {widget.w} × {widget.h}</span>
      <button type="button" class="remove" aria-label="Remove this widget" title="Remove this widget (Delete)"
              data-testid="screen-widget-remove" onclick={() => remove(selected)}><Trash2 size={14} /></button>
    {:else if shown}
      <span class="hint">Drag a widget to move it and its corners to size it; hold Alt to place it freely. Drop a parameter on a widget to assign it (on an envelope, on the stage it is for), or on an empty place for a new dial.</span>
    {:else}
      <span class="hint">Until it has a screen of its own, the page is drawn as every page is: a title and eight knobs.</span>
    {/if}
  </div>
</div>

{#if placing?.active}
  {@const scale = (stage?.clientWidth ?? SCREEN_WIDTH) / SCREEN_WIDTH}
  {@const [w, h] = WIDGET_DEFAULT_SIZE[placing.kind]}
  <div class="placing" style={`left:${placing.x - (w * scale) / 2}px;top:${placing.y - (h * scale) / 2}px;width:${w * scale}px;height:${h * scale}px`}></div>
{/if}

<style>
  .screen-editor { display: flex; flex-direction: column; gap: 8px; min-width: 0; }
  .strip { display: flex; flex-wrap: wrap; align-items: center; gap: 6px; font-size: 12px; }
  .strip .lead, .looks span { color: var(--host-text-dim, #8b95a3); }
  .strip .kind { display: inline-flex; align-items: center; gap: 6px; cursor: grab; touch-action: none; }
  .strip .start { display: inline-flex; align-items: center; gap: 6px; margin-left: 8px; }
  .strip .count { margin-left: auto; color: var(--host-text-dim, #8b95a3); font-variant-numeric: tabular-nums; }
  .glyph { display: inline-block; width: 12px; height: 12px; box-sizing: border-box; border: 1.5px solid currentColor; opacity: .8; }
  .glyph.dial { border-radius: 50%; border-bottom-color: transparent; }
  .glyph.bar { width: 6px; background: linear-gradient(to top, currentColor 55%, transparent 55%); }
  .glyph.value { border: 0; border-bottom: 3px solid currentColor; height: 9px; }
  .glyph.label { border: 0; border-top: 2px solid currentColor; border-bottom: 2px solid currentColor; height: 7px; }
  .glyph.pad { border-radius: 2px; background: currentColor; }
  .glyph.envelope { border: 0; border-bottom: 1.5px solid currentColor; background: linear-gradient(to top right, transparent 46%, currentColor 46%, currentColor 54%, transparent 54%); }
  .glyph.meter { border: 0; width: 8px; background: linear-gradient(to right, currentColor 3px, transparent 3px, transparent 5px, currentColor 5px); }
  .glyph.divider { border: 0; border-top: 2px solid currentColor; height: 2px; }
  .glyph.strip { border: 0; width: 14px; height: 6px; background: repeating-linear-gradient(to right, currentColor 0 3px, transparent 3px 5px); }
  .strip-faces { display: flex; flex-wrap: wrap; gap: 4px; }
  .strip-faces span { border: 1px solid var(--host-line, #27303b); border-radius: 3px; padding: 1px 6px; font-size: 11px; }
  .strip-faces span.free { opacity: .6; border-style: dashed; }
  .strip-faces span.on { border-color: #ff9408; }

  /* As wide as the tab gives it, up to one and a half times its size: the Controller grows
     downwards to hold it, since a screen too small to drop a parameter on is no editor. */
  .stage-wrap { min-width: 0; display: flex; justify-content: center; }
  .stage {
    position: relative; aspect-ratio: 480 / 272; width: min(100%, 720px); flex: none;
    border: 1px solid var(--host-line, #2d343e); border-radius: 4px; background: #000; overflow: hidden;
    touch-action: none; user-select: none;
  }
  .stage.dropping { border-color: var(--host-accent, #ff9408); }
  canvas { display: block; width: 100%; height: 100%; }
  .deselect { position: absolute; inset: 0; }

  .widget {
    position: absolute; box-sizing: border-box; cursor: move;
    border: 1px dashed rgba(255, 255, 255, .22); border-radius: 2px; outline: none;
  }
  .widget:hover { border-color: rgba(255, 255, 255, .55); }
  .widget.empty { border-color: rgba(120, 170, 255, .45); }
  .widget.selected { border: 1px solid var(--host-accent, #ff9408); z-index: 2; }
  .widget:focus-visible { box-shadow: 0 0 0 2px var(--host-accent, #ff9408); }
  .widget.target { border: 2px solid var(--host-accent, #ff9408); background: rgba(255, 148, 8, .14); }
  .tag {
    position: absolute; left: 1px; top: 1px; padding: 0 3px; font-size: 9px; line-height: 12px; pointer-events: none;
    color: #cfd6df; background: rgba(0, 0, 0, .55); border-radius: 2px;
  }
  .stages { position: absolute; left: 0; right: 0; bottom: 1px; display: flex; font-size: 9px; line-height: 11px; color: #cfe0ff; pointer-events: none; }
  .stages span { flex: 1; text-align: center; }
  .stages span.lit { color: #111; background: var(--host-accent, #ff9408); }
  .widget.selected .tag { color: #111; background: var(--host-accent, #ff9408); }

  .handle {
    position: absolute; width: 9px; height: 9px; box-sizing: border-box; margin: -5px 0 0 -5px;
    background: #fff; border: 1px solid var(--host-accent, #ff9408); border-radius: 1px; touch-action: none;
  }
  .handle.nw { left: 0; top: 0; cursor: nwse-resize; }
  .handle.n { left: 50%; top: 0; cursor: ns-resize; }
  .handle.ne { left: 100%; top: 0; cursor: nesw-resize; }
  .handle.e { left: 100%; top: 50%; cursor: ew-resize; }
  .handle.se { left: 100%; top: 100%; cursor: nwse-resize; }
  .handle.s { left: 50%; top: 100%; cursor: ns-resize; }
  .handle.sw { left: 0; top: 100%; cursor: nesw-resize; }
  .handle.w { left: 0; top: 50%; cursor: ew-resize; }

  .guide { position: absolute; background: #4dd6ff; pointer-events: none; z-index: 3; }
  .guide.x { top: 0; bottom: 0; width: 1px; }
  .guide.y { left: 0; right: 0; height: 1px; }

  .standard-note {
    position: absolute; left: 50%; bottom: 8px; transform: translateX(-50%); width: max-content; max-width: 94%;
    display: flex; flex-direction: column; align-items: center; gap: 4px; padding: 8px 12px; text-align: center;
    font-size: 12px; color: #e6e9ef; background: rgba(12, 15, 21, .9); border: 1px solid var(--host-line, #2d343e); border-radius: 6px;
  }
  .standard-note .starts { display: flex; flex-wrap: wrap; justify-content: center; gap: 4px; margin-top: 2px; }

  .inspector { display: flex; flex-wrap: wrap; align-items: center; gap: 10px; min-height: 30px; font-size: 12px; }
  .inspector label { display: inline-flex; align-items: center; gap: 6px; }
  .inspector input { width: 130px; }
  .inspector select { max-width: 230px; }
  .looks { display: inline-flex; align-items: center; gap: 4px; }
  .looks button[aria-pressed='true'] { border-color: var(--host-accent, #ff9408); background: var(--host-accent-surface, rgba(255, 148, 8, .16)); }
  .where { margin-left: auto; color: var(--host-text-dim, #8b95a3); font-variant-numeric: tabular-nums; }
  .hint { color: var(--host-text-dim, #8b95a3); }
  .failure { margin: 0; font-size: 12px; color: var(--host-danger, #ff6b6b); }
  .remove { display: inline-flex; align-items: center; }

  .placing {
    position: fixed; z-index: 1000; pointer-events: none; box-sizing: border-box;
    border: 1px dashed var(--host-accent, #ff9408); background: rgba(255, 148, 8, .12); border-radius: 2px;
  }
  .no-room { margin: 6px 0 0; color: #ffb45a; font-size: 12px; }
</style>
