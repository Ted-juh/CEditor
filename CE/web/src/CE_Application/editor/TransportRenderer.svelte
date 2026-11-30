<script>
  // Transport — play button, tempo, and a bar.beat.tick readout with a beat
  // pulse. Visual only; the clock lives in stores/transport.js. Live state
  // arrives via Transport.__running / __beats / __bpm / __locked.
  //
  // Its motion (utils/transportMotion.js; the Components showcase's Transport), drawn here and never
  // anything the clock does: the face flashing on the beat, a lamp for each beat of the bar, a
  // metronome's needle, a ring from the play button as a bar begins; the bar number rolling over, a line
  // through the bar, where it is in its loop, the count-in's numbers thrown up; the tempo pulsing, the
  // off-beats drawn as late as the swing plays them; and a Demo clock drawn running in Preview
  // (`__testSignals`: never in a plug-in), never the real one, which takes its place when it runs. Only
  // in Preview and the player (`live`); under reduced motion nothing moves, and the lamps, the line
  // and the loop still say where it is. behaviourColours.mjs counts the beat-coloured rings and words
  // while the clock is idle, so none of this draws one then.
  import { onDestroy, untrack } from 'svelte';
  import {
    transportMotionOf, transportMoves, demoClockAt, demoRuns, beatOfBar, barOf, flashAt, pendulumAt, ringAt, rollAt,
    barShare, loopShare, countInNumber, thrownAt, tempoPulseAt, swungEighths, eighthAt, RING_MS, ROLL_MS, THROW_MS,
  } from '../utils/transportMotion.js';
  import {
    transportConfig, transportBpm, transportSource, transportSignature,
    formatBarBeat, transportGeometry, transportButtonRect,
    TRANSPORT_SOURCE_LABELS, loopRegion, formatLoopRange, formatCountIn,
  } from '../utils/transportLayout.js';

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

  let cfg = $derived(transportConfig(control));
  let geom = $derived(transportGeometry(width, height, PAD));
  let btn = $derived(transportButtonRect(geom));

  let realRunning = $derived(cfg.__running === true);
  let realBeats = $derived(n(cfg.__beats, 0));
  let src = $derived(transportSource(control));
  let host = $derived(src === 'host');
  // Both "following" sources behave the same here: the tempo shown is the one
  // being RECEIVED, and there's a not-locked-yet state to distinguish.
  let external = $derived(src === 'external' || host);
  // Following an external clock, the tempo shown is the one being RECEIVED, not
  // the one configured — otherwise the readout quietly lies about the rig.
  let bpm = $derived(external ? n(cfg.__bpm, transportBpm(control)) : transportBpm(control));
  let locked = $derived(cfg.__locked === true);
  let sig = $derived(transportSignature(control));

  let faceCss = $derived(css(cfg.faceColour, 'rgba(20,20,32,1)'));
  let accentCss = $derived(css(cfg.accentColour, 'rgba(57,217,138,1)'));
  let beatCss = $derived(css(cfg.beatColour, 'rgba(242,201,76,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  // The pulse flashes on the beat, and harder on the downbeat, so you can read
  // the position without reading the numbers.
  let beatPhase = $derived(beats - Math.floor(beats));
  let onBeat = $derived(running && beatPhase < 0.18);
  let downbeat = $derived(Math.floor(beats) % Math.max(1, sig.beats) === 0);

  // Count-in: the readout becomes the countdown, because during a count-in the
  // bar you're parked on is not the information anyone wants.
  let realCountingIn = $derived(cfg.__countingIn === true);
  let realCountLeft = $derived(n(cfg.__countInLeft, 0));

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(transportMotionOf(cfg));
  let shows = $derived(live);                                   // information: the lamps, the line, the loop
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false && !external);
  let realBusy = $derived(realRunning || realCountingIn);

  // A clock of its own, while the Demo runs or something fades; the real clock's publishes redraw it too.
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

  // The Demo clock: drawn only, at its own tempo and through its own loop, and only while the real one
  // is idle (and for a while after it stops, so a Stop is seen to stop).
  let demoSince = $state(-1);
  let stoppedAt = $state(-1);
  let wasBusy = false;
  $effect(() => {
    const busy = realBusy;
    untrack(() => { if (wasBusy && !busy) { stoppedAt = nowMs(); kick(16); } wasBusy = busy; });
  });
  let demoRunning = $derived(demoOn && demoRuns(now, stoppedAt, realBusy));
  $effect(() => { if (demoRunning) untrack(() => { if (demoSince < 0) demoSince = nowMs(); }); else untrack(() => { demoSince = -1; }); });
  let demo = $derived(demoRunning && demoSince >= 0
    ? demoClockAt(motion.demo, now - demoSince, { bpm: transportBpm(control), perBar: sig.beats, countInBars: n(cfg.countInBars, 0), loop: loopActive ? region : null })
    : null);
  // What is drawn: the Demo's clock, or the real one.
  let running = $derived(demo ? demo.running : realRunning);
  let beats = $derived(demo ? demo.beats : realBeats);
  let countingIn = $derived(demo ? demo.countingIn : realCountingIn);
  let countLeft = $derived(demo ? demo.countLeft : realCountLeft);
  // The loop range is drawn from the CONFIG, not from live state, so the author
  // can see it while editing rather than only once the clock is running.
  let region = $derived(loopRegion(control, sig.beats));
  let loopActive = $derived(region.enabled && !external);

  let showPosition = $derived(cfg.showPosition !== false && geom.w >= 150);

  // What the clock did, remembered by when: a bar begun (the ring, the roll), a count thrown.
  let barAt = $state(-1);
  let prevReadout = $state('');
  let counts = $state.raw([]);              // { n, at }
  let lastBar = null;
  let lastCount = 0;
  let lastReadout = '';
  $effect(() => {
    const bar = running ? barOf(beats, sig.beats) : null;
    const count = countingIn ? countInNumber(countLeft, sig.beats) : 0;
    const readout = readoutText;
    untrack(() => {
      const t = nowMs();
      if (fxLive && bar !== null && lastBar !== null && bar !== lastBar) {
        barAt = t;
        prevReadout = lastReadout;
        kick(Math.max(RING_MS, ROLL_MS));
      }
      if (fxLive && motion.countInThrown && count && count !== lastCount) {
        counts = [...counts.filter((c) => t - c.at < THROW_MS), { n: count, at: t }].slice(-4);
        kick(THROW_MS);
      }
      lastBar = bar;
      lastCount = count;
      lastReadout = readout;
    });
  });
  let readoutText = $derived(countingIn ? `−${formatCountIn(countLeft, sig.beats)}` : formatBarBeat(beats, sig));
  let flash = $derived(fxLive && motion.beatFlash && running ? flashAt(beats, sig.beats) : 0);
  let ring = $derived(fxLive && motion.downbeatRing && barAt >= 0 ? ringAt(now - barAt) : null);
  let roll = $derived(fxLive && motion.barOdometer && barAt >= 0 && now - barAt < ROLL_MS && prevReadout ? rollAt(now - barAt) : null);
  let pulse = $derived(fxLive && motion.tempoPulse && running ? tempoPulseAt(beats) : 1);
  let thrownCounts = $derived(fxLive ? counts.map((c) => ({ ...c, t: thrownAt(now - c.at) })).filter((c) => c.t) : []);
  let tempoX = $derived(btn.x + btn.w + 12);
  const uid = $props.id();
  let bpmSize = $derived(Math.max(13, Math.min(22, geom.h * 0.42)));
</script>

<svg data-tr-demo={demo ? '1' : '0'} data-tr-beats={beats.toFixed(3)} data-tr-running={running ? '1' : '0'} class="transport" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
<!-- data-tr-*: whether the Demo's clock is drawn and where it is, for the checks to read. -->
  <rect x={geom.x} y={geom.y} width={geom.w} height={geom.h} rx="6" fill={faceCss} stroke={tone('rgba(42,42,54,1)')} />
  {#if flash > 0.01}
    <rect class="tr-flash" x={geom.x} y={geom.y} width={geom.w} height={geom.h} rx="6" fill={beatCss} opacity={(0.28 * flash).toFixed(3)} />
  {/if}
  {#if shows && motion.loopSweep && loopActive}
    <!-- Where it is in its loop: a track along the top, a marker on it. -->
    <rect class="tr-loop" x={geom.x + 6} y={geom.y + 2} width={Math.max(1, geom.w - 12)} height="3" rx="1.5" fill={accentCss} opacity="0.25" />
    {#if running}
      <rect class="tr-loop-head" x={geom.x + 6 + loopShare(beats, region) * Math.max(1, geom.w - 12) - 1.5} y={geom.y + 1} width="3" height="5" rx="1.5" fill={accentCss} />
    {/if}
  {/if}
  {#if shows && motion.swingLean}
    <!-- The bar's eighths, the off-beats as late as the swing plays them, the one playing lit. -->
    {@const eighths = swungEighths(sig.beats, cfg.swing)}
    {@const playing = running ? eighthAt(beats, sig.beats, cfg.swing) : -1}
    {#each eighths as e, i (i)}
      {@const x = tempoX + e.at * Math.max(1, geom.x + geom.w - 12 - tempoX)}
      <line class="tr-swing" data-lit={i === playing ? '1' : '0'} x1={x} y1={geom.y + 6} x2={x} y2={geom.y + (e.off ? 9 : 11)}
        stroke={i === playing ? accentCss : labelCss} stroke-width={i === playing ? 2 : 1.2} opacity={i === playing ? 1 : 0.55} />
    {/each}
  {/if}

  <!-- play / stop -->
  <rect x={btn.x} y={btn.y} width={btn.w} height={btn.h} rx="6"
        fill={running ? accentCss : tone('rgba(28,28,38,1)')} opacity={running ? 0.9 : 1}
        stroke={countingIn ? beatCss : running ? accentCss : tone('rgba(58,58,72,1)')} />
  {#if countingIn}
    <!-- armed, not yet playing: a pulsing ring rather than the play or stop face -->
    <circle cx={btn.x + btn.w / 2} cy={btn.y + btn.h / 2} r="7" fill="none" stroke={beatCss} stroke-width="2" />
  {:else if running}
    <rect x={btn.x + btn.w / 2 - 6} y={btn.y + btn.h / 2 - 6} width="4.5" height="12" rx="1" fill={tone('#0b0b10')} />
    <rect x={btn.x + btn.w / 2 + 1.5} y={btn.y + btn.h / 2 - 6} width="4.5" height="12" rx="1" fill={tone('#0b0b10')} />
  {:else}
    <path d={`M ${btn.x + btn.w / 2 - 4} ${btn.y + btn.h / 2 - 7} L ${btn.x + btn.w / 2 + 7} ${btn.y + btn.h / 2} L ${btn.x + btn.w / 2 - 4} ${btn.y + btn.h / 2 + 7} Z`}
          fill={accentCss} />
  {/if}

  {#if ring}
    <circle class="tr-ring" cx={btn.x + btn.w / 2} cy={btn.y + btn.h / 2} r={(btn.w / 2 + ring.reach * btn.w * 0.6).toFixed(2)} fill="none" stroke={accentCss} stroke-width="2" opacity={ring.alpha.toFixed(3)} />
  {/if}
  <!-- tempo -->
  <text class="tr-bpm" x={tempoX} y={geom.y + geom.h * 0.52} font-size={bpmSize}
        fill={tone('rgba(232,232,238,1)')} style="font-weight:700"
        transform={pulse === 1 ? undefined : `translate(${tempoX.toFixed(2)} ${(geom.y + geom.h * 0.52).toFixed(2)}) scale(${pulse.toFixed(4)}) translate(${(-tempoX).toFixed(2)} ${(-(geom.y + geom.h * 0.52)).toFixed(2)})`}>{bpm.toFixed(1)}</text>
  {#if fxLive && motion.pendulum}
    <!-- A metronome's needle beside the tempo: at one end on each beat. -->
    {@const px = tempoX + bpm.toFixed(1).length * bpmSize * 0.58 + 16}
    {@const py = geom.y + geom.h - 5}
    {@const len = geom.h * 0.66}
    {@const a = (running ? pendulumAt(beats) : 0)}
    <g class="tr-pendulum" data-angle={a.toFixed(1)} transform={`rotate(${a.toFixed(2)} ${px.toFixed(2)} ${py.toFixed(2)})`}>
      <line x1={px} y1={py} x2={px} y2={py - len} stroke={labelCss} stroke-width="1.5" stroke-linecap="round" />
      <rect x={px - 3} y={py - len * 0.62} width="6" height="4" rx="1" fill={accentCss} />
    </g>
    <circle cx={px} cy={py} r="2" fill={labelCss} />
  {/if}
  <text x={btn.x + btn.w + 12} y={geom.y + geom.h - 8} font-size="8.5" fill={labelCss} opacity="0.75">
    BPM · {sig.beats}/{sig.unit}{external ? ` · ${locked ? (host ? 'HOST' : 'EXT') : (host ? 'HOST · no DAW' : 'EXT · no clock')}` : ''}{loopActive ? ` · ⟲ ${formatLoopRange(region)}` : ''}
  </text>

  <!-- position + beat pulse -->
  {#if showPosition}
    {#if roll}
      <!-- The bar rolling over: the new readout rising into place, the old one out, inside the readout's own line. -->
      {@const size = Math.max(11, bpmSize * 0.78)}
      <clipPath id={`${uid}-roll`}><rect x={geom.x + geom.w * 0.45} y={geom.y + geom.h * 0.52 - size} width={geom.w * 0.55 - 6} height={size + 4} /></clipPath>
      <g clip-path={`url(#${uid}-roll)`}>
        <text class="tr-roll-out" x={geom.x + geom.w - 10} y={geom.y + geom.h * 0.52 + roll.outDy} font-size={size} fill={labelCss} text-anchor="end" style="font-weight:600" opacity={roll.outA.toFixed(3)}>{prevReadout}</text>
        <text class="tr-roll-in" x={geom.x + geom.w - 10} y={geom.y + geom.h * 0.52 + roll.inDy} font-size={size} fill={labelCss} text-anchor="end" style="font-weight:600" opacity={roll.inA.toFixed(3)}>{readoutText}</text>
      </g>
    {:else}
    <text x={geom.x + geom.w - 10} y={geom.y + geom.h * 0.52} font-size={Math.max(11, bpmSize * 0.78)}
          fill={countingIn ? beatCss : labelCss} text-anchor="end" style="font-weight:600">
      {readoutText}
    </text>
    {/if}
    <circle cx={geom.x + geom.w - 14} cy={geom.y + geom.h - 12} r={onBeat ? (downbeat ? 5 : 3.5) : 2.5}
            fill={onBeat ? beatCss : tone('rgba(80,80,92,1)')} />
  {/if}
  {#if shows && motion.beatLamps}
    <!-- A lamp for each beat of the bar, left of the pip, the one it is on lit (the downbeat's bigger). -->
    {@const on = running ? beatOfBar(beats, sig.beats) : -1}
    {#each Array.from({ length: sig.beats }, (_, i) => i) as i (i)}
      <circle class="tr-lamp" data-lit={i === on ? '1' : '0'} cx={geom.x + geom.w - 30 - (sig.beats - 1 - i) * 10} cy={geom.y + geom.h - 12}
        r={i === 0 ? 3.2 : 2.6} fill={i === on ? beatCss : tone('rgba(70,70,84,1)')} />
    {/each}
  {/if}
  {#if shows && motion.barProgress}
    <rect class="tr-progress" x={geom.x + 3} y={geom.y + geom.h - 3} width={Math.max(0, (geom.w - 6) * (running ? barShare(beats, sig.beats) : 0)).toFixed(2)} height="2" rx="1" fill={accentCss} />
  {/if}
  {#each thrownCounts as c (c.at)}
    <!-- The count-in's numbers, big over the face, each thrown up as its beat comes. -->
    {@const cx = geom.x + geom.w / 2}
    {@const cy = geom.y + geom.h * 0.72}
    <text class="tr-count" x={cx} y={cy + c.t.dy} font-size={geom.h * 0.7} fill={beatCss} text-anchor="middle" style="font-weight:800"
      stroke="rgba(0,0,0,0.5)" stroke-width="3" paint-order="stroke" opacity={c.t.a.toFixed(3)}
      transform={`translate(${cx.toFixed(2)} ${(cy + c.t.dy).toFixed(2)}) scale(${c.t.scale.toFixed(3)}) translate(${(-cx).toFixed(2)} ${(-(cy + c.t.dy)).toFixed(2)})`}>{c.n}</text>
  {/each}

  <!-- external, unlocked: say so rather than showing a frozen readout -->
  {#if external && !locked}
    <rect x={geom.x} y={geom.y} width={geom.w} height={geom.h} rx="6" fill="none"
          stroke={beatCss} stroke-width="1" stroke-dasharray="3 3" opacity="0.7" />
  {/if}
</svg>

<style>
  .transport { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
