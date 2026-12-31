<script>
  /** One of HoSTage's own effects: its picture, and every setting it has, in their groups. */
  import ParameterCell from './ParameterCell.svelte';
  import EffectPicture from './EffectPicture.svelte';
  import EqPlot from './EqPlot.svelte';
  import { BUILT_IN_EFFECTS, eqDb, normalisedValue, realValues } from '../../utils/builtInEffects.js';
  import { hostParameters, setParameter, beginParameterGesture, endParameterGesture } from '../../stores/instrumentHost.js';

  let { effect, tempo = 120, onstart = () => {}, onend = () => {} } = $props();

  let about = $derived(BUILT_IN_EFFECTS[effect.pluginCeId]);
  let ready = $derived($hostParameters.partId === effect.effectId);
  let values = $derived(realValues(effect.pluginCeId, ready ? $hostParameters.parameters : []));
  // The EQ's four points, each two settings: drag one on the picture and both move.
  const POINTS = ['low', 'mid1', 'mid2', 'high'];
  const settingOf = (id) => about.settings.find((s) => s.id === id);
  let points = $derived(about?.picture !== 'eq' ? [] : POINTS.map((id) => {
    const { low, high, group } = settingOf(`${id}hz`);
    return { name: group, hz: values[`${id}hz`], db: values[`${id}db`], low, high };
  }));
  const eqResponse = (shown, hz) => eqDb({ ...values, ...Object.fromEntries(shown.flatMap((p, i) =>
    [[`${POINTS[i]}hz`, p.hz], [`${POINTS[i]}db`, p.db]])) }, hz);
  const eachOf = (i, run) => { for (const id of [`${POINTS[i]}hz`, `${POINTS[i]}db`]) run(effect.effectId, id); };
  function movePoint(i, { hz, db }) {
    for (const [id, real] of [[`${POINTS[i]}hz`, hz], [`${POINTS[i]}db`, db]])
      setParameter(effect.effectId, id, normalisedValue(settingOf(id), real));
  }

  // A delay is set in notes or in milliseconds; only the one that counts is shown.
  const counts = (id) => !('sync' in values) || (id === 'note' ? values.sync === 1 : id !== 'time' || values.sync === 0);
  let groups = $derived.by(() => {
    const out = [];
    for (const p of ready ? $hostParameters.parameters : []) {
      if (!counts(p.id)) continue;
      const group = out.find((g) => g.name === p.group);
      if (group) group.rows.push(p); else out.push({ name: p.group, rows: [p] });
    }
    return out;
  });
</script>

{#if about && ready}
  <div class="room"><div class="effect" data-testid="built-in-effect">
    {#if about.picture === 'eq'}
      <EqPlot {points} response={eqResponse} range={24} onmove={movePoint}
              onstart={(i) => eachOf(i, beginParameterGesture)} onend={(i) => eachOf(i, endParameterGesture)} />
    {:else}
      <EffectPicture picture={about.picture} {values} {tempo} />
    {/if}
    {#each groups as group (group.name)}
      <section aria-label={group.name}><h4>{group.name}</h4>
        <div class="grid">
          {#each group.rows as p (p.id)}<ParameterCell targetId={effect.effectId} {p} star={false} {onstart} {onend} />{/each}
        </div>
      </section>
    {/each}
  </div></div>
{:else}
  <p class="note">Reading the settings of {effect.pluginName}…</p>
{/if}

<style>
  .effect { display: flex; flex-wrap: wrap; gap: 14px 22px; align-items: flex-start; }
  h4 { margin: 0 0 5px; font-size: 13px; line-height: 18px; font-weight: 500; color: var(--host-text-soft, #aab5be); }
  /* Three down, then a column beside them. */
  .grid { display: grid; grid-auto-flow: column; grid-template-rows: repeat(3, auto); grid-auto-columns: 150px; gap: 8px 10px; }
  /* A narrow dock: narrower fields, so the EQ still sits beside its picture. */
  .room { container: effect / inline-size; }
  @container effect (max-width: 1130px) { .effect { gap: 14px; } .grid { grid-auto-columns: 112px; gap: 8px; } }
  .note { margin: 0; font-size: 13px; color: var(--host-text-dim, #8d99a5); }
</style>
