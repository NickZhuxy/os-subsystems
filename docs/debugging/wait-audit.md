# Wait and reclamation audit

The production synchronization code is unchanged from a53c914. The
[stress log](../../results/20270101T044523Z-wait-audit/stress.log) uses
the harness from 2f216d8. The follow-up harness at 5645bd7 counts signals
with a lock-free atomic to avoid relying on thread-local access in an
asynchronous signal handler. Signal counts are observations of delivery.
They do not count EINTR returns.

## Where could a thread stop making progress?

* A semaphore waiter can observe zero just before a release. The kernel
  compares the word against zero when it parks the thread. A changed
  value requires a retry. A wake grants no ownership. Another thread
  can still take the permit.
* A mutex waiter can exchange 2 just as the owner releases. If it sees
  zero, it owns the mutex in the contended state. Otherwise the futex
  comparison must still match 2 before sleeping. A woken thread uses the
  slow exchange again, retaining the possibility of additional sleepers.
* The launch latch publishes the cancellation flag before any worker
  enters fixed-size barriers. The benchmark joins workers on partial launch.
  A stalled owner or throwing worker remains outside the progress guarantee.
* Two reclamation threads detach disjoint retirement lists. Hazard publication,
  revalidation and clearing must cover non-atomic value access. Testing
  registration churn matters because an active slot is released only after
  both hazard entries are cleared. An empty free list is a valid transient
  result even if the queue is logically empty.

## What the runs establish

At each of 96 rounds the coordinator holds the mutex while eight workers
leave a barrier. Even rounds require permits in batches of three and five.
All rounds send SIGUSR1 to each worker. The coordinator then unlocks before
waiting for completion. Every round checks the exact increment total and
absence of spare permits. [GDB snapshots](../../results/20270101T044523Z-wait-audit/stacks.log)
show eight semaphore waiters and eight mutex waiters in consecutive rounds.

```text
even round: workers -> semaphore permits -> coordinator (runnable)
odd round:  workers -> mutex owner       -> coordinator (runnable)
completion: coordinator -> worker barrier arrivals, after releasing both resources
```

The arrows describe dependencies, with no observed wait cycle. The
coordinator is stopped by GDB at the signal loop. Both phases finish when
continued. Neither a blocked futex nor a long retry loop alone is a deadlock.

Three regular and three TSan runs used capacities 1, 3 and 17, with 2, 8
and 16 workers plus two concurrent reclaimers. Each worker registered
128 times and transferred 32 distinct values per registration. The test
uses a fixed per-worker seed and yields between some operations. It verifies
1,916,928 values across the six runs, checks exact-once delivery, drains
the queue and accounts for all retired nodes. The 18 separate 64-worker
benchmark runs also validated their results. TSan ran with deadlock detection
enabled. That detector cannot infer every dependency through custom atomics
or raw futex calls.

During slow TSan runs, [one live sample](../../results/20270101T044523Z-wait-audit/live.log)
shows sanitizer bookkeeping and runnable yield loops. [Another sample](../../results/20270101T044523Z-wait-audit/live3.log)
includes the tagged free-list path. The affected runs progressed and completed
within their existing timeouts. Debugger pauses make those runs unsuitable
for performance comparisons.

The [finite model](../../scripts/check_wait_model.py) found no blocked nonterminal
state among [68,414 states and 271,798 transitions](../../results/20270101T044523Z-wait-audit/model.log).
It explores two through five one-shot participants. The mutex has an
independent wake step, and the semaphore has one publisher with one, two or
all permits per batch. Wake selection is nondeterministic. A batch is modeled
as separate selections. The model abstracts successful atomic updates and
the atomic compare-and-park step. It does not execute the C++ code, model
weak-memory effects, prove fairness, explore repeated owner death or prove
absence of livelock. It cannot substitute for TSan or a failing reproducer.

No real C++ data race or deadlock was established. These requirements stay open.

## Replay

Run from a full clone with the development image installed. To reproduce
the first stress and debugger harness, use the exported snapshot below.
Run the same commands with the current checkout for the maintained tests.

```sh
mkdir -p work
tree=$(mktemp -d "$PWD/work/waits.XXXXXX")
git archive 2f216d8 -- CMakeLists.txt Makefile .dockerignore .github include src tests scripts docker rpc sched vm fs sync bench | tar xf - -C "$tree"
python3 "$tree/scripts/check_wait_model.py"
docker run --rm --cpus=4 --memory=4g --security-opt seccomp=unconfined -v "$tree:/checkout:ro" os-subsystems-dev:local sh /checkout/scripts/container.sh sh scripts/audit_waits.sh
docker run --rm --cpus=4 --memory=4g --cap-add SYS_PTRACE -v "$tree:/src:ro" os-subsystems-dev:local sh scripts/wait_stacks.sh
```

For a live sample during a slow run, select that test container and the
PID of sync_interleavings inside it. Run
`docker exec "$container" gdb -nx -batch -ex "thread apply all bt 11" -p "$pid"`.
The first sample used depth 5. Exact stacks depend on scheduling.

## Maintained test run

The [full suite at fd0790d](../../results/20270101T045312Z-tail-validation/test.log)
uses the atomic signal counter and includes the concurrent image replacement
and RPC boundary tests. All 14 tests passed in each of four builds, including
the FUSE mount. The TSan interleaving test took 41.19 s under its 90 s timeout.
The standalone stress harness explicitly sets detect_deadlocks. The full
suite uses the standard project TSan settings.
