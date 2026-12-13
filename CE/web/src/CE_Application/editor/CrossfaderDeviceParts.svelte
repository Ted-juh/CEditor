<script>
  /**
   * A crossfader drawn with its own parts (models/crossfaderDeviceParts.js), in the control's own
   * pixels: each part along and across the travel (utils/crossfaderParts.js), painted as a meter's
   * part is, with its fill, a gradient laid over it, a border, a finish and a drop shadow. Drawn
   * inside CrossfaderRenderer's SVG, which sizes the drawing to the control.
   *
   * For the crossfader's motion (utils/crossfaderMotion.js): the parts that ride the handle take
   * `handleTransform` (its lift), `underHandle` is rendered just before the first of them (the lights
   * and the ghosts of where it was), and `only` 'handle' draws those parts alone (a ghost).
   */
  import SliderShapeFill from './SliderShapeFill.svelte';
  import { crossfaderDrawnParts, crossfaderPartDrawing } from '../utils/crossfaderParts.js';
  import { materialActive } from '../utils/materialFilter.js';
  import { numberOr } from '../utils/primitives.js';

  let {
    parts = {}, width = 0, height = 0, vertical = false, mix = 0.5, law = 'equalPower', uid = 'xfader',
    only = '', handleTransform = undefined, underHandle = undefined,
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

  // A gradient laid over the fill, as the meter's parts lay it (editor/MeterDeviceParts.svelte): a
  // linear one across the part's whole box at its CSS angle, a radial one about its centre.
  function gradientOf(fill, box) {
    const g = fill?.gradientEnabled === true ? fill?.gradient : null;
    const stops = Array.isArray(g?.stops) ? g.stops : [];
    if (!g || stops.length < 2 || !(box?.w > 0) || !(box?.h > 0)) return null;
    const list = stops.map((stop) => ({ offset: Math.max(0, Math.min(100, numberOr(stop.position, 0))), colour: css(stop.color, '#000') }));
    if (g.type === 'radial') {
      return { radial: true, cx: box.x + (numberOr(g.centerX, 50) / 100) * box.w, cy: box.y + (numberOr(g.centerY, 50) / 100) * box.h, r: (numberOr(g.radiusX, 70) / 100) * Math.max(box.w, box.h), stops: list };
    }
    const a = (numberOr(g.angle, 180) * Math.PI) / 180;
    const dx = Math.sin(a);
    const dy = -Math.cos(a);
    const half = (Math.abs(box.w * dx) + Math.abs(box.h * dy)) / 2;
    const cx = box.x + box.w / 2;
    const cy = box.y + box.h / 2;
    return { radial: false, x1: cx - dx * half, y1: cy - dy * half, x2: cx + dx * half, y2: cy + dy * half, stops: list };
  }

  // A drop shadow: the part's outline again, moved `shadowOffsetX` right and `shadowOffset` down
  // (px), softened by `shadowBlur`, in `shadowColour`. None unless asked.
  function shadowOf(part) {
    const dx = numberOr(part?.shadowOffsetX, 0);
    const dy = numberOr(part?.shadowOffset, 0);
    const blur = Math.max(0, numberOr(part?.shadowBlur, 0));
    return dx || dy || blur > 0 ? { dx, dy, blur, colour: css(part?.shadowColour, 'rgba(0,0,0,0.6)') } : null;
  }

  let drawn = $derived(crossfaderDrawnParts(parts).map(([name, part]) => {
    const background = part?._children?.Background ?? null;
    const fill = background?._children?.Fill ?? {};
    const border = background?._children?.Border ?? {};
    const drawing = crossfaderPartDrawing(part, { width, height, vertical, mix, law });
    return {
      name,
      rides: String(part?.follows ?? '') === 'handle',
      d: drawing.d,
      box: drawing.box,
      opacity: numberOr(part.opacity, 1),
      // A fill that is a gradient only (Fill Type: Gradient) shows no colour under it.
      colour: fill.solidEnabled === false ? 'transparent' : css(fill.colour, 'transparent'),
      stroke: border.enabled === true && numberOr(border.thickness, 0) > 0 ? { colour: css(border.colour, '#000'), width: numberOr(border.thickness, 0) } : null,
      gradient: gradientOf(fill, drawing.box),
      gradientOpacity: numberOr(fill.gradientOpacity, 100) / 100,
      // What a plain path cannot paint: a finish, an image. Those go through the full fill.
      full: materialActive(background?._children?.Effects?._children?.Material) || fill.imageEnabled === true || fill.overlayEnabled === true,
      background,
      shadow: shadowOf(part),
    };
  }).filter((item) => item.d && (only !== 'handle' || item.rides)));
  let firstRider = $derived(drawn.findIndex((item) => item.rides));
</script>

{#each drawn as item, i (item.name)}
  {#if underHandle && i === firstRider}{@render underHandle()}{/if}
  <g data-part={item.name} class={item.name === 'handle' && only !== 'handle' ? 'xfade-handle' : undefined} transform={item.rides ? handleTransform : undefined}>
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
  </g>
{/each}
{#if underHandle && firstRider < 0}{@render underHandle()}{/if}
