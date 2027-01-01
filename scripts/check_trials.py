"""Check all IDs and recompute nearest-rank data. Run with normal Python assertions."""
import collections
import gzip
import json
import math
from pathlib import Path
import random
from statistics import median
import sys


def verify(path):
    groups = collections.defaultdict(list)
    for line in (path/'runs.jsonl').read_text().splitlines():
        row = json.loads(line)
        c, p = row['connections'], row['pipeline']
        assert (row['requests_per_connection'], row['warmup_per_connection'], row['payload_bytes']) == (500,50,64)
        assert row['errors'] == row['client_exit'] == row['server_exit'] == 0
        assert row['tag'] == f'c{c}-p{p}-r{len(groups[c,p])+1}'
        assert (path/(row['tag']+'.log')).read_text().strip() == f'peak_connections={c}'
        seen = bytearray(500*c)
        values = []
        with gzip.open(path/(row['tag']+'.csv.gz')) as f:
            assert next(f).strip() == b'connection,request_id,latency_us'
            for sample in f:
                index, ident, latency = sample.split(b',')
                index, ident = int(index), int(ident)
                assert 0 <= index < c and 51 <= ident <= 550
                key = index*500+ident-51
                assert not seen[key]
                seen[key] = 1
                values.append(float(latency))
        assert len(values) == row['completed'] == 500*c
        assert math.isclose(len(values)/row['elapsed_seconds'],row['throughput_rps'])
        values.sort()
        assert values[0]>=0 and values[-1]<5000000
        result = {k:row[k] for k in ['throughput_rps','server_cpu_pct','client_cpu_pct',
                  'server_cpu_s','client_cpu_s','server_rss_kib','client_rss_kib']}
        for q in [50,90,95,99,99.9,100]:
            field = f'p{q}_us'
            result[field] = values[math.ceil(q*len(values)/100)-1]
            if field in row:
                assert math.isclose(row[field],result[field],abs_tol=1e-6)
        groups[c,p].append(result)
    expected = {
        (c,p):10 if (c,p)==(256,1) else 5 for c in (64,256,1024) for p in (1,4)}
    if (path/'c64-p1-r1.server').exists():
        if (path/'c1024-p4-r1.server').exists():
            expected.update({(64,1):20,(256,1):20})
        else:
            expected = {(64,1):20,(256,1):20}
    assert {k:len(v) for k,v in groups.items()} == expected
    return groups


def describe(x):
    return dict(low=min(x),median=median(x),high=max(x),runs=x)


def summarize(path):
    groups = {name:verify(path/name) for name in ('base','candidate') if (path/name).exists()}
    rng = random.Random(710)
    report = {}
    for c,p in sorted(groups['base']):
        case = report[f'{c}/{p}'] = {}
        for field in groups['base'][c,p][0]:
            entry = case[field] = {name:describe([r[field] for r in g[c,p]]) for name,g in groups.items()}
            if 'candidate' in entry:
                a,b = entry['base'],entry['candidate']
                entry['change_pct'] = 100*(b['median']/a['median']-1)
                pairs = list(zip(a['runs'],b['runs']))
                changes = []
                for _ in range(5000):
                    x,y = zip(*rng.choices(pairs,k=len(pairs)))
                    changes.append(100*(median(y)/median(x)-1))
                changes.sort()
                entry['paired_bootstrap_95_pct'] = [changes[124],changes[4874]]
    print(json.dumps(report,indent=2))


if __name__ == '__main__':
    summarize(Path(sys.argv[1]))
