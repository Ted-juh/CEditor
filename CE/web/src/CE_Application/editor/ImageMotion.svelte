<!--
  ImageMotion.svelte — the Image's motion (docs/design/component-presets.md, The Image; the numbers are
  utils/imageMotion.js): the picture drifting, developing or wiped on as the panel opens, a sheen across it,
  and the picture tilting toward a hand with a glare where it is.

  In Preview and the exported plug-in only (CanvasControl mounts it when the Image is live), and the Demo in
  Preview only (`demoAllowed`), never in a plug-in. Under reduced motion nothing moves: the picture as it is,
  whole, flat.

  It draws the picture itself, a copy of the control's own fill (`fillCSS`), in three nested layers so the
  wipe (a clip), the develop (a filter) and the drift (a transform) each have one of their own; CanvasControl
  stops drawing its own picture under it (`.img-own`), or a faded or wiped copy would show the original
  through. The tilt is the box's: handed up as a transform (`tilt`), with the glare drawn here.
-->
<script>
  import { onDestroy, untrack } from 'svelte';
  import { tiltFor, tiltStep, lookAt, demoPlays, tiltTransform, imageTilts, FLAT } from '../utils/imageMotion.js';

  let {
    motion,
    fillCSS = '',
    fxLive = false,
    demoAllowed = false,
    tilt = $bindable(''),
  } = $props();

  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
  let now = $state(nowMs());
  let host = $state(null);
  let over = $state(false);
  let releasedAt = $state(-1);
  let hand = $state(null);          // a real pointer over the picture, 0..1 across and down
  let at = $state({ ...FLAT });     // the tilt as drawn

  let tilts = $derived(fxLive && imageTilts(motion));
  let demoOn = $derived(fxLive && demoAllowed && motion.demo === 'look');
  let playing = $derived(demoOn && demoPlays(now, releasedAt, over));
  let demoSince = $state(nowMs());
  let wasPlaying = false;
  $effect(() => {
    const on = playing;
    untrack(() => { if (on && !wasPlaying) demoSince = nowMs(); wasPlaying = on; });
  });
  let demoHand = $derived(playing ? lookAt(now - demoSince) : null);
  // Where the tilt is going: toward a real hand (with Tilt on), else the Demo's, else flat.
  let target = $derived(over && hand && motion.tilt ? tiltFor(hand.x, hand.y) : demoHand ? tiltFor(demoHand.x, demoHand.y) : FLAT);

  // A real pointer over it: where it is, and that it is there; leaving starts the two seconds.
  $effect(() => {
    if (!host || typeof window === 'undefined' || !(tilts || demoOn)) return;
    const box = () => (host.closest('.canvas-control') ?? host).getBoundingClientRect();
    const move = (e) => {
      const r = box();
      const inside = e.clientX >= r.left && e.clientX <= r.right && e.clientY >= r.top && e.clientY <= r.bottom;
      if (inside) { over = true; hand = { x: (e.clientX - r.left) / Math.max(1, r.width), y: (e.clientY - r.top) / Math.max(1, r.height) }; wake(); }
      else if (over) { over = false; hand = null; releasedAt = nowMs(); wake(); }
    };
    window.addEventListener('pointermove', move, true);
    return () => window.removeEventListener('pointermove', move, true);
  });

  let raf = 0;
  let last = nowMs();
  function frame() {
    raf = 0;
    const t = nowMs();
    const dt = t - last;
    last = t;
    now = t;
    at = tiltStep(at, target, dt);
    const there = at.rx === target.rx && at.ry === target.ry && at.gx === target.gx && at.gy === target.gy;
    // On while the Demo runs or the tilt is on its way; a pointer moving wakes it again.
    if (demoOn || !there) raf = requestAnimationFrame(frame);
  }
  function wake() {
    if (raf || typeof requestAnimationFrame === 'undefined') return;
    last = nowMs();
    raf = requestAnimationFrame(frame);
  }
  $effect(() => { void demoOn; void tilts; void releasedAt; untrack(wake); });
  onDestroy(() => { if (raf) cancelAnimationFrame(raf); tilt = ''; });

  $effect(() => {
    const css = tilts && (Math.abs(at.rx) + Math.abs(at.ry) > 0.01) ? tiltTransform(at) : '';
    untrack(() => { if (css !== tilt) tilt = css; });
  });
  let glare = $derived(tilts ? Math.min(1, (Math.abs(at.rx) + Math.abs(at.ry)) / 10) : 0);
</script>

<!-- data-img-*: what a check reads; none changes every frame. -->
<div class="imm" class:imm-moves={fxLive} bind:this={host} aria-hidden="true" data-img-demo={motion.demo} data-img-playing={playing ? '1' : '0'}>
  <div class="imm-layer" class:imm-reveal={fxLive && motion.reveal}>
    <div class="imm-layer" class:imm-develop={fxLive && motion.develop}>
      <div class="imm-layer imm-picture" class:imm-drift={fxLive && motion.drift} style={fillCSS}></div>
    </div>
  </div>
  {#if fxLive && motion.sheen}
    <div class="imm-sheen"></div>
  {/if}
  {#if glare > 0.01}
    <div class="imm-glare" style="background: radial-gradient(circle at {(at.gx * 100).toFixed(1)}% {(at.gy * 100).toFixed(1)}%, rgba(255,255,255,0.38), rgba(255,255,255,0) 60%); opacity: {glare.toFixed(3)};"></div>
  {/if}
  {#if demoHand}
    <div class="imm-hand" style="left: {(demoHand.x * 100).toFixed(2)}%; top: {(demoHand.y * 100).toFixed(2)}%;"></div>
  {/if}
</div>

<style>
  .imm { position: absolute; inset: 0; pointer-events: none; overflow: hidden; border-radius: inherit; }
  .imm-layer { position: absolute; inset: 0; border-radius: inherit; }
  /* Only where motion is allowed: under reduced motion the picture is as it is, whole. */
  .imm-moves .imm-drift { animation: imm-drift 14s ease-in-out infinite alternate; }
  @keyframes imm-drift { from { transform: scale(1.03) translate(-1.5%, -1%); } to { transform: scale(1.15) translate(2.5%, 1.5%); } }
  .imm-moves .imm-develop { animation: imm-develop 2.4s ease-out 0.2s both; }
  @keyframes imm-develop {
    from { filter: grayscale(1) blur(6px) brightness(1.35) contrast(0.7); opacity: 0.35; }
    to { filter: grayscale(0) blur(0px) brightness(1) contrast(1); opacity: 1; }
  }
  .imm-moves .imm-reveal { animation: imm-reveal 1.3s cubic-bezier(0.6, 0, 0.2, 1) 0.15s both; }
  @keyframes imm-reveal { from { clip-path: inset(0 100% 0 0); } to { clip-path: inset(0 0 0 0); } }
  .imm-sheen {
    position: absolute; inset: 0;
    background: linear-gradient(105deg, rgba(255,255,255,0) 35%, rgba(255,255,255,0.38) 50%, rgba(255,255,255,0) 65%);
    transform: translateX(-120%);
    animation: imm-sheen 4.5s ease-in-out 0.6s infinite;
  }
  @keyframes imm-sheen { 0% { transform: translateX(-120%); } 40%, 100% { transform: translateX(120%); } }
  .imm-glare { position: absolute; inset: 0; }
  .imm-hand {
    position: absolute; width: 18px; height: 18px; margin: -9px 0 0 -9px; border-radius: 50%;
    border: 2px solid rgba(255,255,255,0.9); background: rgba(255,255,255,0.25); box-shadow: 0 1px 6px rgba(0,0,0,0.45);
  }
</style>
