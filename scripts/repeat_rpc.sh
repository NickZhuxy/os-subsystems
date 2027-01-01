#!/bin/sh
# Use committed snapshots only. The host must supply Docker and Python 3.
set -eu
mode=${1:-endpoints}
case "$mode" in
    baseline) rev=e01ed1b; set -- base ;;
    optimized) rev=39c9d83; set -- base candidate ;;
    confirm) rev=8751f25; set -- base candidate ;;
    endpoints) rev=42bb8a8; set -- base candidate ;;
    *) echo "Use baseline, optimized, confirm or endpoints" >&2; exit 2 ;;
esac
d="results/$(date -u +%Y%m%dT%H%M%SZ)-rpc-$mode"
mkdir "$d"
mkdir -p work
tmp=$(mktemp -d "$PWD/work/trials.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
for tree in base candidate; do
    source=7b4f39b
    if [ "$tree" = candidate ]; then source=$rev; fi
    mkdir "$tmp/$tree"
    git archive "$source" -- CMakeLists.txt include src rpc sched vm fs sync bench tests scripts >"$tmp/src.tar"
    tar xf "$tmp/src.tar" -C "$tmp/$tree"
done
{
    docker version
    if [ "$(uname)" = Darwin ]; then sysctl hw.memsize machdep.cpu.brand_string; else lscpu; fi
    git rev-parse 7b4f39b "$rev"
    docker image inspect os-subsystems-dev:local --format '{{.Id}}'
} >"$d/host.txt"
confirm=0
pair=0
if [ "$mode" = confirm ]; then confirm=1; fi
if [ "$mode" = endpoints ]; then pair=1; fi
docker run --rm --cpus=4 --memory=4g --ulimit nofile=65536:65536 -e CONFIRM="$confirm" -e PAIR="$pair" \
    -v "$tmp/base:/base:ro" -v "$tmp/candidate:/candidate:ro" -v "$PWD/$d:/out" \
    os-subsystems-dev:local python3 /candidate/scripts/rpc_trials.py "$@" >"$d/trials.log" 2>&1
python3 scripts/check_trials.py "$d" >"$d/summary.json"
echo "$d"
