// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"
#include <cassert>
using cx::Json;
using cx::cps::platform_matches;
int main() {
    auto good = platform_matches(Json{{"isa", "amd64"}, {"kernel", "linux"}, {"kernel_version", "6.0"}},
                                 Json{{"isa", "x86_64"}, {"kernel", "LINUX"}, {"kernel_version", "6.1"}});
    assert(good && *good);
    auto mismatch = platform_matches(Json{{"isa", "amd64"}, {"kernel", "linux"}, {"kernel_version", "6.0"}},
                                     Json{{"isa", "arm64"}, {"kernel", "windows"}, {"kernel_version", "5.0"}});
    assert(mismatch && !*mismatch);
    auto agnostic = platform_matches(Json::object(), Json{{"vendor", 42}});
    assert(agnostic && *agnostic);
    auto reject = [&](const Json &provided, const Json &target, const char *code, const char *field) {
        auto result = platform_matches(provided, target);
        assert(!result && result.error().code == code);
        if (field) assert(result.error().message.find(field) != std::string::npos);
    };
    // The lexically earlier isa field is incompatible in each case, but
    // the later declaration must still be validated.
    reject(Json{{"isa", "amd64"}, {"vendor", Json::array()}},
           Json{{"isa", "arm64"}, {"vendor", "valid"}}, "platform.type", "vendor");
    reject(Json{{"isa", "amd64"}, {"vendor", "valid"}},
           Json{{"isa", "arm64"}, {"vendor", 9}}, "platform.type", "vendor");
    reject(Json{{"isa", "amd64"}, {"vendor", "valid"}},
           Json{{"isa", "arm64"}}, "platform.target_missing", "vendor");
    reject(Json{{"isa", "amd64"}, {"kernel_version", "4.invalid"}},
           Json{{"isa", "arm64"}, {"kernel_version", "5.0"}}, "invalid-version", nullptr);
    reject(Json{{"isa", "amd64"}, {"kernel_version", "4.0"}},
           Json{{"isa", "arm64"}, {"kernel_version", "invalid"}}, "invalid-version", nullptr);
}
