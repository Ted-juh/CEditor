<script>
  /**
   * The settings a preset set on a control, and the preset it set them from (utils/presetSettings.js):
   * what it set, each the control now holds differently marked with Revert, and Apply to preset, Clear
   * overrides, Detach and Remove — PresetLinkCard.svelte's, for an animation, with Remove beside them,
   * since settings have no animation to delete: Remove puts back what the preset set and the author has
   * not changed since. Where a newer version is to be had, it offers it.
   */
  import {
    animationPresetLibrary, panelAnimationPresets, applySettingsToPreset, clearSettingsOverrides, detachSettings,
    presetTitle, removePresetSettings, revertSettingOverride, settingsFollowedBy, updatePanelPreset, updateSettingsFollower,
  } from '../../stores/animationPresetLibrary.js';
  import { settingNow } from '../../utils/presetSettings.js';
  import { settingWords } from '../../models/componentMotion.js';
  import { PRODUCT_NAME } from '../../product.js';

  let { control = null, presetId = '', onreport = () => {} } = $props();

  let controlId = $derived(control?._children?.Core?.id ?? '');
  // Read again whenever the control, the panel's presets or yours change.
  let info = $derived.by(() => {
    void control; void $panelAnimationPresets; void $animationPresetLibrary;
    return settingsFollowedBy(controlId, presetId);
  });
  let title = $derived(presetTitle(info.preset));
  const plural = (n, word) => `${n} ${word}${n === 1 ? '' : 's'}`;

  function pushToPreset() {
    const result = applySettingsToPreset(controlId, presetId);
    onreport(result.reason ?? `${title} is version ${result.preset.revision}: ${plural(result.followers, 'control')} follow it.`);
  }

  function remove() {
    const result = removePresetSettings(controlId, presetId);
    onreport(result.reason ?? `${title || 'The preset'} taken off: ${plural(result.reset, 'setting')} back to ${result.reset === 1 ? 'its' : 'their'} default.`);
  }

  function bringIn() {
    const result = updatePanelPreset(presetId);
    onreport(result.reason ?? `${title} brought up to date here: ${plural(result.followers, 'thing')} follow it.`);
  }
</script>

{#if info.link}
  <div class="link" data-settings-link={presetId}>
    <div class="head">
      {#if info.preset}
        <span class="what" title={`${title}, version ${info.link.revision}`}>From <b>{title}</b> <span class="ver">v{info.link.revision}</span></span>
      {:else}
        <span class="what">From a preset this panel no longer carries.</span>
      {/if}
      <span class="tools">
        {#if info.preset}
          <button type="button" class="tb" disabled={!info.overrides.length} title="Make these settings the preset's, for everything that follows it" onclick={pushToPreset}>Apply to preset</button>
          <button type="button" class="tb" disabled={!info.overrides.length} title="Put every setting back to what the preset set" onclick={() => clearSettingsOverrides(controlId, presetId)}>Clear overrides</button>
        {/if}
        <button type="button" class="tb" title="Keep these settings and stop following the preset" onclick={() => detachSettings(controlId, presetId)}>Detach</button>
        <button type="button" class="tb" data-remove-settings title="Put back what the preset set and has not been changed since, and stop following it" onclick={remove}>Remove</button>
      </span>
    </div>
    {#if info.newer}
      <div class="newer">
        This panel has version {info.preset.revision}.
        <button type="button" class="tb" onclick={() => updateSettingsFollower(controlId, presetId)}>Update</button>
      </div>
    {/if}
    {#if info.source}
      <div class="newer">
        {$animationPresetLibrary.some((preset) => preset.id === presetId) ? 'Your library' : `This ${PRODUCT_NAME}`} has version {info.source.revision}.
        <button type="button" class="tb" onclick={bringIn}>Bring it in</button>
      </div>
    {/if}
    <ul class="sets" aria-label="What it set">
      {#each Object.entries(info.link.fields) as [path, value] (path)}
        {@const changed = info.overrides.includes(path)}
        <li class="set" class:override={changed} data-setting={path}>
          <span class="key">{settingWords(path, value)}</span>
          {#if changed}
            <span class="val"><i>here:</i> {settingWords(path, settingNow(control, path))}</span>
            <button type="button" class="tb rv" onclick={() => revertSettingOverride(controlId, presetId, path)}>Revert</button>
          {/if}
        </li>
      {/each}
    </ul>
  </div>
{/if}

<style>
  /* PresetLinkCard.svelte's look: the two cards sit in the same tab. */
  .link { display: flex; flex-direction: column; gap: 5px; padding: 7px 9px; border: 1px solid #23415A; border-radius: 6px; background: #13212D; font-size: 13px; color: #CFE3F2; }
  .head { display: flex; align-items: center; justify-content: space-between; gap: 8px; flex-wrap: wrap; }
  .what { min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .what b { font-weight: 600; color: #E8F4FF; }
  .ver { font-size: 11px; color: #8FB4D3; }
  .tools { display: flex; gap: 5px; flex-wrap: wrap; }
  .tb { height: 24px; padding: 0 8px; border: 1px solid #2E5677; border-radius: 5px; background: #16314A; color: #D6ECFF; font: 400 12px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer; white-space: nowrap; }
  .tb:hover:not(:disabled) { border-color: #5AA9E6; }
  .tb:disabled { opacity: 0.45; cursor: default; }
  .newer { display: flex; align-items: center; gap: 8px; color: #F6D58A; font-size: 12px; }
  .sets { list-style: none; margin: 0; padding: 0; display: flex; flex-direction: column; gap: 3px; }
  .set { position: relative; display: grid; grid-template-columns: minmax(0, auto) minmax(0, 1fr) auto; align-items: center; gap: 8px; padding-left: 7px; font-size: 12px; }
  /* An override marked as the properties panel marks one of a control set: a bar, and the name in bold. */
  .set.override::before { content: ''; position: absolute; left: 0; top: 2px; bottom: 2px; width: 2px; border-radius: 1px; background: #2A8FD6; }
  .set.override .key { font-weight: 600; color: #E8F4FF; }
  .val { min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; color: #CFE3F2; }
  .val i { font-style: normal; color: #8FB4D3; }
  .rv { height: 22px; }
</style>
