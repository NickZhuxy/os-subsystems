#!/bin/sh
set -eu
for role in server client; do
 clang++ -std=c++20 -O3 -DNDEBUG -fno-omit-frame-pointer -Iinclude -Irpc/include -S rpc/$role.cpp -o /tmp/$role.s
 echo "$role"
 grep -B6 -A1 'bl[[:space:]]*memset' /tmp/$role.s || true
done
