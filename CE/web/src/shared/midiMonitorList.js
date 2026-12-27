// Inputs are INFOrmant's numbered rows or CONspire's reconciled log events.
// Feed the full live window oldest first, before pause, search or display order.
// Use a separate reader per source, and start a new one when its IDs restart.

const present = value => value !== undefined && value !== null && value !== '';

function displayTime(stamp) {
  if (typeof stamp === 'number') return (stamp / 1000).toFixed(3) + ' s';
  const match = /T(\d\d:\d\d:\d\d)(\.\d{1,3})?/.exec(stamp ?? '');
  return match ? match[1] + (match[2] ?? '.000').padEnd(4, '0') : stamp ?? '';
}

function nameIncoming(event, nameOf) {
  if (!nameOf || event.direction === 'out' || event.parameter || event.plumbing) return null;
  const parts = String(event.hex ?? '').trim().split(/\s+/);
  if (!parts.every(part => /^[0-9a-f]{2}$/i.test(part))) return null;
  if (event.length && Number(event.length) !== parts.length) return null;
  const bytes = parts.map(part => Number.parseInt(part, 16));
  if (bytes[0] === 0xf0 && bytes.at(-1) !== 0xf7) return null;
  return nameOf(bytes, event.port ?? event.deviceRole, event);
}

function rowOf(event, key, named) {
  const timestamp = event.timestamp ?? event.t;
  const parameter = named?.name
    ? [named.name, named.value].filter(present).join(' = ')
    : event.parameter ?? '';
  return {
    ...event, key, timestamp, time: displayTime(timestamp),
    direction: event.direction ?? 'in',
    device: event.deviceRole ?? event.portName ?? String(event.port ?? ''),
    type: event.messageType ?? event.kind ?? '',
    detail: event.semantic ?? event.detail ?? '',
    parameter, plumbing: Boolean(named?.plumbing ?? event.plumbing),
    failed: /error|fail|not sent/i.test(event.status ?? ''),
  };
}

/**
 * nameOf(bytes, portOrRole, event) can dispatch to the source's per-input reader.
 * Keep only the last window. The running number also prevents replay of older
 * events that a full refresh brings back after they have left the window.
 * Legacy events without numbers need #91's stable monitorKey from the reconciler.
 */
export function createMonitorRows(nameOf) {
  let previous = new Map();
  let newest = -Infinity;
  const legacyKeys = new Set();
  return events => {
    const next = new Map();
    for (const event of events) {
      const sequence = event.number ?? event.eventId;
      const key = event.monitorKey ?? sequence;
      if (key == null) throw new TypeError('A monitor row needs a stable key');
      if (next.has(key)) continue;
      let row = previous.get(key);
      if (!row) {
        const numbered = present(sequence) && Number.isFinite(Number(sequence));
        const fresh = numbered ? Number(sequence) > newest : !legacyKeys.has(key);
        row = rowOf(event, key, fresh ? nameIncoming(event, nameOf) : null);
        if (numbered && fresh) newest = Number(sequence);
        if (!numbered) legacyKeys.add(key);
      }
      next.set(key, row);
    }
    previous = next;
    return [...next.values()];
  };
}

function line(row) {
  return [row.time, row.direction, row.device, row.channel, row.type, row.detail,
    row.parameter, row.hex, row.status].filter(present).join('  ');
}

// Copy the entire filtered result in display order, before taking a viewport slice.
export function monitorCopyText(rows) {
  return rows.map(line).join('\n');
}

export function filterMonitorRows(rows, { direction, device, type, failuresOnly, search = '', newestFirst } = {}) {
  const needle = search.trim().toLowerCase();
  const selected = rows.filter(row =>
    (!direction || row.direction === direction) && (!device || row.device === device)
    && (!type || row.type === type) && (!failuresOnly || row.failed)
    && (!needle || line(row).toLowerCase().includes(needle)));
  return newestFirst ? selected.reverse() : selected;
}

// Both edges are measured from the viewport before new rows arrive.
export function atFollowEdge({ scrollTop, clientHeight, scrollHeight }, newestFirst = false, tolerance = 8) {
  return (newestFirst ? scrollTop : scrollHeight - clientHeight - scrollTop) <= tolerance;
}

// Half-open range, with spacer heights in pixels. Clamp stale scroll positions
// after filtering, and include both partially visible rows.
export function monitorRange(count, { scrollTop, clientHeight }, rowHeight, overscan = 4) {
  if (!(rowHeight > 0)) throw new RangeError('A monitor row needs a positive height');
  const top = Math.max(0, Math.min(scrollTop, count * rowHeight - clientHeight));
  const start = Math.max(0, Math.floor(top / rowHeight) - overscan);
  const end = Math.min(count, Math.ceil((top + clientHeight) / rowHeight) + overscan);
  return { start, end, before: start * rowHeight, after: (count - end) * rowHeight };
}
