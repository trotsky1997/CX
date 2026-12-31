#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Build the production semantic reader, writer and editor with the installed SDK.
set -eu
[ "$#" -eq 2 ] || { echo "usage: $0 SDK NEW_OUTPUT_DIRECTORY" >&2; exit 2; }
sdk=$(cd "$1" && pwd -P)
root=$(cd "$(dirname "$0")/.." && pwd -P)
mkdir "$2"
cd "$2"
unset CX_CXX CX_SCANNER GCC_EXEC_PREFIX COMPILER_PATH CPATH C_INCLUDE_PATH \
    CPLUS_INCLUDE_PATH LIBRARY_PATH LD_LIBRARY_PATH
export LC_ALL=C NO_COLOR=1 PATH="$sdk/bin"

compile() {
    "$sdk/bin/cxc" --backend=native --target=linux --compile-device=cpu -std=c++29 \
        --sysroot="$sdk/sysroot" --sdk-component=freestanding-runtime -ffreestanding \
        -nostdinc -nostdinc++ -O0 -I "$root/src" -I "$root/support" -I "$root/third_party/include" "$@"
}
object() {
    echo "$1.cpp"
    compile --dependency-facts="${1##*/}.dependencies.json" --diagnostic-facts="${1##*/}.diagnostics.json" \
        -c "$root/$1.cpp" -o "${1##*/}.o"
}
set --
for unit in native_toml_source native_toml_lexer native_toml_scalar native_toml_tree \
    native_toml_parser_internal native_toml_value native_toml_parser text_primitives \
    manifest_parse toml
do
    object "src/$unit"
    set -- "$@" "$unit.o"
done
# The location and formatting provider belongs to the wider file-based closure.
object src/manifest_locations
for test in manifest_toml_edit manifest_toml_cli
do
    object "tests/$test"
    compile --linker=cxclinker --link-facts "$test.link.json" "$@" "$test.o" -o "$test"
done
./manifest_toml_edit
echo "Native manifest parse, emit and edit checks passed"
