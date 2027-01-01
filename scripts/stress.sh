#!/bin/sh
set -eu
cmake -S . -B /build/stress -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSANITIZER=thread
ninja -j4 -C /build/stress sync_test rpc_test directory_race
export TSAN_OPTIONS=halt_on_error=1
for i in 1 2 3 4 5; do
    timeout 90 /build/stress/sync/sync_test
    timeout 45 /build/stress/rpc/rpc_test
    timeout 15 /build/stress/fs/directory_race
done
