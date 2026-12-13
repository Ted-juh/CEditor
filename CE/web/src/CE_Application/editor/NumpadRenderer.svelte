<script>
  // Numpad — a readout over a 3x4 keypad: digits 1-9, then Clear / 0 / Enter.
  //
  // Visual only. The presses are driven by the preview surface, which shares numpadLayout's geometry
  // and its entry rules, so what is drawn and what is hit-tested cannot disagree about where a key
  // is. The in-progress entry arrives as Numpad.__pending and the pressed key as Numpad.__down,
  // exactly as the Crossfader's live mix arrives as __mix.
  //
  // Its motion (utils/numpadMotion.js; the Components showcase's Numpad), drawn here and never sent: a key
  // flashing as it is pressed, a ring from it, the digit flying up to the readout; a cursor while typing,
  // the readout flashing as Enter commits (and shaking when a value is refused), the value rolling in, a
  // bar of where it sits in the range; and a Demo that types by itself, a real key pressed taking it
  // over. Only in Preview and the player (`live`), in one group (`nmm`).
  import { onDestroy, untrack } from 'svelte';
  import { numpadConfig, numpadDisplayText, numpadKeys } from '../utils/numpadLayout.js';
  import {
    PRESS_MS, RING_MS, FLIGHT_MS, COMMIT_MS, ROLL_MS, SHAKE_MS, numpadMotionOf, demoAt, demoPlays, flashAt, ringAt, flightAt, cursorOn,
    shakeAt, rollAt, rangeShare,
  } from '../utils/numpadMotion.js';

  let { control = null, width = 0, height = 0, live = false } = $props();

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

  let raw = $derived(control?._children?.Numpad ?? {});
  let cfg = $derived(numpadConfig(control));
  let realValue = $derived(n(control?._children?.Value?.value, cfg.min));
  let realDown = $derived(String(raw.__down ?? ''));

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(numpadMotionOf(raw));
  let shows = $derived(live);                                   // information: the range
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && raw.__testSignals !== false);
  let held = $derived(realDown !== '');
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn || (fxLive && motion.cursor && String(raw.__pending ?? '') !== '');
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
  const demoStart = untrack(() => n(control?._children?.Value?.value, numpadConfig(control).min));
  let releasedAt = $state(-1);
  let wasHeld = false;
  $effect(() => {
    const h = held;
    untrack(() => {
      if (wasHeld && !h) { releasedAt = nowMs(); kick(16); }
      wasHeld = h;
    });
  });
  let demoPlaying = $derived(demoOn && demoPlays(now, releasedAt, held));
  let demo = $derived(demoPlaying ? demoAt(now - demoSince, motion.demo, demoStart, cfg) : null);
  // What the pad shows as drawn: the Demo's typing, else its own.
  let value = $derived(demo ? demo.value : realValue);
  // The live entry while typing; '' once committed.
  let pending = $derived(demo ? demo.pending : String(raw.__pending ?? ''));
  let down = $derived(demo ? demo.down : realDown);
  let rejected = $derived(demo ? demo.rejected : String(raw.__rejected ?? ''));

  let layout = $derived(numpadKeys(width, height, cfg));
  let text = $derived(numpadDisplayText(pending, value, cfg));

  let keyCss = $derived(css(cfg.keyColour, 'rgba(27,27,27,1)'));
  let keyDownCss = $derived(css(cfg.keyDownColour, 'rgba(46,46,46,1)'));
  let labelCss = $derived(css(cfg.keyLabelColour, 'rgba(232,232,232,1)'));
  let actionCss = $derived(css(cfg.actionColour, 'rgba(36,48,64,1)'));
  let displayCss = $derived(css(cfg.displayColour, 'rgba(11,11,11,1)'));
  // Out of range is said in the readout rather than swallowed: a refused entry that looks like an
  // accepted one is the worst of the three outcomes.
  let displayTextCss = $derived(rejected === 'outOfRange'
    ? 'rgba(224,120,120,1)'
    : css(cfg.displayTextColour, 'rgba(127,216,180,1)'));
  let borderCss = $derived(css(cfg.borderColour, 'rgba(0,0,0,1)'));

  let displayFont = $derived(layout.display
    ? Math.max(9, Math.min(layout.display.height * 0.66, width * 0.28))
    : 0);
  const keyFont = (key) => Math.max(9, Math.min(key.height * 0.44, key.width * 0.44));

  // Presses as they come: which key, when; a digit in flight; a commit and what the readout said before;
  // a refusal.
  let pressed = $state.raw({ key: '', at: -1 });
  let flights = $state.raw([]);           // { key, label, at }
  let commitAt = $state(-1);
  let rollFrom = $state('');
  let shakeFrom = $state(-1);
  let lastDown = '';
  let lastValue = null;
  let lastText = '';
  let lastRejected = '';
  $effect(() => {
    const d = down;
    const v = value;
    const r = rejected;
    const tx = text;
    untrack(() => {
      if (!fxLive) { lastDown = d; lastValue = v; lastRejected = r; lastText = tx; return; }
      const t = nowMs();
      if (d && d !== lastDown) {
        pressed = { key: d, at: t };
        const key = layout.keys.find((k) => k.id === d);
        if (key?.kind === 'digit' && motion.digitFlight) flights = [...flights.filter((f) => t - f.at < FLIGHT_MS), { key: d, label: key.label, at: t }];
        kick(Math.max(PRESS_MS, RING_MS, FLIGHT_MS));
      }
      if (lastValue !== null && v !== lastValue) { commitAt = t; rollFrom = lastText; kick(Math.max(COMMIT_MS, ROLL_MS)); }
      if (r === 'outOfRange' && lastRejected !== 'outOfRange') { shakeFrom = t; kick(SHAKE_MS); }
      lastDown = d;
      lastValue = v;
      lastRejected = r;
      lastText = tx;
    });
  });
  let shake = $derived(fxLive && motion.commitFlash ? shakeAt(now - shakeFrom) : 0);
  let rolling = $derived(fxLive && motion.valueRoll && !pending && now - commitAt < ROLL_MS && layout.display);
  let handKey = $derived(demo?.last ? layout.keys.find((k) => k.id === demo.last.key) : null);
</script>

<!-- data-np-*: the Demo typing, a key held, for the checks to read. -->
<svg
  class="numpad"
  data-np-demo={demoPlaying ? motion.demo : ''}
  data-np-held={held ? '1' : '0'}
  viewBox="0 0 {Math.max(1, width)} {Math.max(1, height)}"
  width={Math.max(1, width)}
  height={Math.max(1, height)}
  preserveAspectRatio="none"
  aria-hidden="true"
>
  {#if layout.display}
    <rect
      x={layout.display.x} y={layout.display.y}
      width={layout.display.width} height={layout.display.height}
      rx="3" fill={displayCss} stroke={borderCss} stroke-width="1"
    />
    <text
      x={layout.display.x + layout.display.width - 6}
      y={layout.display.y + layout.display.height / 2}
      text-anchor="end" dominant-baseline="central"
      font-family="ui-monospace, monospace" font-size={displayFont} fill={displayTextCss}
      transform={shake ? `translate(${shake.toFixed(2)} 0)` : undefined} opacity={rolling ? 0 : undefined}
    >{text}</text>
  {/if}

  {#if shows && layout.display}
    <g class="nmm-display">
      {#if rolling}
        <!-- The committed value rolling in, a character at a time from the right, inside the readout. -->
        {@const roll = rollAt(now - commitAt, rollFrom, text)}
        {@const cw = displayFont * 0.6}
        {@const right = layout.display.x + layout.display.width - 6}
        <svg class="nmm-roll" x={layout.display.x} y={layout.display.y} width={layout.display.width} height={layout.display.height}
             viewBox={`${layout.display.x} ${layout.display.y} ${layout.display.width} ${layout.display.height}`} overflow="hidden">
          {#each roll.chars as ch, i (i)}
            {@const cx = right - (roll.chars.length - 1 - i) * cw - cw / 2}
            {@const cy = layout.display.y + layout.display.height / 2}
            {#if ch.f < 1}
              <text x={cx} y={(cy - ch.f * layout.display.height).toFixed(2)} text-anchor="middle" dominant-baseline="central" font-family="ui-monospace, monospace" font-size={displayFont} fill={displayTextCss} opacity={(1 - ch.f).toFixed(3)}>{ch.before}</text>
            {/if}
            <text x={cx} y={(cy + (1 - ch.f) * layout.display.height).toFixed(2)} text-anchor="middle" dominant-baseline="central" font-family="ui-monospace, monospace" font-size={displayFont} fill={displayTextCss}>{ch.now}</text>
          {/each}
        </svg>
      {/if}
      {#if fxLive && motion.cursor && pending && cursorOn(now)}
        <rect class="nmm-cursor" x={layout.display.x + layout.display.width - 5} y={layout.display.y + layout.display.height * 0.2} width="2" height={layout.display.height * 0.6} fill={displayTextCss} />
      {/if}
      {#if fxLive && motion.commitFlash}
        {@const f = flashAt(now - commitAt, COMMIT_MS)}
        {#if f > 0}
          <rect class="nmm-commit" x={layout.display.x} y={layout.display.y} width={layout.display.width} height={layout.display.height} rx="3" fill={displayTextCss} fill-opacity={(0.35 * f).toFixed(3)} />
        {/if}
      {/if}
      {#if motion.rangeBar}
        {@const share = rangeShare(pending ? Number.parseInt(pending, 10) - cfg.displayOffset : value, cfg.min, cfg.max)}
        <rect class="nmm-range-track" x={layout.display.x + 3} y={layout.display.y + layout.display.height - 4} width={Math.max(0, layout.display.width - 6)} height="2" rx="1" fill="rgba(255,255,255,0.12)" />
        <rect class="nmm-range" x={layout.display.x + 3} y={layout.display.y + layout.display.height - 4} width={(Math.max(0, layout.display.width - 6) * share).toFixed(2)} height="2" rx="1" fill={displayTextCss} />
      {/if}
    </g>
  {/if}

  {#each layout.keys as key (key.id)}
    {#if !key.hidden}
      <rect
        x={key.x} y={key.y} width={key.width} height={key.height}
        rx="3"
        fill={down === key.id ? keyDownCss : (key.kind === 'digit' ? keyCss : actionCss)}
        stroke={borderCss} stroke-width="1"
      />
      <text
        x={key.x + key.width / 2} y={key.y + key.height / 2}
        text-anchor="middle" dominant-baseline="central"
        font-family="ui-sans-serif, system-ui, sans-serif" font-size={keyFont(key)} fill={labelCss}
      >{key.label}</text>
    {/if}
  {/each}

  {#if shows}
    <g class="nmm">
      {#if fxLive && (motion.pressFlash || motion.keyRipple) && pressed.key}
        {@const key = layout.keys.find((k) => k.id === pressed.key)}
        {#if key}
          {#if motion.pressFlash}
            {@const f = flashAt(now - pressed.at)}
            {#if f > 0}
              <rect class="nmm-flash" x={key.x} y={key.y} width={key.width} height={key.height} rx="3" fill="#ffffff" fill-opacity={(0.55 * f).toFixed(3)} />
            {/if}
          {/if}
          {#if motion.keyRipple}
            {@const k = ringAt(now - pressed.at)}
            {#if k}
              {@const g = 2 + 10 * k.grow}
              <rect class="nmm-ripple" x={key.x - g} y={key.y - g} width={key.width + 2 * g} height={key.height + 2 * g} rx={3 + g} fill="none" stroke={displayTextCss} stroke-width="1.5" stroke-opacity={k.a.toFixed(3)} />
            {/if}
          {/if}
        {/if}
      {/if}
      {#if fxLive && motion.digitFlight && layout.display}
        {#each flights as fl (`${fl.at}:${fl.key}`)}
          {@const f = flightAt(now - fl.at)}
          {@const key = layout.keys.find((k) => k.id === fl.key)}
          {#if f >= 0 && key}
            {@const x0 = key.x + key.width / 2}
            {@const y0 = key.y + key.height / 2}
            {@const x1 = layout.display.x + layout.display.width - 10}
            {@const y1 = layout.display.y + layout.display.height / 2}
            <text class="nmm-flight" x={(x0 + (x1 - x0) * f).toFixed(2)} y={(y0 + (y1 - y0) * f).toFixed(2)} text-anchor="middle" dominant-baseline="central"
                  font-family="ui-monospace, monospace" font-size={(keyFont(key) * (1 - 0.3 * f)).toFixed(2)} fill={displayTextCss} opacity={(1 - 0.5 * f).toFixed(3)}
                  style="font-weight:700;paint-order:stroke" stroke="rgba(0,0,0,0.7)" stroke-width="2.5">{fl.label}</text>
          {/if}
        {/each}
      {/if}
      {#if handKey}
        <!-- The Demo's hand, on the key it last pressed. -->
        <circle class="nmm-hand" cx={handKey.x + handKey.width / 2} cy={handKey.y + handKey.height / 2} r={Math.max(8, Math.min(handKey.width, handKey.height) * 0.42)} fill="none" stroke="rgba(255,255,255,0.9)" stroke-width="1.5" stroke-dasharray={demo.down ? '' : '3 3'} />
      {/if}
    </g>
  {/if}
</svg>

<style>
  .numpad {
    position: absolute;
    left: 0;
    top: 0;
    display: block;
    pointer-events: none;
    /* A key's ripple spreads past the pad's edge. */
    overflow: visible;
  }
</style>
