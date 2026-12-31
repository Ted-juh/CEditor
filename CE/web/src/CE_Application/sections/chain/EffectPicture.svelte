<script>
  /** What one of HoSTage's own effects does, drawn from its settings: the EQ's curve, the
      compressor's bend, the delay's echoes, the reverb's tail. A picture only; nothing to drag. */
  import { eqDb, compressedDb, delayEchoes, delaySeconds } from '../../utils/builtInEffects.js';

  let { picture, values: v, tempo = 120 } = $props();

  const W = 340, H = 186, left = 34, right = W - 8, top = 10, bottom = H - 22;
  const between = (at, a, b, x, y) => x + ((at - a) / (b - a)) * (y - x);
  const path = (points) => points.map(([x, y], i) => `${i ? 'L' : 'M'}${x.toFixed(1)} ${y.toFixed(1)}`).join('');

  const hzX = (hz) => between(Math.log(hz), Math.log(20), Math.log(20000), left, right);
  const eqY = (db) => between(Math.max(-24, Math.min(24, db)), -24, 24, bottom, top);
  const levelX = (db) => between(db, -60, 0, left, right);
  const levelY = (db) => between(Math.max(-60, Math.min(12, db)), -60, 12, bottom, top);

  let curve = $derived(picture === 'eq'
    ? path(Array.from({ length: 120 }, (_, i) => 20 * 1000 ** (i / 119)).map((hz) => [hzX(hz), eqY(eqDb(v, hz))]))
    : picture === 'compressor'
      ? path(Array.from({ length: 61 }, (_, i) => i - 60).map((db) => [levelX(db), levelY(compressedDb(v, db))])) : '');
  let bends = $derived(picture !== 'eq' ? [] : [[v.lowhz, v.lowdb], [v.mid1hz, v.mid1db], [v.mid2hz, v.mid2db], [v.highhz, v.highdb]]);

  // Time along the foot, in round steps that fit whatever is shown.
  let echoes = $derived(picture === 'delay' ? delayEchoes(v, tempo) : []);
  let span = $derived(picture === 'delay' ? Math.max(delaySeconds(v, tempo) * 2, echoes[echoes.length - 1].at) * 1.06
    : picture === 'reverb' ? (v.predelay / 1000 + v.decay) * 1.04 : 1);
  let marks = $derived.by(() => {
    if (picture !== 'delay' && picture !== 'reverb') return [];
    const step = [0.05, 0.1, 0.25, 0.5, 1, 2, 5, 10, 20].find((s) => span / s <= 5) ?? 40;
    return Array.from({ length: Math.floor(span / step) }, (_, i) => (i + 1) * step);
  });
  const timeX = (s) => between(s, 0, span, left, right);
  const seconds = (s) => (s < 1 ? `${Math.round(s * 1000)} ms` : `${+s.toFixed(2)} s`);
  const middle = (top + bottom) / 2, half = (bottom - top) / 2 - 2;
  const edge = (highs) => Array.from({ length: 41 }, (_, i) => i / 40).map((t) => {
    const at = t * v.decay;
    return [timeX(v.predelay / 1000 + at), 10 ** (-3 * at / (v.decay * highs))];
  });
  // The tail on a scale of decibels, or it would be gone in the first tenth of the picture.
  const tail = (highs) => {
    const points = edge(highs).map(([x, level]) => [x, half * Math.max(0, 1 + Math.log10(level) / 3)]);
    return `${path([...points.map(([x, h]) => [x, middle - h]), ...points.reverse().map(([x, h]) => [x, middle + h])])}Z`;
  };
  let highs = $derived(picture === 'reverb' ? Math.max(0.12, Math.min(1, v.damping / 20000)) ** 0.6 : 1);
</script>

<svg viewBox={`0 0 ${W} ${H}`} width={W} height={H} role="img" data-testid="effect-picture"
     aria-label={{ eq: 'The curve of this EQ', compressor: 'Level in against level out', delay: 'The echoes in time', reverb: 'How the reverb dies away' }[picture]}>
  <rect x={left} y={top} width={right - left} height={bottom - top} rx="3" class="plot" />
  {#if picture === 'eq'}
    {#each [-12, 0, 12] as db (db)}
      <line x1={left} x2={right} y1={eqY(db)} y2={eqY(db)} class="rule" class:zero={db === 0} />
      <text x={left - 5} y={eqY(db) + 4} class="end">{db > 0 ? '+' : ''}{db}</text>
    {/each}
    {#each [[100, '100'], [1000, '1k'], [10000, '10k']] as [hz, label] (hz)}
      <line x1={hzX(hz)} x2={hzX(hz)} y1={top} y2={bottom} class="rule" />
      <text x={hzX(hz)} y={H - 6} class="mid">{label}</text>
    {/each}
    <path d={curve} class="curve" />
    {#each bends as [hz, db], i (i)}{#if Math.abs(db) >= 0.05}<circle cx={hzX(hz)} cy={eqY(eqDb(v, hz))} r="4" />{/if}{/each}
  {:else if picture === 'compressor'}
    {#each [-40, -20, 0] as db (db)}
      <line x1={left} x2={right} y1={levelY(db)} y2={levelY(db)} class="rule" />
      <text x={left - 5} y={levelY(db) + 4} class="end">{db}</text>
      <text x={levelX(db)} y={H - 6} class={db === 0 ? 'end' : 'mid'}>{db === 0 ? '0 dB in' : db}</text>
    {/each}
    <path d={path([[levelX(-60), levelY(-60)], [levelX(0), levelY(0)]])} class="before" />
    <line x1={levelX(v.threshold)} x2={levelX(v.threshold)} y1={top} y2={bottom} class="limit" />
    <path d={curve} class="curve" />
  {:else}
    {#each marks as s (s)}
      <line x1={timeX(s)} x2={timeX(s)} y1={top} y2={bottom} class="rule" />
      <text x={timeX(s)} y={H - 6} class={timeX(s) > right - 18 ? 'end' : 'mid'}>{seconds(s)}</text>
    {/each}
    <text x={left - 5} y={middle - half / 2 + 4} class="end">L</text><text x={left - 5} y={middle + half / 2 + 4} class="end">R</text>
    <line x1={left} x2={right} y1={middle} y2={middle} class="rule zero" />
    {#if picture === 'reverb'}
      <path d={tail(1)} class="tail" /><path d={tail(highs)} class="tail bright" />
      <text x={right - 8} y={top + 16} class="end key">all of it</text>
      <text x={right - 8} y={top + 32} class="end key brightkey">the highs</text>
    {:else}
      {#each echoes as echo (echo.at)}
        <line x1={timeX(echo.at)} x2={timeX(echo.at)} class="echo"
              y1={echo.side === 'right' ? middle : middle - half * echo.level} y2={echo.side === 'left' ? middle : middle + half * echo.level} />
      {/each}
    {/if}
  {/if}
</svg>

<style>
  svg { display: block; flex: none; }
  .plot { fill: var(--host-field, #12171b); }
  .rule { stroke: var(--host-line-soft, #2c353e); stroke-width: 1; }
  .rule.zero { stroke: var(--host-line-strong, #526170); }
  text { font: 12px var(--host-font, sans-serif); fill: var(--host-text-dim, #8d99a5); }
  .end { text-anchor: end; }
  .mid { text-anchor: middle; }
  .curve { fill: none; stroke: var(--host-accent-strong, #79b9ee); stroke-width: 2; }
  .before { fill: none; stroke: var(--host-line-strong, #526170); stroke-dasharray: 4 4; }
  .limit { stroke: var(--host-active, #58a879); }
  circle { fill: var(--host-accent-strong, #79b9ee); }
  .echo { stroke: var(--host-accent-strong, #79b9ee); stroke-width: 4; }
  .tail { fill: var(--host-accent-surface, #243746); }
  .tail.bright { fill: var(--host-accent, #5b9bd5); }
  .key { fill: var(--host-text-soft, #aab5be); }
  .brightkey { fill: var(--host-accent-strong, #79b9ee); }
</style>
