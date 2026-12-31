#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
set -eu
[ "$#" -eq 2 ] || { echo "usage: $0 SDK NEW_BUILD_DIR" >&2; exit 2; }
sdk=$(cd "$1" && pwd -P)
root=$(cd "$(dirname "$0")/.." && pwd -P)
mkdir "$2"
cd "$2"
unset CX_CXX CX_SCANNER GCC_EXEC_PREFIX COMPILER_PATH CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH LIBRARY_PATH LD_LIBRARY_PATH
export NO_COLOR=1 LC_ALL=C PATH="$sdk/bin"
compile() {
    "$sdk/bin/cxc" --backend=native --target=linux --compile-device=cpu -std=c++29 \
      --sysroot="$sdk/sysroot" --sdk-component=freestanding-runtime -ffreestanding \
      -nostdinc -nostdinc++ -O0 -I "$root/src" "$@"
}
set --
for unit in formal_arguments formal_command formal_evidence formal_report_json \
    formal_historical_receipt formal_view formal_inventory
do
    echo "$unit.cpp"
    compile --dependency-facts="$unit.deps.json" --diagnostic-facts="$unit.diag.json" \
        -c "$root/src/$unit.cpp" -o "$unit.o"
    set -- "$@" "$unit.o"
done
compile --dependency-facts=formal_main.deps.json --diagnostic-facts=formal_main.diag.json \
    -c "$root/src/formal_main.cpp" -o formal_main.o
compile --linker=cxclinker --link-facts link.json "$@" formal_main.o -o strict-command
./strict-command strict --help --json > help.json
./strict-command strict check --no-exceptions --help --json > grouped-help.json
for test in formal_command_contract formal_evidence_contract; do
    compile --linker=cxclinker "$root/tests/$test.cpp" "$@" -o "$test"
done
rc=0
./formal_command_contract || rc=$?
echo "$rc" > formal_command_contract.rc
[ "$rc" = 42 ]
