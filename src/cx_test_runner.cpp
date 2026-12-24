// SPDX-License-Identifier: Apache-2.0
#include "cx_test_runner.hpp"
#include <charconv>
#include <limits>
#include <set>
#include <stdexcept>

namespace cx {
namespace {
[[noreturn]] void config_error(const string& message) { fail("test-runner", message); }
string optional_text(const Json& value, const char* field) {
    if (!value.contains(field)) return {};
    if (!value.at(field).is_string()) config_error(string("native.test-runner.") + field + " must be a string");
    const auto text = value.at(field).get<string>();
    if (text.empty() || text.find('\0') != string::npos) config_error(string("native.test-runner.") + field + " must be nonempty and contain no NUL");
    return text;
}
std::uint64_t count(const Json& value, const char* field, std::uint64_t maximum = 100000) {
    if (!value.is_object() || !value.contains(field)) throw std::runtime_error(string("cx-test JSON result lacks ") + field);
    const auto& number = value.at(field);
    if (number.is_number_unsigned()) {
        const auto parsed = number.get<std::uint64_t>();
        if (parsed <= maximum) return parsed;
    } else if (number.is_number_integer()) {
        const auto parsed = number.get<std::int64_t>();
        if (parsed >= 0 && static_cast<std::uint64_t>(parsed) <= maximum) return static_cast<std::uint64_t>(parsed);
    }
    throw std::runtime_error(string("cx-test JSON result has invalid ") + field);
}
}
CxTestTarget cx_test_target(const Json& native) {
    CxTestTarget result;
    const char* key = native.contains("testRunner") ? "testRunner" : "test-runner";
    if (!native.contains(key)) return result;
    const auto& configured = native.at(key);
    if (!configured.is_object() || !configured.contains("kind") || configured.at("kind") != "cx-test")
        config_error("native.test-runner must explicitly select kind = 'cx-test'");
    if (!native.contains("kind") || native.at("kind") != "test") config_error("cx-test runner configuration requires native.kind = 'test'");
    if (native.contains("arguments") && (!native.at("arguments").is_array() || !native.at("arguments").empty()))
        config_error("native.arguments is reserved for legacy executables; use cx-test name/id/tag/repeat settings");
    result.enabled = true;
    result.name = optional_text(configured, "name"); result.tag = optional_text(configured, "tag"); result.id = optional_text(configured, "id");
    if (configured.contains("repeat")) {
        std::uint64_t repeat = 0;
        try { repeat = count(configured, "repeat", 1000); }
        catch (const std::exception&) { config_error("native.test-runner.repeat must be an integer from 1 to 1000"); }
        if (!repeat) config_error("native.test-runner.repeat must be from 1 to 1000");
        result.repeat = static_cast<int>(repeat);
    }
    const char* fail_fast = configured.contains("failFast") ? "failFast" : "fail-fast";
    if (configured.contains(fail_fast)) {
        if (!configured.at(fail_fast).is_boolean()) config_error("native.test-runner.fail-fast must be a boolean");
        result.fail_fast = configured.at(fail_fast).get<bool>();
    }
    for (const auto& [key, destination] : std::vector<std::pair<string,std::optional<std::uint64_t>*>>{
            {"seed", &result.seed}, {configured.contains("maxInvocations") ? "maxInvocations" : "max-invocations", &result.max_invocations}}) {
        if (!configured.contains(key)) continue;
        std::uint64_t value = 0;
        try { value = count(configured, key.c_str(), (std::numeric_limits<std::uint64_t>::max)()); }
        catch (const std::exception&) { config_error("native.test-runner." + key + " must be a nonnegative integer"); }
        if (destination == &result.max_invocations && !value) config_error("native.test-runner.max-invocations must be positive");
        *destination = value;
    }
    return result;
}
Strings cx_test_arguments(const CxTestTarget& target, const Options& options, const string& exact_unit) {
    if (!target.enabled) config_error("cx-test invocation requires an explicitly configured runner target");
    const bool cli_selection = !options.filter.empty() || !options.tag.empty() || !exact_unit.empty();
    const auto name = cli_selection ? options.filter : target.name;
    const auto tag = cli_selection ? options.tag : target.tag;
    const auto id = cli_selection ? exact_unit : target.id;
    const auto repeat = options.repeat ? options.repeat : target.repeat;
    if (repeat < 1 || repeat > 1000) config_error("cx-test repeat must be from 1 to 1000");
    Strings result{"--format", "json", "--repeat", std::to_string(repeat)};
    auto seed=target.seed;
    if(!options.test_seed.empty()) {
        std::uint64_t parsed=0;
        auto value=std::from_chars(options.test_seed.data(),options.test_seed.data()+options.test_seed.size(),parsed);
        if(value.ec!=std::errc{} || value.ptr!=options.test_seed.data()+options.test_seed.size())
            config_error("cx-test seed must be an unsigned integer");
        seed=parsed;
    }
    if(seed) result.insert(result.end(), {"--seed", std::to_string(*seed)});
    auto limit=target.max_invocations;
    if(options.test_max_invocations) limit=options.test_max_invocations;
    if(limit) result.insert(result.end(), {"--max-invocations", std::to_string(*limit)});
    for (const auto& [flag, value] : std::vector<std::pair<string,string>>{{"--name", name}, {"--tag", tag}, {"--id", id}}) {
        if (value.find('\0') != string::npos) config_error("cx-test selector contains an embedded NUL");
        if (!value.empty()) result.insert(result.end(), {flag, value});
    }
    if (target.fail_fast) result.push_back("--fail-fast");
    return result;
}
CxTestObservation cx_test_observation(std::string_view output, int process_exit, const string& target_id) {
    CxTestObservation result;
    try {
        if (output.size() > 16 * 1024 * 1024) throw std::runtime_error("cx-test JSON result exceeds 16 MiB");
        result.report = Json::parse(output.begin(), output.end(), nullptr, false);
        const auto& report = result.report;
        if (!report.is_object()) throw std::runtime_error("cx-test executable did not return one JSON result object");
        const auto selected = count(report, "selected"), repeat = count(report, "repeat", 1000);
        if (!repeat) throw std::runtime_error("cx-test JSON result has zero repeat");
        if (!report.contains("tests") || !report.at("tests").is_array() || report.at("tests").size() > 100000 ||
            !report.contains("registration_issues") || !report.at("registration_issues").is_array() ||
            !report.contains("error") || !report.at("error").is_string() || !report.contains("ok") || !report.at("ok").is_boolean())
            throw std::runtime_error("cx-test JSON result lacks its tests, registration issues or outcome fields");
        if (report.at("tests").size() > selected * repeat) throw std::runtime_error("cx-test result has more repetitions than selected");
        std::set<std::pair<string,std::uint64_t>> seen;
        std::set<string> identities;
        std::uint64_t passed = 0, failed = 0, skipped = 0;
        for (const auto& test : report.at("tests")) {
            if (!test.is_object() || !test.contains("info") || !test.at("info").is_object() ||
                !test.contains("status") || !test.at("status").is_string() || !test.contains("events") || !test.at("events").is_array())
                throw std::runtime_error("cx-test result has an invalid test record");
            const auto& info = test.at("info");
            for (const char* field : {"id", "suite", "name"})
                if (!info.contains(field) || !info.at(field).is_string() || info.at(field).get_ref<const string&>().empty())
                    throw std::runtime_error("cx-test result test identity is incomplete");
            const auto id = info.at("id").get<string>();
            const auto repetition = count(test, "repetition", 999);
            if (repetition >= repeat || !seen.emplace(id, repetition).second) throw std::runtime_error("cx-test result duplicates or misnumbers a repetition");
            identities.insert(id);
            const auto status = test.at("status").get<string>();
            if (status == "passed") ++passed;
            else if (status == "failed") ++failed;
            else if (status == "skipped") ++skipped;
            else throw std::runtime_error("cx-test result has an unknown test status");
            const auto key = target_id + '/' + id;
            auto& entry = result.cases[key];
            if (entry.is_null()) entry = {{"runner", "cx-test"}, {"unitId", id}, {"info", info},
                {"repetitions", Json::array()}, {"outcome", "skipped"}, {"status", 0}};
            if (entry.at("info") != info) throw std::runtime_error("cx-test identity metadata changes between repetitions");
            entry["repetitions"].push_back(test);
            if (status == "failed") { entry["outcome"] = "failed"; entry["status"] = 1; }
            else if (status == "passed" && entry.at("outcome") != "failed") entry["outcome"] = "passed";
        }
        if (identities.size() > selected || count(report, "passed") != passed || count(report, "failed") != failed || count(report, "skipped") != skipped)
            throw std::runtime_error("cx-test reported counts do not match its actual records");
        const bool harness_error = !report.at("error").get_ref<const string&>().empty() || !report.at("registration_issues").empty();
        if (!harness_error && !failed && (identities.size() != selected || report.at("tests").size() != selected * repeat))
            throw std::runtime_error("cx-test successful result omits selected repetitions");
        const int expected_exit = harness_error ? 2 : failed ? 1 : 0;
        if (count(report, "exit_code", 255) != static_cast<std::uint64_t>(expected_exit) || process_exit != expected_exit ||
            report.at("ok").get<bool>() != (expected_exit == 0))
            throw std::runtime_error("cx-test JSON outcome disagrees with the actual process exit");
        for (const auto& entry : result.cases) {
            const auto status = entry.at("outcome").get<string>();
            if (status == "failed") ++result.failed;
            else if (status == "passed") ++result.passed;
            else ++result.skipped;
        }
        if (harness_error) result.problem = report.at("error").get<string>().empty() ? "cx-test runner reported registration issues" : report.at("error").get<string>();
        else if (!selected || result.cases.empty()) result.problem = "cx-test runner selected no test cases";
    } catch (const std::exception& error) {
        result.problem = error.what(); result.cases = Json::object();
        result.passed = result.failed = result.skipped = 0;
    }
    return result;
}
} // namespace cx
