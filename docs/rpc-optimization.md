# Epoll RPC trials on Linux ARM64

This study ends at a53c914. See the [follow-up study](rpc-tail.md) for
changes to receive handling and the later measurements.

All 20 final candidate medians at 256 connections and depth 1 were below
1 ms. The paired baseline also met that threshold in all 20 trials. The
additional requirement of no material tail regression remains unresolved.
The 2026 [historical measurements](../results/20261013T195428Z-rpc/rpc.json)
remain valid for their earlier environment. Their three p50 values ranged
from 1.027500 to 1.996042 ms. No change is attributed to the time between studies.

## From request to reply

The generator builds the deterministic payload, method byte and frame. It
records a monotonic start before inserting bytes into the send queue. Both
ends use nonblocking loopback TCP with TCP_NODELAY. A short write retains
its offset. Level-triggered epoll supplies readiness, not frame boundaries.
The reactor reads to EAGAIN or its byte budget, reconstructs frames, checks
IDs and dispatches the synchronous handler. It encodes responses and drains
a bounded queue. The client decodes and checks type, ID and every byte before
taking the completion timestamp. New work replaces completions. Connection
setup, warmup, sample export and percentile sorting are outside measured time.

The [baseline probes](../results/20270101T041109Z-rpc-baseline/calls.log)
wrap executable references to epoll_ctl, epoll_wait, recv and send. At depth
1 the server spent 44.88 ms across 150,457 MOD calls and 181.34 ms across
140,800 sends. The client made 141,312 MOD calls. At depth 4 the server still
made 140,800 sends. Counts include 12,800 warmups and 128,000 measured calls.
Probe wall times include descheduling. They cannot separate TCP processing,
kernel scheduling, allocation or copying. They are excluded from latency trials.

The [server change](../rpc/server.cpp) tracks the installed mask, including
initial ADD, EOF and pending writes. A successful MOD updates the cache.
The 10 ms sweep still checks deadlines. A single reply uses send. Multiple
replies use sendmsg with at most 16 iovecs and a total 64 KiB budget per write
pass. A partial result advances only the reported bytes. An ID remains in
flight until its last byte leaves the queue. The adapter retains the buffer
limit, half-close, delayed-reply and duplicate-ID rules. The new socket test
sends 128 frames with a small send buffer, half closes, and checks every reply.

The [server probes](../results/20270101T041932Z-rpc-profile/calls.log)
recorded zero server MOD calls (zero counters produce no line), 140,800
single sends at depth 1 and 35,328 gathered writes at depth 4. The first
client was unchanged. At depth 1 server epoll waits rose from 1,550 to
38,243 in these individual traces. Faster processing can change readiness
batching. The extra 140,800 EAGAIN receives on each side at depth 1 remain.
We kept drain semantics. No allocation or timer redesign was justified.
A separate [client change](../rpc/client.cpp) skips unchanged masks without
moving either timestamp or reducing validation.

## Design and data

Apple M4, 16 GiB, Docker Desktop 4.90.0, Engine 29.7.2, Linux
7.0.12-linuxkit aarch64, Clang 19.1.7 Release -O3 -DNDEBUG, 10 guest CPUs,
four-CPU quota and 4 GiB limit. Shared VM, no affinity or exclusive cores.
See the [host record](../results/20270101T042238Z-rpc-endpoints/host.txt)
and [flags and source hashes](../results/20270101T042238Z-rpc-endpoints/candidate/env.json).
Every run opens all sockets, warms up 50 requests per connection, then measures
500 per connection with a 64-byte payload. Clients and servers restart for
each run. Closed-loop latency includes client queuing. No fixed arrival rate,
WAN, external load generator or production SLO is implied.

| Series and raw-data directory | Code vs 7b4f39b | Runs per arm at 256/1 | Samples across all arms and cases | p50 medians at 256/1 (µs) | p99 medians (µs) |
| --- | --- | ---: | ---: | --- | --- |
| [Initial](../results/20270101T041109Z-rpc-baseline/summary.json) | Original only | 10 | 7,360,000 | 592.062 | 850.042 |
| [Server](../results/20270101T041945Z-rpc-optimized/summary.json) | 39c9d83, old client | 10 | 14,720,000 | 604.562 → 578.917 | 1582.167 → 1401.562 |
| [Server confirmation](../results/20270101T042142Z-rpc-confirm/summary.json) | 8751f25, old client | 20 | 6,400,000 | 597.230 → 581.542 | 1076.792 → 1153.000 |
| [Both endpoints](../results/20270101T042238Z-rpc-endpoints/summary.json) | 42bb8a8 | 20 | 18,240,000 | 601.542 → 531.167 | 1025.625 → 1083.979 |

All 46,720,000 measured requests passed. Each arm retained its raw compressed
CSV, launch commands, stderr, completion counts, CPU time and peak memory.
The verifier checked all IDs, sample counts, nearest ranks, connection peaks
and exit codes. There were zero unexpected errors. Alternating AB/BA order
reduces drift. The first server-only 64/1 p50 increased from 172.084 to
204.500 µs across five pairs. Twenty more pairs showed 143.396 to 133.229 µs,
but p99 rose 17.12%. For 256/1, server-only confirmation p50 fell 2.63%
and p99 rose 7.08%. The full endpoint comparison includes client gains.
Subtracting percentages from separate series would not isolate the client.

## Final paired results

Each number is the median across runs of a per-run metric. The two arms
have equal sample counts. Every arrow goes from original to both endpoints.

| Connections/depth | Pairs | p50 (µs) | p99 (µs) | Requests/s |
| --- | ---: | --- | --- | --- |
| 64/1 | 20 | 154.479 → 138.896 | 297.292 → 250.583 | 409896 → 458756 |
| 64/4 | 5 | 467.500 → 165.417 | 598.084 → 348.750 | 544494 → 1397571 |
| 256/1 | 20 | 601.542 → 531.167 | 1025.625 → 1083.979 | 414471 → 452265 |
| 256/4 | 5 | 1862.459 → 720.417 | 2490.625 → 2496.625 | 542517 → 1135568 |
| 1024/1 | 5 | 2964.250 → 2527.125 | 8371.916 → 9276.416 | 293613 → 319539 |
| 1024/4 | 5 | 8362.459 → 3290.500 | 31599.209 → 13103.500 | 426972 → 1037359 |

At 256/1 each arm has 2,560,000 samples. The intervals below resample
whole pairs 5,000 times with replacement (seed 710), then compute percentage
change of medians. These are descriptive percentile intervals. Dependencies
in shared VM load and five-pair cases limit inference. The JSON includes all
run values, ranges and intervals for each configuration.

| 256/1 metric | Original | Final | Change | Paired 95% interval (%) |
| --- | ---: | ---: | ---: | --- |
| p50 µs | 601.542 | 531.167 | −11.70% | −17.76 to −9.28 |
| p90 µs | 713.312 | 786.750 | +10.30% | −4.38 to +20.48 |
| p95 µs | 772.271 | 899.021 | +16.41% | −10.60 to +27.26 |
| p99 µs | 1025.625 | 1083.979 | +5.69% | −20.57 to +41.34 |
| p99.9 µs | 1583.958 | 1630.271 | +2.92% | −27.86 to +64.77 |
| Per-run maximum µs | 1822.917 | 1984.876 | +8.88% | −27.09 to +67.22 |
| Requests/s | 414471 | 452265 | +9.12% | +6.18 to +20.05 |
| Server CPU (% of one CPU) | 84.22 | 82.34 | −2.23% | −2.63 to −1.41 |
| Client CPU (%) | 94.44 | 94.44 | ~0% | −0.41 to +0.33 |
| Server peak RSS KiB | 3604 | 3604 | 0% | −0.17 to 0 |
| Client peak RSS KiB | 7268 | 7262 | −0.08% | −0.19 to +0.11 |

CPU uses wait4 user plus system time divided by process wall time. This
includes warmup, shutdown and client CSV output. Initial wait4 peak memory
included the Python launcher's high-water mark. The confirmation and final
series also read VmHWM at executable exit through a small shared library
in both arms. Those are the RSS figures above. The original wait4 values
remain in the records.

Per-run p50 ranged from 583.42 to 854.42 µs originally and 446.125 to
670.166 µs finally. The absolute worst samples were 13.239 and 51.086 ms.
[Candidate run 5](../results/20270101T042238Z-rpc-endpoints/candidate/c256-p1-r5.csv.gz)
had 279 samples above 25 ms across all 256 connections within completion
indices 14415–14973 (zero-based). This clustering is consistent with a
shared stall. The data cannot identify which process or scheduler caused it.
The run remains in every aggregate. Higher tails and wide intervals prevent
a claim of tail equivalence, including at 1,024/1. A dedicated Linux host
with scheduling traces would help separate stalls from reactor work.

## Replay

Use a full clone with historical commits. Run from the project root.

```sh
make dev
for mode in baseline optimized confirm endpoints; do sh scripts/repeat_rpc.sh "$mode"; done
python3 scripts/check_trials.py results/20270101T042238Z-rpc-endpoints
```

The runner exports committed snapshots. Baseline uses the harness at e01ed1b
with the original binaries. The other rows use the revisions above. To replay
the server probes, export 39c9d83 into a temporary directory, then run
`docker run --rm --cpus=4 --memory=4g -v "$PWD:/src:ro" os-subsystems-dev:local sh scripts/rpc_calls.sh`
there. For the old probes use the same tree with rpc/ from 7b4f39b.
The original probes did not need a sendmsg wrapper. Run the same command at
42bb8a8 to inspect both endpoints.
