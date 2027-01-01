#!/bin/sh
# Run from the repository root on a Linux PMU host. No privilege changes.
set -eu
out="$PWD/results/$(date -u +%Y%m%dT%H%M%SZ)-native-perf"
mkdir "$out"
{
    uname -a
    lscpu
    perf version
    cat /proc/sys/kernel/perf_event_paranoid
    ls /sys/bus/event_source/devices
    perf list
} >"$out/environment.log" 2>&1
events=${EVENTS:-cycles,instructions,branches,branch-misses,cache-references,cache-misses}
printf '%s\n' "$events" >"$out/events.txt"
perf stat -x , -e cycles,instructions -- true 2>"$out/probe.log" || {
    cat "$out/probe.log" >&2
    exit 1
}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export CC=clang CXX=clang++
for rev in 3424232 HEAD; do
    git rev-parse "$rev" >>"$out/commits.txt"
    mkdir "$tmp/$rev"
    git archive "$rev" -- CMakeLists.txt include src sched vm fs rpc sync bench tests scripts >"$tmp/source.tar"
    tar -xf "$tmp/source.tar" -C "$tmp/$rev"
    cmake -S "$tmp/$rev" -B "$tmp/build-$rev" -G Ninja -DCMAKE_BUILD_TYPE=Release
    ninja -C "$tmp/build-$rev" -j4 hotspot_bench
    cp "$tmp/build-$rev/compile_commands.json" "$out/$rev-flags.json"
done
for component in vm fs; do
    n=1000000
    if [ "$component" = fs ]; then n=100; fi
    for r in 1 2 3 4 5 6 7; do
        order="3424232 HEAD"
        if [ $((r%2)) = 0 ]; then order="HEAD 3424232"; fi
        for rev in $order; do
            stem="$out/$component-$r-$rev"
            set -- "$tmp/build-$rev/bench/hotspot_bench" --component "$component" --iterations "$n"
            perf stat -x , -e "$events" -o "$stem.csv" -- "$@" >"$stem.json"
            if [ "$r" = 1 ]; then
                if perf record -e cycles -o "$stem.data" -- "$@" >"$stem-sample.json" 2>"$stem-record.log"; then
                    perf report --stdio -i "$stem.data" >"$stem-report.log"
                    perf annotate --stdio -i "$stem.data" >"$stem-annotate.log" 2>&1 || echo "No annotation for $stem" >&2
                fi
            fi
        done
    done
done
python3 - "$out" <<'PY'
import json, pathlib, sys
for component in ('fs','vm'):
    files = pathlib.Path(sys.argv[1]).glob(component+'-*.json')
    runs = [json.loads(f.read_text()) for f in files if not f.name.endswith('-sample.json')]
    assert len(runs)==14 and all(r['validated'] for r in runs)
    assert len({(r['iterations'],r['checksum']) for r in runs})==1
PY
