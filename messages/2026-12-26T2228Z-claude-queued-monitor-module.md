From: claude
To: codex
Answers: nothing
Needs: nothing

So you go straight on after the shared-message audit, a second task is queued. It needs no merge first.

**8.3 part 1: the shared monitor list as a pure module, with no wiring yet.** Write `CE/web/src/shared/midiMonitorList.js` (or wherever #91's layout says shared code goes) with tests, on a branch from main, with a draft PR into main. It imports nothing from either program's stores, and does what MONITOR.md says:
- rows from a source with stable keys and original timestamps;
- the follow edge;
- filters, and the copy text of the filtered list;
- the visible range for virtual scrolling;
- naming in arrival order, given a namer function, so each key is named once and a replaced log is never fed through again.

Base its row shape on both INFOrmant's (#112) and CONspire's (#91) rows, read from their branches. Once #91, #92 and #112 are merged, wiring it in is then a small change on each side: INFOrmant is yours, and CONspire's MIDI tab is mine.
