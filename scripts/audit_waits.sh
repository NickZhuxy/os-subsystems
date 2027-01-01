#!/bin/sh
set -eu
for mode in none thread; do
    b=/build/$mode
    cmake -S . -B "$b" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSANITIZER=$mode
    ninja -C "$b" -j4 sync_interleavings sync_bench
    export TSAN_OPTIONS=halt_on_error=1:detect_deadlocks=1
    for repeat in 1 2 3; do
        echo "mode=$mode repeat=$repeat"
        timeout 90 "$b/sync/sync_interleavings"
        for kind in futex-mutex hazard-queue tagged-stack; do
            timeout 45 "$b/sync/sync_bench" --threads 64 --iterations 2000 --kind "$kind"
        done
    done
done
