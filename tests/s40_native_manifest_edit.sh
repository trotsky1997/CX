#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Linux x64, ordinary Native. The selected SDK supplies all target inputs.
set -eu
if [ "$#" -ne 2 ]; then
    echo "Usage: $0 SDK NEW_OUTPUT_DIRECTORY" >&2
    exit 2
fi
sdk=$(cd "$1" && pwd -P)
root=$(cd "$(dirname "$0")/.." && pwd -P)
mkdir "$2"
out=$(cd "$2" && pwd -P)
cd "$out"
unset CX_CXX CX_SCANNER GCC_EXEC_PREFIX COMPILER_PATH CPATH C_INCLUDE_PATH \
    CPLUS_INCLUDE_PATH LIBRARY_PATH LD_LIBRARY_PATH
export LC_ALL=C NO_COLOR=1 PATH="$sdk/bin"

compile() {
    "$sdk/bin/cxc" --backend=native --target=linux --compile-device=cpu -std=c++29 \
        --sysroot="$sdk/sysroot" --sdk-component=freestanding-runtime -ffreestanding \
        -nostdinc -nostdinc++ -O0 -I "$root/src" "$@"
}

set --
for unit in src/native_toml_source src/native_toml_lexer src/native_toml_scalar \
    src/native_toml_tree src/native_toml_parser_internal src/native_toml_value \
    src/native_toml_parser tests/native_manifest_edit_syntax
do
    name=${unit##*/}
    echo "$unit.cpp"
    compile --dependency-facts="$name.dependencies.json" --diagnostic-facts="$name.diagnostics.json" \
        -c "$root/$unit.cpp" -o "$name.o"
    set -- "$@" "$name.o"
done
compile --linker=cxclinker --link-facts link.json "$@" -o manifest-edit-syntax
./manifest-edit-syntax
echo "Native TOML manifest edit syntax passed ($# compiled units)"
