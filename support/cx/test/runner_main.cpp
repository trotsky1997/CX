// SPDX-License-Identifier: Apache-2.0
#include "cx/test/runner_main.hpp"
#include "cx/test/report.hpp"

#include <algorithm>
#include <charconv>
#include <ostream>
#include <regex>
#include <string_view>
#include <system_error>
#include <utility>

namespace cx::test {
namespace runner_detail {

bool parse_options(int argc, char** argv, Options& options, std::string& error) {
    Options parsed;
    bool has_repeat = false;
    bool has_format = false;
    error.clear();
    if (argc < 1 || !argv || !argv[0]) {
        error = "invalid argument vector";
        return false;
    }
    for (int i = 1; i < argc; ++i) {
        if (!argv[i]) {
            error = "invalid argument vector";
            return false;
        }
        const std::string_view arg(argv[i]);
        if (arg == "--list") {
            parsed.list = true;
        } else if (arg == "--capture-output") {
            parsed.capture_output = true;
        } else if (arg == "--fail-fast") {
            parsed.fail_fast = true;
        } else if (arg == "--name" || arg == "--name-regex" || arg == "--tag" || arg == "--id" ||
                   arg == "--repeat" || arg == "--seed" || arg == "--max-invocations" || arg == "--format") {
            if (i + 1 >= argc || !argv[i + 1] || !*argv[i + 1]) {
                error = "missing value for " + std::string(arg);
                return false;
            }
            const std::string_view value(argv[++i]);
            if (arg == "--name" || arg == "--name-regex" || arg == "--tag" || arg == "--id") {
                auto& selected = arg == "--name" ? parsed.name : arg == "--name-regex" ? parsed.name_regex : arg == "--tag" ? parsed.tag : parsed.id;
                if (!selected.empty()) {
                    error = "duplicate selector " + std::string(arg);
                    return false;
                }
                selected = value;
                parsed.filter = arg == "--tag" ? "tag:" + std::string(value) : std::string(value);
            } else if (arg == "--repeat") {
                if (has_repeat) {
                    error = "duplicate --repeat";
                    return false;
                }
                has_repeat = true;
                int count = 0;
                const auto result = std::from_chars(value.data(), value.data() + value.size(), count);
                if (result.ec != std::errc{} || result.ptr != value.data() + value.size() ||
                    count < 1 || count > 1000) {
                    error = "--repeat must be an integer from 1 to 1000";
                    return false;
                }
                parsed.repeat = count;
            } else if (arg == "--seed" || arg == "--max-invocations") {
                std::uint64_t number = 0;
                const auto result = std::from_chars(value.data(), value.data()+value.size(),number);
                if (result.ec != std::errc{} || result.ptr != value.data()+value.size()) {
                    error = "invalid integer for " + std::string(arg);
                    return false;
                }
                if (arg == "--seed") {
                    if (parsed.seed) { error = "duplicate --seed"; return false; }
                    parsed.seed = number;
                } else {
                    if (parsed.max_invocations || number == 0 ||
                        number > (std::numeric_limits<std::size_t>::max)()) {
                        error = "invalid or duplicate --max-invocations"; return false;
                    }
                    parsed.max_invocations = static_cast<std::size_t>(number);
                }
            } else {
                if (has_format) {
                    error = "duplicate --format";
                    return false;
                }
                has_format = true;
                if (value == "human") parsed.format = Format::human;
                else if (value == "json") parsed.format = Format::json;
                else if (value == "junit") parsed.format = Format::junit;
                else if (value == "junit-suites") parsed.format = Format::junit_suites;
                else if (value == "tap") parsed.format = Format::tap;
                else if (value == "jsonl") parsed.format = Format::jsonl;
                else {
                    error = "--format must be human, json, junit, junit-suites, tap or jsonl";
                    return false;
                }
            }
        } else {
            error = "unknown argument: " + std::string(arg);
            return false;
        }
    }
    options = std::move(parsed);
    return true;
}

} // namespace runner_detail
namespace {

std::function<bool(const TestInfo&)> selection(const runner_detail::Options& options) {
    std::optional<std::regex> regex;
    if (!options.name_regex.empty()) {
        if (options.name_regex.size()>64u*1024u) throw std::invalid_argument("name regex exceeds 64 KiB");
        regex.emplace(options.name_regex,std::regex_constants::ECMAScript);
        if (regex->mark_count()>64) throw std::invalid_argument("name regex exceeds 64 capture groups");
    }
    return [name = options.name, tag = options.tag, id = options.id, regex = std::move(regex)](const TestInfo& test) {
        return (name.empty() || std::string_view(test.name).find(name) != std::string_view::npos) &&
            (!regex || std::regex_search(test.name,*regex)) &&
            (tag.empty() || std::find(test.tags.begin(), test.tags.end(), tag) != test.tags.end()) &&
            (id.empty() || test.id == id);
    };
}

} // namespace

int run_main(const Registry& registry, int argc, char** argv,
             std::ostream& out, std::ostream& err) {
    runner_detail::Options options;
    std::string error;
    if (!runner_detail::parse_options(argc, argv, options, error)) {
        err << error << '\n'
            << "Usage: [--list] [--name TEXT] [--name-regex PATTERN] [--tag TEXT] [--id STABLE_ID] [--repeat 1..1000] "
               "[--fail-fast] [--capture-output] [--seed N] [--max-invocations N] [--format human|json|junit|junit-suites|tap|jsonl]\n";
        return 2;
    }

    std::function<bool(const TestInfo&)> accept;
    try { accept = selection(options); }
    catch (const std::regex_error&) { err << "invalid --name-regex ECMAScript pattern\n"; return 2; }
    catch (const std::invalid_argument& problem) { err << problem.what() << '\n'; return 2; }
    if (options.list && registry.issues().empty()) {
        std::vector<TestInfo> selected;
        try {
            for (const auto& test : registry.list()) if (accept(test)) selected.push_back(test);
        } catch (const std::regex_error&) {
            err << "name regex selection failed\n"; return 2;
        }
        if (options.format == runner_detail::Format::json) {
            out << "{\"format\":\"cx-test-registry/1\",\"selected\":" << selected.size() << ",\"ids\":[";
            for (std::size_t index = 0; index < selected.size(); ++index) { if (index) out << ','; out << '"' << selected[index].id << '"'; }
            out << "]}\n";
        } else if ((options.format == runner_detail::Format::junit || options.format == runner_detail::Format::junit_suites || options.format == runner_detail::Format::tap || options.format == runner_detail::Format::jsonl)) { err << "registry listing does not execute report cases\n"; return 2; }
        else for (const auto& test : selected) out << test.id << '\n';
        if (selected.empty()) { err << "no tests selected\n"; return 2; }
        return 0;
    }

    RunOptions request; request.filter = accept; request.repeat = static_cast<std::size_t>(options.repeat); request.fail_fast = options.fail_fast;
    // All machine-readable reports own the stdout protocol. Capture ordinary
    // C++ streams per invocation by default; human output remains opt-in.
    request.capture_output = options.capture_output || options.format != runner_detail::Format::human;
    request.seed = options.seed;
    if (options.max_invocations) request.max_invocations = *options.max_invocations;
    auto result = Runner{}.run(registry, request);
    if (!result.selected && result.error.empty() && result.registration_issues.empty()) result.error = "no tests selected";
    ReportFormat format = ReportFormat::human;
    if (options.format == runner_detail::Format::json) format = ReportFormat::json;
    if (options.format == runner_detail::Format::junit) format = ReportFormat::junit;
    if (options.format == runner_detail::Format::junit_suites) format = ReportFormat::junit_suites;
    if (options.format == runner_detail::Format::tap) format = ReportFormat::tap;
    if (options.format == runner_detail::Format::jsonl) format = ReportFormat::jsonl;
    out << format_report(result, format);
    const int code = result.exit_code();
    if (code == 2) err << "runner reported no tests selected or a runner error\n";
    return code;
}

} // namespace cx::test
