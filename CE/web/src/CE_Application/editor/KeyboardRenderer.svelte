<script>
  // Keyboard — a piano keyboard that sends notes on click or touch.
  //
  // Visual only. The geometry is `keyboardLayout.js` over the Zone Splitter's key maths, and the
  // held set and musical context are injected by the preview surface — the editor draws the
  // keyboard at rest, which is the right thing for an editor to show.
  //
  // Whites are drawn first and blacks over them, because a black key overlaps its neighbours and
  // painter's order is the only thing that decides which one you see. `keyboardKeys` returns them
  // in that order already, so this file does not re-sort and cannot disagree with the hit test.
  //
  // HOW A KEY GOES DOWN AND LIGHTS (keyboardLook; the Keyboard showcase, phase 2). Each key is its
  // own colour with its light laid over it: the light is the held colour (or the velocity's or the
  // pitch's), shown while the key sounds and faded out over the afterglow once it is let go. With
  // `dip` travel a key has a front lip that closes up as it goes down and a shadow from the keys
  // behind, eased over the press and release times, and a spring carries it past rest on the way
  // up. All of it is transitions on opacity and transform, which both engines ease alike. At the
  // defaults (flat, the held colour, no afterglow) a key draws exactly as it always did.
  //
  // ITS KEYS AS PARTS (keyboardPartNames): every key, the keys held and the keys in the key, each
  // reached by the animations put on it (CanvasControl passes what is playing on each, as on a
  // meter's lamps). A key's place along the keyboard ranks it for a stagger, and the key last gone
  // down is "the chosen", so a ripple runs out from it. A key's moves play on its group; a colour
  // frame paints the key itself (`--ce-kf-shape`).
  import { keyboardConfig, keyboardContext, keyboardKeys, keyboardLook, keyLightCss, keyboardRange, KEYBOARD_PARTS } from '../utils/keyboardLayout.js';
  import { animationDeclaration, colourVariables } from '../utils/keyframeAnimation.js';
  import { optionRankVars } from '../utils/optionStagger.js';

  let { control = null, width = 0, height = 0, held = [], context = null, partAnimations = null, partColours = null } = $props();

  function css(hex, fallback = 'rgba(255,255,255,0.9)') {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      const a = parseInt(s.slice(0, 2), 16) / 255;
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${a})`;
    }
    return fallback;
  }

  let cfg = $derived(keyboardConfig(control));
  let look = $derived(keyboardLook(control));
  let keys = $derived(keyboardKeys(control, width, height, {
    held: cfg.__held ?? held,
    context: cfg.__context ?? context ?? keyboardContext(control),
  }));
  let whiteCss = $derived(css(cfg.whiteColour, 'rgba(232,232,232,1)'));
  let blackCss = $derived(css(cfg.blackColour, 'rgba(26,26,26,1)'));
  let outCss = $derived(css(cfg.outOfKeyColour, 'rgba(154,154,154,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(85,85,85,1)'));

  // The velocity each key was last played at, so a key fading after it is let go keeps the colour
  // it was lit in. Notes, echoes and the demo all bring theirs (`__velocities`).
  const lastVelocity = new Map();
  let velocities = $derived(cfg.__velocities ?? {});
  function velocityOf(note) {
    const v = velocities[note];
    if (Number.isFinite(Number(v))) lastVelocity.set(note, Number(v));
    return lastVelocity.get(note) ?? Number(cfg.velocity ?? 100);
  }

  function fillFor(key) {
    if (!key.inKey) return key.black ? blackCss : outCss;
    return key.black ? blackCss : whiteCss;
  }
  function lightFor(key) {
    return keyLightCss(look, { note: key.note, velocity: velocityOf(key.note), held: cfg.heldColour ?? 'FF5B9BD5', key: key.black ? cfg.blackColour : cfg.whiteColour });
  }

  // A REFUSED KEY IS DRAWN DEAD, and only under `refuse`.
  //
  // Out-of-key shading says "that one is not in the key", which under `off` and `quantize` is all
  // there is to say — the key still sounds something. Under `refuse` it sounds NOTHING, and a player
  // who finds that out by pressing and hearing silence concludes the panel is broken rather than
  // that the panel is doing what its author asked for. So the two are drawn differently: heavier
  // dim, no label, and a cursor that says the key is not for pressing.
  function opacityFor(key) {
    if (key.refused) return 0.34;
    return key.inKey ? 1 : 0.72;
  }

  // The action's timing, as custom properties the transitions read: down over the press time, up
  // over the release time, past rest by the spring.
  let actionStyle = $derived.by(() => {
    const overshoot = (1 + look.spring * 2.2).toFixed(2);
    return `--kb-press:${look.pressMs}ms; --kb-release:${look.releaseMs}ms; --kb-release-ease:cubic-bezier(0.3, ${overshoot}, 0.5, 1); --kb-afterglow:${look.afterglowMs}ms;`;
  });
  let dip = $derived(look.travel === 'dip');

  // What plays on each of its parts, and where each key comes along the keyboard.
  let range = $derived(keyboardRange(control));
  let partPlay = $derived.by(() => {
    if (!partAnimations && !partColours) return null;
    const of = (part) => ({ list: partAnimations?.get?.(part) ?? [], channels: partColours?.get?.(part) ?? null });
    const out = Object.fromEntries(KEYBOARD_PARTS.map((part) => [part, of(part)]));
    return Object.values(out).some((p) => p.list.length || p.channels) ? out : null;
  });
  // The key last gone down: what a ripple runs out from.
  let heldBefore = new Set();
  let lastDown = null;
  let chosenNote = $derived.by(() => {
    const now = keys.filter((key) => key.held).map((key) => key.note);
    for (const note of now) if (!heldBefore.has(note)) lastDown = note;
    heldBefore = new Set(now);
    return lastDown;
  });
  function keyPlay(key) {
    if (!partPlay) return { vars: '', moves: '' };
    const [every, sounding, inScale] = KEYBOARD_PARTS.map((part) => partPlay[part]);
    const list = [...every.list, ...(key.held ? sounding.list : []), ...(key.inKey ? inScale.list : [])];
    const channels = (key.held && sounding.channels) || (key.inKey && inScale.channels) || every.channels;
    const count = range.highNote - range.lowNote + 1;
    const chosen = chosenNote === null ? -1 : chosenNote - range.lowNote;
    return {
      vars: optionRankVars(key.note - range.lowNote, count, chosen) + colourVariables(channels),
      moves: animationDeclaration(list, { svg: true }),
    };
  }
  let glowId = `kb-glow-${Math.random().toString(36).slice(2, 9)}`;
  let lit = $derived(keys.filter((key) => key.held));
  let guide = $derived.by(() => {
    if (!look.lightGuide || !keys.length) return [];
    const pad = Number(cfg.padding ?? 6);
    const whiteW = keys.find((k) => !k.black)?.rect.w ?? 10;
    const r = Math.max(1.2, Math.min(2.8, whiteW * 0.16));
    return keys.map((key) => ({ note: key.note, held: key.held, black: key.black, cx: key.rect.x + key.rect.w / 2, cy: pad + look.guideH / 2 - 1, r }));
  });
</script>

<svg class="keyboard" class:dip viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} width={width} height={height} aria-hidden="true" style={actionStyle}>
  {#if look.glow > 0 || look.lightGuide}
    <defs>
      <filter id={glowId} x="-80%" y="-40%" width="260%" height="180%">
        <feGaussianBlur stdDeviation={2 + look.glow * 3} />
      </filter>
    </defs>
  {/if}
  {#each guide as led (led.note)}
    <!-- A light guide: a lamp over each key, lit while it sounds and fading with its afterglow. -->
    <circle class="kb-led" cx={led.cx} cy={led.cy} r={led.r} fill={css(cfg.heldColour, 'rgba(91,155,213,1)')} opacity="0.16" />
    <circle class="kb-led-lit" class:on={led.held} cx={led.cx} cy={led.cy} r={led.r} fill={lightFor({ note: led.note, black: led.black })} />
  {/each}
  {#each keys as key, i (key.note)}
    {@const play = keyPlay(key)}
    <g style={play.vars}>
    <g class="kb-key" class:black={key.black} class:down={key.held} data-key={key.note} data-key-i={i} data-part-moves={play.moves ? '' : undefined} opacity={opacityFor(key)} style={play.moves}>
      <rect
        x={key.rect.x} y={key.rect.y} width={Math.max(0.5, key.rect.w)} height={Math.max(0.5, key.rect.h)}
        rx={key.black ? 1.5 : 2}
        fill={fillFor(key)}
        stroke="rgba(0,0,0,0.55)"
        stroke-width={key.black ? 0 : 0.75}
        class:refused={key.refused}
        style={play.vars ? 'animation: var(--ce-kf-shape, none);' : undefined}
      />
      <!-- Its light: the held colour while it sounds, faded over the afterglow once let go. -->
      <rect
        class="kb-light"
        class:on={key.held}
        x={key.rect.x} y={key.rect.y} width={Math.max(0.5, key.rect.w)} height={Math.max(0.5, key.rect.h)}
        rx={key.black ? 1.5 : 2}
        fill={lightFor(key)}
        stroke="rgba(0,0,0,0.55)"
        stroke-width={key.black ? 0 : 0.75}
        style={play.vars && key.held ? 'animation: var(--ce-kf-shape, none);' : undefined}
      />
      {#if dip}
        <!-- The action: a front lip that closes up as the key goes down, and the shadow of the
             keys behind falling on it. -->
        {@const lipH = Math.max(1.5, Math.min(6, key.rect.h * (key.black ? 0.12 : 0.07)))}
        <rect class="kb-lip" x={key.rect.x + 0.5} y={key.rect.y + key.rect.h - lipH} width={Math.max(0.5, key.rect.w - 1)} height={lipH}
          rx="1" fill={key.black ? 'rgba(255,255,255,0.16)' : 'rgba(0,0,0,0.16)'}
          style={`transform-origin: 0 ${key.rect.y + key.rect.h}px;`} />
        <rect class="kb-shade" x={key.rect.x} y={key.rect.y} width={Math.max(0.5, key.rect.w)} height={key.rect.h * 0.4}
          fill={`url(#${glowId}-shade)`} />
      {/if}
      {#if key.label && !key.black && !key.refused && cfg.showLabels !== false && key.rect.w >= 11}
        <text
          x={key.rect.x + key.rect.w / 2}
          y={key.rect.y + key.rect.h - 3}
          fill={labelCss}
          font-size={Math.min(9, key.rect.w * 0.75)}
          text-anchor="middle"
        >{key.label}</text>
      {/if}
    </g>
    </g>
  {/each}
  {#if dip}
    <defs>
      <linearGradient id={`${glowId}-shade`} x1="0" y1="0" x2="0" y2="1">
        <stop offset="0" stop-color="#000" stop-opacity="0.32" />
        <stop offset="1" stop-color="#000" stop-opacity="0" />
      </linearGradient>
    </defs>
  {/if}
  {#if look.glow > 0}
    <!-- A glow round each held key, over the keys so a white key's reaches past its neighbours. -->
    <g class="kb-glow" filter={`url(#${glowId})`} opacity={(0.35 + look.glow * 0.5).toFixed(2)} style="mix-blend-mode: screen;">
      {#each lit as key (key.note)}
        <rect x={key.rect.x} y={key.rect.y} width={key.rect.w} height={key.rect.h} rx="2" fill={lightFor(key)} />
      {/each}
    </g>
  {/if}
</svg>

<style>
  .keyboard { display: block; overflow: visible; }
  /* Pointer-inert as well as dim: the press would return null anyway, and a cursor that promises
     otherwise is the same lie the dimming is there to stop. */
  rect.refused { cursor: not-allowed; }
  text { font-family: inherit; pointer-events: none; user-select: none; }
  .kb-light, .kb-lip, .kb-shade, .kb-led, .kb-led-lit, .kb-glow { pointer-events: none; }

  /* The light: on at once, off over the afterglow (none by default, so a key lets go at once). */
  .kb-light, .kb-led-lit { opacity: 0; transition: opacity var(--kb-afterglow, 0ms) ease-out; }
  .kb-light.on, .kb-led-lit.on { opacity: 1; transition: opacity 0ms; }

  /* The action: down over the press time, up over the release time and past rest by the spring.
     A transition takes the timing of the state it goes to, so each state names its own. */
  .kb-lip { transform: scaleY(1); transition: transform var(--kb-release) var(--kb-release-ease); }
  .kb-shade { opacity: 0; transition: opacity var(--kb-release) ease-out; }
  .kb-key.down .kb-lip { transform: scaleY(0.25); transition: transform var(--kb-press) ease-out; }
  .kb-key.down .kb-shade { opacity: 1; transition: opacity var(--kb-press) ease-out; }

  /* The class, not the media query: the app can ask for motion the system would still (utils/motionPreference.js). */
  :global(html.ce-reduced-motion) :is(.kb-light, .kb-led-lit, .kb-lip, .kb-shade) { transition: none !important; }
</style>
