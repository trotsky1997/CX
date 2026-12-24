// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <cassert>

using cx::cps::platform_matches;
using cx::Json;

int main() {
    // ISA aliases and case-insensitive platform names.
    assert(platform_matches(Json{{"isa", "x86_64"}}, Json{{"isa", "AMD64"}}).value());
    assert(platform_matches(Json{{"isa", "arm64"}}, Json{{"isa", "AARCH64"}}).value());
    assert(platform_matches(Json{{"kernel", "Windows"}, {"vendor", "Microsoft"}},
                            Json{{"kernel", "windows"}, {"vendor", "MICROSOFT"}}).value());

    // An absent package attribute is agnostic; provided version fields are minimums.
    assert(platform_matches(Json::object(), Json::object()).value());
    assert(platform_matches(Json{{"kernel_version", "10.0"}},
                            Json{{"kernel_version", "10.0.1"}}).value());
    assert(!platform_matches(Json{{"kernel_version", "10.0"}},
                             Json{{"kernel_version", "9.9"}}).value());
    assert(platform_matches(Json{{"c_runtime", "MSVC"}, {"c_runtime_version", "14.3"}},
                            Json{{"c_runtime", "msvc"}, {"c_runtime_version", "14.40"}}).value());
    assert(platform_matches(Json{{"cpp_runtime", "libstdc++"}, {"cpp_runtime_version", "13"}},
                            Json{{"cpp_runtime", "LIBSTDC++"}, {"cpp_runtime_version", "13.2"}}).value());

    // Windows MSVC and MinGW/Linux attributes remain distinct.
    assert(!platform_matches(Json{{"kernel", "windows"}, {"c_runtime", "msvc"}},
                             Json{{"kernel", "linux"}, {"c_runtime", "mingw"}}).value());
    assert(!platform_matches(Json{{"kernel", "linux"}, {"c_runtime", "glibc"}},
                             Json{{"kernel", "linux"}, {"c_runtime", "musl"}}).value());

    // A required field missing from the target is a typed error.
    auto missing = platform_matches(Json{{"kernel", "windows"}}, Json::object());
    assert(!missing && missing.error().code == "platform.target_missing");
    auto unsupported = platform_matches(Json{{"abi", "gnu"}}, Json{{"abi", "gnu"}});
    assert(!unsupported && unsupported.error().code == "platform.unsupported");
}
