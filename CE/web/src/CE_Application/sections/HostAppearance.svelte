<script>
  import { palettes, contrastIssues, filledText } from '../utils/hostageSkin.js';
  let { controller, program, stage, onchange } = $props();
</script>
<section aria-label="Appearance">
  {#each [['controller','CTRL49 and dock pages',controller],['program','HoSTage window',program],['stage','Stage screen',stage]] as [key,label,id]}
    {@const resolved = id < 0 ? program : id}
    {@const issues = contrastIssues(palettes[resolved] || palettes[0])}
    <fieldset><legend>{label}</legend>
      {#if key === 'stage'}<button type="button" aria-pressed={id === -1} onclick={() => onchange(key,-1)}>Follow HoSTage</button>{/if}
      {#each palettes as p, i}
        <button type="button" aria-pressed={i === id} onclick={() => onchange(key,i)} aria-label={p.name}
          style={`--swatch:${p.card};--ink:${p.text};--chip:${p.on};--focus:${filledText(p,'on')}`}>
          <i aria-hidden="true">{i === id ? '✓' : ''}</i>{i === 0 ? 'HoSTage' : p.name}
        </button>
      {/each}
      {#if issues.length}<p>Low contrast · {issues.map(([a,b]) => a+' on '+b).join(', ')}</p>{/if}
    </fieldset>
  {/each}
</section>
<style>
  section { display:grid; gap:1rem; }
  fieldset { border:1px solid var(--host-line); padding:.5rem; }
  :global(.host-workspace.host-workspace) fieldset button[aria-label] { margin:.2rem; background:var(--swatch,var(--host-field)); color:var(--ink,var(--host-text)); }
  fieldset button[aria-pressed=true] { outline:2px solid var(--host-accent); }
  i { display:inline-grid; place-items:center; min-width:1rem; margin-right:.4rem; background:var(--chip); color:var(--focus); font-style:normal; }
  p { color:var(--host-pending); margin:.35rem; }
</style>
