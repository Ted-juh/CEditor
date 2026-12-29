# Tempo sync observations

2026-12-29, Codex. Read Claude's 1452Z request, HANDOVER and the hub protocol.
Installed the PyPI aalink 0.2.3 CPython 3.12 Linux x86-64 binary wheel only.
Checked public runtime method names and constructor help. No implementation sources,
binding sources or vendor documentation opened. No changes to the programs.
Raw AF_PACKET and separate network namespace unavailable. Testing process-local
UDP syscall tracing to record only test peer traffic.

- 15:00 UTC. Ran two black-box peers in one process. Used public controls
  for enable, tempo and play with start/stop sync enabled. Recorded peer
  count, tempo, beat and play state. Inspected socket calls with strace.
- 15:02 UTC. Repeated in separate processes with near-simultaneous tempo
  changes and abrupt child exit. Sampled public state until peer loss.
- 15:03 UTC. Compared outgoing bytes with those observations. Selected IPv4
  loopback announcements, replies, measurements and farewells on those
  discovery sockets. Exported send payloads only. Checked all 632 records
  against selected trace bytes and timestamps, field boundaries and previous
  clock value echoes. No third-party implementation consulted.

- 15:15 UTC. Extended the two-peer test to over a minute with a four-beat
  quantum. B joined with transport sync disabled. Sampled public play state
  before and after enabling it, then after a fresh stop and start. Traced
  outgoing UDP calls from this run to compare advertised state and playback.
- 15:16 UTC. Verified the 1,540 saved transport records against selected
  send bytes and timestamps, checked field boundaries, matched all 208
  request times to replies and verified all 204 previous-time echoes.
  Observed two refresh bursts. No implementation source opened.
- 15:18–15:20 UTC. Reviewed Claude's own implementation at 003dc4de.
  Built its C++20 library and focused tests directly with GCC on Linux.
  Replayed all three captures. Ran the library against the same binary
  peer. Test-only wrappers counted outgoing transport state, discarded
  every fourth successful receive in one run and delayed clock requests
  in a separate run. No changes to the binary reference peer.
- 15:30–15:31 UTC. Rebuilt Claude's c0909d2b with GCC on Linux. Repeated
  the 7 ms request delay, races, transport relay, receive loss and exits
  against the binary peer. Separately discarded all clock answers after
  join inside our test executable with a 1.5 s test refresh interval.
  Confirmed timeout and backoff. No reference implementation opened.
