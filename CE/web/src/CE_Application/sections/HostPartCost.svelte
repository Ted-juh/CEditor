<script>
  import { hostMeters } from '../stores/hostMeters.js';
  let { part } = $props();
  let load = $derived($hostMeters.channels[part.partId]?.workerLoad);
  let otherLoads = $derived(Object.entries($hostMeters.channels).filter(([id,ch]) => id !== part.partId && Number.isFinite(ch.workerLoad)).map(([,ch]) => ch.workerLoad));
  let average = $derived(otherLoads.reduce((a,b) => a+b,0) / otherLoads.length);
</script>
<span class:high={load > 5 && load > 2 * average} title="Instrument and active inserts · percentage of one audio block spent processing">
  CPU {Number.isFinite(load) && !part.hardware ? load.toFixed(1) + '%' : '—'}
</span>
<style>
  span { white-space:nowrap; font-variant-numeric:tabular-nums; }
  .high { color:var(--skin-warn, #f2b459); }
</style>
