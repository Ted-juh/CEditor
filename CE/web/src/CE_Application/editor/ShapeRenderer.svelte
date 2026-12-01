<script>
  // Shape — a vector primitive, drawn as a real path.
  //
  // The reason this exists rather than a Background with a corner radius: a Background can be a
  // rectangle and, past half its width, a stadium. It cannot be an ellipse at an arbitrary aspect
  // ratio, a line at an angle, or a polygon. Those need a path.
  //
  // Everything is drawn into the control's own box and scales with it, so resizing the control is
  // how you draw the shape. A line runs corner to corner for the same reason — dragging the box is
  // the gesture, and an angle field on top would be a second way to say the same thing.
  //
  // Its motion (utils/shapeMotion.js; the Components showcase's Shape), in Preview and the plug-in only
  // (`live`): the outline drawn on, its dashes marching, a trace running round it, a slow spin, rings
  // spreading, a glow; all CSS on copies of the one path, measured one long (`pathLength`). The Demo
  // (Morph, Preview only: `__testSignals`) draws other kinds in turn; a write to the shape holds it. Under
  // reduced motion nothing moves: the outline is whole, and nothing turns, spreads or runs.
  import { onDestroy, untrack } from 'svelte';
  import {
    shapeConfig, shapeNeedsRoundCap, shapePath, shapeStrokeDash, shapeTakesFill,
  } from '../utils/shapePrimitives.js';
  import { shapeMotionOf, shapeMoves, shapeHasOutline, morphKind, demoPlays, MORPH_MS } from '../utils/shapeMotion.js';

  let { control = null, width = 0, height = 0, live = false } = $props();

  function css(hex, fallback = 'none') {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      const a = parseInt(s.slice(0, 2), 16) / 255;
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${a})`;
    }
    if (/^[0-9a-fA-F]{6}$/.test(s)) {
      return `rgba(${parseInt(s.slice(0, 2), 16)},${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},1)`;
    }
    return fallback;
  }
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());

  let cfg = $derived(shapeConfig(control));
  let motion = $derived(shapeMotionOf(control?._children?.Shape ?? {}));
  let moves = $derived(live && shapeMoves(motion));
  let fx = $derived(moves && !prefersReducedMotion());
  let outline = $derived(shapeHasOutline(cfg.kind));

  // The Demo: other kinds in turn, from the shape's own; a write to the shape holds it a while.
  let now = $state(nowMs());
  let since = $state(nowMs());
  let releasedAt = $state(-1);
  let demoOn = $derived(fx && motion.demo === 'morph' && control?._children?.Shape?.__testSignals !== false && outline);
  let lastKey = null;
  $effect(() => {
    const key = `${cfg.kind}|${cfg.fillColour}|${cfg.strokeColour}|${cfg.cornerRadius}`;
    untrack(() => { if (lastKey !== null && key !== lastKey) releasedAt = nowMs(); lastKey = key; });
  });
  let playing = $derived(demoOn && demoPlays(now, releasedAt));
  let shownKind = $derived(playing ? morphKind(now - since, cfg.kind) : cfg.kind);
  let timer = 0;
  $effect(() => {
    if (!demoOn) return;
    untrack(() => {
      const step = () => { now = nowMs(); timer = setTimeout(step, MORPH_MS / 4); };
      step();
    });
    return () => clearTimeout(timer);
  });
  onDestroy(() => clearTimeout(timer));

  let w = $derived(Math.max(1, width));
  let h = $derived(Math.max(1, height));
  let drawn = $derived(shownKind === cfg.kind ? cfg : { ...cfg, kind: shownKind });
  let path = $derived(shapePath(drawn, w, h));
  let dash = $derived(shapeStrokeDash(cfg));
  let fill = $derived(shapeTakesFill(drawn) ? css(cfg.fillColour, 'none') : 'none');
  let stroke = $derived(cfg.strokeEnabled !== false ? css(cfg.strokeColour, 'none') : 'none');
  let strokeWidth = $derived(cfg.strokeEnabled !== false ? Math.max(0, Number(cfg.strokeWidth) || 0) : 0);
  // What is drawn along the outline wants a stroke to draw; a shape with none borrows its fill's colour.
  let lineColour = $derived(stroke !== 'none' ? stroke : css(cfg.fillColour, 'rgba(255,255,255,0.8)'));
  let lineWidth = $derived(Math.max(1.5, strokeWidth));
  // Rotation about the centre, so a rotated shape stays where it was drawn.
  let transform = $derived(Number(cfg.rotation) ? `rotate(${Number(cfg.rotation)} ${w / 2} ${h / 2})` : null);
</script>

<!-- data-shape-*: what a check reads; none changes every frame.
     The path stays a direct child of the svg with the rotation on itself, as it always was (the behaviour
     harness reads `svg.shape > path` and its transform). The copies carry the same rotation; the rings grow by
     the `scale` property, which composes with it, and the spin turns the svg itself. -->
<svg class="shape" class:shape-moves={fx} class:shape-spin={moves && motion.spin} viewBox={`0 0 ${w} ${h}`} width={width} height={height} aria-hidden="true" data-shape-kind={shownKind} data-shape-playing={playing ? '1' : '0'}>
  {#if moves && motion.glow && outline}
    <path class="shape-glow" d={path} transform={transform} fill="none" stroke={lineColour} stroke-width={lineWidth + 6} stroke-linejoin="round" />
  {/if}
  {#if moves && motion.ripple && outline}
    <path class="shape-ripple" d={path} transform={transform} fill="none" stroke={lineColour} stroke-width={lineWidth} stroke-linejoin="round" />
    <path class="shape-ripple shape-ripple-late" d={path} transform={transform} fill="none" stroke={lineColour} stroke-width={lineWidth} stroke-linejoin="round" />
  {/if}
  <path
    class="shape-path"
    class:shape-draw-on={moves && motion.drawOn}
    class:shape-march={moves && motion.dashMarch}
    d={path}
    transform={transform}
    fill={fill}
    stroke={moves && (motion.drawOn || motion.dashMarch) ? lineColour : stroke}
    stroke-width={moves && (motion.drawOn || motion.dashMarch) ? lineWidth : strokeWidth}
    stroke-linecap={shapeNeedsRoundCap(drawn) ? 'round' : (cfg.lineCap ?? 'butt')}
    stroke-linejoin="round"
    stroke-dasharray={moves && motion.dashMarch ? '0.04 0.025' : (moves && motion.drawOn ? '1' : dash)}
    pathLength={moves && (motion.drawOn || motion.dashMarch) ? 1 : undefined}
  />
  {#if moves && motion.trace}
    <path class="shape-trace" d={path} transform={transform} fill="none" stroke="#FFFFFF" stroke-width={lineWidth + 1} stroke-linecap="round" pathLength="1" stroke-dasharray="0.08 0.92" />
  {/if}
</svg>

<style>
  /* overflow visible so a thick stroke on the box edge is not clipped in half, and rings spread past it. */
  .shape { display: block; overflow: visible; }
  .shape-ripple, .shape-glow { transform-box: view-box; transform-origin: 50% 50%; opacity: 0; }
  .shape-glow { opacity: 0.18; }
  .shape-trace { stroke-dashoffset: 0; }
  /* Only where motion is allowed: under reduced motion the outline is whole and nothing runs. */
  .shape-moves .shape-draw-on { stroke-dashoffset: 0; animation: shape-draw 1.6s cubic-bezier(0.4, 0, 0.2, 1) 0.2s both; }
  @keyframes shape-draw { from { stroke-dashoffset: 1; } to { stroke-dashoffset: 0; } }
  .shape-moves .shape-march { animation: shape-march 1.2s linear infinite; }
  @keyframes shape-march { from { stroke-dashoffset: 0; } to { stroke-dashoffset: -0.065; } }
  .shape-moves .shape-trace { animation: shape-trace 2.4s linear infinite; }
  @keyframes shape-trace { from { stroke-dashoffset: 1; } to { stroke-dashoffset: 0; } }
  .shape .shape-trace { opacity: 0; }
  .shape-moves .shape-trace { opacity: 0.9; }
  /* The svg itself, about its own centre: an HTML box, so its origin is its middle. */
  .shape-moves.shape-spin { animation: shape-spin 12s linear infinite; }
  @keyframes shape-spin { from { rotate: 0deg; } to { rotate: 360deg; } }
  .shape-moves .shape-ripple { animation: shape-ripple 2.4s ease-out infinite; }
  .shape-moves .shape-ripple-late { animation-delay: 1.2s; }
  /* `scale`, not `transform`: a CSS transform would replace the rotation attribute; `scale` composes with it. */
  @keyframes shape-ripple { 0% { scale: 1; opacity: 0.55; } 100% { scale: 1.35; opacity: 0; } }
  .shape-moves .shape-glow { animation: shape-glow 2.2s ease-in-out infinite; }
  @keyframes shape-glow { 0%, 100% { opacity: 0.08; } 50% { opacity: 0.35; } }
</style>
