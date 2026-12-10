<script>
  // Mod Matrix — a modulation routing grid: source rows × destination columns,
  // each cell a bipolar/unipolar amount shown as a centre-bar, fill or dot.
  // Visual only; cell dragging is driven by the preview surface, which shares
  // matrixLayout geometry so hit-tests line up. Live drag amounts arrive via
  // Matrix.__amounts (injected by the surface).
  //
  // Its motion (utils/matrixMotion.js; the Components showcase's Matrix), drawn here and never sent: a
  // pulse travelling each route, along its source's row to the cell and up to its destination; each
  // cell glowing by its depth; each source's name pulsing; under each destination, how much reaches it;
  // the amount thrown up as a hand lets go of a cell; the cell, its row and its column lit while held; a
  // cell set from outside flashing; and a Demo that moves the amounts by itself in Preview
  // (`__testSignals`: never in a plug-in), a hand taking it over. Only in Preview and the player
  // (`live`). Divs, as the rest of the matrix is, each layer with a class of its own (mxm-): the
  // behaviour checks count the mx- cells, bars, fills, dots, zero lines and values, and expect no svg.
  import { onDestroy, untrack } from 'svelte';
  import {
    matrixMotionOf, demoAmountsAt, demoPlays, patchHandAt, advancePulses, routePoint, glowOf, sourcePulseAt, destinationSums,
    jumpsBetween, flashAt, thrownAt, amountText, THROW_MS, FLASH_MS,
  } from '../utils/matrixMotion.js';
  import {
    matrixConfig, matrixRows, matrixCols, matrixAmounts,
    matrixGeometry, matrixCellRect, matrixIndex,
  } from '../utils/matrixLayout.js';

  let { control = null, width = 0, height = 0, activeCell = null, live = false } = $props();

  function css(hex, fallback = 'rgba(255,255,255,0.9)') {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      const a = parseInt(s.slice(0, 2), 16) / 255;
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${a})`;
    }
    if (/^[0-9a-fA-F]{6}$/.test(s)) return `rgba(${parseInt(s.slice(0, 2), 16)},${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},1)`;
    return fallback;
  }
  function n(v, f = 0) { const x = Number(v); return Number.isFinite(x) ? x : f; }

  let cfg = $derived(matrixConfig(control));
  let rows = $derived(matrixRows(control));
  let cols = $derived(matrixCols(control));
  let geom = $derived(matrixGeometry(width, height, control));
  let realAmounts = $derived(Array.isArray(cfg.__amounts) ? cfg.__amounts : matrixAmounts(control));
  let held = $derived(Array.isArray(cfg.__amounts));
  let bipolar = $derived(cfg.bipolar !== false);

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(matrixMotionOf(cfg));
  let shows = $derived(live);                                   // information: the glow, the sums
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn || (fxLive && (motion.routePulse || motion.sourcePulse));
  function kick(ms) {
    until = Math.max(until, nowMs() + ms);
    if (frame || typeof requestAnimationFrame !== 'function') return;
    frame = requestAnimationFrame(tick);
  }
  let pulses = $state.raw([]);               // each route's pulse along its path (0..1), carried frame to frame
  function tick() {
    frame = 0;
    const t = nowMs();
    // Capped, so a tab put away and brought back does not throw every pulse a long way on.
    if (fxLive && motion.routePulse) pulses = advancePulses(pulses, Math.min(100, t - now), amounts);
    now = t;
    if (now < until || untrack(runsOn)) frame = requestAnimationFrame(tick);
  }
  onDestroy(() => { if (frame && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(frame); });
  $effect(() => { if (runsOn()) untrack(() => kick(16)); });

  // The amounts drawn: the Demo's, while no hand holds a cell and for a while after, or the real ones.
  const demoSince = nowMs();
  let releasedAt = $state(-1);
  let thrown = $state.raw(null);            // { text, idx, at }: a value a hand let go of
  let wasHeld = false;
  let heldAmounts = [];
  $effect(() => {
    const h = held;
    const a = realAmounts;
    untrack(() => {
      if (h) heldAmounts = a;
      if (wasHeld && !h) {
        releasedAt = nowMs();
        if (fxLive && motion.valueThrown && activeCell) {
          const idx = matrixIndex(activeCell.r, activeCell.c, cols.length);
          thrown = { text: amountText(n(heldAmounts[idx], 0)), idx, at: releasedAt };
          kick(THROW_MS);
        }
        kick(16);
      }
      wasHeld = h;
    });
  });
  let demoPlaying = $derived(demoOn && demoPlays(now, releasedAt, held));
  // The Patch demo's hand, drawn as a hand would be: the cell it holds, the value it lets go of.
  let demoHand = $derived(demoPlaying && motion.demo === 'patch'
    ? { ...patchHandAt(now - demoSince, rows.length, cols.length, { bipolar }), cols: cols.length }
    : null);
  let amounts = $derived(demoPlaying
    ? demoAmountsAt(motion.demo, now - demoSince, matrixAmounts(control), rows.length, cols.length, { bipolar })
    : realAmounts);
  // The cell under a hand, a person's or the Demo's: the halo's, and where a value is thrown from.
  let haloCell = $derived(held && activeCell ? activeCell
    : demoHand?.holding ? { r: Math.floor(demoHand.idx / Math.max(1, demoHand.cols)), c: demoHand.idx % Math.max(1, demoHand.cols) }
      : null);
  let thrownNow = $derived.by(() => {
    if (!fxLive || !motion.valueThrown) return null;
    if (demoHand && demoHand.sinceLetGo >= 0) {
      const t = thrownAt(demoHand.sinceLetGo);
      return t ? { ...t, idx: demoHand.idx, text: amountText(demoHand.target) } : null;
    }
    if (!thrown) return null;
    const t = thrownAt(now - thrown.at);
    return t ? { ...t, idx: thrown.idx, text: thrown.text } : null;
  });

  // A cell set from outside (a script, the synth): a jump, not a drag, a sweep or the Demo's hand.
  let flashes = $state.raw(new Map());      // cell index -> when
  let lastAmounts = untrack(() => amounts.slice());
  $effect(() => {
    const a = amounts;
    untrack(() => {
      if (fxLive && motion.changeFlash && !held && !demoPlaying) {
        const jumps = jumpsBetween(lastAmounts, a);
        if (jumps.length) {
          const t = nowMs();
          const next = new Map(flashes);
          for (const i of jumps) next.set(i, t);
          flashes = next;
          kick(FLASH_MS);
        }
      }
      lastAmounts = a.slice();
    });
  });
  let style = $derived(String(cfg.cellStyle ?? 'bar'));

  let cellBg = $derived(css(cfg.cellBg, 'rgba(22,22,22,1)'));
  let gridCss = $derived(css(cfg.gridColour, 'rgba(255,255,255,0.13)'));
  let posCss = $derived(css(cfg.posColour, 'rgba(57,217,138,1)'));
  let negCss = $derived(css(cfg.negColour, 'rgba(235,87,87,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));
  let activeCss = $derived(css(cfg.activeColour, 'rgba(255,255,255,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(7, Math.min(n(font?.size, 11), geom.headerH - 6 || 11)));

  // Cell descriptors (rect + amount + visual geometry) for the template.
  let cells = $derived.by(() => {
    const out = [];
    for (let r = 0; r < rows.length; r += 1) {
      for (let c = 0; c < cols.length; c += 1) {
        const rect = matrixCellRect(r, c, geom);
        const amt = Math.max(-1, Math.min(1, n(amounts[matrixIndex(r, c, cols.length)], 0)));
        const colour = amt >= 0 ? posCss : negCss;
        const pad = Math.min(4, rect.w * 0.14, rect.h * 0.14);
        out.push({ r, c, rect, amt, colour, pad, active: activeCell && activeCell.r === r && activeCell.c === c });
      }
    }
    return out;
  });
</script>

<!-- data-mx-*: whether the Demo moves the amounts and whether a hand holds a cell, for the checks to read. -->
<div data-mx-demo={demoPlaying ? '1' : '0'} data-mx-held={held ? '1' : '0'} class="matrix" style={`width:${width}px; height:${height}px; font-family:${fontFamily};`}>
  {#if cfg.showLabels !== false}
    {#each cols as label, c (`c${c}`)}
      <div class="mx-col-label" style={`left:${geom.gridX0 + c * geom.cellW}px; top:0; width:${geom.cellW}px; height:${geom.headerH}px; color:${labelCss}; font-size:${labelSize}px;`}>{label}</div>
    {/each}
    {#each rows as label, r (`r${r}`)}
      <div class="mx-row-label" style={`left:0; top:${geom.gridY0 + r * geom.cellH}px; width:${geom.headerW}px; height:${geom.cellH}px; color:${labelCss}; font-size:${labelSize}px;`}>{label}</div>
    {/each}
  {/if}

  {#each cells as cell (`${cell.r}_${cell.c}`)}
    <div class="mx-cell" class:active={cell.active}
         style={`left:${cell.rect.x}px; top:${cell.rect.y}px; width:${cell.rect.w}px; height:${cell.rect.h}px; background:${cellBg}; box-shadow: inset 0 0 0 1px ${cell.active ? activeCss : gridCss};`}>
      {#if style === 'fill'}
        <div class="mx-fill" style={`background:${cell.colour}; opacity:${Math.abs(cell.amt).toFixed(3)};`}></div>
      {:else if style === 'dot'}
        {@const r = Math.max(0, Math.abs(cell.amt) * (Math.min(cell.rect.w, cell.rect.h) / 2 - cell.pad))}
        <div class="mx-dot" style={`width:${r * 2}px; height:${r * 2}px; background:${cell.colour};`}></div>
      {:else}
        {#if bipolar}
          <div class="mx-zero" style={`background:${gridCss};`}></div>
          <div class="mx-bar" style={`background:${cell.colour}; left:${cell.pad}px; right:${cell.pad}px; height:${(Math.abs(cell.amt) * (cell.rect.h / 2 - cell.pad)).toFixed(2)}px; ${cell.amt >= 0 ? `bottom:50%` : `top:50%`};`}></div>
        {:else}
          <div class="mx-bar" style={`background:${cell.colour}; left:${cell.pad}px; right:${cell.pad}px; bottom:${cell.pad}px; height:${(Math.abs(cell.amt) * (cell.rect.h - cell.pad * 2)).toFixed(2)}px;`}></div>
        {/if}
      {/if}
      {#if cfg.showValues === true && cell.amt !== 0}
        <div class="mx-val" style={`color:${activeCss}; font-size:${Math.max(7, labelSize - 1)}px;`}>{cell.amt.toFixed(2)}</div>
      {/if}
    </div>
  {/each}

  {#if shows && motion.cellGlow}
    {#each cells as cell (`g${cell.r}_${cell.c}`)}
      {@const g = glowOf(cell.amt)}
      {#if g > 0.02}
        <div class="mxm-glow" style={`left:${cell.rect.x}px; top:${cell.rect.y}px; width:${cell.rect.w}px; height:${cell.rect.h}px; box-shadow: inset 0 0 ${(4 + 10 * g).toFixed(1)}px ${cell.colour}, 0 0 ${(2 + 6 * g).toFixed(1)}px ${cell.colour}; opacity:${(0.35 + 0.65 * g).toFixed(3)};`}></div>
      {/if}
    {/each}
  {/if}
  {#if fxLive && motion.activeHalo && haloCell}
    {@const rect = matrixCellRect(haloCell.r, haloCell.c, geom)}
    <!-- The cell held, and its row and its column lit to their source and destination. -->
    <div class="mxm-band" style={`left:0; top:${rect.y}px; width:${rect.x + rect.w}px; height:${rect.h}px; background:${activeCss}; opacity:0.08;`}></div>
    <div class="mxm-band" style={`left:${rect.x}px; top:0; width:${rect.w}px; height:${rect.y + rect.h}px; background:${activeCss}; opacity:0.08;`}></div>
    <div class="mxm-halo" style={`left:${rect.x}px; top:${rect.y}px; width:${rect.w}px; height:${rect.h}px; box-shadow: 0 0 0 2px ${activeCss}, 0 0 10px ${activeCss};`}></div>
  {/if}
  {#if fxLive && motion.changeFlash}
    {#each [...flashes] as [i, at] (i)}
      {@const f = flashAt(now - at)}
      {#if f > 0.01}
        {@const rect = matrixCellRect(Math.floor(i / Math.max(1, cols.length)), i % Math.max(1, cols.length), geom)}
        <div class="mxm-flash" style={`left:${rect.x}px; top:${rect.y}px; width:${rect.w}px; height:${rect.h}px; background:#ffffff; opacity:${(0.8 * f).toFixed(3)};`}></div>
      {/if}
    {/each}
  {/if}
  {#if shows && motion.destinationSum && geom.headerH > 0}
    {#each destinationSums(amounts, rows.length, cols.length, bipolar) as sum, c (`d${c}`)}
      {@const w = Math.abs(sum) * (geom.cellW - 6)}
      <div class="mxm-dest" data-sum={sum.toFixed(3)} style={`left:${geom.gridX0 + c * geom.cellW + (geom.cellW - w) / 2}px; top:${geom.headerH - 3}px; width:${w.toFixed(2)}px; height:2px; background:${sum >= 0 ? posCss : negCss};`}></div>
    {/each}
  {/if}
  {#if fxLive && motion.sourcePulse}
    {#each rows as label, r (`s${r}`)}
      {@const p = sourcePulseAt(now, r)}
      <div class="mxm-source" style={`left:3px; top:${geom.gridY0 + r * geom.cellH + geom.cellH / 2 - 3}px; width:6px; height:6px; background:${posCss}; opacity:${(0.25 + 0.75 * p).toFixed(3)}; transform: scale(${(0.7 + 0.5 * p).toFixed(3)});`}></div>
    {/each}
  {/if}
  {#if fxLive && motion.routePulse}
    {#each cells as cell, i (`p${cell.r}_${cell.c}`)}
      {@const at = Math.abs(cell.amt) >= 0.02 && Number.isFinite(pulses[i]) ? pulses[i] : null}
      {#if at !== null}
        {@const pt = routePoint(at, { x0: geom.gridX0, rowY: cell.rect.y + cell.rect.h / 2, cellX: cell.rect.x + cell.rect.w / 2, cellY: cell.rect.y + cell.rect.h / 2, y0: geom.gridY0 })}
        <div class="mxm-pulse" style={`left:${(pt.x - 3).toFixed(2)}px; top:${(pt.y - 3).toFixed(2)}px; width:6px; height:6px; background:${cell.colour}; box-shadow: 0 0 6px ${cell.colour};`}></div>
      {/if}
    {/each}
  {/if}
  {#if thrownNow}
    {@const t = thrownNow}
    {@const rect = matrixCellRect(Math.floor(t.idx / Math.max(1, cols.length)), t.idx % Math.max(1, cols.length), geom)}
    <div class="mxm-thrown" style={`left:${rect.x}px; top:${(rect.y + rect.h / 2 - 10 + t.dy).toFixed(2)}px; width:${rect.w}px; color:${activeCss}; opacity:${t.a.toFixed(3)}; font-size:${Math.max(12, labelSize + 3)}px;`}>{t.text}</div>
  {/if}
</div>

<style>
  .matrix { position: absolute; inset: 0; box-sizing: border-box; pointer-events: none; overflow: hidden; }
  .mx-col-label, .mx-row-label {
    position: absolute; display: flex; align-items: center; box-sizing: border-box;
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
  }
  .mx-col-label { justify-content: center; padding: 0 2px; }
  .mx-row-label { justify-content: flex-end; padding: 0 5px 0 2px; }
  .mx-cell { position: absolute; box-sizing: border-box; overflow: hidden; }
  .mx-cell.active { z-index: 1; }
  .mx-fill { position: absolute; inset: 0; }
  .mx-dot { position: absolute; left: 50%; top: 50%; transform: translate(-50%, -50%); border-radius: 50%; }
  .mx-bar { position: absolute; border-radius: 1px; }
  .mx-zero { position: absolute; left: 0; right: 0; top: 50%; height: 1px; transform: translateY(-0.5px); }
  .mx-val { position: absolute; right: 2px; bottom: 1px; font-variant-numeric: tabular-nums; text-shadow: 0 1px 1px rgba(0,0,0,0.7); }
  .mxm-glow, .mxm-band, .mxm-halo, .mxm-flash, .mxm-dest, .mxm-pulse, .mxm-source, .mxm-thrown { position: absolute; box-sizing: border-box; }
  .mxm-glow, .mxm-halo { border-radius: 2px; z-index: 2; }
  .mxm-pulse, .mxm-source { border-radius: 50%; z-index: 3; }
  .mxm-dest { border-radius: 1px; }
  .mxm-thrown { text-align: center; font-weight: 700; font-variant-numeric: tabular-nums; text-shadow: 0 1px 2px rgba(0,0,0,0.8); z-index: 4; }
</style>
