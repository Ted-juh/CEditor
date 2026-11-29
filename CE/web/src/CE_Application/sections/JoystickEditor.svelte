<script>
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import HeaderPill from '../properties/HeaderPill.svelte';
  import IterationCcw from 'lucide-svelte/icons/iteration-ccw';
  import Gamepad2 from 'lucide-svelte/icons/gamepad-2';
  import SquareDashedBottomCode from 'lucide-svelte/icons/square-dashed-bottom-code';
  import Monitor from 'lucide-svelte/icons/monitor';
  import Activity from 'lucide-svelte/icons/activity';
  import { JOYSTICK_TRAIL_STYLES, JOYSTICK_TRAIL_LABELS, JOYSTICK_DEMOS, JOYSTICK_DEMO_LABELS } from '../utils/joystickMotion.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let j = $derived(getSection(control, 'Joystick'));
  let labels = $derived(Array.isArray(j?.cornerLabels) ? j.cornerLabels : ['A', 'B', 'C', 'D']);

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Joystick.${prop}`, value);
  }
  function toggle(prop) { set(prop, !(j?.[prop] === true)); }
  function num(v, f = 0) { const n = Number(v); return Number.isFinite(n) ? n : f; }
  function setCornerLabel(i, value) { set('cornerLabels', labels.map((l, idx) => idx === i ? value : l)); }

</script>

{#if j}
  <PropertySection title="Joystick" icon={Gamepad2}>
    <PropertyCell label="Bipolar" span={1} hint="X/Y ports emit −1..1 (vs 0..1). Corner blends are always 0..1.">
      <PropertyToggle value={j.bipolar !== false} onchange={() => set('bipolar', !(j.bipolar !== false))} />
    </PropertyCell>
    <PropertyCell label="Editable" span={1} hint="Drag the puck in preview.">
      <PropertyToggle value={j.editable !== false} onchange={() => set('editable', !(j.editable !== false))} />
    </PropertyCell>
    <PropertyCell label="Rest X" span={1} compact hint="Resting puck X (0–1).">
      <NumberCell label="X" value={j.x ?? 0.5} min={0} max={1} step={0.01} defaultValue={0.5} onchange={(v) => set('x', Math.max(0, Math.min(1, num(v, 0.5))))} />
    </PropertyCell>
    <PropertyCell label="Rest Y" span={1} compact hint="Resting puck Y (0–1, bottom = 0).">
      <NumberCell label="Y" value={j.y ?? 0.5} min={0} max={1} step={0.01} defaultValue={0.5} onchange={(v) => set('y', Math.max(0, Math.min(1, num(v, 0.5))))} />
    </PropertyCell>
  </PropertySection>

  <PropertySection title="Return to rest" icon={IterationCcw}>
    <PropertyCell label="On release" span={2} hint="Where the puck goes when you let go. Shared with the ribbon and the crossfader, so a corner is reachable now and not only the centre.">
        <select class="val" value={j.returnMode ?? 'none'} onchange={(e) => set('returnMode', e.target.value)}>
          <option value="none">Latch (stay put)</option>
          <option value="center">Centre</option>
          <option value="min">Minimum</option>
          <option value="max">Maximum</option>
          <option value="rest">A set value</option>
        </select>
    </PropertyCell>
    {#if j.returnMode === 'rest'}
      <PropertyCell label="Rest" span={1} compact hint="Return position (0–1) on each enabled return axis.">
        <NumberCell label="Rest" min={0} max={1} step={0.01} value={j.returnValue ?? 0.5} defaultValue={0.5} onchange={(v) => set('returnValue', Math.max(0, Math.min(1, num(v, 0.5))))} />
      </PropertyCell>
    {/if}
    {#if String(j.returnMode ?? 'none') !== 'none'}
      <PropertyCell label="Axes" span={2} hint="Which axes spring back. Both travel on ONE progress, so the puck moves in a straight line — per-axis timing would make it curve.">
        <select class="val" value={j.returnAxes ?? 'both'} onchange={(e) => set('returnAxes', e.target.value)}>
          <option value="both">Both</option>
          <option value="x">X only</option>
          <option value="y">Y only</option>
        </select>
      </PropertyCell>
      <NumberCell label="Time (ms)" min={0} max={5000} step={10} value={j.returnTime ?? 250} onchange={(v) => set('returnTime', Math.max(0, num(v, 250)))} />
      <PropertyCell label="Curve" span={2} hint="Linear is the constant-speed walk these controls always had. Exp covers most of the distance early, which is what a real spring does.">
        <select class="val" value={j.returnCurve ?? 'linear'} onchange={(e) => set('returnCurve', e.target.value)}>
          <option value="linear">Linear</option>
          <option value="exp">Spring (exp)</option>
          <option value="ease">Ease</option>
        </select>
      </PropertyCell>
    {/if}
  </PropertySection>

  <PropertySection title="Corners" icon={SquareDashedBottomCode}>
    <PropertyCell label="Show" span={1} hint="Draw corner markers + labels.">
      <PropertyToggle value={j.showCorners !== false} onchange={() => set('showCorners', !(j.showCorners !== false))} />
    </PropertyCell>
    <PropertyCell label="↖ Top-left" span={2}>
      <input class="val" type="text" value={labels[0] ?? 'A'} onchange={(e) => setCornerLabel(0, e.target.value)} />
    </PropertyCell>
    <PropertyCell label="↗ Top-right" span={2}>
      <input class="val" type="text" value={labels[1] ?? 'B'} onchange={(e) => setCornerLabel(1, e.target.value)} />
    </PropertyCell>
    <PropertyCell label="↙ Bottom-left" span={2}>
      <input class="val" type="text" value={labels[2] ?? 'C'} onchange={(e) => setCornerLabel(2, e.target.value)} />
    </PropertyCell>
    <PropertyCell label="↘ Bottom-right" span={2}>
      <input class="val" type="text" value={labels[3] ?? 'D'} onchange={(e) => setCornerLabel(3, e.target.value)} />
    </PropertyCell>
  </PropertySection>

  <PropertySection title="Display" icon={Monitor}>
    <PropertyCell label="Grid" span={1} hint="Background grid.">
      <PropertyToggle value={j.showGrid !== false} onchange={() => set('showGrid', !(j.showGrid !== false))} />
    </PropertyCell>
    <PropertyCell label="Divisions" span={1} compact hint="Grid divisions per axis.">
      <NumberCell label="Div" value={j.gridDiv ?? 4} min={1} max={16} step={1} defaultValue={4} onchange={(v) => set('gridDiv', Math.max(1, Math.round(num(v, 4))))} />
    </PropertyCell>
    <PropertyCell label="Crosshair" span={1} hint="Lines through the puck.">
      <PropertyToggle value={j.showCrosshair !== false} onchange={() => set('showCrosshair', !(j.showCrosshair !== false))} />
    </PropertyCell>
    <PropertyCell label="Puck size" span={1} compact hint="Puck radius (px).">
      <NumberCell label="Puck" value={j.puckRadius ?? 9} min={3} step={1} defaultValue={9} onchange={(v) => set('puckRadius', Math.max(3, num(v, 9)))} />
    </PropertyCell>
    <PropertyCell label="Trail" span={1} hint="Fading motion trail behind the puck.">
      <PropertyToggle value={j.showTrail === true} onchange={() => toggle('showTrail')} />
    </PropertyCell>
    {#if j.showTrail === true}
      <PropertyCell label="Trail style" span={2} hint="A line of the last points, as it always was; or in Preview and the player, a trail by time: a comet, a tapering ribbon, dots, echoes of the puck, or ink that stays a while.">
        <select class="val" value={j.trailStyle ?? 'line'} onchange={(e) => set('trailStyle', e.target.value)}>
          {#each JOYSTICK_TRAIL_STYLES as style (style)}<option value={style}>{JOYSTICK_TRAIL_LABELS[style]}</option>{/each}
        </select>
      </PropertyCell>
      {#if (j.trailStyle ?? 'line') === 'line'}
        <PropertyCell label="Trail length" span={1} compact hint="Number of trail points.">
          <NumberCell label="Len" value={j.trailLength ?? 24} min={2} max={200} step={1} defaultValue={24} onchange={(v) => set('trailLength', Math.max(2, Math.round(num(v, 24))))} />
        </PropertyCell>
      {/if}
    {/if}
    <PropertyCell label="Colours" span={4} hint="Puck, pad background, corner marks, motion trail. Click a swatch to edit it in the Colors tab.">
      <SwatchCluster swatches={[
        { key: 'puckColour', label: 'Puck', value: j.puckColour ?? 'FF5B9BD5', target: { type: 'control', controlId: core?.id, path: 'Joystick.puckColour' } },
        { key: 'padColour', label: 'Pad', value: j.padColour ?? 'FF141414', target: { type: 'control', controlId: core?.id, path: 'Joystick.padColour' } },
        { key: 'cornerColour', label: 'Corners', value: j.cornerColour ?? 'FFF2C94C', target: { type: 'control', controlId: core?.id, path: 'Joystick.cornerColour' } },
        { key: 'trailColour', label: 'Trail', value: j.trailColour ?? '665B9BD5', target: { type: 'control', controlId: core?.id, path: 'Joystick.trailColour' } },
      ]} />
    </PropertyCell>
  </PropertySection>

  <!-- Drawn in Preview and the player only, never sent (utils/joystickMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <PropertyCell label="Grow" span={1} hint="The puck grows under the hand.">
      <PropertyToggle value={j.growHand === true} onchange={() => toggle('growHand')} />
    </PropertyCell>
    <PropertyCell label="Ripple" span={1} hint="A ring spreads from where the pad is touched.">
      <PropertyToggle value={j.touchRipple === true} onchange={() => toggle('touchRipple')} />
    </PropertyCell>
    <PropertyCell label="Glow" span={1} hint="The puck glows while it is held.">
      <PropertyToggle value={j.heldGlow === true} onchange={() => toggle('heldGlow')} />
    </PropertyCell>
    <PropertyCell label="Stretch" span={1} hint="The puck stretches along a fast move.">
      <PropertyToggle value={j.stretch === true} onchange={() => toggle('stretch')} />
    </PropertyCell>
    <PropertyCell label="Settle" span={1} hint="A small bounce as the puck comes to rest after the hand lets go.">
      <PropertyToggle value={j.settle === true} onchange={() => toggle('settle')} />
    </PropertyCell>
    <PropertyCell label="Lit grid" span={1} hint="Grid lines near the puck light up.">
      <PropertyToggle value={j.litGrid === true} onchange={() => toggle('litGrid')} />
    </PropertyCell>
    <PropertyCell label="Grid ripple" span={1} hint="A ripple runs across the grid from a touch.">
      <PropertyToggle value={j.gridRipple === true} onchange={() => toggle('gridRipple')} />
    </PropertyCell>
    <PropertyCell label="Quadrant" span={1} hint="The quadrant the puck is in is tinted.">
      <PropertyToggle value={j.quadrantTint === true} onchange={() => toggle('quadrantTint')} />
    </PropertyCell>
    <PropertyCell label="Draw on" span={1} hint="The pad is drawn in as the panel opens: its frame, its grid, the crosshair, then the puck.">
      <PropertyToggle value={j.drawOn === true} onchange={() => toggle('drawOn')} />
    </PropertyCell>
    <PropertyCell label="Weights" span={1} hint="Each corner's mark and letter grow with its share of the blend the corners send.">
      <PropertyToggle value={j.cornerWeights === true} onchange={() => toggle('cornerWeights')} />
    </PropertyCell>
    <PropertyCell label="Nearest" span={1} hint="The corner the puck is nearest is lit, and its name thrown as it changes.">
      <PropertyToggle value={j.nearestCorner === true} onchange={() => toggle('nearestCorner')} />
    </PropertyCell>
    <PropertyCell label="Shares" span={1} hint="Each corner's share of the blend, in per cent.">
      <PropertyToggle value={j.blendReadout === true} onchange={() => toggle('blendReadout')} />
    </PropertyCell>
    <PropertyCell label="Coordinates" span={1} hint="X and Y beside the puck, as the ports send them.">
      <PropertyToggle value={j.coordinates === true} onchange={() => toggle('coordinates')} />
    </PropertyCell>
    <PropertyCell label="Rulers" span={1} hint="X and Y where the crosshair meets the edges.">
      <PropertyToggle value={j.rulers === true} onchange={() => toggle('rulers')} />
    </PropertyCell>
    <PropertyCell label="Throw" span={1} hint="X and Y thrown from the puck as the hand lets go.">
      <PropertyToggle value={j.throwValues === true} onchange={() => toggle('throwValues')} />
    </PropertyCell>
    <PropertyCell label="Axis names" span={1} hint="The axes named along the edges.">
      <PropertyToggle value={j.axisNames === true} onchange={() => toggle('axisNames')} />
    </PropertyCell>
    <PropertyCell label="X name" span={2} hint="Empty: what X is bound to on the Device tab, else X. Used by the readouts too.">
      <input class="val" type="text" value={j.xName ?? ''} placeholder="from its binding" onchange={(e) => set('xName', e.target.value)} />
    </PropertyCell>
    <PropertyCell label="Y name" span={2} hint="Empty: what Y is bound to on the Device tab, else Y.">
      <input class="val" type="text" value={j.yName ?? ''} placeholder="from its binding" onchange={(e) => set('yName', e.target.value)} />
    </PropertyCell>
    <PropertyCell label="Demo" span={2} hint="In Preview only: the puck moves by itself, drawn and never sent, until a hand takes it; back after a pause when the hand lets go. Never in an exported plug-in.">
      <select class="val" value={j.demo ?? 'off'} onchange={(e) => set('demo', e.target.value)}>
        {#each JOYSTICK_DEMOS as kind (kind)}<option value={kind}>{JOYSTICK_DEMO_LABELS[kind]}</option>{/each}
      </select>
    </PropertyCell>
  </PropertySection>
{/if}

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
</style>
