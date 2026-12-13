<script>
  /**
   * A ribbon, pitch wheel or mod wheel drawn with its own parts (models/ribbonDeviceParts.js), in the
   * control's own pixels: each part along and across the travel (utils/ribbonParts.js), painted as a
   * crossfader's part is (editor/CrossfaderDeviceParts.svelte), with a gradient that turns with an
   * upright ribbon, and a realistic wheel's grip lines clipped to the wheel. Drawn inside
   * RibbonRenderer's SVG.
   *
   * `only` draws the named parts alone: the indicator where it just was, for the wheel's echoes
   * (utils/wheelMotion.js). `underIndicator` is rendered just before the part that marks the value
   * (the wheel's surface rolling, where the parts draw no grip lines of their own).
   */
  import SliderShapeFill from './SliderShapeFill.svelte';
  import { ribbonDrawnParts, ribbonGradientAngle, ribbonPartDrawing } from '../utils/ribbonParts.js';
  import { materialActive } from '../utils/materialFilter.js';
  import { numberOr } from '../utils/primitives.js';

  let {
    parts = {}, control = null, width = 0, height = 0, vertical = true, value = 0.5,
    bipolar = false, touched = false, glow = true, uid = 'ribbon', only = null, underIndicator = undefined,
  } = $props();

  function css(value, fallback = 'transparent') {
    const raw = String(value ?? '').trim().replace(/^#/, '');
    if (/^[0-9a-f]{8}$/i.test(raw)) {
      const a = parseInt(raw.slice(0, 2), 16) / 255;
      return `rgba(${parseInt(raw.slice(2, 4), 16)}, ${parseInt(raw.slice(4, 6), 16)}, ${parseInt(raw.slice(6, 8), 16)}, ${a.toFixed(3)})`;
    }
    if (/^[0-9a-f]{6}$/i.test(raw)) return `#${raw}`;
    return fallback;
  }

  // A gradient laid over the fill, across the part's box at its angle, turned with an upright ribbon.
  function gradientOf(fill, box) {
    const g = fill?.gradientEnabled === true ? fill?.gradient : null;
    const stops = Array.isArray(g?.stops) ? g.stops : [];
    if (!g || stops.length < 2 || !(box?.w > 0) || !(box?.h > 0)) return null;
    const list = stops.map((stop) => ({ offset: Math.max(0, Math.min(100, numberOr(stop.position, 0))), colour: css(stop.color, '#000') }));
    if (g.type === 'radial') {
      return { radial: true, cx: box.x + (numberOr(g.centerX, 50) / 100) * box.w, cy: box.y + (numberOr(g.centerY, 50) / 100) * box.h, r: (numberOr(g.radiusX, 70) / 100) * Math.max(box.w, box.h), stops: list };
    }
    const a = (ribbonGradientAngle(numberOr(g.angle, 180), vertical) * Math.PI) / 180;
    const dx = Math.sin(a);
    const dy = -Math.cos(a);
    const half = (Math.abs(box.w * dx) + Math.abs(box.h * dy)) / 2;
    const cx = box.x + box.w / 2;
    const cy = box.y + box.h / 2;
    return { radial: false, x1: cx - dx * half, y1: cy - dy * half, x2: cx + dx * half, y2: cy + dy * half, stops: list };
  }

  function shadowOf(part) {
    const dx = numberOr(part?.shadowOffsetX, 0);
    const dy = numberOr(part?.shadowOffset, 0);
    const blur = Math.max(0, numberOr(part?.shadowBlur, 0));
    return dx || dy || blur > 0 ? { dx, dy, blur, colour: css(part?.shadowColour, 'rgba(0,0,0,0.6)') } : null;
  }

  let drawn = $derived(ribbonDrawnParts(parts, { bipolar, touched, glow }).map(([name, part]) => {
    const background = part?._children?.Background ?? null;
    const fill = background?._children?.Fill ?? {};
    const border = background?._children?.Border ?? {};
    const drawing = ribbonPartDrawing(part, { width, height, control, vertical, value, bipolar, touched });
    const ridged = String(part?.pattern ?? '') === 'ridges';
    return {
      name,
      d: drawing.d,
      box: drawing.box,
      lines: drawing.lines,
      ridged,
      opacity: drawing.opacity,
      colour: fill.solidEnabled === false ? 'transparent' : css(fill.colour, 'transparent'),
      lineColour: css(fill.colour, '#000'),
      lightColour: css(part?.activeColour || 'FFFFFFFF', '#FFF'),
      stroke: border.enabled === true && numberOr(border.thickness, 0) > 0 ? { colour: css(border.colour, '#000'), width: numberOr(border.thickness, 0) } : null,
      gradient: ridged ? null : gradientOf(fill, drawing.box),
      gradientOpacity: numberOr(fill.gradientOpacity, 100) / 100,
      full: materialActive(background?._children?.Effects?._children?.Material) || fill.imageEnabled === true || fill.overlayEnabled === true,
      background,
      shadow: shadowOf(part),
    };
  }).filter((item) => item.d && (!only || only.includes(item.name))));
  let indicatorAt = $derived(drawn.findIndex((item) => item.name === 'indicator'));
</script>

{#each drawn as item, i (item.name)}
  {#if underIndicator && i === indicatorAt}{@render underIndicator()}{/if}
  <g data-part={item.name} class={item.name === 'indicator' && !only ? 'wheel-notch' : undefined}>
    {#if item.ridged}
      <!-- Grip lines, clipped to the wheel's outline: each a line in the part's colour and a highlight. -->
      <defs><clipPath id={`${uid}-${item.name}-c`}><path d={item.d} /></clipPath></defs>
      <g clip-path={`url(#${uid}-${item.name}-c)`}>
        {#each item.lines as line, i (i)}
          <line x1={line.x1} y1={line.y1} x2={line.x2} y2={line.y2} stroke={line.light ? item.lightColour : item.lineColour} stroke-opacity={line.opacity.toFixed(3)} stroke-width="1" />
        {/each}
      </g>
    {:else}
      {#if item.shadow}
        {#if item.shadow.blur > 0}
          <filter id={`${uid}-${item.name}-s`} x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation={item.shadow.blur / 2} /></filter>
        {/if}
        <path data-part-shadow={item.name} d={item.d} transform={`translate(${item.shadow.dx} ${item.shadow.dy})`} fill={item.shadow.colour} fill-rule="evenodd"
          filter={item.shadow.blur > 0 ? `url(#${uid}-${item.name}-s)` : undefined} />
      {/if}
      {#if item.full}
        <g opacity={item.opacity}>
          <SliderShapeFill background={item.background} bounds={{ x: item.box.x, y: item.box.y, width: item.box.w, height: item.box.h }}
            shape={{ kind: 'filled-path', d: item.d }} maskId={`${uid}-${item.name}`} svgWidth={width} svgHeight={height} withGradient={!item.gradient} />
        </g>
      {:else}
        <path d={item.d} fill={item.colour} fill-rule="evenodd" opacity={item.opacity} />
      {/if}
      {#if item.gradient}
        <defs>
          {#if item.gradient.radial}
            <radialGradient id={`${uid}-${item.name}-g`} gradientUnits="userSpaceOnUse" cx={item.gradient.cx} cy={item.gradient.cy} r={item.gradient.r}>
              {#each item.gradient.stops as stop, i (i)}<stop offset={`${stop.offset}%`} stop-color={stop.colour} />{/each}
            </radialGradient>
          {:else}
            <linearGradient id={`${uid}-${item.name}-g`} gradientUnits="userSpaceOnUse" x1={item.gradient.x1} y1={item.gradient.y1} x2={item.gradient.x2} y2={item.gradient.y2}>
              {#each item.gradient.stops as stop, i (i)}<stop offset={`${stop.offset}%`} stop-color={stop.colour} />{/each}
            </linearGradient>
          {/if}
        </defs>
        <path d={item.d} fill={`url(#${uid}-${item.name}-g)`} fill-rule="evenodd" opacity={item.gradientOpacity * item.opacity} />
      {/if}
      {#if item.stroke}
        <path d={item.d} fill="none" stroke={item.stroke.colour} stroke-width={item.stroke.width} stroke-linejoin="round" opacity={item.opacity} />
      {/if}
    {/if}
  </g>
{/each}
{#if underIndicator && indicatorAt < 0}{@render underIndicator()}{/if}
