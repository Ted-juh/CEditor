# Forger source index

[Short plan and decisions](FORGER.md) · main at `60d5fdf` · paths under `CE/web/src/CE_Application`.

## Where the editor connects

- **Choose the document.** `editor/EditorCanvas.svelte` imports panels and controls at 13–14, the surface at 58 and workspace/status at 67,73. At 285–301 it picks the component tab’s control or the panel selection. Open/create at 852–859, status and preview requests at 968–992, back at 1003, surface at 1008. Keep this choice in CONspire.
- **Own one control.** `stores/componentWorkspace.js` defines documents, active ID and derived control at 11–24, creates or opens at 64–104, switches/closes at 107–125, marks saved at 130 and clones on mutation at 138–156. Reuse the document operations. Keep the tab list in the editor. `stores/panels.js` imports these at 54–59, derives tabs at 529–530,574–579, switches at 1066–1069 and closes at 1136–1140.
- **Route edits.** `stores/controls.js` imports the registry at 3 and workspace at 30. It re-exports section access at 44, derives standalone/selected controls at 69–101, routes writes at 766–767,794–810,844–846,868–875,933–944. Extract the single-document operations, including pinning and view-only logic. Keep selection and multi-copy replacement in CONspire.
- **Undo.** `stores/history.js` imports workspace at 8–11, chooses context at 223–228, reads snapshots at 316–317,493, restores at 567, groups gestures at 714,739 and subscribes at 1131,1144–1154,1163,1172. The editor already owns history here. Do not add a second subscriber. Compare [#101’s host](https://github.com/Ted-juh/CEditor/blob/8eae3e1cbb7e3d34bae8c62fb65fc81dbcd2073e/CE/web/src/CE_Application/editor/EditorCanvas.svelte#L74).
- **Local view state.** `stores/componentWorkspace.js` 31–45 handles zoom events from `../App.svelte` 75,190 and `layout/StatusBar.svelte` 23,50,67,162–163. The surface disposes the subscription at 2084. `stores/componentDesignerStatus.js` 29–48 owns status, layer and preview requests. Scope them to the document. Keep preset and set persistence separate (`stores/animationPresetLibrary.js` 198, `stores/controlSetLibraryStore.js` 38).
- **Avoid pulling in the editor.** The surface mounts rulers at 3729,3738, interactive previews at 3799,4122, part renderers at 3820,3830 and DisplayPanel at 4279. DisplayPanel loads Animation and the separate specialist Designer dock at 101–102. `components/InteractiveTestSurface.svelte` 4 imports CanvasControl. `components/animation/SettingsPreview.svelte` 14 imports PanelPreviewSurface. Use the single-control renderer and a local preview session. Panel scripts, transport, MIDI and scene-wide actions stay outside.
- **File boundaries.** `stores/componentExport.js` 54–100 and `componentImport.js` 15–57 use the component package. `controls.js` 485–498 instantiates it. `controlSetLibrary.js` 151–162 includes named packages. `pictureExport.js` 288 takes a control directly, unlike the selection command at 354.

## How to read the tables

Source scan of direct store imports in the named views, their statically imported Svelte children and selected supporting modules. This is a reference list, not a runtime trace. Conditional renderers appear even when hidden. It stops at the editor boundary and does not follow every dynamic dock, script or device service. Paths link to the first import. The number after a store is the import line in the linked file.

`$` = Svelte subscription/read, `sub` = explicit subscription, `write` = set/update, `call` = function invocation, `method` = other method, `ref` = other name match such as a callback or derived input. Name matches can include local names. Each line appears once per binding.

## Surface, animation and export

### [sections/CustomDesignSurfaceEditor.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/sections/CustomDesignSurfaceEditor.svelte#L3)

| Store and import line | Binding | Use lines |
|---|---|---|
| componentWorkspace:3 | `onSurfaceZoomRequest` | call 2084 |
| controls:19 | `applyControlPatch` | call 661, 667, 725, 795, 857, 871, 905, 1031, 1044, 1356, 1396, 1415, 1438, 1453, 1491, 1540, 1699, 1850, 2241, 2272, 2304, 2317, 2337, 2358, 2380, 2396, 2411, 2421, 2444, 2461, 2476, 2491, 2511, 2527, 2575, 2617, 2642, 2657, 2691, 2726, 2739, 3120, 3123, 3159, 3166, 3309, 3383, 3394, 3479, 3850, 4227 |
| controls:19 | `getSection` | call 178, 179, 180, 182, 183, 184, 185, 186, 191, 195, 196, 197, 443, 1137, 1140, 1141, 1144 |
| controls:19 | `removeControlNode` | call 1204, 2249, 2408, 2419, 2438, 2441, 2759, 2760, 3392 |
| controls:19 | `updateControlProperty` | call 887, 1158, 1171, 1194, 1970, 2126, 2149, 2154, 2172, 2190, 2195, 2533, 2539, 2557, 2562, 2705, 2711, 2717, 2787, 2793, 3096, 3099 |
| colorTarget:20 | `activateColorTarget` | call 1934, 1975, 1981 |
| displayTab:21 | `displayTabRequest` | write 1948 |
| gradientTarget:22 | `openFillGradientEditor` | call 1991 |
| scriptWorkspace:26 | `getOrCreateScriptDocForPanel` | call 2036 |
| panels:27 | `setActiveEditorTab` | call 2037 |
| interactionPreview:58 | `createInteractionPreviewSession` | call 938, 944, 3801, 4124, 4132 |
| componentDesignerStatus:59 | `componentDesignerPreviewRequest` | $ 657 |
| componentDesignerStatus:59 | `componentDesignerStatus` | write 631 |
| componentDesignerStatus:59 | `designerLayerRequest` | $ 1940 · write 1942 |
| componentDesignerStatus:59 | `resetComponentDesignerStatus` | call 703 |
| designerColourTarget:60 | `designerFillTarget` | call 1932 |
| designerColourTarget:60 | `designerLayerLook` | call 332, 650, 1931 |
| scene3dActions:83 | `placeScene3dPart` | call 1426 |
| scene3dActions:83 | `followScene3dBoxes` | call 1952 |

### [sections/CustomComponentTab.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/sections/CustomComponentTab.svelte#L15)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:15 | `activePanel` | $ 52 |
| controls:16 | `applyControlPatch` | call 101, 112, 118, 124, 241 |
| controls:16 | `getSection` | call 37 |
| controls:16 | `replaceControlsById` | call 80, 91 |
| controls:16 | `updateControlProperty` | call 128 |
| customComponentLibrary:17 | `customComponentLibrary` | $ 41, 55 · method 99 |
| componentExport:18 | `openComponentExport` | call 179 |
| propertiesTab:19 | `propertiesTabRequest` | write 166 |

### [components/AnimationTab.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/AnimationTab.svelte#L73)

| Store and import line | Binding | Use lines |
|---|---|---|
| loopBudgetStore:73 | `panelLoopSummary` | $ 1049, 1051, 1054, 1055 |
| loopBudgetStore:73 | `panelLoopLines` | $ 1054 |
| loopBudgetStore:73 | `showNextLoop` | ref 1053 |
| debugDock:78 | `setDebugDock` | call 361 |
| displayTab:79 | `displayTabRequest` | write 362 |
| animationActivity:80 | `animationActivity` | $ 1094 |
| animationClipboard:81 | `animationClipboard` | $ 793, 1126, 1128 |
| animationClipboard:81 | `copyAnimationToClipboard` | call 788 |
| controlSets:93 | `activeControlSet` | $ 270 |
| controlSets:93 | `controlSetSources` | $ 270 |
| panels:95 | `activePanel` | $ 164, 854, 1040, 1041 |
| panels:95 | `selectedComponentIds` | $ 338, 343, 805, 874, 1009, 1010, 1035, 1044 |
| panels:95 | `openAnimationDesigner` | call 1041 |
| controls:97 | `updateControlProperty` | call 349, 355, 372, 761, 973, 1104 |
| controls:97 | `removeControlNode` | call 749 |
| controls:97 | `getSection` | call 174, 176 |
| controls:97 | `applyControlPatch` | call 741, 798, 818, 871, 899, 922 |
| history:99 | `beginHistoryTransaction` | call 532, 594, 760, 797, 810, 870, 898, 914 |
| history:99 | `commitHistoryTransaction` | call 534, 596, 762, 799, 821, 872, 900, 926 |
| editorTarget:101 | `editorTarget` | $ 163 |
| editorTarget:101 | `activateEditorTarget` | call 344 |
| editorTarget:101 | `armEditorTargetIfIdle` | call 339 |
| editorTarget:101 | `clearEditorTarget` | ref 1046 |
| editorTarget:101 | `targetOfKind` | call 163 |
| editorTarget:101 | `takeEditorTargetFocus` | call 391 |

### [components/DesignerTab.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/DesignerTab.svelte#L31)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:31 | `activePanel` | $ 52 |
| panels:31 | `selectedComponentIds` | $ 81, 87, 92, 108, 109, 148, 160 |
| controls:32 | `getSection` | call 64 |
| interactionPreview:34 | `previewModeEnabled` | $ 153 |
| editorTarget:35 | `editorTarget` | $ 51 |
| editorTarget:35 | `activateEditorTarget` | call 88 |
| editorTarget:35 | `armEditorTargetIfIdle` | call 82 |
| editorTarget:35 | `clearEditorTarget` | ref 162 |
| editorTarget:35 | `targetOfKind` | call 51 |

### [layout/ComponentExportDialog.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/layout/ComponentExportDialog.svelte#L8)

| Store and import line | Binding | Use lines |
|---|---|---|
| controls:8 | `selectedControl` | $ 14 |
| controls:8 | `applyControlPatch` | call 57 |
| customComponentLibrary:9 | `customComponentLibrary` | $ 35, 40, 44 |
| componentExport:10 | `closeComponentExport` | call 68, 72, 79 · ref 84, 170 |
| componentExport:10 | `componentExportOpen` | $ 30, 49, 77 |
| componentExport:10 | `exportComponent` | call 63 |

## Child views and renderers

### [components/GradientEditor.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/GradientEditor.svelte#L29)

| Store and import line | Binding | Use lines |
|---|---|---|
| gradientProxyShape:29 | `gradientShapeOverride` | $ 51, 52 |
| gradientTarget:30 | `gradientTarget` | $ 50, 89 |
| panels:31 | `activePanel` | $ 50, 89 |

### [components/GradientSettings.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/GradientSettings.svelte#L20)

| Store and import line | Binding | Use lines |
|---|---|---|
| gradientProxyShape:20 | `gradientShapeOverride` | $ 42, 43 |
| gradientProxyShape:20 | `setGradientShapeOverride` | call 46 |
| gradientProxyShape:20 | `clearGradientShapeOverride` | call 51 |
| gradientTarget:21 | `gradientTarget` | $ 41, 109, 128, 173 |
| panels:22 | `activePanel` | $ 41, 109, 129 |

### [components/InteractiveTestSurface.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/InteractiveTestSurface.svelte#L5)

| Store and import line | Binding | Use lines |
|---|---|---|
| deviceProfiles:5 | `commitDeviceParameter` | call 235 |
| deviceConstants:18 | `DEFAULT_DEVICE_ROLE` | ref 237 |

### [components/SwatchGrid.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/SwatchGrid.svelte#L29)

| Store and import line | Binding | Use lines |
|---|---|---|
| palettes:29 | `paletteLibrary` | ref 30 · $ 52, 55, 99, 228, 241, 242 |
| palettes:29 | `selectPalette` | call 70 |
| palettes:29 | `newPalette` | call 93, 123 |
| palettes:29 | `renameActivePalette` | call 82 |
| palettes:29 | `removePalette` | call 101 |
| palettes:29 | `saveActiveColors` | call 66 |

### [components/animation/AnimationStage.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/animation/AnimationStage.svelte#L19)

| Store and import line | Binding | Use lines |
|---|---|---|
| interactionPreview:19 | `createInteractionPreviewSession` | call 45 |
| animationActivity:20 | `requestAnimationPlay` | call 70 |

### [components/animation/BuiltinPresetList.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/animation/BuiltinPresetList.svelte#L15)

| Store and import line | Binding | Use lines |
|---|---|---|
| animationPresetLibrary:15 | `COMPONENT_PRESETS` | ref 56 |
| animationPresetLibrary:15 | `panelAnimationPresets` | $ 38 |
| animationPresetLibrary:15 | `presetComponentOf` | call 53 |
| animationPresetLibrary:15 | `updatePanelPreset` | call 127 |
| controlSets:19 | `activeControlSet` | $ 82 |
| controlSets:19 | `controlSetSources` | $ 82 |

### [components/animation/MotionBlock.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/animation/MotionBlock.svelte#L17)

| Store and import line | Binding | Use lines |
|---|---|---|
| controlSets:17 | `activeControlSet` | $ 34 |
| controlSets:17 | `controlSetSources` | $ 34 |
| controls:19 | `updateControlProperty` | call 56 |
| panels:20 | `selectComponent` | call 39 |
| propertiesTab:21 | `requestPropertiesTab` | call 40 |

### [components/animation/PresetLibrary.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/animation/PresetLibrary.svelte#L19)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:19 | `activePanel` | $ 44 |
| animationPresetLibrary:20 | `animationPresetLibrary` | $ 45, 181, 184 |
| animationPresetLibrary:20 | `panelAnimationPresets` | $ 56, 205, 206 |
| animationPresetLibrary:20 | `presetsToAdopt` | $ 174, 176 |
| animationPresetLibrary:20 | `adoptPanelPresets` | call 88 |
| animationPresetLibrary:20 | `applyAnimationPreset` | call 62 |
| animationPresetLibrary:20 | `importPresetText` | call 83 |
| animationPresetLibrary:20 | `removeFromLibrary` | call 197 |
| animationPresetLibrary:20 | `removeFromPanel` | call 93 |
| animationPresetLibrary:20 | `saveAnimationPreset` | call 117 |
| animationPresetLibrary:20 | `updatePanelPreset` | call 193 |
| typedDocuments:27 | `openTypedDocument` | call 81 |
| typedDocuments:27 | `saveTypedDocumentAs` | call 75 |

### [components/animation/PresetLinkCard.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/animation/PresetLinkCard.svelte#L8)

| Store and import line | Binding | Use lines |
|---|---|---|
| animationPresetLibrary:8 | `animationPresetLibrary` | $ 18 |
| animationPresetLibrary:8 | `panelAnimationPresets` | $ 17 |
| animationPresetLibrary:8 | `applyToPreset` | call 33 |
| animationPresetLibrary:8 | `clearAnimationOverrides` | call 52 |
| animationPresetLibrary:8 | `detachAnimation` | call 53, 78 |
| animationPresetLibrary:8 | `revertAnimationOverride` | call 68 |
| animationPresetLibrary:8 | `updatePanelPreset` | call 38 |

### [components/animation/SettingsLinkCard.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/animation/SettingsLinkCard.svelte#L9)

| Store and import line | Binding | Use lines |
|---|---|---|
| animationPresetLibrary:9 | `animationPresetLibrary` | $ 21, 68 |
| animationPresetLibrary:9 | `panelAnimationPresets` | $ 21 |
| animationPresetLibrary:9 | `applySettingsToPreset` | call 28 |
| animationPresetLibrary:9 | `clearSettingsOverrides` | call 54 |
| animationPresetLibrary:9 | `detachSettings` | call 56 |
| animationPresetLibrary:9 | `presetTitle` | call 24 |
| animationPresetLibrary:9 | `removePresetSettings` | call 33 |
| animationPresetLibrary:9 | `revertSettingOverride` | call 79 |
| animationPresetLibrary:9 | `settingsFollowedBy` | call 22 |
| animationPresetLibrary:9 | `updatePanelPreset` | call 38 |
| animationPresetLibrary:9 | `updateSettingsFollower` | call 63 |

### [components/animation/SettingsPreview.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/animation/SettingsPreview.svelte#L15)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:15 | `panels` | ref 24 |
| controlTreeUtils:17 | `setNestedValue` | call 40 |

### [components/designer/EnvelopeDesigner.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/designer/EnvelopeDesigner.svelte#L14)

| Store and import line | Binding | Use lines |
|---|---|---|
| controls:14 | `updateControlProperty` | call 47, 95, 96, 97, 98, 104 |

### [components/designer/SequencerDesigner.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/designer/SequencerDesigner.svelte#L15)

| Store and import line | Binding | Use lines |
|---|---|---|
| controls:15 | `updateControlProperty` | call 55 |

### [components/designer/TuringDesigner.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/components/designer/TuringDesigner.svelte#L13)

| Store and import line | Binding | Use lines |
|---|---|---|
| controls:13 | `updateControlProperty` | call 47, 69, 70 |

### [editor/ButtonDeviceParts.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/ButtonDeviceParts.svelte#L24)

| Store and import line | Binding | Use lines |
|---|---|---|
| controlSets:24 | `activeControlSet` | $ 197 |

### [editor/CanvasControl.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/CanvasControl.svelte#L8)

| Store and import line | Binding | Use lines |
|---|---|---|
| containerDrag:8 | `containerDropTargetId` | write 912, 1627, 1637 · $ 1125 |
| panels:88 | `activePanel` | $ 689 · ref 1453 |
| panels:88 | `selectedComponentIds` | $ 710, 717, 941, 1106, 4995 · ref 1181, 1520, 1612, 1642 · write 1723 |
| panels:88 | `selectComponent` | call 1261, 1298, 1309, 1312, 1393 |
| panels:88 | `multiDragDelta` | write 913, 1617, 1727 · $ 947, 948, 949, 950, 955 |
| panels:88 | `keyObjectId` | $ 717, 1183 |
| panels:88 | `updatePanel` | call 1489 |
| selectionScope:89 | `selectionScopeIds` | $ 996 |
| runtimePreferences:92 | `foldSceneryInEditor` | $ 1084 |
| scriptTouchedControls:93 | `scriptTouchedControlIds` | $ 1090 |
| panelLayerActions:94 | `layerTints` | $ 714, 716 |
| controls:96 | `applyControlPatchesById` | call 1714, 1849 |
| controls:96 | `duplicateControlsInPlace` | call 1649 |
| controls:96 | `getSection` | call 374, 378, 503, 552, 556, 558, 560, 564, 565, 566, 570, 572, 574, 575, 576, 577, 578, 579, 580, 607, 608, 609, 982, 1048, 1123, 1211, 1221, 1395, 3629 · ref 1167, 1190, 1710 |
| controls:96 | `updateControlProperty` | call 1223, 1437, 1439, 1922 |
| controls:96 | `reparentControls` | call 1691 |
| history:97 | `pushSnapshot` | call 1224, 1732, 1858, 1923 |
| appSettings:99 | `storedFonts` | $ 2836, 2839 |
| appSettings:99 | `storedIcons` | $ 3621 |
| appSettings:99 | `fontRuntimeStatus` | import only |
| appSettings:99 | `ensureStoredFontLoaded` | call 2848 |
| nativeFontPreviews:102 | `nativeFontPreviews` | $ 3019 |
| nativeFontPreviews:102 | `requestNativeFontPreview` | call 3025 |
| keyframeOverlays:105 | `keyframeOverlays` | $ 441 |
| editorView:107 | `showDistances` | $ 1608, 1835 |
| guides:108 | `guides` | $ 1148 · ref 1603, 1827 |
| guides:108 | `selectedGuide` | write 1289 |
| fileCache:109 | `fileCache` | $ 2811 |
| fileCache:109 | `loadFile` | call 2810 |
| panelSnapGuides:113 | `setActivePanelSnapGuides` | call 1176, 1605, 1807, 1829, 1830 |
| panelSnapGuides:113 | `clearActivePanelSnapGuides` | call 915, 1741, 1869 |
| reducedMotion:122 | `systemReducedMotion` | $ 1942, 2006, 2765, 3993, 4189, 4254, 4295, 4302, 4931, 4947, 4960, 4974 |
| animationActivity:123 | `noteAnimationsFired` | call 1946, 2194 |
| animationActivity:123 | `animationPlays` | sub 1971 |
| animationActivity:123 | `requestAnimationPlay` | call 2282 |
| transport:127 | `transport` | sub 1965 |
| interactionPreview:142 | `applyPanelDependentChoices` | call 436 |
| segmentEditScope:144 | `segmentEditScope` | $ 3632, 3633 |
| deviceParameterDrag:148 | `deviceParameterDrag` | $ 956, 957, 961 |
| deviceConstants:150 | `DEFAULT_DEVICE_ROLE` | ref 1411, 1416, 1457 |
| sceneStage:189 | `SCENE_STAGE` | ref 2017 |
| controlSets:195 | `activeControlSet` | $ 298 |
| controlSets:195 | `controlSetSources` | $ 299 |
| controlSets:195 | `CONTROL_SET_CONTEXT_KEY` | ref 295 |
| controlSets:195 | `CONTROL_SET_SOURCES_CONTEXT_KEY` | ref 296 |

### [editor/CrossfaderRenderer.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/CrossfaderRenderer.svelte#L39)

| Store and import line | Binding | Use lines |
|---|---|---|
| demoShown:39 | `setDemoShown` | call 194, 195 |

### [editor/EditorRuler.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/EditorRuler.svelte#L3)

| Store and import line | Binding | Use lines |
|---|---|---|
| guides:3 | `guides` | $ 28 |
| guides:3 | `removeGuide` | call 308 |
| guides:3 | `updateGuide` | call 290 |
| guides:3 | `draggingGuide` | $ 36, 274, 288, 312 · write 224, 232, 265, 279, 294 |
| guides:3 | `selectedGuide` | $ 333 |

### [editor/GuideLines.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/GuideLines.svelte#L3)

| Store and import line | Binding | Use lines |
|---|---|---|
| guides:3 | `guides` | $ 14, 15 |
| guides:3 | `removeGuide` | call 155 |
| guides:3 | `updateGuide` | call 142 |
| guides:3 | `selectedGuide` | write 99, 158 · $ 156, 171 |
| guides:3 | `draggingGuide` | $ 19, 20, 125, 140, 163 · write 117, 130, 145 |

### [editor/InteractivePartRenderer.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/InteractivePartRenderer.svelte#L18)

| Store and import line | Binding | Use lines |
|---|---|---|
| appSettings:18 | `storedIcons` | $ 296 |
| controlSets:23 | `activeControlSet` | $ 246, 252 |
| reducedMotion:40 | `systemReducedMotion` | $ 159 |

### [editor/LcdDisplayRenderer.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/LcdDisplayRenderer.svelte#L22)

| Store and import line | Binding | Use lines |
|---|---|---|
| lcdDesignLayout:22 | `lcdDesignLayoutIds` | $ 333 |
| hostWindow:23 | `hostWindowShown` | sub 90 |

### [editor/MenuBarRenderer.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/MenuBarRenderer.svelte#L20)

| Store and import line | Binding | Use lines |
|---|---|---|
| appSettings:20 | `storedFonts` | $ 41 |
| appSettings:20 | `storedIcons` | $ 78 |
| appSettings:20 | `ensureStoredFontLoaded` | call 43 |

### [editor/MeterDeviceParts.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/MeterDeviceParts.svelte#L31)

| Store and import line | Binding | Use lines |
|---|---|---|
| controlSets:31 | `activeControlSet` | $ 204 |

### [editor/PanelPreviewSurface.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/PanelPreviewSurface.svelte#L2)

| Store and import line | Binding | Use lines |
|---|---|---|
| scriptUi:2 | `openDialog` | call 8785 |
| scriptUi:2 | `noteMenuPointer` | call 824, 1377, 1388 |
| scriptUi:2 | `openMenu` | call 927, 1033, 1064 |
| scriptUi:2 | `answerMenu` | call 1027, 1133, 1187, 1349 |
| scriptUi:2 | `lastMenuClosed` | call 1167, 1198 |
| scriptUi:2 | `scriptMenu` | $ 1178, 1208, 1242, 1266, 1343, 1344, 1346, 1347, 1349, 1402, 1403, 11184, 11187 |
| scriptUi:2 | `menuRowStates` | $ 924, 958, 1095, 1116, 11189 |
| scriptUi:2 | `menuRowStateOf` | call 924, 958, 1095, 1116, 11189 |
| scriptUi:2 | `menuOpenRequest` | $ 1143 |
| scriptUi:8 | `menuNotify` | call 875, 883 |
| scriptUi:8 | `menuDismiss` | call 870 |
| hostWindow:14 | `hostWindowShown` | sub 3814 |
| deviceParameterValues:41 | `deviceParameterValues` | $ 1636 |
| deviceProfileStores:42 | `profileParameters` | $ 1632, 2403, 2404 |
| deviceProfileStores:42 | `deviceRoleMappings` | $ 1586, 1630, 2393 · ref 8806 |
| deviceProfileStores:42 | `profileParameterPages` | $ 2402 |
| deviceProfileStores:42 | `midiDestinations` | $ 1586 · ref 8813 |
| deviceProfileStores:42 | `midiInputs` | $ 1586 · ref 8814 |
| deviceProfileStores:42 | `deviceTransportCapabilities` | $ 1586 · ref 8810 |
| deviceSyncFeedback:43 | `deviceSyncFeedback` | $ 1585, 2281 · ref 8808 |
| deviceSyncFeedback:43 | `feedbackEndpointAvailable` | call 8813, 8814 |
| deviceSyncFeedback:43 | `noteDeviceFeedbackRead` | call 8817 |
| deviceMidiOps:52 | `startDeviceSync` | call 8816 |
| deviceProfileSession:54 | `refreshProfileParameters` | call 2413 |
| lcdDesignLayout:58 | `lcdDesignLayoutIds` | ref 2219, 7686 |
| displayLayouts:59 | `provideDisplayLayouts` | call 1749 |
| scrollPositions:60 | `provideScrollPositions` | call 758 |
| componentPhases:61 | `provideComponentPhases` | call 5164 |
| componentPhases:61 | `takePendingPhase` | call 3864, 4031, 4361, 5156 |
| controls:62 | `updateControlProperty` | call 2149, 2153, 2848, 3073, 3119, 3120, 3361, 3370, 3458, 3460, 3556, 3656, 3683, 3758, 4006, 4128, 4239, 4327, 4331, 4332, 4507, 4795, 4797, 4798, 4862, 5366, 5549, 6169, 6185, 6190, 6503, 6518, 7013, 7218, 7362, 7805 |
| deviceProfiles:63 | `commitDeviceParameter` | call 2865, 3918, 8607, 8818 |
| editorView:64 | `showGuides` | $ 11284 |
| runtimePreferences:65 | `showPreviewSelectionRing` | $ 11210 |
| interactionPreview:66 | `panelPreviewSessions` | ref 1491, 8701, 8719, 8835 · $ 2447 |
| interactionPreview:66 | `panelPreviewDebugEnabled` | $ 1474 |
| interactionPreview:66 | `previewInspectedControlId` | $ 580, 11210 |
| interactionPreview:66 | `createInteractionPreviewSession` | call 1503 |
| interactionPreview:66 | `updatePanelPreviewSession` | call 2795, 2796, 3029, 3032, 3310, 3353, 5815, 8690, 8691, 8692, 8693, 8694, 8750, 8778, 8857, 8861, 9812, 9817, 9824, 9997, 9999, 10001, 10541 |
| interactionPreview:66 | `commitPanelPreviewSelectAction` | call 8728 |
| interactionPreview:66 | `setPreviewInspectedControlId` | call 1475 |
| interactionPreview:66 | `previewSwitchOn` | call 1706 |
| keyframeOverlays:76 | `keyframeOverlays` | ref 1495 |
| scriptTouchedControls:79 | `scriptTouchedControlIds` | $ 482 |
| sceneStage:81 | `SCENE_STAGE` | ref 492, 495 |
| sceneStage:81 | `createSceneRunStore` | call 494 |
| sceneStage:81 | `registerSceneRun` | call 517 |
| reducedMotion:83 | `systemReducedMotion` | $ 497, 11323, 11327 |
| presetChoiceSync:98 | `recallRowSlot` | call 8009 |
| noteInput:232 | `midiNoteState` | $ 2950, 4885, 4893, 5115, 5775, 6390, 6401, 6565, 6568, 7096, 7099 · ref 6295, 6473 |
| noteInput:232 | `midiExpressionState` | $ 4156, 4169, 4893 |
| noteInput:232 | `midiRouteEvents` | ref 6097, 6298 · $ 6213, 6344, 7112 |
| noteInput:232 | `startNoteInputListener` | call 4877 |
| noteInput:232 | `clearNoteInput` | call 2494, 7428, 7465 |
| noteOutput:256 | `noteOutputEvents` | ref 6475 · $ 6588 |
| noteOutput:256 | `publishNoteOutput` | call 4937, 7577 |
| noteOutput:256 | `noteOutputFromBytes` | call 4936, 7576 |
| transport:282 | `transport` | sub 511 · $ 4089, 7311, 7320, 7322, 7323, 7324, 7325, 7326 · ref 4347, 4559, 5085, 5086, 5394, 5395, 6478, 6783, 6784 |
| transport:282 | `startTransport` | import only |
| transport:282 | `stopTransport` | call 2491, 7344 |
| transport:282 | `toggleTransport` | import only |
| transport:282 | `setTransportBpm` | call 6154, 7283, 7361 |
| transport:282 | `setTransportSource` | call 7282 |
| transport:282 | `setTransportClockOut` | call 7284 |
| transport:282 | `setTransportClockDevice` | call 7285 |
| transport:282 | `transportSwingNow` | call 5230, 6881 |
| transport:282 | `setTransportSwing` | call 7287 |
| transport:282 | `transportBeatsNow` | call 3887, 4060, 4416, 4588, 4714, 5240, 5469, 6644, 6920, 7321 |
| transport:282 | `isTransportRunning` | call 4425, 4591, 5250, 5476, 6652, 6927, 7296, 7343 |
| transport:282 | `transportBpmNow` | call 4066, 5251, 5477, 5970, 6548, 6637, 6928 |
| transport:282 | `setTransportSignature` | call 7290 |
| transport:282 | `transportBeatsPerBar` | call 3887, 4060, 4714, 6548, 6638, 6648 |
| transport:282 | `transportJumpSeq` | call 4422, 5248, 5474, 6645, 6921 |
| transport:282 | `setTransportLoop` | call 7292 |
| transport:282 | `startTransportWithCountIn` | call 7298, 7348 |
| transport:282 | `isCountingIn` | call 7343 |
| transport:282 | `countInBeatsLeft` | call 7325 |
| deviceProfileStores:302 | `latestMidiInputMessage` | ref 8648 · sub 8649 |
| demoShown:310 | `demoShown` | ref 1498 |
| deviceConstants:397 | `DEFAULT_DEVICE_ROLE` | ref 1628, 2392, 8609, 8627 |

### [editor/PixelDisplayRenderer.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/PixelDisplayRenderer.svelte#L12)

| Store and import line | Binding | Use lines |
|---|---|---|
| lcdDesignLayout:12 | `lcdDesignLayoutIds` | $ 171 |
| pixelElementSelection:13 | `pixelElementSelection` | $ 352 |
| pixelElementSelection:13 | `pixelSelectionKey` | call 352 |
| pixelElementSelection:13 | `pixelElementId` | call 383, 401, 454 |
| pixelElementSelection:13 | `selectPixelElement` | call 401, 454 |
| controls:14 | `updateControlProperty` | call 431, 432, 477, 478 |
| hostWindow:15 | `hostWindowShown` | sub 554 |

### [editor/RibbonRenderer.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/RibbonRenderer.svelte#L39)

| Store and import line | Binding | Use lines |
|---|---|---|
| demoShown:39 | `setDemoShown` | call 227, 228 |

### [editor/SceneryGround.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/SceneryGround.svelte#L37)

| Store and import line | Binding | Use lines |
|---|---|---|
| controlSets:37 | `activeControlSet` | $ 69 |
| controlSets:37 | `CONTROL_SET_CONTEXT_KEY` | ref 68 |

### [editor/SceneryLayer.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/SceneryLayer.svelte#L14)

| Store and import line | Binding | Use lines |
|---|---|---|
| controlSets:14 | `activeControlSet` | $ 37 |
| controlSets:14 | `CONTROL_SET_CONTEXT_KEY` | ref 36, 37 |

### [editor/ScriptDrawOverlay.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/ScriptDrawOverlay.svelte#L12)

| Store and import line | Binding | Use lines |
|---|---|---|
| scriptDraw:12 | `scriptDrawings` | $ 31 |

### [editor/ScriptMenu.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/ScriptMenu.svelte#L27)

| Store and import line | Binding | Use lines |
|---|---|---|
| scriptUi:27 | `scriptMenu` | $ 71, 85, 94, 96, 97, 100, 102, 103, 143, 144, 149, 154, 233, 250, 256, 273, 297, 300, 304, 323, 329, 330, 333, 340, 354, 355 |
| scriptUi:27 | `answerMenu` | call 233, 256, 273, 300, 305 |
| appSettings:28 | `storedIcons` | $ 35 |

### [editor/SliderFamilyRenderer.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/SliderFamilyRenderer.svelte#L10)

| Store and import line | Binding | Use lines |
|---|---|---|
| controlSets:10 | `activeControlSet` | $ 691, 711 |

### [editor/TabContainerRenderer.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/editor/TabContainerRenderer.svelte#L10)

| Store and import line | Binding | Use lines |
|---|---|---|
| appSettings:10 | `storedIcons` | $ 40 |

### [panels/DisplayPanel.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/panels/DisplayPanel.svelte#L43)

| Store and import line | Binding | Use lines |
|---|---|---|
| gradientProxyShape:43 | `gradientShapeOverride` | $ 490 |
| panels:46 | `activePanel` | $ 326, 358, 362, 490, 505, 537, 593, 638, 707, 734, 766, 784, 811, 853, 862, 925 |
| panels:46 | `updatePanel` | call 708, 736, 768, 832 |
| colorTarget:47 | `colorTarget` | $ 336, 359, 362, 384, 389, 406, 429, 550, 694, 875, 902, 941, 945, 951, 960, 998, 1047 · ref 346 |
| colorTarget:47 | `applyColorToTarget` | call 696, 1009 |
| colorTarget:47 | `applyRoleToTarget` | call 370 |
| colorTarget:47 | `clearColorTarget` | call 902, 961, 1011, 1048 |
| colorTarget:47 | `colorTargetAcceptsRoles` | call 359 |
| colorTarget:47 | `colorTargetRestoreValue` | call 1003 |
| colorTarget:47 | `colorTargetSet` | call 359, 406 |
| colorTarget:47 | `restoreColorTargetSelection` | call 1008 |
| controlSetLibrary:51 | `controlSetLibrary` | $ 358 |
| gradientTarget:54 | `gradientTarget` | $ 490, 555, 565, 593, 729, 761, 881, 903, 953, 955, 1017, 1025, 1052 · ref 566 |
| gradientTarget:54 | `applyGradientToTarget` | call 729, 761, 1030 |
| gradientTarget:54 | `clearGradientTarget` | call 903, 1018, 1033, 1053 |
| componentDesignerStatus:55 | `componentDesignerStatus` | $ 381, 382, 385, 391, 440, 444 |
| componentDesignerStatus:55 | `designerLayerRequest` | write 444 |
| controls:56 | `updateControlProperty` | call 423, 431 |
| designerColourTarget:59 | `designerFillTarget` | call 382 |
| designerColourTarget:59 | `followDesignerFill` | call 385 |
| displayTab:60 | `displayTabRequest` | $ 294 · write 302 |
| panelVisibility:61 | `setPanelVisibility` | call 298 |
| editorTarget:62 | `editorTarget` | $ 579 · ref 583 |
| editorTarget:62 | `tabForEditorTarget` | import only |
| palettes:65 | `getActivePalette` | call 718 |
| palettes:65 | `saveActiveColors` | call 720 |
| recentColours:73 | `recentColours` | $ 1272, 1282, 1285 |
| recentColours:73 | `recordRecentColour` | call 666 |
| interactionPreview:74 | `previewModeEnabled` | $ 650 |

### [properties/PropertyCell.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/properties/PropertyCell.svelte#L4)

| Store and import line | Binding | Use lines |
|---|---|---|
| propertyHint:4 | `setHint` | call 76 |
| propertyHint:4 | `clearHint` | call 77 |
| propertyFilter:5 | `propertyFilter` | ref 49 |

### [properties/PropertySection.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/properties/PropertySection.svelte#L3)

| Store and import line | Binding | Use lines |
|---|---|---|
| propertyFilter:3 | `propertyFilter` | ref 69 |
| sectionCollapse:4 | `sectionCollapse` | $ 66 |
| sectionCollapse:4 | `setCollapsed` | call 140 |
| sectionCollapse:4 | `registerSectionKey` | call 63 |

### [properties/SwatchCluster.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/properties/SwatchCluster.svelte#L2)

| Store and import line | Binding | Use lines |
|---|---|---|
| colorTarget:2 | `colorTarget` | $ 61 |
| colorTarget:2 | `activateInspectorColorTarget` | call 33 |
| displayTab:3 | `displayTabRequest` | write 34 |
| controls:4 | `selectedControls` | $ 24 |
| controlSets:5 | `activeControlSet` | $ 25 |
| controlSets:5 | `controlSetSources` | $ 25 |

### [sections/CustomGeneratorsEditor.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/sections/CustomGeneratorsEditor.svelte#L2)

| Store and import line | Binding | Use lines |
|---|---|---|
| controls:2 | `applyControlPatchesById` | call 79, 169 |
| controls:2 | `getSection` | call 21, 22, 23, 24 |
| controls:2 | `updateControlProperty` | call 71, 141 |
| controls:2 | `removeControlNode` | call 148 |

### [sections/SurfaceDockLayers.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/sections/SurfaceDockLayers.svelte#L26)

| Store and import line | Binding | Use lines |
|---|---|---|
| scene3dActions:26 | `scene3dSelection` | write 204 · $ 340 |
| displayTab:27 | `displayTabRequest` | write 205 |

### [sections/SurfaceLookBar.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/sections/SurfaceLookBar.svelte#L19)

| Store and import line | Binding | Use lines |
|---|---|---|
| controlSets:19 | `activeControlSet` | $ 26 |

### [sections/SurfaceShapeTools.svelte](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/sections/SurfaceShapeTools.svelte#L17)

| Store and import line | Binding | Use lines |
|---|---|---|
| controls:17 | `applyControlPatch` | call 81, 92, 100, 115, 130, 163 |
| history:18 | `flushHistory` | call 160 |
| history:18 | `setHistoryRecordingSuppressed` | call 161, 165 |

## Shared services

### [stores/componentWorkspace.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/componentWorkspace.js#L3)

| Store and import line | Binding | Use lines |
|---|---|---|
| controlTreeUtils:3 | `applyPatchObject` | call 70 |
| customComponentLibrary:7 | `customComponentLibrary` | method 103 |

### [stores/componentExport.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/componentExport.js#L9)

| Store and import line | Binding | Use lines |
|---|---|---|
| customComponentLibrary:9 | `customComponentLibrary` | method 84 · ref 113 |
| controls:10 | `applyControlPatch` | call 73, 88 |
| controls:10 | `standaloneComponentControl` | ref 68 |
| componentWorkspace:11 | `markComponentDocumentSaved` | call 98 |
| controlTreeUtils:16 | `applyPatchObject` | call 77 |
| scriptUi:18 | `notify` | call 100 |

### [stores/componentImport.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/componentImport.js#L9)

| Store and import line | Binding | Use lines |
|---|---|---|
| customComponentLibrary:9 | `customComponentLibrary` | method 40 |
| recentFileActions:10 | `openComponentLibraryEntry` | call 43 |
| scriptUi:12 | `notify` | call 37, 44, 46, 51 |

### [stores/interactionPreview.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/interactionPreview.js#L2)

| Store and import line | Binding | Use lines |
|---|---|---|
| controls:2 | `selectedControl` | ref 645 · $ 646, 647 |
| panels:3 | `panels` | ref 235, 660 · $ 661, 662 |
| panels:3 | `resolvedActivePanelId` | ref 233, 660 · $ 661, 662 |
| panels:3 | `selectedComponentId` | ref 660 · $ 661, 669 |
| debugDock:4 | `setDebugDock` | call 712, 723 |
| previewRehearsal:5 | `beginPreviewRehearsal` | call 334 |
| previewRehearsal:5 | `endPreviewRehearsal` | call 348 |

### [stores/scene3dActions.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/scene3dActions.js#L16)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:16 | `panels` | ref 23, 45 |
| panels:16 | `resolvedActivePanelId` | ref 45 |
| controls:17 | `applyControlPatch` | call 93, 395 |
| controls:17 | `replaceControlsById` | call 176, 222 |
| controls:17 | `standaloneComponentControl` | ref 43 |
| controls:17 | `updateControlProperty` | call 76, 233, 265, 266 |
| controlSets:18 | `activeControlSet` | ref 153 |
| console:19 | `cerror` | call 182, 357 |
| console:19 | `cinfo` | call 178, 399 |
| scriptUi:20 | `notify` | call 184, 333, 335, 358, 400, 419 |
| componentWorkspace:22 | `createComponentDocument` | call 388 |
| panels:23 | `setActiveEditorTab` | call 390 |
| displayTab:24 | `displayTabRequest` | write 396 |
| artworkComponentActions:25 | `linkedPicturePath` | call 336 |
| artworkComponentActions:25 | `readFileAsDataUrl` | call 334, 336 |

### [stores/designerColourTarget.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/designerColourTarget.js#L4)

| Store and import line | Binding | Use lines |
|---|---|---|
| colorTarget:4 | `activateColorTarget` | call 96 |
| colorTarget:4 | `clearColorTarget` | call 99 |
| colorTarget:4 | `colorTarget` | ref 91 |
| controls:5 | `updateControlProperty` | call 74 |

### [stores/controlSets.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/controlSets.js#L20)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:20 | `activePanel` | ref 41, 57, 92, 183 |
| panels:20 | `panels` | ref 74, 103 |
| panels:20 | `updatePanel` | call 69, 81, 142 |
| controlSetLibrary:21 | `controlSetLibrary` | ref 41, 47, 62, 65, 77, 105, 185 |
| controlSetLibrary:21 | `carryControlSetInDocument` | call 66 |
| controlSetLibrary:21 | `documentControlSets` | ref 47 |
| controls:26 | `applyControlPatchesById` | call 221, 241, 260, 277, 291, 305 |
| controls:26 | `replaceControlsById` | call 203 |
| customComponentLibrary:33 | `customComponentLibrary` | method 116 |
| interactionPreview:34 | `panelPreviewSessions` | ref 114 · write 158 |

### [stores/loopBudgetStore.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/loopBudgetStore.js#L7)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:7 | `activePanel` | sub 20 · ref 36 |
| panels:7 | `openAnimationDesigner` | call 41 |
| editorTarget:8 | `activateEditorTargetOnPanel` | call 42 |
| displayTab:9 | `displayTabRequest` | write 43 |

### [stores/editorTarget.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/editorTarget.js#L2)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:2 | `pickPanelSelection` | call 124 |
| panels:2 | `resolvedActivePanelId` | sub 177 |
| panels:2 | `selectedComponentIds` | ref 185 |
| panels:2 | `setActivePanel` | call 125 |

### [stores/colorTarget.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/colorTarget.js#L2)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:2 | `activePanel` | ref 66, 106, 183 |
| panels:2 | `resolvedActivePanelId` | ref 143 · sub 223 |
| panels:2 | `selectedComponentIds` | ref 104 · sub 217 |
| panels:2 | `updatePanel` | call 147 |
| controlSetLibrary:5 | `controlSetLibrary` | ref 185 |
| controls:6 | `applyInspectorControlPatchesById` | call 128 |
| controls:6 | `inspectorStateNameForPath` | call 88 |
| controls:6 | `updateControlProperty` | call 155 |
| controls:6 | `updateInspectorControlProperty` | call 153 |
| controls:6 | `updateSelectedInspectorProperty` | call 151 |
| controlTreeUtils:10 | `valueAtPath` | call 112 |
| stateEditScope:14 | `stateEditScope` | sub 229 |

### [stores/gradientTarget.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/gradientTarget.js#L2)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:2 | `resolvedActivePanelId` | sub 104 |
| panels:2 | `selectedComponentIds` | sub 98 |
| controls:3 | `inspectorStateNameForPath` | call 55 |
| controls:3 | `updateControlProperty` | call 82 |
| controls:3 | `updateInspectorControlProperty` | call 80 |
| stateEditScope:4 | `stateEditScope` | sub 110 |

### [stores/animationPresetLibrary.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/animationPresetLibrary.js#L28)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:28 | `activePanel` | ref 201, 204, 220, 535 |
| panels:28 | `panels` | ref 220 |
| panels:28 | `updatePanel` | call 245, 538 |
| controls:29 | `applyControlPatch` | call 278, 302, 322, 375, 428, 431, 456, 459, 480, 482 |
| controls:29 | `applyControlPatchesById` | call 301 |
| controlSets:30 | `activeControlSet` | ref 298 |
| controlSets:30 | `controlSetSources` | ref 298 |
| history:32 | `beginHistoryTransaction` | call 254 |
| history:32 | `commitHistoryTransaction` | call 258 |

### [stores/pictureExport.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/pictureExport.js#L14)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:14 | `activePanel` | ref 65, 205, 260, 354 |
| panels:14 | `panels` | ref 205 |
| panels:14 | `selectedComponentIds` | ref 67 |
| scriptUi:15 | `notify` | call 66, 126, 129, 142, 262, 357, 359 |
| console:16 | `cinfo` | call 127, 363 |
| console:16 | `cwarn` | call 141 |
| interactionPreview:21 | `createInteractionPreviewSession` | call 289 |

### [stores/recentFileActions.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/recentFileActions.js#L3)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:3 | `openStandaloneDeviceProfileTab` | call 30 |
| panels:3 | `setActiveEditorTab` | call 22 |
| componentWorkspace:4 | `createComponentDocumentFromLibraryEntry` | call 21 |
| customComponentLibrary:5 | `customComponentLibrary` | ref 56 |
| deviceProfiles:6 | `deviceProfiles` | ref 61 |
| deviceProfiles:6 | `refreshDeviceProfiles` | call 60 |
| recentFiles:7 | `forgetRecentFile` | call 65 |
| recentFiles:7 | `recentFileLabel` | call 66 |
| recentFiles:7 | `rememberRecentFile` | call 23, 31 |

### [stores/controlSetLibrary.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/stores/controlSetLibrary.js#L19)

| Store and import line | Binding | Use lines |
|---|---|---|
| panels:19 | `activePanel` | ref 33, 56, 67, 175 |
| panels:19 | `panels` | ref 175 |
| panels:19 | `updatePanel` | call 72 |
| controlSetLibraryStore:20 | `controlSetLibrary` | ref 30, 56, 119, 178 · write 79, 84, 181 |
| customComponentLibrary:24 | `customComponentLibrary` | method 110, 115, 158 |

### [utils/parameterAdoption.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/utils/parameterAdoption.js#L12)

| Store and import line | Binding | Use lines |
|---|---|---|
| controls:12 | `updateControlProperty` | call 24 |

### [utils/keyframePlayer.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/utils/keyframePlayer.js#L30)

| Store and import line | Binding | Use lines |
|---|---|---|
| keyframeOverlays:30 | `setKeyframeOverlay` | call 109, 376, 410, 419, 439 |
| animationActivity:31 | `noteAnimationsFired` | call 139 |

### [utils/gestureEvents.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/utils/gestureEvents.js#L15)

| Store and import line | Binding | Use lines |
|---|---|---|
| animationActivity:15 | `requestAnimationPlay` | call 134 |

### [utils/componentCopy.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/utils/componentCopy.js#L12)

| Store and import line | Binding | Use lines |
|---|---|---|
| controlTreeUtils:12 | `valueAtPath` | ref 189 |

### [utils/interactionRuntime.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/utils/interactionRuntime.js#L6)

| Store and import line | Binding | Use lines |
|---|---|---|
| controlTreeUtils:6 | `setNestedValue` | call 142 |

### [utils/presetSettings.js](https://github.com/Ted-juh/CEditor/blob/60d5fdf76f0a43d704b425f7b444267df1220154/CE/web/src/CE_Application/utils/presetSettings.js#L19)

| Store and import line | Binding | Use lines |
|---|---|---|
| controlTreeUtils:19 | `valueAtPath` | call 43 |
| documentShape:20 | `pristineValueAt` | call 44, 120, 142 |

