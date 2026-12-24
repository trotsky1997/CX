// SPDX-License-Identifier: Apache-2.0
#include "cxlint.hpp"
#include "cxlint_fact_import.hpp"
#include "cxlint_analyzer_report_import.hpp"
#include "cx.hpp"

#include <filesystem>
#include <charconv>
#include <optional>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#define NOMINMAX
#include <fcntl.h>
#include <io.h>
#endif

namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
constexpr std::size_t input_limit = 32u * 1024u * 1024u;

std::string read_bounded(std::istream& input) {
    std::string result;
    char buffer[8192];
    while (input) {
        input.read(buffer, sizeof buffer);
        const auto count = static_cast<std::size_t>(input.gcount());
        if (count > input_limit - result.size()) throw std::runtime_error("input exceeds 32 MiB");
        result.append(buffer, count);
    }
    if (!input.eof()) throw std::runtime_error("cannot finish reading input");
    return result;
}
std::string read_file(const std::string& name) {
    const fs::path file(name);
    if (fs::is_symlink(file) || !fs::is_regular_file(file))
        throw std::runtime_error("input must be an ordinary file");
    std::ifstream stream(file, std::ios::binary);
    if (!stream) throw std::runtime_error("cannot open input");
    return read_bounded(stream);
}
Json finding_json(const cx::lint::Finding& f) {
    Json result{{"rule", f.rule}, {"message", f.message},
                {"severity", cx::lint::severity_name(f.severity)},
                {"offset", f.offset}, {"length", f.length}};
    if (f.edit) result["edit"] = Json{{"offset", f.edit->offset},
        {"length", f.edit->length}, {"replacement", f.edit->replacement}};
    return result;
}
int report_error(bool json, std::string_view message) {
    if (json) std::cout << Json{{"format", "cxlint/1"}, {"ok", false}, {"status", "error"},
        {"exitCode", 2}, {"diagnostics", Json::array({Json{{"severity", "error"},
        {"message", message}}})}}.dump(2) << '\n';
    else std::cerr << "cxlint: " << message << '\n';
    return 2;
}
} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    bool json = false, list = false, version = false, capabilities = false;
    std::string checks, input, facts_path, facts_format = "normalized", source_identity;
    std::optional<std::int64_t> source_version;
    bool positional = false;
    try {
        for (int i = 1; i < argc; ++i) {
            const std::string arg(argv[i]);
            auto value = [&]() -> std::string {
                if (++i >= argc) throw std::runtime_error("missing value for " + arg);
                return argv[i];
            };
            if (!positional && arg == "--") { positional = true; continue; }
            if (!positional && (arg == "--help" || arg == "-h")) {
                std::cout << "cxlint [--checks EXPR] [--json] [--typed-facts FILE [--typed-facts-format normalized|cxc|lowir|analyzer] [--source-version N] [--source-identity ID]] [FILE|-]\n"
                             "       cxlint --list-checks | --version | --capabilities\n";
                return 0;
            }
            if (!positional && arg == "--json") json = true;
            else if (!positional && arg == "--list-checks") list = true;
            else if (!positional && arg == "--version") version = true;
            else if (!positional && arg == "--capabilities") capabilities = true;
            else if (!positional && arg == "--checks") checks = value();
            else if (!positional && arg == "--typed-facts") facts_path = value();
            else if (!positional && arg == "--typed-facts-format") facts_format = value();
            else if (!positional && arg == "--source-identity") source_identity = value();
            else if (!positional && arg == "--source-version") {
                const auto text=value(); std::int64_t version_value=0;
                const auto parsed=std::from_chars(text.data(),text.data()+text.size(),version_value);
                if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size())throw std::runtime_error("invalid source version");
                source_version=version_value;
            }
            else if (!positional && arg.starts_with('-') && arg != "-")
                throw std::runtime_error("unknown option: " + arg);
            else {
                if (!input.empty()) throw std::runtime_error("select one source file or stdin per invocation");
                input = arg;
            }
        }
        if (list) {
            if (json) {
                Json rules = Json::array();
                for (const auto& r : cx::lint::rules()) rules.push_back({{"id", r.id}, {"description", r.description}, {"supportsFix", r.supports_fix}});
                std::cout << Json{{"format", "cxlint/1"}, {"checks", rules}}.dump(2) << '\n';
            } else for (const auto& r : cx::lint::rules()) std::cout << r.id << "\t" << r.description << '\n';
            return 0;
        }
        if (version) { std::cout << "CXLINT 0.1\n"; return 0; }
        if (capabilities) {
            Json ids = Json::array();
            for (const auto& r : cx::lint::rules()) ids.push_back(r.id);
            std::cout << Json{{"tool", "cxlint"}, {"version", "0.1"}, {"format", "cxlint/1"},
                {"input", Json::array({"c", "cpp", "cpp2", "stdin"})}, {"checks", ids},
                {"typedFacts", Json::array({"normalized", "cxc", "lowir", "analyzer"})}, {"externalProvider", false},
                {"writesFiles", false}}.dump(2) << '\n';
            return 0;
        }
        if (facts_format != "normalized" && facts_format != "cxc" && facts_format != "lowir" && facts_format != "analyzer")
            throw std::runtime_error("typed facts format must be normalized, cxc, lowir or analyzer");
        const bool stdin_input = input.empty() || input == "-";
        const std::string source = stdin_input ? read_bounded(std::cin) : read_file(input);
        auto findings = cx::lint::analyze(source, checks);
        std::vector<std::string> diagnostics;
        Json analyzer_evidence=Json::array();
        if(facts_format=="analyzer" && (facts_path.empty()||!source_version))
            throw std::runtime_error("Analyzer report import requires --typed-facts and --source-version");
        if (!facts_path.empty()) {
            const auto document = Json::parse(read_file(facts_path));
            std::vector<cx::lint::Finding> imported;
            const auto identity=stdin_input?"<stdin>":input;
            if (facts_format=="cxc") imported=cx::lint::import_cxc_typed_facts(source,identity,document,diagnostics);
            else if (facts_format=="lowir") imported=cx::lint::import_cxc_lowir_facts(source,identity,document,diagnostics);
            else if (facts_format=="analyzer") {
                if(source_identity.empty()) {
                    if(stdin_input)throw std::runtime_error("Analyzer stdin import requires --source-identity");
                    const auto normalized=fs::absolute(fs::path(input)).lexically_normal().generic_u8string();
                    source_identity.assign(reinterpret_cast<const char*>(normalized.data()),normalized.size());
                }
                auto analysis=cx::lint::import_analyzer_report(source_identity,*source_version,source.size(),document);
                imported=std::move(analysis.findings);diagnostics=std::move(analysis.diagnostics);
                for(const auto& item:analysis.evidence)if(cx::lint::selected(item.finding.rule,checks))
                    analyzer_evidence.push_back({{"diagnostic",item.diagnostic},{"reason",item.reason}});
            } else imported=cx::lint::import_typed_facts(source,identity,document,diagnostics);
            for (auto& finding : imported)
                if (cx::lint::selected(finding.rule, checks)) findings.push_back(std::move(finding));
        }
        std::stable_sort(findings.begin(), findings.end(), [](const auto& a, const auto& b) {
            if (a.offset != b.offset) return a.offset < b.offset;
            return a.rule < b.rule;
        });
        const bool errors = std::any_of(findings.begin(), findings.end(), [](const auto& f) {
            return f.severity == cx::lint::Severity::error;
        });
        const int status = errors ? 1 : 0;
        if (json) {
            Json records = Json::array(), messages = Json::array();
            for (const auto& f : findings) records.push_back(finding_json(f));
            for (const auto& d : diagnostics) messages.push_back(d);
            std::cout << Json{{"format", "cxlint/1"}, {"ok", !errors},
                {"status", errors ? "findings" : findings.empty() ? "passed" : "findings"},
                {"exitCode", status}, {"file", stdin_input ? "<stdin>" : input},
                {"findings", records}, {"diagnostics", messages}, {"analyzerEvidence",analyzer_evidence}}.dump(2) << '\n';
        } else {
            for (const auto& f : findings) std::cout << (stdin_input ? "<stdin>" : input) << ':' << f.offset
                << ": " << cx::lint::severity_name(f.severity) << ": " << f.rule << ": " << f.message << '\n';
            for (const auto& d : diagnostics) std::cerr << "cxlint: " << d << '\n';
        }
        return status;
    } catch (const std::exception& error) {
        return report_error(json, error.what());
    }
}
