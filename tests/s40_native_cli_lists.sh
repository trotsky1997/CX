#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Linux x64. The caller supplies an existing SDK and the matching CXC source tree.
set -eu
if [ "$#" -lt 3 ] || [ "$#" -gt 4 ] || { [ "$#" = 4 ] && [ "$4" != --strict-main ]; }; then
    echo "Usage: $0 SDK CXC_SOURCE_OR_--installed NEW_OUTPUT_DIRECTORY [--strict-main]" >&2
    exit 2
fi
sdk=$(cd "$1" && pwd -P)
if [ "$2" != --installed ]; then cxc=$(cd "$2" && pwd -P); fi
root=$(cd "$(dirname "$0")/.." && pwd -P)
mkdir "$3"
out=$(cd "$3" && pwd -P)
cd "$out"

# Test the selected source changes without overwriting the installed SDK.
if [ "$2" != --installed ]; then
    mkdir -p headers/cx
    cp "$cxc/sdk/native-minimal/freestanding-headers/include/algorithm" headers/
    for header in algorithm_primitives native_char_string native_functional native_map native_vector; do
        cp "$cxc/sdk/runtime/include/cx/$header.hpp" headers/cx/
    done
fi
unset CX_CXX CX_SCANNER GCC_EXEC_PREFIX COMPILER_PATH CPATH C_INCLUDE_PATH \
    CPLUS_INCLUDE_PATH LIBRARY_PATH LD_LIBRARY_PATH
export LC_ALL=C NO_COLOR=1 PATH="$sdk/bin"

compile() {
    if [ -d "$out/headers" ]; then set -- -I "$out/headers" "$@"; fi
    "$sdk/bin/cxc" --backend=native --target=linux --compile-device=cpu -std=c++29 \
        --sysroot="$sdk/sysroot" --sdk-component=freestanding-runtime -ffreestanding \
        -nostdinc -nostdinc++ -O0 -I "$root/src" -I "$root/support" \
        -I "$root/examples/core-next/compat" -I "$root/third_party/include" \
        -DCX_HAS_IPC=1 -DCX_WITH_TENSOR=1 -DCX_EMBED_SCHEMA '-DCX_VERSION="0.1.0-dev"' \
        -DNOMINMAX -DWIN32_LEAN_AND_MEAN "$@"
}

if [ "$#" = 4 ]; then
    # Report the real refusal/acceptance of the production source, independently.
    compile --strict --safety-report="$out/main.safety.jsonl" \
        --diagnostic-facts="$out/main.diag.json" -c "$root/src/main.cpp" -o "$out/main.o"
    exit 0
fi

for unit in arguments path_conversion project_machine formal_command; do
    compile --dependency-facts="$out/$unit.deps.json" --diagnostic-facts="$out/$unit.diag.json" \
        -c "$root/src/$unit.cpp" -o "$out/$unit.o"
done

for name in cli-lists descriptor-lists nested-json byte-vector-equality cli-numbers cli-manifest cli-fields overrides target-catalog; do
    source="$root/tests/fixtures/s40-native-$name/main.cpp"
    expected=42
    if [ "$name" = overrides ]; then
        source="$root/tests/cli_interpreter_overrides.cpp"
        expected=0
    fi
    set --
    case "$name" in
        target-catalog) set -- "$out/project_machine.o" ;;
        cli-numbers|cli-manifest|cli-fields|overrides) set -- "$out/arguments.o" "$out/path_conversion.o" ;;
    esac
    compile --dependency-facts="$out/$name.deps.json" --diagnostic-facts="$out/$name.diag.json" \
        -c "$source" -o "$out/$name.o"
    compile --linker=cxclinker --link-facts "$out/$name.link.json" "$out/$name.o" "$@" -o "$out/$name"
    result=0
    "$out/$name" || result=$?
    echo "$name returned $result"
    [ "$result" = "$expected" ] || exit 1
done
compile --dependency-facts="$out/main.deps.json" --diagnostic-facts="$out/main.diag.json" \
    -c "$root/src/main.cpp" -o "$out/main.o"
echo "Ordinary Native CX main compiled"
