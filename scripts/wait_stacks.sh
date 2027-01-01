#!/bin/sh
set -eu
clang++ -std=c++20 -g -O0 -pthread -Iinclude -Isync/include sync/interleavings.cpp sync/synchronization.cpp -o /tmp/interleave
line=$(grep -n 'CHECK(pthread_kill' sync/interleavings.cpp | cut -d: -f1)
timeout 90 gdb -q -batch -ex 'set disable-randomization off' -ex 'set print thread-events off' \
  -ex 'handle SIGUSR1 nostop noprint pass' \
  -ex "tbreak interleavings.cpp:$line if r==0" -ex run -ex 'thread apply all bt 5' \
  -ex "tbreak interleavings.cpp:$line if r==1" -ex continue -ex 'thread apply all bt 5' -ex continue /tmp/interleave
