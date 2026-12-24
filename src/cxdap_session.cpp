// SPDX-License-Identifier: Apache-2.0
#include "cxdap.hpp"
#include "cxdap_breakpoint_locations.hpp"
#include "cxdbg_symbol_queries.hpp"
#include "cxdbg_dwarf_frame_locals.hpp"
#include <set>
#include <algorithm>
#include <bit>
#include <charconv>
#include <limits>
#include <iterator>
#include <system_error>
#include <sstream>

namespace cx::debug {
namespace {
bool parse_hit_count(const Json& entry, std::uint32_t& count) {
    if (!entry.contains("hitCondition")) return true;
    const auto& condition = entry["hitCondition"];
    if (!condition.is_string()) return false;
    const auto& text = condition.get_ref<const string&>();
    const auto last = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), last, count);
    return parsed.ec == std::errc{} && parsed.ptr == last && count != 0;
}
bool integer(const Json& value, std::int64_t& result) {
    if (!value.is_number_integer()) return false;
    if (value.is_number_unsigned() && value.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) return false;
    result = value.get<std::int64_t>(); return true;
}
bool within(const Path& candidate, const Path& root) {
    auto item = candidate.begin();
    for (auto part = root.begin(); part != root.end(); ++part, ++item)
        if (item == candidate.end() || *item != *part) return false;
    return true;
}
bool local_path(const Path& candidate) {
    const auto value = u8(candidate);
    return !value.starts_with("//") && !value.starts_with("\\\\") && value.find('\0') == string::npos;
}
bool checked_path(const Json& arguments, const char* key, const Path& root, Path& result,
                  bool program, string& error) {
    if (!arguments.contains(key) || !arguments[key].is_string()) { error = string("missing or invalid ") + key; return false; }
    auto candidate = cx::path(arguments[key].get<string>());
    if (!local_path(candidate)) { error = string(key) + " must be a local path without NUL"; return false; }
    if (candidate.is_relative()) candidate = root / candidate;
    std::error_code code;
    candidate = fs::weakly_canonical(candidate, code);
    if (code || !within(candidate, root)) { error = string(key) + " must resolve inside the workspace root"; return false; }
    if ((program && !fs::is_regular_file(candidate, code)) || (!program && !fs::is_directory(candidate, code)) || code) {
        error = string(key) + (program ? " must name an existing local program file" : " must name an existing local directory"); return false;
    }
    result = std::move(candidate); return true;
}
std::optional<std::uint64_t> requested_thread(const Json& arguments) {
    if (!arguments.contains("threadId")) return std::nullopt;
    std::int64_t value = 0;
    if (!integer(arguments["threadId"], value) || value <= 0) return std::nullopt;
    return static_cast<std::uint64_t>(value);
}
string address_text(std::uint64_t value) {
    std::ostringstream output; output << "0x" << std::hex << value; return output.str();
}
Json native_module(const Module& module, const DebugMaterials* materials) {
    Json item{{"id", module.id}, {"name", module.name}, {"path", module.path},
        {"cxdbg", {{"mainImage", module.main_image}, {"runtimeImageBaseKnown", module.image_base.has_value()},
            {"scope", "owned-main-image"}}}};
    if (module.image_base) item["cxdbg"]["imageBase"] = address_text(*module.image_base);
    if (materials && module.path == u8(materials->program)) {
        item["symbolStatus"] = "Explicit local debug material: " + materials->status;
        if (materials->symbols) item["symbolFilePath"] = u8(*materials->symbols);
    } else item["symbolStatus"] = "No explicit supported local symbol material is loaded";
    return item;
}
Json native_stack_frame(const StackFrame& frame, const DebugMaterials* material, std::int64_t id,
                        std::uint64_t epoch) {
    Json result = {{"id",id}, {"name",string(frame.return_address ? "Return address " : "PC ")+address_text(frame.pc)},
        {"line",0}, {"column",0}, {"instructionPointerReference",address_text(frame.pc)},
        {"cxdbg",{{"pc",address_text(frame.pc)},{"sp",address_text(frame.sp)},{"bp",address_text(frame.bp)},
            {"addressRole",frame.return_address ? "return-address" : "current-instruction"},{"stopEpoch",epoch},
            {"sourceUnavailable","No proven main-image mapping from raw PC to the explicit offline address space"}}}};
    if(!material || !frame.module_offset || frame.module!=u8(material->program) || frame.address_kind!=material->address_kind) return result;
    result["moduleId"]=frame.module;
    result["cxdbg"]["moduleOffset"]=*frame.module_offset;
    result["cxdbg"]["addressKind"]=frame.address_kind;
    const auto function=debug_material_function_name(*material,*frame.module_offset);
    if(function) {
        result["name"]=*function+" @ "+address_text(frame.pc);
        result["cxdbg"]["functionName"]=*function;
        result["cxdbg"]["functionSymbolSource"]=material->pdb_lookup?"explicit PDB procedure range":"explicit DWARF subprogram range";
    }
    const auto location=debug_material_offset_lookup(*material,*frame.module_offset);
    const auto& candidates=location["matches"];
    if(candidates.empty()) { result["cxdbg"]["sourceUnavailable"]="The proven module address has no supported local line record"; return result; }
    const auto& selected=candidates.front();
    for(const auto& candidate:candidates)
        if(candidate["source"]!=selected["source"] || candidate["line"]!=selected["line"] || candidate["column"]!=selected["column"]) {
            result["cxdbg"]["sourceUnavailable"]="The supplied material has multiple source locations for this address";
            result["cxdbg"]["sourceCandidates"]=candidates; return result;
        }
    const auto source=selected["source"].get<string>();
    const auto slash=source.find_last_of("/\\");
    const auto name=slash==string::npos ? source : source.substr(slash+1);
    result["source"]={{"name",name},{"origin","Explicit local debug line material; source content is not opened"},
        {"adapterData",{{"recordedPath",source},{"program",frame.module},{"addressKind",frame.address_kind}}}};
    result["line"]=selected["line"];
    result["column"]=selected["column"].is_null() ? Json(0) : selected["column"];
    result["name"]=(function?*function:name+":"+std::to_string(selected["line"].get<std::uint32_t>()))+" @ "+address_text(frame.pc);
    result["cxdbg"].erase("sourceUnavailable");
    return result;
}
string render_stack_scalar(const DwarfFrameLocal& local, std::uint64_t raw) {
    switch (local.encoding) {
    case DwarfLocalEncoding::boolean:
        return raw ? "true" : "false";
    case DwarfLocalEncoding::signed_integer: {
        const auto bits = static_cast<unsigned>(*local.size) * 8;
        if (bits < 64 && (raw & (std::uint64_t{1} << (bits - 1))))
            raw |= ~std::uint64_t{0} << bits;
        return std::to_string(std::bit_cast<std::int64_t>(raw));
    }
    case DwarfLocalEncoding::unsigned_integer:
        return std::to_string(raw);
    case DwarfLocalEncoding::floating_point: {
        char buffer[64];
        const auto value = *local.size == 4
            ? static_cast<double>(std::bit_cast<float>(static_cast<std::uint32_t>(raw)))
            : std::bit_cast<double>(raw);
        const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
        return result.ec == std::errc{} ? string(buffer, result.ptr) : string{};
    }
    case DwarfLocalEncoding::unknown:
        return {};
    }
    return {};
}

OwnedValueSnapshot native_frame_locals(Engine& engine, const DebugMaterials* materials,
                                        const OwnedValueFrame& owned) {
    const auto& frame = owned.native;
    if (frame.return_address)
        return {false, {}, "Native local reads require the current owned stack frame"};
    if (!materials || !materials->dwarf_dies || !frame.module_offset ||
        frame.module != u8(materials->program) || frame.address_kind != materials->address_kind)
        return {false, {}, "No DWARF variable material matches this owned main-image frame"};
    const auto plan = plan_dwarf_frame_locals(*materials->dwarf_dies, *frame.module_offset);
    if (plan.status != DwarfFrameLocalsStatus::ok)
        return {false, {}, "No unique DWARF subprogram covers the current instruction"};

    constexpr std::size_t max_locals = 128;
    const auto count = std::min(plan.locals.size(), max_locals);
    std::vector<StackScalarSlot> slots;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& local = plan.locals[i];
        if (local.frame_offset && local.size)
            slots.push_back({*local.frame_offset, static_cast<std::uint8_t>(*local.size)});
    }
    const auto values = slots.empty()
        ? std::vector<std::optional<std::uint64_t>>{}
        : engine.read_stack_scalars(owned.thread, frame, slots);
    OwnedValueSnapshot snapshot;
    snapshot.available = true;
    using Value = editor::DapLocalValue;
    std::size_t slot = 0;
    for (std::size_t index = 0; index < count; ++index) {
        const auto& local = plan.locals[index];
        if (!local.frame_offset || !local.size) {
            snapshot.locals.emplace_back(local.name, Value::unavailable(local.unavailable_reason));
            continue;
        }
        const auto raw = slot < values.size() ? values[slot] : std::nullopt;
        ++slot;
        if (!raw) {
            snapshot.locals.emplace_back(local.name, Value::unavailable("Owned stack slot is unavailable at this stop"));
            continue;
        }
        snapshot.locals.emplace_back(local.name, Value::scalar(render_stack_scalar(local, *raw), local.type_name));
    }
    return snapshot;
}
}

DapSession::DapSession(std::unique_ptr<Engine> engine, Path root, OwnedValueProvider values)
    : engine_(std::move(engine)), value_provider_(std::move(values)) {
    if (!local_path(root)) return;
    std::error_code error;
    root_ = fs::weakly_canonical(std::move(root), error);
    if (error) root_.clear();
}
Json DapSession::deferred_source_breakpoints(const SourceBreakpointGroup& group) const {
    Json result = Json::array();
    for (const auto& value : group.requested)
        result.push_back({{"id", value.id}, {"verified", false},
            {"line", value.line - (lines_start_at_one_ ? 0 : 1)},
            {"message", "Awaiting the stopped owned image and its source line material"}});
    return result;
}

bool DapSession::parse_log_message(const string& message, LogMessage& parts) {
    if (message.empty() || message.size() > 4096 || message.find('\0') != string::npos) return false;
    string literal;
    std::size_t names = 0;
    for (std::size_t i = 0; i < message.size(); ++i) {
        const auto ch = message[i];
        if (ch != '{' && ch != '}') {
            literal += ch;
            continue;
        }
        if (i + 1 < message.size() && message[i + 1] == ch) {
            literal += ch;
            ++i;
            continue;
        }
        if (ch == '}' || ++names > 32) return false;
        const auto end = message.find('}', i + 1);
        if (end == string::npos || end == i + 1) return false;
        const auto name = message.substr(i + 1, end - i - 1);
        const auto letter = [](char c) { return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
        if (!letter(name.front()) || !std::ranges::all_of(name, [&](char c) {
                return letter(c) || (c >= '0' && c <= '9');
            })) return false;
        if (!literal.empty()) parts.push_back({std::exchange(literal, {}), false});
        parts.push_back({name, true});
        i = end;
    }
    if (!literal.empty()) parts.push_back({std::move(literal), false});
    return true;
}

string DapSession::render_log_message(const LogMessage& parts, const Event& stop) {
    // A logpoint is transient. Keep its value handles separate from the
    // interactive scopes published for visible stops.
    editor::DapValueViews snapshot;
    std::int64_t locals = 0;
    if ((value_provider_ || engine_->supports_stack_scalars()) &&
        std::ranges::any_of(parts, &LogPart::local_name)) {
        const auto trace = engine_->stack_trace(stop.thread, 1);
        if (trace.available && !trace.frames.empty()) {
            const OwnedValueFrame frame{stop.process, stop.thread, stop_epoch_ + 1, 1, trace.frames.front()};
            try {
                auto values = value_provider_ ? value_provider_(frame)
                    : native_frame_locals(*engine_, materials_ ? &*materials_ : nullptr, frame);
                if (values.available) {
                    snapshot.begin_stop();
                    locals = snapshot.add_frame(1, std::move(values.locals));
                }
            } catch (const std::exception&) {
                locals = 0;
            }
        }
    }
    string text;
    for (const auto& part : parts) {
        if (!part.local_name) {
            text += part.text;
            continue;
        }
        const auto value = locals ? snapshot.lookup_local(locals, part.text) : std::nullopt;
        text += value ? value->at("value").get<string>() : "<unavailable>";
    }
    if (!text.ends_with('\n')) text += '\n';
    return text;
}

void DapSession::rebind_source_breakpoints() {
    auto address_offsets = instruction_breakpoint_offsets_;
    std::vector<std::uint64_t> selected_offsets;
    decltype(active_source_breakpoints_) active;
    auto bind = [&](std::uint64_t offset, ActiveSourceBreakpoint bound) {
        if (const auto old = active_source_breakpoints_.find(offset); old != active_source_breakpoints_.end()) {
            const auto previous = std::ranges::find_if(old->second, [&](const auto& item) {
                return item.id == bound.id && item.stop_on_hit == bound.stop_on_hit;
            });
            if (previous != old->second.end()) bound.hits = previous->hits;
        }
        active[offset].push_back(std::move(bound));
        selected_offsets.push_back(offset);
        if (std::ranges::find(address_offsets, offset) == address_offsets.end())
            address_offsets.push_back(offset);
    };
    function_responses_ = Json::array();
    for (const auto& [name, id, stop_on_hit] : function_breakpoints_) {
        Json row{{"id", id}, {"verified", false}};
        const auto offset = materials_ ? debug_material_function_entry(*materials_, name) : std::nullopt;
        if (offset) {
            row["verified"] = true;
            bind(*offset, {id, stop_on_hit, 0, {}});
        } else {
            row["message"] = "No unique function entry in the owned image: " + name;
        }
        function_responses_.push_back(std::move(row));
    }
    const bool can_bind = materials_ && loaded_sources_ &&
        (materials_->address_kind == "pe-rva" || materials_->address_kind == "elf-link-time-virtual-address");
    for (auto& [key, group] : source_breakpoints_) {
        (void)key;
        group.responses = Json::array();
        const auto identity = can_bind ? loaded_sources_->resolve_request(group.source) : DapSourceIdentity{};
        for (const auto& request : group.requested) {
            Json row{{"id", request.id}, {"verified", false},
                     {"line", request.line - (lines_start_at_one_ ? 0 : 1)}};
            const MaterialLine* chosen = nullptr;
            bool ambiguous = false;
            if (can_bind && identity) {
                for (const auto& line : materials_->lines) {
                    if (line.line < request.line ||
                        std::find(identity.recorded_paths.begin(), identity.recorded_paths.end(), line.source) == identity.recorded_paths.end())
                        continue;
                    if (line.line == request.line && request.column && line.column && *line.column < *request.column)
                        continue;
                    const auto rank = std::pair{line.line, line.column.value_or(UINT32_MAX)};
                    if (!chosen || rank < std::pair{chosen->line, chosen->column.value_or(UINT32_MAX)}) {
                        chosen = &line;
                        ambiguous = false;
                    } else if (rank == std::pair{chosen->line, chosen->column.value_or(UINT32_MAX)} &&
                               chosen->offset != line.offset) {
                        ambiguous = true;
                    }
                }
            }
            if (!can_bind) row["message"] = "Owned image source line material is unavailable";
            else if (!identity) row["message"] = identity.error;
            else if (!chosen) row["message"] = "No recorded breakpoint location matches this source";
            else if (ambiguous) row["message"] = "Several instruction addresses match this source location";
            else {
                row["line"] = chosen->line - (lines_start_at_one_ ? 0 : 1);
                if (chosen->column && *chosen->column > 0)
                    row["column"] = *chosen->column - (columns_start_at_one_ ? 0 : 1);
                row["verified"] = true;
                bind(chosen->offset, {request.id, request.stop_on_hit, 0, request.log});
            }
            group.responses.push_back(std::move(row));
        }
    }
    string error;
    if (!engine_->set_main_image_breakpoints(address_offsets, error)) {
        for (auto& row : function_responses_) if (row.at("verified") == true) {
            row["verified"] = false;
            row["message"] = error.empty() ? "Owned image breakpoint installation failed" : error;
        }
        for (auto& [key, group] : source_breakpoints_) {
            (void)key;
            for (auto& row : group.responses) if (row.at("verified") == true) {
                row["verified"] = false;
                row["message"] = error.empty() ? "Owned image breakpoint installation failed" : error;
            }
        }
    } else {
        source_breakpoint_offsets_ = std::move(selected_offsets);
        active_source_breakpoints_ = std::move(active);
    }
    source_breakpoints_changed_ = false;
}
void DapSession::invalidate_frames(bool stopped) {
    frame_ids_.clear(); value_frames_.clear(); value_scope_refs_.clear(); unavailable_values_.clear();
    if (stopped) value_views_.begin_stop(); else value_views_.clear();
}
Json DapSession::response(const Json& request, bool success, Json body, const string& message) {
    std::int64_t sequence = 0;
    if (request.is_object() && request.contains("seq")) (void)integer(request["seq"], sequence);
    const auto command = request.is_object() && request.contains("command") && request["command"].is_string()
        ? request["command"].get<string>() : string{};
    Json result{{"seq", next_seq_++}, {"type", "response"}, {"request_seq", sequence},
                {"success", success}, {"command", command}};
    if (!body.is_null()) result["body"] = std::move(body);
    if (!success && !message.empty()) result["message"] = message;
    return result;
}
Json DapSession::event(const string& name, Json body) {
    Json result{{"seq", next_seq_++}, {"type", "event"}, {"event", name}};
    if (!body.is_null()) result["body"] = std::move(body);
    return result;
}
std::vector<Json> DapSession::translate(const std::vector<Event>& events) {
    std::vector<Json> result;
    for (const auto& value : events) {
        switch (value.kind) {
        case EventKind::process:
            result.push_back(event("process", {{"name", value.message}, {"systemProcessId", value.process},
                {"isLocalProcess", true}, {"startMethod", "launch"}})); break;
        case EventKind::stopped: {
            unreported_resume_thread_.reset();
            if (source_breakpoints_changed_ && engine_->supports_instruction_breakpoints()) {
                rebind_source_breakpoints();
                for (const auto& breakpoint : function_responses_)
                    result.push_back(event("breakpoint", {{"reason", "changed"}, {"breakpoint", breakpoint}}));
                for (const auto& [key, group] : source_breakpoints_) {
                    (void)key;
                    for (const auto& breakpoint : group.responses)
                        result.push_back(event("breakpoint", {{"reason", "changed"}, {"breakpoint", breakpoint}}));
                }
            }
            if (resume_after_breakpoint_configuration_ && value.reason == "entry") {
                resume_after_breakpoint_configuration_ = false;
                string error;
                if (engine_->resume(value.thread, error)) break;
                result.push_back(event("output", {{"category","console"},{"output",error+"\n"}}));
            }
            Json hit_ids = Json::array();
            if (value.breakpoint_offset) {
                const auto address = *value.breakpoint_offset;
                if (const auto hit = active_source_breakpoints_.find(address);
                    hit != active_source_breakpoints_.end()) {
                    for (auto& point : hit->second) {
                        if (point.stop_on_hit > 0) {
                            if (point.hits > point.stop_on_hit) continue;
                            if (++point.hits != point.stop_on_hit) continue;
                        }
                        if (point.log.empty()) hit_ids.push_back(point.id);
                        else result.push_back(event("output", {{"category", "console"},
                                                               {"output", render_log_message(point.log, value)}}));
                    }
                    if (hit_ids.empty() && std::ranges::find(instruction_breakpoint_offsets_, address) ==
                                             instruction_breakpoint_offsets_.end()) {
                        string error;
                        if (engine_->resume(value.thread, error)) {
                            unreported_resume_thread_ = value.thread;
                            break;
                        }
                        result.push_back(event("output", {{"category", "console"}, {"output", error + "\n"}}));
                    }
                }
            }
            invalidate_frames(true); ++stop_epoch_;
            Json body{{"reason", value.reason.empty() ? "pause" : value.reason}, {"threadId", value.thread},
                {"allThreadsStopped", engine_->all_threads_controlled()}};
            if (!value.message.empty()) body["description"] = value.message;
            if (!hit_ids.empty()) body["hitBreakpointIds"] = std::move(hit_ids);
            result.push_back(event("stopped", std::move(body))); break;
        }
        case EventKind::continued:
            invalidate_frames();
            if (std::exchange(unreported_resume_thread_, {}) == value.thread) break;
            result.push_back(event("continued", {{"threadId", value.thread}, {"allThreadsContinued", engine_->all_threads_controlled()}})); break;
        case EventKind::thread_started:
            result.push_back(event("thread", {{"reason", "started"}, {"threadId", value.thread}})); break;
        case EventKind::thread_exited:
            invalidate_frames(engine_->state() == State::stopped);
            result.push_back(event("thread", {{"reason", "exited"}, {"threadId", value.thread}})); break;
        case EventKind::output:
            if (!value.message.empty()) result.push_back(event("output", {{"category", value.reason == "stdout" || value.reason == "stderr" ? value.reason : string("console")},
                {"output", value.message}}));
            break;
        case EventKind::module_loaded:
        case EventKind::module_unloaded:
            if (value.module) result.push_back(event("module", {{"reason", value.kind == EventKind::module_loaded ? "new" : "removed"},
                {"module", native_module(*value.module, materials_ ? &*materials_ : nullptr)}}));
            break;
        case EventKind::exited:
            invalidate_frames();
            result.push_back(event("exited", {{"exitCode", value.exit_code}}));
            if (!terminated_event_) {
                terminated_event_ = true; finished_ = true;
                result.push_back(event("terminated"));
            }
            break;
        }
    }
    return result;
}

std::vector<Json> DapSession::handle(const Json& request) {
    std::vector<Json> result;
    auto fail = [&](const string& message) { result.push_back(response(request, false, nullptr, message)); };
    auto abandon_launch = [&](const string& message) {
        if (pending_launch_request_) result.push_back(response(*pending_launch_request_, false, nullptr, message));
        pending_launch_request_.reset(); pending_.reset(); pending_symbols_.reset();
    };
    auto append_poll = [&] {
        auto messages = poll(std::chrono::milliseconds(0));
        result.insert(result.end(), std::make_move_iterator(messages.begin()), std::make_move_iterator(messages.end()));
    };
    try {
        std::int64_t sequence = 0;
        if (!request.is_object() || !request.contains("type") || request["type"] != "request" ||
            !request.contains("seq") || !integer(request["seq"], sequence) || sequence <= 0 ||
            !request.contains("command") || !request["command"].is_string() || request["command"].get_ref<const string&>().empty()) {
            fail("malformed DAP request"); return result;
        }
        if (!engine_) { fail("local debug engine is unavailable"); return result; }
        const auto command = request["command"].get<string>();
        const auto arguments = request.value("arguments", Json::object());
        if (!arguments.is_object()) { fail("arguments must be an object"); return result; }
        if (command == "initialize") {
            if (initialized_) { fail("initialize was already received"); return result; }
            if(arguments.contains("linesStartAt1")&&!arguments["linesStartAt1"].is_boolean()){fail("linesStartAt1 must be boolean");return result;}
            if(arguments.contains("columnsStartAt1")&&!arguments["columnsStartAt1"].is_boolean()){fail("columnsStartAt1 must be boolean");return result;}
            lines_start_at_one_=arguments.value("linesStartAt1",true);
            columns_start_at_one_=arguments.value("columnsStartAt1",true);
            client_variable_types_ = arguments.value("supportsVariableType", false);
            initialized_ = true;
            result.push_back(response(request, true, {
                {"supportsConfigurationDoneRequest", true}, {"supportsTerminateRequest", true},
                {"supportsCancelRequest", true}, {"supportTerminateDebuggee", false}, {"supportSuspendDebuggee", false},
                {"supportsFunctionBreakpoints", engine_->supports_instruction_breakpoints()}, {"supportsConditionalBreakpoints", false},
                {"supportsHitConditionalBreakpoints", engine_->supports_instruction_breakpoints()},
                {"supportsLogPoints", engine_->supports_instruction_breakpoints()},
                {"supportsDataBreakpoints", false},
                {"supportsInstructionBreakpoints", engine_->supports_instruction_breakpoints()}, {"supportsEvaluateForHovers", value_provider_ || engine_->supports_stack_scalars()},
                {"supportsSetVariable", false}, {"supportsSetExpression", false},
                {"supportsReadMemoryRequest", false}, {"supportsWriteMemoryRequest", false},
                {"supportsLoadedSourcesRequest", true},{"supportsBreakpointLocationsRequest",true},
                {"supportsModulesRequest", engine_->supports_modules()}, {"supportsExceptionInfoRequest", engine_->supports_exception_info()},
                {"supportsDisassembleRequest", false}, {"supportsSteppingGranularity", engine_->supports_step()},
                {"supportsDelayedStackTraceLoading", false},
                {"supportsSingleThreadExecutionRequests", false}, {"exceptionBreakpointFilters", Json::array()},
                {"cxdbg", {{"launchOwnedProgramOnly", true}, {"attach", false}, {"stackTrace", engine_->supports_stack()},
                    {"stackUnwind","bounded-x64-frame-pointer"}, {"stackVariables", value_provider_ || engine_->supports_stack_scalars()},
                    {"valueProvider", value_provider_ ? "owned-stopped-frame-snapshot" : engine_->supports_stack_scalars()
                        ? "owned-linux-dwarf-stack" : "unavailable-no-native-locals-provider"},
                    {"sourceStepping", false}, {"instructionStepIn", engine_->supports_step()},
                    {"allThreadsControlled", engine_->all_threads_controlled()}, {"debuggeeInput", "closed"},
                    {"moduleScope", engine_->supports_modules() ? "owned-main-image" : "unavailable"},
                    {"cancellation", "pending-launch-before-process-creation"}, {"synchronousNativeOperationsPreemptible", false},
                    {"offlineDebugMaterials", true}, {"sourceContent", false},{"explicitSourceContent",true}, {"symbolFile", "explicit-local-only"},
                    {"materialQueries", Json::array({"cxdbg/symbols", "cxdbg/lineToOffsets", "cxdbg/offsetToSource"})},
                    {"childOutput", "stdout-and-stderr-events"}}}
            }));
            result.push_back(event("initialized")); return result;
        }
        if (!initialized_) { fail("initialize must be sent first"); return result; }
        if (command == "attach" || command == "readMemory" || command == "writeMemory" || command == "disassemble") {
            fail(command + " is unavailable; this session controls only its explicitly launched local program"); return result;
        }
        if (command == "disconnect" && (finished_ || !launched_)) {
            abandon_launch("cancelled"); finished_ = true; result.push_back(response(request, true)); return result;
        }
        if (command == "cancel") {
            std::int64_t target = 0;
            if (arguments.contains("progressId")) { fail("progress cancellation is unavailable; use requestId for a pending launch"); return result; }
            if (arguments.contains("requestId") && (!integer(arguments.at("requestId"), target) || target <= 0)) { fail("requestId must be a positive request sequence"); return result; }
            const bool cancelled = target && pending_launch_request_ && pending_launch_request_->at("seq") == target && !launched_;
            if (cancelled) abandon_launch("cancelled");
            result.push_back(response(request, true, {{"cxdbg", {{"cancelledPendingLaunch", cancelled}}}})); return result;
        }
        if (command == "terminate" && !launched_ && pending_) {
            abandon_launch("cancelled"); finished_ = true;
            result.push_back(response(request, true));
            if (!terminated_event_) { terminated_event_ = true; result.push_back(event("terminated")); }
            return result;
        }
        if (command == "setFunctionBreakpoints") {
            if (!engine_->supports_instruction_breakpoints()) {
                fail("Function breakpoints are unavailable on this backend"); return result;
            }
            const auto entries = arguments.value("breakpoints", Json::array());
            if (!entries.is_array() || entries.size() > 64) {
                fail("Function breakpoints must be a bounded array"); return result;
            }
            decltype(function_breakpoints_) requested;
            Json deferred = Json::array();
            for (const auto& entry : entries) {
                if (!entry.is_object() || !entry.contains("name") || !entry["name"].is_string() ||
                    entry["name"].get_ref<const string&>().empty() || entry.contains("condition")) {
                    fail("Function breakpoints require an unconditional function name"); return result;
                }
                std::uint32_t stop_on_hit = 0;
                if (!parse_hit_count(entry, stop_on_hit)) {
                    fail("Function breakpoint hitCondition must be a positive decimal count"); return result;
                }
                const auto& name = entry["name"].get_ref<const string&>();
                if (std::ranges::any_of(requested, [&](const auto& prior) { return prior.name == name; })) {
                    fail("Duplicate function breakpoint name"); return result;
                }
                const auto previous = std::ranges::find_if(function_breakpoints_,
                    [&](const auto& prior) { return prior.name == name && prior.stop_on_hit == stop_on_hit; });
                const auto id = previous == function_breakpoints_.end() ? next_breakpoint_id_++ : previous->id;
                requested.push_back({name, id, stop_on_hit});
                deferred.push_back({{"id", id}, {"verified", false}, {"message", "Awaiting an owned image stop"}});
            }
            function_breakpoints_ = std::move(requested);
            function_responses_ = std::move(deferred);
            source_breakpoints_changed_ = true;
            if (launched_ && engine_->state() == State::stopped) rebind_source_breakpoints();
            result.push_back(response(request, true, {{"breakpoints", function_responses_}}));
            return result;
        }
        if (command == "setBreakpoints") {
            const auto entries = arguments.value("breakpoints", Json::array());
            if (!entries.is_array() || entries.size() > 64) { fail("breakpoints must be a bounded array"); return result; }
            if (!engine_->supports_instruction_breakpoints()) {
                Json rows = Json::array();
                for (const auto& request : entries) {
                    Json row{{"verified", false}, {"message", "The owned backend does not install source breakpoints"}};
                    if (request.is_object() && request.contains("line")) row["line"] = request["line"];
                    rows.push_back(std::move(row));
                }
                result.push_back(response(request, true, {{"breakpoints", std::move(rows)}})); return result;
            }
            const auto source = arguments.value("source", Json::object());
            if (!source.is_object() ||
                (!source.contains("path") && !source.contains("sourceReference"))) {
                fail("Source breakpoints require a source path or registered reference"); return result;
            }
            string key;
            if (source.contains("path") && source["path"].is_string()) {
                key = source["path"].get<string>();
                if (key.empty() || !local_path(cx::path(key))) { fail("Invalid local breakpoint source path"); return result; }
                std::replace(key.begin(), key.end(), '\\', '/');
            } else {
                std::int64_t reference = 0;
                if (!source.contains("sourceReference") || !integer(source["sourceReference"], reference) || reference <= 0) {
                    fail("Invalid source breakpoint reference"); return result;
                }
                key = "reference:" + std::to_string(reference);
            }
            SourceBreakpointGroup group;
            group.source = source;
            const auto existing = source_breakpoints_.find(key);
            for (const auto& entry : entries) {
                std::int64_t line = 0, column = 0;
                if (!entry.is_object() || !entry.contains("line") || !integer(entry["line"], line) ||
                    line < (lines_start_at_one_ ? 1 : 0) || line >= UINT32_MAX ||
                    (entry.contains("column") && (!integer(entry["column"], column) ||
                        column < (columns_start_at_one_ ? 1 : 0) || column >= UINT32_MAX))) {
                    fail("Source breakpoint positions must fit the configured coordinate space"); return result;
                }
                if (entry.contains("condition")) {
                    fail("Expression conditions are unavailable"); return result;
                }
                SourceBreakpoint value{0, static_cast<std::uint32_t>(line + (lines_start_at_one_ ? 0 : 1)), {}};
                if (entry.contains("logMessage")) {
                    const auto& message = entry["logMessage"];
                    if (!engine_->supports_instruction_breakpoints() || !message.is_string() ||
                        !parse_log_message(message.get_ref<const string&>(), value.log)) {
                        fail("Source logpoints require text with optional {local_name} placeholders and doubled literal braces");
                        return result;
                    }
                }
                if (!parse_hit_count(entry, value.stop_on_hit)) {
                    fail("Source breakpoint hitCondition must be a positive decimal count"); return result;
                }
                if (entry.contains("column"))
                    value.column = static_cast<std::uint32_t>(column + (columns_start_at_one_ ? 0 : 1));
                if (existing != source_breakpoints_.end()) {
                    const auto& prior = existing->second.requested;
                    const auto found = std::find_if(prior.begin(), prior.end(), [&](const SourceBreakpoint& item) {
                        return item.line == value.line && item.column == value.column &&
                            std::ranges::find(group.requested, item.id, &SourceBreakpoint::id) == group.requested.end();
                    });
                    if (found != prior.end()) value.id = found->id;
                }
                if (!value.id) value.id = next_breakpoint_id_++;
                group.requested.push_back(value);
            }
            group.responses = deferred_source_breakpoints(group);
            source_breakpoints_[key] = std::move(group);
            source_breakpoints_changed_ = true;
            if (launched_ && engine_->state() == State::stopped) rebind_source_breakpoints();
            result.push_back(response(request, true, {{"breakpoints", source_breakpoints_.at(key).responses}}));
            return result;
        }
        if (command == "setExceptionBreakpoints") {
            if (arguments.contains("filters") && (!arguments["filters"].is_array() || !arguments["filters"].empty())) {
                fail("exception filters are unavailable"); return result;
            }
            result.push_back(response(request, true, {{"breakpoints", Json::array()}})); return result;
        }
        if (command == "stepOut" || command == "next") {
            fail(command + " is unsupported by this engine"); return result;
        }
        if (finished_) { fail("the owned debuggee has exited"); return result; }
        if (command == "launch") {
            if (launched_ || pending_) { fail("a local launch is already pending or active"); return result; }
            LaunchOptions options; string error;
            if (root_.empty() || !checked_path(arguments, "program", root_, options.program, true, error)) {
                fail(root_.empty() ? "workspace root is unavailable" : error); return result;
            }
            options.directory = root_;
            if (arguments.contains("cwd") && !checked_path(arguments, "cwd", root_, options.directory, false, error)) {
                fail(error); return result;
            }
            if (arguments.contains("args")) {
                if (!arguments["args"].is_array() || arguments["args"].size() > 512) { fail("args must be a bounded array of strings"); return result; }
                for (const auto& argument : arguments["args"]) {
                    if (!argument.is_string() || argument.get_ref<const string&>().find('\0') != string::npos) { fail("program arguments must be strings without NUL"); return result; }
                    options.arguments.push_back(argument.get<string>());
                }
            }
            if (arguments.contains("env")) {
                if (!arguments["env"].is_object() || arguments["env"].size() > 512) { fail("env must be a bounded object of string overrides"); return result; }
                for (auto item = arguments["env"].begin(); item != arguments["env"].end(); ++item) {
                    if (item.key().empty() || item.key().find('=') != string::npos || item.key().find('\0') != string::npos ||
                        !item.value().is_string() || item.value().get_ref<const string&>().find('\0') != string::npos) {
                        fail("environment overrides must have valid names and string values without NUL"); return result;
                    }
                    options.environment.emplace_back(item.key(), item.value().get<string>());
                }
            }
            if (arguments.contains("stopOnEntry")) {
                if (!arguments["stopOnEntry"].is_boolean()) { fail("stopOnEntry must be boolean"); return result; }
                options.stop_on_entry = arguments["stopOnEntry"].get<bool>();
            }
            std::vector<DapSourceFile> source_files;
            std::vector<DapSourceMap> source_maps;
            if(arguments.contains("sourceFiles")){
                if(!arguments["sourceFiles"].is_array()||arguments["sourceFiles"].size()>512){fail("sourceFiles must be a bounded array");return result;}
                std::size_t bytes=0;
                for(const auto& file:arguments["sourceFiles"]){
                    if(!file.is_object()||!file.contains("path")||!file["path"].is_string()){fail("source file requires a path");return result;}
                    DapSourceFile value;value.path=file["path"].get<string>();
                    if(file.contains("content")){
                        if(!file["content"].is_string()){fail("source file content must be text");return result;}
                        const auto& content=file["content"].get_ref<const string&>();
                        if(content.size()>16u*1024u*1024u-bytes){fail("source content budget exceeded");return result;}
                        bytes+=content.size();value.content=content;
                    }
                    if(file.contains("mimeType")&&!file["mimeType"].is_string()){fail("mimeType must be text");return result;}
                    value.mime_type=file.value("mimeType",string{});source_files.push_back(std::move(value));
                }
            }
            if(arguments.contains("sourceMap")){
                if(!arguments["sourceMap"].is_object()||arguments["sourceMap"].size()>128){fail("sourceMap must be a bounded prefix map");return result;}
                for(auto it=arguments["sourceMap"].begin();it!=arguments["sourceMap"].end();++it){
                    if(!it.value().is_string()){fail("sourceMap destinations must be local paths");return result;}
                    source_maps.push_back({it.key(),it.value().get<string>()});
                }
            }
            if(!source_files.empty()||!source_maps.empty()){
                try{(void)DapLoadedSources(DebugMaterials{},u8(root_),source_files,source_maps);}
                catch(const std::exception& e){fail(e.what());return result;}
            }
            pending_source_files_=std::move(source_files);pending_source_maps_=std::move(source_maps);
            std::optional<Path> symbols;
            if (arguments.contains("symbolFile")) {
                Path selected;
                if (!checked_path(arguments, "symbolFile", root_, selected, true, error)) { fail(error); return result; }
                symbols = std::move(selected);
            }
            pending_symbols_ = std::move(symbols);
            pending_ = std::move(options);
            pending_launch_request_ = request;
            return result;
        }
        if (command == "configurationDone") {
            if (configured_) { fail("configurationDone was already received"); return result; }
            if (!pending_) { fail("no launch is pending"); return result; }
            string error;
            bool started = false;
            if (engine_->supports_instruction_breakpoints() &&
                (!function_breakpoints_.empty() || std::any_of(source_breakpoints_.begin(), source_breakpoints_.end(),
                    [](const auto& entry) { return !entry.second.requested.empty(); }))) {
                resume_after_breakpoint_configuration_ = !pending_->stop_on_entry;
                pending_->stop_on_entry = true;
            }
            try { started = engine_->launch(*pending_, error); }
            catch (const std::exception& startup_error) { error = "Owned program launch failed: " + string(startup_error.what()); }
            if (!started) {
                if (engine_->state() == State::running || engine_->state() == State::stopped) {
                    string cleanup_error;
                    if (!engine_->terminate(cleanup_error) && !cleanup_error.empty()) error += "; owned child cleanup: " + cleanup_error;
                }
                const auto reason = error.empty() ? string("local launch failed") : error;
                abandon_launch(reason); fail(reason); return result;
            }
            const auto launched_program = pending_->program;
            pending_.reset(); launched_ = true; configured_ = true;
            if (pending_launch_request_) result.push_back(response(*pending_launch_request_, true));
            pending_launch_request_.reset();
            // Read only the program this session actually launched and the
            // optional explicitly supplied symbol file. Embedded paths stay data.
            try {
                materials_ = load_debug_materials(root_, launched_program, pending_symbols_);
                loaded_sources_.emplace(*materials_,u8(root_),pending_source_files_,pending_source_maps_);
            }
            catch (const std::exception& material_error) {
                materials_.reset();
                result.push_back(event("output", {{"category", "console"}, {"output", "Explicit local debug material unavailable: " + string(material_error.what()) + "\n"}}));
            }
            pending_symbols_.reset();pending_source_files_.clear();pending_source_maps_.clear();
            result.push_back(response(request, true));
            append_poll(); return result;
        }
        if (!launched_) { fail("no active owned debuggee"); return result; }
        if (command == "setInstructionBreakpoints") {
            if (!engine_->supports_instruction_breakpoints() || engine_->state() != State::stopped) {
                fail("Instruction breakpoints require the stopped owned main image"); return result;
            }
            if (!arguments.contains("breakpoints") || !arguments["breakpoints"].is_array() ||
                arguments["breakpoints"].size() > 64) {
                fail("At most 64 instruction breakpoints can be installed in the owned main image"); return result;
            }
            const auto modules = engine_->modules();
            const auto image = std::find_if(modules.begin(), modules.end(),
                [](const Module& value) { return value.main_image && value.image_base.has_value(); });
            if (image == modules.end()) { fail("The owned main image has no active address mapping"); return result; }
            std::vector<std::uint64_t> offsets;
            Json records = Json::array();
            for (const auto& row : arguments["breakpoints"]) {
                if (!row.is_object() || !row.contains("instructionReference") ||
                    !row["instructionReference"].is_string()) {
                    fail("An instruction breakpoint requires an address reference"); return result;
                }
                if (row.contains("condition") || row.contains("hitCondition")) {
                    fail("Conditional instruction breakpoints are unavailable"); return result;
                }
                const auto& reference = row["instructionReference"].get_ref<const string&>();
                std::uint64_t address = 0;
                if (!reference.starts_with("0x") || reference.size() < 3) {
                    fail("Instruction references are hexadecimal addresses from the owned image"); return result;
                }
                const auto parsed = std::from_chars(reference.data() + 2, reference.data() + reference.size(), address, 16);
                if (parsed.ec != std::errc{} || parsed.ptr != reference.data() + reference.size()) {
                    fail("Instruction reference is not an address"); return result;
                }
                std::int64_t offset = 0;
                if (row.contains("offset") && !integer(row["offset"], offset)) {
                    fail("Instruction breakpoint offset must be an integer"); return result;
                }
                if (offset < 0) {
                    const auto magnitude = static_cast<std::uint64_t>(-(offset + 1)) + 1;
                    if (magnitude > address) { fail("Instruction breakpoint offset underflows"); return result; }
                    address -= magnitude;
                } else {
                    if (static_cast<std::uint64_t>(offset) > (std::numeric_limits<std::uint64_t>::max)() - address) {
                        fail("Instruction breakpoint offset overflows"); return result;
                    }
                    address += static_cast<std::uint64_t>(offset);
                }
                if (address < *image->image_base) {
                    fail("Instruction breakpoint is outside the owned main image"); return result;
                }
                offsets.push_back(address - *image->image_base);
                records.push_back({{"verified", true}, {"id", next_breakpoint_id_++},
                                   {"instructionReference", address_text(address)}});
            }
            string error;
            auto combined = source_breakpoint_offsets_;
            for (const auto address : offsets) if (std::find(combined.begin(), combined.end(), address) == combined.end())
                combined.push_back(address);
            if (!engine_->set_main_image_breakpoints(combined, error)) { fail(error); return result; }
            instruction_breakpoint_offsets_ = std::move(offsets);
            result.push_back(response(request, true, {{"breakpoints", std::move(records)}})); return result;
        }
        if (command == "scopes" || command == "evaluate") {
            if (engine_->state() != State::stopped || !engine_->process_id()) {
                fail(command + " requires a stopped owned program"); return result;
            }
            if (!value_provider_ && !engine_->supports_stack_scalars()) { fail("native locals are unavailable; no owned-frame value provider is installed"); return result; }
            std::int64_t id = 0;
            if (!arguments.contains("frameId") || !integer(arguments.at("frameId"), id) || id <= 0) { fail(command + " requires an actual frameId from stackTrace"); return result; }
            const auto found = value_frames_.find(id);
            if (found == value_frames_.end() || found->second.stop_epoch != stop_epoch_ || found->second.process != engine_->process_id()) {
                fail("unknown or stale owned stack frame"); return result;
            }
            const auto threads = engine_->threads();
            if (std::none_of(threads.begin(), threads.end(), [&](const Thread& value) { return value.id == found->second.thread; })) {
                fail("the owned stack thread is no longer available"); return result;
            }
            if (const auto unavailable = unavailable_values_.find(id); unavailable != unavailable_values_.end()) { fail(unavailable->second); return result; }
            if (!value_scope_refs_.contains(id)) {
                OwnedValueSnapshot values;
                try {
                    values = value_provider_ ? value_provider_(found->second)
                        : native_frame_locals(*engine_, materials_ ? &*materials_ : nullptr, found->second);
                }
                catch (const std::exception&) { values.reason = "owned value provider failed; no locals snapshot was published"; }
                if (!values.available) {
                    const auto reason = values.reason.empty() ? string("the provider has no values for this owned stop/frame") : values.reason;
                    unavailable_values_[id] = reason; fail(reason); return result;
                }
                value_scope_refs_[id] = value_views_.add_frame(id, std::move(values.locals));
            }
            if (command == "evaluate") {
                if (!arguments.contains("expression") || !arguments["expression"].is_string()) {
                    fail("evaluate requires a local variable name"); return result;
                }
                const auto name = trim(arguments["expression"].get_ref<const string&>());
                if (name.empty() || name.size() > 1024) {
                    fail("evaluate requires a local variable name"); return result;
                }
                const auto variable = value_views_.lookup_local(value_scope_refs_.at(id), name);
                if (!variable) {
                    fail("evaluate requires a unique local variable from the selected frame"); return result;
                }
                Json body{{"result", variable->at("value")},
                          {"variablesReference", variable->at("variablesReference")}};
                for (const auto* field : {"namedVariables", "indexedVariables", "presentationHint", "cxdbg"})
                    if (variable->contains(field)) body[field] = variable->at(field);
                if (client_variable_types_ && variable->contains("type"))
                    body["type"] = variable->at("type");
                result.push_back(response(request, true, std::move(body))); return result;
            }
            result.push_back(response(request, true, {{"scopes", Json::array({{{"name", "Locals"}, {"presentationHint", "locals"},
                {"variablesReference", value_scope_refs_.at(id)}, {"expensive", false}}})},
                {"cxdbg", {{"stopEpoch", stop_epoch_}, {"provider", value_provider_ ? "owned-frame-snapshot" : "owned-linux-dwarf-stack"}}}})); return result;
        }
        if (command == "variables") {
            if ((!value_provider_ && !engine_->supports_stack_scalars()) || engine_->state() != State::stopped || !engine_->process_id()) { fail("variables requires an owned stopped value snapshot"); return result; }
            std::int64_t reference = 0, start = 0, count = 0;
            if (!arguments.contains("variablesReference") || !integer(arguments.at("variablesReference"), reference) || reference <= 0 ||
                (arguments.contains("start") && (!integer(arguments.at("start"), start) || start < 0)) ||
                (arguments.contains("count") && (!integer(arguments.at("count"), count) || count < 0))) { fail("invalid variables page or reference"); return result; }
            try { result.push_back(response(request, true, value_views_.variables(reference, arguments.value("filter", string{}), start, count))); }
            catch (const editor::DapValueReferenceError&) { fail("unknown or stale owned value reference"); }
            catch (const std::invalid_argument&) { fail("invalid variables filter or page"); }
            return result;
        }
        if (command == "modules") {
            if (!engine_->supports_modules()) { fail("module enumeration is unavailable on this owned backend"); return result; }
            const auto modules = engine_->modules();
            std::int64_t start = 0, count = static_cast<std::int64_t>(modules.size());
            if (arguments.contains("startModule") && (!integer(arguments.at("startModule"), start) || start < 0)) { fail("startModule must be a nonnegative integer"); return result; }
            if (arguments.contains("moduleCount") && (!integer(arguments.at("moduleCount"), count) || count < 0 || count > 4096)) { fail("moduleCount must be a bounded nonnegative integer"); return result; }
            if (count == 0) count = static_cast<std::int64_t>(modules.size());
            Json selected = Json::array();
            for (std::size_t index = static_cast<std::size_t>(std::min<std::uint64_t>(static_cast<std::uint64_t>(start), modules.size()));
                 index < modules.size() && selected.size() < static_cast<std::size_t>(count); ++index)
                selected.push_back(native_module(modules[index], materials_ ? &*materials_ : nullptr));
            result.push_back(response(request, true, {{"modules", selected}, {"totalModules", modules.size()}})); return result;
        }
        if (command == "exceptionInfo") {
            if (!engine_->supports_exception_info()) { fail("native exception information is unavailable on this backend"); return result; }
            const auto thread = requested_thread(arguments);
            const auto threads = engine_->threads();
            if (!thread || engine_->state() != State::stopped || std::none_of(threads.begin(), threads.end(), [&](const Thread& value) { return value.id == *thread; })) {
                fail("exceptionInfo requires this owned session's stopped thread"); return result;
            }
            const auto stopped = engine_->exception_info(*thread);
            if (!stopped || stopped->thread != *thread || stopped->id.empty() || (stopped->break_mode != "always" && stopped->break_mode != "unhandled")) {
                fail("no native exception is recorded for this stop"); return result;
            }
            Json body{{"exceptionId", stopped->id}, {"description", stopped->description}, {"breakMode", stopped->break_mode},
                {"cxdbg", {{"kind", stopped->kind}, {"stopEpoch", stop_epoch_}}}};
            if (stopped->code) body["cxdbg"]["code"] = *stopped->code;
            if (stopped->first_chance) body["cxdbg"]["firstChance"] = *stopped->first_chance;
            result.push_back(response(request, true, std::move(body))); return result;
        }
        if (command == "stackTrace") {
            const auto thread=requested_thread(arguments);
            const auto threads=engine_->threads();
            if(!thread || std::none_of(threads.begin(),threads.end(),[&](const Thread& value){return value.id==*thread;})) {
                fail("threadId must identify this owned session's stopped thread"); return result;
            }
            if(engine_->state()!=State::stopped) { fail("stackTrace requires a stopped owned program"); return result; }
            if(!engine_->supports_stack()) { fail("native stack frames are unavailable on this backend/architecture"); return result; }
            std::int64_t start=0,levels=0;
            if((arguments.contains("startFrame") && !integer(arguments["startFrame"],start)) ||
                (arguments.contains("levels") && !integer(arguments["levels"],levels)) || start<0 || start>256 || levels<0 || levels>256 ||
                (levels && start+levels>256)) { fail("stackTrace page must fit the bounded 256-frame capture"); return result; }
            const auto limit=static_cast<std::size_t>(levels ? start+levels : 256);
            const auto trace=engine_->stack_trace(*thread,limit);
            if(!trace.available || trace.frames.empty()) { fail(trace.reason.empty() ? "owned register frame is unavailable" : trace.reason); return result; }
            Json frames=Json::array();
            for(auto index=static_cast<std::size_t>(start); index<trace.frames.size() && index<limit; ++index) {
                const auto key=std::make_pair(*thread,index);
                auto found=frame_ids_.find(key);
                if(found==frame_ids_.end()) {
                    if (next_frame_id_ > (std::numeric_limits<std::int32_t>::max)()) { fail("owned frame identity space exhausted"); return result; }
                    found=frame_ids_.emplace(key,next_frame_id_++).first;
                }
                value_frames_[found->second] = {engine_->process_id(), *thread, stop_epoch_, found->second, trace.frames[index]};
                auto frame=native_stack_frame(trace.frames[index],materials_ ? &*materials_ : nullptr,found->second,stop_epoch_);
                if(loaded_sources_ && frame.contains("source") && frame["source"].contains("adapterData") &&
                   frame["source"]["adapterData"].contains("recordedPath")) {
                    const auto original=frame["source"]["adapterData"];
                    if(const auto mapped=loaded_sources_->source_for_path(original["recordedPath"].get<string>())) {
                        frame["source"]=*mapped;
                        for(auto field=original.begin();field!=original.end();++field)
                            if(!frame["source"]["adapterData"].contains(field.key())) frame["source"]["adapterData"][field.key()]=field.value();
                    }
                }
                frames.push_back(std::move(frame));
            }
            Json body={{"stackFrames",frames},{"cxdbg",{{"partial",trace.partial},{"reason",trace.reason},{"method",trace.method},
                {"framesCaptured",trace.frames.size()},{"stopEpoch",stop_epoch_},{"variablesAvailable", value_provider_ || (engine_->supports_stack_scalars() && materials_ && materials_->dwarf_dies)}}}};
            if(!trace.partial) body["totalFrames"]=trace.frames.size();
            result.push_back(response(request,true,std::move(body))); return result;
        }
        if(command=="breakpointLocations"){
            if(!materials_||!loaded_sources_||!arguments.contains("source")||!arguments["source"].is_object()){
                fail("breakpointLocations requires an owned material source identity");return result;
            }
            const auto identity=loaded_sources_->resolve_request(arguments["source"]);
            if(!identity){fail(identity.error);return result;}
            std::int64_t start=0,end=0,first_column=0,last_column=0;
            if(!arguments.contains("line")||!integer(arguments["line"],start)){fail("line is required");return result;}
            end=start;if(arguments.contains("endLine")&&!integer(arguments["endLine"],end)){fail("endLine must be an integer");return result;}
            if(!lines_start_at_one_){++start;++end;}
            if(start<=0||end<start||end>UINT32_MAX){fail("invalid breakpoint line range");return result;}
            const bool has_first=arguments.contains("column"),has_last=arguments.contains("endColumn");
            if((has_first&&!integer(arguments["column"],first_column))||(has_last&&!integer(arguments["endColumn"],last_column))){
                fail("invalid breakpoint columns");return result;
            }
            if(!columns_start_at_one_){if(has_first)++first_column;if(has_last)++last_column;}
            if((has_first&&first_column<=0)||(has_last&&last_column<=0)){fail("invalid breakpoint columns");return result;}
            const std::set<string> paths(identity.recorded_paths.begin(),identity.recorded_paths.end());
            std::set<std::pair<std::uint32_t,std::uint32_t>> found;
            for(const auto& line:materials_->lines){
                const bool same=paths.contains(line.source);
                if(!same||line.line<start||line.line>end)continue;
                if(line.column&&((line.line==start&&has_first&&*line.column<first_column)||
                                 (line.line==end&&has_last&&*line.column>last_column)))continue;
                found.emplace(line.line,line.column.value_or(0));
            }
            Json rows=Json::array();
            for(const auto& [line,column]:found){
                Json row{{"line",lines_start_at_one_?line:line-1}};
                if(column)row["column"]=columns_start_at_one_?column:column-1;
                rows.push_back(std::move(row));
            }
            result.push_back(response(request,true,{{"breakpoints",rows}}));return result;
        }
        if(command=="loadedSources"){
            if(!materials_){fail("local debug materials unavailable");return result;}
            Json body=loaded_sources_?loaded_sources_->loaded_sources_body():Json{{"sources",debug_material_sources(*materials_)}};
            body["cxdbg"]={{"status",materials_->status},{"addressKind",materials_->address_kind},{"issues",materials_->issues},
                {"sourceContent",loaded_sources_&&loaded_sources_->has_content()},{"embeddedPathsOpened",false}};
            result.push_back(response(request,true,body));return result;
        }
        if(command=="source"){
            std::int64_t reference=0;
            if(!loaded_sources_||!arguments.contains("sourceReference")||
               !integer(arguments["sourceReference"],reference)||reference<=0){fail("source requires a registered sourceReference");return result;}
            Json source=arguments.value("source",Json::object());
            if(!source.is_object()){fail("source descriptor must be an object");return result;}
            if(source.contains("sourceReference") && source["sourceReference"]!=reference){
                fail("source descriptor and sourceReference identify different references");return result;
            }
            source["sourceReference"]=reference;
            const auto identity=loaded_sources_->resolve_request(source);
            if(!identity){fail(identity.error);return result;}
            auto body=loaded_sources_->source_body(reference);
            if(!body){fail("sourceReference is unavailable");return result;}
            result.push_back(response(request,true,*body));return result;
        }
        if (command == "cxdbg/symbols") {
            if (!materials_) { fail("local debug materials are unavailable for the owned program"); return result; }
            auto body=debug_materials_json(*materials_);
            if((arguments.contains("dwarfDies")&&!arguments["dwarfDies"].is_boolean()) ||
               (arguments.contains("prefix")&&!arguments.contains("name"))){
                fail("dwarfDies must be boolean and prefix requires a symbol name");return result;
            }
            const auto count=unsigned(arguments.contains("name"))+unsigned(arguments.contains("typeIndex"))+
                unsigned(arguments.contains("dieOffset"))+unsigned(arguments.value("dwarfDies",false));
            if(count>1){fail("choose one symbol-name, typeIndex or DIE query");return result;}
            std::int64_t limit=256;
            if(arguments.contains("limit") && (!integer(arguments["limit"],limit)||limit<1||limit>4096)){
                fail("symbol query limit must be from 1 to 4096");return result;
            }
            const auto number=[&](const char* field)->std::optional<std::uint64_t>{
                const auto& value=arguments[field];
                if(value.is_string())return debug_material_offset(value.get_ref<const string&>());
                if(value.is_number_unsigned())return value.get<std::uint64_t>();
                if(value.is_number_integer()&&value.get<std::int64_t>()>=0)return static_cast<std::uint64_t>(value.get<std::int64_t>());
                return {};
            };
            if(arguments.contains("name")){
                if(!arguments["name"].is_string() || arguments["name"].get_ref<const string&>().find('\0')!=string::npos ||
                   (arguments.contains("prefix")&&!arguments["prefix"].is_boolean())){
                    fail("name and optional prefix must be a textual symbol query");return result;
                }
                body["query"]=debug_material_symbol_lookup(*materials_,arguments["name"].get_ref<const string&>(),
                    arguments.value("prefix",false),static_cast<std::size_t>(limit));
            }else if(arguments.contains("typeIndex")){
                const auto index=number("typeIndex");
                if(!index||*index>UINT32_MAX){fail("typeIndex must be an unsigned 32-bit index");return result;}
                body["query"]=debug_material_type_lookup(*materials_,static_cast<std::uint32_t>(*index));
            }else if(arguments.contains("dieOffset")){
                const auto offset=number("dieOffset");
                if(!offset){fail("dieOffset must be an unsigned .debug_info offset");return result;}
                body["query"]=debug_material_die_lookup(*materials_,*offset,static_cast<std::size_t>(limit));
            }else if(arguments.value("dwarfDies",false))
                body["query"]=debug_material_die_lookup(*materials_,{},static_cast<std::size_t>(limit));
            result.push_back(response(request, true,std::move(body))); return result;
        }
        if (command == "cxdbg/lineToOffsets") {
            std::int64_t line = 0, column = 0;
            if (!materials_ || !arguments.contains("source") || !arguments["source"].is_string() ||
                arguments["source"].get_ref<const string&>().empty() || arguments["source"].get_ref<const string&>().find('\0') != string::npos ||
                !arguments.contains("line") || !integer(arguments["line"], line) || line <= 0 || line > UINT32_MAX) {
                fail("source and a positive recorded line are required for the owned program"); return result;
            }
            if (arguments.contains("column") && (!integer(arguments["column"], column) || column <= 0 || column > UINT32_MAX)) {
                fail("column must be a positive recorded column"); return result;
            }
            result.push_back(response(request, true, debug_material_line_lookup(*materials_, arguments["source"].get<string>(),
                static_cast<std::uint32_t>(line), column ? std::optional<std::uint32_t>(static_cast<std::uint32_t>(column)) : std::nullopt))); return result;
        }
        if (command == "cxdbg/offsetToSource") {
            std::optional<std::uint64_t> offset;
            if (arguments.contains("offset")) {
                const auto& value = arguments["offset"];
                if (value.is_string()) offset = debug_material_offset(value.get_ref<const string&>());
                else if (value.is_number_unsigned()) offset = value.get<std::uint64_t>();
                else if (value.is_number_integer() && value.get<std::int64_t>() >= 0) offset = static_cast<std::uint64_t>(value.get<std::int64_t>());
            }
            if (!materials_ || !offset) { fail("offset must be an unsigned address in the reported offline address space"); return result; }
            auto body=debug_material_offset_lookup(*materials_,*offset);
            body["symbolLookup"]=debug_material_symbol_offset_lookup(*materials_,*offset);
            result.push_back(response(request,true,std::move(body)));return result;
        }
        if (command == "threads") {
            Json threads = Json::array();
            for (const auto& thread : engine_->threads()) threads.push_back({{"id", thread.id}, {"name", thread.name}});
            result.push_back(response(request, true, {{"threads", threads}})); return result;
        }
        string error;
        if (command == "terminate" || command == "disconnect") {
            if (command == "disconnect" && arguments.contains("terminateDebuggee") && arguments["terminateDebuggee"] == false) {
                fail("detach without termination is unavailable for this owned-launch session"); return result;
            }
            if (!engine_->terminate(error)) { fail(error.empty() ? "owned program termination failed" : error); return result; }
            invalidate_frames();
            result.push_back(response(request, true)); append_poll(); return result;
        }
        if (command == "pause") {
            if (!engine_->pause(error)) { fail(error.empty() ? "pause failed" : error); return result; }
            result.push_back(response(request, true)); append_poll(); return result;
        }
        if (command == "continue" || command == "stepIn") {
            const auto requested = requested_thread(arguments);
            const auto threads = engine_->threads();
            if (!requested || std::none_of(threads.begin(), threads.end(), [&](const Thread& thread) { return thread.id == *requested; })) {
                fail("threadId must identify a thread reported by this owned session"); return result;
            }
            if (arguments.contains("singleThread") && arguments["singleThread"] != false) {
                fail("single-thread execution requests are unavailable"); return result;
            }
            if (command == "stepIn") {
                if (!engine_->supports_step() || arguments.value("granularity", string("statement")) != "instruction") {
                    fail("only instruction-granularity stepIn is available on a supporting backend"); return result;
                }
                if (!engine_->step(*requested, error)) { fail(error.empty() ? "instruction step failed" : error); return result; }
                invalidate_frames();
                result.push_back(response(request, true));
            } else {
                if (!engine_->resume(*requested, error)) { fail(error.empty() ? "continue failed" : error); return result; }
                invalidate_frames();
                result.push_back(response(request, true, {{"allThreadsContinued", engine_->all_threads_controlled()}}));
            }
            result.push_back(event("continued", {{"threadId", *requested}, {"allThreadsContinued", engine_->all_threads_controlled()}}));
            return result;
        }
        fail("unsupported DAP command: " + command);
    } catch (const Json::exception&) { fail("invalid DAP argument type"); }
      catch (const std::exception&) { fail("local debug request failed"); }
    return result;
}
std::vector<Json> DapSession::poll(std::chrono::milliseconds wait) {
    if (!engine_ || !launched_ || finished_) return {};
    string error;
    auto result = translate(engine_->poll(wait, error));
    if (!error.empty()) result.push_back(event("output", {{"category", "stderr"}, {"output", error + "\n"}}));
    return result;
}
}

