// SPDX-License-Identifier: Apache-2.0
// Compatibility source intentionally includes the legacy JSON scenario adapter.
// cx-test's unit.hpp/unit.cpp themselves have no dependency on that adapter/JSON.
#include "cx/test.hpp"
#include "cx/test/unit.hpp"
#include <sstream>
#include <stdexcept>

namespace {
struct Capture {
    std::ostringstream output;
    std::streambuf* previous = std::cout.rdbuf(output.rdbuf());
    ~Capture() { std::cout.rdbuf(previous); }
};
}
int main() {
    try {
        char program[] = "legacy-scenario", label[] = "sample", sample[] = "{\"value\":42,\"want\":42}";
        char entry[] = "legacy_answer";
        char* arguments[]{program, label, sample, entry};
        std::string text;
        int status;
        {
            Capture capture;
            status = cx::scenario(4, arguments, "legacy_answer", [](const cx::json& value) { return value.at("value"); });
            text = capture.output.str();
        }
        if (status != 0 || !text.starts_with("CX_RESULT ")) throw std::runtime_error("legacy scenario entry/result framing changed");
        const auto legacy_result = cx::json::parse(text.substr(std::string("CX_RESULT ").size()));
        if (legacy_result.at("actual") != 42) throw std::runtime_error("legacy scenario lost its actual value");
        cx::test::Registry registry;
        registry.add_function("compatibility", "legacy and unit headers", [](cx::test::Context& context) {
            context.check(cx::value_matches(cx::json(42), cx::json(42), 0.), "legacy criterion and new context coexist");
        });
        const auto unit = cx::test::run(registry);
        if (unit.passed != 1 || !unit.ok()) throw std::runtime_error("new registry failed after the legacy adapter");
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
