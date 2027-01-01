<script>
  /** Draw or Select, for the piano roll, the drum grid and the chords alike. */
  import Segmented from './Segmented.svelte';
  import { picking } from '../../utils/notePicks.svelte.js';
</script>

<Segmented options={[{ value: 'draw', label: 'Draw' }, { value: 'select', label: 'Select', title: 'Drag a box to select. Shift+drag does it while you draw' }]}
           value={picking.tool} label="Draw or select" testid="pick-tool" onchange={(tool) => (picking.tool = tool)} />
