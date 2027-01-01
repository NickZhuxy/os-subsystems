# Counter availability and repeated component measurements

The [probe log](../results/20270101T042041Z-perf/probe.log) records Linux
7.0.12-linuxkit ARM64, perf 6.12.111 and the event inventory. The host is an
Apple M4 with 16 GiB. Docker exposes ten logical CPUs. The container quota
is four CPUs and 4 GiB. The guest CPU identifiers do not establish a
particular physical performance or efficiency core. The available Docker
contexts use the local engine. The host runs Darwin. No separate authorized
native Linux target was identified. The probe found software, tracepoint,
breakpoint and probe sources, with no CPU PMU listed. perf_event_paranoid
was 2. Both cycles and cycles:u returned a permission error. Container policy
and virtualization cannot be isolated as causes here. No host setting changed.

```sh
docker run --rm --cpus=4 --memory=4g os-subsystems-dev:local sh -xc 'uname -a; cat /proc/cpuinfo; perf version; cat /proc/sys/kernel/perf_event_paranoid; ls /sys/bus/event_source/devices; perf list; perf stat -e cycles,instructions true; perf stat -e cycles:u true'
```

Each workload also attempted cycles, instructions, L1 data loads and misses,
cache references and cache misses. See the four *-perf.log files and commands
in the [phase records](../results/20270101T042041Z-perf/). There are no hardware
cycles, instructions, IPC, sampled stacks, L1/L2 or multiplexing ratios to report.

## Controlled fallback

The [comparison](../results/20270101T042041Z-perf/comparison.json) repeats
3424232 against 39c9d83. The original October study used the same regions.
After this repeat the filesystem handle reservation changed outside the scan.
The VM and space-query algorithms did not change. Both phases passed identical
checksum and workload checks. Seven native runs per case exclude setup and
verification. These sequential phases share a VM and have no core affinity.

| Region | VM before | VM after | FS before | FS after |
| --- | ---: | ---: | ---: | ---: |
| Modeled instruction references | 273425020 | 261150020 | 66807659 | 1368519 |
| Data references | 88450008 | 88650008 | 94810728 | 192788 |
| D1 misses | 3774197 | 225206 | 81 | 80 |
| D1 miss rate (%) | 4.26704 | 0.25404 | 0.00008543 | 0.041496 |
| LL data misses | 723 | 723 | 81 | 80 |
| LL data miss rate (%) | 0.0008174 | 0.0008156 | 0.00008543 | 0.041496 |
| Native median (ms) | 85.458 | 61.501 | 243.128 | 0.255583 |

The VM scans compact metadata every eight accesses across 512 resident pages.
The modeled run has 200,000 accesses and the native run has one million.
The D1 count fell 94.033%, native median fell 28.034% and LL counts stayed
flat. The FS runs use 20 and 100 space queries respectively, on 8,192 blocks,
256 inodes and 64 files. Reads fell from 8,435 to 2 per query. The native
region was 99.895% shorter. Most removed accesses were hits, so the miss
rate increased. This is not a general filesystem speedup. The [profiling
notes](profiling.md) specify the fixed Cachegrind geometry and ARM64 LL/SC
fallback. Use those reproduction commands in a checkout of 39c9d83 with a
fresh timestamped results directory. Check the saved repeat with
`python3 scripts/check_profiles.py --results results/20270101T042041Z-perf`.
The [RPC study](rpc-optimization.md) measures a third hotspot with call counts.

## Native Linux

Use an authorized Linux PMU host with Git history, Python 3, perf matching
the kernel, lscpu, Clang, CMake 3.25+, Ninja, pkg-config, FUSE 3 development
files and Valgrind headers. Run from the repository root.

```sh
sh scripts/native_perf.sh
# Select supported events from perf list for a separate run.
EVENTS=cycles,instructions,branches,branch-misses sh scripts/native_perf.sh
```

The script compares 3424232 and committed HEAD in temporary source trees.
It exits after saving the probe if cycles cannot be counted. On success it
alternates seven process pairs per component, checks results, and attempts
cycle sampling, reports and annotation. Each CSV covers the whole process
including setup. For the optimized short FS case, setup can dominate. Do not
divide these counts by region-only times. Check event definitions, unsupported
rows, time running and percentage enabled before using scaled counts. Select
a smaller group if multiplexing is substantial. Compute IPC as instructions
divided by cycles for matching scopes. Generic cache events cannot identify
a cache level. Only use a specific L2 event after checking the CPU event map.
The successful PMU path remains untested here.

## Final code check

A [second comparison](../results/20270101T043036Z-perf/comparison.json)
used 3424232 and aeff712 after the swap and handle fixes. Modeled counts
matched the table. Native medians were 89.910 → 62.512 ms for VM (−30.473%)
and 245.141 → 0.265584 ms for FS (−99.892%). The VM region uses resident
pages and does not measure the extra copy on swap-in.
