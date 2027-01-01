#!/bin/sh
set -eu
for role in server bench; do
    clang++ -std=c++20 -O3 -DNDEBUG -fno-omit-frame-pointer -pthread -Iinclude -Irpc/include \
        rpc/protocol.cpp rpc/client.cpp rpc/server.cpp rpc/${role}_main.cpp bench/rpc_calls.cpp \
        -Wl,--wrap=send,--wrap=sendmsg,--wrap=recv,--wrap=epoll_ctl,--wrap=epoll_wait -o /tmp/$role
done
for p in 1 4; do
    /tmp/server --port 0 >/tmp/port 2>/tmp/server.log &
    pid=$!
    trap 'kill "$pid" 2>/dev/null || true' EXIT
    sleep 0.2
    echo "client pipeline=$p"
    /tmp/bench --port "$(cut -d' ' -f2 /tmp/port)" --connections 256 --pipeline "$p" --payload 64 --requests 500 --warmup 50
    kill "$pid"
    wait "$pid"
    trap - EXIT
    echo "server pipeline=$p"
    cat /tmp/server.log
done
