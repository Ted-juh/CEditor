<script>
  // Message shapes — the SysEx envelopes inherited from the manufacturer (DT1/RQ1), with their
  // byte order + checksum. Defined once; the parameter table and dumps build on them. A shape read
  // from the maker's manual says so, with its page, until the device has answered one.
  import { shapeTemplate, byteOrderLabel, checksumLabel } from './dpdLabels.js';
  let { merged } = $props();
  let shapes = $derived(merged?.messageShapes ?? []);
  const fromManual = (s) => s.provenance?.source === 'imported' && !s.provenance.verifiedOnHardware;
</script>

<div class="shead"><h1>Message shapes</h1></div>
{#if merged?.inherits}<p class="sub">Inherited from the {merged.inherits} template.</p>{/if}
<div class="note"><span>ⓘ</span><div>The parameter table and dumps build on these shapes. Open one if a row fails its round-trip check.</div></div>

{#each shapes as s (s.id)}
  <div class="layoutbox" style="margin-bottom:16px">
    <div class="lh">
      <span class="lt">{s.id.toUpperCase()} · {s.kind}</span>
      <span class="lm">{shapeTemplate(s, merged)}</span>
      {#if fromManual(s)}
        <span style="margin-left:auto" class="status-pill shape-unconfirmed" title="Read from the manual; not yet answered by the device"><span class="chk warn">?</span> from the manual{s.source?.page ? `, p.${s.source.page}` : ''} · unconfirmed</span>
      {:else}
        <span style="margin-left:auto" class="status-pill"><span class="chk ok">✓</span> {s.id}</span>
      {/if}
    </div>
    <div class="offsetrow"><div class="off">byte order</div><div class="pp">{byteOrderLabel(merged?.byteOrder)}</div><div class="enc"></div><div class="ck"></div></div>
    <div class="offsetrow"><div class="off">checksum</div><div class="pp">{checksumLabel(s.checksum ?? merged?.checksum)}</div><div class="enc"></div><div class="ck"></div></div>
  </div>
{:else}
  <div class="placeholder">No message shapes resolved for this device.</div>
{/each}
