"""Explore small mutex and semaphore histories under interleaved atomic steps.

A wake is separate from its release and picks any eligible sleeper. Compare
and park are indivisible. EINTR before parking is equivalent to retrying.
"""
from collections import deque


def explore(kind, workers, batch):
    mutex = kind == 'mutex'
    # Each participant acquires once. Mutex owners release. A separate
    # semaphore publisher releases exactly workers permits in batches.
    start = (0, ('new',)*workers, workers if not mutex else 0, 0)
    seen, pending = {start}, deque([start])
    edges = complete = 0
    while pending:
        state = pending.popleft()
        word, tasks, left, wakes = state
        assert 0 <= word <= (2 if mutex else workers)
        if mutex:
            assert tasks.count('held') == int(bool(word))
        else:
            assert word + left + tasks.count('done') == workers
        if tasks.count('done') == workers and not wakes:
            complete += 1
            continue
        out = set()
        if left and not wakes:
            n = min(batch,left)
            out.add((word+n,tasks,left-n,n))
        if wakes and 'park' not in tasks:
            out.add((word,tasks,left,0))
        for i,pc in enumerate(tasks):
            def step(to, value=word, wake=wakes):
                out.add((value,tasks[:i]+(to,)+tasks[i+1:],left,wake))
            if pc == 'park' and wakes:
                step('slow',wake=wakes-1)
            elif pc == 'wait':
                step('park' if word == (2 if mutex else 0) else 'slow')
            elif pc == 'held':
                # Each owner releases once. Older wake calls may still be pending.
                step('done',0,wakes+int(word==2))
            elif pc in ('new','slow'):
                if not mutex:
                    step('done',word-1) if word else step('wait')
                elif pc == 'new':
                    step('slow') if word else step('held',1)
                else:
                    step('wait' if word else 'held',2)
        assert out, ('blocked', state)
        edges += len(out)
        for nxt in out-seen:
            seen.add(nxt)
            pending.append(nxt)
    assert complete
    print(kind, workers, batch, 'states',len(seen),'edges',edges,'terminal',complete)


for count in (2,3,4,5):
    explore('mutex',count,1)
    for size in sorted({1,2,count}):
        explore('semaphore',count,size)
