<script>
  /**
   * A preset of settings alone, shown on the control it would go on: a copy of that control with the
   * preset's settings laid in, drawn by the preview surface as Preview draws it, so its motion plays
   * (a Tab container's Slide gliding as its Demo pages it). utils/effectPreview.js draws an effect on a
   * stand-in; a setting has no effect to draw, only the control's own motion, so this draws the control.
   *
   * The copy has an id of its own, so the preview session it plays in is not the control's; it is on a
   * panel of its own, the control at its corner, with the real panel's control sets so it is drawn as
   * there. No pointer reaches it: nothing in it is turned, pressed or sent. Under reduced motion the
   * control is drawn with the settings on and nothing moves, as Preview does.
   */
  import { get } from 'svelte/store';
  import PanelPreviewSurface from '../../editor/PanelPreviewSurface.svelte';
  import { panels } from '../../stores/panels.js';
  import { flatControls } from '../../utils/containment.js';
  import { setNestedValue } from '../../stores/controlTreeUtils.js';

  let { control = null, preset = null, width = 260, height = 150 } = $props();

  const PREVIEW_SUFFIX = '__presetPreview';
  /** The panel the control is on, for its sets and its page size. */
  function panelOf(id) {
    return get(panels).find((panel) => flatControls(panel.controls ?? []).some((entry) => entry?._children?.Core?.id === id)) ?? null;
  }

  // Each control in the copy, the control and what it holds, gets an id of its own.
  function renamed(node) {
    if (!node || typeof node !== 'object') return node;
    const core = node._children?.Core;
    if (core?.id) core.id = `${core.id}${PREVIEW_SUFFIX}`;
    for (const child of Object.values(node._children?.Children?._children ?? {})) renamed(child);
    return node;
  }

  let mini = $derived.by(() => {
    const id = control?._children?.Core?.id;
    if (!id || !preset) return null;
    const copy = JSON.parse(JSON.stringify(control));
    for (const [path, value] of Object.entries(preset.fields ?? {})) setNestedValue(copy, path, JSON.parse(JSON.stringify(value)));
    const transform = copy._children.Transform;
    const w = Math.max(1, Number(transform.width) || 1);
    const h = Math.max(1, Number(transform.height) || 1);
    transform.x = 0;
    transform.y = 0;
    const panel = panelOf(id);
    return {
      panel: {
        ...(panel ?? {}),
        id: `preset-preview:${id}`,
        name: 'Preview',
        width: w,
        height: h,
        controls: [renamed(copy)],
        animationScenes: [],
        scripts: [],
      },
      w,
      h,
    };
  });
  let scale = $derived(mini ? Math.min(width / mini.w, height / mini.h, 1.5) : 1);
</script>

{#if mini}
  <div class="frame" style={`width:${width}px;height:${height}px`} data-settings-preview={preset?.id}>
    <div class="board" style={`width:${mini.w * scale}px;height:${mini.h * scale}px`}>
      <PanelPreviewSurface panel={mini.panel} {scale} />
    </div>
  </div>
{/if}

<style>
  .frame { display: flex; align-items: center; justify-content: center; overflow: hidden; border-radius: 5px; background: #101316; }
  /* Shown, never handled: no pointer reaches the copy. */
  .board { position: relative; pointer-events: none; }
</style>
