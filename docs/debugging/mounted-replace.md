# A disappearing filename under concurrent replacement

An eight-worker test on a real Linux FUSE mount exposed a namespace race.
Two publishers each write 8,193 bytes into the other directory and replace
their own current file. Four readers open, stat and read the same version
twice per descriptor. Two workers list directories and query free space.
All paths named current exist before the start barrier. Only rename changes
them. A reader may see either version but must never lose the name.

## Evidence

* [Original failure](../../results/20270101T053313Z-mount-overlap/run.log).
  The first run passed, the second returned ENOENT from open. The first
  checker even counted one extra reachable inode compared with the fixed
  runs. A clean structural check alone cannot verify namespace semantics.
* [Diagnostic trace](../../results/20270101T054933Z-mount-trace/sequence.log).
  This separate run failed at fstat. Node 77 moved to a hidden name.
  RELEASE 5524 for handle 187 overlapped OPEN 5528 on that name. OPEN
  succeeded with handle 190. The subsequent unlink removed the hidden
  path. GETATTR 5544 on node 77 used a path without an open handle and
  returned −2. The log is an excerpt of libfuse debug output. The original
  open failure did not have tracing enabled, so its exact order is unknown.
* [Rejected configuration](../../results/20270101T054820Z-mount-overlap/run.log).
  Enabling hard_remove on the high-level adapter produced ESTALE at the
  existing fstat check after unlink. This change was discarded.

There is no observed unsynchronized C++ memory access or circular wait in
this sequence. Each Image operation can be correctly serialized while
the composition still loses the path.

## Lifetime and wait dependencies

The [mount](../../fs/fuse_main.cpp) now uses the multithreaded low-level
libfuse API. The root is permanent. Every other successful entry reply pins
the inode until the kernel sends the corresponding FORGET count. All positive
lookup counts together hold one additional reference in Image. Each file
handle holds its own reference. A zero-link inode can be freed only when
both classes of references are gone. Generation numbers distinguish reuse.
A delayed OPEN after replacement resolves the pinned inode directly. No
temporary hidden filename or pathname reconstruction is necessary.

The namespace mutex covers a mutation and its entry acquisition. Its only
nested project lock is the Image mutex. FORGET and RELEASE take Image alone.
Directory open takes an immutable snapshot before locking the handle table.
Directory reads copy a shared pointer under the table lock and fill the
response after unlocking. No Image operation acquires either adapter mutex.
The new library regression races final release with final forget 64 times.
These tests do not prove deadlock freedom. A process crash can still strand
an unlinked inode before cleanup. This image has no recovery journal.

## Replay

Use make dev and a disposable Docker container with FUSE support.

```sh
docker run --rm --cpus=4 --memory=4g --security-opt seccomp=unconfined --security-opt apparmor=unconfined --device /dev/fuse --cap-add SYS_ADMIN -e OS_FS_TEST_FUSE=1 -v "$PWD:/checkout:ro" os-subsystems-dev:local sh /checkout/scripts/container.sh sh scripts/mount_overlap.sh
```

Use revision eefa5ae to repeat the original stress test. Scheduling varies.
For tracing, add the [diagnostic script](../../results/20270101T054933Z-mount-trace/trace.sh)
to that checkout and create work/deeper before running it. Only the diagnostic
copy uses -d. The first failure predates eefa5ae and used its test files
with afe0f9c production sources. The [first fixed run](../../results/20270101T055332Z-mount-overlap/run.log)
used the in-progress low-level adapter. The [committed repeat](../../results/20270101T055503Z-mount-overlap/run.log)
used 5aac4c5. Together the two batches completed six normal and six TSan
mounts, 1,536 replacements, 3,072 handle checks and 1,536 directory scans.
Every offline check was clean. The historic high-level callback fixture
remains under tests for the original directory snapshot and cost probes.
The current mount runs in fs_fuse and fs_mount_overlap.

## Integrated validation

The [final ARM64 test log](../../results/20270101T060446Z-tail-validation/test.log)
records 15 passes in each of four builds including both real mount tests.
The [development image ID](../../results/20270101T060446Z-tail-validation/dev.txt)
matches the benchmark runs. An [earlier image rebuild](../../results/20270101T060024Z-tail-validation/test.log)
was cancelled during the dependency download before tests started. The final
run used `make -o dev test` with the installed image. The [focused TSan run](../../results/20270101T060101Z-focused/test.log)
tested an intermediate RPC revision with explicit deadlock detection.
