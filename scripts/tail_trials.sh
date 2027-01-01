#!/bin/sh
# Reuse the published harness and its original workload, order and limits.
set -eu
rev=$(git rev-parse "${1:-HEAD}^{commit}")
mode=${2:-matrix}
base=$(git rev-parse "${3:-a53c914}^{commit}")
case "$mode" in
    server) confirm=1; pair=0 ;;
    matrix) confirm=0; pair=1 ;;
    *) exit 2 ;;
esac
d="results/$(date -u +%Y%m%dT%H%M%SZ)-tail-$mode"
mkdir "$d"
echo "$d"
mkdir -p work
tmp=$(mktemp -d "$PWD/work/tail.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
for tree in base candidate; do
    source=$base
    if [ "$tree" = candidate ]; then source=$rev; fi
    mkdir "$tmp/$tree"
    git archive "$source" -- CMakeLists.txt include src rpc sched vm fs sync bench tests scripts >"$tmp/src.tar"
    tar xf "$tmp/src.tar" -C "$tmp/$tree"
done
{
    docker version
    if [ "$(uname)" = Darwin ]; then sysctl hw.memsize machdep.cpu.brand_string; else lscpu; fi
    git rev-parse "$base" "$rev"
    docker image inspect os-subsystems-dev:local --format '{{.Id}}'
} >"$d/host.txt"
docker run --rm --cpus=4 --memory=4g --ulimit nofile=65536:65536 -e CONFIRM="$confirm" -e PAIR="$pair" \
    -v "$tmp/base:/base:ro" -v "$tmp/candidate:/candidate:ro" -v "$PWD/$d:/out" \
    os-subsystems-dev:local python3 /base/scripts/rpc_trials.py base candidate >"$d/trials.log" 2>&1
python3 "$tmp/base/scripts/check_trials.py" "$d" >"$d/summary.json"
