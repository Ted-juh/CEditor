<script>
  // Setlist — a list, because a setlist that isn't drawn as a list is a puzzle.
  // The current scene is highlighted and kept in view with something after it,
  // so you can see what is coming. Visual only; the stepping, the footswitch and
  // the recall live in the preview surface, which shares this geometry (pad = 8).
  //
  // Its motion (utils/setlistMotion.js; the Components showcase's Setlist), drawn here and never sent:
  // the highlight sliding to the new scene, the new one flashing, its name thrown up, the header's lamp
  // flaring; the scene up next lit, a bar of how far through the set, a dot beating at the scene's tempo;
  // and a Demo that moves the setlist drawn, a hand clicking a row taking it over. Only in Preview and the
  // player (`live`), in one group (`slm`).
  import { onDestroy, untrack } from 'svelte';
  import {
    SLIDE_MS, FLASH_MS, THROW_MS, LAMP_MS, setlistMotionOf, stepDemoAt, jumpDemoAt, demoPlays, slideY, flashAt, thrownAt,
    nextIndex, progressOf, upNextPulse, beatAt,
  } from '../utils/setlistMotion.js';
  import {
    setlistConfig, setlistScenes, setlistIndex, setlistCount, setlistGeometry,
    visibleRange, rowRect, currentScene, setlistWraps,
  } from '../utils/setlistLayout.js';

  let { control = null, width = 0, height = 0, tone = (colour) => colour, live = false } = $props();

  const PAD = 8;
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

  let cfg = $derived(setlistConfig(control));
  let scenes = $derived(setlistScenes(control));
  let count = $derived(setlistCount(control));

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(setlistMotionOf(cfg));
  let shows = $derived(live);                                   // information: up next, the progress
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  let held = $derived(cfg.__held === true);
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn || (fxLive && (motion.upNext || motion.tempoPulse));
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
  const demoStart = untrack(() => Math.max(0, setlistIndex(control)));
  let releasedAt = $state(-1);
  let wasHeld = false;
  $effect(() => {
    const h = held;
    untrack(() => {
      if (wasHeld && !h) { releasedAt = nowMs(); kick(16); }
      wasHeld = h;
    });
  });
  let demoPlaying = $derived(demoOn && count > 0 && demoPlays(now, releasedAt, held));
  let stepDemo = $derived(demoPlaying && motion.demo === 'step' ? stepDemoAt(now - demoSince, count, demoStart) : null);
  let jumpDemo = $derived(demoPlaying && motion.demo === 'jump' ? jumpDemoAt(now - demoSince, count, demoStart) : null);
  // The scene as drawn: where the Demo has the setlist, else where it is.
  let index = $derived(stepDemo ? stepDemo.index : jumpDemo ? jumpDemo.index : setlistIndex(control));
  let showHeader = $derived(cfg.showHeader !== false);
  let headerH = $derived(showHeader ? 20 : 0);
  let rowH = $derived(Math.max(12, Math.round(n(cfg.rowHeight, 18))));
  let geom = $derived(setlistGeometry(width, height, count, PAD, headerH, rowH));
  let range = $derived(visibleRange(geom, Math.max(0, index)));

  let faceCss = $derived(css(cfg.faceColour, 'rgba(20,20,32,1)'));
  let rowCss = $derived(css(cfg.rowColour, 'rgba(32,32,44,1)'));
  let currentCss = $derived(css(cfg.currentColour, 'rgba(86,204,242,1)'));
  let textCss = $derived(css(cfg.textColour, 'rgba(232,232,238,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  let rows = $derived.by(() => {
    const out = [];
    for (let i = range.first; i <= range.last && i < count; i += 1) {
      const s = scenes[i];
      if (!s) continue;
      out.push({
        i, scene: s, rect: rowRect(geom, i, range.first),
        current: i === index,
        // The program number is worth showing: "which patch does this song
        // select" is the question a setlist exists to answer.
        badge: s.program === null ? '' : `PC ${s.program}`,
        tempo: s.bpm === null ? '' : `${Math.round(s.bpm)}`,
      });
    }
    return out;
  });

  let cur = $derived(index >= 0 ? scenes[index] ?? null : currentScene(control));
  let posLabel = $derived(count ? `${index + 1}/${count}` : 'empty');
  let footLabel = $derived(cfg.footEnabled === false ? '' : `⌁ CC ${Math.round(n(cfg.footCc, 64))}`);
  let overflowLabel = $derived([
    range.first > 0 ? `▲${range.first}` : '',
    range.last < count - 1 ? `▼${count - 1 - range.last}` : '',
    footLabel,
  ].filter(Boolean).join(' · '));

  // The scene as it changes: when, and from which row (its y, as drawn before the change).
  let changedAt = $state(-1);
  let fromY = $state(0);
  let lastIndex = null;
  let lastY = 0;
  $effect(() => {
    const i = index;
    const y = rowRect(geom, Math.max(0, i), range.first).y;
    untrack(() => {
      if (lastIndex !== null && i !== lastIndex && fxLive && (motion.slide || motion.changeFlash || motion.nameThrown || motion.changeLamp)) {
        changedAt = nowMs();
        fromY = lastY;
        kick(Math.max(SLIDE_MS, FLASH_MS, THROW_MS, LAMP_MS));
      }
      lastIndex = i;
      lastY = y;
    });
  });
  let curRow = $derived(rows.find((r) => r.current) ?? null);
  let nextRow = $derived.by(() => {
    if (!(shows && motion.upNext)) return null;
    const ni = nextIndex(index, count, setlistWraps(control));
    return ni < 0 ? null : rows.find((r) => r.i === ni) ?? null;
  });
</script>

<!-- data-sl-*: the Demo moving the setlist, a hand on it, the scene drawn, for the checks to read. -->
<svg class="setlist" data-sl-demo={demoPlaying ? motion.demo : ''} data-sl-held={held ? '1' : '0'} data-sl-index={index} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <rect x={PAD - 4} y={PAD - 4} width={Math.max(8, width - PAD * 2 + 8)} height={Math.max(8, height - PAD * 2 + 8)}
        rx="6" fill={faceCss} stroke={tone('rgba(42,42,54,1)')} />

  {#if showHeader}
    <circle cx={PAD + 3} cy={PAD + 5} r="3.5" fill={count ? currentCss : tone('rgba(90,90,100,1)')} />
    <text x={PAD + 12} y={PAD + 9} font-size="9.5" fill={labelCss} opacity="0.9">
      {posLabel}{cur ? ` · ${cur.name}` : ''}{setlistWraps(control) ? ' · loop' : ''}
    </text>
    <!-- how much is off-screen, in the header: a list that hides its length
         leaves you unable to tell whether you are near the end, and putting it
         on the rows themselves collides with the program badge -->
    <text x={width - PAD} y={PAD + 9} font-size="9" fill={labelCss} text-anchor="end" opacity="0.6">{overflowLabel}</text>
  {/if}

  {#if count === 0}
    <text x={width / 2} y={PAD + headerH + geom.h / 2} font-size="10" fill={labelCss}
          text-anchor="middle" opacity="0.45">no scenes yet</text>
  {/if}

  {#if shows}
    <g class="slm-under">
      {#if fxLive && motion.slide && curRow}
        {@const y = slideY(now - changedAt, fromY, curRow.rect.y)}
        {#if Math.abs(y - curRow.rect.y) > 0.5}
          <rect class="slm-slide" x={curRow.rect.x} y={y.toFixed(2)} width={curRow.rect.w} height={curRow.rect.h} rx="3" fill={currentCss} fill-opacity="0.55" />
        {/if}
      {/if}
    </g>
  {/if}

  {#each rows as r (r.scene.id)}
    <rect x={r.rect.x} y={r.rect.y} width={r.rect.w} height={r.rect.h} rx="3"
          fill={r.current ? currentCss : (r.scene.colour ? css(r.scene.colour, 'rgba(32,32,44,1)') : rowCss)}
          opacity={r.scene.enabled === false ? 0.3 : r.current ? 0.9 : 0.75} />
    <!-- the running number: on stage you count songs, not names -->
    <text x={r.rect.x + 6} y={r.rect.y + r.rect.h * 0.5 + 3.2} font-size="8.5"
          fill={r.current ? tone('rgba(10,10,16,0.75)') : labelCss} opacity="0.85">{r.i + 1}</text>
    <text x={r.rect.x + 22} y={r.rect.y + r.rect.h * 0.5 + 3.2} font-size="9.5"
          fill={r.current ? tone('rgba(10,10,16,1)') : textCss}
          text-decoration={r.scene.enabled === false ? 'line-through' : 'none'}>{r.scene.name}</text>
    {#if r.tempo}
      <text x={r.rect.x + r.rect.w - 46} y={r.rect.y + r.rect.h * 0.5 + 3.2} font-size="8"
            fill={r.current ? tone('rgba(10,10,16,0.75)') : labelCss} text-anchor="end" opacity="0.8">{r.tempo}</text>
    {/if}
    {#if r.badge}
      <text x={r.rect.x + r.rect.w - 6} y={r.rect.y + r.rect.h * 0.5 + 3.2} font-size="8"
            fill={r.current ? tone('rgba(10,10,16,0.75)') : labelCss} text-anchor="end" opacity="0.8">{r.badge}</text>
    {/if}
  {/each}

  {#if shows}
    <g class="slm">
      {#if nextRow}
        <rect class="slm-next" x={nextRow.rect.x + 0.5} y={nextRow.rect.y + 0.5} width={nextRow.rect.w - 1} height={nextRow.rect.h - 1} rx="3" fill="none"
              stroke={currentCss} stroke-width="1.2" stroke-opacity={fxLive ? (0.35 + 0.55 * upNextPulse(now)).toFixed(3) : '0.7'} />
      {/if}
      {#if motion.progress && count > 0}
        {@const pw = Math.max(0, width - PAD * 2)}
        <rect class="slm-progress-track" x={PAD} y={PAD + headerH - 5} width={pw} height="2" rx="1" fill={tone('rgba(255,255,255,0.12)')} />
        <rect class="slm-progress" x={PAD} y={PAD + headerH - 5} width={(pw * progressOf(index, count)).toFixed(2)} height="2" rx="1" fill={currentCss} />
      {/if}
      {#if fxLive && motion.tempoPulse && curRow && cur?.bpm > 0}
        {@const b = beatAt(now, cur.bpm)}
        <circle class="slm-beat" cx={curRow.rect.x + curRow.rect.w - (curRow.tempo ? 58 : 10)} cy={curRow.rect.y + curRow.rect.h / 2} r={(2 + 2.5 * b).toFixed(2)} fill={tone('rgba(10,10,16,0.85)')} fill-opacity={(0.35 + 0.65 * b).toFixed(3)} />
      {/if}
      {#if fxLive && motion.changeFlash && curRow}
        {@const f = flashAt(now - changedAt)}
        {#if f > 0}
          <rect class="slm-flash" x={curRow.rect.x - 1} y={curRow.rect.y - 1} width={curRow.rect.w + 2} height={curRow.rect.h + 2} rx="3.5" fill="#ffffff" fill-opacity={(0.7 * f).toFixed(3)} />
        {/if}
      {/if}
      {#if fxLive && motion.changeLamp && showHeader}
        {@const f = flashAt(now - changedAt, LAMP_MS)}
        {#if f > 0}
          <circle class="slm-lamp" cx={PAD + 3} cy={PAD + 5} r={(4 + 5 * f).toFixed(2)} fill={currentCss} fill-opacity={(0.6 * f).toFixed(3)} />
        {/if}
      {/if}
      {#if fxLive && motion.nameThrown && curRow && cur}
        {@const k = thrownAt(now - changedAt)}
        {#if k}
          <text class="slm-thrown" x={width / 2} y={(curRow.rect.y + curRow.rect.h / 2 + 4 + k.dy).toFixed(2)} font-size="14" fill={currentCss} text-anchor="middle" opacity={k.a.toFixed(3)}
                style="font-weight:800;paint-order:stroke" stroke={tone('rgba(8,8,12,0.85)')} stroke-width="3">{cur.name}</text>
        {/if}
      {/if}
      {#if stepDemo?.pressed}
        <!-- The Step demo's foot on the pedal: the footswitch's label lit as it is pressed. -->
        <rect class="slm-pedal" x={width - PAD - 50} y={PAD - 2} width="52" height="14" rx="7" fill={currentCss} fill-opacity="0.45" />
      {/if}
      {#if jumpDemo && jumpDemo.reach >= 0}
        {@const target = rows.find((r) => r.i === jumpDemo.reach)}
        {#if target}
          <!-- The Jump demo's hand, reaching for the row it will pick. -->
          <circle class="slm-hand" cx={target.rect.x + 30} cy={target.rect.y + target.rect.h / 2} r={Math.max(7, target.rect.h * 0.6)} fill="none" stroke={tone('rgba(255,255,255,0.9)')} stroke-width="1.5" />
        {/if}
      {/if}
    </g>
  {/if}

</svg>

<style>
  .setlist { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
