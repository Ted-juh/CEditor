<script>
  /**
   * An EQ as a curve with its points on it: drag a point sideways for the tone, up or down for
   * louder or softer. A point stands at its own gain, so it is always under the pointer; the
   * curve is what all of them do together.
   *
   * points: [{ name, hz, db, low, high }], low and high being how far it may go sideways.
   * response(points, hz) is the curve in dB.
   */
  import { EQ_POINT_COLOURS, hzText } from '../../utils/masterEq.js';

  let {
    points = [], response, range = 18, width = 340, height = 186, dim = false, label = 'The curve of this EQ',
    onstart = () => {}, onmove = () => {}, onend = () => {},
  } = $props();

  const left = 34, top = 10;
  let right = $derived(width - 8), bottom = $derived(height - 22);
  const FROM = Math.log(20), TO = Math.log(20000);

  // Where the point being dragged is, before the host answers: it must not lag the hand.
  let held = $state(null);          // { i, hz, db }
  let grab = null;
  let shown = $derived(points.map((p, i) => (held?.i === i ? { ...p, hz: held.hz, db: held.db } : p)));

  const x = (hz) => left + ((Math.log(hz) - FROM) / (TO - FROM)) * (right - left);
  const y = (db) => bottom + ((Math.max(-range, Math.min(range, db)) + range) / (2 * range)) * (top - bottom);
  let curve = $derived(Array.from({ length: 160 }, (_, i) => 20 * 1000 ** (i / 159))
    .map((hz, i) => `${i ? 'L' : 'M'}${x(hz).toFixed(1)} ${y(response(shown, hz)).toFixed(1)}`).join(''));

  const within = (v, low, high) => Math.max(low, Math.min(high, v));
  const settle = (i, hz, db) => ({ i, hz: Number(within(hz, points[i].low, points[i].high).toPrecision(3)),
                                   db: Number(within(db, -range, range).toFixed(1)) });
  function move(next) { onmove(next.i, { hz: next.hz, db: next.db }); }

  function down(event, i) {
    if (event.button !== 0) return;
    event.preventDefault();
    event.currentTarget.focus({ preventScroll: true });
    event.currentTarget.setPointerCapture(event.pointerId);
    grab = { i, atX: event.clientX, atY: event.clientY, hz: points[i].hz, db: points[i].db, moved: false };
  }
  function drag(event) {
    if (!grab) return;
    const fine = event.shiftKey ? 0.2 : 1;
    const dx = event.clientX - grab.atX, dy = event.clientY - grab.atY;
    if (!grab.moved) {
      if (Math.abs(dx) + Math.abs(dy) < 3) return;       // still a click
      grab.moved = true;
      onstart(grab.i);
    }
    held = settle(grab.i, Math.exp(Math.log(grab.hz) + (dx * fine / (right - left)) * (TO - FROM)),
                  grab.db - (dy * fine / (bottom - top)) * 2 * range);
    move(held);
  }
  function up() {
    if (!grab) return;
    const { i, moved } = grab;
    grab = null;
    held = null;
    if (moved) onend(i);
  }
  function key(event, i) {
    const p = points[i], fine = event.shiftKey;
    const db = { ArrowUp: fine ? 0.1 : 0.5, ArrowDown: fine ? -0.1 : -0.5 }[event.key] ?? 0;
    const step = { ArrowRight: 1, ArrowLeft: -1 }[event.key] ?? 0;
    if (!db && !step) return;
    event.preventDefault();
    onstart(i);
    move(settle(i, p.hz * 2 ** (step / (fine ? 48 : 12)), p.db + db));
    onend(i);
  }
</script>

<svg viewBox={`0 0 ${width} ${height}`} {width} {height} role="group" aria-label={label} class:dim data-testid="eq-plot">
  <rect x={left} y={top} width={right - left} height={bottom - top} rx="3" class="plot" />
  {#each [-12, 0, 12] as db (db)}
    <line x1={left} x2={right} y1={y(db)} y2={y(db)} class="rule" class:zero={db === 0} />
    <text x={left - 5} y={y(db) + 4} class="end">{db > 0 ? '+' : ''}{db}</text>
  {/each}
  {#each width > 480 ? [50, 100, 200, 500, 1000, 2000, 5000, 10000] : [100, 1000, 10000] as hz (hz)}
    <line x1={x(hz)} x2={x(hz)} y1={top} y2={bottom} class="rule" />
    <text x={x(hz)} y={height - 6} class="mid">{hz >= 1000 ? `${hz / 1000}k` : hz}</text>
  {/each}
  <path d={`${curve}L${right} ${y(0)}L${left} ${y(0)}Z`} class="fill" />
  <path d={curve} class="curve" />
  {#each shown as p, i (i)}
    <g class="point" class:held={held?.i === i} role="slider" tabindex="0" style={`--point:${EQ_POINT_COLOURS[i]}`}
       aria-label={`${p.name} point`} aria-valuemin={-range} aria-valuemax={range} aria-valuenow={p.db}
       aria-valuetext={`${hzText(p.hz)}, ${p.db.toFixed(1)} dB`}
       onpointerdown={(e) => down(e, i)} onpointermove={drag} onpointerup={up} onpointercancel={up}
       ondblclick={() => { onstart(i); move(settle(i, p.hz, 0)); onend(i); }} onkeydown={(e) => key(e, i)}>
      <title>{`${p.name}: ${hzText(p.hz)}, ${p.db.toFixed(1)} dB. Drag it; Shift for fine; double-click for 0 dB`}</title>
      <circle cx={x(p.hz)} cy={y(p.db)} r="15" class="reach" />
      <circle cx={x(p.hz)} cy={y(p.db)} r={held?.i === i ? 11 : 9} class="dot" />
      <text x={x(p.hz)} y={y(p.db) + 4} class="number">{i + 1}</text>
    </g>
  {/each}
</svg>

<style>
  svg { display: block; flex: none; }
  .plot { fill: var(--host-field, #12171b); }
  .rule { stroke: var(--host-line-soft, #2c353e); stroke-width: 1; }
  .rule.zero { stroke: var(--host-line-strong, #526170); }
  text { font: 12px var(--host-font, sans-serif); fill: var(--host-text-dim, #8d99a5); }
  .end { text-anchor: end; }
  .mid, .number { text-anchor: middle; }
  .curve { fill: none; stroke: var(--host-accent-strong, #79b9ee); stroke-width: 2; pointer-events: none; }
  .fill { fill: var(--host-accent-strong, #79b9ee); opacity: .1; pointer-events: none; }
  .dim .curve, .dim .fill { stroke: var(--host-text-faint, #65717c); fill: none; }
  .dim .dot { opacity: .5; }
  .point { cursor: grab; touch-action: none; outline: none; }
  .point.held { cursor: grabbing; }
  .reach { fill: transparent; }
  .dot { fill: var(--point); stroke: var(--host-field, #12171b); stroke-width: 2; }
  .point:hover .dot, .point.held .dot { stroke: #fff; }
  .point:focus-visible .dot { stroke: #fff; stroke-width: 3; }
  .number { fill: #10151b; font-weight: 700; pointer-events: none; }
</style>
