# RPC allocation and run-to-run stability

The [receive study](rpc-tail.md) left variable tails despite fewer calls.
The next question was whether per-request temporary storage was responsible.
All six matrices use the endpoint code at afe0f9c as the control. Two runs
test 10ca5a2, two test b7cd359 and two test b3c88ed. Production measurements have no
allocation probe. The workload, limits, timer placement and response checks
are unchanged. The same harness and checker run from the control tree.

## Mechanism

The first experimental change decodes a span into the receive buffer. Synchronous dispatch
and validation finish before erasing the bytes. Delayed replies own their
encoded bytes. The public owning decoder still copies. The client reuses
request and wire storage within one load loop, records start before inserting
into the output queue and checks the length and every response byte before
recording completion. An independent handler checks the wire payload through
300 IDs. The reordered completion test exercises refills and rejects a
same-length reply with a wrong final byte.

The second experimental change stores timestamps in a reusable vector with swap removal.
Lookup is linear in outstanding requests per connection, capped at 256.
This can be costly at large depths. Only depths 1 and 4 were benchmarked.
The server keeps the first outstanding ID inline, with a hash set for
multiplexing. ID zero is invalid on the wire. After the inline reply leaves,
new IDs still go through the set while it has entries to prevent duplicates.
Short writes retain the ID until completion.

The third candidate restores the control client source, including the
owning decoder interface, payload generation and timestamp table. The
server still uses borrowed input and inline ID storage. The shared
protocol implementation now builds owning results from the view. The
matrix builds both endpoint binaries for each variant. A separate
confirmation reuses one control client binary for both servers.

## Diagnostic counts

The [probe](../bench/rpc_alloc.cpp) wraps executable references to scalar
operator new. It includes setup, warmup and export. It cannot count every
allocator internal to shared libraries. The figures below include 140,800
requests at 256/1. No elapsed time from this probe is used as a benchmark.

| Probe | Client calls | Server calls | Combined |
| --- | ---: | ---: | ---: |
| [Control](../results/20270101T055522Z-alloc/base.log) | 986,380 | 576,521 | 1,562,901 |
| [Borrowed decode and scratch](../results/20270101T055522Z-alloc/new.log) | 141,582 | 435,721 | 577,303 |
| [With ID storage](../results/20270101T055522Z-alloc/ids.log) | 782 | 294,665 | 295,447 |
| [Control client source](../results/20270101T055522Z-alloc/isolated.log) | 986,380 | 294,665 | 1,281,045 |

For the control probe the tree was 5aac4c5, whose RPC sources match
afe0f9c. The diagnostic wrappers were added for both variants.

## Method

Apple M4, 16 GiB host, ARM64 Linux Docker VM, Clang 19 Release, four CPU
quota and 4 GiB memory. The loopback payload is 64 bytes. Each connection
sends 50 warmups and 500 timed requests. Order alternates by pair. Each
matrix has 18,240,000 measured requests and 120 processes per role. The
checker reconstructs percentiles from compressed samples and verifies unique
IDs, counts, throughput and zero reported errors. All trial groups remain
in the report, including slow trials and regressions.

Each row compares the medians of the per-run p99 values. MAD is the median
absolute deviation about that median across runs. A win means lower p99
within the same pair. The 95% intervals resample pairs 5,000 times and
refer to the percentage change in median p99, not MAD. Changes between
studies can reflect scheduling on the shared host. No causal inference
about OS scheduling follows from these timings. Five-pair cells are
exploratory. The summaries include p50 through p100, CPU and peak RSS.

## Decision

Keep the RPC production sources from afe0f9c. The earlier epoll and receive
optimizations relative to main remain. All three follow-up designs reduced
allocation counts, yet none reduced p99 dispersion in both primary matrices.
The first two matrices below use 10ca5a2, the next two b7cd359 and the last
two b3c88ed. A seventh study tests b3c88ed against a fixed client binary at
depth 1. Together the seven studies contain 115,840,000 measured requests
and zero reported errors. The per-matrix original and candidate summaries
are linked below. These experimental commits are retained for replay.

At 256/1, b7cd359 won 27 of 40 pairs, but its p99 MAD rose from 83.5 to
152.9 µs and from 67.3 to 119.6 µs. Its repeat p99.9 increased by 15.8%.
For b3c88ed the fixed-client comparison lowered median p99 by 1.9% and MAD
by 13.3%, yet the worst run p99 increased from 3.642 to 15.547 ms.
The paired p99 intervals all include zero. A favorable sample median alone
does not establish stable tail behavior.

In the first b3c88ed matrix, 256/1 candidate run 13 reached a p99 of
19.185 ms. Its paired control had 1.007 ms. Among 128,000 candidate samples,
2,011 took at least 10 ms. They affected all 256 connections in 11 groups
of consecutive completions, the longest spanning 389. This rules out a
single slow connection as the sole source. Completion order cannot locate
a pause in a particular process, host or kernel. A scheduler trace
synchronized with client and reactor progress would help isolate the cause.
The threshold here is for diagnosis only. No samples are excluded.

```sh
python3 scripts/latency_bursts.py results/20270101T060159Z-tail-matrix/candidate/c256-p1-r13.csv.gz 10000
```

### [20270101T055616Z-tail-matrix](../results/20270101T055616Z-tail-matrix/summary.json)

| Load | p99 (µs) | Change | p99 MAD (µs) | p99 wins | p99.9 change | Throughput change |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 64/1 | 233.5 → 199.3 | -14.6% | 63.0 → 35.2 | 14/20 | -40.7% | +3.0% |
| 64/4 | 296.0 → 289.3 | -2.3% | 14.2 → 18.3 | 4/5 | +9.9% | +5.5% |
| 256/1 | 940.7 → 963.6 | +2.4% | 142.9 → 213.8 | 11/20 | +1.9% | -0.1% |
| 256/4 | 1140.7 → 1070.2 | -6.2% | 16.9 → 20.5 | 4/5 | -1.2% | +6.7% |
| 1024/1 | 3382.5 → 5114.8 | +51.2% | 271.1 → 535.7 | 2/5 | +23.4% | -5.3% |
| 1024/4 | 7166.0 → 4917.7 | -31.4% | 1832.8 → 808.0 | 4/5 | -20.6% | +17.0% |

At 256/1 the paired p99 interval is [-28.9%, +35.2%].
The base had 20/20 medians below 1 ms and a worst run p99 of 7.872 ms.
The candidate had 20/20 medians below 1 ms and a worst run p99 of 2.974 ms.

### [20270101T055715Z-tail-matrix](../results/20270101T055715Z-tail-matrix/summary.json)

| Load | p99 (µs) | Change | p99 MAD (µs) | p99 wins | p99.9 change | Throughput change |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 64/1 | 207.0 → 234.9 | +13.5% | 61.1 → 66.0 | 11/20 | +20.7% | -0.7% |
| 64/4 | 294.6 → 231.1 | -21.6% | 18.0 → 13.8 | 4/5 | -6.2% | +10.4% |
| 256/1 | 858.1 → 784.8 | -8.5% | 74.5 → 133.4 | 15/20 | -3.9% | +2.6% |
| 256/4 | 1130.5 → 1092.0 | -3.4% | 13.0 → 62.5 | 4/5 | -3.7% | +7.6% |
| 1024/1 | 3517.0 → 4060.1 | +15.4% | 371.0 → 460.0 | 3/5 | +35.6% | +0.4% |
| 1024/4 | 4160.0 → 4266.0 | +2.5% | 894.2 → 890.2 | 3/5 | +4.3% | -0.4% |

At 256/1 the paired p99 interval is [-22.4%, +4.5%].
The base had 20/20 medians below 1 ms and a worst run p99 of 2.698 ms.
The candidate had 20/20 medians below 1 ms and a worst run p99 of 1.307 ms.

### [20270101T055838Z-tail-matrix](../results/20270101T055838Z-tail-matrix/summary.json)

| Load | p99 (µs) | Change | p99 MAD (µs) | p99 wins | p99.9 change | Throughput change |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 64/1 | 169.7 → 176.0 | +3.7% | 23.0 → 17.2 | 9/20 | -1.3% | +0.4% |
| 64/4 | 315.7 → 200.0 | -36.6% | 30.8 → 23.8 | 4/5 | -43.3% | +20.4% |
| 256/1 | 860.9 → 667.8 | -22.4% | 83.5 → 152.9 | 14/20 | -8.9% | +3.8% |
| 256/4 | 1124.9 → 1478.8 | +31.5% | 45.6 → 345.4 | 2/5 | +31.0% | +5.6% |
| 1024/1 | 4504.4 → 3246.0 | -27.9% | 1441.4 → 317.2 | 3/5 | -49.1% | +2.8% |
| 1024/4 | 3224.6 → 3126.7 | -3.0% | 238.8 → 452.8 | 3/5 | -10.1% | +10.0% |

At 256/1 the paired p99 interval is [-31.8%, +7.2%].
The base had 20/20 medians below 1 ms and a worst run p99 of 1.720 ms.
The candidate had 20/20 medians below 1 ms and a worst run p99 of 1.994 ms.

### [20270101T055931Z-tail-matrix](../results/20270101T055931Z-tail-matrix/summary.json)

| Load | p99 (µs) | Change | p99 MAD (µs) | p99 wins | p99.9 change | Throughput change |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 64/1 | 191.3 → 185.2 | -3.1% | 27.8 → 16.5 | 9/20 | -26.9% | +1.3% |
| 64/4 | 277.5 → 180.0 | -35.2% | 6.9 → 2.8 | 5/5 | -38.5% | +9.4% |
| 256/1 | 809.0 → 838.4 | +3.6% | 67.3 → 119.6 | 13/20 | +15.8% | -2.7% |
| 256/4 | 1098.6 → 848.5 | -22.8% | 16.2 → 107.2 | 5/5 | -17.8% | +9.9% |
| 1024/1 | 3924.4 → 3329.0 | -15.2% | 718.0 → 315.0 | 4/5 | -4.1% | +6.0% |
| 1024/4 | 4838.7 → 3873.5 | -19.9% | 871.9 → 859.4 | 3/5 | -27.3% | +8.9% |

At 256/1 the paired p99 interval is [-11.7%, +13.8%].
The base had 20/20 medians below 1 ms and a worst run p99 of 1.594 ms.
The candidate had 20/20 medians below 1 ms and a worst run p99 of 3.824 ms.

### [20270101T060159Z-tail-matrix](../results/20270101T060159Z-tail-matrix/summary.json)

| Load | p99 (µs) | Change | p99 MAD (µs) | p99 wins | p99.9 change | Throughput change |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 64/1 | 327.1 → 278.3 | -14.9% | 114.5 → 84.6 | 10/20 | -11.4% | +3.4% |
| 64/4 | 498.5 → 371.6 | -25.5% | 205.6 → 55.8 | 2/5 | +6.1% | +8.7% |
| 256/1 | 1142.1 → 1241.0 | +8.7% | 194.4 → 247.9 | 8/20 | +35.4% | -0.9% |
| 256/4 | 1515.8 → 1324.6 | -12.6% | 148.7 → 152.3 | 4/5 | -12.8% | +2.8% |
| 1024/1 | 5106.2 → 3966.0 | -22.3% | 1032.0 → 537.4 | 5/5 | -23.1% | +13.5% |
| 1024/4 | 5298.2 → 4594.5 | -13.3% | 859.9 → 291.6 | 4/5 | -22.6% | +6.6% |

At 256/1 the paired p99 interval is [-9.3%, +64.2%].
The base had 20/20 medians below 1 ms and a worst run p99 of 2.689 ms.
The candidate had 20/20 medians below 1 ms and a worst run p99 of 19.185 ms.

### [20270101T060302Z-tail-matrix](../results/20270101T060302Z-tail-matrix/summary.json)

| Load | p99 (µs) | Change | p99 MAD (µs) | p99 wins | p99.9 change | Throughput change |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 64/1 | 235.9 → 210.1 | -10.9% | 63.6 → 23.3 | 11/20 | -25.6% | +2.2% |
| 64/4 | 268.5 → 271.4 | +1.1% | 6.1 → 3.4 | 1/5 | +2.3% | +0.3% |
| 256/1 | 927.3 → 904.6 | -2.5% | 82.2 → 82.7 | 10/20 | -8.0% | +1.4% |
| 256/4 | 1111.8 → 1144.9 | +3.0% | 9.6 → 50.3 | 1/5 | +31.6% | -4.2% |
| 1024/1 | 3177.4 → 3207.0 | +0.9% | 139.2 → 436.2 | 1/5 | +2.2% | -0.1% |
| 1024/4 | 4920.4 → 4301.2 | -12.6% | 598.5 → 613.1 | 3/5 | -20.2% | -2.4% |

At 256/1 the paired p99 interval is [-10.4%, +19.3%].
The base had 20/20 medians below 1 ms and a worst run p99 of 9.908 ms.
The candidate had 20/20 medians below 1 ms and a worst run p99 of 2.202 ms.

### [20270101T060400Z-tail-server](../results/20270101T060400Z-tail-server/summary.json)

| Load | p99 (µs) | Change | p99 MAD (µs) | p99 wins | p99.9 change | Throughput change |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 64/1 | 367.8 → 355.5 | -3.3% | 90.5 → 163.6 | 11/20 | -18.4% | +1.2% |
| 256/1 | 1212.6 → 1189.8 | -1.9% | 318.0 → 275.6 | 11/20 | -6.1% | +2.8% |

At 256/1 the paired p99 interval is [-23.1%, +52.8%].
The base had 20/20 medians below 1 ms and a worst run p99 of 3.642 ms.
The candidate had 20/20 medians below 1 ms and a worst run p99 of 15.547 ms.

## Reproduction

Run sequentially in a full clone with the development image installed.

```sh
for rev in 10ca5a2 10ca5a2 b7cd359 b7cd359 b3c88ed b3c88ed; do
    sh scripts/tail_trials.sh "$rev" matrix afe0f9c
done
sh scripts/tail_trials.sh b3c88ed server afe0f9c
```

Pass the six matrix directories in order to
`python3 scripts/rpc_stability.py`. To verify an individual directory,
use `python3 scripts/check_trials.py DIRECTORY`. For allocation counts,
run the following with REV set to afe0f9c, 10ca5a2, b7cd359 or b3c88ed.

```sh
mkdir -p work
tree=$(mktemp -d "$PWD/work/alloc.XXXXXX")
git archive "$REV" -- rpc include bench scripts | tar xf - -C "$tree"
cp bench/rpc_alloc.cpp "$tree/bench/"
cp scripts/rpc_alloc.sh "$tree/scripts/"
docker run --rm --cpus=4 --memory=4g -v "$tree:/checkout:ro" os-subsystems-dev:local sh /checkout/scripts/container.sh sh scripts/rpc_alloc.sh
```
