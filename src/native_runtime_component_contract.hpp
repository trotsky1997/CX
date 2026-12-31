// SPDX-License-Identifier: Apache-2.0
#pragma once
namespace cx {
inline constexpr const char* native_runtime_obligation_scope="native-selected-runtime-obligations-v1";
struct NativeScopedRuntimeComponent {
    const char* name;const char* kind;const char* scope;
    const char* work;const char* archive;const char* link;
    unsigned members;
};
inline constexpr NativeScopedRuntimeComponent native_scoped_runtime_components[]={
    {"freestanding-errno","native-freestanding-errno-runtime",nullptr,"errno","libcxrt-errno.a","Errno",1},
    {"freestanding-stdio","native-freestanding-stdio-runtime","native-scoped-unbuffered-file-v1","stdio","libcxrt-stdio.a","Stdio",12},
    {"freestanding-headers","directory",nullptr,"freestanding",nullptr,nullptr,0},
    {"freestanding-cstdlib","native-freestanding-cstdlib-runtime","native-bounded-cstdlib-v1","cstdlib","libcxrt-cstdlib.a","Cstdlib",18},
    {"freestanding-output","native-freestanding-output-runtime","native-explicit-file-output-v1","output","libcxrt-output.a","Output",1},
    {"freestanding-string","native-freestanding-char-string-headers","native-owned-char-string-v1","string",nullptr,nullptr,0},
    {"freestanding-functional","native-freestanding-functional-runtime","native-owning-functional-v2","functional","libcxrt-functional.a","Functional",1},
    {"freestanding-vector","native-freestanding-finite-vector-headers","native-finite-vector-v1","vector",nullptr,nullptr,0},
    {"freestanding-platform","native-freestanding-linux-platform-runtime","native-linux-platform-paths-v13","platform","libcxrt-platform.a","Platform",4},
    {"freestanding-process","native-freestanding-pinned-process-runtime","native-pinned-sibling-process-v1","process","libcxrt-process.a","Process",1},
    {"freestanding-memory","native-freestanding-allocation-runtime","native-selected-allocation-v1","memory","libcxrt-memory.a","Memory",1},
    {"freestanding-stdexcept","native-freestanding-stdexcept-runtime","native-finite-stdexcept-v1","stdexcept","libcxrt-stdexcept.a","Stdexcept",1},
    {"freestanding-worker","native-freestanding-worker-runtime","native-joinable-worker-v4","worker","libcxrt-worker.a","Worker",4},
    {"freestanding-system-error","native-freestanding-system-error-runtime","native-selected-system-error-v1","systemError","libcxrt-system-error.a","SystemError",1},
    {"freestanding-fs-paths","native-freestanding-fs-paths-runtime","native-counted-fs-paths-v4","fsPaths","libcxrt-fs-paths.a","FsPaths",4},
};
}
