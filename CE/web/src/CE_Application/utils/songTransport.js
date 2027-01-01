/**
 * The song the transport buttons work on and where it is, in bars from its beginning.
 */
import { writable } from 'svelte/store';
import { totalBars } from './songSections.js';

/** The song whose page is open: its id, or '' when none is. */
export const songOnPage = writable('');

/** The section a bar falls in: { index, into }, `into` the bars since that section began. */
export function sectionAt(sections, bars) {
  let index = 0, into = Math.max(0, Number(bars) || 0);
  while (index + 1 < sections.length && into >= sections[index].bars) into -= sections[index++].bars;
  return { index, into };
}

/** What the buttons need to know: { songId, bars, loop, playing, cursor }. */
export function songPlace(performance, pageSongId = '') {
  const { arrangement, setlist } = performance;
  const song = setlist.items.find((item) => item.itemId === pageSongId)
    ?? setlist.items[setlist.currentIndex] ?? setlist.items.find((item) => item.sections.length) ?? null;
  const songId = song?.itemId ?? '';
  const sections = song ? song.sections : arrangement.items;
  return {
    songId, bars: totalBars(sections),
    loop: song ? song.sectionsLoop : arrangement.loop,
    playing: arrangement.playing && arrangement.songId === songId,
    cursor: arrangement.cursorSongId === songId ? arrangement.cursor : 0,
  };
}
