#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Run against the installed Linux x64 SDK. No hosted parser or test providers.
set -eu
if [ "$#" != 2 ]; then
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
export PATH="$sdk/bin" LC_ALL=C NO_COLOR=1
compile() {
    "$sdk/bin/cxc" --backend=native --target=linux --compile-device=cpu -std=c++29 \
        --sysroot="$sdk/sysroot" --sdk-component=freestanding-runtime -ffreestanding \
        -nostdinc -nostdinc++ -O0 -I "$root/src" -I "$root/support" \
        -I "$root/third_party/include" "$@"
}
unit() {
    compile --dependency-facts="$out/$2.deps.json" --diagnostic-facts="$out/$2.diag.json" \
        -c "$root/$1/$2.cpp" -o "$out/$2.o"
}
for name in diagnostic_safety compiler_messages text_primitives path_conversion diagnostic_rules; do
    unit src "$name"
done
for name in compiler_messages_native diagnostic_rules_link; do
    unit tests "$name"
    set -- "$out/$name.o" "$out/compiler_messages.o" "$out/diagnostic_safety.o"
    expected=42
    if [ "$name" = diagnostic_rules_link ]; then
        set -- "$@" "$out/diagnostic_rules.o" "$out/text_primitives.o" "$out/path_conversion.o"
        expected=0
    fi
    compile --linker=cxclinker --link-facts "$out/$name.link.json" "$@" -o "$out/$name"
    result=0
    "$out/$name" || result=$?
    echo "$name returned $result"
    [ "$result" = "$expected" ] || exit 1
done
