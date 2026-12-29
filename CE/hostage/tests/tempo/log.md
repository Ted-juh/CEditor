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
