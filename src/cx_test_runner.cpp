// SPDX-License-Identifier: Apache-2.0
#include "cx_test_runner.hpp"
#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <limits>
#include <regex>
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
bool environment_name(std::string_view name) {
    auto alpha = [](char c) { return (c >= 'A' && c <= 'Z') ||
                                      (c >= 'a' && c <= 'z') || c == '_'; };
    if (name.empty() || !alpha(name.front())) return false;
    for (char c : name) if (!alpha(c) && !(c >= '0' && c <= '9')) return false;
    return true;
}
void parse_environment(const Json& configured, CxTestTarget& target) {
    if (!configured.contains("environment")) return;
    const auto& data = configured.at("environment");
    if (!data.is_object()) config_error("native.test-runner.environment must be a table");
    for (const auto& [name, value] : data.items()) {
        if (!environment_name(name))
            config_error("native.test-runner.environment requires portable variable names");
        if (value.is_string()) {
            const auto text = value.get<string>();
            if (text.find('\0') != string::npos)
                config_error("native.test-runner.environment literal values must contain no NUL");
            target.environment.emplace(name, text);
        } else if (value.is_object() && value.size() == 1 && value.contains("from") &&
                   value.at("from").is_string() && environment_name(value.at("from").get<string>())) {
            target.environment_from.emplace(name, value.at("from").get<string>());
        } else {
            config_error("native.test-runner.environment requires a string or a table with one portable from name");
        }
    }
}
void validate_working_directory(const string& value) {
    if (value == ".") return;
    if (value.empty() || value.find_first_of("\\:\n\r") != string::npos)
        config_error("native.test-runner.working-directory requires a relative directory");
    std::string_view remaining(value);
    while (true) {
        const auto slash = remaining.find('/');
        const auto part = remaining.substr(0,slash);
        if (part.empty() || part == "." || part == "..")
            config_error("native.test-runner.working-directory requires ordinary relative components");
        if (slash == std::string_view::npos) break;
        remaining.remove_prefix(slash+1);
    }
}
void parse_platform(const Json& configured, CxTestTarget& target) {
    if (!configured.contains("platform")) return;
    const auto& data = configured.at("platform");
    if (!data.is_object()) config_error("native.test-runner.platform must be a table");
    const std::map<string, Strings> allowed{
        {"os", {"windows","linux","macos","wasi","none"}},
        {"arch", {"x86_64","aarch64","wasm32"}},
        {"abi", {"msvc","gnu","darwin","wasi","wasip2","wasip3","none"}}};
    for (const auto& [field, values] : data.items()) {
        if (!allowed.contains(field) || !values.is_array() || values.empty())
            config_error("native.test-runner.platform requires nonempty os, arch or abi allowlists");
        const auto& vocabulary = allowed.at(field);
        auto& selected = target.platform[field];
        for (const auto& value : values) {
            if (!value.is_string() || std::find(vocabulary.begin(), vocabulary.end(),value.get<string>()) == vocabulary.end())
                config_error("native.test-runner.platform contains an unsupported " + field + " value");
            selected.push_back(value.get<string>());
        }
    }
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
    const char* regex_field = configured.contains("nameRegex") ? "nameRegex" : "name-regex";
    result.name_regex = optional_text(configured, regex_field);
    if (!result.name_regex.empty()) {
        if (result.name_regex.size()>64u*1024u) config_error("native.test-runner.name-regex exceeds 64 KiB");
        try {
            const std::regex pattern(result.name_regex,std::regex_constants::ECMAScript);
            if (pattern.mark_count()>64) config_error("native.test-runner.name-regex exceeds 64 capture groups");
        } catch (const std::regex_error&) {
            config_error("native.test-runner.name-regex must be a valid ECMAScript pattern");
        }
    }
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
    const char* directory = configured.contains("workingDirectory") ? "workingDirectory" : "working-directory";
    if (configured.contains(directory)) {
        result.working_directory = optional_text(configured,directory);
        validate_working_directory(result.working_directory);
    }
    parse_environment(configured, result);
    parse_platform(configured, result);
    return result;
}
Path cx_test_working_directory(const CxTestTarget& configured, const Path& base, const Options& options) {
    if (configured.working_directory.empty()) return base;
#if !defined(__linux__)
    config_error("native.test-runner.working-directory currently supports local Linux execution only");
#endif
    if (options.isolated || !options.target_root.empty())
        config_error("native.test-runner.working-directory requires ordinary local execution");
    std::error_code error;
    if (!fs::is_directory(base,error) || error)
        config_error("native.test-runner.working-directory requires an existing runtime root");
    auto result = base;
    if (configured.working_directory != ".") {
        for (const auto& part : Path(configured.working_directory)) {
            result /= part;
            const auto status = fs::symlink_status(result,error);
            if (error || !fs::is_directory(status))
                config_error("native.test-runner.working-directory requires existing ordinary directories");
        }
    }
    return result;
}
string cx_test_platform_exclusion(const CxTestTarget& configured, const Machine& target) {
    const auto resolved = target.data();
    for (const auto& [field, allowed] : configured.platform) {
        const auto actual = resolved.at(field).get<string>();
        if (std::find(allowed.begin(),allowed.end(),actual) == allowed.end())
            return "excluded by cx-test platform " + field + ": " + actual;
    }
    return {};
}
Strings cx_test_environment_names(const CxTestTarget& target) {
    std::set<string> names;
    for (const auto& [name, _] : target.environment) names.insert(name);
    for (const auto& [name, _] : target.environment_from) names.insert(name);
    return Strings(names.begin(), names.end());
}
std::map<string, string> cx_test_environment(const CxTestTarget& target, const Options& options) {
    if (target.environment.empty() && target.environment_from.empty()) return {};
#if !defined(__linux__)
    config_error("native.test-runner.environment currently supports local Linux execution only");
#endif
    if (options.isolated || !options.target_root.empty())
        config_error("native.test-runner.environment requires ordinary local execution; sandbox and cross-target overlays are not connected");
    auto result = target.environment;
    for (const auto& [name, source] : target.environment_from) {
        const char* value = std::getenv(source.c_str());
        if (!value) config_error("native.test-runner.environment inherited variable is missing: " + source);
        result.emplace(name, value);
    }
    return result;
}
Json cx_test_public_settings(const Json& native, const CxTestTarget& target) {
    auto settings = native.at(native.contains("testRunner") ? "testRunner" : "test-runner");
    if (settings.contains("environment")) {
        settings.erase("environment");
        settings["environmentNames"] = cx_test_environment_names(target);
    }
    return settings;
}
Strings cx_test_arguments(const CxTestTarget& target, const Options& options, const string& exact_unit) {
    if (!target.enabled) config_error("cx-test invocation requires an explicitly configured runner target");
    const bool cli_selection = !options.filter.empty() || !options.tag.empty() || !exact_unit.empty();
    const auto name = cli_selection ? options.filter : target.name;
    const auto name_regex = cli_selection ? string{} : target.name_regex;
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
    for (const auto& [flag, value] : std::vector<std::pair<string,string>>{{"--name", name}, {"--name-regex",name_regex}, {"--tag", tag}, {"--id", id}}) {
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
        // A failed non-throwing parse is nlohmann's discarded sentinel, not
        // valid JSON. Preserve absence as null in the parent report envelope.
        if (result.report.is_discarded()) result.report = nullptr;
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
        const auto planned = selected * repeat;
        const auto completed = passed + failed + skipped;
        result.invocations = {{"planned", planned}, {"completed", completed}, {"notRun", planned-completed},
                              {"passed", passed}, {"failed", failed}, {"skipped", skipped}};
        for (const auto& entry : result.cases) {
            const auto status = entry.at("outcome").get<string>();
            if (status == "failed") ++result.failed;
            else if (status == "passed") ++result.passed;
            else ++result.skipped;
        }
        if (harness_error) result.problem = report.at("error").get<string>().empty() ? "cx-test runner reported registration issues" : report.at("error").get<string>();
        else if (!selected || result.cases.empty()) result.problem = "cx-test runner selected no test cases";
    } catch (const std::exception& error) {
        result.problem = error.what(); result.cases = Json::object(); result.invocations = nullptr;
        result.passed = result.failed = result.skipped = 0;
    }
    return result;
}
Json cx_test_invocations_summary(const Json& unit_runners) {
    Json result{{"runnerTargets",unit_runners.size()},{"validatedRunnerTargets",0u},
                {"invalidRunnerTargets",0u},{"runnerErrors",0u},{"planned",0u},{"completed",0u},
                {"notRun",0u},{"passed",0u},{"failed",0u},{"skipped",0u}};
    auto add = [&](const char* field,std::uint64_t value=1) {
        result[field] = result.at(field).get<std::uint64_t>() + value;
    };
    for (const auto& runner : unit_runners) {
        // Problem reports can include valid partial records, or no valid data.
        if (!runner.at("problem").get_ref<const string&>().empty()) add("runnerErrors");
        const auto& counts = runner.at("invocations");
        if (counts.is_null()) { add("invalidRunnerTargets"); continue; }
        add("validatedRunnerTargets");
        for (const char* field : {"planned","completed","notRun","passed","failed","skipped"})
            add(field,counts.at(field).get<std::uint64_t>());
    }
    return result;
}
} // namespace cx
