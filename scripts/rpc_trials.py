"""Compare reactors with the original client, or both endpoints in PAIR mode."""
import gzip
import hashlib
import json
import os
import platform
import selectors
import shutil
import signal
import subprocess as sp
import sys
import time
from pathlib import Path

root = Path('/out')
variants = sys.argv[1:]
confirm = os.getenv('CONFIRM') == '1'
pair = os.getenv('PAIR') == '1'
if confirm or pair:
    sp.run(['clang','-O2','-shared','-fPIC','/candidate/bench/rss.c','-o','/tmp/rss.so'],check=True)


def environment(out, tag, role):
    if not (confirm or pair):
        return None
    return dict(os.environ, LD_PRELOAD='/tmp/rss.so', PEAK_FILE=str(out/(tag+'.'+role)))



env = dict(kernel=platform.release(), arch=platform.machine(), cpu=os.cpu_count(),
           compiler=sp.check_output(['clang++', '--version'], text=True),
           limits={k: Path('/sys/fs/cgroup', k+'.max').read_text().strip() for k in ('cpu','memory')})
for name in variants:
    out = root/name
    out.mkdir()
    src = Path('/'+name)
    build = Path('/build', name)
    with (out/'build.log').open('w') as log:
        for command in (['cmake','-S',str(src),'-B',str(build),'-G','Ninja','-DCMAKE_BUILD_TYPE=Release'],
                        ['ninja','-C',str(build),'-j4','rpc_server','rpc_bench']):
            sp.run(command, stdout=log, stderr=sp.STDOUT, check=True)
    manifest = {str(p.relative_to(src)):hashlib.sha256(p.read_bytes()).hexdigest()
                for d in ['rpc','include'] for p in sorted((src/d).rglob('*')) if p.is_file()}
    manifest['CMakeLists.txt'] = hashlib.sha256((src/'CMakeLists.txt').read_bytes()).hexdigest()
    commands = json.loads((build/'compile_commands.json').read_text())
    (out/'env.json').write_text(json.dumps(dict(env, source=manifest,
        commands=[c['command'] for c in commands if '/rpc/' in c['file']]),indent=2)+'\n')


def reap(proc, role, start):
    signal.alarm(180)
    try:
        _, status, usage = os.wait4(proc.pid, 0)
        proc.returncode = os.waitstatus_to_exitcode(status)
        wall = time.monotonic()-start
        cpu = usage.ru_utime + usage.ru_stime
        return {role+'_cpu_pct':100*cpu/wall, role+'_cpu_s':cpu,
                role+'_rss_kib':usage.ru_maxrss, role+'_exit':proc.returncode}
    finally:
        signal.alarm(0)


def timeout(*_):
    raise TimeoutError()


signal.signal(signal.SIGALRM, timeout)


def trial(name, c, p, r):
    out = root/name
    tag = f'c{c}-p{p}-r{r}'
    raw = Path('/tmp')/(tag+'.csv')
    server = ['/build/'+name+'/rpc/rpc_server','--port','0']
    generator = name if pair else 'base'
    client = ['/build/'+generator+'/rpc/rpc_bench','--port','0','--connections',str(c),'--pipeline',str(p),
              '--payload','64','--requests','500','--warmup','50','--samples',str(raw)]
    row = dict(tag=tag, server=server, client=client, utc=time.time())
    with (out/(tag+'.log')).open('w') as log, (out/(tag+'.stdout')).open('w+') as stdout:
        start = time.monotonic()
        s = sp.Popen(server, env=environment(out,tag,"server"), stdout=sp.PIPE, stderr=log, text=True)
        try:
            with selectors.DefaultSelector() as sel:
                sel.register(s.stdout, selectors.EVENT_READ)
                if not sel.select(15):
                    raise TimeoutError('server')
            label, client[2] = s.stdout.readline().split()
            assert label == 'PORT'
            begin = time.monotonic()
            with sp.Popen(client, env=environment(out,tag,"client"), stdout=stdout, stderr=log) as proc:
                try:
                    row.update(reap(proc,'client',begin))
                finally:
                    if proc.returncode is None:
                        proc.kill()
        finally:
            os.kill(s.pid, signal.SIGTERM)
            row.update(reap(s,'server',start))
        stdout.seek(0)
        row.update(json.load(stdout))
    assert row['completed'] == c*500 and not (row['errors'] or row['client_exit'] or row['server_exit'])
    assert f'peak_connections={c}' in (out/(tag+'.log')).read_text()
    if confirm or pair:
        for role in ('client','server'):
            row[role+'_wait4_kib'] = row[role+'_rss_kib']
            row[role+'_rss_kib'] = int((out/(tag+'.'+role)).read_text())
    with raw.open('rb') as src, gzip.open(out/(tag+'.csv.gz'),'wb',compresslevel=1) as dst:
        shutil.copyfileobj(src,dst)
    with (out/'runs.jsonl').open('a') as f:
        print(json.dumps(row), file=f)
    print(name,tag,row['p50_us'],row['p99_us'],flush=True)


if confirm:
    for repeat in range(1,21):
        for count in (64,256):
            for variant in (variants if repeat%2 else variants[::-1]):
                trial(variant,count,1,repeat)
    sys.exit(0)

for repeat in range(1, 21 if pair else 11):
    for depth in (1,4):
        for count in (64,256,1024):
            if repeat <= 5 or (depth,count)==(1,256) or (pair and (depth,count)==(1,64)):
                for variant in (variants if repeat%2 else variants[::-1]):
                    trial(variant,count,depth,repeat)
