// SPDX-License-Identifier: Apache-2.0
// Pure argv construction; this source never invokes a compiler.
#include "../src/analyzer_compiler.hpp"
#include <algorithm>
#include <cassert>
using namespace cx;
int main() {
    const auto root = fs::absolute(path("analyzer-argv-fixture"));
    const auto compiler = root / "bin/cxc";
    const auto source = root / "main.cpp";
    const Strings command{u8(compiler), "--backend=gcc", "--compile-device=auto", "-std=c++23", "-DVALUE=3", "-I", "include", "-c", "main.cpp", "-o", "main.o", "-MMD", "-MF", "main.d", "--compile-facts", "compile-observed.json", "--link-facts", "link-observed.json"};
    const auto actual = analyzer_semantic_invocation(compiler, command, root, source);
    assert(actual.available && actual.source == source);
    for (const auto& removed : {"main.o", "main.d", "-c", "-MMD", "--backend=gcc", "--compile-device=auto", "--compile-facts", "compile-observed.json", "--link-facts", "link-observed.json"})
        assert(std::find(actual.arguments.begin(), actual.arguments.end(), removed) == actual.arguments.end());
    assert(actual.arguments.size() >= 3 && actual.arguments[0] == "emit" && actual.arguments[1] == "editor-facts");
    assert(actual.arguments.back() == u8(source));
    for (const auto& retained : {"-std=c++23", "-DVALUE=3", "-I", "include", "--backend=native", "--compile-device=cpu"})
        assert(std::find(actual.arguments.begin(), actual.arguments.end(), retained) != actual.arguments.end());
    assert(actual.data().at("compilerExecuted") == false);
    assert(actual.data().at("compileDevice") == "cpu");
    for (const string device : {"cpu", "gpu", "auto"}) {
        const auto invocation = analyzer_semantic_invocation(compiler, command, root, source, device);
        assert(invocation.available);
        assert(invocation.data().at("compileDevice") == device);
        assert(std::find(invocation.arguments.begin(), invocation.arguments.end(), "--compile-device=" + device) != invocation.arguments.end());
        assert(std::count_if(invocation.arguments.begin(), invocation.arguments.end(), [](const string& arg) {
            return arg.starts_with("--compile-device=");
        }) == 1);
    }
    const auto normal_check = analyzer_semantic_invocation(compiler,
        {"-std=c++23", "-fdiagnostics-color=never", "-O0", "-fmodules", "-fdiagnostics-plain-output",
         "-g1", "-x", "c++", "-fsyntax-only", "main.cpp"}, root, source, "gpu");
    assert(normal_check.available);
    for (const auto& removed : {"-fdiagnostics-color=never", "-fmodules", "-fdiagnostics-plain-output", "-fsyntax-only"})
        assert(std::find(normal_check.arguments.begin(), normal_check.arguments.end(), removed) == normal_check.arguments.end());
    for (const auto& retained : {"-std=c++23", "-O0", "-g1", "-x", "c++"})
        assert(std::find(normal_check.arguments.begin(), normal_check.arguments.end(), retained) != normal_check.arguments.end());
    const auto separated = analyzer_semantic_invocation(compiler, {"--compile-device", "cpu", "--backend", "gcc", "main.cpp"}, root, source, "gpu");
    assert(separated.available);
    assert(std::find(separated.arguments.begin(), separated.arguments.end(), "--compile-device") == separated.arguments.end());
    assert(std::find(separated.arguments.begin(), separated.arguments.end(), "--compile-device=gpu") != separated.arguments.end());
    for (const auto& name : {"cxc-cuda", "cxc-cuda.exe", "cxc.exe"})
        assert(analyzer_semantic_invocation(root / "bin" / name, {"main.cpp"}, root, source, "gpu").available);
    for (const auto* flag : {"--compile-facts", "--link-facts"})
        assert(!analyzer_semantic_invocation(compiler, {"main.cpp", flag}, root, source).available);
    assert(!analyzer_semantic_invocation(compiler, command, root, source, "invalid").available);
    assert(!analyzer_semantic_invocation(compiler, command, root, source, "").available);
    assert(!analyzer_semantic_invocation(compiler, {"main.cpp", "other.cpp"}, root, source).available);
    assert(!analyzer_semantic_invocation(compiler, {"@arguments.rsp"}, root, source).available);
    assert(!analyzer_semantic_invocation(compiler, {"main.cpp", "-oelsewhere"}, root, source).available);
    assert(!analyzer_semantic_invocation(compiler, {"-I", "//server/include", "main.cpp"}, root, source).available);
    assert(!analyzer_semantic_invocation(compiler, {"--sysroot=//server/sysroot", "main.cpp"}, root, source).available);
    assert(!analyzer_semantic_invocation(root / "bin/g++", {"main.cpp"}, root, source).available);
    assert(!analyzer_semantic_invocation(compiler, {"main.cpp2"}, root, root / "main.cpp2").available);
    assert(!analyzer_semantic_invocation(compiler, {"main.cpp", "-o"}, root, source).available);
    assert(!analyzer_semantic_invocation(compiler, {"main.cpp"}, path("relative"), source).available);
}
