<script>
  /**
   * The arpeggiator as one lane. Each column is a step; the rows under it say how hard it
   * plays, how many quick repeats it makes, whether it ties into the next, which octave, and
   * how likely it is to play at all. In Drawn mode the melody sits on top of the same columns.
   * The playhead is the engine's own step (instrumentHostArpStep), never a timer in here.
   *
   * Rows the player has not touched stay empty, which the engine reads as "plain" — so a fresh
   * arp plays the velocities you played, every step once, until something is drawn.
   */
  import ScrubValue from '../../components/controls/ScrubValue.svelte';
  import Segmented from '../../components/controls/Segmented.svelte';
  import PropertyToggle from '../../properties/PropertyToggle.svelte';
  import HostConfirmButton from '../HostConfirmButton.svelte';
  import {
    ARP_MODES, RATE_CHOICES, LANE_LENGTHS, ARP_PATTERNS, laneLength, resizeLane, setLaneCell,
    nextRepeats, nextOctave, nextChance, clearLane,
  } from '../../utils/arpLane.js';

  let { arp, set, playStep = -1, identity = '', sequencer = false } = $props();

  const FEELS = [
    { value: 'straight', label: 'straight' },
    { value: 'triplet', label: 'triplet', title: 'Each step two thirds as long' },
    { value: 'dotted', label: 'dotted', title: 'Each step one and a half times as long' },
  ];
  const OCTAVES = [1, 2, 3, 4].map((n) => ({ value: n, label: String(n) }));

  const length = $derived(laneLength(arp));
  const steps = $derived(Array.from({ length }, (_, i) => i));
  const drawn = $derived(arp.mode === 'pattern');
  let firstNote=$state(48);
  const placed=$derived(!!arp.notePattern?.length);
  const noteRows = $derived(placed?24:arp.patternSemitones ? 25 : 8);
  const pitchName=n=>['C','C♯','D','D♯','E','F','F♯','G','G♯','A','A♯','B'][n%12]+(Math.floor(n/12)-1);
  function openRoll(){
    const root=arp.rootNote??60;
    const previous=arp.degreePattern||[];
    set({notePattern:Array.from({length},(_,i)=>previous.length ? (previous[i%previous.length]<0?-1:Math.max(0,Math.min(127,root+previous[i%previous.length]-(arp.patternSemitones?12:0)))) : root)});
  }
  const rowOf = (field, i, fallback) => {
    const row = arp[field] ?? [];
    return row.length ? (row[i % row.length] ?? fallback) : fallback;
  };
  let pattern = $state('');

  // --- velocity and melody: drawn by dragging across the columns ------------------------------
  let draft = $state(null);          // { field, values } while a drag is under way
  let painting = true;
  const values = (field, fallback) =>
    draft?.field === field ? draft.values
      : (arp[field]?.length ? arp[field] : Array.from({ length }, () => fallback));

  function cellFrom(event, el, rows) {
    const rect = el.getBoundingClientRect();
    const step = Math.max(0, Math.min(length - 1, Math.floor(((event.clientX - rect.left) / rect.width) * length)));
    const y = (event.clientY - rect.top) / rect.height;
    return { step, y: Math.max(0, Math.min(1, y)), row: Math.max(0, Math.min(rows - 1, rows - 1 - Math.floor(y * rows))) };
  }
  function velPaint(event, el) {
    const { step, y } = cellFrom(event, el, 1);
    const raw = Math.round((1 - y) * 127);
    draft.values[step] = raw < 7 ? 0 : raw;   // the bottom band snaps to a rest
  }
  function melodyPaint(event, el, first) {
    const { step, row } = cellFrom(event, el, noteRows);
    const key=placed?row+firstNote:row;
    if (first) painting = draft.values[step] !== key;
    draft.values[step] = painting ? key : -1;
  }
  function dragStart(event, field, fallback, paint) {
    event.preventDefault();
    const el = event.currentTarget;
    el.setPointerCapture?.(event.pointerId);
    draft = { field, values: [...values(field, fallback)] };
    paint(event, el, true);
    const move = (e) => { if (draft) paint(e, el, false); };
    const up = () => {
      el.removeEventListener('pointermove', move);
      el.removeEventListener('pointerup', up);
      el.removeEventListener('pointercancel', up);
      if (draft) set({ ...resizeLane(arp, length), [draft.field]: [...draft.values] });
      draft = null;
    };
    el.addEventListener('pointermove', move);
    el.addEventListener('pointerup', up);
    el.addEventListener('pointercancel', up);
  }

  const cycle = (rowName, i, value) => { pattern = ''; set({ ...resizeLane(arp, length), ...setLaneCell(arp, rowName, i, value) }); };
  const applyPattern = (p) => { pattern = p.id; set(p.fields); };
  const modeShape = (shape) => (shape ?? []).map((y, i, all) => ({ x: 3 + i * (28 / all.length), y: 16 - y * 2.6 }));
</script>

<div class="editor" data-testid="arp-editor">
  {#if !sequencer}
    <div class="mf modes-col"><span class="lbl">Mode</span>
      <div class="modes" role="group" aria-label="Arpeggiator mode" data-testid="arp-mode">
        {#each ARP_MODES as m (m.value)}
          <button type="button" class="ctl mode" aria-pressed={arp.mode === m.value} data-value={m.value}
                  title={m.label} onclick={() => set({ mode: m.value })}>
            <svg viewBox="0 0 34 18" aria-hidden="true">
              {#if m.shape}
                {#each modeShape(m.shape) as p, i (i)}<rect x={p.x} y={p.y} width="5" height="2.6" rx="1" />{/each}
              {:else}
                {#each [4, 9, 14] as y (y)}<rect x="14" {y} width="7" height="2.6" rx="1" />{/each}
              {/if}
            </svg>
            <span>{m.label}</span>
          </button>
        {/each}
      </div>
    </div>
  {/if}

  <div class="fields">
    <div class="row">
      <div class="mf"><span class="lbl">Feel</span>
        <Segmented options={FEELS} value={arp.feel} label="Arpeggiator feel" testid="arp-feel" onchange={(v) => set({ feel: v })} />
      </div>
      <div class="mf"><span class="lbl">Octaves</span>
        <Segmented options={OCTAVES} value={arp.octaves} label="Arpeggiator octaves" testid="arp-octaves" onchange={(v) => set({ octaves: v })} />
      </div>
      <div class="mf"><span class="lbl">Hold</span>
        <PropertyToggle compact label={arp.latch ? 'Latched' : 'Latch'} value={arp.latch} ariaLabel="Latch the held chord"
                        onchange={(on) => set({ latch: on })} />
      </div>
    </div>
    <div class="grid">
      <div class="mf"><span class="lbl">Rate</span>
        <ScrubValue value={arp.stepsPerBeat} choices={RATE_CHOICES} label="Arpeggiator rate" testid="arp-rate"
                    onchange={(v) => set({ stepsPerBeat: v })} />
      </div>
      <div class="mf"><span class="lbl">Gate</span>
        <ScrubValue value={Math.round(arp.gate * 100)} min={5} max={100} step={5} unit="%" label="Arpeggiator gate" testid="arp-gate"
                    onchange={(v) => set({ gate: v / 100 })} />
      </div>
      <div class="mf"><span class="lbl">Swing</span>
        <ScrubValue value={Math.round(arp.swing * 100)} min={0} max={75} label="Arpeggiator swing" testid="arp-swing"
                    format={(v) => (v === 0 ? 'off' : `${v}%`)} onchange={(v) => set({ swing: v / 100 })} />
      </div>
      <div class="mf"><span class="lbl">Accent</span>
        <ScrubValue value={arp.accent} min={0} max={127} label="Accent amount" onchange={(v) => set({ accent: v })} />
      </div>
      {#if !drawn}
        {#each [['repeat','Repeat',1,4,''],['transpose','Transpose',-12,12,''],['inversion','Inversion',0,15,''],['randomPercent','Random',0,100,'%']] as [field,label,min,max,unit]}
          <div class="mf"><span class="lbl">{label}</span>
            <ScrubValue value={arp[field]} {min} {max} step={1} {unit} label={'Arpeggiator '+label}
                        onchange={v => set({[field]:v})} />
          </div>
        {/each}
      {:else if placed}
        <div class="mf"><span class="lbl">Root</span>
          <ScrubValue value={arp.rootNote} min={0} max={127} format={pitchName} label="Root note" onchange={(v) => set({ rootNote: v })} />
        </div>
        <div class="mf"><span class="lbl">Keys from</span>
          <ScrubValue value={firstNote} min={0} max={104} format={pitchName} label="Lowest key shown" onchange={(v) => (firstNote = v)} />
        </div>
      {/if}
      <label class="mf"><span class="lbl">Octave order</span>
        <select value={arp.octaveOrder} onchange={e=>set({octaveOrder:e.currentTarget.value})}>
          {#each ['up','down','up-down','interleaved'] as order}<option value={order}>{order}</option>{/each}
        </select></label>
      <label class="mf"><span class="lbl">Reset</span>
        <select value={arp.resetBars} onchange={e=>set({resetBars:Number(e.currentTarget.value)})}>
          {#each [0,1,2,4] as bars}<option value={bars}>{bars?bars+' bar'+(bars>1?'s':''):'free'}</option>{/each}
        </select></label>
      <div class="mf"><span class="lbl">Steps</span>
        <ScrubValue value={length} choices={LANE_LENGTHS.map((n) => [n, String(n)])} label="Lane length" testid="arp-length"
                    onchange={(n) => set(resizeLane(arp, n))} />
      </div>
    </div>
    <div class="row">
      <label class="mf"><span class="lbl">Start from</span>
        <select data-testid="arp-patterns" value={pattern}
                onchange={(e) => { const p = ARP_PATTERNS.find((x) => x.id === e.currentTarget.value); if (p) applyPattern(p); }}>
          <option value="" disabled>A ready-made pattern…</option>
          {#each ARP_PATTERNS as p (p.id)}<option value={p.id} title={p.title}>{p.label}</option>{/each}
        </select></label>
      {#if drawn && placed}
        <div class="mf"><span class="lbl">Follow</span>
          <Segmented options={['key','chord','off'].map((f) => ({ value: f, label: f }))} value={arp.noteFollow} label="Follow"
                     onchange={(v) => set({ noteFollow: v })} />
        </div>
      {/if}
      {#if drawn && !placed}<button type="button" onclick={openRoll}>Edit full keyboard notes</button>{/if}
      <HostConfirmButton {identity} title="Clear the lane back to plain steps" type="button"
                         onclick={() => { pattern = ''; set(clearLane()); }}>Clear steps</HostConfirmButton>
    </div>
  </div>

  <div class="lane" data-testid="arp-lane" style:--steps={length}>
    {#if drawn}
      <span class="rl">{#if !placed}Melody{/if}
        {#if placed}<span class="keynames">{#each Array.from({length:24},(_,i)=>firstNote+23-i) as n, i}{#if n % 12 === 0}<small style:top={`${(i + 0.5) / 24 * 100}%`}>{pitchName(n)}</small>{/if}{/each}</span>{:else}<span class="rows-mode">
          <button type="button" class="ctl" aria-pressed={!arp.patternSemitones} title="Rows are notes of the chord you hold"
                  onclick={() => set({ patternSemitones: false })}>chord</button>
          <button type="button" class="ctl" aria-pressed={arp.patternSemitones} data-testid="arp-rows-free"
                  title="Rows are semitones around your lowest key" onclick={() => set({ patternSemitones: true })}>free</button>
        </span>{/if}
      </span>
      <!-- svelte-ignore a11y_no_static_element_interactions -->
      <div class="melody" data-testid="arp-melody" style:--rows={noteRows}
           onpointerdown={(e) => dragStart(e, placed?'notePattern':'degreePattern', -1, melodyPaint)}>
        {#each steps as i (i)}
          {@const degree = values(placed?'notePattern':'degreePattern', -1)[i] ?? -1}
          <div class="mcol" class:play={playStep === i} class:beat={i % 4 === 0}>
            {#each Array.from({ length: noteRows }, (_, r) => noteRows - 1 - r) as r (r)}
              <i class:on={degree === r+(placed?firstNote:0)} class:ground={arp.patternSemitones && r === 12}></i>
            {/each}
          </div>
        {/each}
      </div>
    {/if}

    <span class="rl">Step type</span>
    <div class="types" style:--steps={length}>{#each steps as i}
      {@const kind=rowOf('kindPattern',i,0)}
      <button type="button" class="ctl cell" class:set={kind > 0} aria-label={'Step '+(i+1)+' type'} onclick={()=>cycle('kind',i,(kind+1)%4)}>{['Note','Acc','Chord','Tie'][kind]}</button>
    {/each}</div>
    <span class="rl">Velocity{#if !arp.velocityPattern.length}<small>as played</small>{/if}</span>
    <!-- svelte-ignore a11y_no_static_element_interactions -->
    <div class="vel" data-testid="arp-velocity" title="Drag across the bars; the bottom is a rest" class:unset={!arp.velocityPattern.length && draft?.field !== 'velocityPattern'}
         onpointerdown={(e) => dragStart(e, 'velocityPattern', 100, velPaint)}>
      {#each steps as i (i)}
        {@const v = values('velocityPattern', 100)[i] ?? 100}
        <div class="vcol" class:play={playStep === i} class:beat={i % 4 === 0} class:rest={v === 0}>
          <i style:height={`${Math.max(v === 0 ? 0 : 4, (v / 127) * 100)}%`} class:accent={v >= 110}></i>
        </div>
      {/each}
    </div>

    <span class="rl">Repeats</span>
    <div class="cells" data-row="repeats">
      {#each steps as i (i)}
        {@const n = rowOf('ratchetPattern', i, 1)}
        <button type="button" class="ctl cell" class:set={n > 1} class:play={playStep === i} data-step={i}
                title={`Step ${i + 1}: ${n} ${n === 1 ? 'hit' : 'hits'} — click for more`}
                onclick={() => cycle('repeats', i, nextRepeats(n))}>
          <span class="dots">{#each Array(n) as _, k (k)}<i></i>{/each}</span>
        </button>
      {/each}
    </div>

    <span class="rl">Tie</span>
    <div class="cells" data-row="tie">
      {#each steps as i (i)}
        {@const t = rowOf('tiePattern', i, 0)}
        <button type="button" class="ctl cell" class:set={t === 1} class:play={playStep === i} data-step={i}
                title={`Step ${i + 1}: ${t ? 'held into the next step' : 'plays its gate'}`}
                onclick={() => cycle('tie', i, t ? 0 : 1)}>{t ? '⁀' : ''}</button>
      {/each}
    </div>

    <span class="rl">Octave</span>
    <div class="cells" data-row="octave">
      {#each steps as i (i)}
        {@const o = rowOf('octavePattern', i, 0)}
        <button type="button" class="ctl cell" class:set={o !== 0} class:play={playStep === i} data-step={i}
                title={`Step ${i + 1}: ${o === 0 ? 'no jump' : `${o > 0 ? '+' : ''}${o} octave`}`}
                onclick={() => cycle('octave', i, nextOctave(o))}>{o === 0 ? '·' : o > 0 ? `+${o}` : o}</button>
      {/each}
    </div>

    <span class="rl">Chance</span>
    <div class="cells" data-row="chance">
      {#each steps as i (i)}
        {@const c = rowOf('chancePattern', i, 100)}
        <button type="button" class="ctl cell" class:set={c < 100} class:play={playStep === i} data-step={i}
                title={`Step ${i + 1}: plays ${c}% of the time`}
                onclick={() => cycle('chance', i, nextChance(c))}>{c < 100 ? c : ''}</button>
      {/each}
    </div>
  </div>
</div>

<style>
  .types{display:grid;grid-template-columns:repeat(var(--steps),minmax(0,1fr));gap:2px}
  .keynames { position: relative; height: 188px; font-size: 12px; }
  .keynames small { position: absolute; right: 0; font-size: 12px; line-height: 1; transform: translateY(-50%); }

  /* Wide and short: the modes, the numbers and the lane stand side by side, so all of it is in
     the dock without scrolling. In a narrow dock they wrap. */
  .editor { display: flex; flex-wrap: wrap; align-items: flex-start; gap: 14px 26px; width: 100%; }
  .fields { display: flex; flex-direction: column; gap: 9px; flex: 1 1 440px; max-width: 610px; }
  .grid { display: grid; grid-template-columns: repeat(auto-fill, 92px); gap: 7px 11px; }
  .grid :global(.scrub), .grid select { width: 92px; min-height: 32px; font-size: 13px; }
  .fields .row { gap: 12px; }
  .row { display: flex; gap: 14px; flex-wrap: wrap; align-items: flex-end; }
  .mf { display: flex; flex-direction: column; gap: 4px; align-items: flex-start; }
  .lbl, .rl { font-size: 12px; line-height: 15px; color: var(--host-text-dim, #8d99a5); }

  .modes { display: grid; grid-template-columns: repeat(5, 88px); gap: 5px; }
  .mode { display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 3px; height: 50px; padding: 4px; cursor: pointer;
          font: 500 13px var(--host-font, sans-serif); color: var(--host-text-soft, #aab5be);
          background: var(--host-surface-raised, #20272e); border: 1px solid var(--host-line-soft, #2c353e); border-radius: 4px; }
  .mode svg { width: 34px; height: 18px; }
  .mode svg rect { fill: currentColor; }
  .mode:hover { border-color: var(--host-line-strong, #526170); }
  .mode[aria-pressed='true'] { background: var(--host-accent-surface, #243746); color: var(--host-accent-strong, #79b9ee); border-color: var(--host-accent, #5b9bd5); }

  .lane { display: grid; grid-template-columns: 74px minmax(0, 1fr); gap: 3px 8px; align-items: center; flex: 1 1 560px; max-width: 760px; }
  .rl { display: flex; flex-direction: column; gap: 2px; }
  .rl small { font-size: 12px; color: var(--host-text-faint, #65717c); }
  .cells, .vel, .melody { display: grid; grid-template-columns: repeat(var(--steps), minmax(0, 1fr)); gap: 2px; }
  .vel, .melody { touch-action: none; cursor: crosshair; user-select: none; }
  .vcol { height: 48px; display: flex; align-items: flex-end; padding: 2px; box-sizing: border-box;
          background: var(--host-field, #12171b); border: 1px solid var(--host-line-soft, #2c353e); border-radius: 3px; }
  .vcol i { display: block; width: 100%; border-radius: 2px; background: var(--host-accent, #5b9bd5); }
  .vcol i.accent { background: #ff9408; }
  .vel.unset .vcol i { opacity: .35; }
  .vcol.rest { background: repeating-linear-gradient(135deg, var(--host-field, #12171b) 0 4px, #1a2026 4px 8px); }
  .mcol { display: grid; grid-template-rows: repeat(var(--rows), 1fr); gap: 1px; height: calc(var(--rows) * 7px + 20px); }
  .mcol i { background: var(--host-field, #12171b); border-radius: 1px; }
  .mcol i.ground { background: #1d2a34; }
  .mcol i.on { background: var(--host-accent-strong, #79b9ee); }
  .beat.vcol, .beat.mcol { border-color: var(--host-line, #3b4652); }
  .cell { min-width: 0; height: 22px; padding: 0; cursor: pointer; display: grid; place-items: center;
          font: 600 12px var(--host-font-mono, monospace); color: var(--host-text-soft, #aab5be);
          background: var(--host-field, #12171b); border: 1px solid var(--host-line-soft, #2c353e); border-radius: 3px; }
  .cell.set { background: var(--host-accent-surface, #243746); color: var(--host-accent-strong, #79b9ee); border-color: #35536b; }
  .cell:hover { border-color: var(--host-line-strong, #526170); }
  .play { box-shadow: 0 0 0 2px var(--host-active, #58a879); }
  .dots { display: flex; gap: 2px; }
  .dots i { width: 4px; height: 4px; border-radius: 50%; background: currentColor; display: block; }
  .rows-mode { display: inline-flex; gap: 2px; margin-top: 3px; }
  .rows-mode button { font: 500 12px var(--host-font, sans-serif); padding: 1px 5px; border-radius: 3px; cursor: pointer;
                      color: var(--host-text-soft, #aab5be); background: var(--host-field, #12171b); border: 1px solid var(--host-line-soft, #2c353e); }
  .rows-mode button[aria-pressed='true'] { color: var(--host-accent-strong, #79b9ee); border-color: var(--host-accent, #5b9bd5); }
</style>
