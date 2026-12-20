<script>
  /**
   * Display Panel — bottom dock with mini displays/tools.
   * Tabs for: Colors, Gradient, Notepad, Viewer, Tools, Console.
   */
  import { onDestroy, untrack } from 'svelte';
  import AlignCenter from 'lucide-svelte/icons/align-center';
  import AccessibilityIcon from 'lucide-svelte/icons/accessibility';
  import Cable from 'lucide-svelte/icons/cable';
  import Share2 from 'lucide-svelte/icons/share-2';
  import Image from 'lucide-svelte/icons/image';
  import Palette from 'lucide-svelte/icons/palette';
  import Play from 'lucide-svelte/icons/play';
  import StickyNote from 'lucide-svelte/icons/sticky-note';
  import SwatchBook from 'lucide-svelte/icons/swatch-book';
  import Sparkles from 'lucide-svelte/icons/sparkles';
  import Contrast from 'lucide-svelte/icons/contrast';
  import Cylinder from 'lucide-svelte/icons/cylinder';
  import Box from 'lucide-svelte/icons/box';
  import TypeIcon from 'lucide-svelte/icons/type';
  import Boxes from 'lucide-svelte/icons/boxes';
  import MonitorIcon from 'lucide-svelte/icons/monitor';
  // Braces: Share2 is Routes' and Cable is Device's, and a strip where two tabs wear the same
  // icon is a strip you cannot scan.
  import Braces from 'lucide-svelte/icons/braces';
  import LibraryBig from 'lucide-svelte/icons/library-big';
  import Spline from 'lucide-svelte/icons/spline';
  import PencilRuler from 'lucide-svelte/icons/pencil-ruler';
  import Terminal from 'lucide-svelte/icons/terminal';
  import Activity from 'lucide-svelte/icons/activity';
  // Per-icon import, never the lucide-svelte barrel — treeshake is off, so a barrel drags the whole
  // ~1800-icon index in behind it. See the comment on `treeshake: false` in vite.config.js.
  import PlugZap from 'lucide-svelte/icons/plug-zap';
  import Camera from 'lucide-svelte/icons/camera';
  import LayersIcon from 'lucide-svelte/icons/layers';
  import Columns2 from 'lucide-svelte/icons/columns-2';
  import DisplayBesidePane from './DisplayBesidePane.svelte';
  import { dragScrub } from '../scrub/dragScrubAction';
  import ColorChooser from '../components/ColorChooser.svelte';
  import ColorSettings from '../components/ColorSettings.svelte';
  import GradientMiniPreview from '../components/GradientMiniPreview.svelte';
  import { deriveProxyGeometry, proxyShapeKind } from '../utils/gradientProxyGeometry.js';
  import { gradientShapeOverride } from '../stores/gradientProxyShape.js';
  import SwatchGrid from '../components/SwatchGrid.svelte';
  import GradientTab from './GradientTab.svelte';
  import { activePanel, updatePanel } from '../stores/panels.js';
  import {
    colorTarget, applyColorToTarget, applyRoleToTarget, clearColorTarget, colorTargetAcceptsRoles, colorTargetRestoreValue, colorTargetSet,
    restoreColorTargetSelection,
  } from '../stores/colorTarget.js';
  import { controlSetLibrary } from '../stores/controlSetLibrary.js';
  import { ROLE_GROUPS, roleLabel } from '../models/setEditing.js';
  import { makeTokenReference, resolveColourLiteral, tokenNameOf } from '../models/controlSets.js';
  import { gradientTarget, applyGradientToTarget, clearGradientTarget } from '../stores/gradientTarget.js';
  import { componentDesignerStatus, designerLayerRequest } from '../stores/componentDesignerStatus.js';
  import { updateControlProperty } from '../stores/controls.js';
  import { picturePixels } from '../utils/linearEdges.js';
  import { drawnColour, rgbColour } from '../utils/pictureRecolour.js';
  import { designerFillTarget, followDesignerFill } from '../stores/designerColourTarget.js';
  import { displayTabRequest } from '../stores/displayTab.js';
  import { setPanelVisibility } from '../stores/panelVisibility.js';
  import { editorTarget, tabForEditorTarget } from '../stores/editorTarget.js';
  import { deepClone } from '../utils/deepClone.js';
  import { readStoredJson, readStoredNumber, writeStoredJson } from '../utils/localStorageState.js';
  import { getActivePalette, saveActiveColors } from '../stores/palettes.js';
  import { PALETTE_SIZE, placeInFirstEmpty } from '../utils/paletteLibrary.js';
  import { syncExternalTarget } from '../utils/targetSync.js';
  import { splitColourAlpha, alphaToHex } from '../utils/colorMath.js';
  import { impliedDockTab } from '../utils/displayDock.js';
  import { flatControls } from '../utils/containment.js';
  import { collectDocumentColours } from '../utils/documentColours.js';
  import { applyTextColourAtOffsets, sanitizeNotepadHtml } from '../utils/richTextEditing.js';
  import { recentColours, recordRecentColour } from '../stores/recentColours.js';
  import { previewModeEnabled } from '../stores/interactionPreview.js';

  let props = $props();
  let onTabChange = $derived(props.onTabChange);
  let visible = $derived(props.visible ?? true);

  const DISPLAY_TAB_STORAGE_KEY = 'ce.displayPanel.activeTab';
  const DEFAULT_DISPLAY_TAB = 'colors';
  // 'effects' is BACK, and the reason it went is why this one is built the way it is. The first
  // one was a placeholder reading "full editing coming soon" in a prime slot next to Colors and
  // Gradient (B10), and it was deleted because a tab that only points elsewhere costs a slot and a
  // click and teaches the user that the tabs here may be empty. EffectsTab does the editing — the
  // stack, the specimen, the settings and the looks are all in it — which is the bar that rule
  // sets. If it is ever reduced to a pointer at the properties panel again, delete it again.
  // ('layers' was missing here while shipping as a tab — same sanitiser, same consequence, so it
  // is listed now.)
  const DISPLAY_TAB_IDS = new Set(['colors', 'gradient', 'effects', 'mask', 'render', 'scene3d', 'type', 'assets', 'screen', 'api', 'library', 'animation', 'designer', 'notepad', 'viewer', 'layers', 'align', 'device', 'midi', 'ports', 'routes', 'snapshots', 'preview', 'access', 'console']);
  const LAZY_TAB_LOADERS = {
    effects: () => import('../components/EffectsTab.svelte').then((module) => ({ default: module.default })),
    mask: () => import('../components/MaskTab.svelte').then((module) => ({ default: module.default })),
    render: () => import('../components/RenderTab.svelte').then((module) => ({ default: module.default })),
    scene3d: () => import('../components/Scene3dTab.svelte').then((module) => ({ default: module.default })),
    type: () => import('../components/TextDock.svelte').then((module) => ({ default: module.default })),
    assets: () => import('../components/AssetsTab.svelte').then((module) => ({ default: module.default })),
    screen: () => import('../components/ScreenTab.svelte').then((module) => ({ default: module.default })),
    api: () => import('../components/ApiTab.svelte').then((module) => ({ default: module.default })),
    library: () => import('../components/LibraryTab.svelte').then((module) => ({ default: module.default })),
    animation: () => import('../components/AnimationTab.svelte').then((module) => ({ default: module.default })),
    designer: () => import('../components/DesignerTab.svelte').then((module) => ({ default: module.default })),
    notepad: () => import('./NotepadTab.svelte').then((module) => ({ default: module.default })),
    viewer: () => import('./ViewerTab.svelte').then((module) => ({ default: module.default })),
    layers: () => import('./LayersTab.svelte').then((module) => ({ default: module.default })),
    align: () => import('../components/AlignmentPanel.svelte').then((module) => ({ default: module.default })),
    device: () => import('../components/ParameterBrowserTab.svelte').then((module) => ({ default: module.default })),
    midi: () => import('../components/MidiMonitorTab.svelte').then((module) => ({ default: module.default })),
    ports: () => import('../components/DeviceWorkbenchTab.svelte').then((module) => ({ default: module.default })),
    routes: () => import('../components/RoutesTab.svelte').then((module) => ({ default: module.default })),
    snapshots: () => import('../components/SnapshotsTab.svelte').then((module) => ({ default: module.default })),
    preview: () => import('../components/InteractionPreviewTab.svelte').then((module) => ({ default: module.default })),
    access: () => import('../components/AccessibilityTab.svelte').then((module) => ({ default: module.default })),
    console: async () => {
      const [debugModule, consoleModule] = await Promise.all([
        import('../components/DebugPanel.svelte'),
        import('../components/ConsolePanel.svelte'),
      ]);
      return {
        debug: debugModule.default,
        console: consoleModule.default,
      };
    },
  };
  const lazyTabCache = new Map();
  const lazyTabPromises = new Map();

  function sanitizeStoredDisplayTab(value) {
    const normalized = String(value ?? DEFAULT_DISPLAY_TAB);
    if (!DISPLAY_TAB_IDS.has(normalized)) return DEFAULT_DISPLAY_TAB;
    // Preview is intentionally not restored on startup because it mounts
    // a live interactive surface and should only run on demand.
    if (normalized === 'preview') return DEFAULT_DISPLAY_TAB;
    // Mask edits a Component Designer layer, and the designer is never open at startup.
    if (normalized === 'mask' || normalized === 'render' || normalized === 'scene3d') return DEFAULT_DISPLAY_TAB;
    return normalized;
  }

  let activeTab = $state(sanitizeStoredDisplayTab(readStoredJson(DISPLAY_TAB_STORAGE_KEY, DEFAULT_DISPLAY_TAB)));

  // --- A second tool beside the first (DisplayBesidePane) --------------------------------------
  // Two tools in use together without switching tabs: the Text dock beside Effects, the MIDI monitor
  // beside Ports. Only tools that stand on their own may go beside: Colors, Gradient, Notepad and
  // Viewer share this dock's one colour pick, and Preview mounts a live surface. A tool is never in
  // both panes; choosing the one beside in the rail swaps the two.
  const BESIDE_TAB_IDS = new Set(['effects', 'type', 'assets', 'screen', 'api', 'library', 'animation', 'designer', 'layers', 'align', 'device', 'midi', 'ports', 'routes', 'snapshots', 'access', 'console']);
  const BESIDE_TAB_STORAGE_KEY = 'ce.displayPanel.besideTab';
  const BESIDE_WIDTH_STORAGE_KEY = 'ce.displayPanel.besideWidth';
  const BESIDE_MIN_WIDTH = 240;
  const sanitizeBesideTab = (value, primary) => (BESIDE_TAB_IDS.has(String(value)) && value !== primary ? String(value) : '');
  let besideTab = $state(sanitizeBesideTab(readStoredJson(BESIDE_TAB_STORAGE_KEY, ''), untrack(() => activeTab)));
  let besideWidth = $state(readStoredNumber(BESIDE_WIDTH_STORAGE_KEY, 420));
  let lastBesideTab = untrack(() => besideTab) || 'type';
  let contentWidth = $state(0);
  $effect(() => { writeStoredJson(BESIDE_TAB_STORAGE_KEY, besideTab); });
  $effect(() => { writeStoredJson(BESIDE_WIDTH_STORAGE_KEY, besideWidth); });
  let besideMax = $derived(Math.max(BESIDE_MIN_WIDTH, contentWidth - BESIDE_MIN_WIDTH));
  let besideShownWidth = $derived(Math.max(BESIDE_MIN_WIDTH, Math.min(besideMax, besideWidth)));
  let besideResizeScrub = $derived({
    axis: 'x', tracking: 'relative', sensitivity: 1, deadZone: 0, invertX: true,
    min: BESIDE_MIN_WIDTH, max: besideMax, value: besideShownWidth, manageCursor: false, keyStep: 16,
    onChange: (value) => { besideWidth = Math.round(value); },
  });

  function openBeside(tabId) {
    if (!BESIDE_TAB_IDS.has(tabId)) return;
    if (tabId === activeTab) {
      // The tool moves beside; the main pane goes back to the one that was beside before, or Colors.
      const back = besideTab && besideTab !== tabId ? besideTab : 'colors';
      besideTab = tabId;
      handleTabClick(back);
    } else {
      besideTab = tabId;
    }
    lastBesideTab = tabId;
  }

  function closeBeside() {
    if (besideTab) lastBesideTab = besideTab;
    besideTab = '';
  }

  function toggleBeside() {
    if (besideTab) { closeBeside(); return; }
    const pick = [lastBesideTab, 'type', 'effects', 'midi'].find((id) => BESIDE_TAB_IDS.has(id) && id !== activeTab);
    openBeside(pick);
  }

  function handleRailClick(event, tabId) {
    // Alt+click opens a tool beside, as Alt+click opens a file to the side in a code editor.
    if (event.altKey && BESIDE_TAB_IDS.has(tabId)) { openBeside(tabId); return; }
    handleTabClick(tabId);
  }

  function handleRailContextMenu(event, tabId) {
    if (!BESIDE_TAB_IDS.has(tabId)) return;
    event.preventDefault();
    openBeside(tabId);
  }

  let besideChoices = $derived(tabs.filter((tab) => BESIDE_TAB_IDS.has(tab.id) && tab.id !== activeTab));
  let activeTabComponent = $state(null);
  let activeTabComponentId = $state(null);
  let activeTabError = $state('');
  let activeTabErrorId = $state(null);
  let lazyTabRetryKey = $state(0);
  $effect(() => {
    writeStoredJson(
      DISPLAY_TAB_STORAGE_KEY,
      activeTab === 'preview' ? DEFAULT_DISPLAY_TAB : activeTab
    );
  });

  function getLazyTabComponent(tabId) {
    return lazyTabCache.get(tabId) ?? null;
  }

  function ensureLazyTabComponent(tabId) {
    if (!LAZY_TAB_LOADERS[tabId]) {
      return Promise.resolve(null);
    }

    if (lazyTabCache.has(tabId)) {
      return Promise.resolve(lazyTabCache.get(tabId));
    }

    if (!lazyTabPromises.has(tabId)) {
      lazyTabPromises.set(
        tabId,
        LAZY_TAB_LOADERS[tabId]()
          .then((componentSet) => {
            lazyTabCache.set(tabId, componentSet);
            return componentSet;
          })
          .finally(() => {
            lazyTabPromises.delete(tabId);
          })
      );
    }

    return lazyTabPromises.get(tabId);
  }

  $effect(() => {
    let cancelled = false;
    void lazyTabRetryKey;

    if (!LAZY_TAB_LOADERS[activeTab]) {
      activeTabComponent = null;
      activeTabComponentId = null;
      activeTabError = '';
      activeTabErrorId = null;
      return () => {
        cancelled = true;
      };
    }

    const existing = getLazyTabComponent(activeTab);
    if (existing) {
      activeTabComponent = existing;
      activeTabComponentId = activeTab;
      activeTabError = '';
      activeTabErrorId = null;
      return () => {
        cancelled = true;
      };
    }

    activeTabComponent = null;
    activeTabComponentId = null;
    activeTabError = '';
    activeTabErrorId = null;

    const requestedTab = activeTab;
    ensureLazyTabComponent(requestedTab)
      .then((componentSet) => {
        if (cancelled) return;
        activeTabComponent = componentSet;
        activeTabComponentId = requestedTab;
      })
      .catch((error) => {
        if (cancelled) return;
        activeTabError = error?.message ?? 'load failed';
        activeTabErrorId = requestedTab;
      });

    return () => {
      cancelled = true;
    };
  });

  // --- External tab switch requests ---
  $effect(() => {
    const req = $displayTabRequest;
    if (req) {
      // Consume visibility and tab together: clearing the request here can run
      // before App's effect has observed it and leave the requested tab hidden.
      setPanelVisibility('display', true);
      const wanted = impliedDockTab({ tabRequest: req, lastTab: activeTab });
      // A tool already open beside is already showing: it stays where the user put it.
      if (wanted !== besideTab) handleTabClick(wanted);
      displayTabRequest.set(null);
    }
  });

  /**
   * The dock was opened (or re-pointed) BY an action, so it shows the tab that
   * action implies rather than whatever was last active (B9). The parent is
   * told as well: it is the one that decides the dock's height, and a switch it
   * never heard about is a switch it cannot size for.
   */
  function openTabForAction(tabId) {
    activeTab = tabId;
    onTabChange?.(tabId);
  }

  function retryActiveTab() {
    activeTabError = '';
    activeTabErrorId = null;
    lazyTabRetryKey += 1;
  }

  // --- Central color state ---
  // Panel colours are stored AARRGGBB — splitColourAlpha keeps the alpha out
  // of the RGB channels (feeding 'FF333333' to a 6-char consumer shows red).
  const initialPanelColour = splitColourAlpha($activePanel?.bgColour);
  let userPickedColor = $state(initialPanelColour.color);
  let userPickedAlpha = $state(initialPanelColour.alpha);

  // --- Color target: switch to Colors tab and set color when a swatch activates a target ---
  // Plain variable (not $state) so it doesn't become a reactive dependency of the effect.
  const colorTargetGuard = { current: null };
  // State, so the bar can show Cancel and Done once a colour has changed (colorContextActive).
  let colorTargetDirty = $state(false);
  $effect(() => {
    syncExternalTarget($colorTarget, colorTargetGuard, (t) => !!t._initialColor, (t) => {
      // A property swatch can be opened while a stop or notepad colour is
      // being picked. Finish that deferred edit before replacing its colour.
      if (editingGradientStop !== null) {
        commitStopColor();
        editingGradientStop = null;
        editingGradientStopDestination = null;
      }
      commitNotepadPick();
      // Selecting a layer in the designer arms its fill without taking the dock off its tab.
      if (!t._designerFill) handleTabClick(impliedDockTab({ colorTarget: t, lastTab: activeTab }));
      colorTargetDirty = false;
      userPickedColor = t._initialColor;
      userPickedAlpha = t._initialAlpha ?? 1;
      linkedRole = tokenNameOf(t._initialRawColor);
    });
  });

  // Set colours (piece D1): the roles of the set the edited thing is drawn with, offered where the
  // target can hold one. `linkedRole` is the role the edited colour is linked to, or ''.
  let linkedRole = $state('');
  let roleSet = $derived.by(() => {
    $activePanel; $controlSetLibrary;
    return colorTargetAcceptsRoles($colorTarget) ? colorTargetSet($colorTarget) : null;
  });
  let roleSetIsPanels = $derived.by(() => {
    const control = $colorTarget?.controlId ? flatControls($activePanel?.controls ?? []).find((entry) => entry?._children?.Core?.id === $colorTarget.controlId) : null;
    return !String(control?._children?.Core?.controlSetId ?? '').trim();
  });
  const roleColour = (set, key) => resolveColourLiteral(makeTokenReference(key), set, '00000000');
  const rgbOfRole = (set, key) => roleColour(set, key).slice(2);

  function pickRole(key) {
    if (editingGradientStop !== null || pickingNotepadColor) return;
    const literal = applyRoleToTarget(key);
    if (!literal) return;
    colorTargetDirty = true;
    linkedRole = key;
    userPickedAlpha = parseInt(literal.slice(0, 2), 16) / 255;
    userPickedColor = literal.slice(2, 8);
  }

  // In the Component Designer the panel is out of sight, so the Colors tab edits the fill of the
  // layers selected on its surface instead (stores/designerColourTarget.js). Reading $colorTarget
  // re-arms it when the dock lets go of a target.
  let designerOpen = $derived(Boolean($componentDesignerStatus?.kind));
  let designerFill = $derived(designerFillTarget($componentDesignerStatus));
  $effect(() => {
    void $colorTarget;
    followDesignerFill(designerFill, $componentDesignerStatus?.fill);
  });
  // A picture's colour (utils/pictureRecolour.js): the colour it was drawn in, which becomes the one
  // picked, beside the picker. A picture that came in without it has it measured, for showing.
  let pictureTarget = $derived($colorTarget?._picture ?? null);
  let pictureLook = $derived(pictureTarget
    ? (($componentDesignerStatus?.looks ?? []).find((look) => look.name === pictureTarget.name) ?? null)
    : null);
  let measuredDrawn = $state('');
  $effect(() => {
    const look = pictureLook;
    measuredDrawn = '';
    if (!look || look.drawn || !look.source) return undefined;
    let live = true;
    picturePixels(look.source).then((picture) => { if (live && picture) measuredDrawn = drawnColour(picture.pixels); });
    return () => { live = false; };
  });
  let drawnHex = $derived(String(pictureLook?.drawn || measuredDrawn || 'FF808080').slice(-6).toUpperCase());
  let pictureHasColour = $derived(Boolean(String(pictureLook?.colour ?? '').trim()));
  // What it is drawn in now: its colour as stored (a role as the set gives it), or as drawn.
  let nowHex = $derived(pictureHasColour
    ? String(resolveColourLiteral(pictureLook.colour, colorTargetSet($colorTarget) ?? undefined, 'FF' + drawnHex)).slice(-6).toUpperCase()
    : drawnHex);
  let pickingFromPicture = $state(false);
  $effect(() => { void pictureTarget?.name; pickingFromPicture = false; });

  // Pick from the picture: the colour clicked on the picture as drawn is the one to change.
  async function pickDrawnColour(event) {
    const look = pictureLook;
    const target = pictureTarget;
    if (!look?.source || !target) return;
    const box = event.currentTarget.getBoundingClientRect();
    const picture = await picturePixels(look.source);
    if (!picture || !box.width || !box.height) return;
    const x = Math.max(0, Math.min(picture.width - 1, Math.floor(((event.clientX - box.left) / box.width) * picture.width)));
    const y = Math.max(0, Math.min(picture.height - 1, Math.floor(((event.clientY - box.top) / box.height) * picture.height)));
    const at = (y * picture.width + x) * 4;
    if (!picture.pixels[at + 3]) return;
    updateControlProperty(target.controlId, target.drawnPath, rgbColour([picture.pixels[at], picture.pixels[at + 1], picture.pixels[at + 2]]));
    pickingFromPicture = false;
  }

  // Back to as drawn: no colour of its own, the picture as it is.
  function pictureAsDrawn() {
    const target = $colorTarget;
    if (!target?._picture) return;
    updateControlProperty(target.controlId, target.path, '');
    colorTargetDirty = true;
    linkedRole = '';
    userPickedColor = drawnHex;
    userPickedAlpha = 1;
  }

  // A light layer selected alone: no colour of its own; the dock says which layer it lights.
  let lightLook = $derived.by(() => {
    const looks = $componentDesignerStatus?.looks ?? [];
    return looks.length === 1 && looks[0].kind === 'light' ? looks[0] : null;
  });
  function editLitLayer() {
    if (lightLook?.lights) designerLayerRequest.set({ controlId: $componentDesignerStatus.controlId, name: lightLook.lights });
  }

  // Drag quantisation for the colour bands. 0 = smooth (no design tool ships
  // a snapping colour picker by default); persisted so a chosen step sticks.
  const STEP_SIZE_STORAGE_KEY = 'ce.displayPanel.stepSize';
  let stepSize = $state(readStoredNumber(STEP_SIZE_STORAGE_KEY, 0));
  $effect(() => { writeStoredJson(STEP_SIZE_STORAGE_KEY, stepSize); });

  // --- Shared swatches (used by Colors / Gradient / Notepad tabs) ---
  // Persisted: a swatch library that evaporates on reload is not a library.
  const SWATCHES_STORAGE_KEY = 'ce.displayPanel.swatches';
  function readStoredSlots(key) {
    const stored = readStoredJson(key, null);
    const slots = Array(24).fill(null);
    if (Array.isArray(stored)) {
      for (let i = 0; i < Math.min(24, stored.length); i++) slots[i] = stored[i] ?? null;
    }
    return slots;
  }
  let swatches = $state(readStoredSlots(SWATCHES_STORAGE_KEY));
  $effect(() => { writeStoredJson(SWATCHES_STORAGE_KEY, $state.snapshot(swatches)); });

  // --- Gradient presets (Gradient tab) ---
  // Owned here, not by GradientTab: the tab unmounts on every tab switch —
  // and the stop-colour flow forces a switch — which used to wipe all 24.
  const GRADIENT_PRESETS_STORAGE_KEY = 'ce.displayPanel.gradientPresets';
  let gradientPresets = $state(readStoredSlots(GRADIENT_PRESETS_STORAGE_KEY));
  $effect(() => { writeStoredJson(GRADIENT_PRESETS_STORAGE_KEY, $state.snapshot(gradientPresets)); });

  const defaultGradient = {
    type: 'linear', angle: 90, centerX: 50, centerY: 50,
    radiusX: 50, radiusY: 50, edge: 0,
    stops: [{ color: 'FF0000', position: 0 }, { color: '0000FF', position: 100 }],
  };

  // THE gradient. This is the single source of truth for the UI.
  // Synced FROM store on panel switch. Written TO store on every change.
  // Lives here rather than inside GradientTab because the Colors-tab stop
  // editing flow (liveGradient mini-preview) also reads it.
  let currentGradient = $state(deepClone(defaultGradient));
  // The gradient editor draws its proxy from the targeted control's real geometry, with the
  // manual picker as an override (B7). The mini preview shown while a stop's colour is being
  // edited has to answer from the same place, or the two previews of one gradient disagree —
  // which is the WYSIWYG complaint again, just one panel further down.
  let gradientShape = $derived(
    $gradientShapeOverride ?? proxyShapeKind(deriveProxyGeometry($gradientTarget, $activePanel))
  );

  // Bumped whenever the active panel changes — child tabs watch this as
  // their reset signal so they can re-sync from the new active panel.
  let panelResetKey = $state(0);

  // Ref to the notepad tab so the cross-tab picker can capture a serialisable
  // selection before the tab (and all of its DOM nodes) is unmounted.
  let notepadTabRef = $state(null);

  // Sync from store when active panel changes (panel switch). Any in-flight
  // editing mode belonged to the previous panel and ends here.
  let lastPanelId = $state(null);
  $effect(() => {
    const panel = $activePanel;
    const nextPanelId = panel?.id ?? null;
    if (nextPanelId === lastPanelId) return;

    lastPanelId = nextPanelId;
    editingGradientStop = null;
    editingGradientStopDestination = null;
    pickingNotepadColor = false;
    savedNotepadSelection = null;
    panelResetKey++;

    if (!panel) {
      currentGradient = deepClone(defaultGradient);
      userPickedColor = '333333';
      userPickedAlpha = 1;
      return;
    }

    currentGradient = panel.bgGradient ? deepClone(panel.bgGradient) : deepClone(defaultGradient);
    const parsed = splitColourAlpha(panel.bgColour);
    userPickedColor = parsed.color;
    userPickedAlpha = parsed.alpha;
  });

  // Undo/redo replaces the active panel without changing its id. Keep the
  // panel-background editors in step with those document changes. Compare the
  // actual background fields so unrelated component edits do not reset a
  // chooser or gradient that the user is currently working in.
  let observedPanelId = null;
  let observedBgColour;
  let observedBgGradient;
  $effect(() => {
    const panel = $activePanel;
    const panelId = panel?.id ?? null;
    const bgColour = panel?.bgColour;
    const bgGradient = panel?.bgGradient;
    const panelChanged = panelId !== observedPanelId;
    const colourChanged = bgColour !== observedBgColour;
    const gradientChanged = bgGradient !== observedBgGradient;
    observedPanelId = panelId;
    observedBgColour = bgColour;
    observedBgGradient = bgGradient;

    if (!panel || panelChanged) return; // panel switching is handled above
    untrack(() => {
      if (colourChanged && !$colorTarget && editingGradientStop === null && !pickingNotepadColor) {
        const parsed = splitColourAlpha(bgColour);
        userPickedColor = parsed.color;
        userPickedAlpha = parsed.alpha;
      }
      if (gradientChanged && !$gradientTarget && editingGradientStop === null) {
        currentGradient = bgGradient ? deepClone(bgGradient) : deepClone(defaultGradient);
      }
    });
  });

  // --- Gradient target: sync from external control gradient ---
  const gradTargetGuard = { current: null };
  let gradientTargetDirty = false;
  $effect(() => {
    syncExternalTarget($gradientTarget, gradTargetGuard, (t) => !!t._initialGradient, (t) => {
      handleTabClick(impliedDockTab({ gradientTarget: t, lastTab: activeTab }));
      gradientTargetDirty = false;
      currentGradient = deepClone(t._initialGradient);
    });
  });

  // --- Editor target: bring the right tab up when something arms it from outside ---
  // Unlike colour and gradient there is no value to copy in: these tabs read the control itself, so
  // this only has to notice a NEW target and open its tab. The id guard is what keeps it from
  // re-opening on every unrelated re-run, since an editor target is long-lived by design (see
  // stores/editorTarget.js). The kind decides the tab, so adding a tab needs no change here.
  let lastEditorTargetId = null;
  $effect(() => {
    const t = $editorTarget;
    const id = t ? `${t.kind}:${t.controlId}:${t.domain ?? ''}` : null;
    if (id && id !== lastEditorTargetId) {
      lastEditorTargetId = id;
      handleTabClick(impliedDockTab({ editorTarget: t, lastTab: activeTab }));
    }
    if (!t) lastEditorTargetId = null;
  });

  // Stop color editing mode
  let editingGradientStop = $state(null);
  let editingGradientStopDestination = null;

  function gradientDestinationIdentity() {
    return $gradientTarget ?? ($activePanel ? `panel:${$activePanel.id}` : null);
  }

  // A target can be replaced while the Colors tab is showing the old stop.
  // Close that deferred edit immediately so it cannot later be committed into
  // the replacement target.
  $effect(() => {
    const destination = gradientDestinationIdentity();
    if (editingGradientStop !== null && editingGradientStopDestination !== destination) {
      editingGradientStop = null;
      editingGradientStopDestination = null;
    }
  });

  // Notepad color picking mode (cross-tab flow: pick color on Colors tab,
  // then apply as text foreColor in the notepad editor).
  let pickingNotepadColor = $state(false);
  let savedNotepadSelection = $state(null);

  // Live gradient for the mini-preview during stop color editing
  let liveGradient = $derived((() => {
    if (editingGradientStop === null) return currentGradient;
    const newStops = currentGradient.stops.map((s, i) =>
      i === editingGradientStop ? { ...s, color: userPickedColor } : s
    );
    return { ...currentGradient, stops: newStops };
  })());

  // --- Document + recent colours (Colors tab chip rows) ---
  // "Panel" = the colours this panel already uses, harvested live;
  // "Recent" = the user's settled picks, persisted. One drag = one recent
  // entry (debounced), not sixty.
  let documentColours = $state([]);
  let documentColourTimer = null;
  let scannedColourPanelId = null;
  let recentColourTimer = null;

  // A transform drag replaces the active panel on every pointer move. Colour
  // harvesting walks every control, so doing that synchronously for unrelated
  // x/y changes made the Colors tab add a full document traversal per frame.
  // Scan immediately when opening a panel, then coalesce later mutations.
  // In Preview the panel's scripts write to it, a meter's value four times a second, and each
  // write walked the whole document again (a quarter of the script time under Storm, 2026-12-03):
  // there it waits for a second's quiet.
  $effect(() => {
    const panel = $activePanel;
    if (activeTab !== 'colors' || !panel) {
      documentColours = [];
      scannedColourPanelId = null;
      return;
    }
    const scan = () => {
      documentColourTimer = null;
      documentColours = collectDocumentColours(panel);
      scannedColourPanelId = panel.id;
    };
    if (scannedColourPanelId !== panel.id) scan();
    else documentColourTimer = setTimeout(scan, $previewModeEnabled ? 1000 : 80);
    return () => {
      if (documentColourTimer) clearTimeout(documentColourTimer);
      documentColourTimer = null;
    };
  });

  onDestroy(() => {
    if (recentColourTimer) clearTimeout(recentColourTimer);
    if (documentColourTimer) clearTimeout(documentColourTimer);
  });

  function noteRecentColour(rgb) {
    if (recentColourTimer) clearTimeout(recentColourTimer);
    recentColourTimer = setTimeout(() => {
      recentColourTimer = null;
      recordRecentColour(rgb);
    }, 600);
  }

  function applyChipColour(rgb) {
    handleColorChange(alphaToHex(userPickedAlpha) + rgb);
  }

  // --- Color change handler ---
  // Routes a new color to the right destination based on current editing
  // mode. Gradient-stop and notepad-pick modes defer the write (their
  // "back" buttons commit); target and default modes write immediately.
  function handleColorChange(hex) {
    if (hex.length >= 8) {
      userPickedAlpha = parseInt(hex.slice(0, 2), 16) / 255;
      userPickedColor = hex.slice(2, 8);
    } else {
      userPickedAlpha = 1;
      userPickedColor = hex.slice(0, 6);
    }
    noteRecentColour(userPickedColor);
    // A colour picked is a literal: the link to a set colour, if there was one, is broken.
    linkedRole = '';

    // Deferred modes — preview only, commit happens on "back to X"
    if (editingGradientStop !== null || pickingNotepadColor) return;

    // External color target (swatch binding) — route to target
    if ($colorTarget) {
      colorTargetDirty = true;
      applyColorToTarget(hex);
      return;
    }

    // In the designer with no layer selected there is nothing to colour: the panel behind it is
    // not what the author is looking at.
    if (designerOpen) return;

    // Default — write to panel bgColour. Full AARRGGBB, matching how the
    // panel stores it — the old 6-char write silently dropped the alpha and
    // left the stored format flip-flopping between the two write paths.
    const panel = $activePanel;
    if (panel) updatePanel(panel.id, { bgColour: alphaToHex(userPickedAlpha) + userPickedColor, modified: true });
  }

  // --- Viewer eyedropper: save picked color to first empty swatch ---
  // Called from ViewerTab's eyedropper. Returns a status message for the
  // child to display, since the swatch array lives here.
  // Into the active palette, not only the working copy. The swatch grid loads the palette over
  // `swatches` each time it appears, and it is not on screen while the Viewer is in front, so a pick
  // kept only in `swatches` said "saved to swatch 1" and was gone by the time Colors was opened.
  function handleViewerColorPicked(hex) {
    const { colors, index } = placeInFirstEmpty(getActivePalette()?.colors ?? swatches, hex);
    if (index === -1) return `#${hex}: no empty swatch. In Colors, right-click one and choose Clear.`;
    saveActiveColors(colors);
    for (let i = 0; i < PALETTE_SIZE; i++) swatches[i] = colors[i];
    return `#${hex} saved to swatch ${index + 1}`;
  }

  // --- Gradient change handler ---
  function handleGradientChange(newGradient) {
    currentGradient = newGradient;
    // Route to gradient target if active (e.g. border gradient)
    if ($gradientTarget && applyGradientToTarget(newGradient)) {
      gradientTargetDirty = true;
      return;
    }
    // Default: write to panel bgGradient — not from the designer, where the panel is out of sight.
    const panel = $activePanel;
    if (panel && !designerOpen) {
      updatePanel(panel.id, { bgGradient: newGradient, modified: true });
    }
  }

  // --- Edit stop color: switch to Colors tab with split view ---
  function handleEditStopColor(stopIndex) {
    if (currentGradient.stops[stopIndex]) {
      editingGradientStop = stopIndex;
      editingGradientStopDestination = gradientDestinationIdentity();
      userPickedColor = currentGradient.stops[stopIndex].color;
      userPickedAlpha = 1;
      openTabForAction('colors');
    }
  }

  // --- Commit edited stop color into currentGradient ---
  function commitStopColor() {
    if (editingGradientStop === null) return;
    if (editingGradientStopDestination !== gradientDestinationIdentity()) return;
    if (currentGradient.stops[editingGradientStop]?.color === userPickedColor) return;
    const newStops = currentGradient.stops.map((s, i) =>
      i === editingGradientStop ? { ...s, color: userPickedColor } : s
    );
    currentGradient = { ...currentGradient, stops: newStops };
    // Route to gradient target if active
    if ($gradientTarget && applyGradientToTarget(currentGradient)) {
      gradientTargetDirty = true;
      return;
    }
    // Default: persist to panel store (not from the designer, as above)
    const panel = $activePanel;
    if (panel && !designerOpen) {
      updatePanel(panel.id, { bgGradient: currentGradient, modified: true });
    }
  }

  // --- Back from gradient stop editing ---
  function handleBackToGradient() {
    commitStopColor();
    resetUserColor();
    editingGradientStop = null;
    editingGradientStopDestination = null;
    activeTab = 'gradient';
    if (onTabChange) onTabChange('gradient');
  }

  // --- Pick color from Colors section for notepad text ---
  function handlePickNotepadColor() {
    const panel = $activePanel;
    const snapshot = notepadTabRef?.captureTextSelection?.();
    if (!panel || !snapshot) return;
    savedNotepadSelection = { panelId: panel.id, ...snapshot };
    pickingNotepadColor = true;
    activeTab = 'colors';
    if (onTabChange) onTabChange('colors');
  }

  /**
   * Apply the colour the user picked to the notepad selection they left behind, and leave the
   * picking mode. Tab-agnostic on purpose: it is called both by the explicit "Back to Notepad"
   * button and by the two abandonment paths (tab-away, dock close).
   *
   * Abandonment used to be split down the middle — a half-finished GRADIENT STOP edit committed
   * on the way out while a half-finished NOTEPAD pick was thrown away, which is the same gesture
   * with two opposite answers depending on which mode you happened to be in. Both commit now.
   * Discarding is what Cancel and Escape are for.
   */
  function commitNotepadPick() {
    if (!pickingNotepadColor) return;
    const pickedColor = userPickedColor;
    const snapshot = savedNotepadSelection;
    savedNotepadSelection = null;
    pickingNotepadColor = false;
    resetUserColor();

    const panel = $activePanel;
    if (!snapshot || !panel || panel.id !== snapshot.panelId) return;
    const sourceNotes = panel.notepad?.notes;
    const sourceNote = sourceNotes?.[snapshot.noteIndex];
    if (!sourceNote) return;

    // Work against a detached, sanitised editor. The original Range belonged
    // to the NotepadTab DOM, which no longer exists while Colors is visible.
    const snapshotScratch = document.createElement('div');
    snapshotScratch.innerHTML = sanitizeNotepadHtml(snapshot.html, document);
    const scratch = document.createElement('div');
    scratch.innerHTML = sanitizeNotepadHtml(sourceNote.content, document);
    // Selection offsets are safe to replay over newer markup only while the
    // underlying text is unchanged. This preserves formatting updates made by
    // another writer while the Colors tab is open and refuses to colour the
    // wrong characters after a textual edit.
    if (scratch.textContent !== snapshotScratch.textContent) return;
    if (!applyTextColourAtOffsets(scratch, snapshot.selection, pickedColor, document)) return;

    const notes = deepClone(sourceNotes);
    notes[snapshot.noteIndex].content = sanitizeNotepadHtml(scratch.innerHTML, document);
    updatePanel(panel.id, {
      notepad: { ...deepClone(panel.notepad), notes },
      modified: true,
    });
  }

  // --- Back from color picking to notepad ---
  function handleBackToNotepad() {
    activeTab = 'notepad';
    onTabChange?.('notepad');
    // After the tab is visible — NotepadTab handles the focus, selection restore and the
    // styling call internally, and needs to be on screen to do it.
    commitNotepadPick();
  }

  // --- Tab change: commit/discard any in-flight editing mode ---
  // Each "mode" (editing a gradient stop, picking notepad color, an active
  // color/gradient target) is active only while its home tab is visible.
  // Leaving that tab must either commit or clear the mode and restore the
  // chooser/gradient to the panel defaults.
  function resetUserColor() {
    const p = $activePanel;
    if (p) {
      const parsed = splitColourAlpha(p.bgColour);
      userPickedColor = parsed.color;
      userPickedAlpha = parsed.alpha;
    }
  }

  function resetGradientFromPanel() {
    const p = $activePanel;
    if (p) {
      currentGradient = p.bgGradient
        ? deepClone(p.bgGradient)
        : deepClone(defaultGradient);
    }
  }

  // Targets can now be cleared from outside (selection change, panel switch —
  // see colorTarget.js/gradientTarget.js). When that happens the chooser must
  // fall back to panel defaults instead of keeping the orphaned colour.
  let hadColorTarget = false;
  $effect(() => {
    const t = $colorTarget;
    if (!t && hadColorTarget) resetUserColor();
    hadColorTarget = !!t;
  });
  let hadGradientTarget = false;
  $effect(() => {
    const t = $gradientTarget;
    if (!t && hadGradientTarget) {
      gradientTargetDirty = false;
      resetGradientFromPanel();
    }
    hadGradientTarget = !!t;
  });

  // Closing the dock ends every in-flight editing mode. The dock stays
  // mounted while hidden (App keeps it alive with display:none), so without
  // this a target armed before closing kept writing after reopening.
  let wasVisible = true;
  $effect(() => {
    const v = visible;
    if (wasVisible && !v) {
      if (editingGradientStop !== null) {
        commitStopColor();
        editingGradientStop = null;
        editingGradientStopDestination = null;
      }
      commitNotepadPick();
      if ($colorTarget) clearColorTarget();
      if ($gradientTarget) clearGradientTarget();
      resetUserColor();
      resetGradientFromPanel();
    }
    wasVisible = v;
  });

  // --- Context header: what is this dock editing right now? ---
  const PANEL_PROP_LABELS = {
    bgColour: 'Panel background',
    gridColour: 'Panel grid colour',
  };

  function friendlyPath(path) {
    return String(path ?? '')
      .replace(/\.(colour|color)$/i, '')
      .split('.')
      .map((seg) => seg.replace(/([a-z0-9])([A-Z])/g, '$1 $2'))
      .join(' › ');
  }

  function controlLabel(controlId) {
    const control = flatControls($activePanel?.controls ?? [])
      .find((c) => c._children?.Core?.id === controlId);
    return control?._children?.Core?.name ?? 'control';
  }

  function describeTarget(target) {
    if (!target) return null;
    if (target.label) return target.label;
    if (target.type === 'control') return `${controlLabel(target.controlId)} — ${friendlyPath(target.path)}`;
    if (target.type === 'panel') return PANEL_PROP_LABELS[target.prop] ?? friendlyPath(target.prop);
    return 'selection';
  }

  let colorContextLabel = $derived.by(() => {
    if (editingGradientStop !== null) return `Gradient stop ${editingGradientStop + 1}`;
    if (pickingNotepadColor) return 'Notepad text colour';
    return describeTarget($colorTarget) ?? (designerOpen ? (lightLook ? `${lightLook.name} › light, no colour of its own` : 'No layer selected') : 'Panel background');
  });
  // In the designer with nothing selected the picker colours nothing (applyColor returns), so the tab
  // says how to give it something instead of drawing a full picker that does nothing.
  let colorsIdle = $derived(designerOpen && !$colorTarget && editingGradientStop === null && !pickingNotepadColor);

  // A layer selected in the designer only names what the picker will edit: selecting is not an edit,
  // so its Cancel and Done appear once a colour has changed. They were there from the moment the
  // designer opened, which (with a layer selected on open) read as an edit nobody had started.
  let colorContextActive = $derived(editingGradientStop !== null || pickingNotepadColor
    || (!!$colorTarget && (!$colorTarget._designerFill || colorTargetDirty)));

  let gradientContextLabel = $derived(describeTarget($gradientTarget)
    ?? (designerOpen ? 'No layer gradient open: use a layer\'s Gradient button' : 'Panel background gradient'));
  let gradientContextActive = $derived(!!$gradientTarget);

  function handleColorDone() {
    if (editingGradientStop !== null) { handleBackToGradient(); return; }
    if (pickingNotepadColor) { handleBackToNotepad(); return; }
    if ($colorTarget) {
      clearColorTarget();
      resetUserColor();
    }
  }

  /**
   * Cancel — the exit that was missing (S3).
   *
   * "Done" was the only way out of a colour edit, and it does not undo
   * anything: a targeted colour is written live on every band drag, so by the
   * time you decide you preferred the old one it has been on the control for
   * thirty repaints. Clearing the target, which is all Done does, leaves every
   * one of those writes standing.
   *
   * The value to restore is the raw value captured when the target was ARMED —
   * `_initialRawColor`, put there by activateColorTarget — not
   * whatever the property held a moment ago, which is the colour this session
   * put there. The deferred modes (a gradient stop, a notepad pick) commit only
   * on their way back, so cancelling them is simply refusing to commit.
   */
  function handleColorCancel() {
    if (editingGradientStop !== null) {
      editingGradientStop = null;
      editingGradientStopDestination = null;
      resetUserColor();
      activeTab = 'gradient';
      onTabChange?.('gradient');
      return;
    }
    if (pickingNotepadColor) {
      savedNotepadSelection = null;
      pickingNotepadColor = false;
      resetUserColor();
      activeTab = 'notepad';
      onTabChange?.('notepad');
      return;
    }
    const target = $colorTarget;
    if (target) {
      // Opening and immediately cancelling is a true no-op. This matters for
      // state editing and token-backed colours: an unconditional restore used
      // to create a Hover patch and replace `{surface}` with its resolved hex.
      const restoreValue = colorTargetRestoreValue(target, colorTargetDirty);
      // A callback target that keeps what it began from is asked to put that back itself: the
      // script editor's Values sidebar restores the original characters of a script, which a
      // colour re-formed from them ("SteelBlue" as "#4682B4") is not.
      if (target.type === 'callback' && typeof target.cancel === 'function') target.cancel();
      else if (restoreColorTargetSelection(target, colorTargetDirty)) { /* each control got its own back */ }
      else if (restoreValue != null) applyColorToTarget(restoreValue);
      colorTargetDirty = false;
      clearColorTarget();
      resetUserColor();
    }
  }

  function handleGradientDone() {
    if ($gradientTarget) {
      clearGradientTarget();
      resetGradientFromPanel();
    }
  }

  /** Same bargain as handleColorCancel, for the gradient half. */
  function handleGradientCancel() {
    const target = $gradientTarget;
    if (!target) return;
    if (target.type === 'callback' && typeof target.cancel === 'function') target.cancel();
    else if (gradientTargetDirty && target._initialGradient) {
      currentGradient = deepClone(target._initialGradient);
      applyGradientToTarget(currentGradient);
    }
    gradientTargetDirty = false;
    clearGradientTarget();
    resetGradientFromPanel();
  }

  function handleTabClick(tabId) {
    if (tabId !== 'colors') {
      if (editingGradientStop !== null) {
        commitStopColor();
        editingGradientStop = null;
        editingGradientStopDestination = null;
        resetUserColor();
      }
      // Leaving colors without going back still commits, exactly as an in-flight stop edit does.
      commitNotepadPick();
      if ($colorTarget) {
        clearColorTarget();
        resetUserColor();
      }
    }
    if (tabId !== 'gradient' && $gradientTarget) {
      clearGradientTarget();
      resetGradientFromPanel();
    }
    // The tool beside, chosen for the main pane: the two swap, when the one leaving may go beside.
    if (tabId === besideTab) besideTab = BESIDE_TAB_IDS.has(activeTab) && activeTab !== tabId ? activeTab : '';
    activeTab = tabId;
    if (onTabChange) onTabChange(tabId);
  }

  function handleStudioTabKeydown(event, tabId) {
    const index = railTabs.findIndex((tab) => tab.id === tabId);
    if (index < 0) return;
    let nextIndex = null;
    if (event.key === 'ArrowLeft') nextIndex = (index - 1 + railTabs.length) % railTabs.length;
    if (event.key === 'ArrowRight') nextIndex = (index + 1) % railTabs.length;
    if (event.key === 'Home') nextIndex = 0;
    if (event.key === 'End') nextIndex = railTabs.length - 1;
    if (nextIndex === null) return;
    event.preventDefault();
    handleTabClick(railTabs[nextIndex].id);
    event.currentTarget.parentElement?.querySelectorAll?.('[role="tab"]')?.[nextIndex]?.focus?.();
  }

  // --- Swatch handlers (shared) ---
  function handleSwatchClick(index) {
    if (swatches[index]) {
      handleColorChange('FF' + swatches[index]);
    } else {
      swatches[index] = userPickedColor;
    }
  }

  function handleSwatchDblClick(index) {
    swatches[index] = null;
  }

  function handleSwatchRightClick(index, e) {
    e.preventDefault();
    swatches[index] = userPickedColor;
  }

  const tabs = [
    { id: 'colors',   label: 'Colors',   icon: Palette },
    { id: 'gradient', label: 'Gradient', icon: SwatchBook },
    { id: 'effects',  label: 'Effects',  icon: Sparkles },
    // Only while the Component Designer is open: it edits the mask of the layer selected there.
    { id: 'mask',     label: 'Mask',     icon: Contrast, designerOnly: true },
    // Only while the Component Designer is open: the rendered look of the layer selected there.
    { id: 'render',   label: 'Render',   icon: Cylinder, designerOnly: true },
    // Only while the Component Designer is open: the 3D part selected there (docs/design/import-formats.md, 3).
    { id: 'scene3d',  label: '3D',       icon: Box, designerOnly: true },
    { id: 'type',     label: 'Text',     icon: TypeIcon },
    { id: 'assets',   label: 'Assets',   icon: Boxes },
    { id: 'screen',   label: 'Screen',   icon: MonitorIcon },
    { id: 'api',      label: 'API',      icon: Braces },
    { id: 'library',  label: 'Library',  icon: LibraryBig },
    { id: 'animation', label: 'Animation', icon: Spline },
    { id: 'designer', label: 'Designer', icon: PencilRuler },
    { id: 'notepad',  label: 'Notepad',  icon: StickyNote },
    { id: 'viewer',   label: 'Viewer',   icon: Image },
    { id: 'layers',   label: 'Layers',   icon: LayersIcon },
    { id: 'align',    label: 'Align',    icon: AlignCenter },
    { id: 'device',   label: 'Device',   icon: Cable },
    { id: 'midi',     label: 'MIDI',     icon: Activity },
    { id: 'ports',    label: 'Ports',    icon: PlugZap },
    { id: 'routes',   label: 'Routes',   icon: Share2 },
    { id: 'snapshots', label: 'Snapshots', icon: Camera },
    { id: 'preview',  label: 'Preview',  icon: Play },
    // Can the panel be read: the names screen readers will use, and text contrast (components/AccessibilityTab.svelte).
    { id: 'access',   label: 'Access',   icon: AccessibilityIcon },
    { id: 'console',  label: 'Console',  icon: Terminal },
  ];
  // The rail shows a designer-only tab while the designer is open; leaving the designer on one
  // goes back to Colors rather than to a tab the rail no longer shows.
  let railTabs = $derived(tabs.filter((tab) => !tab.designerOnly || designerOpen));
  $effect(() => {
    if (!designerOpen && tabs.find((tab) => tab.id === activeTab)?.designerOnly) untrack(() => handleTabClick(DEFAULT_DISPLAY_TAB));
  });
</script>

<div class="display-panel" data-tour-zone="dock">
  <div class="studio-rail" role="tablist" aria-label="Display studios">
    {#each railTabs as tab (tab.id)}
      <button
        class="studio-tab"
        data-tour="dock-tab-{tab.id}"
        class:active={activeTab === tab.id}
        class:beside={besideTab === tab.id}
        role="tab"
        aria-selected={activeTab === tab.id}
        tabindex={activeTab === tab.id ? 0 : -1}
        aria-label={tab.label}
        title={BESIDE_TAB_IDS.has(tab.id) ? `${tab.label}${besideTab === tab.id ? ' (open beside)' : ''} — Alt+click or right-click to open beside` : tab.label}
        onclick={(event) => handleRailClick(event, tab.id)}
        oncontextmenu={(event) => handleRailContextMenu(event, tab.id)}
        onkeydown={(event) => handleStudioTabKeydown(event, tab.id)}
      >
        <tab.icon size={15} strokeWidth={1.6} />
        <span>{tab.label}</span>
      </button>
    {/each}
    <button
      type="button"
      class="studio-tab split-toggle"
      data-tour="dock-split"
      class:active={!!besideTab}
      aria-pressed={!!besideTab}
      aria-label="Split: a second tool beside this one"
      title={besideTab ? 'Close the pane beside' : 'Split: a second tool beside this one (or Alt+click a tab)'}
      onclick={toggleBeside}
    >
      <Columns2 size={15} strokeWidth={1.6} />
    </button>
  </div>

  <div class="studio-body" bind:clientWidth={contentWidth}>
  <div class="studio-content">
    {#if activeTab === 'colors'}
      <div class="tab-pane">
        <div class="context-bar" class:active={colorContextActive}>
          <span class="context-label">Editing: <strong>{colorContextLabel}</strong></span>
          {#if linkedRole && roleSet}
            <span class="context-link" data-testid="colour-role-link" title={`Linked to ${roleSet.name}'s ${roleLabel(linkedRole)}: it follows the set`}>🔗 {roleLabel(linkedRole)}</span>
          {/if}
          {#if colorContextActive}
            <button class="context-cancel" title="Discard this edit and put the original colour back" onclick={handleColorCancel}>Cancel</button>
            <button class="context-done" onclick={handleColorDone}>Done</button>
          {/if}
        </div>
        {#if colorsIdle && lightLook}
          <div class="colors-idle light-note" data-testid="light-layer-note">
            <p><strong>{lightLook.name}</strong> is light: what the lights do to the layers under it. It has no colour of its own to change.</p>
            {#if lightLook.lights}
              <button type="button" class="pc-btn go" onclick={editLitLayer}>Edit {lightLook.lights}'s colour</button>
            {/if}
          </div>
        {:else if colorsIdle}
          <p class="colors-idle">Select a layer on the canvas and its fill opens here. A stroke or text colour opens from its swatch in the bar above the canvas.</p>
        {:else}
        {#if pictureTarget && editingGradientStop === null && !pickingNotepadColor}
          <div class="picture-colour" data-testid="picture-colour">
            <span class="pc-pair" title="The colour the picture was drawn in">
              <span class="pc-label">Drawn</span><span class="pc-swatch" style="background:#{drawnHex}"></span><span class="pc-hex">#{drawnHex}</span>
            </span>
            <span class="pc-arrow" aria-hidden="true">→</span>
            <span class="pc-pair" title="The colour it is drawn in now">
              <span class="pc-label">Now</span><span class="pc-swatch" style="background:#{nowHex}"></span><span class="pc-hex">#{nowHex}</span>
            </span>
            <button type="button" class="pc-btn" class:on={pickingFromPicture} aria-pressed={pickingFromPicture}
              disabled={!pictureLook?.source} onclick={() => { pickingFromPicture = !pickingFromPicture; }}
              title="Choose which colour of the picture is the one to change">Pick from the picture</button>
            <button type="button" class="pc-btn right" disabled={!pictureHasColour} onclick={pictureAsDrawn}
              title="No colour of its own: the picture as it was drawn">Back to as drawn</button>
            {#if pickingFromPicture && pictureLook?.source}
              <div class="pc-pick">
                <button type="button" class="pc-picture" onclick={pickDrawnColour} aria-label="The picture as drawn: click the colour to change">
                  <img src={pictureLook.source} alt="" draggable="false" />
                </button>
                <span>Click the colour in the picture that is to change. The rest changes with it, in proportion.</span>
              </div>
            {:else}
              <p class="pc-note">The drawn colour becomes the new one; lighter and darker pixels keep their proportion to it. Its shading and highlights stay as they are.</p>
            {/if}
          </div>
        {/if}
        <div class="colors-layout">
          <div class="colors-preview" class:split={editingGradientStop !== null || pickingNotepadColor}>
            <ColorChooser
              color={userPickedColor}
              alpha={userPickedAlpha}
              {stepSize}
              onchange={handleColorChange}
            />
          </div>
          {#if editingGradientStop !== null && currentGradient}
            <div class="gradient-mini">
              <GradientMiniPreview
                gradient={liveGradient}
                shape={gradientShape}
                onBack={handleBackToGradient}
              />
            </div>
          {/if}
          {#if pickingNotepadColor}
            <div class="notepad-color-mini">
              <div class="notepad-color-preview" style="background: #{userPickedColor}"></div>
              <div class="notepad-color-hex">#{userPickedColor}</div>
              <button class="notepad-color-back" onclick={handleBackToNotepad}>
                Back to Notepad
              </button>
            </div>
          {/if}
          <div class="colors-sidebar">
            <div class="sidebar-settings">
              <ColorSettings
                color={userPickedColor}
                alpha={userPickedAlpha}
                bind:stepSize={stepSize}
                onApplyColor={handleColorChange}
              />
            </div>
            {#if roleSet}
              <div class="set-colours" data-testid="set-colours">
                <div class="set-colours-head">Set colours <em>· {roleSet.name}{roleSetIsPanels ? ", the panel's set" : ''}</em></div>
                {#each ROLE_GROUPS as group (group.id)}
                  <div class="role-row">
                    <span class="role-row-label">{group.label}</span>
                    <div class="role-chips">
                      {#each group.roles as [key, label] (key)}
                        <button class="role-chip" class:on={linkedRole === key} style="background:#{rgbOfRole(roleSet, key)}"
                          title="{label} · #{rgbOfRole(roleSet, key)}" aria-label="Link to {label}" data-role={key}
                          onclick={() => pickRole(key)}></button>
                      {/each}
                    </div>
                  </div>
                {/each}
                <p class="set-colours-hint">Click a role to link the colour to it. A colour picked here, or a chip below, unlinks it.</p>
              </div>
            {/if}
            {#if documentColours.length || $recentColours.length}
              <div class="colour-rows">
                {#if documentColours.length}
                  <div class="colour-row">
                    <span class="colour-row-label" title="Colours this panel already uses">Panel</span>
                    {#each documentColours as rgb (rgb)}
                      <button class="colour-chip" style="background:#{rgb}" title="#{rgb}" aria-label="Use #{rgb}" onclick={() => applyChipColour(rgb)}></button>
                    {/each}
                  </div>
                {/if}
                {#if $recentColours.length}
                  <div class="colour-row">
                    <span class="colour-row-label" title="Recently picked colours">Recent</span>
                    {#each $recentColours as rgb (rgb)}
                      <button class="colour-chip" style="background:#{rgb}" title="#{rgb}" aria-label="Use #{rgb}" onclick={() => applyChipColour(rgb)}></button>
                    {/each}
                  </div>
                {/if}
              </div>
            {/if}
            <SwatchGrid
              {swatches}
              onclick={handleSwatchClick}
              ondblclick={handleSwatchDblClick}
              oncontextmenu={handleSwatchRightClick}
            />
          </div>
        </div>
        {/if}
      </div>
    {:else if activeTab === 'gradient'}
      <div class="tab-pane">
        <div class="context-bar" class:active={gradientContextActive}>
          <span class="context-label">Editing: <strong>{gradientContextLabel}</strong></span>
          {#if gradientContextActive}
            <button class="context-cancel" title="Discard this edit and put the original gradient back" onclick={handleGradientCancel}>Cancel</button>
            <button class="context-done" onclick={handleGradientDone}>Done</button>
          {/if}
        </div>
        <div class="context-content">
          <GradientTab
            gradient={currentGradient}
            shape={gradientShape}
            {swatches}
            {gradientPresets}
            onchange={handleGradientChange}
            oneditstopcolor={handleEditStopColor}
            onswatchdblclick={handleSwatchDblClick}
            onswatchrightclick={handleSwatchRightClick}
          />
        </div>
      </div>
    {:else if activeTab === 'effects' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const EffectsTab = activeTabComponent.default}
      <div class="tab-pane">
        <EffectsTab />
      </div>
    {:else if activeTab === 'mask' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const MaskTab = activeTabComponent.default}
      <div class="tab-pane">
        <MaskTab />
      </div>
    {:else if activeTab === 'render' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const RenderTab = activeTabComponent.default}
      <div class="tab-pane">
        <RenderTab />
      </div>
    {:else if activeTab === 'scene3d' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const Scene3dTab = activeTabComponent.default}
      <div class="tab-pane">
        <Scene3dTab />
      </div>
    {:else if activeTab === 'type' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const TextDock = activeTabComponent.default}
      <div class="tab-pane">
        <TextDock />
      </div>
    {:else if activeTab === 'assets' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const AssetsTab = activeTabComponent.default}
      <div class="tab-pane">
        <AssetsTab />
      </div>
    {:else if activeTab === 'screen' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const ScreenTab = activeTabComponent.default}
      <div class="tab-pane">
        <ScreenTab />
      </div>
    {:else if activeTab === 'api' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const ApiTab = activeTabComponent.default}
      <div class="tab-pane">
        <ApiTab />
      </div>
    {:else if activeTab === 'library' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const LibraryTab = activeTabComponent.default}
      <div class="tab-pane">
        <LibraryTab />
      </div>
    {:else if activeTab === 'animation' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const AnimationTab = activeTabComponent.default}
      <div class="tab-pane">
        <AnimationTab />
      </div>
    {:else if activeTab === 'designer' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const DesignerTab = activeTabComponent.default}
      <div class="tab-pane">
        <DesignerTab />
      </div>
    {:else if activeTab === 'notepad' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const NotepadTab = activeTabComponent.default}
      <div class="tab-pane">
        <NotepadTab
          {swatches}
          resetKey={panelResetKey}
          bind:this={notepadTabRef}
          onswatchstore={(i, color) => swatches[i] = color}
          onswatchdblclick={handleSwatchDblClick}
          onswatchrightclick={handleSwatchRightClick}
          onpickcolor={handlePickNotepadColor}
        />
      </div>
    {:else if activeTab === 'viewer' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const ViewerTab = activeTabComponent.default}
      <div class="tab-pane">
        <ViewerTab resetKey={panelResetKey} oncolorpicked={handleViewerColorPicked} />
      </div>
    {:else if activeTab === 'layers' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const LayersPanel = activeTabComponent.default}
      <div class="tab-pane">
        <LayersPanel />
      </div>
    {:else if activeTab === 'align' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const AlignmentPanel = activeTabComponent.default}
      <div class="tab-pane">
        <AlignmentPanel />
      </div>
    {:else if activeTab === 'device' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const ParameterBrowserTab = activeTabComponent.default}
      <div class="tab-pane">
        <ParameterBrowserTab onopentab={handleTabClick} />
      </div>
    {:else if activeTab === 'midi' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const MidiMonitorTab = activeTabComponent.default}
      <div class="tab-pane">
        <MidiMonitorTab />
      </div>
    {:else if activeTab === 'preview' && activeTabComponentId === activeTab && activeTabComponent?.default}
      {@const PreviewTabComponent = activeTabComponent.default}
      <div class="tab-pane">
        <PreviewTabComponent />
      </div>
    {:else if activeTab === 'console' && activeTabComponentId === activeTab && activeTabComponent?.debug && activeTabComponent?.console}
      {@const DebugPanel = activeTabComponent.debug}
      {@const ConsolePanel = activeTabComponent.console}
      <div class="tab-pane">
        <div class="console-split">
          <div class="debug-side">
            <DebugPanel />
          </div>
          <div class="console-divider"></div>
          <div class="console-side">
            <ConsolePanel />
          </div>
        </div>
      </div>
    {:else if activeTabComponentId === activeTab && activeTabComponent?.default}
      <!-- Tools requiring props keep an explicit branch above this default renderer. -->
      {@const ToolTab = activeTabComponent.default}
      <div class="tab-pane">
        <ToolTab />
      </div>
    {:else if activeTabErrorId === activeTab && activeTabError}
      <div class="tab-pane">
        <div class="placeholder load-error">
          <span>Failed To Load: {activeTabError}</span>
          <button type="button" onclick={retryActiveTab}>Retry</button>
        </div>
      </div>
    {:else}
      <div class="tab-pane">
        <div class="placeholder">Loading {tabs.find((tab) => tab.id === activeTab)?.label ?? 'tab'}…</div>
      </div>
    {/if}
  </div>
  {#if besideTab}
    <!-- A focusable separator with a value is a widget (ARIA window splitter); the linter reads it as static. -->
    <!-- svelte-ignore a11y_no_noninteractive_tabindex -->
    <div class="beside-resize" role="separator" aria-orientation="vertical" aria-label="Resize the pane beside" tabindex="0"
      aria-valuenow={besideShownWidth} aria-valuemin={BESIDE_MIN_WIDTH} aria-valuemax={besideMax}
      use:dragScrub={besideResizeScrub}></div>
    <div class="beside-area" style="flex: 0 0 {besideShownWidth}px;">
      <DisplayBesidePane
        tabId={besideTab}
        choices={besideChoices}
        load={ensureLazyTabComponent}
        onchange={openBeside}
        onclose={closeBeside}
        onopentab={handleTabClick}
      />
    </div>
  {/if}
  </div>
</div>

<style>
  .picture-colour {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 6px 10px;
    padding: 8px 10px;
    border-bottom: 1px solid #2A2A2A;
    background: #12161A;
    font-size: 10.5px;
  }
  .pc-pair { display: inline-flex; align-items: center; gap: 6px; }
  .pc-label { font: 600 8.5px/1 var(--font-mono, ui-monospace, monospace); letter-spacing: 0.13em; text-transform: uppercase; color: #616C75; }
  .pc-swatch { width: 28px; height: 18px; border-radius: 3px; border: 1px solid #0008; }
  .pc-hex { font: 500 10px/1 var(--font-mono, ui-monospace, monospace); color: #B9C8D4; }
  .pc-arrow { color: #616C75; }
  .pc-btn {
    border: 1px solid #333; border-radius: 3px; background: #1A1A1A; color: #B9C8D4;
    font: 600 10.5px/1 inherit; padding: 5px 8px; cursor: pointer;
  }
  .pc-btn:hover:not(:disabled) { border-color: #4A5560; color: #E8EEF5; }
  .pc-btn:disabled { opacity: 0.45; cursor: default; }
  .pc-btn:focus-visible { outline: 2px solid #14B8A6; outline-offset: 1px; }
  .pc-btn.on, .pc-btn.go { border-color: #0E7C70; background: #0B2320; color: #8FEDE3; }
  .pc-btn.right { margin-left: auto; }
  .pc-note { flex-basis: 100%; margin: 0; color: #8A949C; font-size: 10.5px; line-height: 1.45; }
  .pc-pick { flex-basis: 100%; display: flex; align-items: center; gap: 10px; color: #8A949C; font-size: 10.5px; line-height: 1.45; }
  .pc-picture {
    flex: 0 0 auto; width: 120px; height: 120px; padding: 4px; border: 1px solid #333; border-radius: 4px; cursor: crosshair;
    background: repeating-conic-gradient(#2A2E33 0% 25%, #1E2226 0% 50%) 0 0 / 12px 12px;
  }
  .pc-picture img { display: block; width: 100%; height: 100%; object-fit: contain; image-rendering: pixelated; pointer-events: none; }
  .light-note p { margin: 0 0 10px; }
  .light-note strong { color: #E8EEF5; }

  .colors-idle {
    margin: 0;
    padding: 14px 16px;
    max-width: 46ch;
    color: #8FA3AF;
    font-size: 12px;
    line-height: 1.5;
  }

  .display-panel {
    display: flex;
    flex-direction: column;
    height: 100%;
    background: #1E1E1E;
  }

  /* Horizontal tab strip along the top (was a vertical rail on the left). */
  .studio-rail {
    display: flex;
    flex-direction: row;
    align-items: stretch;
    gap: 3px;
    width: 100%;
    padding: 4px 5px;
    background: #1A1A1A;
    flex-shrink: 0;
    border-bottom: 1px solid #333;
    box-sizing: border-box;
    overflow-x: auto;
    overflow-y: hidden;
  }

  .studio-tab {
    min-width: 40px;
    height: 32px;
    display: flex;
    flex-direction: row;
    align-items: center;
    justify-content: center;
    gap: 4px;
    background: transparent;
    border: 1px solid transparent;
    border-radius: 4px;
    color: #888;
    font-size: 11px;
    line-height: 1;
    padding: 0 10px;
    cursor: pointer;
    font-family: inherit;
    transition: all 0.1s;
    white-space: nowrap;
    flex-shrink: 0;
  }

  .studio-tab span {
    max-width: 72px;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .studio-tab:hover {
    color: #CCC;
    background: #262626;
    border-color: #333;
  }

  .studio-tab.active {
    color: #DDD;
    background: #094771;
    border-color: #5B9BD5;
  }

  .studio-body {
    flex: 1;
    min-width: 0;
    min-height: 0;
    display: flex;
    flex-direction: row;
  }

  .studio-content {
    flex: 1;
    min-width: 0;
    min-height: 0;
    display: flex;
    flex-direction: column;
  }

  .beside-resize {
    flex: 0 0 5px;
    cursor: col-resize;
    background: #2A2A2A;
  }

  .beside-resize:hover,
  .beside-resize:focus-visible {
    background: #5B9BD5;
  }

  .beside-area {
    min-width: 0;
    min-height: 0;
    border-left: 1px solid #333;
  }

  .studio-tab.beside {
    color: #CFE3F5;
    border-color: #3D6A91;
    border-style: dashed;
  }

  .studio-tab.split-toggle {
    margin-left: auto;
    flex-shrink: 0;
  }

  .tab-pane {
    width: 100%;
    height: 100%;
    overflow: hidden;
    display: flex;
    flex-direction: column;
  }

  /* Slim "what am I editing" strip above the Colors / Gradient editors. */
  .context-bar {
    flex-shrink: 0;
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    height: 22px;
    padding: 0 8px;
    background: #1A1A1A;
    border-bottom: 1px solid #2A2A2A;
    font-size: 10px;
    color: #777;
  }

  .context-bar.active {
    background: #102436;
    border-bottom-color: #274a68;
    color: #9EC1DF;
  }

  .context-label strong {
    font-weight: 600;
    color: inherit;
  }

  .context-done {
    background: #094771;
    border: 1px solid #5B9BD5;
    color: #EEE;
    font-size: 10px;
    line-height: 1;
    padding: 2px 10px;
    border-radius: 3px;
    cursor: pointer;
    font-family: inherit;
  }

  .context-done:hover {
    background: #5B9BD5;
    color: #FFF;
  }

  /* Quieter than Done on purpose: reverting is the rarer choice, and the two
     sit a few pixels apart at the end of a colour drag. */
  .context-cancel {
    background: #2A2A2A;
    border: 1px solid #444;
    color: #BBB;
    font-size: 10px;
    line-height: 1;
    padding: 2px 10px;
    border-radius: 3px;
    cursor: pointer;
    font-family: inherit;
    margin-right: 4px;
  }

  .context-cancel:hover {
    background: #3A3A3A;
    border-color: #666;
    color: #EEE;
  }

  .context-content {
    flex: 1;
    min-height: 0;
  }

  /* Colors layout */
  .colors-layout {
    display: flex;
    flex: 1;
    min-height: 0;
  }

  .colors-preview {
    width: 75%;
    flex-shrink: 0;
    border-right: 1px solid #333;
    transition: width 0.15s;
  }

  .colors-preview.split {
    width: 50%;
  }

  .gradient-mini {
    width: 25%;
    flex-shrink: 0;
    border-right: 1px solid #333;
  }

  .colors-sidebar {
    flex: 1;
    overflow: hidden;
    display: flex;
    flex-direction: column;
  }

  /* Notepad color picker mini-panel (shown in Colors tab) */
  .notepad-color-mini {
    width: 25%;
    flex-shrink: 0;
    border-right: 1px solid #333;
    display: flex;
    flex-direction: column;
    align-items: center;
    justify-content: center;
    gap: 8px;
    padding: 8px;
    background: #1E1E1E;
  }

  .notepad-color-preview {
    width: 48px;
    height: 48px;
    border-radius: 4px;
    border: 1px solid #555;
  }

  .notepad-color-hex {
    font-size: 10px;
    color: #888;
    font-family: monospace;
  }

  .notepad-color-back {
    background: #252525;
    border: 1px solid #5B9BD5;
    color: #DDD;
    font-size: 10px;
    padding: 4px 10px;
    border-radius: 3px;
    cursor: pointer;
    font-family: inherit;
    white-space: nowrap;
  }
  .notepad-color-back:hover {
    background: #094771;
    color: #FFF;
  }

  /* Shared */
  .sidebar-settings {
    flex: 3;
    overflow: auto;
  }

  /* Set colours: the roles of the edited thing's set (piece D1). */
  .set-colours { display: flex; flex-direction: column; gap: 3px; padding: 2px 0 4px; container-type: inline-size; align-self: stretch; width: 100%; box-sizing: border-box; text-align: left; }
  /* Narrow (the designer's dock): each group's name above its chips, rather than chips wrapping
     beside a name squeezed to two lines. */
  @container (max-width: 300px) {
    .set-colours .role-row { flex-direction: column; align-items: flex-start; gap: 1px; }
    .set-colours .role-row-label { width: auto; }
  }
  .set-colours-head { font-size: 10px; color: #5B9BD5; text-transform: uppercase; letter-spacing: .06em; }
  .set-colours-head em { color: #888; font-style: normal; text-transform: none; letter-spacing: 0; }
  .role-row { display: flex; align-items: center; gap: 6px; }
  .role-row-label { flex: none; width: 92px; color: #9a9a9a; font-size: 10.5px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .role-chips { display: flex; flex-wrap: wrap; justify-content: flex-start; gap: 2px; }
  .role-chip { width: 13px; height: 13px; padding: 0; border: 1px solid #555; border-radius: 3px; cursor: pointer; }
  .role-chip:hover { border-color: #ddd; }
  .role-chip.on { outline: 2px solid #2A8FD6; outline-offset: 1px; }
  .set-colours-hint { margin: 2px 0 0; color: #8a8a8a; font-size: 10.5px; }
  .context-link { padding: 1px 6px; border: 1px solid #3A6A8E; border-radius: 3px; color: #BFE0FA; background: #12324A; font-size: 11px; white-space: nowrap; }

  /* Document ("Panel") + Recent colour chip rows */
  .colour-rows {
    flex-shrink: 0;
    padding: 4px 8px 2px;
    border-top: 1px solid #2A2A2A;
    display: flex;
    flex-direction: column;
    gap: 3px;
  }

  .colour-row {
    display: flex;
    align-items: center;
    gap: 4px;
    flex-wrap: wrap;
  }

  .colour-row-label {
    width: 38px;
    flex-shrink: 0;
    color: #777;
    font-size: 9px;
    font-weight: 700;
    text-transform: uppercase;
    letter-spacing: 0.4px;
  }

  .colour-chip {
    width: 16px;
    height: 16px;
    border-radius: 3px;
    border: 1px solid rgba(255, 255, 255, 0.18);
    cursor: pointer;
    padding: 0;
  }

  .colour-chip:hover {
    border-color: #5B9BD5;
  }

  .placeholder {
    display: flex;
    align-items: center;
    justify-content: center;
    height: 100%;
    color: #444;
    font-size: 12px;
  }

  .placeholder.load-error {
    flex-direction: column;
    gap: 8px;
    color: #B77;
  }

  .placeholder.load-error button {
    padding: 3px 10px;
    border: 1px solid #555;
    border-radius: 3px;
    background: #292929;
    color: #DDD;
    cursor: pointer;
  }

  .console-split {
    display: flex;
    height: 100%;
    min-height: 0;
  }

  .debug-side {
    width: 36%;
    min-width: 240px;
    max-width: 520px;
    flex-shrink: 0;
  }

  .console-divider {
    width: 1px;
    background: #333;
    flex-shrink: 0;
  }

  .console-side {
    flex: 1;
    min-width: 0;
  }
</style>
