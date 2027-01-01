"""Exercise real FUSE worker threads during cross-directory replacement."""
from concurrent.futures import ThreadPoolExecutor
import os
from threading import Barrier


def exercise(root):
    dirs = [root / "left", root / "right"]
    for d in dirs:
        d.mkdir()
        (d / "current").write_bytes(bytes(8193))
    start = Barrier(8)
    rounds = 64

    def worker(i):
        here, other = dirs[i % 2], dirs[1 - i % 2]
        current = here / "current"
        start.wait(timeout=10)
        for n in range(1, rounds + 1):
            if i < 2:
                temp = other / "incoming"
                temp.write_bytes(bytes([n]) * 8193)
                os.replace(temp, current)
            elif i < 6:
                with current.open("rb", buffering=0) as f:
                    before = os.fstat(f.fileno())
                    data = f.read()
                    assert len(data) == 8193 and data == data[:1] * 8193
                    assert os.pread(f.fileno(), 8193, 0) == data
                    assert os.fstat(f.fileno()).st_ino == before.st_ino
            else:
                names = os.listdir(here)
                assert names.count("current") == 1 and len(names) == len(set(names))
                os.statvfs(here)

    with ThreadPoolExecutor(8) as pool:
        list(pool.map(worker, range(8)))
    for d in dirs:
        assert (d / "current").read_bytes() == bytes([rounds]) * 8193
    print("PASS mounted replacements=128 handle checks=256 directory scans=128", flush=True)
