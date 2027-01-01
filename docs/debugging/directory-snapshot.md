# Directory open interleaved with file creation

The original adapter at `7b4f39b` assigned one directory handle from two
independent reads. The test uses the actual callbacks and disk library. It
supplies a thread-local FUSE context and pauses the reader at its second
context lookup. No production instruction or disk response is replaced.
This is a callback-level schedule. Kernel and libfuse dispatch policies may
constrain its frequency on a mount.

| Step | Reader | Writer |
| --- | --- | --- |
| 1 | list /d under Image mutex, copy dot entries, unlock | |
| 2 | pause at context lookup | create /d/x under Image mutex, commit, release handle |
| 3 | stat /d under Image mutex, capture 192 bytes | |
| 4 | publish two entries and 192 bytes under mount mutex | |

In this append-only example each slot occupies 64 bytes and there are no
holes. Neither possible serial order gives two records with 192 bytes.
An arbitrary directory with deleted entries need not satisfy this equation.
The old locks protected individual reads. No lock linked the two observations
into a single snapshot. The writer changed the directory inode and records
between them. This is a logical race, with no unsynchronized C++ memory access
required. The barriers deliberately establish happens-before edges.

Commit `0b0fe38` resolves the path once. Image::snapshot copies the inode
attributes and records while holding the same mutex. After unlocking, opendir
moves that result into the handle table. The same pause now follows both
reads. The handle retains 128 bytes and two records while the live image has
192 bytes. The snapshot can age while the handle is open.

[Original GDB trace](../../results/20270101T041210Z-concurrency-debug/before.log)
and [fixed trace](../../results/20270101T041210Z-concurrency-debug/after.log)
show the context wait and concurrent create. GDB could not disable ASLR.
The first executable exits 1 and the second exits 0. The wait in the test
is released by the writer. It is not a deadlock.

From the project root after make dev, run these commands with Bash.
The original checkout receives only the harness files.

```sh
mkdir -p work
for rev in 7b4f39b 0b0fe38; do
  tree=$(mktemp -d "$PWD/work/directory.XXXXXX")
  git archive "$rev" fs include | tar xf - -C "$tree"
  git archive 0b0fe38 tests/directory_race.cpp tests/directory_cost.cpp scripts/directory_debug.sh | tar xf - -C "$tree"
  docker run --rm --cpus=4 --memory=4g --cap-add SYS_PTRACE -v "$tree:/src:ro" os-subsystems-dev:local sh scripts/directory_debug.sh
  docker run --rm --cpus=4 --memory=4g -v "$tree:/src:ro" os-subsystems-dev:local sh -c 'clang++ -std=c++20 -O3 -pthread -Iinclude -Ifs/include tests/directory_cost.cpp fs/image.cpp fs/format.cpp -Wl,--wrap=fuse_get_context -lfuse3 -o /tmp/cost && /tmp/cost'
done
```

Seven successive runs of 10,000 open/release pairs on a three-record
directory took a median [46.8064 ms before](../../results/20270101T041210Z-concurrency-debug/before-cost.log)
and [26.6339 ms after](../../results/20270101T041210Z-concurrency-debug/after-cost.log).
This removes a second path traversal. Runs were sequential on the shared
M4 ARM64 VM. They exclude the kernel transport and do not estimate mounted throughput.
