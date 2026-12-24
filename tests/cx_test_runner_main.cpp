// SPDX-License-Identifier: Apache-2.0
#include "cx/test/runner_main.hpp"
#include <initializer_list>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace cx::test;
void expect(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
struct Arguments {
    std::vector<std::string> storage{"unit-tests"};
    std::vector<char*> values;
    Arguments(std::initializer_list<std::string> args) {
        storage.insert(storage.end(), args.begin(), args.end());
        for (auto& value : storage) values.push_back(value.data());
    }
};
struct Invocation { int code; std::string output, error; };
Invocation invoke(const Registry& registry, std::initializer_list<std::string> args) {
    Arguments command(args); std::ostringstream output, error;
    const auto code = run_main(registry, static_cast<int>(command.values.size()), command.values.data(), output, error);
    return {code, output.str(), error.str()};
}
void argument_contract() {
    using namespace runner_detail;
    Options options; std::string error;
    Arguments defaults({});
    expect(parse_options(1, defaults.values.data(), options, error) && options.repeat == 1 &&
        options.name.empty() && options.id.empty() && options.tag.empty(), "default selector is the whole registry");
    Arguments selected({"--name", "a.*b", "--tag", "fast.*", "--id", "suite/a.%2Ab", "--repeat", "3", "--format", "json", "--fail-fast"});
    expect(parse_options(static_cast<int>(selected.values.size()), selected.values.data(), options, error) &&
        options.name == "a.*b" && options.tag == "fast.*" && options.id == "suite/a.%2Ab" &&
        options.repeat == 3 && options.fail_fast && options.format == Format::json,
        "name/tag/id have distinct values and can form an intersection");
    for (const auto& args : std::vector<std::vector<std::string>>{
            {"--repeat"}, {"--repeat", "0"}, {"--repeat", "1001"}, {"--repeat", "2x"},
            {"--name", "one", "--name", "two"}, {"--id", "a/b", "--id", "c/d"},
            {"--format", "xml"}, {"--unknown"}}) {
        Arguments command({}); command.storage.insert(command.storage.end(), args.begin(), args.end());
        command.values.clear(); for (auto& value : command.storage) command.values.push_back(value.data());
        expect(!parse_options(static_cast<int>(command.values.size()), command.values.data(), options, error) && !error.empty(),
            "malformed runner options return an explicit argument error");
    }
}
void execution_and_literal_selection() {
    Registry tests; std::vector<std::string> order;
    tests.add_function("cli", "alpha.*passes", [&](Context&) { order.push_back("literal"); CX_CHECK(6 * 7 == 42); }, {}, {"fast.*"});
    tests.add_function("cli", "alphaZZpasses", [&](Context&) { order.push_back("other"); }, {}, {"fast"});
    tests.add_function("cli", "will fail", [&](Context&) { order.push_back("failure"); CX_REQUIRE(false); });
    tests.add_function("cli", "will skip", [&](Context&) { order.push_back("skip"); CX_SKIP("fixture unavailable"); });
    const auto selected = invoke(tests, {"--name", "alpha.*", "--tag", "fast.*", "--repeat", "2", "--format", "json"});
    expect(selected.code == 0 && selected.error.empty() && order == std::vector<std::string>({"literal", "literal"}),
        "literal selector intersection runs only the actual matching body for each repeat");
    expect(selected.output.find("\"selected\":1") != std::string::npos &&
        selected.output.find("\"passed\":2") != std::string::npos && selected.output.find("\"repetition\":1") != std::string::npos,
        "JSON contains identities and actual repeated results");
    order.clear();
    const auto exact = invoke(tests, {"--id", stable_id("cli", "alphaZZpasses"), "--format", "json"});
    expect(exact.code == 0 && order == std::vector<std::string>({"other"}), "exact stable id selects the registered body");
    const auto failed = invoke(tests, {"--id", stable_id("cli", "will fail"), "--format", "json"});
    expect(failed.code == 1 && failed.output.find("\"failed\":1") != std::string::npos &&
        failed.output.find("\"fatal\":true") != std::string::npos, "fatal assertion preserves result and actual failing exit");
    const auto skipped = invoke(tests, {"--id", stable_id("cli", "will skip"), "--format", "json"});
    expect(skipped.code == 0 && skipped.output.find("\"skipped\":1") != std::string::npos &&
        skipped.output.find("fixture unavailable") != std::string::npos, "skipped case reports its reason without a false failure");
    const auto absent = invoke(tests, {"--name", "absent", "--format", "json"});
    expect(absent.code == 2 && absent.output.find("no tests selected") != std::string::npos, "empty selection is a runner error");
}
void listing_fail_fast_and_registration() {
    Registry tests; int bodies = 0;
    tests.add_function("a", "first/fails", [&](Context&) { ++bodies; CX_CHECK(false); });
    tests.add_function("b", "later", [&](Context&) { ++bodies; });
    const auto listed = invoke(tests, {"--list", "--format", "json"});
    expect(listed.code == 0 && bodies == 0 && listed.output.find("cx-test-registry/1") != std::string::npos &&
        listed.output.find("a/first%2Ffails") != std::string::npos, "registry listing returns stable escaped ids without running a body");
    expect(invoke(tests, {"--list", "--format", "junit"}).code == 2 && bodies == 0,
        "JUnit is an execution report rather than a fabricated registry listing");
    const auto stopped = invoke(tests, {"--fail-fast", "--repeat", "3", "--format", "json"});
    expect(stopped.code == 1 && bodies == 1 && stopped.output.find("\"selected\":2") != std::string::npos,
        "fail-fast leaves later selected bodies unexecuted and reports the selected set honestly");
    tests.add_function("a", "first/fails", [&](Context&) { ++bodies; });
    const auto duplicate = invoke(tests, {"--format", "json"});
    expect(duplicate.code == 2 && bodies == 1 && duplicate.output.find("duplicate test id") != std::string::npos,
        "registration errors cannot run bodies or turn into a passing report");
}
}
int main() {
    try {
        argument_contract(); execution_and_literal_selection(); listing_fail_fast_and_registration();
        std::cout << "cx-test runner main units\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
