<script>
  // Panic — a button face. Deliberately styled like the emergency control it is:
  // red-bordered, high-contrast label, and it flashes when fired so you can see
  // it went out even though the result (silence) is invisible. Visual only; the
  // sending lives in the preview surface. The flash arrives via Panic.__flash.
  //
  // Its motion (utils/panicMotion.js; the Components showcase's Panic), drawn here and never sent: hazard
  // stripes running round the border, a beacon glowing, a tick for each channel it reaches; a shockwave
  // as it fires, the channels lit one after another, a tick and "sent" after; and a fire drill pressing it
  // by itself, a real press taking it over. Only in Preview and the player (`live`), in one group (`pnm`).
  import { onDestroy, untrack } from 'svelte';
  import { panicConfig, panicLabel, panicSummary, panicGeometry, panicScope, panicChannel } from '../utils/panicLayout.js';
  import {
    SHOCK_MS, SWEEP_MS, SENT_MS, FLASH_MS, panicMotionOf, drillAt, demoPlays, hazardOffset, beaconAt, scopeOf, shockAt, sweepAt, flashAt,
    sentAt,
  } from '../utils/panicMotion.js';

  let { control = null, width = 0, height = 0, live = false } = $props();

  const PAD = 6;
  function css(hex, fallback = 'rgba(255,255,255,0.9)') {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      const a = parseInt(s.slice(0, 2), 16) / 255;
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${a})`;
    }
    if (/^[0-9a-fA-F]{6}$/.test(s)) return `rgba(${parseInt(s.slice(0, 2), 16)},${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},1)`;
    return fallback;
  }

  let cfg = $derived(panicConfig(control));
  let geom = $derived(panicGeometry(width, height, PAD));
  let realFlash = $derived(cfg.__flash === true);

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(panicMotionOf(cfg));
  let shows = $derived(live);                                   // information: the scope
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn || (fxLive && (motion.hazard || motion.beacon));
  function kick(ms) {
    until = Math.max(until, nowMs() + ms);
    if (frame || typeof requestAnimationFrame !== 'function') return;
    frame = requestAnimationFrame(tick);
  }
  function tick() {
    frame = 0;
    now = nowMs();
    if (now < until || untrack(runsOn)) frame = requestAnimationFrame(tick);
  }
  onDestroy(() => { if (frame && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(frame); });
  $effect(() => { if (runsOn()) untrack(() => kick(16)); });
  const demoSince = nowMs();
  let releasedAt = $state(-1);
  let wasHeld = false;
  $effect(() => {
    const h = realFlash;
    untrack(() => {
      if (wasHeld && !h) { releasedAt = nowMs(); kick(16); }
      wasHeld = h;
    });
  });
  let demoPlaying = $derived(demoOn && demoPlays(now, releasedAt, realFlash));
  let drill = $derived(demoPlaying ? drillAt(now - demoSince) : null);
  // The button as drawn: flashing as it fires, for real or in the drill.
  let flashing = $derived(realFlash || (drill !== null && drill.lastPress >= 0 && now - demoSince - drill.lastPress < FLASH_MS));
  // Presses as they come, for the shockwave, the sweep and the tick.
  let firedAt = $state(-1);
  let wasFlashing = false;
  $effect(() => {
    const f = flashing;
    untrack(() => {
      if (f && !wasFlashing && fxLive) { firedAt = nowMs(); kick(Math.max(SHOCK_MS, SWEEP_MS + 240, SENT_MS)); }
      wasFlashing = f;
    });
  });
  let reach = $derived(scopeOf(panicScope(control), panicChannel(control)));

  let faceCss = $derived(css(cfg.faceColour, 'rgba(42,20,22,1)'));
  let borderCss = $derived(css(cfg.borderColour, 'rgba(224,92,92,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(242,201,76,1)'));
  let flashCss = $derived(css(cfg.flashColour, 'rgba(224,92,92,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  let showSummary = $derived(cfg.showSummary !== false && geom.h >= 34);
  let labelSize = $derived(Math.max(10, Math.min(18, geom.h * (showSummary ? 0.36 : 0.46))));
</script>

<!-- data-pn-*: the Drill playing, a real press, for the checks to read. -->
<svg class="panic" data-pn-demo={demoPlaying ? motion.demo : ''} data-pn-held={realFlash ? '1' : '0'} data-pn-fired={flashing ? '1' : '0'} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  {#if shows}
    <g class="pnm-under">
      {#if fxLive && motion.beacon}
        {@const b = beaconAt(now)}
        <rect class="pnm-beacon" x={geom.x - 4} y={geom.y - 4} width={geom.w + 8} height={geom.h + 8} rx="11" fill="none" stroke={borderCss} stroke-width="4" stroke-opacity={(0.15 + 0.55 * b).toFixed(3)} />
      {/if}
      {#if fxLive && motion.shockwave}
        {@const k = shockAt(now - firedAt)}
        {#if k}
          {@const g = 3 + 18 * k.grow}
          <rect class="pnm-shock" x={geom.x - g} y={geom.y - g} width={geom.w + 2 * g} height={geom.h + 2 * g} rx={7 + g} fill="none" stroke={flashCss} stroke-width="2.5" stroke-opacity={k.a.toFixed(3)} />
        {/if}
      {/if}
    </g>
  {/if}

  {#if flashing}
    <rect x={geom.x - 3} y={geom.y - 3} width={geom.w + 6} height={geom.h + 6} rx="10" fill={flashCss} opacity="0.35" />
  {/if}
  <rect x={geom.x} y={geom.y} width={geom.w} height={geom.h} rx="7"
        fill={flashing ? flashCss : faceCss}
        stroke={borderCss} stroke-width={flashing ? 2.5 : 1.5} />
  <text x={width / 2} y={geom.y + (showSummary ? geom.h * 0.44 : geom.h / 2 + labelSize * 0.35)}
        font-size={labelSize} fill={flashing ? '#fff' : labelCss}
        text-anchor="middle" style="font-weight:800; letter-spacing:1px">{panicLabel(control)}</text>
  {#if showSummary}
    <text x={width / 2} y={geom.y + geom.h - 8} font-size="8.5"
          fill={flashing ? 'rgba(255,255,255,0.85)' : borderCss} text-anchor="middle" opacity="0.85">
      {panicSummary(control)}
    </text>
  {/if}

  {#if shows}
    <g class="pnm">
      {#if fxLive && motion.hazard}
        <!-- Hazard tape: two dashed borders, the stripes running round. -->
        {@const off = hazardOffset(now) * 16}
        <rect class="pnm-hazard" x={geom.x + 1.5} y={geom.y + 1.5} width={geom.w - 3} height={geom.h - 3} rx="6" fill="none" stroke={labelCss} stroke-width="3" stroke-dasharray="8 8" stroke-dashoffset={(-off).toFixed(2)} stroke-opacity="0.9" />
      {/if}
      {#if motion.scopeTicks || (fxLive && motion.channelSweep && sweepAt(now - firedAt) >= 0)}
        {@const sweep = fxLive && motion.channelSweep ? sweepAt(now - firedAt) : -1}
        {@const span = Math.max(16, geom.w - 24)}
        {#each reach as on, i (i)}
          {@const lit = sweep >= 0 ? on && i < sweep : on}
          {#if motion.scopeTicks || sweep >= 0}
            <rect class={`pnm-tick${lit ? ' pnm-tick-lit' : ''}`} x={(geom.x + 12 + (span * i) / 16).toFixed(2)} y={geom.y + 4} width={Math.max(2, span / 16 - 2).toFixed(2)} height="3" rx="1"
                  fill={lit ? (sweep >= 0 ? '#ffffff' : labelCss) : borderCss} fill-opacity={lit ? 1 : 0.25} />
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.sentTick}
        {@const a = sentAt(now - firedAt)}
        {#if a > 0}
          <text class="pnm-sent" x={geom.x + geom.w - 6} y={geom.y + 13} font-size="9" text-anchor="end" fill={labelCss} opacity={a.toFixed(3)} style="font-weight:800">✓ sent</text>
        {/if}
      {/if}
      {#if drill && drill.hand > 0}
        <!-- The Drill's hand, coming down on the button. -->
        <circle class="pnm-hand" cx={width / 2} cy={geom.y + geom.h * 0.55} r={(10 + 22 * (1 - drill.hand)).toFixed(2)} fill="none" stroke="rgba(255,255,255,0.9)" stroke-width="1.5" stroke-dasharray={drill.pressing ? '' : '4 3'} />
      {/if}
    </g>
  {/if}
</svg>

<style>
  .panic { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
