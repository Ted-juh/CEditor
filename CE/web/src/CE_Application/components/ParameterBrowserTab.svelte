<script>
  import { onDestroy, onMount } from 'svelte';
  import { get } from 'svelte/store';
  import { activePanel, openDeviceProfileTab, syncOpenDeviceProfileDesigner, updatePanel } from '../stores/panels.js';
  import { selectedControl, updateControlProperty } from '../stores/controls.js';
  import { adoptParameterMetadata } from '../utils/parameterAdoption.js';
  import DeviceProfileTrigger from './DeviceProfileTrigger.svelte';
  import {
    deviceProfiles,
    deviceDiagnostics,
    deviceRoleMappings,
    deviceRuntimeConflicts,
    importDeviceProfile,
    latestBulkDumpSend,
    latestDeviceIdentityMismatch,
    latestMidiPreview,
    latestDumpCollectionResult,
    deviceSessionState,
    latestProfileImport,
    latestProfileTestResult,
    latestPresetListScan,
    mapDeviceRole,
    midiDestinations,
    midiInputs,
    midiMonitorEvents,
    profileParameters,
    refreshDeviceProfiles,
    refreshProfileParameters,
    runTestsForProfile,
    selectedDeviceProfileId,
    selectedMidiDestinationId,
    selectedMidiInputId,
    selectedSyncDirection,
    overrideDeviceIdentityMismatch,
    startDeviceSync,
    startPresetListScan,
    cancelPresetListScan,
    cancelBulkDumpSend,
    clearDeviceRuntimeConflict,
    latestDeviceSyncResult,
  } from '../stores/deviceProfiles.js';
  import { getBindingCompatibility } from '../models/componentPorts.js';
  import { enrichBindingWithDpd } from '../utils/dpdMergeOnDrop.js';
  import dpdRuntime from '../generated/roland.gaia.runtime.json';
  import dpdProfileMap from '../generated/dpdProfileMap.json';
  import { DEFAULT_DEVICE_ROLE } from '../stores/deviceConstants.js';
  import { listMidiDestinations, listMidiInputs } from '../bridge/bridge.js';
  import { monitorCounts } from '../utils/midiMonitor.js';
  import { flatControls } from '../utils/containment.js';

  /** Set by DisplayPanel, which owns the tab state. Used to hand off to the MIDI monitor. */
  let { onopentab = null } = $props();

  let query = $state('');
  let showAllIssues = $state(false);
  let showProfileInspector = $state(false);
  let monitorCopyStatus = $state('');
  let monitorCopyTimer = null;
  let monitorCopyGeneration = 0;
  let disposed = false;

  onDestroy(() => {
    disposed = true;
    monitorCopyGeneration += 1;
    if (monitorCopyTimer) clearTimeout(monitorCopyTimer);
  });
  let selectedProfileId = $derived($selectedDeviceProfileId);
  let selectedDestinationId = $derived($selectedMidiDestinationId);
  let selectedInputId = $derived($selectedMidiInputId);
  let selectedDirection = $derived($selectedSyncDirection);

  // Which way values move between the panel and the synth.
  const SYNC_DIRECTIONS = [
    { id: 'pull', label: 'Pull', hint: 'Read values from the synth into the panel' },
    { id: 'push', label: 'Push', hint: 'Send panel values out to the synth' },
    { id: 'live', label: 'Live', hint: 'Keep both in step as either side changes' },
  ];
  let roleSession = $derived($deviceSessionState?.mainSynth ?? {});
  let identityMismatch = $derived(getCurrentIdentityMismatch($latestDeviceIdentityMismatch, roleSession, selectedProfileId));
  let bulkStatus = $derived(getRelevantBulkSend($latestBulkDumpSend, selectedProfileId));
  let dumpCollectionStatus = $derived(
    $latestDumpCollectionResult?.profileId && $latestDumpCollectionResult.profileId !== selectedProfileId
      ? null
      : $latestDumpCollectionResult
  );
  let liveConflicts = $derived(Object.values($deviceRuntimeConflicts?.mainSynth ?? {}));

  let selectedProfileLoaded = $derived(
    ($deviceProfiles ?? []).some((profile) => profile.id === selectedProfileId)
  );
  let snapshotParameters = $derived(snapshotParameterList($activePanel));
  let loadedParameters = $derived($profileParameters?.[selectedProfileId] ?? []);
  let parameters = $derived(
    selectedProfileLoaded || loadedParameters.length > 0
      ? loadedParameters
      : snapshotParameters
  );
  let filteredParameters = $derived(parameters.filter((parameter) => {
    const needle = query.trim().toLowerCase();
    if (!needle) return true;
    return [
      parameter.id,
      parameter.name,
      parameter.group,
      parameter.type,
    ].some((value) => String(value ?? '').toLowerCase().includes(needle));
  }));

  let selectedControlType = $derived($selectedControl?._children?.Core?.controlType ?? '');
  let selectedProfile = $derived($deviceProfiles.find((profile) => profile.id === selectedProfileId) ?? null);
  let selectedProfileName = $derived(
    selectedProfile?.name || selectedProfileId
  );
  let panelProfileRequirement = $derived(getPanelRequiredProfile($activePanel, DEFAULT_DEVICE_ROLE));
  let panelRequiredProfileId = $derived(panelProfileRequirement?.profileId ?? '');
  let panelRequiredProfileLoaded = $derived(
    !panelRequiredProfileId
      || ($deviceProfiles ?? []).some((profile) => profile.id === panelRequiredProfileId)
  );
  let parameterSourceLabel = $derived(
    selectedProfileLoaded || loadedParameters.length > 0
      ? 'Live profile'
      : snapshotParameters.length > 0
        ? 'Snapshot only'
        : 'No parameters'
  );
  let profileLinkStatus = $derived(getProfileLinkStatus({
    requiredProfileId: panelRequiredProfileId,
    currentProfileId: selectedProfileId,
    requiredProfileLoaded: panelRequiredProfileLoaded,
    currentProfileLoaded: selectedProfileLoaded,
    snapshotCount: snapshotParameters.length,
  }));
  let selectedProfileTestResult = $derived(
    $latestProfileTestResult?.profileId && $latestProfileTestResult.profileId !== selectedProfileId
      ? null
      : $latestProfileTestResult
  );
  let profileStats = $derived(computeProfileStats(parameters, selectedProfileTestResult));
  let profileQualityChecks = $derived(buildProfileQualityChecks({
    parameters,
    profile: selectedProfile,
    profileLoaded: selectedProfileLoaded,
    parameterSource: parameterSourceLabel,
    testResult: selectedProfileTestResult,
  }));
  let profileQualitySummary = $derived(summarizeProfileQuality(profileQualityChecks));
  let authorMilestones = $derived(buildAuthorMilestones({
    qualityChecks: profileQualityChecks,
    qualitySummary: profileQualitySummary,
    profileStats,
    profileLinkStatus,
  }));
  let latestMonitorEvent = $derived(($midiMonitorEvents ?? []).at(-1) ?? null);
  let latestMonitorDetail = $derived(
    latestMonitorEvent
      ? monitorEventTitle(latestMonitorEvent)
      : 'No MIDI events'
  );
  let monitorSummary = $derived(monitorCounts($midiMonitorEvents ?? []));
  let panelDeviceIssues = $derived(buildPanelDeviceIssues($activePanel));
  let combinedDeviceIssues = $derived([
    ...($deviceDiagnostics?.issues ?? []),
    ...panelDeviceIssues,
  ]);
  let visibleDeviceIssues = $derived(showAllIssues ? combinedDeviceIssues : combinedDeviceIssues.slice(0, 4));
  let lastParameterRefreshProfileId = '';

  onMount(() => {
    refreshDeviceProfiles();
    // Ask C++ what ports exist. initDeviceProfileBridge registers the listener for the reply but
    // never sends the request, and only Player.svelte ever did — so in the editor these two
    // dropdowns sat on their defaults ("Preview Only", "No MIDI Input") even on a desktop build
    // with hardware attached. Nothing was broken down in the C++; nobody had asked it anything.
    listMidiDestinations();
    listMidiInputs();
  });

  $effect(() => {
    if (!selectedProfileId || selectedProfileId === lastParameterRefreshProfileId) return;
    lastParameterRefreshProfileId = selectedProfileId;
    refreshProfileParameters(selectedProfileId);
  });

  function handleProfileChange(profileId) {
    mapDeviceRole(DEFAULT_DEVICE_ROLE, profileId, {
      midiDestination: findDestination(selectedDestinationId),
      midiInput: findInput(selectedInputId),
      syncDirection: selectedDirection,
    });
    const profile = $deviceProfiles.find((item) => item.id === profileId);
    syncOpenDeviceProfileDesigner({
      id: profileId,
      name: profile?.name || profileId,
    });
  }

  function handleDestinationChange(destinationId) {
    mapDeviceRole(DEFAULT_DEVICE_ROLE, selectedProfileId, {
      midiDestination: findDestination(destinationId),
      midiInput: findInput(selectedInputId),
      syncDirection: selectedDirection,
    });
  }

  function handleInputChange(inputId) {
    mapDeviceRole(DEFAULT_DEVICE_ROLE, selectedProfileId, {
      midiDestination: findDestination(selectedDestinationId),
      midiInput: findInput(inputId),
      syncDirection: selectedDirection,
    });
  }

  function handleSyncDirectionChange(syncDirection) {
    mapDeviceRole(DEFAULT_DEVICE_ROLE, selectedProfileId, {
      midiDestination: findDestination(selectedDestinationId),
      midiInput: findInput(selectedInputId),
      syncDirection,
    });
  }

  function handleRunTests() {
    runTestsForProfile(selectedProfileId);
  }

  function handleAcceptIdentityMismatch() {
    overrideDeviceIdentityMismatch({
      deviceRole: DEFAULT_DEVICE_ROLE,
      profileId: selectedProfileId,
      reason: `Accepted for panel role mainSynth with profile ${selectedProfileId}`,
    });
  }

  function handlePullFromSynth() {
    startDeviceSync({
      profileId: selectedProfileId,
      deviceRole: DEFAULT_DEVICE_ROLE,
      syncDirection: selectedDirection,
      dryRun: false,
    });
  }

  function handleScanPresets() {
    startPresetListScan({
      profileId: selectedProfileId,
      deviceRole: DEFAULT_DEVICE_ROLE,
      dryRun: false,
    });
  }

  function handleCancelPresetScan() {
    cancelPresetListScan({
      scanId: $latestPresetListScan?.scanId,
    });
  }

  function handleCancelBulkSend() {
    cancelBulkDumpSend({
      bulkSendId: bulkStatus?.bulkSendId,
    });
  }

  function handleOpenDesigner() {
    openDeviceProfileTab({
      id: selectedProfileId,
      name: selectedProfileName,
    });
  }

  function monitorEventTitle(event) {
    return monitorEventLine(event);
  }

  function issueTitle(issue) {
    return [
      issue?.level,
      issue?.source,
      issue?.message,
    ].filter(Boolean).join('  ');
  }

  function issueAction(issue) {
    if (issue?.action) return issue.action;
    if (String(issue?.message ?? '').includes('preview-only')) return 'Select output';
    if (String(issue?.message ?? '').includes('missing profile')) return 'Import profile';
    return '';
  }

  function getPanelRequiredProfile(panel, role = DEFAULT_DEVICE_ROLE) {
    const requiredProfiles = Array.isArray(panel?.requiredProfiles) ? panel.requiredProfiles : [];
    return requiredProfiles.find((entry) => entry?.role === role) ?? null;
  }

  function getProfileLinkStatus({
    requiredProfileId,
    currentProfileId,
    requiredProfileLoaded,
    currentProfileLoaded,
    snapshotCount,
  }) {
    if (!requiredProfileId) {
      return {
        level: 'info',
        label: 'Unlinked',
        message: 'This panel has no required profile recorded yet.',
      };
    }

    if (!requiredProfileLoaded) {
      return {
        level: 'error',
        label: 'Missing',
        message: snapshotCount > 0
          ? `Requires ${requiredProfileId}; showing saved parameter snapshots.`
          : `Requires ${requiredProfileId}; import the profile to bind or send.`,
      };
    }

    if (requiredProfileId !== currentProfileId) {
      return {
        level: 'warning',
        label: 'Mismatch',
        message: `Panel expects ${requiredProfileId}; current role uses ${currentProfileId || 'none'}.`,
      };
    }

    if (!currentProfileLoaded) {
      return {
        level: 'error',
        label: 'Unavailable',
        message: `Current profile ${currentProfileId} is not loaded.`,
      };
    }

    return {
      level: 'ok',
      label: 'Linked',
      message: `Panel and role both use ${currentProfileId}.`,
    };
  }

  function computeProfileStats(profileParameterList, testResult) {
    const list = Array.isArray(profileParameterList) ? profileParameterList : [];
    const typeCounts = new Map();
    const groupSet = new Set();
    let writable = 0;
    let readOnly = 0;
    let realtimeUnsafe = 0;
    let continuous = 0;
    let onCommit = 0;
    let explicitAction = 0;
    let snapshotOnly = 0;

    for (const parameter of list) {
      const type = String(parameter?.type || 'unknown');
      typeCounts.set(type, (typeCounts.get(type) ?? 0) + 1);
      if (parameter?.group) groupSet.add(String(parameter.group));
      if (parameter?.snapshotOnly) snapshotOnly += 1;

      if (parameter?.access?.canWrite === false) readOnly += 1;
      else writable += 1;

      if (parameter?.access?.realtimeSafe === false) realtimeUnsafe += 1;

      const mode = String(parameter?.sendPolicy?.mode ?? '');
      if (mode === 'continuous') continuous += 1;
      else if (mode === 'onCommit' || mode === 'momentary') onCommit += 1;
      else if (mode === 'explicitAction') explicitAction += 1;
    }

    const testsRunning = testResult?.running === true;
    const testsTotal = Number(testResult?.total ?? 0);
    const testsPassed = Number(testResult?.passed ?? 0);
    const testLabel = testsRunning
      ? 'Running'
      : testsTotal > 0
        ? `${testsPassed}/${testsTotal}`
        : 'Not run';

    return {
      total: list.length,
      groups: groupSet.size,
      writable,
      readOnly,
      realtimeUnsafe,
      continuous,
      onCommit,
      explicitAction,
      snapshotOnly,
      testLabel,
      typeSummary: [...typeCounts.entries()]
        .sort(([left], [right]) => left.localeCompare(right))
        .map(([type, count]) => `${type} ${count}`)
        .join(' / ') || 'none',
    };
  }

  function buildProfileQualityChecks({
    parameters: profileParameterList,
    profile,
    profileLoaded,
    parameterSource,
    testResult,
  }) {
    const list = Array.isArray(profileParameterList) ? profileParameterList : [];
    const checks = [];
    const missingGroup = list.filter((parameter) => !parameter?.group).length;
    const missingDisplay = list.filter((parameter) => !parameter?.display).length;
    const missingAccess = list.filter((parameter) => !parameter?.access).length;
    const missingSendPolicy = list.filter((parameter) => !parameter?.sendPolicy).length;
    const missingPreferredUi = list.filter((parameter) => !parameter?.ui?.preferredComponent).length;
    const readOnlyWritableShape = list.filter((parameter) => parameter?.access?.canWrite === false).length;
    const testsRunning = testResult?.running === true;
    const testsTotal = Number(testResult?.total ?? 0);
    const testsPassed = Number(testResult?.passed ?? 0);

    if (!profileLoaded) {
      checks.push({
        level: parameterSource === 'Snapshot only' ? 'warning' : 'error',
        label: 'Profile load',
        message: parameterSource === 'Snapshot only'
          ? 'Using panel snapshots because the live profile is not loaded.'
          : 'No live profile is loaded for the current role.',
      });
    } else {
      checks.push({
        level: 'ok',
        label: 'Profile load',
        message: `${profile?.name || selectedProfileId} is available.`,
      });
    }

    if (list.length === 0) {
      checks.push({
        level: 'error',
        label: 'Parameters',
        message: 'No parameters are visible for this profile.',
      });
    } else {
      checks.push({
        level: 'ok',
        label: 'Parameters',
        message: `${list.length} parameters available.`,
      });
    }

    if (testsRunning) {
      checks.push({ level: 'info', label: 'Tests', message: 'Profile tests are running.' });
    } else if (testsTotal === 0) {
      checks.push({
        level: 'warning',
        label: 'Tests',
        message: 'Tests have not been run in this session.',
      });
    } else if (testsPassed !== testsTotal) {
      checks.push({
        level: 'error',
        label: 'Tests',
        message: `${testsPassed}/${testsTotal} tests passed.`,
      });
    } else {
      checks.push({
        level: 'ok',
        label: 'Tests',
        message: `${testsPassed}/${testsTotal} tests passed.`,
      });
    }

    if (missingAccess > 0) {
      checks.push({
        level: 'warning',
        label: 'Access',
        message: `${missingAccess} parameters have no access flags.`,
      });
    } else if (list.length > 0) {
      checks.push({ level: 'ok', label: 'Access', message: 'All visible parameters describe access.' });
    }

    if (missingSendPolicy > 0) {
      checks.push({
        level: 'warning',
        label: 'Send policy',
        message: `${missingSendPolicy} parameters have no send policy.`,
      });
    } else if (list.length > 0) {
      checks.push({ level: 'ok', label: 'Send policy', message: 'All visible parameters describe send behavior.' });
    }

    if (missingDisplay > 0 || missingPreferredUi > 0 || missingGroup > 0) {
      checks.push({
        level: 'info',
        label: 'Authoring metadata',
        message: `${missingDisplay} display / ${missingPreferredUi} preferred UI / ${missingGroup} group gaps.`,
      });
    } else if (list.length > 0) {
      checks.push({ level: 'ok', label: 'Authoring metadata', message: 'Display, group, and preferred UI metadata are present.' });
    }

    if (readOnlyWritableShape > 0) {
      checks.push({
        level: 'info',
        label: 'Read-only',
        message: `${readOnlyWritableShape} read-only parameters will be blocked from write controls.`,
      });
    }

    return checks;
  }

  function summarizeProfileQuality(checks) {
    const list = Array.isArray(checks) ? checks : [];
    const errors = list.filter((check) => check.level === 'error').length;
    const warnings = list.filter((check) => check.level === 'warning').length;
    const info = list.filter((check) => check.level === 'info').length;

    if (errors > 0) return { level: 'error', label: `${errors} errors` };
    if (warnings > 0) return { level: 'warning', label: `${warnings} warnings` };
    if (info > 0) return { level: 'info', label: `${info} notes` };
    return { level: 'ok', label: 'Ready' };
  }

  function getCurrentIdentityMismatch(mismatch, session, profileId) {
    if (session?.identityStatus === 'mismatch') {
      return {
        deviceRole: DEFAULT_DEVICE_ROLE,
        profileId,
        message: session.identityMessage || session.message || 'Identity reply did not match this profile.',
      };
    }

    if (!mismatch) return null;
    const mismatchRole = String(mismatch.deviceRole ?? DEFAULT_DEVICE_ROLE);
    const mismatchProfile = String(mismatch.profileId ?? '');
    if (mismatchRole !== DEFAULT_DEVICE_ROLE) return null;
    if (mismatchProfile && profileId && mismatchProfile !== profileId) return null;

    return {
      ...mismatch,
      message: mismatch.error || mismatch.message || 'Identity reply did not match this profile.',
    };
  }

  function getRelevantBulkSend(job, profileId) {
    if (!job) return null;
    if (job.profileId && profileId && job.profileId !== profileId) return null;
    return job;
  }

  function formatProtocolStatus(job) {
    if (!job) return 'No bulk send';
    return [
      job.status ?? 'unknown',
      job.ackStatus && job.ackStatus !== 'none' ? `ACK ${job.ackStatus}` : '',
      job.verificationStatus && job.verificationStatus !== 'none' ? `verify ${job.verificationStatus}` : '',
      Number(job.retryCount ?? 0) > 0 ? `retry ${job.retryCount}` : '',
    ].filter(Boolean).join(' / ');
  }

  function formatCollectionStatus(collection) {
    if (!collection) return 'No collection';
    return [
      collection.status ?? 'unknown',
      `${collection.receivedMessageCount ?? 0}/${collection.expectedMessageCount ?? 0} messages`,
      `${collection.receivedBytes ?? 0}/${collection.expectedBytes ?? 0} bytes`,
    ].join(' / ');
  }

  function formatRanges(ranges) {
    const list = Array.isArray(ranges) ? ranges : [];
    if (list.length === 0) return 'none';
    return list.map((range) => {
      const start = range?.start ?? range?.index ?? '?';
      const end = range?.end ?? start;
      return start === end ? String(start) : `${start}-${end}`;
    }).join(', ');
  }

  function conflictTitle(conflict) {
    return [
      conflict?.parameterId,
      `panel ${conflict?.panelValue}`,
      `device ${conflict?.deviceValue}`,
      conflict?.source,
    ].filter(Boolean).join('  ');
  }

  function buildAuthorMilestones({ qualityChecks, qualitySummary, profileStats: stats, profileLinkStatus: linkStatus }) {
    const hasQualityError = qualityChecks.some((check) => check.level === 'error');
    const hasQualityWarning = qualityChecks.some((check) => check.level === 'warning');
    const testCheck = qualityChecks.find((check) => check.label === 'Tests');
    const testsReady = testCheck?.level === 'ok';

    return [
      {
        status: linkStatus.level === 'ok' ? 'done' : linkStatus.level,
        label: 'Panel Link',
        detail: linkStatus.message,
      },
      {
        status: stats.total > 0 ? 'done' : 'error',
        label: 'Parameter Model',
        detail: `${stats.total} parameters across ${stats.groups} groups.`,
      },
      {
        status: hasQualityError ? 'error' : hasQualityWarning ? 'warning' : 'done',
        label: 'Quality Gate',
        detail: qualitySummary.label,
      },
      {
        status: testsReady ? 'done' : 'warning',
        label: 'Test Vectors',
        detail: `Session result: ${stats.testLabel}.`,
      },
      {
        status: stats.continuous + stats.onCommit + stats.explicitAction > 0 ? 'done' : 'warning',
        label: 'Runtime Behavior',
        detail: `continuous ${stats.continuous}, commit ${stats.onCommit}, action ${stats.explicitAction}.`,
      },
    ];
  }

  function monitorEventLine(event) {
    return [
      event?.direction,
      event?.deviceRole,
      event?.messageType,
      event?.semantic,
      event?.hex,
      event?.status,
    ].filter(Boolean).join('  ');
  }

  async function copyMonitorDetail() {
    const text = latestMonitorEvent ? monitorEventLine(latestMonitorEvent) : '';
    if (!text) return;

    const generation = ++monitorCopyGeneration;
    if (monitorCopyTimer) {
      clearTimeout(monitorCopyTimer);
      monitorCopyTimer = null;
    }

    let nextStatus = 'Copied';

    try {
      if (typeof navigator === 'undefined' || !navigator.clipboard?.writeText) {
        throw new Error('Clipboard API unavailable');
      }
      await navigator.clipboard.writeText(text);
    } catch {
      nextStatus = 'Copy failed.';
    }

    if (disposed || generation !== monitorCopyGeneration) return;
    monitorCopyStatus = nextStatus;
    monitorCopyTimer = setTimeout(() => {
      if (disposed || generation !== monitorCopyGeneration) return;
      monitorCopyTimer = null;
      monitorCopyStatus = '';
    }, 1200);
  }

  function usePanelRequiredProfile() {
    if (!panelRequiredProfileId || !panelRequiredProfileLoaded) return;
    refreshProfileParameters(panelRequiredProfileId);
    mapDeviceRole(DEFAULT_DEVICE_ROLE, panelRequiredProfileId, {
      midiDestination: findDestination(selectedDestinationId),
    });
  }

  function adoptCurrentProfileForPanel() {
    const panel = get(activePanel);
    if (!panel?.id || !selectedProfileId) return;

    const requiredProfiles = Array.isArray(panel.requiredProfiles) ? [...panel.requiredProfiles] : [];
    const existingIndex = requiredProfiles.findIndex((entry) => entry?.role === DEFAULT_DEVICE_ROLE);
    const requiredProfile = {
      role: DEFAULT_DEVICE_ROLE,
      profileId: selectedProfileId,
      version: '*',
    };

    if (existingIndex >= 0) requiredProfiles[existingIndex] = requiredProfile;
    else requiredProfiles.push(requiredProfile);

    updatePanel(panel.id, { requiredProfiles });
  }

  function snapshotParameterList(panel) {
    const snapshots = panel?.parameterSnapshots;
    if (!snapshots || typeof snapshots !== 'object') return [];

    return Object.entries(snapshots)
      .filter(([key]) => key.startsWith('mainSynth.'))
      .map(([key, snapshot]) => ({
        id: snapshot?.id ?? key.replace(/^mainSynth\./, ''),
        name: snapshot?.name ?? snapshot?.id ?? key.replace(/^mainSynth\./, ''),
        type: snapshot?.type ?? '',
        group: snapshot?.group || 'Snapshot',
        range: snapshot?.range ?? null,
        choices: Array.isArray(snapshot?.choices) ? snapshot.choices : [],
        display: snapshot?.display ?? null,
        snapshotOnly: true,
      }));
  }

  function buildPanelDeviceIssues(panel) {
    const issues = [];
    if (!panel) return issues;

    const loadedProfileIds = new Set(($deviceProfiles ?? []).map((profile) => profile.id));
    const requiredProfiles = Array.isArray(panel.requiredProfiles) ? panel.requiredProfiles : [];
    const parameterByRole = new Map();

    for (const required of requiredProfiles) {
      const role = String(required?.role ?? DEFAULT_DEVICE_ROLE);
      const profileId = String(required?.profileId ?? '');
      const mappedProfileId = String($deviceRoleMappings?.[role]?.profileId ?? selectedProfileId);

      if (!profileId) {
        issues.push({
          level: 'warning',
          source: role,
          message: 'Panel has a required profile entry without a profile id.',
        });
        continue;
      }

      if (!loadedProfileIds.has(profileId)) {
        issues.push({
          level: 'error',
          source: role,
          message: `Panel requires missing profile: ${profileId}`,
          action: 'Import profile',
        });
      } else if (mappedProfileId && mappedProfileId !== profileId) {
        issues.push({
          level: 'warning',
          source: role,
          message: `Panel was authored for ${profileId}, current role uses ${mappedProfileId}.`,
          action: 'Select profile',
        });
      }
    }

    for (const control of flatControls(panel.controls ?? [])) {
      const controlId = control?._children?.Core?.id ?? 'control';
      const controlName = control?._children?.Core?.name || controlId;
      const bindings = control?._children?.DeviceBindings?.bindings;
      if (!Array.isArray(bindings)) continue;

      for (const binding of bindings) {
        if (binding?.kind !== 'deviceParameter') continue;

        const role = String(binding.deviceRole ?? DEFAULT_DEVICE_ROLE);
        const parameterId = String(binding.parameterId ?? '');
        const mappedProfileId = String($deviceRoleMappings?.[role]?.profileId ?? selectedProfileId);

        if (!parameterId) {
          issues.push({
            level: 'error',
            source: controlName,
            message: 'Device binding has no parameter id.',
            action: 'Rebind',
          });
          continue;
        }

        if (!loadedProfileIds.has(mappedProfileId)) {
          issues.push({
            level: 'error',
            source: controlName,
            message: `Binding ${parameterId} uses missing profile ${mappedProfileId}.`,
            action: 'Import profile',
          });
          continue;
        }

        if (!parameterByRole.has(role)) {
          const roleParameters = $profileParameters?.[mappedProfileId] ?? [];
          parameterByRole.set(role, new Map(roleParameters.map((parameter) => [parameter.id, parameter])));
        }

        const parameter = parameterByRole.get(role)?.get(parameterId);
        if (!parameter) {
          issues.push({
            level: 'error',
            source: controlName,
            message: `Binding references missing parameter: ${parameterId}`,
            action: 'Rebind',
          });
          continue;
        }

        if (binding.parameterType && binding.parameterType !== parameter.type) {
          issues.push({
            level: 'warning',
            source: controlName,
            message: `${parameterId} changed type from ${binding.parameterType} to ${parameter.type}.`,
            action: 'Review',
          });
        }

        const compatibility = getBindingCompatibility(control, parameter);
        if (compatibility.status === 'incompatible') {
          issues.push({
            level: 'error',
            source: controlName,
            message: `${controlName} is not compatible with ${parameterId}.`,
            action: 'Rebind',
          });
        } else if (compatibility.status === 'warning') {
          issues.push({
            level: 'warning',
            source: controlName,
            message: compatibility.warning || `${parameterId} has a compatibility warning.`,
            action: 'Review',
          });
        }

        if (parameter?.access?.canWrite === false) {
          issues.push({
            level: 'error',
            source: controlName,
            message: `${parameterId} is read-only and cannot be controlled from this component.`,
            action: 'Rebind',
          });
        }

        if (binding.port === 'value' && parameter?.access?.realtimeSafe === false) {
          issues.push({
            level: 'warning',
            source: controlName,
            message: `${parameterId} is not marked realtime-safe for continuous control.`,
            action: 'Use commit',
          });
        }

        if (binding.port === 'value' && parameter?.sendPolicy?.mode && parameter.sendPolicy.mode !== 'continuous') {
          issues.push({
            level: 'warning',
            source: controlName,
            message: `${parameterId} send policy is ${parameter.sendPolicy.mode}, but the component sends continuous values.`,
            action: 'Use matching control',
          });
        }

        if (binding.port !== 'value' && parameter?.sendPolicy?.mode === 'continuous') {
          issues.push({
            level: 'info',
            source: controlName,
            message: `${parameterId} supports continuous sending, but this binding sends on commit.`,
            action: '',
          });
        }
      }
    }

    const mappedRoles = Object.values($deviceRoleMappings ?? {});
    const destinationKeys = new Map();
    for (const mapping of mappedRoles) {
      const destination = mapping?.midiDestination;
      if (!destination || destination.type !== 'hardwareOutput') continue;

      const key = `${destination.type}:${destination.id || destination.name || ''}`;
      const existing = destinationKeys.get(key);
      if (existing && existing !== mapping.role) {
        issues.push({
          level: 'warning',
          source: mapping.role,
          message: `${mapping.role} and ${existing} share MIDI destination ${destination.name || destination.id}.`,
          action: 'Review routing',
        });
      } else {
        destinationKeys.set(key, mapping.role);
      }
    }

    return issues;
  }

  function findDestination(destinationId) {
    return get(midiDestinations).find((destination) => destination.id === destinationId)
      ?? { type: 'previewOnly', id: 'previewOnly', name: 'Preview Only' };
  }

  function findInput(inputId) {
    return get(midiInputs).find((input) => input.id === inputId)
      ?? { type: 'none', id: 'none', name: 'No MIDI Input' };
  }

  function bindParameter(parameter) {
    if (parameter?.snapshotOnly) return;

    const control = get(selectedControl);
    const core = control?._children?.Core;
    if (!core?.id) return;

    const compatibility = getBindingCompatibility(control, parameter);
    if (compatibility.status === 'incompatible' || !compatibility.port) return;

    const existing = control?._children?.DeviceBindings?.bindings;
    const nextBindings = Array.isArray(existing) ? [...existing] : [];
    const bindingIndex = nextBindings.findIndex((binding) => binding.port === compatibility.port.id);
    // Merge-on-drop (architecture doc §Integration): enrich the binding so the dropped section is
    // self-contained — source:"id@version" stamp + the parameter's own address/CC + enum wire values
    // + packing — for DPD-backed profiles. Non-DPD profiles get just the stamp (graceful, additive).
    const nextBinding = enrichBindingWithDpd({
      kind: 'deviceParameter',
      port: compatibility.port.id,
      deviceRole: DEFAULT_DEVICE_ROLE,
      parameterId: parameter.id,
      parameterType: parameter.type,
      adoptMetadata: true,
      dryRun: true,
      feedback: {
        receiveUpdates: true,
        ignoreOwnEchoes: true,
        echoWindowMs: 250,
      },
    }, { parameter, profile: selectedProfile, runtime: dpdRuntime, dpdProfileMap, port: compatibility.port.id });

    if (bindingIndex >= 0) nextBindings[bindingIndex] = nextBinding;
    else nextBindings.push(nextBinding);

    if (control?._children?.DeviceBindings) {
      updateControlProperty(core.id, 'DeviceBindings.bindings', nextBindings);
    } else {
      updateControlProperty(core.id, 'DeviceBindings', {
        _type: 'DeviceBindings',
        enabled: true,
        debug: false,
        bindings: nextBindings,
      });
    }
    adoptParameterMetadata(core.id, core.controlType, parameter);
    persistPanelDeviceReference(parameter);
  }

  function persistPanelDeviceReference(parameter) {
    const panel = get(activePanel);
    if (!panel?.id || !parameter?.id) return;

    const requiredProfiles = Array.isArray(panel.requiredProfiles) ? [...panel.requiredProfiles] : [];
    const existingIndex = requiredProfiles.findIndex((entry) => entry?.role === DEFAULT_DEVICE_ROLE);
    const requiredProfile = {
      role: DEFAULT_DEVICE_ROLE,
      profileId: selectedProfileId,
      version: '*',
    };

    if (existingIndex >= 0) requiredProfiles[existingIndex] = requiredProfile;
    else requiredProfiles.push(requiredProfile);

    const snapshotKey = `mainSynth.${parameter.id}`;
    const parameterSnapshots = {
      ...(panel.parameterSnapshots ?? {}),
      [snapshotKey]: {
        id: parameter.id,
        name: parameter.name ?? parameter.id,
        type: parameter.type ?? '',
        group: parameter.group ?? '',
        range: parameter.range ?? null,
        choices: Array.isArray(parameter.choices)
          ? parameter.choices.map((choice) => ({
            id: choice.id,
            label: choice.label,
            value: choice.value,
          }))
          : undefined,
        display: parameter.display ?? null,
      },
    };

    updatePanel(panel.id, {
      requiredProfiles,
      parameterSnapshots,
    });
  }

</script>

<div class="parameter-browser">
  <div class="toolbar">
    <!--
      Three anonymous dropdowns read as decoration. They are the profile and the two MIDI ports, and
      being unable to tell which is which is most of why people conclude the app has no MIDI at all.
      The direction toggle beside them was already labelled; these now are too.
    -->
    <div class="profile-pick" data-tour="device-profile">
      <DeviceProfileTrigger
        compact
        profileId={selectedProfileId}
        role={DEFAULT_DEVICE_ROLE}
        panelProfileIds={[panelRequiredProfileId]}
        onChange={handleProfileChange}
      />
    </div>
    <select aria-label="MIDI output" title="MIDI output — where control values are sent" value={selectedDestinationId} onchange={(e) => handleDestinationChange(e.target.value)}>
      {#each $midiDestinations as destination (destination.id)}
        <option value={destination.id}>{destination.name || destination.id}</option>
      {/each}
    </select>
    <select aria-label="MIDI input" title="MIDI input — where values are read back from" value={selectedInputId} onchange={(e) => handleInputChange(e.target.value)}>
      {#each $midiInputs as input (input.id)}
        <option value={input.id}>{input.name || input.id}</option>
      {/each}
    </select>
    <!-- Three mutually exclusive modes: a segmented toggle, not a dropdown (house rule). -->
    <div class="direction-toggle" role="group" aria-label="Sync direction">
      {#each SYNC_DIRECTIONS as direction (direction.id)}
        <button
          type="button"
          class="direction-option"
          class:active={selectedDirection === direction.id}
          aria-pressed={selectedDirection === direction.id}
          title={direction.hint}
          onclick={() => handleSyncDirectionChange(direction.id)}
        >{direction.label}</button>
      {/each}
    </div>
    <input data-tour="device-search" value={query} placeholder="Search parameters" oninput={(e) => query = e.target.value} />
    <button onclick={handleOpenDesigner}>Interrogator (device profiles)</button>
    <button data-tour="device-sync" onclick={handlePullFromSynth}>Sync</button>
    <button onclick={handleScanPresets}>Scan presets</button>
    {#if $latestPresetListScan?.running}
      <button onclick={handleCancelPresetScan}>Cancel scan</button>
    {/if}
    <button onclick={handleRunTests}>Run tests</button>
    <button onclick={() => refreshDeviceProfiles()}>Refresh</button>
    <button onclick={() => importDeviceProfile()}>Import</button>
  </div>

  <div class="target">
    Target: {selectedControlType || 'select a component'} / {$deviceRoleMappings.mainSynth?.midiDestination?.name || 'Preview Only'} / {$deviceRoleMappings.mainSynth?.midiInput?.name || 'No MIDI Input'} / {selectedDirection} / {roleSession.state || 'preview'}
    {#if roleSession.identityStatus && roleSession.identityStatus !== 'unknown'}
      / Identity {roleSession.identityStatus}
    {/if}
    {#if $latestDeviceSyncResult?.status}
      / {$latestDeviceSyncResult.status}
    {/if}
    {#if $latestPresetListScan?.total}
      / Presets {$latestPresetListScan.completed ?? 0}/{$latestPresetListScan.total} {$latestPresetListScan.status ?? ''}
    {/if}
  </div>

  {#if identityMismatch}
    <div class="profile-link warning">
      <div class="profile-link-main">
        <span class="profile-link-label">Identity Mismatch</span>
        <span class="profile-link-message">{identityMismatch.message}</span>
      </div>
      <div class="profile-link-meta">
        <button onclick={handleAcceptIdentityMismatch}>Use anyway</button>
        <button onclick={handlePullFromSynth}>Retry</button>
      </div>
    </div>
  {/if}

  <div class={['profile-link', profileLinkStatus.level]}>
    <div class="profile-link-main">
      <span class="profile-link-label">{profileLinkStatus.label}</span>
      <span class="profile-link-message">{profileLinkStatus.message}</span>
    </div>
    <div class="profile-link-meta">
      <span>{parameterSourceLabel}</span>
      {#if panelRequiredProfileId && panelRequiredProfileId !== selectedProfileId && panelRequiredProfileLoaded}
        <button onclick={usePanelRequiredProfile}>Use required</button>
      {/if}
      {#if selectedProfileId && panelRequiredProfileId !== selectedProfileId}
        <button onclick={adoptCurrentProfileForPanel}>Adopt current</button>
      {/if}
      {#if panelRequiredProfileId && !panelRequiredProfileLoaded}
        <button onclick={() => importDeviceProfile()}>Import</button>
      {/if}
    </div>
  </div>

  <div class="profile-inspector">
    <button class="profile-inspector-toggle" onclick={() => showProfileInspector = !showProfileInspector}>
      {showProfileInspector ? 'Hide Summary' : 'Profile Summary'}
    </button>
    <span>Params {profileStats.total}</span>
    <span>Groups {profileStats.groups}</span>
    <span>Write {profileStats.writable}</span>
    <span>Read-only {profileStats.readOnly}</span>
    <span>Realtime warnings {profileStats.realtimeUnsafe}</span>
    <span>Tests {profileStats.testLabel}</span>
  </div>

  {#if showProfileInspector}
    <div class="profile-inspector-detail">
      <div class="profile-inspector-cell">
        <span>Profile</span>
        <strong title={selectedProfile?.filePath || selectedProfileId}>{selectedProfileName}</strong>
      </div>
      <div class="profile-inspector-cell">
        <span>Types</span>
        <strong>{profileStats.typeSummary}</strong>
      </div>
      <div class="profile-inspector-cell">
        <span>Send</span>
        <strong>continuous {profileStats.continuous} / commit {profileStats.onCommit} / action {profileStats.explicitAction}</strong>
      </div>
      <div class="profile-inspector-cell">
        <span>Source</span>
        <strong>{parameterSourceLabel}{profileStats.snapshotOnly ? ` / snapshots ${profileStats.snapshotOnly}` : ''}</strong>
      </div>
    </div>
    <div class="profile-quality">
      <div class="profile-quality-header">
        <span>Quality Gate</span>
        <strong class={profileQualitySummary.level}>{profileQualitySummary.label}</strong>
      </div>
      <div class="profile-quality-grid">
        {#each profileQualityChecks as check}
          <div class={['profile-quality-row', check.level]} title={check.message}>
            <span>{check.level}</span>
            <strong>{check.label}</strong>
            <span>{check.message}</span>
          </div>
        {/each}
      </div>
    </div>
    <div class="profile-author">
      <div class="profile-quality-header">
        <span>Author Scaffold</span>
        <strong>read-only preview</strong>
      </div>
      <div class="profile-author-grid">
        {#each authorMilestones as milestone}
          <div class={['profile-author-row', milestone.status]} title={milestone.detail}>
            <span>{milestone.status}</span>
            <strong>{milestone.label}</strong>
            <span>{milestone.detail}</span>
          </div>
        {/each}
      </div>
    </div>
  {/if}

  <div class="list" data-tour="device-parameters">
    {#each filteredParameters as parameter (parameter.id)}
      {@const compatibility = getBindingCompatibility($selectedControl, parameter)}
      <button
        class={['parameter-row', compatibility.status, parameter.snapshotOnly ? 'snapshot' : '']}
        disabled={parameter.snapshotOnly || !selectedControlType || compatibility.status === 'incompatible'}
        onclick={() => bindParameter(parameter)}
        title={parameter.snapshotOnly ? 'Snapshot only: load the required profile before binding or sending.' : compatibility.warning}
      >
        <span class="name">{parameter.name || parameter.id}</span>
        <span class="meta">{parameter.group || 'Ungrouped'} / {parameter.type}</span>
        <span class="status">{parameter.snapshotOnly ? 'snapshot' : compatibility.status}</span>
      </button>
    {/each}
  </div>

  <div class="diagnostics">
    <div class="diagnostic-panel">
      <div class="diagnostic-title">Preview</div>
      <div class="hex">{$latestMidiPreview?.transaction?.hex || 'No transaction yet'}</div>
      {#if $latestMidiPreview?.transaction?.policy}
        <div class="policy">
          {$latestMidiPreview.transaction.policy.mode}
          / {$latestMidiPreview.transaction.policy.coalesce ? 'coalesce' : 'no coalesce'}
          / {$latestMidiPreview.transaction.policy.minIntervalMs ?? 0} ms
        </div>
      {/if}
      {#if $latestMidiPreview?.error}
        <div class="error">{$latestMidiPreview.error}</div>
      {/if}
      {#if $latestProfileImport?.ok === false}
        <div class="error">{$latestProfileImport.error}</div>
      {:else if $latestProfileImport?.ok === true}
        <div class="policy">Imported {$latestProfileImport.name || $latestProfileImport.id}</div>
      {/if}
    </div>
    <div class="diagnostic-panel">
      <div class="diagnostic-header">
        <div class="diagnostic-title">Tests</div>
        <button class="diagnostic-action" onclick={handleRunTests}>Run tests</button>
      </div>
      <div class="test-profile" title={selectedProfileName}>{selectedProfileName}</div>
      <div class="hex">
        {#if selectedProfileTestResult?.running}
          Running...
        {:else if selectedProfileTestResult}
          {selectedProfileTestResult.passed ?? 0}/{selectedProfileTestResult.total ?? 0} passed
        {:else}
          Not run
        {/if}
      </div>
    </div>
    <div class="diagnostic-panel protocol">
      <div class="diagnostic-header">
        <div class="diagnostic-title">Bulk Send</div>
        {#if bulkStatus?.running}
          <button class="diagnostic-action" onclick={handleCancelBulkSend}>Cancel</button>
        {/if}
      </div>
      <div class="hex" title={formatProtocolStatus(bulkStatus)}>{formatProtocolStatus(bulkStatus)}</div>
      {#if bulkStatus}
        <div class="policy">
          {bulkStatus.sentChunks ?? 0}/{bulkStatus.totalChunks ?? 0} chunks / {bulkStatus.sentBytes ?? 0}/{bulkStatus.totalBytes ?? 0} bytes
        </div>
        {#if bulkStatus.retriesRemaining != null}
          <div class="policy">Retries left {bulkStatus.retriesRemaining}</div>
        {/if}
        {#if bulkStatus.error}
          <div class="error">{bulkStatus.error}</div>
        {/if}
      {/if}
    </div>
    <div class="diagnostic-panel protocol">
      <div class="diagnostic-title">Dump Collection</div>
      <div class="hex" title={formatCollectionStatus(dumpCollectionStatus ?? bulkStatus?.dumpCollection)}>
        {formatCollectionStatus(dumpCollectionStatus ?? bulkStatus?.dumpCollection)}
      </div>
      {#if dumpCollectionStatus ?? bulkStatus?.dumpCollection}
        {@const collection = dumpCollectionStatus ?? bulkStatus?.dumpCollection}
        <div class="policy">Missing {formatRanges(collection.missingRanges)}</div>
        <div class="policy">Duplicate {formatRanges(collection.duplicateRanges)}</div>
        {#if collection.diagnostics?.length}
          <div class="error">{collection.diagnostics[0]?.message ?? collection.diagnostics[0]}</div>
        {/if}
      {/if}
    </div>
    <div class="diagnostic-panel conflicts">
      <div class="diagnostic-title">Live Conflicts</div>
      {#each liveConflicts.slice(0, 3) as conflict}
        <div class="conflict-row" title={conflictTitle(conflict)}>
          <span>{conflict.parameterId}</span>
          <span>{conflict.panelValue}</span>
          <span>{conflict.deviceValue}</span>
          <button class="diagnostic-action" onclick={() => clearDeviceRuntimeConflict(conflict.deviceRole, conflict.parameterId)}>Clear</button>
        </div>
      {:else}
        <div class="hex">No live conflicts</div>
      {/each}
    </div>
    <!--
      The monitor lives in the MIDI tab, not here. This showed four of the buffer's 500 events with
      three of each event's seven fields dropped, which was enough to look like the whole feature
      and not enough to diagnose anything. What is worth keeping in a diagnostics strip is the
      count and whether any of it failed — the reading is done next door.
    -->
    <div class="diagnostic-panel monitor">
      <div class="diagnostic-header">
        <div class="diagnostic-title">MIDI Traffic</div>
        <div class="diagnostic-actions">
          <button class="diagnostic-action" onclick={() => onopentab?.('midi')}>Open monitor</button>
        </div>
      </div>
      {#if monitorSummary.total === 0}
        <div class="hex">No MIDI events</div>
      {:else}
        <div class="monitor-summary">
          <span>{monitorSummary.sent} sent</span>
          <span>{monitorSummary.received} received</span>
          {#if monitorSummary.failed}<span class="failed">{monitorSummary.failed} failed</span>{/if}
        </div>
      {/if}
    </div>
    <div class="diagnostic-panel issues">
      <div class="diagnostic-header">
        <div class="diagnostic-title">Issues</div>
        {#if combinedDeviceIssues.length > 4}
          <button class="diagnostic-action" onclick={() => showAllIssues = !showAllIssues}>
            {showAllIssues ? 'Less' : `${combinedDeviceIssues.length} total`}
          </button>
        {/if}
      </div>
      {#each visibleDeviceIssues as issue}
        <div class={['issue-row', issue.level]} title={issueTitle(issue)}>
          <span>{issue.level}</span>
          <span>{issue.source || 'device'}</span>
          <span>{issue.message}</span>
          <span>{issueAction(issue)}</span>
        </div>
      {:else}
        <div class="hex">No device issues</div>
      {/each}
    </div>
  </div>

  <div class="monitor-detail-bar" title={latestMonitorDetail}>
    <span class="detail-label">Monitor</span>
    <span class="detail-text">{latestMonitorDetail}</span>
    <button class="detail-copy" disabled={!latestMonitorEvent} onclick={copyMonitorDetail}>
      {monitorCopyStatus || 'Copy'}
    </button>
  </div>
</div>

<style>
  .parameter-browser {
    height: 100%;
    display: flex;
    flex-direction: column;
    background: #1E1E1E;
    color: #DDD;
    font-size: 11px;
  }

  .profile-pick {
    display: flex;
    min-width: 0;
  }

  .toolbar {
    display: grid;
    grid-template-columns: minmax(120px, 0.9fr) minmax(120px, 0.9fr) minmax(100px, 1fr) 76px 82px 68px 64px;
    gap: 6px;
    padding: 8px;
    border-bottom: 1px solid #333;
  }

  select,
  input,
  button {
    min-width: 0;
    background: #252525;
    border: 1px solid #3A3A3A;
    border-radius: 3px;
    color: #DDD;
    font: inherit;
    padding: 4px 6px;
  }

  /* Segmented toggle: one bordered box, hairline dividers, accent on the active segment. */
  .direction-toggle {
    display: grid;
    grid-auto-columns: 1fr;
    grid-auto-flow: column;
    min-width: 0;
    border: 1px solid #3A3A3A;
    border-radius: 3px;
    overflow: hidden;
  }

  .direction-option {
    border: none;
    border-left: 1px solid #3A3A3A;
    border-radius: 0;
    background: #252525;
    color: #888;
    padding: 4px 2px;
    cursor: pointer;
  }

  .direction-option:first-child {
    border-left: none;
  }

  .direction-option:hover {
    color: #DDD;
  }

  .direction-option.active {
    background: #2F6FEB;
    color: #FFF;
  }

  .target {
    padding: 6px 8px;
    color: #999;
    border-bottom: 1px solid #2B2B2B;
  }

  .profile-link {
    display: grid;
    grid-template-columns: minmax(0, 1fr) auto;
    gap: 8px;
    align-items: center;
    padding: 6px 8px;
    border-bottom: 1px solid #2B2B2B;
    background: #1B1B1B;
  }

  .profile-link.ok {
    border-left: 3px solid #5A9C6E;
  }

  .profile-link.info {
    border-left: 3px solid #8FAAD5;
  }

  .profile-link.warning {
    border-left: 3px solid #D5B45B;
  }

  .profile-link.error {
    border-left: 3px solid #D56B6B;
  }

  .profile-link-main,
  .profile-link-meta {
    min-width: 0;
    display: flex;
    align-items: center;
    gap: 6px;
  }

  .profile-link-main {
    overflow: hidden;
  }

  .profile-link-meta {
    justify-content: flex-end;
    color: #888;
    white-space: nowrap;
  }

  .profile-link-label {
    flex: 0 0 auto;
    color: #DDD;
    font-weight: 600;
  }

  .profile-link-message {
    min-width: 0;
    color: #AAA;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .profile-link button {
    padding: 2px 6px;
    border-color: #4A4A4A;
    font-size: 10px;
    line-height: 1.2;
  }

  .profile-inspector {
    display: flex;
    align-items: center;
    gap: 8px;
    padding: 5px 8px;
    border-bottom: 1px solid #2B2B2B;
    background: #191919;
    color: #999;
    overflow: hidden;
    white-space: nowrap;
  }

  .profile-inspector span {
    overflow: hidden;
    text-overflow: ellipsis;
  }

  .profile-inspector-toggle {
    flex: 0 0 auto;
    padding: 2px 6px;
    border-color: #4A4A4A;
    color: #DDD;
    font-size: 10px;
    line-height: 1.2;
  }

  .profile-inspector-detail {
    display: grid;
    grid-template-columns: repeat(4, minmax(0, 1fr));
    gap: 6px;
    padding: 6px 8px;
    border-bottom: 1px solid #2B2B2B;
    background: #171717;
  }

  .profile-inspector-cell {
    min-width: 0;
    display: flex;
    flex-direction: column;
    gap: 2px;
  }

  .profile-inspector-detail span {
    color: #777;
    text-transform: uppercase;
    font-size: 10px;
  }

  .profile-inspector-detail strong {
    color: #CCC;
    font-weight: 500;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .profile-quality,
  .profile-author {
    padding: 6px 8px;
    border-bottom: 1px solid #2B2B2B;
    background: #181818;
  }

  .profile-author {
    background: #171717;
  }

  .profile-quality-header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    margin-bottom: 5px;
    color: #777;
    text-transform: uppercase;
    font-size: 10px;
  }

  .profile-quality-header strong {
    color: #CCC;
    font-weight: 600;
    text-transform: none;
  }

  .profile-quality-header strong.ok {
    color: #7CC18D;
  }

  .profile-quality-header strong.info {
    color: #8FAAD5;
  }

  .profile-quality-header strong.warning {
    color: #D5B45B;
  }

  .profile-quality-header strong.error {
    color: #D56B6B;
  }

  .profile-quality-grid,
  .profile-author-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 4px 8px;
  }

  .profile-quality-row,
  .profile-author-row {
    min-width: 0;
    display: grid;
    grid-template-columns: 54px minmax(86px, 0.5fr) minmax(120px, 1fr);
    gap: 5px;
    align-items: center;
    color: #AAA;
    font-family: Consolas, monospace;
  }

  .profile-quality-row span,
  .profile-quality-row strong,
  .profile-author-row span,
  .profile-author-row strong {
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .profile-quality-row strong,
  .profile-author-row strong {
    color: #CCC;
    font-weight: 500;
  }

  .profile-quality-row.ok,
  .profile-author-row.done {
    color: #7CC18D;
  }

  .profile-quality-row.info,
  .profile-author-row.info {
    color: #8FAAD5;
  }

  .profile-quality-row.warning,
  .profile-author-row.warning {
    color: #D5B45B;
  }

  .profile-quality-row.error,
  .profile-author-row.error {
    color: #D56B6B;
  }

  .list {
    overflow: auto;
    padding: 4px;
    min-height: 0;
    flex: 1;
  }

  .parameter-row {
    width: 100%;
    display: grid;
    grid-template-columns: minmax(120px, 1fr) minmax(120px, 0.8fr) 92px;
    gap: 8px;
    align-items: center;
    text-align: left;
    margin-bottom: 3px;
    cursor: pointer;
  }

  .parameter-row:hover:not(:disabled) {
    border-color: #5B9BD5;
  }

  .parameter-row:disabled {
    opacity: 0.45;
    cursor: default;
  }

  .name {
    color: #EEE;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .meta {
    color: #999;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .status {
    color: #888;
    text-align: right;
  }

  .parameter-row.warning .status {
    color: #D5B45B;
  }

  .parameter-row.snapshot .status {
    color: #9CA3AF;
  }

  .diagnostics {
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(155px, 1fr));
    gap: 6px;
    padding: 6px 8px 4px;
    border-top: 1px solid #333;
    background: #1A1A1A;
  }

  .monitor-detail-bar {
    display: grid;
    grid-template-columns: 58px minmax(0, 1fr) 58px;
    gap: 8px;
    align-items: center;
    padding: 4px 8px 6px;
    border-top: 1px solid #2B2B2B;
    background: #181818;
    font-family: Consolas, monospace;
    font-size: 11px;
    min-height: 22px;
  }

  .detail-label {
    color: #888;
    text-transform: uppercase;
    font-family: inherit;
    font-size: 10px;
  }

  .detail-text {
    color: #D8D8D8;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .detail-copy {
    padding: 2px 6px;
    border-color: #4A4A4A;
    font-size: 10px;
    line-height: 1.2;
  }

  .detail-copy:disabled {
    opacity: 0.45;
  }

  .diagnostic-panel {
    min-width: 0;
    border: 1px solid #303030;
    border-radius: 3px;
    padding: 5px 6px;
    background: #202020;
  }

  .diagnostic-title {
    color: #888;
    font-size: 10px;
    text-transform: uppercase;
  }

  .diagnostic-panel > .diagnostic-title {
    margin-bottom: 3px;
  }

  .diagnostic-header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    margin-bottom: 3px;
  }

  .diagnostic-action {
    flex: 0 0 auto;
    padding: 2px 6px;
    border-color: #4A4A4A;
    font-size: 10px;
    line-height: 1.2;
  }

  .diagnostic-action:hover {
    border-color: #5B9BD5;
  }

  .diagnostic-actions {
    display: flex;
    gap: 4px;
    align-items: center;
  }

  .test-profile {
    color: #888;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    margin-bottom: 2px;
  }

  .hex,
  .error,
  .policy,
  .monitor-row {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .hex {
    color: #CCC;
    font-family: Consolas, monospace;
  }

  .error {
    color: #D56B6B;
    margin-top: 3px;
  }

  .policy {
    color: #888;
    margin-top: 3px;
  }

  /*
   * Its own line rather than the shared four-column grid: that grid is sized for an event's
   * direction/semantic/hex/status, and a summary squeezed into those columns loses the failure
   * count off the right edge — which is the one number worth putting here.
   */
  .monitor-summary {
    display: flex;
    flex-wrap: wrap;
    gap: 10px;
    margin-top: 2px;
    color: #AAA;
    font-family: Consolas, monospace;
  }

  .monitor-summary .failed { color: #E8A0A0; }

  .monitor-row,
  .issue-row,
  .conflict-row {
    display: grid;
    grid-template-columns: 54px minmax(120px, 1fr) minmax(90px, 0.7fr) minmax(92px, 0.55fr);
    gap: 5px;
    color: #AAA;
    font-family: Consolas, monospace;
    margin-top: 2px;
  }

  .monitor-row span,
  .issue-row span,
  .conflict-row span {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .monitor-hex {
    color: #D8D8D8;
  }

  .issue-row {
    grid-template-columns: 54px minmax(70px, 0.6fr) minmax(100px, 1fr) minmax(84px, 0.5fr);
  }

  .conflict-row {
    grid-template-columns: minmax(70px, 1fr) minmax(40px, 0.5fr) minmax(40px, 0.5fr) 44px;
    align-items: center;
    color: #D5B45B;
  }

  .conflict-row .diagnostic-action {
    padding: 1px 4px;
  }

  .issue-row.error {
    color: #D56B6B;
  }

  .issue-row.warning {
    color: #D5B45B;
  }

  .issue-row.info {
    color: #8FAAD5;
  }
</style>
