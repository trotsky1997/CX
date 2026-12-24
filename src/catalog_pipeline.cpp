// SPDX-License-Identifier: Apache-2.0

#include "catalog_flow.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

constexpr const char* kPipelineStateFormat = "cx-upstream-catalog-pipeline/1";
constexpr std::size_t kMaxStepRetries = 4;

struct ValidatedStep {
    string id;
    string operation;
    std::vector<string> depends_on;
    Json request = Json::object();
    std::size_t max_retries = 0;
    Json explicit_descriptor;
};

struct StepState {
    string id;
    string operation;
    Json descriptor;
    string status = "pending";
    bool resumed = false;
    std::size_t attempts = 0;
    std::size_t max_retries = 0;
    Json result = nullptr;
    Json error = nullptr;
    Json attempt_failures = Json::array();
    Json coverage = nullptr;
};

bool is_blank(const string& value) {
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return std::isspace(ch) != 0;
    });
}

bool is_whitelisted_operation(const string& op) {
    return op == "sync" || op == "import" || op == "index" || op == "publish" || op == "update";
}

bool is_allowed_step_key(const string& key) {
    return key == "id" || key == "operation" || key == "dependsOn" || key == "request" || key == "maxRetries";
}

std::size_t parse_max_retries(const Json& value, const string& step_id) {
    if (value.is_boolean()) {
        fail("catalog.pipeline.invalid_max_retries",
             "Step '" + step_id + "' maxRetries must be an integer in range 0..4");
    }
    if (value.is_number_unsigned()) {
        const auto parsed = value.get<std::uint64_t>();
        if (parsed > kMaxStepRetries) {
            fail("catalog.pipeline.invalid_max_retries",
                 "Step '" + step_id + "' maxRetries exceeds maximum of 4");
        }
        return static_cast<std::size_t>(parsed);
    }
    if (value.is_number_integer()) {
        const auto parsed = value.get<std::int64_t>();
        if (parsed < 0 || static_cast<std::uint64_t>(parsed) > kMaxStepRetries) {
            fail("catalog.pipeline.invalid_max_retries",
                 "Step '" + step_id + "' maxRetries must be in range 0..4");
        }
        return static_cast<std::size_t>(parsed);
    }
    fail("catalog.pipeline.invalid_max_retries",
         "Step '" + step_id + "' maxRetries must be an integer in range 0..4");
}

std::vector<ValidatedStep> validate_steps(const Json& steps,
                                          std::map<string, std::size_t>& index_by_id) {
    if (!steps.is_array()) {
        fail("catalog.pipeline.invalid_steps", "Pipeline steps must be a JSON array");
    }

    std::vector<ValidatedStep> validated;
    validated.reserve(steps.size());
    index_by_id.clear();

    for (std::size_t i = 0; i < steps.size(); ++i) {
        const Json& raw_step = steps[i];
        if (!raw_step.is_object()) {
            fail("catalog.pipeline.invalid_step",
                 "Pipeline step at index " + std::to_string(i) + " must be a JSON object");
        }

        for (const auto& [key, _] : raw_step.items()) {
            if (!is_allowed_step_key(key)) {
                fail("catalog.pipeline.invalid_step_field",
                     "Pipeline step at index " + std::to_string(i) + " contains unsupported field '" + key + "'");
            }
        }

        if (!raw_step.contains("id") || !raw_step["id"].is_string()) {
            fail("catalog.pipeline.invalid_step_id",
                 "Pipeline step at index " + std::to_string(i) + " requires a string 'id'");
        }
        string id = raw_step["id"].get<string>();
        if (id.empty() || is_blank(id)) {
            fail("catalog.pipeline.invalid_step_id",
                 "Pipeline step at index " + std::to_string(i) + " must have a non-empty 'id'");
        }
        if (index_by_id.contains(id)) {
            fail("catalog.pipeline.duplicate_step_id",
                 "Duplicate pipeline step id '" + id + "'");
        }

        if (!raw_step.contains("operation") || !raw_step["operation"].is_string()) {
            fail("catalog.pipeline.invalid_operation",
                 "Step '" + id + "' requires a string 'operation'");
        }
        string operation = raw_step["operation"].get<string>();
        if (!is_whitelisted_operation(operation)) {
            fail("catalog.pipeline.invalid_operation",
                 "Step '" + id + "' has unsupported operation '" + operation + "'");
        }

        ValidatedStep step;
        step.id = id;
        step.operation = operation;
        step.explicit_descriptor = raw_step;

        if (raw_step.contains("dependsOn")) {
            const Json& deps = raw_step["dependsOn"];
            if (!deps.is_array()) {
                fail("catalog.pipeline.invalid_dependencies",
                     "Step '" + id + "' dependsOn must be an array of step ids");
            }
            std::set<string> seen_deps;
            for (const Json& dep_entry : deps) {
                if (!dep_entry.is_string()) {
                    fail("catalog.pipeline.invalid_dependencies",
                         "Step '" + id + "' dependsOn entries must be strings");
                }
                string dep_id = dep_entry.get<string>();
                if (dep_id.empty() || is_blank(dep_id)) {
                    fail("catalog.pipeline.invalid_dependencies",
                         "Step '" + id + "' dependsOn entries must be non-empty");
                }
                if (dep_id == id) {
                    fail("catalog.pipeline.self_dependency",
                         "Step '" + id + "' cannot depend on itself");
                }
                if (!seen_deps.insert(dep_id).second) {
                    fail("catalog.pipeline.duplicate_dependency",
                         "Step '" + id + "' has duplicate dependency '" + dep_id + "'");
                }
                step.depends_on.push_back(std::move(dep_id));
            }
        }

        if (raw_step.contains("request")) {
            if (!raw_step["request"].is_object()) {
                fail("catalog.pipeline.invalid_request",
                     "Step '" + id + "' request must be a JSON object");
            }
            step.request = raw_step["request"];
        }

        if (raw_step.contains("maxRetries")) {
            step.max_retries = parse_max_retries(raw_step["maxRetries"], id);
        }

        index_by_id.emplace(step.id, i);
        validated.push_back(std::move(step));
    }

    for (const ValidatedStep& step : validated) {
        for (const string& dep_id : step.depends_on) {
            if (!index_by_id.contains(dep_id)) {
                fail("catalog.pipeline.unknown_dependency",
                     "Step '" + step.id + "' depends on unknown step '" + dep_id + "'");
            }
        }
    }

    return validated;
}

std::vector<std::size_t> compute_execution_order(const std::vector<ValidatedStep>& steps,
                                                 const std::map<string, std::size_t>& index_by_id) {
    const std::size_t count = steps.size();
    std::vector<std::size_t> in_degree(count, 0);
    std::vector<std::vector<std::size_t>> dependents(count);

    for (std::size_t idx = 0; idx < count; ++idx) {
        in_degree[idx] = steps[idx].depends_on.size();
        for (const string& dep_id : steps[idx].depends_on) {
            const std::size_t dep_idx = index_by_id.at(dep_id);
            dependents[dep_idx].push_back(idx);
        }
    }

    std::set<std::size_t> ready;
    for (std::size_t idx = 0; idx < count; ++idx) {
        if (in_degree[idx] == 0) {
            ready.insert(idx);
        }
    }

    std::vector<std::size_t> order;
    order.reserve(count);
    while (!ready.empty()) {
        const std::size_t current = *ready.begin();
        ready.erase(ready.begin());
        order.push_back(current);

        for (const std::size_t next_idx : dependents[current]) {
            --in_degree[next_idx];
            if (in_degree[next_idx] == 0) {
                ready.insert(next_idx);
            }
        }
    }

    if (order.size() != count) {
        fail("catalog.pipeline.cycle_detected",
             "Pipeline step dependencies contain a cycle");
    }

    return order;
}

std::map<string, Json> load_saved_steps(const Path& state_file) {
    std::map<string, Json> saved_by_id;

    std::error_code ec;
    const bool exists = fs::exists(state_file, ec);
    if (ec) {
        fail("catalog.pipeline.state_read_failed",
             "Failed to inspect pipeline state file '" + u8(state_file) + "': " + ec.message());
    }
    if (!exists) {
        return saved_by_id;
    }

    if (fs::is_directory(state_file, ec) || !fs::is_regular_file(state_file, ec)) {
        fail("catalog.pipeline.invalid_state_path",
             "Pipeline state path '" + u8(state_file) + "' must refer to a regular file");
    }

    std::ifstream in(state_file, std::ios::binary);
    if (!in.is_open()) {
        fail("catalog.pipeline.state_read_failed",
             "Failed to open pipeline state file '" + u8(state_file) + "'");
    }

    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (in.bad()) {
        fail("catalog.pipeline.state_read_failed",
             "Failed to read pipeline state file '" + u8(state_file) + "'");
    }

    const Json parsed = Json::parse(buffer.str(), nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        fail("catalog.pipeline.corrupt_state",
             "Pipeline state file '" + u8(state_file) + "' is not valid JSON object state");
    }

    if (!parsed.contains("format") || !parsed["format"].is_string() ||
        parsed["format"].get<string>() != kPipelineStateFormat) {
        fail("catalog.pipeline.corrupt_state",
             "Pipeline state file '" + u8(state_file) + "' has missing or unsupported format");
    }

    if (!parsed.contains("steps") || !parsed["steps"].is_array()) {
        fail("catalog.pipeline.corrupt_state",
             "Pipeline state file '" + u8(state_file) + "' has invalid steps list");
    }

    for (const Json& entry : parsed["steps"]) {
        if (!entry.is_object() ||
            !entry.contains("id") || !entry["id"].is_string() ||
            !entry.contains("descriptor") || !entry["descriptor"].is_object() ||
            !entry.contains("status") || !entry["status"].is_string()) {
            fail("catalog.pipeline.corrupt_state",
                 "Pipeline state file '" + u8(state_file) + "' contains an invalid step state record");
        }
        const string id = entry["id"].get<string>();
        if (id.empty() || saved_by_id.contains(id)) {
            fail("catalog.pipeline.corrupt_state",
                 "Pipeline state file '" + u8(state_file) + "' contains invalid or duplicate step id '" + id + "'");
        }
        saved_by_id.emplace(id, entry);
    }

    return saved_by_id;
}

void append_unique_source(const string& source,
                          std::vector<string>& target,
                          std::set<string>& seen) {
    if (!source.empty() && seen.insert(source).second) {
        target.push_back(source);
    }
}

void collect_sources_from_array(const Json& arr,
                                std::vector<string>& target,
                                std::set<string>& seen) {
    if (!arr.is_array()) {
        return;
    }
    for (const Json& item : arr) {
        if (item.is_string()) {
            append_unique_source(item.get<string>(), target, seen);
        } else if (item.is_object()) {
            if (item.contains("source") && item["source"].is_string()) {
                append_unique_source(item["source"].get<string>(), target, seen);
            } else if (item.contains("id") && item["id"].is_string()) {
                append_unique_source(item["id"].get<string>(), target, seen);
            } else if (item.contains("name") && item["name"].is_string()) {
                append_unique_source(item["name"].get<string>(), target, seen);
            }
        }
    }
}

void collect_sources_from_payload(const Json& payload,
                                  std::vector<string>& target,
                                  std::set<string>& seen) {
    if (!payload.is_object()) {
        return;
    }
    if (payload.contains("source") && payload["source"].is_string()) {
        append_unique_source(payload["source"].get<string>(), target, seen);
    }
    if (payload.contains("sources")) {
        collect_sources_from_array(payload["sources"], target, seen);
    }
}

Json build_coverage_summary(const std::vector<ValidatedStep>& steps,
                            const std::vector<StepState>& states,
                            const std::vector<std::size_t>& execution_order) {
    std::size_t completed_steps = 0;
    std::size_t failed_steps = 0;
    std::size_t blocked_steps = 0;
    std::size_t pending_steps = 0;
    std::size_t retrying_steps = 0;
    bool any_step_partial = false;

    std::vector<string> completed_sources;
    std::set<string> seen_completed_sources;
    std::vector<string> failed_sources;
    std::set<string> seen_failed_sources;
    Json by_step = Json::object();

    for (const std::size_t idx : execution_order) {
        const StepState& st = states[idx];
        const ValidatedStep& desc = steps[idx];

        if (st.status == "completed") {
            ++completed_steps;
            collect_sources_from_payload(desc.request, completed_sources, seen_completed_sources);
            collect_sources_from_payload(st.result, completed_sources, seen_completed_sources);
            if (!st.coverage.is_null()) {
                by_step[st.id] = st.coverage;
                if (st.coverage.is_object()) {
                    collect_sources_from_payload(st.coverage, completed_sources, seen_completed_sources);
                    if (st.coverage.contains("partial") && st.coverage["partial"].is_boolean() &&
                        st.coverage["partial"].get<bool>()) {
                        any_step_partial = true;
                    }
                }
            }
        } else if (st.status == "failed") {
            ++failed_steps;
            collect_sources_from_payload(desc.request, failed_sources, seen_failed_sources);
        } else if (st.status == "blocked") {
            ++blocked_steps;
            collect_sources_from_payload(desc.request, failed_sources, seen_failed_sources);
        } else if (st.status == "retrying") {
            ++retrying_steps;
        } else {
            ++pending_steps;
        }
    }

    const bool has_incomplete = (failed_steps > 0 || blocked_steps > 0 || pending_steps > 0 || retrying_steps > 0);
    const bool partial = (completed_steps > 0 && has_incomplete) || any_step_partial;

    Json coverage = Json::object();
    coverage["partial"] = partial;
    coverage["totalSteps"] = steps.size();
    coverage["completedSteps"] = completed_steps;
    coverage["failedSteps"] = failed_steps;
    coverage["blockedSteps"] = blocked_steps;
    coverage["pendingSteps"] = pending_steps;
    coverage["sources"] = completed_sources;
    coverage["failedSources"] = failed_sources;
    coverage["byStep"] = std::move(by_step);
    return coverage;
}

Json build_pipeline_snapshot(const std::vector<ValidatedStep>& steps,
                             const std::vector<StepState>& states,
                             const std::vector<std::size_t>& execution_order,
                             const string& overall_status) {
    Json exec_order_ids = Json::array();
    for (const std::size_t idx : execution_order) {
        exec_order_ids.push_back(steps[idx].id);
    }

    Json step_entries = Json::array();
    for (const StepState& st : states) {
        Json entry = Json::object();
        entry["id"] = st.id;
        entry["operation"] = st.operation;
        entry["descriptor"] = st.descriptor;
        entry["status"] = st.status;
        entry["resumed"] = st.resumed;
        entry["attempts"] = st.attempts;
        entry["maxRetries"] = st.max_retries;
        entry["result"] = st.result;
        entry["error"] = st.error;
        entry["attemptFailures"] = st.attempt_failures;
        entry["coverage"] = st.coverage;
        step_entries.push_back(std::move(entry));
    }

    Json failures = Json::array();
    for (const std::size_t idx : execution_order) {
        const StepState& st = states[idx];
        if (st.status == "failed" || st.status == "blocked") {
            Json failure = Json::object();
            failure["id"] = st.id;
            failure["operation"] = st.operation;
            failure["status"] = st.status;
            failure["attempts"] = st.attempts;
            failure["error"] = st.error;
            failure["attemptFailures"] = st.attempt_failures;
            failures.push_back(std::move(failure));
        }
    }

    Json coverage = build_coverage_summary(steps, states, execution_order);
    const bool ok = (overall_status == "completed");
    const bool partial = coverage.contains("partial") && coverage["partial"].is_boolean() &&
                         coverage["partial"].get<bool>();

    Json snapshot = Json::object();
    snapshot["format"] = kPipelineStateFormat;
    snapshot["ok"] = ok;
    snapshot["status"] = overall_status;
    snapshot["partial"] = partial;
    snapshot["executionOrder"] = std::move(exec_order_ids);
    snapshot["steps"] = std::move(step_entries);
    snapshot["failures"] = std::move(failures);
    snapshot["coverage"] = std::move(coverage);
    return snapshot;
}

void write_state_atomic(const Path& state_file, const Json& snapshot) {
    if (state_file.has_parent_path()) {
        std::error_code dir_ec;
        fs::create_directories(state_file.parent_path(), dir_ec);
        if (dir_ec) {
            fail("catalog.pipeline.state_dir_failed",
                 "Failed to create pipeline state directory for '" + u8(state_file) + "': " + dir_ec.message());
        }
    }

    Path tmp_path = state_file;
    tmp_path += ".tmp";

    {
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            fail("catalog.pipeline.state_write_failed",
                 "Failed to open temporary pipeline state file '" + u8(tmp_path) + "'");
        }
        const string payload = snapshot.dump(2) + "\n";
        out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        out.flush();
        const bool good_before_close = out.good();
        out.close();
        if (!good_before_close || out.fail()) {
            std::error_code cleanup_ec;
            fs::remove(tmp_path, cleanup_ec);
            fail("catalog.pipeline.state_write_failed",
                 "Failed to write temporary pipeline state file '" + u8(tmp_path) + "'");
        }
    }

    std::error_code rename_ec;
    fs::rename(tmp_path, state_file, rename_ec);
    if (rename_ec) {
        std::error_code cleanup_ec;
        fs::remove(tmp_path, cleanup_ec);
        fail("catalog.pipeline.state_write_failed",
             "Failed to atomically commit pipeline state file '" + u8(state_file) + "': " + rename_ec.message());
    }
}

bool extract_action_failure(const Json& result, string& code_out, string& message_out) {
    if (!result.is_object()) {
        return false;
    }
    if (result.contains("ok") && result["ok"].is_boolean() && !result["ok"].get<bool>()) {
        code_out = (result.contains("code") && result["code"].is_string())
                       ? result["code"].get<string>()
                       : "catalog.pipeline.action_failed";
        message_out = (result.contains("message") && result["message"].is_string())
                          ? result["message"].get<string>()
                          : "Pipeline action reported ok=false";
        return true;
    }
    if (result.contains("success") && result["success"].is_boolean() && !result["success"].get<bool>()) {
        code_out = (result.contains("code") && result["code"].is_string())
                       ? result["code"].get<string>()
                       : "catalog.pipeline.action_failed";
        message_out = (result.contains("message") && result["message"].is_string())
                          ? result["message"].get<string>()
                          : "Pipeline action reported success=false";
        return true;
    }
    if (result.contains("status") && result["status"].is_string()) {
        const string st = result["status"].get<string>();
        if (st == "failed" || st == "error") {
            code_out = (result.contains("code") && result["code"].is_string())
                           ? result["code"].get<string>()
                           : "catalog.pipeline.action_failed";
            message_out = (result.contains("message") && result["message"].is_string())
                              ? result["message"].get<string>()
                              : "Pipeline action reported status='" + st + "'";
            return true;
        }
    }
    if (result.contains("error") && !result["error"].is_null()) {
        const Json& err = result["error"];
        if (err.is_boolean() && !err.get<bool>()) {
            return false;
        }
        if (err.is_string()) {
            const string err_str = err.get<string>();
            if (err_str.empty()) {
                return false;
            }
            code_out = "catalog.pipeline.action_failed";
            message_out = err_str;
            return true;
        }
        if (err.is_object()) {
            code_out = (err.contains("code") && err["code"].is_string())
                           ? err["code"].get<string>()
                           : "catalog.pipeline.action_failed";
            message_out = (err.contains("message") && err["message"].is_string())
                              ? err["message"].get<string>()
                              : "Pipeline action returned an error object";
            return true;
        }
        code_out = "catalog.pipeline.action_failed";
        message_out = "Pipeline action returned an error value";
        return true;
    }
    return false;
}

} // namespace

Json catalog_pipeline(const Path& state_file, const Json& steps, const PipelineAction& action) {
    if (state_file.empty() || state_file.filename().empty()) {
        fail("catalog.pipeline.invalid_state_path",
             "Pipeline state file path must be a non-empty file path");
    }
    if (!action) {
        fail("catalog.pipeline.missing_action",
             "Pipeline action callback must be callable");
    }

    std::map<string, std::size_t> index_by_id;
    const std::vector<ValidatedStep> validated_steps = validate_steps(steps, index_by_id);
    const std::vector<std::size_t> execution_order = compute_execution_order(validated_steps, index_by_id);
    const std::map<string, Json> saved_by_id = load_saved_steps(state_file);

    std::vector<StepState> states(validated_steps.size());
    for (std::size_t i = 0; i < validated_steps.size(); ++i) {
        states[i].id = validated_steps[i].id;
        states[i].operation = validated_steps[i].operation;
        states[i].descriptor = validated_steps[i].explicit_descriptor;
        states[i].max_retries = validated_steps[i].max_retries;
    }

    for (const std::size_t idx : execution_order) {
        const ValidatedStep& step = validated_steps[idx];
        StepState& st = states[idx];

        const auto saved_it = saved_by_id.find(step.id);
        if (saved_it == saved_by_id.end()) {
            continue;
        }
        const Json& saved = saved_it->second;
        if (saved["descriptor"] != step.explicit_descriptor) {
            continue;
        }

        if (saved.contains("attemptFailures") && saved["attemptFailures"].is_array()) {
            st.attempt_failures = saved["attemptFailures"];
        }

        if (saved["status"] == "completed") {
            bool all_deps_resumed = true;
            for (const string& dep_id : step.depends_on) {
                const std::size_t dep_idx = index_by_id.at(dep_id);
                if (!states[dep_idx].resumed) {
                    all_deps_resumed = false;
                    break;
                }
            }
            if (all_deps_resumed) {
                st.status = "completed";
                st.resumed = true;
                if (saved.contains("attempts") && saved["attempts"].is_number_unsigned()) {
                    st.attempts = static_cast<std::size_t>(saved["attempts"].get<std::uint64_t>());
                }
                if (saved.contains("result")) {
                    st.result = saved["result"];
                }
                if (saved.contains("coverage")) {
                    st.coverage = saved["coverage"];
                }
                st.error = nullptr;
            }
        }
    }

    bool any_failed_or_blocked = false;
    for (const std::size_t idx : execution_order) {
        const ValidatedStep& step = validated_steps[idx];
        StepState& st = states[idx];

        if (st.resumed) {
            continue;
        }

        Json failed_deps = Json::array();
        for (const string& dep_id : step.depends_on) {
            const std::size_t dep_idx = index_by_id.at(dep_id);
            if (states[dep_idx].status != "completed") {
                failed_deps.push_back(dep_id);
            }
        }

        if (!failed_deps.empty()) {
            st.status = "blocked";
            st.error = Json{
                {"code", "catalog.pipeline.dependency_failed"},
                {"message", "Step '" + step.id + "' blocked due to failed or incomplete dependencies"},
                {"dependencies", std::move(failed_deps)}
            };
            any_failed_or_blocked = true;
            write_state_atomic(state_file, build_pipeline_snapshot(validated_steps, states, execution_order, "running"));
            continue;
        }

        const std::size_t max_attempts = 1 + step.max_retries;
        bool succeeded = false;

        for (std::size_t attempt = 1; attempt <= max_attempts; ++attempt) {
            Json action_input = Json::object();
            action_input["id"] = step.id;
            action_input["operation"] = step.operation;
            action_input["request"] = step.request;
            action_input["dependsOn"] = step.depends_on;
            Json deps_results = Json::object();
            for (const string& dep_id : step.depends_on) {
                const std::size_t dep_idx = index_by_id.at(dep_id);
                deps_results[dep_id] = states[dep_idx].result;
            }
            action_input["dependencies"] = std::move(deps_results);
            action_input["attempt"] = attempt;
            action_input["maxRetries"] = step.max_retries;

            bool attempt_failed = false;
            string err_code;
            string err_msg;
            Json action_result = nullptr;

            try {
                action_result = action(action_input);
                if (extract_action_failure(action_result, err_code, err_msg)) {
                    attempt_failed = true;
                }
            } catch (const std::exception& ex) {
                attempt_failed = true;
                err_code = "catalog.pipeline.action_exception";
                err_msg = ex.what();
            } catch (...) {
                attempt_failed = true;
                err_code = "catalog.pipeline.action_exception";
                err_msg = "Pipeline step action threw an error";
            }

            st.attempts = attempt;

            if (!attempt_failed) {
                st.status = "completed";
                st.result = std::move(action_result);
                st.error = nullptr;
                if (st.result.is_object() && st.result.contains("coverage")) {
                    st.coverage = st.result["coverage"];
                } else {
                    st.coverage = nullptr;
                }
                write_state_atomic(state_file, build_pipeline_snapshot(validated_steps, states, execution_order, "running"));
                succeeded = true;
                break;
            }

            Json failure_detail = Json::object();
            failure_detail["attempt"] = attempt;
            failure_detail["code"] = err_code;
            failure_detail["message"] = err_msg;
            if (!action_result.is_null()) {
                failure_detail["details"] = action_result;
            }
            st.attempt_failures.push_back(failure_detail);
            st.error = Json{
                {"code", err_code},
                {"message", err_msg},
                {"attempt", attempt}
            };
            st.status = (attempt < max_attempts) ? "retrying" : "failed";
            write_state_atomic(state_file, build_pipeline_snapshot(validated_steps, states, execution_order, "running"));
        }

        if (!succeeded) {
            any_failed_or_blocked = true;
        }
    }

    const string final_status = any_failed_or_blocked ? "failed" : "completed";
    Json final_snapshot = build_pipeline_snapshot(validated_steps, states, execution_order, final_status);
    write_state_atomic(state_file, final_snapshot);
    return final_snapshot;
}

} // namespace cx::upstream_native
