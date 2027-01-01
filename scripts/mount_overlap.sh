#!/bin/sh
set -eu
export TSAN_OPTIONS=halt_on_error=1:detect_deadlocks=1
for mode in none thread; do
    b=/build/$mode
    cmake -S . -B "$b" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSANITIZER=$mode
    ninja -j4 -C "$b" fs_mount fs_check fs_mkfs
    for n in 1 2 3; do
        echo "$mode $n"
        PYTHONPATH=tests timeout 90 python3 -u - "$b/fs" <<'PY'
import sys
from pathlib import Path
from fs_fuse_test import run_cases
from mount_overlap import exercise
print(run_cases(Path(sys.argv[1]), exercise)['fsck'])
PY
    done
done
