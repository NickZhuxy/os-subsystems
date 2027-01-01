# Concurrency audit

The audit started at 7b4f39b. The [directory race](debugging/directory-snapshot.md)
is a reproducible snapshot defect. A C++ data race and a genuine deadlock
remain unobserved. Neither the previous EOF error nor the ARM64 loader stall
fills those gaps.

| Area | Invariant checked | Exposure that remains |
| --- | --- | --- |
| Futex mutex | Acquire CAS or exchange takes ownership. Release exchange publishes data. A waiter rechecks state 2 in the kernel. EAGAIN and EINTR retry. | No fairness, recursion or owner death recovery. An unlock may race a new contender. The contended handoff retains state 2. |
| Semaphore | Successful decrement acquires from the release sequence. Check the INT_MAX bound on each retry. Wait only at zero. | A permit can go to a new caller before a woken one. No cancellation contract. |
| Tagged lists and stack | Atomic links tolerate stale observations. Each successful head change advances a 48-bit generation. Acquire/release transfers value ownership. | Generation exhaustion terminates. The arena must outlive all workers. |
| Queue | Publish and recheck head or tail. Protect the successor before reading its value. Detach retired nodes before scanning both slots per participant. | A stalled participant can defer reuse. Allocation can fail below nominal capacity. No wait-free bound. |
| RPC | One reactor owns maps, offsets and tokens. Concurrent stop sets the atomic flag and signals eventfd. The CLI reads worker errors after join. | Join before destruction. Blocking user handlers can stall shutdown. CLI signals are masked before thread creation. |
| Image and FUSE | Image serializes mutations and handle counts. Nonblocking flock excludes competing image writers. Snapshot under Image, unlock, then publish under mount mutex. | No nested image/mount lock in this path. The directory filler runs under the mount mutex. No reentrant filler support. |
| Benchmark | Workers register separately. Warmup, start and finish barriers separate counter reset, timing and validation. Per-thread slots are joined before sorting. | Thread launch failure used to abort. A launch gate now cancels and joins an incomplete team. An exception inside a running benchmark worker remains fatal. |
| Harness | Barrier starts, per-operation records, atomic exact-once counters and joined readers. Process tests bound waits and reap stopped writers. | Test thread creation assumes sufficient resources. A timeout indicates a stall and cannot diagnose its cause alone. |

## Stress evidence

Run after make dev from the repository root.

```sh
docker run --rm --cpus=4 --memory=4g --security-opt seccomp=unconfined -v "$PWD:/checkout:ro" os-subsystems-dev:local sh /checkout/scripts/container.sh sh scripts/stress.sh
docker run --rm --cpus=4 --memory=4g --pids-limit=16 -v "$PWD:/checkout:ro" os-subsystems-dev:local sh /checkout/scripts/container.sh sh -ec 'cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release; ninja -j2 -C /build fs_cli fs_check fs_mkfs fs_test sync_bench; sh scripts/check_limits.sh /build'
```

[Five TSan passes](../results/20270101T041210Z-concurrency-debug/stress-retry.log)
at the 59739e7 test revision covered 730,000 exact-once values (1,460,000
successful container operations), 400 twelve-operation histories (seed
41 × repetition + worker), 400,000 increments, 50,000 payload handoffs,
40 participant exhaustion/reuse cycles, 160 shutdown races and five forced
snapshot schedules. The original 4:4 tests use capacity 127. New 1:7, 3:5
and 7:1 producer/consumer splits use capacities 1, 2 and 7 with 1,000 items
per producer and yields on retry. Each queue must reclaim all retired nodes
after join. The [first compile](../results/20270101T041210Z-concurrency-debug/stress.log)
failed a signed comparison warning when the test count became dynamic.
It produced no measurements. These are sampled executions, not an exhaustive
schedule exploration. TSan tracks observed memory conflicts. It cannot prove
linearizability, absence of deadlock or bounded waiting.

## Failure paths

[Before](../results/20270101T042108Z-limits/before.log) and
[after](../results/20270101T042108Z-limits/after.log) use the tests from
1985e35 with production sources from 8751f25 and 1985e35 respectively.
To replay the old case, export 8751f25 into a fresh directory and overlay
only fs/test.cpp, tests/fs_process_test.py from 1985e35 and scripts/check_limits.sh
from b896cae. Run the second command there. The checker stops at failed CTest
cases. To see both worker failures too, replace its final invocation with
`ctest --test-dir /build -R "^fs(_process)?$" --output-on-failure; ulimit -c 0; for kind in futex-mutex hazard-queue; do timeout 10 /build/sync/sync_bench --kind "$kind" --threads 32 --iterations 10; echo exit=$?; done`
and use sh -c without -e.

At handle 65,537, EMFILE previously followed truncation or creation.
The image now reserves the table entry before modification and releases
the reservation on error. Exporting to a hard link of the open image
previously truncated it. The CLI now opens without truncation, takes an
exclusive nonblocking lock on the actual regular file and only then truncates.
This relies on cooperating file locks. A failed export is not an atomic replace.

With 16 process slots, a 32-worker launch threw while the vector still held
joinable threads. Their destructors aborted the process (134). Workers now
wait on a latch until the team is complete. Failure publishes cancellation
through the latch and joins all created workers before propagating the error
(exit 1). The gate runs before warmup. This was termination, not a deadlock.

The [final repeat](../results/20270101T042807Z-validation/stress.log) on
aeff712 ran the same five rounds with the gathered-write regression included.
The [resource boundary repeat](../results/20270101T042807Z-validation/limits.log)
includes two expected thread creation errors and passing filesystem checks.

## Follow-up on waiters and object lifetime

The [wait audit](debugging/wait-audit.md) records live thread stacks,
the wait dependencies, signal delivery and repeated hazard registration.
The [image test](../fs/test.cpp) also keeps four readers open through each
of 128 replacements. Two readers check the old bytes while two inspect
the directory. After each rename, all four check the unlinked handle's
identity, generation, link count and contents before release. The image
uses 32 inodes to exercise reuse. The checker runs after the last close.
This tests the image API. Kernel FUSE dispatch has separate mount tests.
