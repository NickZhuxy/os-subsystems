# RPC receive path and tail latency

## Hypothesis and safety checks

The [previous study](rpc-optimization.md) left one unsuccessful receive per
endpoint per request at depth 1. The ARM64 [assembly excerpts](../results/20270101T044736Z-tail-probes/original.log)
also showed a 16 KiB memset at both read sites. Only the prefix returned
by a successful recv is copied. Removing the initial fill saves work even
when a read returns just a header. No uninitialized suffix goes to the decoder.

At 11cd551, a short server read that ends on a frame boundary with a reply
queued can return to the write path immediately. Short reads do not imply
EOF. Level-triggered epoll reports remaining bytes or a half-close again.
An incomplete frame or a delayed reply without queued output takes the
original drain path. This shortcut would require review for edge triggering.

At cf93c1f, the client also skips the initial fill. When no pending ID or
partial response remains and the phase still needs more requests, it returns
to refill. At warmup and measurement boundaries it still probes the socket.
Neither change moves a timestamp, increases a budget, removes a timeout,
changes pipeline depth or disables response validation. The
[tests](../rpc/test.cpp) include backpressure, half-close, invalid replies,
empty payloads, exactly 16 KiB responses and maximum frames over 64 KiB.

| Probe at 256/1 | Server recv | Client recv | Server epoll_wait | Client epoll_wait |
| --- | ---: | ---: | ---: | ---: |
| [a53c914](../results/20270101T042807Z-validation/calls.log) | 281856 | 281600 | 7235 | 1607 |
| [Server only](../results/20270101T044736Z-tail-probes/server.log) | 141056 | 281600 | 48567 | 719 |
| [Both](../results/20270101T044736Z-tail-probes/both.log) | 141056 | 141312 | 3902 | 1352 |

These separate instrumented runs include 12,800 warmups and 128,000
measured requests. Client EAGAIN receives fell from 140,800 to 512, one per
connection at each phase boundary. The server went from 140,800 to zero.
Readiness batching varied substantially. Call counts alone cannot predict
tail latency. The compiler and syscall probes are excluded from timings.

## Paired measurements

Apple M4 with 16 GiB, Docker Linux 7.0.12-linuxkit ARM64, four CPU quota,
4 GiB memory, Clang 19.1.7 Release, loopback TCP. Each connection has a
64-byte payload, 50 warmups and 500 measured requests. Each study compares
against a fresh build of a53c914. Order alternates by pair. The original
driver and checker come from that revision. Each full matrix has 20 pairs
at 64/1 and 256/1 and five at each other setting. The first study uses
the same baseline client binary for both servers at depth 1. The second
builds identical client sources separately.

The server alone cut 256/1 p99 by 24.2% in the [first study](../results/20270101T044748Z-tail-server/summary.json)
but increased 64/1 p99 by 30.6%. In the [full matrix](../results/20270101T044825Z-tail-matrix/summary.json),
256/1 p99 rose 2.6%, 1024/1 p99 rose 44.8% and one 256/1 median reached
1.004 ms. The server alone did not deliver a reproducible reduction.

The [first two-endpoint matrix](../results/20270101T045048Z-tail-matrix/summary.json)
includes a possible overlap with the start of a separate probe build at
the end of rounds 19–20. The last baseline median reached 1.588 ms.
All samples remain in the analysis. The [repeat](../results/20270101T045205Z-tail-matrix/summary.json)
uses fd0790d with the same production code and no concurrent project build.

The following values are medians across runs at 256/1. Each column pair
covers 2,560,000 measured requests per endpoint version. Latencies use
microseconds. Intervals are paired bootstrap percent changes from 5,000
resamples. They describe variation within a study and do not account for
multiple comparisons, machine drift or selection of the implementation.

| Metric | First base → new | Change | Repeat base → new | Change | Repeat 95% interval |
| --- | ---: | ---: | ---: | ---: | ---: |
| p50_us | 575.896 → 503.062 | -12.6% | 555.438 → 462.208 | -16.8% | [-24.1, -12.0] |
| p90_us | 1027.146 → 823.167 | -19.9% | 911.000 → 758.750 | -16.7% | [-26.8, -4.8] |
| p95_us | 1265.104 → 1025.396 | -18.9% | 1043.479 → 869.125 | -16.7% | [-29.5, +5.2] |
| p99_us | 1876.938 → 1619.042 | -13.7% | 1658.208 → 1384.229 | -16.5% | [-48.7, +33.3] |
| p99.9_us | 4582.917 → 2520.979 | -45.0% | 2884.062 → 2181.438 | -24.4% | [-62.6, +27.4] |
| p100_us | 6420.438 → 3123.021 | -51.4% | 3717.438 → 2586.562 | -30.4% | [-66.5, +28.5] |
| throughput_rps | 343116.608 → 431764.671 | +25.8% | 406130.031 → 480687.432 | +18.4% | [+6.1, +33.8] |
| server_cpu_pct | 82.922 → 81.125 | -2.2% | 82.383 → 80.185 | -2.7% | [-4.4, -1.4] |
| client_cpu_pct | 94.130 → 93.667 | -0.5% | 94.250 → 93.802 | -0.5% | [-1.0, +0.3] |
| server_cpu_s | 0.413 → 0.328 | -20.6% | 0.351 → 0.298 | -15.3% | [-24.6, -6.0] |
| client_cpu_s | 0.455 → 0.378 | -16.9% | 0.402 → 0.358 | -11.0% | [-18.8, -3.2] |
| server_rss_kib | 3600.000 → 3592.000 | -0.2% | 3604.000 → 3592.000 | -0.3% | [-0.6, -0.2] |
| client_rss_kib | 7266.000 → 7260.000 | -0.1% | 7266.000 → 7260.000 | -0.1% | [-0.5, +0.0] |

CPU and peak RSS are process observations including setup and export.
The p100 row gives the median of run maxima. The following table also
reports the largest individual observations. No run was dropped.

| Study | Version | Range of p50 (µs) | Runs below 1 ms | Worst request (µs) |
| --- | --- | ---: | ---: | ---: |
| First | base | 400.041–1587.667 | 19/20 | 71858.584 |
| First | candidate | 395.708–1049.083 | 19/20 | 50230.625 |
| Repeat | base | 456.875–1264.666 | 19/20 | 32225.792 |
| Repeat | candidate | 384.667–827.250 | 20/20 | 19014.000 |

| Connections/depth | First p99 change | Repeat p99 change | Repeat p99.9 change | Repeat throughput change |
| --- | ---: | ---: | ---: | ---: |
| 64/1 | -22.4% | +5.5% | +16.7% | +12.7% |
| 64/4 | -6.7% | -14.0% | +13.0% | +15.7% |
| 256/1 | -13.7% | -16.5% | -24.4% | +18.4% |
| 256/4 | -0.1% | +17.5% | +25.4% | +0.8% |
| 1024/1 | -40.3% | +19.9% | -2.3% | -12.1% |
| 1024/4 | +7.3% | -58.6% | -52.8% | +53.7% |

At 256/1 the new p99 was lower in 15/20 pairs in the first matrix and
14/20 in the repeat. In the repeat it won 8/10 times when baseline ran
first and 6/10 when candidate ran first. Both p99 intervals include zero
(first −51.0% to +43.0%). One candidate run missed the median target in
the first matrix. Both matrices together recorded 39/40 medians under
1 ms for the new endpoints and 38/40 for the base. The candidate's
1.049 ms median occurred in round 13, before the possible build overlap.

Keep the combined change for fewer receives and lower median latency and
CPU time at the primary setting. The evidence does not establish a stable
tail improvement or a win at every load. In particular, repeat 1024/1
throughput and 256/4 tail latency warrant further measurement on a
dedicated Linux host. The smaller groups have just five pairs each.

Across all four comparisons, the checker validated 61,120,000 measured
requests with zero reported errors. Each response passed the client's
type, ID and payload checks. The offline checker independently checks
sample identity, counts, timing bounds and reported percentiles. It does
not receive a second copy of each payload.

## Replay

Use a full clone. The comparison script exports both revisions and creates
a new UTC result directory on each run. Run sequentially on an idle host.

```sh
make dev
sh scripts/tail_trials.sh 11cd551 server
sh scripts/tail_trials.sh 11cd551 matrix
sh scripts/tail_trials.sh cf93c1f matrix
sh scripts/tail_trials.sh fd0790d matrix
```

Run `python3 scripts/check_trials.py DIRECTORY` on each result directory
to check the compressed samples and regenerate the summary. To collect
separate ARM64 probes for any revision, set REV to its commit ID and run

```sh
mkdir -p work
tree=$(mktemp -d "$PWD/work/probe.XXXXXX")
git archive "$REV" -- rpc bench include scripts | tar xf - -C "$tree"
docker run --rm --cpus=4 --memory=4g -v "$tree:/src:ro" -w /src os-subsystems-dev:local sh -ec 'sh scripts/rpc_calls.sh'
docker run --rm --cpus=4 --memory=4g -v "$tree:/src:ro" -v "$PWD/scripts/rpc_assembly.sh:/asm.sh:ro" -w /src os-subsystems-dev:local sh /asm.sh
```
