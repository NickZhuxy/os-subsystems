"""Group consecutive slow completions without changing the sample order."""
import argparse
import csv
import gzip
from itertools import groupby

parser = argparse.ArgumentParser()
parser.add_argument('sample')
parser.add_argument('threshold_us',type=float)
args = parser.parse_args()
with gzip.open(args.sample,'rt') as stream:
    rows = csv.DictReader(stream)
    slow = set()
    runs = []
    for above, group in groupby(rows, lambda x: float(x['latency_us']) >= args.threshold_us):
        if above:
            count = 0
            for row in group:
                slow.add(int(row['connection']))
                count += 1
            runs.append(count)
    print('slow completions',sum(runs),'affected connections',len(slow),
          'groups',len(runs),'longest',max(runs,default=0))
