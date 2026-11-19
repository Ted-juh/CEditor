<script>
  let {reading} = $props();
  function points(db) {
    return db.map((v,i)=>`${100*i/(db.length-1)},${Math.max(0,Math.min(32,-v/2))}`).join(' ');
  }
</script>
<details>
  <summary>{reading.label}</summary>
  <div class="reading">
    <span>In {reading.input.toFixed(1)} dB · Out {reading.output.toFixed(1)} dB</span>
    {#each [['Spectrum',reading.inputBands,reading.outputBands],['Level · 4 s',reading.inputHistory,reading.outputHistory]] as plot}
      <div>{plot[0]}
        <svg viewBox="0 0 100 32" role="img" aria-label={plot[0] + ', input and output'}>
          <polyline points={points(plot[1])} /><polyline class="out" points={points(plot[2])} />
        </svg>
      </div>
    {/each}
    <span>Gain {reading.gain.toFixed(1)} dB · Tone {reading.tone.toFixed(1)} dB</span>
    <span>Squash {reading.squash.toFixed(1)} dB · Width {reading.width.toFixed(0)}% · Tail {reading.tail.toFixed(1)} s</span>
  </div>
</details>
<style>
  details { position:relative; }
  summary { cursor:pointer; }
  .reading { position:absolute; z-index:4; display:grid; gap:.45em; padding:.7em; background:var(--panel,#182028); color:var(--text,#e4eaf0); min-width:17em; border:1px solid currentColor; }
  svg { width:100%; height:3em; display:block; background:#12171d; }
  polyline { fill:none; stroke:#aab4c1; stroke-width:1; }
  .out { stroke:#59d9ce; }
</style>
