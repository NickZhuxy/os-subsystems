#!/bin/sh
# Run with a container pids limit below 32, after building the targets.
set -eu
build=$1
ctest --test-dir "$build" -R '^fs(_process)?$' --output-on-failure
for kind in futex-mutex hazard-queue; do
    rc=0
    timeout 10 "$build/sync/sync_bench" --kind "$kind" --threads 32 --iterations 10 || rc=$?
    test "$rc" = 1
done
