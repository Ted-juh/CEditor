<script>
  // Drum Pads — a grid of fixed-note trigger pads. Each shows its drum name and
  // MIDI note; pads in a choke group carry a small marker so you can see which
  // ones cut each other. Visual only; the playing lives in the preview surface,
  // which shares drumPadLayout geometry (pad = 8). Live state arrives via
  // DrumPads.__hits (pad ids currently sounding) and __last (the last hit).
  //
  // Its motion (utils/drumPadMotion.js; the Components showcase's Drum Pads), drawn here and never
  // sent: a struck pad flashing, rippling from where it was struck, sinking and springing back, its
  // light spilling onto its neighbours; a held pad lit as hard as it was struck, a glow left after it,
  // heat by how often it is struck, a choked pad pinched out; a roll's restrikes strobing and a flam's
  // grace note a ghost before the hit; the drum's name or the velocity thrown up, the header's last
  // hit sliding in; and a Demo groove struck by itself in Preview (`__testSignals`: never in a
  // plug-in), a hand taking it over. The strikes come from the preview surface (`__strikes`, each
  // numbered) or from the Demo. Only in Preview and the player (`live`), never on the editor's
  // canvas; under reduced motion nothing moves, and a held pad still shows how hard it was struck.
  import { onDestroy, untrack } from 'svelte';
  import {
    drumConfig, drumRows, drumCols, drumPads, drumMap, drumChannel,
    drumGeometry, padRect, PAD_MAP_LABELS, chokedBy,
    PAD_CORNERS, zonesEnabled, cornerAction, cornerRect,
  } from '../utils/drumPadLayout.js';
  import {
    drumMotionOf, drumMotionMoves, velocityShare, flashAt, rippleAt, pressAt, splashAt, padDistance, afterglowAt,
    heatAfter, heatStruck, snuffAt, rollFlashAt, graceAt, thrownAt, tickerAt, velocityText, demoPass,
    demoStrikesBetween, demoPlays, newStrikes, demoStepMs,
    FLASH_MS, RIPPLE_MS, PRESS_MS, SPLASH_MS, SPLASH_STEP_MS, SPLASH_REACH, AFTERGLOW_MS, HEAT_TAU_MS, SNUFF_MS,
    GRACE_MS, THROW_MS, TICKER_MS, DEMO_GATE_MS, DEMO_RING_MS,
  } from '../utils/drumPadMotion.js';
  import { performancePath } from '../utils/performanceShapes.js';

  let { control = null, width = 0, height = 0, live = false } = $props();
  // The header ticker's clip: an id of its own, as the editor's canvas draws the same control.
  const uid = $props.id();

  import PerformanceCell from './PerformanceCell.svelte';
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
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);

  let cfg = $derived(drumConfig(control));
  let face = $derived(cfg.padAppearance ?? 'flat');
  let radius = $derived(Math.max(0, Math.min(40, Number(cfg.padRadius) || 0)));
  let pads = $derived(drumPads(control));
  let origin = $derived(String(cfg.origin ?? 'bottomLeft'));
  // The corners carrying an action, once. Sixteen pads x four corners is a lot of ink for a map
  // that is the same on every pad, so it is computed here and drawn as a hint rather than a legend.
  let zoneCorners = $derived(zonesEnabled(cfg)
    ? PAD_CORNERS.map((c) => ({ corner: c, action: cornerAction(cfg, c) })).filter((z) => z.action !== 'none')
    : []);
  let hits = $derived(new Set(Array.isArray(cfg.__hits) ? cfg.__hits : []));
  let last = $derived(cfg.__last ?? null);
  // Notes arriving on the MIDI input (note input echo) — an outline, so a pad
  // a sequencer is playing never looks like one you struck.
  let echoSet = $derived(new Set(Array.isArray(cfg.__echo) ? cfg.__echo : []));

  let fieldCss = $derived(css(cfg.fieldColour, 'rgba(16,16,23,1)'));
  let padCss = $derived(css(cfg.padColour, 'rgba(23,23,32,1)'));
  let accentCss = $derived(css(cfg.accentColour, 'rgba(91,155,213,1)'));
  let hitCss = $derived(css(cfg.hitColour, 'rgba(242,201,76,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));
  let echoCss = $derived(css(cfg.echoColour, 'rgba(57,217,138,1)'));
  // Echo intensity: how hard each incoming note is being played (poly pressure
  // while a finger leans on the key, else its struck velocity). Undefined when
  // the sender gives us nothing to go on, in which case the echo just draws
  // full — never dimmer than it would have been before this existed.
  let echoLevels = $derived(cfg.__echoLevels ?? null);
  function echoAlpha(note, floor = 0.4) {
    const l = echoLevels?.[note];
    return l === undefined ? 1 : floor + (1 - floor) * Math.max(0, Math.min(1, l));
  }


  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  let showHeader = $derived(cfg.showHeader !== false);
  let headerH = $derived(showHeader ? 22 : 0);
  let geom = $derived(drumGeometry(width, height, drumRows(control), drumCols(control), PAD, headerH, 5, cfg));

  let cells = $derived(pads.map((p) => ({ p, r: padRect(geom, p.index, origin) })));
  // Text drops out on small pads rather than overflowing them.
  let labelFits = $derived(cfg.showLabels !== false && geom.cellH >= 26 && geom.cellW >= 34);
  let noteFits = $derived(cfg.showNotes !== false && geom.cellH >= 34 && geom.cellW >= 26);
  let narrow = $derived(width < 230);

  // --- Motion ------------------------------------------------------------------------------------
  let motion = $derived(drumMotionOf(cfg));
  let shows = $derived(live);                                  // information: how hard a held pad was struck
  let fxLive = $derived(live && !prefersReducedMotion());      // motion
  let velLit = $derived(shows && motion.velocityLight);
  let padById = $derived(new Map(pads.map((p) => [p.id, p])));
  let rectById = $derived(new Map(cells.map((c) => [c.p.id, c.r])));
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  let pass = $derived(demoOn ? demoPass(motion.demo, pads) : []);
  let rollGap = $derived(demoOn ? demoStepMs(motion.demo) / 2 : 90);

  // A clock of its own, while the Demo plays or something fades.
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn;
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

  // What was struck, remembered by when: the hand's (from the preview surface) and the Demo's.
  const KEEP_MS = Math.max(FLASH_MS, RIPPLE_MS, PRESS_MS, SPLASH_MS + SPLASH_REACH * SPLASH_STEP_MS, SNUFF_MS, GRACE_MS, THROW_MS);
  let strikes = $state.raw([]);            // { pad, velocity, kind, x, y, at, demo }
  let heat = $state.raw(new Map());        // pad id -> { level, at }
  let lastVelocity = $state.raw(new Map()); // pad id -> how hard its latest hit was
  let released = $state.raw(new Map());    // pad id -> when it was let go (or will be, for the Demo's)
  let demoHeld = $state.raw(new Map());    // pad id -> until when a Demo strike holds it
  let head = $state.raw(null);             // the header's last hit: { text, prev, at }
  let handAt = -Infinity;

  function record(list) {
    if (!list.length) return;
    const t = nowMs();
    const kept = strikes.filter((s) => t - s.at < KEEP_MS);
    const nextHeat = motion.heat ? new Map(heat) : heat;
    const nextVel = new Map(lastVelocity);
    const nextReleased = new Map(released);
    const nextHeld = new Map(demoHeld);
    let nextHead = head;
    for (const strike of list) {
      const pad = padById.get(strike.pad);
      if (!pad) continue;
      kept.push(strike);
      if (strike.kind === 'choke') {
        if (strike.demo) { nextHeld.delete(pad.id); nextReleased.set(pad.id, strike.at); }
        continue;
      }
      if (motion.heat && strike.kind !== 'grace') {
        const was = nextHeat.get(pad.id);
        nextHeat.set(pad.id, { level: heatStruck(was ? heatAfter(was.level, strike.at - was.at) : 0, strike.velocity), at: strike.at });
      }
      if (strike.kind !== 'hit') continue;
      nextVel.set(pad.id, strike.velocity);
      nextHead = { text: `${pad.label} · ${pad.note}`, prev: nextHead?.text ?? null, at: strike.at };
      if (!strike.demo) continue;
      // The Demo's choke groups, as the hand's: a hat struck cuts the one still ringing.
      for (const other of chokedBy(pads, pad)) {
        const held = nextHeld.get(other.id);
        if (held !== undefined && held > strike.at) {
          kept.push({ pad: other.id, velocity: 0, kind: 'choke', x: 0.5, y: 0.5, at: strike.at, demo: true });
          nextHeld.delete(other.id);
          nextReleased.set(other.id, strike.at);
        }
      }
      const holds = strike.hold ?? DEMO_GATE_MS;
      nextHeld.set(pad.id, strike.at + holds);
      nextReleased.set(pad.id, strike.at + holds);
    }
    strikes = kept;
    heat = nextHeat;
    lastVelocity = nextVel;
    released = nextReleased;
    demoHeld = nextHeld;
    head = nextHead;
    kick(Math.max(KEEP_MS, motion.afterglow ? AFTERGLOW_MS + DEMO_RING_MS : 0, motion.heat ? HEAT_TAU_MS * 4 : 0, TICKER_MS));
  }

  // The hand's strikes, numbered by the preview surface; the ones there when it mounted are not replayed.
  let seen = untrack(() => Math.max(0, ...(Array.isArray(cfg.__strikes) ? cfg.__strikes : []).map((s) => Number(s?.seq) || 0)));
  $effect(() => {
    const list = cfg.__strikes;
    untrack(() => {
      const fresh = newStrikes(list, seen);
      if (!fresh.length) return;
      seen = fresh.at(-1).seq;
      if (!live) return;
      const t = nowMs();
      handAt = t;
      record(fresh.map((s) => ({ pad: s.pad, velocity: Number(s.velocity) || 100, kind: s.kind ?? 'hit', x: s.x ?? 0.5, y: s.y ?? 0.5, at: t, demo: false })));
    });
  });

  // A pad let go by the hand starts its afterglow.
  let lastHits = untrack(() => hits);
  $effect(() => {
    const h = hits;
    untrack(() => {
      const gone = [...lastHits].filter((id) => !h.has(id));
      lastHits = h;
      if (!gone.length || !fxLive) return;
      const t = nowMs();
      const next = new Map(released);
      for (const id of gone) next.set(id, t);
      released = next;
      kick(AFTERGLOW_MS);
    });
  });

  // The Demo: what the groove strikes as the clock passes it, while no hand is on the pads.
  let demoSince = -1;
  let demoAt = 0;
  let demoPlaying = $state(false);
  $effect(() => {
    const t = now;
    untrack(() => {
      const plays = demoOn && demoPlays(t, handAt, hits.size > 0);
      if (plays !== demoPlaying) demoPlaying = plays;
      if (!plays) {
        demoSince = -1;
        if (demoHeld.size) demoHeld = new Map();
        return;
      }
      if (demoSince < 0) { demoSince = t; demoAt = 0; }
      const to = t - demoSince;
      const fresh = demoStrikesBetween(motion.demo, demoAt, to, pass);
      demoAt = to;
      if (fresh.length) record(fresh.map((s) => ({ ...s, at: demoSince + s.at, demo: true })));
    });
  });

  let held = $derived.by(() => {
    if (!demoHeld.size) return hits;
    const out = new Set(hits);
    for (const [id, end] of demoHeld) if (end > now) out.add(id);
    return out;
  });

  /** How a pad looks now: sunk, flashed, splashed, glowing, warm, pinched out, strobing, ghosted. */
  function padLook(id, r) {
    const look = { press: undefined, flash: 0, splash: 0, glow: 0, heat: 0, snuff: null, strobe: 0, grace: null, share: 1 };
    if (velLit) look.share = velocityShare(lastVelocity.get(id) ?? 100);
    if (!fxLive) return look;
    let scale = 1;
    for (const s of strikes) {
      const age = now - s.at;
      if (age < 0) continue;
      if (s.pad === id) {
        if (s.kind === 'hit') {
          if (motion.flash) look.flash = Math.max(look.flash, flashAt(age) * (velLit ? velocityShare(s.velocity) : 1));
          if (motion.press) scale = Math.min(scale, pressAt(age, s.velocity));
        } else if (s.kind === 'roll') {
          if (motion.rollStrobe) look.strobe = Math.max(look.strobe, rollFlashAt(age, rollGap));
          if (motion.press) scale = Math.min(scale, 1 + (pressAt(age, s.velocity) - 1) * 0.5);
        } else if (s.kind === 'grace') {
          if (motion.flamFlash) { const g = graceAt(age); if (g && (!look.grace || g.alpha > look.grace.alpha)) look.grace = g; }
        } else if (s.kind === 'choke') {
          if (motion.chokeSnuff) { const n = snuffAt(age); if (n) look.snuff = n; }
        }
      } else if (motion.splash && s.kind === 'hit') {
        const from = rectById.get(s.pad);
        if (from) look.splash = Math.max(look.splash, splashAt(age, padDistance(from, r, geom.gap)));
      }
    }
    if (motion.afterglow && !held.has(id) && released.has(id)) look.glow = afterglowAt(now - released.get(id));
    if (motion.heat && heat.has(id)) { const h = heat.get(id); look.heat = heatAfter(h.level, now - h.at); }
    if (scale !== 1) {
      const cx = r.x + r.w / 2;
      const cy = r.y + r.h / 2;
      look.press = `translate(${cx.toFixed(2)} ${cy.toFixed(2)}) scale(${scale.toFixed(4)}) translate(${(-cx).toFixed(2)} ${(-cy).toFixed(2)})`;
    }
    return look;
  }
  const about = (r, scale) => {
    const cx = r.x + r.w / 2;
    const cy = r.y + r.h / 2;
    return `translate(${cx.toFixed(2)} ${cy.toFixed(2)}) scale(${scale.toFixed(4)}) translate(${(-cx).toFixed(2)} ${(-cy).toFixed(2)})`;
  };

  // Ripples and words go over every pad, so a ring crosses its neighbours and a word rises clear.
  let ripples = $derived(fxLive && motion.ripple ? strikes.filter((s) => s.kind === 'hit').map((s) => {
    const r = rectById.get(s.pad);
    const ring = r ? rippleAt(now - s.at) : null;
    return ring ? { key: `${s.pad}:${s.at}`, cx: r.x + s.x * r.w, cy: r.y + (1 - s.y) * r.h, r: Math.min(r.w, r.h) * 0.12 + ring.reach * Math.max(r.w, r.h) * 1.1, a: ring.alpha } : null;
  }).filter(Boolean) : []);
  // A pad's newest word only: a hat struck every eighth would stack its words faster than they rise.
  let words = $derived(fxLive && (motion.nameThrown || motion.velocityThrown) ? [...new Map(strikes.filter((s) => s.kind === 'hit' && s.at <= now).map((s) => [s.pad, s])).values()].flatMap((s) => {
    const r = rectById.get(s.pad);
    const pad = padById.get(s.pad);
    const t = r ? thrownAt(now - s.at) : null;
    if (!t) return [];
    const out = [];
    if (motion.nameThrown) out.push({ key: `n${s.pad}:${s.at}`, cls: 'drum-name-thrown', text: pad.label, x: r.x + r.w / 2, y: r.y + Math.min(14, r.h * 0.4) + t.dy, a: t.a, size: Math.max(9, Math.min(13, r.w * 0.2)) });
    if (motion.velocityThrown) out.push({ key: `v${s.pad}:${s.at}`, cls: 'drum-velocity-thrown', text: velocityText(s.velocity), x: r.x + s.x * r.w, y: r.y + (1 - s.y) * r.h + t.dy, a: t.a, size: Math.max(10, Math.min(15, r.w * 0.24)) });
    return out;
  }) : []);

  // The header's last hit: the Demo's while it plays, sliding in when asked to.
  let headLive = $derived(live && head !== null && (demoPlaying || motion.headerTicker));
  let headRight = $derived(headLive ? head.text : (last ? `${last.label} · ${last.note}`
    : (echoSet.size ? `IN · ${echoSet.size}` : `ch ${drumChannel(control)}`)));
  let slide = $derived(headLive && fxLive && motion.headerTicker ? tickerAt(now - head.at) : null);
  let headLit = $derived(headLive || !!last);
</script>

<!-- A light, a ghost or an outline over a pad, in the pad's own shape. -->
{#snippet overlay(r, cls, paint, transform)}
  {#if geom.form === 'rect'}
    <rect class={cls} x={r.x} y={r.y} width={r.w} height={r.h} rx={face === 'chamfer' ? 0 : radius} {transform}
      style={face === 'chamfer' ? `clip-path:polygon(8% 0,92% 0,100% 12%,100% 88%,92% 100%,8% 100%,0 88%,0 12%);transform-box:fill-box;` : undefined} {...paint} />
  {:else}
    <g {transform}><path class={cls} d={performancePath(geom.form, r.w, r.h)} transform={`translate(${r.x} ${r.y})`} {...paint} /></g>
  {/if}
{/snippet}

<!-- data-drum-*: whether the Demo plays, and per pad whether it is held, its heat and whether it is sunk, for the checks to read. -->
<svg class="drumpads" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}
  data-drum-demo={demoPlaying ? '1' : '0'}>
  {#if showHeader}
    <rect x={PAD} y={PAD - 4} width={Math.max(10, width - PAD * 2)} height={headerH - 4} rx="6" fill="rgba(20,20,32,1)" stroke="rgba(42,42,54,1)" />
    <text x={PAD + 9} y={PAD + 9} font-size="10" fill="rgba(232,232,238,1)" style="font-weight:600">
      {PAD_MAP_LABELS[drumMap(control)] ?? drumMap(control)}
    </text>
    {#if !narrow}
      <text x={width / 2} y={PAD + 9} font-size="9" fill={labelCss} text-anchor="middle" opacity="0.75">
        {drumRows(control)}×{drumCols(control)}
      </text>
    {/if}
    {#if slide}
      <!-- The last hit sliding in, the one before it sliding up and out, inside the header strip. -->
      <clipPath id={`${uid}-ticker`}><rect x={width / 2} y={PAD - 3} width={Math.max(1, width / 2 - PAD - 1)} height={headerH - 6} /></clipPath>
      <g clip-path={`url(#${uid}-ticker)`}>
        {#if head.prev && slide.outA > 0.01}
          <text class="drum-ticker-out" x={width - PAD - 8} y={PAD + 9 + slide.outDy} font-size="10" fill={hitCss} text-anchor="end" style="font-weight:600" opacity={slide.outA.toFixed(3)}>{head.prev}</text>
        {/if}
        <text class="drum-ticker" x={width - PAD - 8} y={PAD + 9 + slide.inDy} font-size="10" fill={hitCss} text-anchor="end" style="font-weight:600" opacity={slide.inA.toFixed(3)}>{head.text}</text>
      </g>
    {:else}
      <text class="drum-head-last" x={width - PAD - 8} y={PAD + 9} font-size="10" fill={headLit ? hitCss : (echoSet.size ? echoCss : labelCss)} text-anchor="end" style="font-weight:600" opacity={headLit || echoSet.size ? 1 : 0.6}>
        {headRight}
      </text>
    {/if}
  {/if}

  <rect x={geom.x0 - 2} y={geom.y0 - 2} width={geom.w + 4} height={geom.h + 4} rx="5" fill={fieldCss} stroke="rgba(0,0,0,0.5)" stroke-width="1" />

  {#each cells as c (c.p.id)}
    {@const isHit = held.has(c.p.id)}
    {@const solid = isHit && !velLit}
    {@const accent = c.p.colour ? css(c.p.colour, accentCss) : accentCss}
    {@const isEcho = echoSet.has(c.p.note)}
    {@const look = padLook(c.p.id, c.r)}
    <g class="drum-pad" data-pad={c.p.id} data-drum-held={isHit ? '1' : '0'} data-drum-heat={look.heat > 0 ? look.heat.toFixed(3) : undefined}
      data-drum-pressed={look.press ? '' : undefined} transform={look.press}>
    {#if geom.form !== 'rect'}
      <PerformanceCell form={geom.form} x={c.r.x} y={c.r.y} w={c.r.w} h={c.r.h} face={padCss} ink={labelCss} accent={isHit?hitCss:accent} active={solid} echo={isEcho} />
    {:else}
    {#if isHit}
      <rect x={c.r.x - 3} y={c.r.y - 3} width={c.r.w + 6} height={c.r.h + 6} rx="9" fill={hitCss} opacity={(0.22 * look.share).toFixed(3)} />
    {:else if isEcho}
      <rect x={c.r.x - 2} y={c.r.y - 2} width={c.r.w + 4} height={c.r.h + 4} rx="8" fill="none"
            stroke={echoCss} stroke-width="2" opacity={0.9 * echoAlpha(c.p.note)} />
    {/if}
    {#if face === 'raised'}
      <rect x={c.r.x + 2} y={c.r.y + 3} width={c.r.w} height={c.r.h} rx={radius} fill="black" opacity="0.55" />
    {/if}
    <rect x={c.r.x} y={c.r.y} width={c.r.w} height={c.r.h} rx={face === 'chamfer' ? 0 : radius}
          style={face === 'chamfer' ? `clip-path:polygon(8% 0,92% 0,100% 12%,100% 88%,92% 100%,8% 100%,0 88%,0 12%);transform-box:fill-box;` : ''}
          fill={solid ? hitCss : (isEcho ? 'rgba(30,40,36,1)' : (face === 'outline' ? 'none' : padCss))}
          stroke={isHit ? hitCss : (isEcho ? echoCss : 'rgba(44,44,56,1)')}
          stroke-opacity={isEcho && !isHit ? echoAlpha(c.p.note) : 1}
          stroke-width={isHit || isEcho ? 2 : 1} />
    {/if}
    {#if isHit && velLit}
      {@render overlay(c.r, 'drum-velocity-light', { fill: hitCss, opacity: look.share.toFixed(3) })}
    {/if}
    {#if look.heat > 0.01}
      {@render overlay(c.r, 'drum-heat', { fill: hitCss, opacity: (0.42 * look.heat).toFixed(3) })}
    {/if}
    {#if look.glow > 0.01}
      {@render overlay(c.r, 'drum-afterglow', { fill: hitCss, opacity: look.glow.toFixed(3) })}
    {/if}
    {#if look.splash > 0.01}
      {@render overlay(c.r, 'drum-splash', { fill: hitCss, opacity: look.splash.toFixed(3) })}
    {/if}
    {#if look.flash > 0.01}
      {@render overlay(c.r, 'drum-flash', { fill: '#ffffff', opacity: (0.85 * look.flash).toFixed(3) })}
    {/if}
    {#if look.strobe > 0.01}
      {@render overlay(c.r, 'drum-roll-strobe', { fill: '#ffffff', opacity: look.strobe.toFixed(3) })}
    {/if}
    {#if look.snuff}
      {@render overlay(c.r, 'drum-snuff', { fill: hitCss, opacity: look.snuff.alpha.toFixed(3) }, about(c.r, Math.max(0.001, look.snuff.size)))}
    {/if}
    {#if look.grace}
      {@render overlay(c.r, 'drum-grace', { fill: 'none', stroke: hitCss, 'stroke-width': 2, opacity: look.grace.alpha.toFixed(3) }, about(c.r, look.grace.scale))}
    {/if}
    {#if geom.form === 'rect'}
    {#if face === 'glass'}
      <rect x={c.r.x + 2} y={c.r.y + 2} width={Math.max(1, c.r.w - 4)} height={c.r.h * 0.42} rx={Math.min(radius, 8)} fill="white" opacity={isHit ? 0.08 : 0.19} />
    {:else if face === 'raised' || face === 'inset'}
      <path d={`M ${c.r.x + 5} ${c.r.y + c.r.h - 5} V ${c.r.y + 5} H ${c.r.x + c.r.w - 5}`} fill="none" stroke={face === 'raised' ? 'white' : 'black'} stroke-width="2" opacity={isHit ? 0.1 : 0.3} />
    {/if}
    <!-- the pad's own accent stripe: its per-pad colour, or the section accent -->
    <rect x={c.r.x + 6} y={c.r.y + 6} width={Math.max(2, c.r.w - 12)} height="3" rx="1.5"
          fill={isHit ? hitCss : accent} opacity={isHit ? 1 : 0.7} />
    {/if}
    {#if look.heat > 0.01}
      <rect class="drum-heat-bar" x={c.r.x + 6} y={c.r.y + c.r.h - 5} width={Math.max(0.5, (c.r.w - 12) * look.heat).toFixed(2)} height="2.5" rx="1.25" fill={hitCss} />
    {/if}
    {#if labelFits && c.r.w>=34 && c.r.h>=26}
      <text x={c.r.x + c.r.w / 2} y={c.r.y + c.r.h / 2 + (noteFits ? 1 : 4)}
            font-size={Math.max(8, Math.min(12, c.r.w * 0.19))}
            fill={geom.form === 'rect' && face === 'flat' ? (solid ? '#fff' : 'rgba(232,232,238,1)') : labelCss} text-anchor="middle" style="font-weight:600">{c.p.label}</text>
    {/if}
    {#if noteFits && c.r.w>=26 && c.r.h>=34}
      <text x={c.r.x + c.r.w / 2} y={c.r.y + c.r.h - 7} font-size="8.5"
            fill={isHit ? hitCss : labelCss} text-anchor="middle" opacity={isHit ? 1 : 0.6}>{c.p.note}</text>
    {/if}
    <!-- corner zones: a wedge in each corner that does something other than a plain hit. Drawn
         faintly and only when the pad is big enough to aim at one. -->
    {#each zoneCorners as z (z.corner)}
      {@const zr = cornerRect(c.r, cfg, z.corner)}
      {#if c.r.w >= 44 && c.r.h >= 34}
        <!-- An L along the two INNER edges of the corner square: it draws the boundary you have
             to land inside, which a filled wedge also does but with eight times the ink. Four
             corners on every pad of a sixteen-pad grid is sixty-four marks, so this has to be
             quiet or the labels lose. -->
        <path d={z.corner === 'topLeft' ? `M${zr.x} ${zr.y + zr.h} L${zr.x + zr.w} ${zr.y + zr.h} L${zr.x + zr.w} ${zr.y}`
               : z.corner === 'topRight' ? `M${zr.x} ${zr.y} L${zr.x} ${zr.y + zr.h} L${zr.x + zr.w} ${zr.y + zr.h}`
               : z.corner === 'bottomLeft' ? `M${zr.x} ${zr.y} L${zr.x + zr.w} ${zr.y} L${zr.x + zr.w} ${zr.y + zr.h}`
               : `M${zr.x + zr.w} ${zr.y} L${zr.x} ${zr.y} L${zr.x} ${zr.y + zr.h}`}
              fill="none" stroke={accent} stroke-width="1" opacity="0.5" stroke-linecap="round" />
      {/if}
    {/each}
    <!-- roll marker: this pad restrikes for as long as it is held. Three descending ticks, on the
         LEFT so it never fights the choke digit — a hi-hat is commonly both. -->
    {#if c.p.roll && c.r.w >= 30}
      {#each [0, 1, 2] as t (t)}
        <rect x={c.r.x + 7 + t * 3.5} y={c.r.y + c.r.h - 13 + t * 1.5} width="2" height={8 - t * 1.5}
              rx="1" fill={accent} opacity={0.9 - t * 0.2} />
      {/each}
    {/if}
    <!-- choke marker: pads carrying the same digit cut each other -->
    {#if c.p.choke > 0 && c.r.w >= 30}
      <circle cx={c.r.x + c.r.w - 10} cy={c.r.y + c.r.h - 10} r="6" fill="rgba(0,0,0,0.45)" stroke={accent} stroke-width="1" opacity="0.85" />
      <text x={c.r.x + c.r.w - 10} y={c.r.y + c.r.h - 7} font-size="7.5" fill={accent} text-anchor="middle" style="font-weight:700">{c.p.choke}</text>
    {/if}
    </g>
  {/each}

  {#each ripples as ring (ring.key)}
    <circle class="drum-ripple" cx={ring.cx.toFixed(2)} cy={ring.cy.toFixed(2)} r={ring.r.toFixed(2)} fill="none" stroke={hitCss} stroke-width="2" opacity={ring.a.toFixed(3)} />
  {/each}
  {#each words as word (word.key)}
    <text class={word.cls} x={word.x.toFixed(2)} y={word.y.toFixed(2)} font-size={word.size} fill={hitCss} text-anchor="middle"
      style="font-weight:700" stroke="rgba(0,0,0,0.55)" stroke-width="3" paint-order="stroke" opacity={word.a.toFixed(3)}>{word.text}</text>
  {/each}
</svg>

<style>
  .drumpads { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
