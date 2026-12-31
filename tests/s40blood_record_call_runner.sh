#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Optional runner for a Linux ARM64 guest with x86-64 translation already set up.
set -eu
sdk=${CX_CXC%/bin/cxc}
out=${CX_RECORD_OUTPUT:?expected the private test directory}
ext=${CX_ABI_ROOT:?expected the selected external ABI prefix}
[[ "$out" == /* && "$out" != / && "$ext" == /* && "$ext" != / && -d "$ext/include" ]]
args=(--platform linux/amd64 --rm --network none --pull=never --workdir "$PWD"
      -v "$out:$out" -v "$sdk:$sdk:ro" -v "$ext:$ext:ro" -v "$CX_PRODUCT:$CX_PRODUCT:ro"
      -v "$CX_INPUT_ROOT:$CX_INPUT_ROOT:ro" --pids-limit 256 --memory 3400m)
for arm in /usr/bin/strace /lib/ld-linux-aarch64.so.1 /usr/lib/aarch64-linux-gnu/libtinfo.so.6 /usr/lib/aarch64-linux-gnu/libc.so.6; do
    args+=(-v "$arm:$arm:ro")
done
args+=(-e "PATH=$sdk/bin" -e CX_CXC -e LC_ALL=C -e NO_COLOR=1 -e CX_NATIVE_ABI_FILE)
if [[ -n ${CX_RECORD_CHILD_FAIL:-} ]]; then args+=(-e CX_RECORD_CHILD_FAIL); fi
exec nerdctl run "${args[@]}" ubuntu:26.04 "$@"
