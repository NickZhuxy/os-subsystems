#!/bin/sh
set -eu
clang++ -std=c++20 -O0 -g -pthread -Iinclude -Ifs/include tests/directory_race.cpp fs/image.cpp fs/format.cpp -Wl,--wrap=fuse_get_context -lfuse3 -o /tmp/directory
gdb -q -batch -ex 'break callbacks::create' -ex run -ex 'thread apply all bt 10' -ex continue /tmp/directory
/tmp/directory
