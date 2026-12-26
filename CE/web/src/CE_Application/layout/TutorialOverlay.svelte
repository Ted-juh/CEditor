<script>
  /**
   * The layer a tutorial draws over the editor: a ring round the next thing to click, the rest of the
   * window dimmed, and a bubble beside it saying what to do. The editor underneath is the real one;
   * the layer takes no pointer events of its own except on the bubble, so hovering, typing and dragging
   * work as always. Where a step aims at one thing, a click anywhere else is held back and the ring
   * nudged instead; where a step edits fields (`free`), nothing is dimmed or held back.
   *
   * The steps say what to point at and when they are done (utils/tutorialModel.js); this only finds
   * the elements, draws, and moves the tutorial on.
   */
  import { onDestroy, untrack } from 'svelte';
  import {
    backStep, leaveTutorial, markTutorialOffered, nextStep, observeTutorial, shouldOfferTutorial, startTutorial, tutorial, tutorialById, tutorialContext,
  } from '../stores/tutorial.js';
  import { currentHint, insideAny, padRect, placeBubble, stepCount, stepDone } from '../utils/tutorialModel.js';
  import { PRODUCT_NAME } from '../product.js';

  const CHECK_MS = 200;
  const DONE_PAUSE_MS = 450;

  let def = $derived($tutorial ? tutorialById($tutorial.id) : null);
  let step = $derived(def?.steps?.[$tutorial?.index ?? 0] ?? null);

  let hint = $state(null);
  let ring = $state(null);
  let area = $state(null);
  let zone = $state(null);
  let bubbleEl = $state(null);
  let bubbleSize = $state({ width: 320, height: 160 });
  let viewport = $state({ width: 1280, height: 800 });
  let justDone = $state(false);
  let nudging = $state(false);
  let offer = $state(false);

  let frame = 0;
  let timer = 0;
  let advancing = 0;
  let nudgeTimer = 0;

  /** The element on screen for a selector: shown, with a size, and not part of this layer. */
  function find(selector) {
    let list;
    try { list = document.querySelectorAll(selector); } catch { return null; }
    for (const el of list) {
      if (el.closest('.tutorial-layer')) continue;
      const r = el.getBoundingClientRect();
      if (r.width <= 0 || r.height <= 0) continue;
      if (typeof el.checkVisibility === 'function' && !el.checkVisibility({ checkOpacity: true, checkVisibilityCSS: true })) continue;
      return el;
    }
    return null;
  }

  const rectOf = (el) => {
    if (!el?.isConnected) return null;
    const r = el.getBoundingClientRect();
    return { x: r.left, y: r.top, width: r.width, height: r.height };
  };

  /** Every frame: where the ring and the lit area are. */
  function draw() {
    frame = 0;
    if (!$tutorial) return;
    viewport = { width: window.innerWidth, height: window.innerHeight };
    ring = padRect(rectOf(hint?.element));
    area = padRect(rectOf(hint?.areaElement));
    zone = rectOf(hint?.element?.closest?.('[data-tour-zone]'));
    if (bubbleEl) bubbleSize = { width: bubbleEl.offsetWidth, height: bubbleEl.offsetHeight };
    frame = requestAnimationFrame(draw);
  }

  /** A few times a second: which hint applies, and whether the step is done. */
  function check() {
    if (!$tutorial || !step) return;
    const ctx = tutorialContext(find);
    observeTutorial(ctx);
    const next = currentHint(step, ctx);
    // A target in a strip that scrolls (the dock's tools) is brought into view once, as it is first pointed at.
    if (next?.element && next.element !== hint?.element) next.element.scrollIntoView?.({ block: 'nearest', inline: 'nearest' });
    hint = next;
    if (!step.manual && !advancing && stepDone(step, ctx)) {
      justDone = true;
      advancing = setTimeout(() => { advancing = 0; justDone = false; nextStep(); }, DONE_PAUSE_MS);
    }
  }

  $effect(() => {
    if (!$tutorial) {
      cancelAnimationFrame(frame); frame = 0;
      clearInterval(timer); timer = 0;
      hint = null;
      return;
    }
    void step;
    // Not a dependency of this effect: the check reads and sets the hint, and records a visit.
    untrack(check);
    if (!frame) frame = requestAnimationFrame(draw);
    if (!timer) timer = setInterval(check, CHECK_MS);
  });

  // A click away from what the step aims at is held back, and the ring nudged, so a person never
  // loses their place; the bubble and the lit area always take clicks.
  function guard(event) {
    if (!$tutorial || step?.free || !hint?.element) return;
    if (event.target?.closest?.('.tutorial-bubble')) return;
    const point = { x: event.clientX, y: event.clientY };
    if (insideAny(point, [ring, area])) return;
    event.preventDefault();
    event.stopPropagation();
    if (event.type === 'pointerdown') {
      nudging = true;
      clearTimeout(nudgeTimer);
      nudgeTimer = setTimeout(() => { nudging = false; }, 600);
    }
  }
  const GUARDED = ['pointerdown', 'mousedown', 'pointerup', 'mouseup', 'click', 'dblclick', 'contextmenu'];
  for (const type of GUARDED) window.addEventListener(type, guard, true);

  // The first time the editor starts, the tutorial is offered once. Not to a browser a test drives
  // (navigator.webdriver), where every check starts as a first start and a card in the corner would
  // lie over what it measures; browser-checks/tutorial.mjs asks for it with __ceOfferTutorial.
  const automated = typeof navigator !== 'undefined' && navigator.webdriver && !globalThis.__ceOfferTutorial;
  if (!automated && shouldOfferTutorial()) setTimeout(() => { if (!$tutorial) offer = true; }, 1500);
  function takeOffer() { offer = false; startTutorial('button'); }
  function declineOffer() { offer = false; markTutorialOffered(); }

  onDestroy(() => {
    for (const type of GUARDED) window.removeEventListener(type, guard, true);
    cancelAnimationFrame(frame);
    clearInterval(timer);
    clearTimeout(advancing);
    clearTimeout(nudgeTimer);
  });

  let place = $derived(placeBubble(ring, bubbleSize, viewport, 16, 8, zone, hint?.side ?? ''));
  let dim = $derived(!!ring && !step?.free);
  let lit = $derived(area ?? ring);
</script>

{#if $tutorial && step}
  <div class="tutorial-layer" aria-live="polite">
    {#if dim && lit}
      <div class="tutorial-cutout" style={`left:${lit.x}px;top:${lit.y}px;width:${lit.width}px;height:${lit.height}px;`}></div>
    {/if}
    {#if ring}
      <div class="tutorial-ring" class:nudge={nudging} class:done={justDone}
        style={`left:${ring.x}px;top:${ring.y}px;width:${ring.width}px;height:${ring.height}px;`}></div>
    {/if}
    <div class="tutorial-bubble" bind:this={bubbleEl} role="dialog" aria-label={`${def.title}: ${step.title}`}
      style={`left:${place.x}px;top:${place.y}px;`}>
      <div class="tb-head">
        <span class="tb-count">{stepCount($tutorial.index, def.steps)}</span>
        <button class="tb-leave" title="Leave the tutorial" aria-label="Leave the tutorial" onclick={leaveTutorial}>×</button>
      </div>
      <div class="tb-title">{justDone ? '✓ ' : ''}{step.title}</div>
      <p class="tb-text">{step.text}</p>
      {#if hint?.text}<p class="tb-hint">{hint.text}</p>{/if}
      {#if hint?.code}<pre class="tb-code">{hint.code}</pre>{/if}
      <div class="tb-actions">
        {#if $tutorial.index > 0}<button class="tb-btn" onclick={backStep}>Back</button>{/if}
        <span class="tb-gap"></span>
        {#if step.manual}
          <button class="tb-btn primary" onclick={nextStep}>{step.manual}</button>
        {:else}
          <button class="tb-btn" title="Go on without doing this step" onclick={nextStep}>Skip</button>
        {/if}
      </div>
    </div>
  </div>
{:else if offer}
  <div class="tutorial-layer">
    <div class="tutorial-bubble offer" role="dialog" aria-label="Tutorial" style="right:24px;bottom:40px;">
      <div class="tb-title">New to {PRODUCT_NAME}?</div>
      <p class="tb-text">Make your first button in about five minutes: a toggle that sends MIDI, tried in Preview and saved. It works on a panel of its own.</p>
      <p class="tb-text faint">You can start it later from Help → Tutorials.</p>
      <div class="tb-actions">
        <button class="tb-btn" onclick={declineOffer}>Not now</button>
        <span class="tb-gap"></span>
        <button class="tb-btn primary" onclick={takeOffer}>Start</button>
      </div>
    </div>
  </div>
{/if}

<style>
  .tutorial-layer {
    position: fixed;
    inset: 0;
    z-index: 20000;
    pointer-events: none;
  }
  .tutorial-cutout {
    position: fixed;
    border-radius: 8px;
    box-shadow: 0 0 0 200vmax rgba(0, 0, 0, 0.45);
    transition: left 160ms ease, top 160ms ease, width 160ms ease, height 160ms ease;
  }
  .tutorial-ring {
    position: fixed;
    border: 2px solid #f5b83d;
    border-radius: 8px;
    box-shadow: 0 0 0 3px rgba(245, 184, 61, 0.25);
    animation: tutorial-pulse 1.4s ease-in-out infinite;
    transition: left 160ms ease, top 160ms ease, width 160ms ease, height 160ms ease;
  }
  .tutorial-ring.done { border-color: #5cc27a; box-shadow: 0 0 0 3px rgba(92, 194, 122, 0.3); animation: none; }
  .tutorial-ring.nudge { animation: tutorial-nudge 0.5s ease-in-out; }
  @keyframes tutorial-pulse {
    0%, 100% { box-shadow: 0 0 0 3px rgba(245, 184, 61, 0.25); }
    50% { box-shadow: 0 0 0 9px rgba(245, 184, 61, 0.08); }
  }
  @keyframes tutorial-nudge {
    0%, 100% { transform: translateX(0); }
    20% { transform: translateX(-6px); }
    40% { transform: translateX(6px); }
    60% { transform: translateX(-4px); }
    80% { transform: translateX(4px); }
  }
  @media (prefers-reduced-motion: reduce) {
    .tutorial-ring, .tutorial-ring.nudge { animation: none; }
    .tutorial-cutout, .tutorial-ring { transition: none; }
  }
  .tutorial-bubble {
    position: fixed;
    width: 320px;
    pointer-events: auto;
    background: #2d2d2d;
    border: 1px solid #f5b83d;
    border-radius: 8px;
    box-shadow: 0 8px 28px rgba(0, 0, 0, 0.55);
    padding: 10px 12px 10px;
    color: #ddd;
    font-size: 12px;
    line-height: 1.45;
  }
  .tb-head { display: flex; align-items: center; justify-content: space-between; }
  .tb-count { color: #999; font-size: 11px; }
  .tb-leave { background: none; border: none; color: #999; font-size: 18px; line-height: 1; cursor: pointer; padding: 0 2px; }
  .tb-leave:hover { color: #fff; }
  .tb-title { color: #f0f0f0; font-size: 14px; font-weight: 600; margin: 2px 0 4px; }
  .tb-text { margin: 0 0 6px; }
  .tb-text.faint { color: #999; }
  .tb-hint { margin: 0 0 8px; padding: 6px 8px; border-left: 3px solid #f5b83d; background: #383838; color: #f2f2f2; }
  .tb-code {
    margin: 0 0 8px; padding: 6px 8px; background: #1b1b1b; border: 1px solid #444; border-radius: 4px;
    color: #e6e6e6; font-family: 'JetBrains Mono', ui-monospace, monospace; font-size: 11.5px; line-height: 1.45;
    white-space: pre; overflow-x: auto; user-select: text;
  }
  .tb-actions { display: flex; align-items: center; gap: 6px; }
  .tb-gap { flex: 1; }
  .tb-btn {
    background: #383f47; border: 1px solid #4c555e; border-radius: 4px; color: #ddd;
    font-family: inherit; font-size: 12px; padding: 3px 10px; cursor: pointer;
  }
  .tb-btn:hover { background: #454e57; color: #fff; }
  .tb-btn.primary { background: #a8781e; border-color: #c8952f; color: #fff; }
  .tb-btn.primary:hover { background: #bb8826; }
</style>
