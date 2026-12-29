# Tempo sync: the clean-room record

HoSTage's tempo sync (`CE/hostage/src/sync/`) is our own code. It talks to Link apps on the local
network, and none of it comes from Ableton's Link source or any binding of it.

- `link-protocol.md`: Codex's description of the protocol, worked out on 2026-12-29 from
  captured packets and a Link peer run only as a black box (the `aalink` wheel, called through
  its public functions). Claude wrote `src/sync/` from this description and the captures alone.
- `log.md`: what Codex ran and looked at to write it. No Link source was opened.
- `join.pcap`, `race.pcap` and their `.tsv` listings: the captures. `HoSTageTempoWireTests`
  decodes every packet in them and encodes each one back to the same bytes.

The originals are under `CLEAN-ROOM/` on the `hub` branch.
