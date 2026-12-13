<script>
  /**
   * The Ribbon tab's parts (models/ribbonDeviceParts.js), for the ribbon, the pitch wheel and the mod
   * wheel, as the owner approved them in the mock-up (docs/design/ribbon-tab-mockups.html), laid out
   * as the Crossfader tab is: a row of part chips picks the part, a green dot on the ones drawn, and
   * the sections below show it. Motion first: whether the part moves with the value, and whether it
   * fills. Then When It Shows (always, only while touched or only while not, only when bipolar, its
   * opacity while touched), Ridges for a wheel's grip lines, Shape (a corner in px or in % of the
   * shorter side), Position (Along, Length, Across and Thickness, each in % or px, and how far the
   * part grows past its box), Appearance and Drop Shadow.
   *
   * Every field names its property, so it carries the override marks and Revert
   * (properties/PropertyCell.svelte `path`). Colours are a swatch, which opens the Colors dock, and
   * a code; a gradient fill opens the Gradient dock.
   */
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import PropertyColor from '../properties/PropertyColor.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import Boxes from 'lucide-svelte/icons/boxes';
  import Activity from 'lucide-svelte/icons/activity';
  import Shapes from 'lucide-svelte/icons/shapes';
  import Move from 'lucide-svelte/icons/move';
  import Palette from 'lucide-svelte/icons/palette';
  import SunDim from 'lucide-svelte/icons/sun-dim';
  import Hand from 'lucide-svelte/icons/hand';
  import Rows4 from 'lucide-svelte/icons/rows-4';
  import { getSection, updateControlProperty, updateSelectedProperty, applyControlPatch, applySelectedPatch } from '../stores/controls.js';
  import { selectedComponentIds } from '../stores/panels.js';
  import { activateInspectorColorTarget } from '../stores/colorTarget.js';
  import { openFillGradientEditor } from '../stores/gradientTarget.js';
  import { activeControlSet } from '../stores/controlSets.js';
  import { resolveColourLiteral } from '../models/controlSets.js';
  import { RIBBON_DEVICE_PARTS } from '../models/ribbonDeviceParts.js';
  import { DEVICE_SHADINGS } from '../models/buttonFormParts.js';
  import { DEVICE_SHAPES } from '../utils/deviceShapes.js';
  import { MATERIAL_KINDS } from '../utils/materialFilter.js';
  import { convertCrossfaderUnit } from '../utils/crossfaderParts.js';
  import { ribbonTravelOf } from '../utils/ribbonParts.js';
  import { numberOr } from '../utils/primitives.js';

  let { control = null } = $props();

  const RIBBON_PART_LABELS = {
    bezel: 'Bezel', body: 'Body', ridges: 'Ridges', shade: 'Shade', centre: 'Centre', fill: 'Fill', glow: 'Glow',
    indicator: 'Indicator', rim: 'Rim',
  };
  const SHAPE_LABELS = {
    rect: 'Rectangle', ellipse: 'Ellipse', diamond: 'Diamond', hexagon: 'Hexagon', flap: 'Folded Sheet', corner: 'Fold',
    pillow: 'Cushion', bracket: 'Guard Bracket', crosshair: 'Crosshair', pair: 'Pair', ribbon: 'Ribbon', ring: 'Ring',
    arch: 'Arch', ticket: 'Paper Tally', pointer: 'Pointer', bow: 'Bow', bevel: 'Bevelled Key', octagon: 'Octagon', path: 'Drawn Outline',
  };
  const PATTERNS = [['solid', 'Solid'], ['lines', 'Lines'], ['grid', 'Grid'], ['columns', 'Columns'], ['ridges', 'Ridges']];
  const DEFAULT_GRADIENT = {
    type: 'linear', angle: 180, centerX: 50, centerY: 50, radiusX: 50, radiusY: 50, edge: 0,
    stops: [{ color: 'FFFFFFFF', position: 0 }, { color: 'FF808080', position: 100 }],
  };
  const word = (text) => text.charAt(0).toUpperCase() + text.slice(1);

  let core = $derived(getSection(control, 'Core'));
  let parts = $derived(getSection(control, 'Parts')?._children ?? {});
  let partName = $state('body');
  let part = $derived(parts[partName] ?? null);
  let prefix = $derived(`Parts.${partName}`);
  let layout = $derived(part?._children?.Layout ?? {});
  let fill = $derived(part?._children?.Background?._children?.Fill ?? {});
  let border = $derived(part?._children?.Background?._children?.Border ?? {});
  let corners = $derived(part?._children?.Background?._children?.Corners ?? {});
  let material = $derived(part?._children?.Background?._children?.Effects?._children?.Material ?? {});
  let pattern = $derived(String(part?.pattern ?? 'solid'));
  let ridesHandle = $derived(String(part?.follows ?? '') === 'handle');
  let filling = $derived(!ridesHandle && String(part?.motion ?? 'none') === 'fill');
  let ridged = $derived(pattern === 'ridges');
  let travel = $derived(ribbonTravelOf(control));

  const partLabel = (name) => RIBBON_PART_LABELS[name] ?? word(name);
  const shown = (colour, fallback = 'FF3A3A3A') => resolveColourLiteral(colour, $activeControlSet, fallback);
  const percent = (value, fallback = 1) => Math.round(numberOr(value, fallback) * 100);
  const fraction = (value) => Math.max(0, Math.min(100, Number(value) || 0)) / 100;

  function set(path, value) {
    if (!core?.id) return;
    if ($selectedComponentIds.size > 1) updateSelectedProperty(path, value);
    else updateControlProperty(core.id, path, value);
  }

  function setPatch(patch) {
    if (!core?.id) return;
    if ($selectedComponentIds.size > 1) applySelectedPatch(patch, { pin: true });
    else applyControlPatch(core.id, patch, { pin: true });
  }

  function pickColour(path, current, fallback, what) {
    if (!core?.id) return;
    // The value as it is, so a colour from the set opens at its role's colour (stores/colorTarget.js),
    // named as this tab names it rather than by its path.
    const label = `${core.name || core.controlType} — ${partLabel(partName)} › ${what}`;
    activateInspectorColorTarget({ type: 'control', controlId: core.id, path, label }, current || shown(fallback));
  }

  // Moves with: the travel or the value. A part that moves with the value does not fill.
  function setRides(value) {
    if (value === 'handle') setPatch({ [`${prefix}.follows`]: 'handle', [`${prefix}.motion`]: 'none' });
    else set(`${prefix}.follows`, '');
  }
  // Fill: none, from the start, from the end, or from the start or the middle when bipolar.
  let fillChoice = $derived(filling ? (['end', 'origin'].includes(String(part?.fillFrom)) ? String(part.fillFrom) : 'start') : 'none');
  function setFill(value) {
    if (value === 'none') set(`${prefix}.motion`, 'none');
    else setPatch({ [`${prefix}.motion`]: 'fill', [`${prefix}.fillFrom`]: value });
  }

  // A distance in % or px. Changing the unit converts the value, so the part stays where it is on
  // this ribbon: along the travel's length, across its width.
  const unitOf = (key) => (String(layout[key] ?? 'percent') === 'px' ? 'px' : 'percent');
  function setUnit(valueKey, unitKey, unit, span) {
    const value = convertCrossfaderUnit(layout[valueKey], unitOf(unitKey), unit, span);
    setPatch({ [`${prefix}.Layout.${valueKey}`]: value, [`${prefix}.Layout.${unitKey}`]: unit });
  }

  function setBorder(value) {
    const thickness = Math.max(0, Number(value) || 0);
    setPatch({ [`${prefix}.Background.Border.enabled`]: thickness > 0, [`${prefix}.Background.Border.thickness`]: thickness });
  }

  function setFinish(kind) {
    if (kind === 'none') set(`${prefix}.Background.Effects.Material.enabled`, false);
    else setPatch({ [`${prefix}.Background.Effects.Material.enabled`]: true, [`${prefix}.Background.Effects.Material.kind`]: kind });
  }

  // Fill Type: a solid colour (with the set's shading over it, if any), or a gradient alone, edited
  // in the Gradient dock as a layer's is.
  let fillType = $derived(fill.gradientEnabled === true && fill.solidEnabled === false ? 'gradient' : 'solid');
  function openGradient() {
    if (!core?.id) return;
    openFillGradientEditor({
      controlId: core.id,
      targetPath: `${prefix}.Background.Fill`,
      fill,
      defaultGradient: DEFAULT_GRADIENT,
      seedGradient: (seeded) => set(`${prefix}.Background.Fill.gradient`, seeded),
      inspector: true,
    });
  }
  function setFillType(kind) {
    if (kind === 'gradient') {
      setPatch({ [`${prefix}.Background.Fill.gradientEnabled`]: true, [`${prefix}.Background.Fill.solidEnabled`]: false });
      openGradient();
    } else {
      setPatch({ [`${prefix}.Background.Fill.solidEnabled`]: true, [`${prefix}.Background.Fill.gradientEnabled`]: false });
    }
  }

  // Shading: the set's metal or dome laid over the part's own colour (models/buttonFormParts.js).
  const sameGradient = (a, b) => !!a && !!b && a.type === b.type && JSON.stringify(a.stops) === JSON.stringify(b.stops);
  let shading = $derived(fill.gradientEnabled !== true || !fill.gradient ? 'none'
    : sameGradient(fill.gradient, DEVICE_SHADINGS.metal) ? 'metal'
      : sameGradient(fill.gradient, DEVICE_SHADINGS.dome) ? 'dome' : 'custom');
  function setShading(kind) {
    if (kind === 'none') set(`${prefix}.Background.Fill.gradientEnabled`, false);
    else if (DEVICE_SHADINGS[kind]) {
      setPatch({
        [`${prefix}.Background.Fill.gradientEnabled`]: true,
        [`${prefix}.Background.Fill.solidEnabled`]: true,
        [`${prefix}.Background.Fill.gradient`]: DEVICE_SHADINGS[kind],
        [`${prefix}.Background.Fill.gradientOpacity`]: 100,
      });
    }
  }
</script>

{#snippet colourCell(label, path, value, fallback, what, hint, span = 2)}
  <PropertyCell {label} {span} {path} {hint}>
    <PropertyColor value={shown(value, fallback)} onchange={(v) => set(path, v)} onswatchclick={() => pickColour(path, value, fallback, what)} />
  </PropertyCell>
{/snippet}

{#snippet distanceCell(label, valueKey, unitKey, span, fallback, min, max, hint)}
  <PropertyCell {label} span={2} compact path={`${prefix}.Layout.${valueKey}`} {hint}>
    <div class="distance">
      <NumberCell {label} value={numberOr(layout[valueKey], fallback)} step={unitOf(unitKey) === 'px' ? 1 : 0.5} {min} {max}
        onchange={(v) => set(`${prefix}.Layout.${valueKey}`, v)} />
      <select class="val unit" aria-label={`${label} unit`} value={unitOf(unitKey)} onchange={(e) => setUnit(valueKey, unitKey, e.target.value, span)}>
        <option value="percent">%</option>
        <option value="px">px</option>
      </select>
    </div>
  </PropertyCell>
{/snippet}

<div class="ribbon-parts">
  <PropertySection title="Parts" icon={Boxes}>
    <div class="chips" role="tablist" aria-label="Ribbon parts">
      {#each RIBBON_DEVICE_PARTS as name (name)}
        <button type="button" role="tab" class="chip" class:on={partName === name} aria-selected={partName === name}
          title={`${partLabel(name)}${parts[name]?.visible === true ? '' : ' (hidden)'}`} onclick={() => { partName = name; }}>
          <span class="dot" class:drawn={parts[name]?.visible === true} aria-hidden="true"></span>{partLabel(name)}
        </button>
      {/each}
    </div>
  </PropertySection>

  {#if part}
    <!-- Keyed apart from the tab's own Motion section, which it is shown with. -->
  <PropertySection title="Motion" collapseKey="Part motion" icon={Activity}>
      <PropertyCell label="Moves with" span={2} path={`${prefix}.follows`} hint="A part on the travel stays where it is. A part that moves with the value is placed from the value, like the indicator.">
        <select class="val" aria-label="Moves with" value={ridesHandle ? 'handle' : 'travel'} onchange={(e) => setRides(e.target.value)}>
          <option value="travel">The travel</option>
          <option value="handle">The value</option>
        </select>
      </PropertyCell>
      <PropertyCell label="Fill" span={2} path={`${prefix}.motion`} disabled={ridesHandle} hint="A part that fills shows only a piece of its box, from the chosen end up to the value. A part that moves with the value cannot fill.">
        <select class="val" aria-label="Fill" value={fillChoice} disabled={ridesHandle} onchange={(e) => setFill(e.target.value)}>
          <option value="none">No fill</option>
          <option value="start">From the start</option>
          <option value="end">From the end</option>
          <option value="origin">From the start, or the middle when bipolar</option>
        </select>
      </PropertyCell>
    </PropertySection>

    <PropertySection title="When It Shows" icon={Hand}>
      <PropertyCell label="Shows" span={2} path={`${prefix}.touch`} hint="Always, only while the ribbon is touched, or only while it is not. Touched means touched with Glow on.">
        <select class="val" aria-label="Shows" value={String(part.touch ?? 'always')} onchange={(e) => set(`${prefix}.touch`, e.target.value)}>
          <option value="always">Always</option>
          <option value="only">Only while touched</option>
          <option value="never">Only while not touched</option>
        </select>
      </PropertyCell>
      <PropertyCell label="Only When Bipolar" span={2} path={`${prefix}.onlyBipolar`} hint="Draw the part only while the ribbon is bipolar, as the centre mark is.">
        <PropertyToggle value={part.onlyBipolar === true} ariaLabel="Only when bipolar" onchange={(next) => set(`${prefix}.onlyBipolar`, next)} />
      </PropertyCell>
      {#if !ridged}
        <PropertyCell label="Opacity While Touched" span={2} compact path={`${prefix}.activeOpacity`} hint="How much the part shows while the ribbon is touched, from 0 to 100. Empty means the same as its opacity.">
          <NumberCell label="Touched %" value={part.activeOpacity == null ? '' : percent(part.activeOpacity)} allowEmpty step={5} min={0} max={100}
            onchange={(v) => set(`${prefix}.activeOpacity`, v === '' || v == null ? null : fraction(v))} />
        </PropertyCell>
      {/if}
    </PropertySection>

    {#if ridged}
      <PropertySection title="Ridges" icon={Rows4}>
        <PropertyCell label="Lines" compact path={`${prefix}.patternCount`} hint="How many grip lines. 0 means one for every 6 pixels of travel, and at least 6.">
          <NumberCell label="Lines" value={numberOr(part.patternCount, 0)} defaultValue={0} step={1} min={0} max={200} onchange={(v) => set(`${prefix}.patternCount`, Math.max(0, Math.round(Number(v) || 0)))} />
        </PropertyCell>
        <PropertyCell label="Front Opacity" compact path={`${prefix}.opacity`} hint="How dark a line is where it faces you, from 0 to 100.">
          <NumberCell label="Front %" value={percent(part.opacity)} defaultValue={100} step={1} min={0} max={100} onchange={(v) => set(`${prefix}.opacity`, fraction(v))} />
        </PropertyCell>
        <PropertyCell label="Edge Opacity" compact path={`${prefix}.edgeOpacity`} hint="How dark a line is near the ends, from 0 to 100. Empty means the same as the front.">
          <NumberCell label="Edge %" value={part.edgeOpacity == null ? '' : percent(part.edgeOpacity)} allowEmpty step={1} min={0} max={100}
            onchange={(v) => set(`${prefix}.edgeOpacity`, v === '' || v == null ? null : fraction(v))} />
        </PropertyCell>
        {@render colourCell('Line Colour', `${prefix}.Background.Fill.colour`, fill.colour, 'FF000000', 'Line Colour', 'The colour of the grip lines.', 1)}
        {@render colourCell('Highlight', `${prefix}.activeColour`, part.activeColour, 'FFFFFFFF', 'Highlight', 'The colour of the thin highlight next to each line.', 2)}
        <PropertyCell label="Highlight Front" compact path={`${prefix}.activeOpacity`} hint="How bright a highlight is where it faces you, from 0 to 100.">
          <NumberCell label="Light %" value={part.activeOpacity == null ? 0 : percent(part.activeOpacity)} defaultValue={0} step={1} min={0} max={100} onchange={(v) => set(`${prefix}.activeOpacity`, fraction(v))} />
        </PropertyCell>
        <PropertyCell label="Highlight Edge" compact path={`${prefix}.activeEdgeOpacity`} hint="How bright a highlight is near the ends, from 0 to 100. Empty means the same as the front.">
          <NumberCell label="Light Edge %" value={part.activeEdgeOpacity == null ? '' : percent(part.activeEdgeOpacity)} allowEmpty step={1} min={0} max={100}
            onchange={(v) => set(`${prefix}.activeEdgeOpacity`, v === '' || v == null ? null : fraction(v))} />
        </PropertyCell>
      </PropertySection>
    {/if}

    <PropertySection title="Shape" icon={Shapes}>
      <PropertyCell label="Visible" path={`${prefix}.visible`} hint={`Draw the ${partLabel(partName).toLowerCase()} part.`}>
        <PropertyToggle value={part.visible === true} ariaLabel={`${partLabel(partName)} visible`} onchange={(next) => set(`${prefix}.visible`, next)} />
      </PropertyCell>
      <PropertyCell label="Shape" path={`${prefix}.shape`} hint="The outline of the part, for example a rectangle, an ellipse or a ring.">
        <select class="val" aria-label="Shape" value={String(part.shape ?? 'rect')} onchange={(e) => set(`${prefix}.shape`, e.target.value)}>
          {#each DEVICE_SHAPES as id (id)}<option value={id}>{SHAPE_LABELS[id] ?? word(id)}</option>{/each}
        </select>
      </PropertyCell>
      <PropertyCell label="Depth %" compact path={`${prefix}.shapeDepth`} hint="How deep a fold, a ring or a cut corner is, in percent of the part.">
        <NumberCell label="Depth %" value={numberOr(part.shapeDepth, 20)} defaultValue={20} step={0.5} min={0} max={100} onchange={(v) => set(`${prefix}.shapeDepth`, v)} />
      </PropertyCell>
      <PropertyCell label="Corner" compact path={`${prefix}.Background.Corners.radius`} hint="How round the corners are, in pixels, or in percent of the shorter side so the part keeps its shape at any size.">
        <NumberCell label="Corner" value={numberOr(corners.radius, 0)} defaultValue={0} step={0.5} min={0} max={200} onchange={(v) => set(`${prefix}.Background.Corners.radius`, v)} />
      </PropertyCell>
      <PropertyCell label="Corner Unit" path={`${prefix}.cornerUnit`} hint="Pixels, or percent of the shorter side.">
        <select class="val" aria-label="Corner unit" value={String(part.cornerUnit ?? 'px') === 'percent' ? 'percent' : 'px'} onchange={(e) => set(`${prefix}.cornerUnit`, e.target.value)}>
          <option value="px">px</option>
          <option value="percent">% of short side</option>
        </select>
      </PropertyCell>
      <PropertyCell label="Pattern" span={2} path={`${prefix}.pattern`} hint="Repeat the shape in lines, in a grid or in columns, for example for a row of lit cells.">
        <select class="val" aria-label="Pattern" value={pattern} onchange={(e) => set(`${prefix}.pattern`, e.target.value)}>
          {#each PATTERNS as [id, label] (id)}<option value={id}>{label}</option>{/each}
        </select>
      </PropertyCell>
      <PropertyCell label="Count" compact path={`${prefix}.patternCount`} disabled={pattern === 'solid' || ridged} hint="How many cells across, or how many lines. The grip lines' count is in the Ridges section.">
        <NumberCell label="Count" value={numberOr(part.patternCount, 4)} defaultValue={4} step={1} min={1} max={64} onchange={(v) => set(`${prefix}.patternCount`, v)} />
      </PropertyCell>
      <PropertyCell label="Rows" compact path={`${prefix}.patternRows`} disabled={pattern !== 'grid'} hint="How many rows, in a grid.">
        <NumberCell label="Rows" value={numberOr(part.patternRows, 3)} defaultValue={3} step={1} min={1} max={64} onchange={(v) => set(`${prefix}.patternRows`, v)} />
      </PropertyCell>
    </PropertySection>

    <PropertySection title="Position" icon={Move}>
      {@render distanceCell('Along', 'x', 'xUnit', travel.length, 0, -2000, 2000, ridesHandle
        ? 'Where the part is along the travel, measured from the value.'
        : 'Where the part is along the travel, measured from the start, where the value is 0.')}
      {@render distanceCell('Length', 'width', 'widthUnit', travel.length, 100, 0, 4000, 'How long the part is along the travel.')}
      {@render distanceCell('Across', 'y', 'yUnit', travel.across, 0, -2000, 2000, 'Where the part is across the travel, measured from the centre line. Positive values are below a horizontal ribbon and to the right of an upright one.')}
      {@render distanceCell('Thickness', 'height', 'heightUnit', travel.across, 10, 0, 4000, 'How thick the part is across the travel.')}
      <PropertyCell label="Grow Along" compact path={`${prefix}.growAlong`} hint="How far the part reaches past each end of its box, in pixels. A negative value makes it shorter.">
        <NumberCell label="Grow Along" value={numberOr(part.growAlong, 0)} defaultValue={0} step={0.5} min={-200} max={200} onchange={(v) => set(`${prefix}.growAlong`, v)} />
      </PropertyCell>
      <PropertyCell label="Grow Across" compact path={`${prefix}.growAcross`} hint="How far the part reaches past each side of its box, in pixels. A negative value makes it thinner.">
        <NumberCell label="Grow Across" value={numberOr(part.growAcross, 0)} defaultValue={0} step={0.5} min={-200} max={200} onchange={(v) => set(`${prefix}.growAcross`, v)} />
      </PropertyCell>
      <PropertyCell label="Anchor" span={2} path={`${prefix}.Layout.anchorX`} hint="Which point of the part Along places: its start, its middle or its end.">
        <select class="val" aria-label="Anchor along" value={String(layout.anchorX ?? 'left')} onchange={(e) => set(`${prefix}.Layout.anchorX`, e.target.value)}>
          <option value="left">Start</option>
          <option value="center">Middle</option>
          <option value="right">End</option>
        </select>
      </PropertyCell>
      <PropertyCell label="Anchor Across" span={2} path={`${prefix}.Layout.anchorY`} hint="Which point of the part Across places: its top, its middle or its bottom.">
        <select class="val" aria-label="Anchor across" value={String(layout.anchorY ?? 'center')} onchange={(e) => set(`${prefix}.Layout.anchorY`, e.target.value)}>
          <option value="top">Top</option>
          <option value="center">Middle</option>
          <option value="bottom">Bottom</option>
        </select>
      </PropertyCell>
      <PropertyCell label="Layer" compact path={`${prefix}.zIndex`} hint="The place of the part in the stack. A higher number draws in front.">
        <NumberCell label="Layer" value={numberOr(part.zIndex, 0)} step={1} min={-10} max={50} onchange={(v) => set(`${prefix}.zIndex`, v)} />
      </PropertyCell>
    </PropertySection>

    <PropertySection title="Appearance" icon={Palette}>
      {#if !ridged}
      {@render colourCell('Fill', `${prefix}.Background.Fill.colour`, fill.colour, 'FF3A3A3A', 'Fill', 'The colour of the part. The swatch opens it in the Colors dock. The field takes AARRGGBB or RRGGBB.')}
      {/if}
      <PropertyCell label="Fill Type" path={`${prefix}.Background.Fill.solidEnabled`} hint="A solid colour, or a gradient only. A gradient is edited in the Gradient dock.">
        <div class="fill-type">
          <select class="val" aria-label="Fill type" value={fillType} onchange={(e) => setFillType(e.target.value)}>
            <option value="solid">Solid</option>
            <option value="gradient">Gradient</option>
          </select>
          {#if fillType === 'gradient'}<button type="button" class="edit" title="Edit the gradient in the Gradient dock" aria-label="Edit the gradient" onclick={openGradient}>…</button>{/if}
        </div>
      </PropertyCell>
      {#if !ridged}
      <PropertyCell label="Opacity" compact path={`${prefix}.opacity`} hint="How much the part shows, from 0 to 100.">
        <NumberCell label="Opacity" value={percent(part.opacity)} defaultValue={100} step={5} min={0} max={100} onchange={(v) => set(`${prefix}.opacity`, fraction(v))} />
      </PropertyCell>
      {/if}
      <PropertyCell label="Finish" path={`${prefix}.Background.Effects.Material.kind`} hint="A surface finish, lit by the lamp of the control set.">
        <select class="val" aria-label="Finish" value={material.enabled === true ? String(material.kind ?? 'blast') : 'none'} onchange={(e) => setFinish(e.target.value)}>
          <option value="none">None</option>
          {#each MATERIAL_KINDS as kind (kind)}<option value={kind}>{word(kind)}</option>{/each}
        </select>
      </PropertyCell>
      <PropertyCell label="Border" compact path={`${prefix}.Background.Border.thickness`} hint="The width of the edge, in pixels. 0 means no edge.">
        <NumberCell label="Border" value={border.enabled === true ? numberOr(border.thickness, 0) : 0} defaultValue={0} step={0.5} min={0} max={20} onchange={(v) => setBorder(v)} />
      </PropertyCell>
      <PropertyCell label="Shading" path={`${prefix}.Background.Fill.gradientEnabled`} disabled={fillType === 'gradient'} hint="Lays the metal or dome shading of the control sets over the colour of the part.">
        <select class="val" aria-label="Shading" value={fillType === 'gradient' ? 'custom' : shading} disabled={fillType === 'gradient'} onchange={(e) => setShading(e.target.value)}>
          <option value="none">None</option>
          <option value="metal">Metal</option>
          <option value="dome">Dome</option>
          {#if shading === 'custom' || fillType === 'gradient'}<option value="custom" disabled>Custom gradient</option>{/if}
        </select>
      </PropertyCell>
      {@render colourCell('Border Colour', `${prefix}.Background.Border.colour`, border.colour, 'FF333333', 'Border Colour', 'The colour of the edge.')}
    </PropertySection>

    <PropertySection title="Drop Shadow" icon={SunDim}>
      <PropertyCell label="Right" compact path={`${prefix}.shadowOffsetX`} hint="How far the shadow falls to the right, in pixels. Use a negative value for the left.">
        <NumberCell label="Right" value={numberOr(part.shadowOffsetX, 0)} defaultValue={0} step={0.5} min={-50} max={50} onchange={(v) => set(`${prefix}.shadowOffsetX`, v)} />
      </PropertyCell>
      <PropertyCell label="Down" compact path={`${prefix}.shadowOffset`} hint="How far the shadow falls down, in pixels. Use a negative value for up.">
        <NumberCell label="Down" value={numberOr(part.shadowOffset, 0)} defaultValue={0} step={0.5} min={-50} max={50} onchange={(v) => set(`${prefix}.shadowOffset`, v)} />
      </PropertyCell>
      <PropertyCell label="Blur" compact path={`${prefix}.shadowBlur`} hint="How soft the edge of the shadow is, in pixels. 0 gives a hard edge.">
        <NumberCell label="Blur" value={numberOr(part.shadowBlur, 0)} defaultValue={0} step={0.5} min={0} max={50} onchange={(v) => set(`${prefix}.shadowBlur`, v)} />
      </PropertyCell>
      {@render colourCell('Colour', `${prefix}.shadowColour`, part.shadowColour, '99000000', 'Shadow Colour', 'The colour of the shadow. Its alpha sets how dark it is. With Right, Down and Blur all 0 there is no shadow.', 1)}
    </PropertySection>
  {/if}
</div>

<style>
  .ribbon-parts { min-width: 0; }
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
  .val:disabled { opacity: .45; }
  .chips { grid-column: 1 / -1; display: grid; grid-template-columns: repeat(5, minmax(0, 1fr)); gap: 4px; }
  .chip { display: flex; flex-direction: column; align-items: center; gap: 3px; min-width: 0; padding: 5px 2px; border: 1px solid #333; border-radius: 4px;
    background: #1A1A1A; color: #BBB; font: inherit; font-size: 11px; cursor: pointer; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .chip:hover { border-color: #5B9BD5; color: #FFF; }
  .chip.on { background: #0B3E61; border-color: #0B6EB5; color: #FFF; }
  .dot { width: 6px; height: 6px; border-radius: 50%; background: #555; }
  .dot.drawn { background: #4CAF50; }
  .distance, .fill-type { display: flex; align-items: center; gap: 4px; min-width: 0; }
  .distance :global(:first-child) { flex: 1; min-width: 0; }
  .unit { width: 52px; flex: none; }
  .edit { width: 22px; height: 22px; flex: none; padding: 0; border: 1px solid #333; border-radius: 3px; background: #1A1A1A; color: #AAA; cursor: pointer; }
  .edit:hover { border-color: #5B9BD5; color: #FFF; }
</style>
