#!/bin/sh
set -eu
sed 's|bench/rpc_calls.cpp|bench/rpc_calls.cpp bench/rpc_alloc.cpp|;s/-Wl,--wrap=send,/-Wl,--wrap=_Znwm,--wrap=send,/' scripts/rpc_calls.sh > /tmp/alloc.sh
sh /tmp/alloc.sh
