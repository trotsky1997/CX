// SPDX-License-Identifier: Apache-2.0
#include "../src/interpreter_cpp2.hpp"
#include <cassert>

// Argument construction only. These cases do not invoke a compiler or frontend.
namespace {
void cpp2_command_arguments() {
    using namespace cx;
    InterpreterCpp2Request request;
    request.cwd = path("workspace");
    request.source = path("workspace/src/main.cpp2");
    request.cpp = 23;
    request.frontend_arguments = {"-DVALUE=7", "-I", "include", "-isystem", "system",
                                  "-Iextra", "-fcx-safety=strict"};
    Cpp2Translation translation;
    translation.generated = path("scratch/cpp2/main.cpp");
    translation.include = path("sdk/include");
    auto native = interpreter_cpp2_arguments(request, translation);
    Strings expected{"-std=c++23", "-DVALUE=7", "-I", u8(request.cwd / path("include")),
                     "-isystem", u8(request.cwd / path("system")),
                     "-I" + u8(request.cwd / path("extra")),
                     "-I", u8(translation.generated.parent_path()),
                     "-I", u8(translation.include),
                     "-I", u8(request.source.parent_path())};
    assert(native == expected);
    auto check = interpreter_cpp2_check_arguments(request, translation);
    expected.insert(expected.end(), {"--backend=gcc", "-fcx-safety=strict", "-fsyntax-only",
                                     u8(translation.generated)});
    assert(check == expected);

    request.cpp = 20;
    request.frontend_arguments.clear();
    auto minimal = interpreter_cpp2_check_arguments(request, translation);
    assert(minimal.front() == "-std=c++20");
    assert(minimal[minimal.size() - 2] == "-fsyntax-only");
    assert(minimal.back() == u8(translation.generated));

    for (const auto &invalid : {Strings{"-fcx-safety=off"}, Strings{"-I"},
                                Strings{"-std=c++17"}, Strings{"--"}}) {
        request.frontend_arguments = invalid;
        bool rejected = false;
        try {
            (void)interpreter_cpp2_check_arguments(request, translation);
        } catch (const internal::Failure &) {
            rejected = true;
        }
        assert(rejected);
    }
}
} // namespace

int main() {
    cpp2_command_arguments();
}
