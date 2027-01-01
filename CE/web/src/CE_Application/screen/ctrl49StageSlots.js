import { graphicBands } from './graphicEq.js';
import { readLayersPayload, readSoundcheckPayload, readDiscoverPayload, readCuePayload, readChangesPayload,
  readChannelPayload, readMetersPayload, readLivePayload, readRackStateExtension, ARP_MODE_NAMES } from './ctrl49Payloads.js';
const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
const noteName = n => NOTE_NAMES[n % 12] + (Math.floor(n / 12) - 1);
export function stageSlots({ pageKind, call, payload, labels = [], values = [] }) {
    if (pageKind === 'performance' || pageKind === 'browse') {
      const texts = readRackStateExtension(values)?.texts;
      let at = 1 + (labels[0] ?? 0);
      return Array.from({ length: 8 }, (_, i) => {
        const n = labels[at++] ?? 0;
        const label = String.fromCharCode(...labels.slice(at, at + n));
        at += n;
        return {label, text: texts?.[i] || String(values[1+i] ?? 0), unused: !label};
      });
    }
    const unused = { label: '', text: '', unused: true };
    if (pageKind === 'help' || pageKind === 'chooser') return Array.from({ length: 8 }, () => unused);
    if (call === 'set_graphic_eq')
      return Array.from({length:8},(_,i) => ({
        label:(graphicBands[payload[13]||8][(payload[14]||0)*8+i]??'')+' Hz', text:((payload[5+i]-24)/2).toFixed(1)+' dB', unused:!!payload[4] || i>=(payload[13]||8)
      }));
    if (['eq','practice','lineCheck','chain','groove','beatbox','steps','duck','samples','keys','energy','line','drums','kit','pattern'].includes(pageKind)) {
      let at = 1 + (payload[0] ?? 0);
      const fields = Array.from({length:8}, () => {
        const length = payload[at++] ?? 0;
        const value = String.fromCharCode(...payload.slice(at,at+length));
        at += length;
        return value;
      });
      if (pageKind==='lineCheck') {
        const slots = [['Connection',0],['Level',4],['Clip',5]];
        return fields.map((_,i)=>slots[i]?{label:slots[i][0],text:fields[slots[i][1]],unused:false}:unused);
      }
      return fields.map((text,i)=>{
        if (pageKind==='practice') {
          const label=['Tempo','Loop from','Loop to','Count-in','Rig level'][i];
          return label ? {label,text,unused:false} : unused;
        }
        const [label,value]=text.split('|');
        return {label,text:value ?? '',unused:!label};
      });
    }
    if (pageKind === 'presets' || pageKind === 'rack') return Array.from({ length: 8 }, () => unused);
    if (pageKind === 'layers') {
      const view = readLayersPayload(payload);
      const part = view.parts.find((p) => p.index === view.focused);
      if (!part) return Array.from({ length: 8 }, () => unused);
      const sign = (n) => (n > 0 ? `+${n}` : String(n));
      return [
        { label: 'Part', text: part.name || `Part ${part.index + 1}` },
        { label: 'Lowest key', text: noteName(part.keyLow) },
        { label: 'Highest key', text: noteName(part.keyHigh) },
        { label: 'Transpose', text: sign(part.transpose) },
        { label: 'Lowest velocity', text: String(part.velocityLow) },
        { label: 'Highest velocity', text: String(part.velocityHigh) },
        unused, unused,
      ];
    }
    if (pageKind === 'live') {
      const view = readLivePayload(payload);
      // The cursor walks all sixteen places; past the end of a shorter lane there is no step to turn.
      const step = view.steps[view.cursor];
      const rates = { 1: '1/4', 2: '1/8', 3: '1/8T', 4: '1/16', 6: '1/16T', 8: '1/32', 12: '1/32T', 16: '1/64' };
      const sign = (n) => (n > 0 ? `+${n}` : String(n));
      const off = view.zones.length === 0;
      return [
        { label: 'Step', text: `${view.cursor + 1} / ${view.steps.length}`, unused: off },
        { label: 'Velocity', text: !step ? '–' : step.velocity === 0 ? 'Rest' : String(step.velocity), unused: off || !step },
        { label: 'Octave', text: step ? sign(step.octave) : '–', unused: off || !step },
        { label: 'Ratchet', text: step ? `x${step.ratchet}` : '–', unused: off || !step },
        { label: 'Chance', text: step ? `${step.chance}%` : '–', unused: off || !step },
        { label: 'Gate', text: `${view.gate}%`, unused: off },
        { label: 'Rate', text: rates[view.stepsPerBeat] ?? `${view.stepsPerBeat} a beat`, unused: off },
        { label: 'Mode', text: view.arpOn ? (ARP_MODE_NAMES[view.mode] ?? '?') : 'Off', unused: off },
      ];
    }
    if (call === 'set_feedback') return Array(8).fill(unused);
    if (call === 'set_channel') return readChannelPayload(payload).slots.map(s=>({
      label:s.label, text:s.hz ? s.text + ' · '+s.hz+' Hz' : s.text
    }));
    if (pageKind === 'meters') {
      const view = readMetersPayload(payload);
      return Array.from({length:8}, (_, i) => {
        const strip = view.strips[i];
        if (!strip || strip.kind > 0) return unused;
        const pan = strip.pan ?? 0;
        return { label: strip.name, text: pan === 0 ? 'Centre' : (pan < 0 ? 'L' : 'R') + Math.round(Math.abs(pan) * 100) };
      });
    }
    if (pageKind === 'changes') {
      const view = readChangesPayload(payload);
      if (view.state === 'problem') return Array.from({ length: 8 }, () => unused);
      return [
        { label: 'Listen', text: view.listen >= 100 ? 'Now' : view.listen === 0 ? 'The save' : `${view.listen}% of the way` },
        { label: 'Change', text: view.count ? `${view.selected + 1} / ${view.count}` : 'Nothing changed', unused: !view.count },
        { label: 'Put back', text: view.putBack ? `${view.putBack} put back` : 'Turn to put back', unused: !view.count && !view.putBack },
        { label: 'Walk back', text: `Save ${view.back + 1} of ${view.saves}`, unused: view.saves < 2 },
        unused, unused, unused, unused,
      ];
    }
    if (pageKind === 'cue') {
      const view = readCuePayload(payload);
      const text = view.pickedSong ? `Go to ${view.pickedSong}`
        : view.current >= 0 ? `On stage: ${view.current + 1} / ${view.songs}` : view.songs ? 'Nothing on stage' : 'No setlist';
      return [{ label: 'Pick a song', text, unused: view.songs === 0 },
        { label: 'Pick a section', text: view.pickedSection ? `Go to ${view.pickedSection}` : view.section || 'Turn to pick one' }, unused, unused, unused, unused, unused, unused];
    }
    if (pageKind === 'discover') {
      const view = readDiscoverPayload(payload);
      const sound = view.sounds.find((s) => s.index === view.selected);
      const none = view.state !== 'suggestions' || !sound;
      return [
        { label: 'Pick', text: none ? 'Nothing to pick' : `${view.selected + 1} / ${view.count}` },
        { label: 'Reach', text: 'Eight further', unused: none },
        { label: 'Kind', text: view.kind ? view.kind[0] + view.kind.slice(1).toLowerCase() : 'Every kind' },
        { label: 'Keep', text: none ? '' : sound.kept ? 'Kept' : 'Not kept', unused: none },
        unused, unused, unused, unused,
      ];
    }
    const view = readSoundcheckPayload(payload);
    return [
      { label: 'Song', text: view.count ? `${view.selected + 1} / ${view.count}` : 'No songs' },
      unused, unused, unused, unused, unused, unused,
      { label: 'Check again',
        text: !view.count ? 'Nothing to check' : view.unchecked ? `${view.unchecked} not checked` : 'Checked' },
    ];
  }

