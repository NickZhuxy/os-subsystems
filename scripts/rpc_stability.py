"""Compare run-to-run dispersion of per-trial tails in verified matrices."""
import json
from pathlib import Path
from statistics import median
import sys


def dispersion(samples):
    center = median(samples)
    return median(abs(x - center) for x in samples)


def report(directory):
    data = json.loads((directory / "summary.json").read_text())
    print(f"\n### [{directory.name}](../results/{directory.name}/summary.json)\n")
    print("| Load | p99 (µs) | Change | p99 MAD (µs) | p99 wins | p99.9 change | Throughput change |")
    print("| --- | ---: | ---: | ---: | ---: | ---: | ---: |")
    for load, row in data.items():
        p = row["p99_us"]
        a,b = (p[k]["runs"] for k in ("base","candidate"))
        assert len(a) == len(b) == (20 if load in ("64/1","256/1") else 5)
        wins = sum(y < x for x,y in zip(a,b))
        print(f"| {load} | {median(a):.1f} → {median(b):.1f} | {p['change_pct']:+.1f}% "
              f"| {dispersion(a):.1f} → {dispersion(b):.1f} | {wins}/{len(a)} "
              f"| {row['p99.9_us']['change_pct']:+.1f}% | {row['throughput_rps']['change_pct']:+.1f}% |")
    row = data["256/1"]
    low,high = row["p99_us"]["paired_bootstrap_95_pct"]
    print(f"\nAt 256/1 the paired p99 interval is [{low:+.1f}%, {high:+.1f}%].")
    for key in ("base","candidate"):
        p50 = row["p50_us"][key]
        below = sum(x < 1000 for x in p50["runs"])
        print(f"The {key} had {below}/20 medians below 1 ms and a worst run p99 of "
              f"{row['p99_us'][key]['high']/1000:.3f} ms.")


if __name__ == "__main__":
    for arg in sys.argv[1:]:
        report(Path(arg))
