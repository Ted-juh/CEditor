<!--
  ScrollMotion.svelte — the Scroll area's motion (docs/design/component-presets.md, The Scroll area; the
  numbers are utils/scrollMotion.js): the content gliding to where the wheel or the bar takes it, springing
  back past an end, fading at an edge with more past it; the thumb lit while it scrolls, how far it has got
  in the corner, a chevron saying there is more.

  In Preview and the exported plug-in only (CanvasControl mounts it when the scroll area is live), and the
  Demo in Preview only (`demoAllowed`), never in a plug-in. Under reduced motion nothing moves: no glide, no
  spring, no Demo, the chevron still; the fade and the chevron still say there is more, the readout how far.

  Where the content is DRAWN is handed to CanvasControl (`drawnOffset`), which places the children and the
  thumb there, so nothing is sent: the session's position is the hand's (the wheel, the bar) or a binding's,
  and never written here. A hand on it takes the Demo over; two seconds after, it carries on from there.
-->
<script>
  import { onDestroy, untrack } from 'svelte';
  import { scrollGeometry, minScroll, maxScroll, thumbRect } from '../utils/scrollAreaLayout.js';
  import {
    glideStep, bounceAt, litAt, scrollPercent, edgesWithMore, fadeMask, browseStops, browseAt, driftAt, demoPlays,
    BOUNCE_MS, LIT_MS,
  } from '../utils/scrollMotion.js';

  let {
    motion,
    control = null,
    width = 0,
    height = 0,
    real = { x: 0, y: 0 },     // the position the session holds: the hand's, or a binding's
    fxLive = false,
    demoAllowed = false,
    accent = 'currentColor',
    ink = 'currentColor',
    drawnOffset = $bindable(null),
    fade = $bindable(''),
  } = $props();

  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
  let now = $state(nowMs());
  let host = $state(null);
  let held = $state(false);
  let releasedAt = $state(-1);

  let geom = $derived(scrollGeometry(width, height, control));
  let lo = $derived(minScroll(width, height, control));
  let hi = $derived(maxScroll(width, height, control));
  let axis = $derived(control?._children?.ScrollArea?.direction === 'horizontal' ? 'x' : 'y');
  let view = $derived(axis === 'x' ? geom.viewport.w : geom.viewport.h);

  // The content as drawn; where the Demo has it; the spring past an end; when it last moved.
  let drawn = $state(untrack(() => ({ x: real.x, y: real.y })));   // where it starts; it follows `real` below
  let bounceStart = $state(-1);
  let bounceDir = $state(0);
  let movedAt = $state(-1);
  let scrolled = $state(false);

  let demoOn = $derived(fxLive && demoAllowed && motion.demo !== 'off' && hi[axis] - lo[axis] > 0.5);
  let playing = $derived(demoOn && demoPlays(now, releasedAt, held));
  let demoSince = $state(nowMs());
  let from = $state(0);
  let wasPlaying = false;
  $effect(() => {
    const on = playing;
    untrack(() => {
      if (on && !wasPlaying) { from = drawn[axis]; demoSince = nowMs(); }
      wasPlaying = on;
    });
  });
  let stops = $derived(browseStops(lo[axis], hi[axis], view));
  let demoAt = $derived(!playing ? null
    : motion.demo === 'drift' ? driftAt(now - demoSince, lo[axis], hi[axis], from) : browseAt(now - demoSince, stops, from));
  // Browse arriving at an end pushes on it, as a hand paging on would: a Spring springs back there.
  let lastStop = null;
  $effect(() => {
    const at = motion.demo === 'browse' ? demoAt : null;
    untrack(() => {
      if (at != null && at !== lastStop && lastStop != null && motion.bounce && fxLive) {
        if (at >= hi[axis] - 0.5) { bounceStart = nowMs() + 160; bounceDir = 1; }
        else if (at <= lo[axis] + 0.5) { bounceStart = nowMs() + 160; bounceDir = -1; }
      }
      lastStop = at;
    });
  });

  // A hand: the wheel or a press anywhere on it holds the Demo; the position it sets is the session's.
  $effect(() => {
    if (!host || typeof window === 'undefined') return;
    const root = host.closest('.canvas-control') ?? host.parentElement;
    const down = (e) => { if (root?.contains(e.target)) held = true; };
    const up = () => { if (held) { held = false; releasedAt = nowMs(); } };
    const wheel = (e) => {
      if (!root?.contains(e.target)) return;
      releasedAt = nowMs();
      movedAt = nowMs();
      // Past an end the wheel pushes on: the content gives a little and springs back.
      const d = axis === 'x' ? (e.deltaX || e.deltaY) : e.deltaY;
      const at = real[axis];
      if (motion.bounce && fxLive && ((d > 0 && at >= hi[axis] - 0.5) || (d < 0 && at <= lo[axis] + 0.5))) {
        bounceStart = nowMs();
        bounceDir = d > 0 ? 1 : -1;
      }
      wake();
    };
    window.addEventListener('pointerdown', down, true);
    window.addEventListener('pointerup', up, true);
    window.addEventListener('pointercancel', up, true);
    window.addEventListener('wheel', wheel, { capture: true, passive: true });
    return () => {
      window.removeEventListener('pointerdown', down, true);
      window.removeEventListener('pointerup', up, true);
      window.removeEventListener('pointercancel', up, true);
      window.removeEventListener('wheel', wheel, { capture: true });
    };
  });
  // The session's position moved (the hand, a binding): the Demo holds, the content follows.
  let lastReal = null;
  $effect(() => {
    const key = `${real.x}|${real.y}`;
    untrack(() => {
      if (lastReal !== null && key !== lastReal) { releasedAt = nowMs(); movedAt = nowMs(); scrolled = true; }
      lastReal = key;
      wake();
    });
  });

  // One frame: the content toward where it should be (the Demo's place, or the session's), gliding if
  // asked, else there at once.
  let last = nowMs();
  function step() {
    const t = nowMs();
    const dt = t - last;
    last = t;
    now = t;
    const target = { x: real.x, y: real.y };
    if (demoAt != null) target[axis] = demoAt;
    const next = motion.glide && fxLive
      ? { x: glideStep(drawn.x, target.x, dt), y: glideStep(drawn.y, target.y, dt) }
      : target;
    if (Math.abs(next.x - drawn.x) > 0.01 || Math.abs(next.y - drawn.y) > 0.01) {
      if (Math.abs(next[axis] - lo[axis]) > 0.5) scrolled = true;
      if (demoAt != null) movedAt = t;
      drawn = next;
    }
  }
  let bounce = $derived(motion.bounce && fxLive ? bounceAt(now - bounceStart, bounceDir) : 0);
  $effect(() => {
    const out = { x: drawn.x, y: drawn.y };
    out[axis] += bounce;
    untrack(() => {
      const same = Math.abs(out.x - real.x) < 0.01 && Math.abs(out.y - real.y) < 0.01;
      const next = same ? null : out;
      if (JSON.stringify(next) !== JSON.stringify(drawnOffset)) drawnOffset = next;
    });
  });
  let edges = $derived(edgesWithMore(drawn, lo, hi));
  $effect(() => {
    const mask = motion.edgeFade ? fadeMask(edges) : '';
    untrack(() => { if (mask !== fade) fade = mask; });
  });
  onDestroy(() => { drawnOffset = null; fade = ''; });

  let lit = $derived(fxLive ? litAt(now - movedAt) : 0);
  let thumb = $derived(motion.thumbGlow && (axis === 'x' ? geom.showX : geom.showY) ? thumbRect(axis, drawn, width, height, control) : null);
  let percent = $derived(scrollPercent(drawn[axis], lo[axis], hi[axis]));
  let more = $derived(axis === 'x' ? edges.right : edges.bottom);
  let hintShown = $derived(motion.hint && more && !scrolled);

  // Frames while anything is on its way: the Demo, the glide, the spring, the light fading.
  let raf = 0;
  function busy() {
    const t = nowMs();
    const away = Math.abs(drawn.x - real.x) + Math.abs(drawn.y - real.y) > 0.01;
    const springing = bounceStart >= 0 && t - bounceStart < BOUNCE_MS + 40;
    const fading = movedAt >= 0 && t - movedAt < LIT_MS + 40;
    return demoOn || away || springing || fading;
  }
  function frame() {
    raf = 0;
    step();
    if (busy()) raf = requestAnimationFrame(frame);
  }
  function wake() {
    if (raf || typeof requestAnimationFrame === 'undefined') return;
    last = nowMs();
    raf = requestAnimationFrame(frame);
  }
  $effect(() => { void demoOn; void releasedAt; void held; untrack(wake); });
  onDestroy(() => { if (raf) cancelAnimationFrame(raf); });
</script>

<!-- data-scroll-*: what a check reads; none changes every frame. -->
<div class="scm" class:scm-moves={fxLive} bind:this={host} aria-hidden="true" data-scroll-demo={motion.demo} data-scroll-playing={playing ? '1' : '0'} style="--scm-accent: {accent}; --scm-ink: {ink};">
  {#if thumb && lit > 0}
    <div class="scm-thumb" style="left: {(thumb.x + (axis === 'y' ? 1.5 : 0)).toFixed(1)}px; top: {(thumb.y + (axis === 'x' ? 1.5 : 0)).toFixed(1)}px; width: {Math.max(1, thumb.w - (axis === 'y' ? 3 : 0)).toFixed(1)}px; height: {Math.max(1, thumb.h - (axis === 'x' ? 3 : 0)).toFixed(1)}px; opacity: {lit.toFixed(3)};"></div>
  {/if}
  {#if motion.readout && (lit > 0 || !fxLive)}
    <div class="scm-readout" style="right: {(width - geom.viewport.w + 6).toFixed(1)}px; top: 6px; opacity: {(fxLive ? lit : 1).toFixed(3)};">{percent}</div>
  {/if}
  {#if hintShown}
    <div class="scm-hint" class:scm-hint-x={axis === 'x'} style={axis === 'x'
      ? `left: ${(geom.viewport.w - 16).toFixed(1)}px; top: ${(geom.viewport.h / 2 - 8).toFixed(1)}px;`
      : `left: ${(geom.viewport.w / 2 - 8).toFixed(1)}px; top: ${(geom.viewport.h - 16).toFixed(1)}px;`}>
      <svg viewBox="0 0 16 16" width="16" height="16"><path d={axis === 'x' ? 'M6 3 L11 8 L6 13' : 'M3 6 L8 11 L13 6'} fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" /></svg>
    </div>
  {/if}
</div>

<style>
  .scm { position: absolute; inset: 0; pointer-events: none; z-index: 14; }
  .scm-thumb { position: absolute; border-radius: 3px; background: var(--scm-accent); box-shadow: 0 0 8px var(--scm-accent); }
  .scm-readout {
    position: absolute;
    padding: 2px 6px;
    border-radius: 8px;
    background: color-mix(in srgb, black 60%, transparent);
    color: var(--scm-ink);
    font: 700 10px/1.3 'JetBrains Mono', ui-monospace, monospace;
    white-space: nowrap;
  }
  .scm-hint { position: absolute; width: 16px; height: 16px; color: var(--scm-accent); }
  .scm-hint svg { display: block; }
  /* It bobs toward what is past the edge only where motion is allowed; under reduced motion it stays. */
  .scm-moves .scm-hint { animation: scm-bob 1.1s ease-in-out infinite; }
  .scm-moves .scm-hint-x { animation-name: scm-bob-x; }
  @keyframes scm-bob { 0%, 100% { transform: translateY(-2px); } 50% { transform: translateY(3px); } }
  @keyframes scm-bob-x { 0%, 100% { transform: translateX(-2px); } 50% { transform: translateX(3px); } }
</style>
