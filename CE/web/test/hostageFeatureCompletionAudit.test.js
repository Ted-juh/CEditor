// Locks the requested 36-feature Hostage completion audit to the source tree.
//
// Behavioral details live in the focused browser/native suites. This test protects the layer
// above them: every requested item must remain in the audit, must name implementation/UI/test
// evidence, and every native test routine cited by that body of work must actually be called by
// its executable. A dormant `void testThing()` is documentation, not evidence.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

const repoRoot = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', '..', '..');
const readRepo = (...parts) => readFileSync(path.join(repoRoot, ...parts), 'utf8');

const requestedFeatures = [
  'MIDI Looper',
  'Retrospective MIDI Capture',
  'Gesture Recorder',
  'Parameter Locks',
  'Modulation Matrix',
  'MIDI LFOs',
  'Envelope Generators',
  'MSEG Designer',
  'Random / Probability Modulators',
  'Smart Chorder',
  'Strummer',
  'Note Echo / MIDI Delay',
  'Scale / Key Engine',
  'Microtuning Manager',
  'MPE Transformer',
  'Velocity / Expression Designer',
  'Articulation Manager',
  'Pattern Variations',
  'Fill System',
  'Follow Actions',
  'Song / Scene Arranger',
  'MIDI Freeze / Bounce',
  'Preset Audition Engine',
  'Sound Comparison Mode',
  'Layer Voice Allocation',
  'Dynamic Layering',
  'Crossfading Layers',
  'Smart Transpose',
  'Humanizer',
  'Groove Templates',
  'Snapshot Automation',
  'Performance Recorder',
  'Instant Performance Replay',
  'Setlist Engine',
  'Plug-in Preloading',
  'Automatic Failover',
];

const nativeTestFiles = [
  ['CE', 'tests', 'InstrumentHostServiceTests.cpp'],
  ['CE', 'tests', 'PerformanceEngineTests.cpp'],
  ['CE', 'tests', 'RackHostTests.cpp'],
  ['CE', 'tests', 'RackModelTests.cpp'],
  ['CE', 'tests', 'PluginWorkerIsolationTests.cpp'],
];
