#!/usr/bin/env bash
# Build CX from a source tree without changing the host's package installation.
set -euo pipefail
src="$(cd -- "$(dirname -- "$0")" && pwd -P)"
build="$src/build/bootstrap"
prefix=""
tests=OFF
cxc=""
jobs=4
tools=()
while (($#)); do
    case "$1" in
        --build-dir) build="$2"; shift 2 ;;
        --prefix) prefix="$2"; shift 2 ;;
        --cxc) cxc="$(realpath "$2")"; shift 2 ;;
        -j|--jobs) jobs="$2"; shift 2 ;;
        --test) tests=ON; shift ;;
        --wheelhouse) tools=(--wheelhouse "$2"); shift 2 ;;
        --fetch-tools) tools=(--fetch); shift ;;
        --help|-h)
            echo 'Usage: ./bootstrap.sh [--build-dir DIR] [-j JOBS] [--prefix DIR] [--cxc SDK] [--test]'
            echo '                      [--wheelhouse DIR | --fetch-tools]'
            echo 'By default CMake and Ninja must be on PATH. Only --fetch-tools accesses PyPI.'
            exit 0 ;;
        *) printf 'Unknown argument %s\n' "$1" >&2; exit 2 ;;
    esac
done
[[ "$(uname -s)" == Linux ]] || { echo "CX bootstrap needs Linux" >&2; exit 2; }
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || { echo "Expected positive jobs" >&2; exit 2; }
mkdir -p "$build"
build="$(cd "$build" && pwd -P)"
if ((${#tools[@]})); then
    toolpath="$(python3 "$src/tools/bootstrap_tools.py" "$build/bootstrap-tools" "${tools[@]}")"
    export PATH="$toolpath:$PATH"
fi
for command in cmake ninja g++ clang++ llvm-config; do
    command -v "$command" >/dev/null || { echo "Missing $command" >&2; exit 2; }
done
cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" -DBUILD_TESTING="$tests" -DCX_CXC_SDK="$cxc"
cmake --build "$build" --parallel "$jobs"
"$build/bin/cx" --version
if [[ "$tests" == ON ]]; then
    command -v python3 >/dev/null
    ctest --test-dir "$build" --no-tests=error --output-on-failure
fi
if [[ -n "$prefix" ]]; then
    cmake --install "$build" --prefix "$prefix" --component Runtime
    "$prefix/bin/cx" --version
fi
