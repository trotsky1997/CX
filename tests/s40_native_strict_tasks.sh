#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Keep execution separate from verification so a minimal Linux guest needs no Python.
set -eu
if [ "$#" -ne 5 ]; then
    echo "usage: $0 BUILD_DIR SDK CX_ROOT CXC_ROOT NEW_RESULTS_DIR" >&2
    exit 2
fi
build=$(cd "$1" && pwd -P)
sdk=$(cd "$2" && pwd -P)
cx=$(cd "$3" && pwd -P)
cxc=$(cd "$4" && pwd -P)
mkdir "$5"
cd "$5"
out=$(pwd -P)
export LC_ALL=C NO_COLOR=1
driver=$sdk/bin/cxc
single=$cxc/dev/tests/fixtures/native_strict_scope
group=$cx/tests/fixtures/s20-native-summaries/cross
expected=$cxc/dev/tests/fixtures/native_expected_return

run() {
    label=$1
    shift
    rc=0
    "$build/strict-command" strict --json "$@" >"$label.json" 2>"$label.err" || rc=$?
    echo "$rc" >"$label.rc"
}
task() {
    name=$1
    shift
    run "$name" "$@" --cxc "$driver" --out "$out/$name"
    cmp "$name.json" "$name/receipt.json"
}

task safe check "$single/safe-addition.cpp"
task refused check "$single/cfg-zero-uninit.cpp"
task pending check "$single/abi-unknown-extern.cpp"
task semantic check "$single/template-deduced-mismatch.cpp"
task accepted-group check "$group/provider.cpp" "$group/main.cpp" --edition 26
task unsafe-group check "$group/changes/unsafe-provider.cpp" "$group/main.cpp" --edition 26
task profiled check "$expected/provider.cpp" "$expected/consumer.cpp" --include "$cx/src/runtime" --no-exceptions
task observe observe "$expected/provider.cpp" "$expected/consumer.cpp" --include "$cx/src/runtime"
task unguarded observe "$expected/provider.cpp" "$expected/unguarded-caller.cpp" --include "$cx/src/runtime"

# A duplicate option or a single-source EH profile must fail before output creation.
run duplicate check "$single/safe-addition.cpp" --cxc "$driver" --cxc "$driver" --out "$out/duplicate"
run single-profile check "$single/safe-addition.cpp" --cxc "$driver" --no-exceptions --out "$out/single-profile"
run inspect inspect "$out/safe/receipt.json"
run same compare "$out/safe/receipt.json" "$out/safe/receipt.json"
run different compare "$out/safe/receipt.json" "$out/refused/receipt.json"
run rules rules "$out/observe/receipt.json"
run wrong-schema inventory "$out/safe/receipt.json"
sed 's/"finalAdmission":false/"finalAdmission":true/' safe/receipt.json > altered.json
run altered-view inspect "$out/altered.json"
for case_name in safe refused observe; do
    cmp "$case_name.json" "$case_name/receipt.json"
done

# Only real reports feed this existing contract and its negative mutations.
version=$(sed -n 's/^{"schema":"cxc.driver.v1","driver":"cxc","version":"\([^"]*\)".*/\1/p' safe/version.stdout)
bytes=$(wc -c < "$driver")
rc=0
"$build/formal_evidence_contract" safe/safety.jsonl pending/safety.jsonl safe/sdk.stdout \
    "$sdk" "$driver" "$version" "$bytes" || rc=$?
echo "$rc" > formal_evidence_contract.rc
[ "$rc" = 42 ]
