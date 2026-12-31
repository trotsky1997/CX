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

# The actual public format() dispatch and transitive providers. Do not
# substitute stub language backends or take objects from another SDK.
set --
for unit in src/native_toml_source src/native_toml_lexer src/native_toml_scalar \
    src/native_toml_tree src/native_toml_parser_internal src/native_toml_value \
    src/native_toml_parser src/cxfmt_toml src/cxfmt src/cxfmt_cpp \
    src/cxfmt_cpp2 src/cxfmt_cpp29_requires_groups src/cxfmt_cpp2_contract_layout \
    src/cxfmt_cpp2_import_layout src/cxfmt_cpp2_parameter_modes src/cxfmt_cpp_contract_layout \
    src/cxfmt_initializer_layout src/cxfmt_lexer src/cxfmt_json_layout src/cxfmt_markdown \
    src/cxfmt_includes src/cxfmt_capnp src/cxfmt_module_imports src/cxfmt_preprocessor_layout \
    tests/cxfmt_native_toml
do
    name=${unit##*/}
    echo "$unit.cpp"
    compile --dependency-facts="$name.dependencies.json" --diagnostic-facts="$name.diagnostics.json" \
        -c "$root/$unit.cpp" -o "$name.o"
    set -- "$@" "$name.o"
done
compile --linker=cxclinker --link-facts link.json "$@" -o cxfmt-native-toml
./cxfmt-native-toml
echo "Native TOML formatter and config passed ($# compiled units)"
