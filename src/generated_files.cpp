// SPDX-License-Identifier: Apache-2.0
#include "native_workflow.hpp"
#include "native_capnp_workflow.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cx {
namespace {

constexpr std::size_t max_actions = 256;
constexpr std::size_t max_args = 256;
constexpr std::size_t max_text = 1024 * 1024;
constexpr std::size_t max_total_log = 8 * 1024 * 1024;

[[noreturn]] void invalid_plan(const string &message) {
    fail("generated-plan", message);
}

string bounded(string value, std::size_t limit, std::size_t &total) {
    if (value.size() > limit)
        value.resize(limit);
    if (total >= max_total_log) {
        value.clear();
    } else if (value.size() > max_total_log - total) {
        value.resize(max_total_log - total);
    }
    total += value.size();
    return value;
}

bool is_reparse_or_symlink(const Path &p, std::error_code &ec) {
    const auto st = fs::symlink_status(p, ec);
    if (ec)
        return false;
    if (fs::is_symlink(st))
        return true;
#ifdef _WIN32
    const auto attrs = GetFileAttributesW(p.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    return false;
#endif
}

Path checked_relative(const Path &root, const Json &value, const string &field) {
    if (!value.is_string())
        invalid_plan(field + " must be a path string");
    const string raw = value.get<string>();
    if (raw.empty())
        invalid_plan(field + " must not be empty");
    const Path rel = path(raw);
    if (rel.is_absolute() || rel.has_root_name() || rel.has_root_directory())
        invalid_plan(field + " must be relative to the plan root");
    for (const auto &part : rel) {
        if (part == "..")
            invalid_plan(field + " must not contain parent traversal");
    }
    const Path candidate = (root / rel).lexically_normal();
    if (!inside(root, candidate))
        invalid_plan(field + " resolves outside the plan root");
    return candidate;
}

void ensure_output_path(const Path &root, const Json &value, const string &field) {
    const Path target = checked_relative(root, value, field);
    std::error_code ec;
    Path cursor = target.parent_path();
    std::vector<Path> missing;
    while (!cursor.empty() && cursor != root) {
        const auto st = fs::symlink_status(cursor, ec);
        if (ec && ec != std::errc::no_such_file_or_directory)
            invalid_plan("cannot inspect output parent for " + field);
        ec.clear();
        if (fs::exists(st)) {
            if (is_reparse_or_symlink(cursor, ec) || !fs::is_directory(st))
                invalid_plan("output parent is not a safe directory: " + field);
            const Path resolved = fs::canonical(cursor, ec);
            if (ec || !inside(root, resolved))
                invalid_plan("output parent resolves outside the plan root: " + field);
            break;
        }
        missing.push_back(cursor);
        cursor = cursor.parent_path();
    }
    if (cursor.empty())
        invalid_plan("output parent escapes the plan root: " + field);
    for (auto it = missing.rbegin(); it != missing.rend(); ++it) {
        fs::create_directory(*it, ec);
        if (ec && ec != std::errc::file_exists)
            invalid_plan("cannot create output parent for " + field);
        ec.clear();
        if (is_reparse_or_symlink(*it, ec) || ec)
            invalid_plan("created output parent is not a safe directory: " + field);
    }
    const auto st = fs::symlink_status(target, ec);
    if (!ec && fs::exists(st) && is_reparse_or_symlink(target, ec))
        invalid_plan("output is a symlink or reparse point: " + field);
    if (ec && ec != std::errc::no_such_file_or_directory)
        invalid_plan("cannot inspect output for " + field);
}

void require_string_array(const Json &value, const string &field, std::size_t maximum) {
    if (!value.is_array() || value.size() > maximum)
        invalid_plan(field + " must be an array within its size limit");
    for (const auto &item : value) {
        if (!item.is_string() || item.get<string>().size() > max_text)
            invalid_plan(field + " contains a non-string or oversized value");
    }
}

Path working_directory(const Path &root, const Json &value) {
    const Path target = checked_relative(root, value, "action directory");
    Path cursor = root;
    for (const auto &part : target.lexically_relative(root)) {
        if (part == ".") continue;
        cursor /= part;
        std::error_code ec;
        auto status = fs::symlink_status(cursor, ec);
        if (ec && ec != std::errc::no_such_file_or_directory)
            invalid_plan("cannot inspect action directory: " + u8(cursor));
        if (ec == std::errc::no_such_file_or_directory || !fs::exists(status)) {
            ec.clear();
            fs::create_directory(cursor, ec);
            if (ec && ec != std::errc::file_exists)
                invalid_plan("cannot create action directory: " + u8(cursor));
        }
        ec.clear();
        if (is_reparse_or_symlink(cursor, ec) || ec || !fs::is_directory(cursor))
            invalid_plan("action directory must stay within ordinary project directories");
    }
    std::error_code ec;
    auto result = fs::canonical(target, ec);
    if (ec || !inside(root, result)) invalid_plan("action directory escapes project root");
    return result;
}

GeneratedOutputStamp output_stamp(const Path& root,const Json& output) {
    GeneratedOutputStamp result; result.path=output.get<string>();
    const auto file=checked_relative(root,output,"restat output");
    std::error_code error;
    const auto status=fs::symlink_status(file,error);
    if (error==std::errc::no_such_file_or_directory || (!error && !fs::exists(status))) {
        result.known=true; return result;
    }
    if (error || !fs::is_regular_file(status) || is_reparse_or_symlink(file,error) || error) return result;
    const auto modified=fs::last_write_time(file,error);
    if (error) return result;
    result.known=true; result.exists=true;
    result.mtime_ticks=static_cast<std::int64_t>(modified.time_since_epoch().count());
    return result;
}

} // namespace

Json generator_restat_report(const std::vector<GeneratedOutputStamp>& before,
                             const std::vector<GeneratedOutputStamp>& after) {
    std::map<string,GeneratedOutputStamp> prior,current;
    std::set<string> paths;
    for (const auto& stamp : before) { prior[stamp.path]=stamp; paths.insert(stamp.path); }
    for (const auto& stamp : after) { current[stamp.path]=stamp; paths.insert(stamp.path); }
    Json changed=Json::array(),unchanged=Json::array(),observations=Json::array();
    bool complete=true;
    auto data=[](const GeneratedOutputStamp& value) {
        Json result{{"known",value.known},{"exists",value.exists}};
        if (value.known && value.exists) result["mtimeTicks"]=value.mtime_ticks;
        return result;
    };
    for (const auto& path : paths) {
        const auto old=prior.find(path), now=current.find(path);
        const GeneratedOutputStamp missing;
        const auto& left=old==prior.end()?missing:old->second;
        const auto& right=now==current.end()?missing:now->second;
        const bool known=left.known && right.known;
        const bool different=!known || left.exists!=right.exists ||
            (right.exists && left.mtime_ticks!=right.mtime_ticks);
        complete=complete && known;
        (different?changed:unchanged).push_back(path);
        observations.push_back({{"path",path},{"before",data(left)},{"after",data(right)},{"changed",different}});
    }
    return {{"enabled",true},{"basis","output-mtime"},{"complete",complete},
        {"changed",!changed.empty()},{"changedOutputs",changed},{"unchangedOutputs",unchanged},
        {"outputs",observations},{"generatorPruning",false}};
}

Json run_generators(const Path &root, const Json &specification, const Options &options) {
    if (!options.allow_tools)
        fail("tools-not-allowed", "generator execution requires --allow-tools");
    Json plan = specification;
    if (plan.is_object() && !plan.contains("schema") && plan.contains("format"))
        plan["schema"] = plan["format"];
    if (!plan.is_object() || plan.value("schema", string{}) != "cx-generated-plan/1")
        invalid_plan("expected a cx-generated-plan/1 object");
    if (plan.contains("actions") && plan["actions"].is_array()) {
        for (auto &action : plan["actions"]) {
            if (!action.is_object()) continue;
            for (const auto &names : {std::pair{"arguments", "args"},
                                      std::pair{"directory", "cwd"},
                                      std::pair{"dependsOn", "depends"},
                                      std::pair{"environment", "env"}}) {
                if (!action.contains(names.first)) continue;
                if (action.contains(names.second) && action[names.second] != action[names.first])
                    invalid_plan(string("conflicting generator fields: ") + names.first + "/" + names.second);
                action[names.second] = action[names.first];
            }
        }
    }

    std::error_code ec;
    const Path resolved_root = fs::canonical(root, ec);
    if (ec || !fs::is_directory(resolved_root))
        fail("generated-root", "generator root must be an existing directory");
    if (!plan.contains("root") || !plan["root"].is_string())
        invalid_plan("plan root must be a path string");
    const Path declared_root = fs::canonical(path(plan["root"].get<string>()), ec);
    if (ec || declared_root != resolved_root)
        invalid_plan("plan root does not match the requested root");

    if (!plan.contains("actions") || !plan["actions"].is_array() ||
        plan["actions"].size() > max_actions)
        invalid_plan("actions must be an array of at most 256 entries");

    const Json &actions = plan["actions"];
    std::set<string> ids;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        const Json &a = actions[i];
        if (!a.is_object() || !a.contains("id") || !a["id"].is_string() ||
            a["id"].get<string>().empty())
            invalid_plan("each action requires a nonempty string id");
        if (!ids.insert(a["id"].get<string>()).second)
            invalid_plan("action ids must be unique");
        if (!a.contains("program") || !a["program"].is_string() ||
            a["program"].get<string>().empty())
            invalid_plan("each action requires a program string");
        if (!a.contains("cwd"))
            invalid_plan("each action requires a root-relative cwd");
        if (!a.contains("args"))
            invalid_plan("each action requires an argument array");
        require_string_array(a["args"], "action args", max_args);
        if (a.contains("builtin")) {
            if (!a.at("builtin").is_string() || a.at("builtin") != "capnp" || a.at("program") != "cx:builtin-capnp" ||
                !a.contains("capnp") || !a.at("capnp").is_object() || !a.at("args").empty() || a.at("cwd") != ".")
                invalid_plan("builtin Capnp requires its structured configuration, root cwd and no external program arguments");
        }
        if (a.contains("inputs"))
            require_string_array(a["inputs"], "action inputs", 512);
        if (a.contains("outputs"))
            require_string_array(a["outputs"], "action outputs", 512);
        if (a.contains("restat") && !a.at("restat").is_boolean()) invalid_plan("action restat must be boolean");
        if (a.contains("env") && (!a["env"].is_object() || !a["env"].empty()))
            invalid_plan("per-action environment variables are unsupported");
        if (a.contains("depends"))
            require_string_array(a["depends"], "action depends", max_actions);
    }

    Json results = Json::array();
    bool failed = false;
    std::size_t executed = 0;
    std::size_t total_log = 0;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        const Json &a = actions[i];
        const string id = a["id"].get<string>();
        if (failed) {
            results.push_back({{"id", id}, {"state", "skipped"},
                               {"reason", "an earlier action failed"}});
            continue;
        }
        if (a.contains("depends")) {
            for (const auto &dep : a["depends"]) {
                const string dependency = dep.get<string>();
                bool found_before = false;
                for (std::size_t j = 0; j < i; ++j)
                    if (actions[j]["id"].get<string>() == dependency)
                        found_before = true;
                if (!found_before)
                    invalid_plan("dependencies must name earlier actions");
            }
        }

        const Path real_cwd = working_directory(resolved_root, a["cwd"]);

        if (a.contains("inputs")) {
            for (std::size_t j = 0; j < a["inputs"].size(); ++j) {
                const Path input = checked_relative(resolved_root, a["inputs"][j], "action input");
                const Path real_input = fs::canonical(input, ec);
                if (ec || !inside(resolved_root, real_input) || !fs::is_regular_file(real_input))
                    invalid_plan("declared input must be an existing regular file inside the root");
            }
        }
        if (a.contains("outputs")) {
            for (std::size_t j = 0; j < a["outputs"].size(); ++j)
                ensure_output_path(resolved_root, a["outputs"][j], "action output");
        }
        std::vector<GeneratedOutputStamp> prior_outputs;
        if (a.value("restat",false))
            for (const auto& output : a.value("outputs",Json::array())) prior_outputs.push_back(output_stamp(resolved_root,output));

        Strings args;
        args.reserve(a["args"].size());
        for (const auto &arg : a["args"])
            args.push_back(arg.get<string>());
        internal::ProcessResult process{0, {}, {}};
        Json generation = Json::object(), builtin_diagnostics;
        if (a.contains("builtin")) {
            try {
                const auto generated = builtin_capnp_files(resolved_root, a.at("capnp"));
                const auto outputs = a.value("outputs", Strings{}), actual = generated.at("outputs").get<Strings>();
                if (std::set<string>(outputs.begin(), outputs.end()) != std::set<string>(actual.begin(), actual.end()))
                    invalid_plan("schema output paths changed; replan the generator before execution");
                const auto inputs = a.value("inputs", Strings{});
                for (const auto& input : generated.at("inputs"))
                    if (std::find(inputs.begin(), inputs.end(), input.get<string>()) == inputs.end())
                        invalid_plan("schema import inputs changed; replan the generator before execution");
                for (const auto& [name, file] : generated.at("files").items()) {
                    ensure_output_path(resolved_root, Json(name), "builtin Capnp output");
                    write(checked_relative(resolved_root, Json(name), "builtin Capnp output"), file.at("source").get<string>());
                }
                generation = {{"builtin", "capnp"}, {"input", generated.at("input")}, {"configuration", generated.at("configuration")},
                    {"inputs", generated.at("inputs")}, {"outputs", generated.at("outputs")}, {"materialized", true}};
            } catch (const internal::Failure& error) {
                process.status = 1; process.err = error.what(); builtin_diagnostics = error.diagnostics;
            } catch (const std::exception& error) { process.status = 1; process.err = error.what(); }
        } else {
            const Path program = path(a["program"].get<string>());
            process = run_process(program, args, real_cwd, true);
        }
        ++executed;
        const string out = bounded(process.out, max_text, total_log);
        const string err = bounded(process.err, max_text, total_log);
        Json present = Json::array(), missing = Json::array();
        if (a.contains("outputs")) {
            for (const auto &output : a["outputs"]) {
                const Path file = checked_relative(resolved_root, output, "action output");
                std::error_code output_error;
                const Path real = fs::canonical(file, output_error);
                const bool ordinary = !output_error && inside(resolved_root, real) &&
                    fs::is_regular_file(real) && !is_reparse_or_symlink(file, output_error) && !output_error;
                (ordinary ? present : missing).push_back(output);
            }
        }
        failed = process.status != 0 || !missing.empty();
        Json report = {{"id", id}, {"state", failed ? "failed" : "completed"},
                       {"status", process.status}, {"stdout", out}, {"stderr", err},
                       {"outputs", std::move(present)}, {"missingOutputs", std::move(missing)}};
        if (process.status == 0 && failed) report["code"] = "generated_output_missing";
        if (!generation.empty()) report["generation"] = std::move(generation);
        if (!builtin_diagnostics.is_null()) report["diagnostics"] = std::move(builtin_diagnostics);
        if (a.value("restat",false)) {
            std::vector<GeneratedOutputStamp> current_outputs;
            for (const auto& output : a.value("outputs",Json::array())) current_outputs.push_back(output_stamp(resolved_root,output));
            report["restat"]=generator_restat_report(prior_outputs,current_outputs);
        }
        results.push_back(std::move(report));
    }

    return {{"format", "cx-generated-run/1"}, {"root", u8(resolved_root)},
            {"planned", static_cast<std::uint64_t>(actions.size())},
            {"executed", static_cast<std::uint64_t>(executed)}, {"ok", !failed},
            {"results", std::move(results)}, {"log_limit_bytes", max_total_log}};
}

} // namespace cx
