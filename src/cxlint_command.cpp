#include "cx.hpp"
#include <iostream>
#include "cxlint.hpp"
#include "cxlint_facts.hpp"
#include "cxlint_fact_import.hpp"
#include "cxlint_analyzer_report_import.hpp"
#include "cxlint_rule_scope_filters.hpp"
#include "diagnostic_patterns.hpp"
#include "cxfmt.hpp"
#include "cxfmt_editorconfig_path.hpp"
#include "native_sources.hpp"
#include "output.hpp"
#include "unified_diff.hpp"

#include <algorithm>
#include <charconv>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

namespace cx {
namespace {

constexpr std::uintmax_t max_source_bytes = 16 * 1024 * 1024;

bool source_kind(const Path& file) {
    static const std::set<Path> extensions{
        ".c", ".h", ".cpp", ".cc", ".cxx", ".hpp", ".hxx", ".hh", ".cppm", ".ixx",
        ".mpp", ".cpp2", ".h2", ".cu", ".cuh"
    };
    return extensions.contains(file.extension());
}

bool cpp2_file(const Path& file) {
    return file.extension() == ".cpp2" || file.extension() == ".h2";
}

bool excluded(const Path& relative) {
    for (const auto& part : relative)
        if (part == ".cx" || part == ".git" || part == "target" || part == "build" ||
            part == "vendor" || part == "third_party")
            return true;
    return false;
}

// The local source set is determined by the chosen project or explicit files.
// A compiler diagnostic may refer elsewhere but cannot enlarge this edit set.
bool owned_source(const Path& root, const Path& file) {
    if (!file.is_absolute() || !inside(root, file)) return false;
    const auto relative = file.lexically_relative(root);
    if (relative.empty() || relative.has_root_path() || excluded(relative))
        return false;
    std::error_code ec;
    auto current = root;
    for (const auto& part : relative) {
        if (part == ".." || part == ".") return false;
        current /= part;
        if (fs::is_symlink(current, ec) || ec) return false;
    }
    return fs::is_regular_file(file, ec) && !ec && source_kind(file);
}

void add_source(std::set<Path>& result, const Path& root, const Path& file, bool required) {
    const auto full = fs::absolute(file).lexically_normal();
    if (!owned_source(root, full)) {
        if (required)
            fail("lint", "source outside the selected local source set: " + u8(file));
        return;
    }
    result.insert(full);
}

void append_tree(std::set<Path>& result, const Path& root, const Path& directory) {
    if (!fs::is_directory(directory) || fs::is_symlink(directory) || !inside(root, directory))
        return;
    std::error_code ec;
    auto entries = fs::recursive_directory_iterator(
        directory, fs::directory_options::skip_permission_denied, ec);
    if (ec) return;
    for (auto end = fs::recursive_directory_iterator(); entries != end; ++entries) {
        const auto p = entries->path();
        if (entries->is_symlink() || excluded(p.lexically_relative(root))) {
            if (entries->is_directory()) entries.disable_recursion_pending();
            continue;
        }
        if (entries->is_regular_file() && source_kind(p)) add_source(result, root, p, false);
    }
}

struct LintScopes {
    std::vector<lint::RuleSeverityRecord> severities;
    std::vector<lint::RangeSuppressionRecord> suppressions;
};

LintScopes lint_scopes(const Json& config) {
    LintScopes scopes;
    if (!config.contains("lint")) return scopes;
    const auto& lint = config.at("lint");
    if (!lint.is_object()) fail("lint", "lint configuration must be a table");
    for (const auto& record : lint.value("severities", Json::array())) {
        const auto severity = record.at("severity").get<string>();
        auto value = cx::lint::Severity::warning;
        if (severity == "note") value = cx::lint::Severity::note;
        else if (severity == "error") value = cx::lint::Severity::error;
        else if (severity != "warning") fail("lint", "unknown rule severity: " + severity);
        scopes.severities.push_back({record.at("rule").get<string>(),
            record.at("source").get<string>(), value});
    }
    for (const auto& record : lint.value("suppressions", Json::array())) {
        const auto offset = record.at("offset").get<std::int64_t>();
        const auto length = record.at("length").get<std::int64_t>();
        const auto reason = record.at("reason").get<string>();
        if (offset < 0 || length < 0 || reason.empty())
            fail("lint", "rule suppression requires a nonnegative byte range and reason");
        scopes.suppressions.push_back({record.at("rule").get<string>(), record.at("source").get<string>(),
            {static_cast<std::size_t>(offset), static_cast<std::size_t>(length)}, reason});
    }
    return scopes;
}

struct Selection {
    Path root;
    std::set<Path> files;
    bool explicit_files = false;
    std::map<Path, string> owner;
    std::map<string, DiagnosticPatternPolicy> policies;
    std::map<string, LintScopes> scopes;
};

Selection source_selection(const Options& options) {
    if (!options.lint_files.empty()) {
        Selection chosen{fs::canonical(fs::current_path()), {}, true};
        for (const auto& spelling : options.lint_files)
            add_source(chosen.files, chosen.root, chosen.root / path(spelling), true);
        return chosen;
    }

    Project project(fs::current_path());
    Selection chosen{fs::canonical(project.root), {}, false};
    const auto current = options.selector.empty() ? project.current : options.selector;
    Strings aliases;
    if (options.workspace) {
        for (const auto& [alias, _] : project.dirs) aliases.push_back(alias);
    } else {
        aliases.push_back(current);
    }
    const auto platform = options.target.empty() ? host() : machine(options.target);
    for (const auto& alias : aliases) {
        if (!project.dirs.contains(alias)) fail("lint", "unknown workspace member: " + alias);
        const auto directory = project.dirs.at(alias);
        const auto config = project.package(alias, platform, options.cpp, options.experiment,
                                            alias == current ? options.features : Strings{});
        std::set<Path> members;
        chosen.policies.emplace(alias, diagnostic_pattern_policy(config, chosen.root, directory / "cx.toml"));
        chosen.scopes.emplace(alias, lint_scopes(config));
        if (config.contains("native")) {
            const auto& native = config.at("native");
            for (const auto& item : native_sources(native, options.release)) {
                const auto p = chosen.root / path(item.get<string>());
                if (fs::is_regular_file(p) && source_kind(p))
                    add_source(members, chosen.root, p, false);
            }
        }
        for (const auto folder : {"src", "include", "apps", "tests", "examples", "benches"})
            append_tree(members, chosen.root, directory / folder);
        for (const auto& file : members) {
            chosen.files.insert(file);
            chosen.owner.try_emplace(file, alias);
        }
    }
    return chosen;
}

string source_text(const Path& file) {
    if (fs::file_size(file) > max_source_bytes)
        fail("lint", "source exceeds the 16 MiB per-file limit: " + u8(file));
    return read(file);
}

struct SourceEdit {
    string before;
    string after;
    std::vector<lint::Edit> edits;
};

struct FixFormatting {
    fmt::Configuration configuration;
    bool explicit_style = false;
};

FixFormatting fix_formatting(const Options& options, const Selection& chosen) {
    FixFormatting result;
    if (!options.lint_format_after_fix) {
        if (!options.format_config.empty()) fail("fix", "--format-config requires --format");
        return result;
    }
    const auto declared=path(options.format_config);
    Path config=options.format_config.empty()?chosen.root/".cxfmt.toml":
        (declared.is_absolute()?declared:chosen.root/declared).lexically_normal();
    if (options.format_config.empty() && !fs::exists(config)) return result;
    if (!inside(chosen.root, config) || !fs::is_regular_file(config) || fs::is_symlink(config))
        fail("fix", "the CXFMT configuration must be a local workspace file");
    const auto relative=config.lexically_relative(chosen.root);
    auto current=chosen.root;
    for (const auto& component:relative) { current/=component; if (fs::is_symlink(current)) fail("fix", "formatter config traverses a symlink"); }
    if (fs::file_size(config)>max_source_bytes) fail("fix","formatter config exceeds source byte limit");
    result.configuration=fmt::parse_config(read(config));
    if (!result.configuration.ok) fail("fix","invalid CXFMT configuration");
    result.explicit_style=true;
    return result;
}

string format_fixed_source(const Selection& chosen, const FixFormatting& config, const Path& file, const string& source) {
    const auto relative=u8(file.lexically_relative(chosen.root));
    for (const auto& pattern:config.configuration.exclude) if (fmt::matches_path(relative,pattern)) return source;
    const auto language=fmt::language_for_path(relative);
    if (!language) fail("fix", relative+": CXFMT has no formatter for this file");
    auto style=config.configuration.style;
    if (!config.explicit_style) {
        auto inherited=fmt::editorconfig::style_for_file(chosen.root,file,style);
        if (!inherited.ok()) fail("fix",relative+": "+inherited.diagnostics.front().message);
        style=std::move(inherited.style);
    }
    auto formatted=fmt::format(source,*language,style);
    if (!formatted.ok) fail("fix",relative+": CXFMT could not format the edited source");
    return std::move(formatted.text);
}

Json source_finding(const lint::Finding& finding, const string& relative, const string& source) {
    const auto offset = std::min(finding.offset, source.size());
    const auto line = 1 + std::count(source.begin(), source.begin() +
                                     static_cast<std::ptrdiff_t>(offset), '\n');
    const auto preceding = offset ? source.rfind('\n', offset - 1) : string::npos;
    const auto column = preceding == string::npos ? offset + 1 : offset - preceding;
    Json event{{"provider", "cxlint"}, {"rule", finding.rule}, {"code", finding.rule}, {"message", finding.message},
               {"severity", lint::severity_name(finding.severity)}, {"path", relative}, {"source", relative},
               {"byteOffset", offset}, {"length", finding.length}, {"line", line},
               {"column", column}, {"columnUnit", "byte"}, {"fixes", Json::array()}};
    if (finding.edit) {
        const auto& edit = *finding.edit;
        event["fixes"].push_back({{"FilePath", relative}, {"Offset", edit.offset},
                                  {"Length", edit.length}, {"ReplacementText", edit.replacement}});
    }
    return event;
}

struct CompilerPass {
    int status = 0;
    bool requested = false;
    Json findings = Json::array();
    Json reports = Json::array();
};

CompilerPass compiler_pass(const Options& options, const Selection& chosen) {
    CompilerPass pass;
    if (options.lint_source_only) return pass;
    pass.requested = true;
    Options check = options;
    // The normal check path owns compiler choice and semantic enforcement.
    // Do not make warnings fatal before collecting their structured facts.
    check.strict = options.safe_fixes;
    check.deny_warnings = false;
    if (options.safe_fixes) {
        if (!check.compiler.empty() && check.compiler != "cxc")
            fail("lint", "--safe requires CXC");
        check.compiler = "cxc";
    }
    auto args = forward(check, "check");
    args.push_back("--json");
    auto capture = [&](Strings invocation) {
        const auto result = run_process(this_exe(), invocation, fs::current_path());
        auto detail = Json::parse(result.out, nullptr, false);
        if (detail.is_object()) {
            auto facts = lint::compiler_findings(detail);
            for (auto& row : facts) pass.findings.push_back(std::move(row));
        } else {
            detail = {{"status", result.status}, {"error", "compiler JSON report unavailable"}};
            if (!result.err.empty()) detail["stderr"] = result.err;
            pass.status = 1;
        }
        if (result.status != 0) pass.status = result.status;
        pass.reports.push_back(std::move(detail));
    };
    if (chosen.explicit_files) {
        for (const auto& file : chosen.files) {
            const auto ext = file.extension();
            if (ext == ".h" || ext == ".hh" || ext == ".hpp" || ext == ".hxx" || ext == ".h2" ||
                ext == ".cuh")
                continue;
            auto invocation = args;
            invocation.push_back(u8(file));
            capture(std::move(invocation));
        }
    } else {
        capture(std::move(args));
    }
    return pass;
}

bool unchanged(const Path& root, const Path& file, const string& old) {
    return owned_source(root, file) && source_text(file) == old;
}

void apply_patches(const Options& options, const Selection& chosen,
                   const std::map<Path, SourceEdit>& patches) {
    for (const auto& [file, patch] : patches)
        if (!unchanged(chosen.root, file, patch.before))
            fail("fix", "source changed before applying edits: " + u8(file));
    std::vector<Path> written;
    try {
        for (const auto& [file, patch] : patches) {
            if (!unchanged(chosen.root, file, patch.before))
                fail("fix", "source changed before writing: " + u8(file));
            write(file, patch.after);
            written.push_back(file);
        }
        if (!options.lint_source_only) {
            auto after = compiler_pass(options, chosen);
            if (after.status != 0)
                fail("fix", "compiler check failed after applying source edits");
        }
    } catch (...) {
        for (const auto& file : written) {
            const auto& patch = patches.at(file);
            if (unchanged(chosen.root, file, patch.after)) write(file, patch.before);
        }
        throw;
    }
}

int native_lint(const Options& options) {
    if (options.lint_list_checks) {
        Json entries = Json::array();
        for (const auto& rule : lint::rules()) {
            entries.push_back({{"id", rule.id}, {"description", rule.description},
                               {"supportsFix", rule.supports_fix}});
            if (!options.json)
                std::cout << rule.id << "  " << rule.description << "\n";
        }
        if (options.json)
            std::cout << json_text({{"schema", 1}, {"engine", "cxlint"}, {"rules", entries}});
        return 0;
    }

    if (options.compile_facts && options.lint_source_only)
        fail("lint", "--compile-facts requires the compiler pass");
    const auto chosen = source_selection(options);
    const auto formatting=fix_formatting(options,chosen);
    auto compiler = compiler_pass(options, chosen);
    Json typed_report;
    if (!options.lint_typed_facts.empty()) {
        const auto input = path(options.lint_typed_facts);
        if (!fs::is_regular_file(input) || fs::file_size(input)>max_source_bytes) fail("lint-typed-facts", "Expected a bounded local typed report");
        typed_report=Json::parse(read(input),nullptr,false);
        if (!typed_report.is_object()) fail("lint-typed-facts", "Expected typed report JSON object");
    }
    std::optional<std::int64_t> analyzer_version;
    if(typed_report.is_object()&&typed_report.value("format",string{})=="cx-analyzer-report/1") {
        const auto& text=options.lint_source_version; std::int64_t version=0;
        const auto parsed=std::from_chars(text.data(),text.data()+text.size(),version);
        if(text.empty()||parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size())
            fail("lint-typed-facts","Analyzer reports require an explicit current --source-version");
        analyzer_version=version;
    }
    Json findings = Json::array();
    Json analyzer_evidence=Json::array();
    Json suppressed = Json::array();
    std::map<Path, SourceEdit> patches;
    std::map<string, std::vector<std::size_t>> display_groups;
    bool has_error = false, has_warning = false;
    for (const auto& file : chosen.files) {
        auto source = source_text(file);
        const auto relative = u8(file.lexically_relative(chosen.root));
        auto local = lint::analyze(source, options.label, options.safe_fixes || cpp2_file(file));
        if (typed_report.is_object()) {
            std::vector<std::string> diagnostics;
            std::vector<lint::Finding> typed;
            if (typed_report.value("format",string{})=="cxc.editor-facts.v1")
                typed=lint::import_cxc_typed_facts(source,u8(file),typed_report,diagnostics);
            else if (typed_report.value("factsSchema",string{})=="cxc.lowir-facts.v1")
                typed=lint::import_cxc_lowir_facts(source,u8(file),typed_report,diagnostics);
            else if(analyzer_version) {
                const auto raw=file.generic_u8string();
                const string identity(reinterpret_cast<const char*>(raw.data()),raw.size());
                auto analysis=lint::import_analyzer_report(identity,*analyzer_version,source.size(),typed_report);
                typed=std::move(analysis.findings);diagnostics=std::move(analysis.diagnostics);
                for(const auto& item:analysis.evidence)if(lint::selected(item.finding.rule,options.label))
                    analyzer_evidence.push_back({{"file",relative},{"diagnostic",item.diagnostic},{"reason",item.reason}});
            } else typed=lint::import_typed_facts(source,relative,typed_report,diagnostics);
            if (!diagnostics.empty()) fail("lint-typed-facts",diagnostics.front());
            for (auto& finding : typed) if (lint::selected(finding.rule,options.label))
                local.push_back(std::move(finding));
        }
        if (options.compile_facts) {
            std::set<std::tuple<string,std::size_t,std::size_t,string>> seen;
            for (const auto& pass : local) seen.emplace(pass.rule,pass.offset,pass.length,pass.message);
            for (const auto& check : compiler.reports) {
                if (!check.is_object() || !check.contains("units") || !check["units"].is_array()) continue;
                for (const auto& unit : check["units"]) {
                    if (!unit.is_object() || !unit.contains("compileFacts")) continue;
                    const auto& material = unit["compileFacts"];
                    if (!material.is_object() || material.value("status",string{})!="collected" ||
                        !material.contains("report") || !material.contains("sourceText") ||
                        !material["sourceText"].is_string() || material["sourceText"]!=source) continue;
                    const auto directory=path(material.value("directory",string{}));
                    auto original=path(unit.value("source",string{}));
                    if (!original.is_absolute()) original=directory/original;
                    if (fs::absolute(original).lexically_normal()!=file) continue;
                    std::vector<string> errors;
                    auto typed=lint::import_cxc_lowir_facts(source,u8(file),material["report"],errors,directory);
                    if (!errors.empty()) fail("lint-compile-facts",errors.front());
                    for (auto& finding : typed)
                        if (lint::selected(finding.rule,options.label) &&
                            seen.emplace(finding.rule,finding.offset,finding.length,finding.message).second)
                            local.push_back(std::move(finding));
                }
            }
        }
        if (const auto owner = chosen.owner.find(file); owner != chosen.owner.end()) {
            const auto& policy = chosen.scopes.at(owner->second);
            if (!policy.severities.empty() || !policy.suppressions.empty()) {
                std::vector<lint::ScopedFinding> scoped;
                for (auto& finding : local) scoped.push_back({relative, std::move(finding)});
                auto filtered = lint::filter_diagnostic_scopes(scoped, policy.severities, policy.suppressions);
                local.clear();
                for (auto& finding : filtered.visible) local.push_back(std::move(finding.finding));
                for (const auto& hidden : filtered.suppressed) {
                    auto item = source_finding(hidden.diagnostic.finding, relative, source);
                    item["suppression"] = {{"reason", hidden.suppression.reason},
                        {"offset", hidden.suppression.range.offset}, {"length", hidden.suppression.range.length},
                        {"explanation", hidden.explanation}};
                    suppressed.push_back(std::move(item));
                }
            }
        }
        SourceEdit patch;
        patch.before = source;
        bool bad_source = false;
        for (const auto& result : local) {
            if (result.severity == lint::Severity::error) bad_source = has_error = true;
            if (result.severity == lint::Severity::warning) has_warning = true;
            if (const auto owner=chosen.owner.find(file); owner!=chosen.owner.end())
                display_groups[owner->second].push_back(findings.size());
            findings.push_back(source_finding(result, relative, source));
            if (result.edit) patch.edits.push_back(*result.edit);
        }
        if (options.command == "fix" && !bad_source && !patch.edits.empty()) {
            string error;
            auto applied = lint::apply_edits(source, patch.edits, error);
            if (!applied) fail("fix", relative + ": " + error);
            patch.after = std::move(*applied);
            if (options.lint_format_after_fix) patch.after=format_fixed_source(chosen,formatting,file,patch.after);
            if (patch.before != patch.after) patches.emplace(file, std::move(patch));
        }
    }
    for (const auto& [alias, ordinals] : display_groups) {
        const auto& policy = chosen.policies.at(alias);
        if (!policy.active) continue;
        Json group=Json::array();
        for (const auto ordinal : ordinals) group.push_back(findings[ordinal]);
        apply_diagnostic_pattern_policy(group, policy);
        for (std::size_t n=0;n<ordinals.size();++n) findings[ordinals[n]]=std::move(group[n]);
    }
    for (auto& row : compiler.findings) {
        const auto id = row.value("rule", string());
        if (!lint::selected(id, options.label)) continue;
        const auto severity = row.value("severity", string());
        has_error = has_error || severity == "error" || severity == "fatal";
        has_warning = has_warning || severity == "warning";
        findings.push_back(std::move(row));
    }

    string patch_text;
    if (options.command == "fix") {
        for (const auto& [file, patch] : patches) {
            try {
                patch_text += preview::unified(u8(file.lexically_relative(chosen.root)),
                                               patch.before, patch.after,
                                               preview::output_limit - patch_text.size());
            } catch (const preview::OutputLimit&) {
                fail("fix", "edit preview exceeds the cumulative 16 MiB limit");
            } catch (const std::invalid_argument& e) {
                fail("fix", e.what());
            }
        }
    }
    const bool will_apply = options.command == "fix" && options.apply && !patches.empty() &&
                            !has_error && compiler.status == 0;
    if (will_apply) apply_patches(options, chosen, patches);
    const int status = compiler.status || has_error ||
        (options.strict && !findings.empty()) || (options.deny_warnings && has_warning) ? 1 : 0;
    if (options.json) {
        std::cout << json_text({{"schema", 1}, {"engine", "cxlint"}, {"checked", chosen.files.size()},
                          {"status", status}, {"diagnostics", findings}, {"suppressedDiagnostics", suppressed}, {"analyzerEvidence",analyzer_evidence}, {"patch", patch_text},
                          {"applied", will_apply}, {"compileFacts", options.compile_facts}, {"sourceOnly", options.lint_source_only}, {"formatAfterFix",options.lint_format_after_fix},
                          {"compilerStatus", compiler.status}, {"compilerReports", compiler.reports}});
    } else {
        if (options.command == "fix") std::cout << patch_text;
        std::size_t hidden=0;
        for (const auto& row : findings) {
            if (row.contains("displaySelection") && row["displaySelection"].is_object() && !row["displaySelection"].value("visible", true)) { ++hidden; continue; }
            std::cerr << row.value("path", row.value("source", string())) << ":" << row.value("line", 0) << ":"
                 << row.value("column", 0) << ": " << row.value("severity", "warning")
                 << " [" << row.value("rule", "") << "] " << row.value("message", "") << "\n";
        }
        if (hidden) std::cerr << "    " << hidden << " diagnostic(s) hidden by display selection\n";
        if (!suppressed.empty()) std::cerr << "    " << suppressed.size() << " CXLINT finding(s) suppressed by explicit source ranges\n";
        std::cerr << "    CXLINT  " << findings.size() << " finding(s), " << chosen.files.size()
             << " files\n";
    }
    return status;
}
} // namespace

int lint_project(const Options& options) {
    if (options.lint_backend == "cxlint") return native_lint(options);
    if (options.lint_backend == "clang-tidy") {
        if (options.compile_facts || options.lint_source_only || options.lint_list_checks || options.lint_format_after_fix || !options.format_config.empty() || !options.lint_files.empty())
            fail("lint", "--source-only, --file and --list-checks belong to the cxlint backend");
        return clang_tidy_project(options);
    }
    fail("lint", "unknown analysis backend " + options.lint_backend);
}
} // namespace cx
