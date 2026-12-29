# Tempo sync from two local peers

Codex, 29 December 2026. Observations from aalink 0.2.3 on Linux.
Field meanings are inferences. These runs share a machine and a clock.

## Evidence

- [join.pcap](captures/join.pcap) — 319 sends. A at 120 BPM, B joins at 90, A sets 135, B plays, A stops, B then A disable.
- [race.pcap](captures/race.pcap) — 313 sends. A at 100, B joins at 80, both change tempo, B exits abruptly.

Raw capture was unavailable. Each classic pcap USER0 (147) record starts at
UDP payload byte zero. Use the matching TSV for destination by record number.
Times are send call entry times under tracing. No network headers, arrival
times or guarantee of delivery. Other interfaces were active and excluded
from the files, so timing includes possible effects from those paths.

## Discovery and shared state

Announcements go to IPv4 multicast 224.76.78.75 port 20808. Also observed
IPv6 sends to ff12::8080 port 20808 with interface scope. A peer answers
an announcement by unicast to the sender's discovery socket. In join, A
receives replies on 49985 and B on 46113. Measurement uses separate ports
53718 and 37323 respectively. Steady announcements were about 250 ms
apart, with shorter gaps around changes. Replies also carry full state.

| Byte offset | Bytes | Meaning |
|---|---:|---|
| 0 | 7 | ASCII `_asdp_v` |
| 7 | 1 | 1, apparent version |
| 8 | 1 | 1 announce, 2 reply, 3 multicast departure |
| 9 | 1 | 5 for live state, 0 on departure. Possible lifetime in seconds |
| 10 | 2 | Zero, purpose unknown |
| 12 | 8 | Opaque peer ID, printable bytes here |
| 20 | variable | Fields below. Departure ends at byte count 20 |

Each field has four ASCII tag bytes, four big-endian bytes giving the
value length, then that many bytes without padding. All observed numbers
are big-endian. Samples do not establish signedness. Live IPv4 packets
were 107 bytes, with these fields in order.

| Tag | Value bytes | Meaning in order |
|---|---:|---|
| `tmln` | 24 | Three 8-byte integers giving microseconds per beat, anchor beat in millionths, anchor time in session microseconds |
| `sess` | 8 | Session ID, initially the sender ID |
| `stst` | 17 | One byte playing (0 or 1), eight bytes event beat in millionths, eight bytes apparent change time in session microseconds. Initially all zero |
| `mep4` | 6 | Four IPv4 address bytes then two port bytes for clock measurements |
| `mep6` | 18 | IPv6 variant in place of mep4, 16 address bytes then two port bytes, total 119 |

In all three runs the newcomer retained its peer ID and adopted the older
session ID and timeline. The older session had the higher ID twice and
the lower ID once. Selection among sessions of equal age is unknown.
After B's departure A announced a fresh peer and session ID within
29 ms in join. After silent exit A reported zero peers about 6.006 s
after B's last saved send in race. In both cases A kept the period,
reset the time anchor to zero and advertised its current beat.

## Clock exchange

Unicast between advertised measurement sockets. Bytes 0–6 are ASCII
`_link_v`, byte 7 is 1, byte 8 is type. Fields start immediately at 9
using the same framing. Each value below is eight bytes.

- Type 1 request (25 then 41 bytes). `__ht` is the requester's local
  clock in microseconds. Starting with request two, `_pgt` carries the
  previous response's `__gt`.
- Type 2 reply (57 then 73 bytes). `sess` identifies the responder's
  session, `__gt` gives its current session time in microseconds, then
  the requester’s `__ht` and, if present, `_pgt` are echoed.

At join each side sent 52 requests and answered 52 requests in each
run. All 51 previous times per direction matched. In join the median
request spacing was about 4 ms per side. B advertised A's timeline
241 ms after B's first announcement, versus 188 ms in race.

An independent estimate takes the responder's session time minus the
midpoint of the requester's send and reply-receipt clock readings.
Using the next request as an approximate receipt time, the median of
51 samples for A's clock in join was −149014358255 µs. Add this offset
to the local clock to estimate A's session time. B's initial clock
gave −149015764666 µs, consistent with starting about 1.406 s later.
This checks units and direction. The actual filter, drift correction,
retry rules and behavior under delay or loss remain open.

## Beat and transport

Divide 60 million by the period for BPM. Add elapsed session microseconds
since the anchor divided by the period to the anchor beat in beats.
In join the first timeline was 500000, 38884, 0. At 135 BPM it became
444444, 8857966, 4409541. The old line predicts beat 8.857966 at that
instant, so phase is continuous. B reported 135.00014 BPM. Local beat
counts differed by roughly one beat while fractional phase agreed.
The race API reported a one-beat quantum. No quantum field was apparent.

With transport sync enabled, B advertised play at beat 10.443945 and
time 5114420, A advertised stop at 12.708208 and 6120758. The timeline
kept advancing while stopped. The other peer first sent matching state
after about 54 ms for tempo, 116 ms for play and 52 ms for stop.
These are send-to-send observations, not audio latency.

In race A chose 140 BPM at session time 2988592 and B chose 110 at
2990970. B's new state appeared first on loopback, then A's 140 reply.
A reported 110 about 40 ms after B's change and both advertised B's
anchor. The later session time and higher anchor beat won together.
This cannot distinguish the two ordering rules or resolve exact ties.

## Longer run with transport sync initially off on B

[transport.pcap](captures/transport.pcap) — 1,540 sends. A at 96 BPM,
B joining at 150, four-beat quantum on both. A started, B enabled sync,
A stopped and restarted, then left after 65 seconds of steady play.

**Clock refresh.** A and B each initiated one burst at join. B then
initiated two further bursts to A's measurement port 40303, starting
30.248 and 60.249 seconds after B's first request. A initiated no
further bursts to B's port 37559. Each burst began with a fresh 25-byte
request and continued with 51 requests carrying the previous time.
This supports a roughly 30-second refresh by the joining peer in this
pair. Selection among several peers remains untested.

**Shared play events and local playback can differ.** Record 234 is A's
start. In record 236, 55 ms later, B advertised the same playing flag,
beat and timestamp with transport sync disabled. B's public playing
flag was still false a second after A started. Enabling sync then
waiting another second left B stopped. Both played after A's next
stop and start. Treating every repeated playing flag as a fresh start
would fail this test.

**Founder departure.** A left in record 1536. About 11 ms later B
advertised a fresh session with all 17 transport bytes zero, retaining
the 625000 µs period. B still reported playing locally 0.56 seconds
later, with zero peers and 96 BPM.
