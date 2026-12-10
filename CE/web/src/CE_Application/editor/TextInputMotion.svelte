<!--
  TextInputMotion.svelte — the Text input's motion, drawn round the native field (docs/design/
  component-presets.md, The Text input; the numbers are utils/textInputMotion.js): a ring and a line while
  it has focus, its name floated above it while there are words in it, a flash at each key and at a commit,
  the count of letters.

  In Preview and the exported plug-in only (CanvasControl mounts it when the control is live), and the
  Demo in Preview only (`demoAllowed`), never in a plug-in. Under reduced motion nothing moves: the ring,
  the line, the name and the count show at once, and nothing flashes.

  The Demo types through `demoText`, which CanvasControl puts in the field in place of its value: drawn, and
  never sent, since only a commit sends and the Demo commits nothing. A hand in the field (focus) takes it
  over; two seconds after it leaves, it types again.
-->
<script>
  import { onDestroy, untrack } from 'svelte';
  import { flashAt, letterCount, demoWordList, demoAt, demoPlays, KEY_FLASH_MS, COMMIT_FLASH_MS } from '../utils/textInputMotion.js';

  let {
    motion,
    value = '',          // the committed value
    typed = null,        // what a hand has typed in the field, before it commits; null when nothing
    keys = 0,            // a count of the keys a hand has struck, for the flash
    focused = false,
    placeholder = '',
    fxLive = false,
    demoAllowed = false,
    ink = 'currentColor',
    accent = 'currentColor',
    demoText = $bindable(null),
  } = $props();

  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
  let now = $state(nowMs());
  let releasedAt = $state(-1);
  let demoSince = $state(nowMs());
  let keyAt = $state(-1);
  let commitAt = $state(-1);

  let wasFocused = false;
  $effect(() => {
    const f = focused;
    untrack(() => { if (wasFocused && !f) releasedAt = nowMs(); wasFocused = f; });
  });
  let lastKeys = null;
  $effect(() => {
    const k = keys;
    untrack(() => { if (lastKeys !== null && k !== lastKeys && fxLive) keyAt = nowMs(); lastKeys = k; });
  });
  let lastValue = null;
  $effect(() => {
    const v = value;
    untrack(() => { if (lastValue !== null && v !== lastValue && fxLive) commitAt = nowMs(); lastValue = v; });
  });

  let demoOn = $derived(fxLive && demoAllowed && motion.demo !== 'off');
  let list = $derived(demoWordList(motion.demoWords));
  let playing = $derived(demoOn && demoPlays(now, releasedAt, focused));
  let demo = $derived(playing ? demoAt(now - demoSince, list, motion.demo) : null);
  let said = $derived(demo ? demo.text : null);
  $effect(() => {
    const next = said;
    untrack(() => { if (demoText !== next) demoText = next; });
  });
  onDestroy(() => { demoText = null; });
  // Each letter the Demo types is a key struck; each word it sets, a commit.
  let lastSaid = null;
  $effect(() => {
    const s = said;
    untrack(() => {
      if (lastSaid !== null && s !== null && s !== lastSaid && fxLive) {
        if (motion.demo === 'words') commitAt = nowMs();
        else if (s.length > lastSaid.length) keyAt = nowMs();
      }
      lastSaid = s;
    });
  });

  // What the field shows: the Demo's words, what a hand typed, or the value.
  let shown = $derived(said ?? typed ?? value);
  let filled = $derived(String(shown ?? '').length > 0);
  let keyFlash = $derived(motion.keyFlash && fxLive ? flashAt(now - keyAt, KEY_FLASH_MS) : 0);
  let commitFlash = $derived(motion.commitFlash && fxLive ? flashAt(now - commitAt, COMMIT_FLASH_MS) : 0);
  // The Demo has the keys while it has words in the field: between words it lets them go.
  let lit = $derived(focused || (playing && String(said ?? '').length > 0));

  let moving = $derived(demoOn || (keyAt >= 0 && now - keyAt < KEY_FLASH_MS + 40) || (commitAt >= 0 && now - commitAt < COMMIT_FLASH_MS + 40));
  let raf = 0;
  function tick() {
    raf = 0;
    now = nowMs();
    if (moving) raf = requestAnimationFrame(tick);
  }
  $effect(() => {
    void keyAt; void commitAt; void releasedAt;
    if (moving || keyAt >= 0 || commitAt >= 0) untrack(() => { if (!raf && typeof requestAnimationFrame !== 'undefined') raf = requestAnimationFrame(tick); });
  });
  onDestroy(() => { if (raf) cancelAnimationFrame(raf); });
</script>

<!-- data-ti-*: what a check reads; none changes every frame. -->
<div class="tim" class:tim-moves={fxLive} aria-hidden="true" data-ti-demo={motion.demo} data-ti-playing={playing ? '1' : '0'} data-ti-lit={lit ? '1' : '0'} style="--tim-ink: {ink}; --tim-accent: {accent};">
  {#if motion.focusRing}
    <div class="tim-ring" class:on={lit}></div>
  {/if}
  {#if motion.focusLine}
    <div class="tim-line" class:on={lit}></div>
  {/if}
  {#if motion.floatLabel && placeholder}
    <div class="tim-name" class:on={filled}>{placeholder}</div>
  {/if}
  {#if motion.keyFlash}
    <div class="tim-key" style="opacity: {keyFlash.toFixed(3)};"></div>
  {/if}
  {#if motion.commitFlash}
    <div class="tim-commit" style="opacity: {(commitFlash * 0.4).toFixed(3)};"></div>
  {/if}
  {#if motion.letterCount && filled}
    <div class="tim-count">{letterCount(shown)}</div>
  {/if}
</div>

<style>
  .tim { position: absolute; inset: 0; pointer-events: none; z-index: 13; border-radius: inherit; }
  .tim-ring {
    position: absolute;
    inset: -4px;
    border: 2px solid var(--tim-accent);
    border-radius: 9px;
    opacity: 0;
    transform: scale(0.96);
  }
  .tim-ring.on { opacity: 1; transform: none; }
  .tim-line {
    position: absolute;
    left: 6px;
    right: 6px;
    bottom: 2px;
    height: 2px;
    border-radius: 1px;
    background: var(--tim-accent);
    transform: scaleX(0);
  }
  .tim-line.on { transform: none; }
  .tim-name {
    position: absolute;
    left: 6px;
    bottom: calc(100% + 2px);
    font: 600 10px/1.1 'Space Grotesk', system-ui, sans-serif;
    letter-spacing: 0.04em;
    color: var(--tim-ink);
    white-space: nowrap;
    opacity: 0;
    transform: translateY(6px);
  }
  .tim-name.on { opacity: 0.85; transform: none; }
  .tim-key { position: absolute; inset: 0; border-radius: inherit; box-shadow: inset 0 0 0 2px var(--tim-accent); }
  .tim-commit { position: absolute; inset: 0; border-radius: inherit; background: var(--tim-accent); }
  .tim-count {
    position: absolute;
    right: 6px;
    top: 50%;
    transform: translateY(-50%);
    font: 600 9px/1 'JetBrains Mono', ui-monospace, monospace;
    color: var(--tim-ink);
    opacity: 0.65;
  }
  /* Only where motion is allowed: under reduced motion each is there or not, at once. */
  .tim-moves .tim-ring { transition: opacity 180ms ease-out, transform 220ms cubic-bezier(0.2, 0.8, 0.3, 1); }
  .tim-moves .tim-line { transition: transform 260ms cubic-bezier(0.2, 0.8, 0.3, 1); }
  .tim-moves .tim-name { transition: opacity 200ms ease-out, transform 240ms cubic-bezier(0.2, 0.8, 0.3, 1); }
</style>
