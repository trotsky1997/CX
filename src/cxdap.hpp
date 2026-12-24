#pragma once
#include "cx.hpp"
#include "cxdbg.hpp"
#include "cxdbg_materials.hpp"
#include "cxdap_loaded_sources.hpp"
#include "editor_dap_value_views.hpp"
#include <functional>
#include <map>

namespace cx::debug {

// A source-level provider may supply already-owned values for a real frame of
// this session's stopped child. This API does not expose process memory access.
struct OwnedValueFrame {
    std::uint64_t process = 0, thread = 0, stop_epoch = 0;
    std::int64_t frame_id = 0;
    StackFrame native;
};
struct OwnedValueSnapshot {
    bool available = false;
    editor::DapLocalValue::Fields locals;
    string reason;
};
using OwnedValueProvider = std::function<OwnedValueSnapshot(const OwnedValueFrame&)>;

class DapSession {
public:
    explicit DapSession(std::unique_ptr<Engine> engine, Path root, OwnedValueProvider values = {});
    std::vector<Json> handle(const Json& message);
    std::vector<Json> poll(std::chrono::milliseconds wait);
    bool finished() const noexcept { return finished_; }

private:
    std::unique_ptr<Engine> engine_;
    Path root_;
    std::int64_t next_seq_ = 1;
    bool initialized_ = false, configured_ = false, finished_ = false;
    bool launched_ = false, terminated_event_ = false;
    std::optional<LaunchOptions> pending_;
    std::optional<Json> pending_launch_request_;
    std::optional<Path> pending_symbols_;
    std::optional<DebugMaterials> materials_;
    std::optional<DapLoadedSources> loaded_sources_;
    std::vector<DapSourceFile> pending_source_files_;
    std::vector<DapSourceMap> pending_source_maps_;
    bool lines_start_at_one_=true,columns_start_at_one_=true;
    bool client_variable_types_ = false;
    std::uint64_t stop_epoch_ = 0;
    std::int64_t next_frame_id_ = 1;
    std::map<std::pair<std::uint64_t,std::size_t>,std::int64_t> frame_ids_;
    OwnedValueProvider value_provider_;
    editor::DapValueViews value_views_;
    std::map<std::int64_t, OwnedValueFrame> value_frames_;
    std::map<std::int64_t, std::int64_t> value_scope_refs_;
    std::map<std::int64_t, string> unavailable_values_;
    struct LogPart {
        string text;
        bool local_name;
    };
    using LogMessage = std::vector<LogPart>;
    struct SourceBreakpoint {
        std::int64_t id = 0;
        std::uint32_t line = 0;
        std::optional<std::uint32_t> column;
        std::uint32_t stop_on_hit = 0;
        LogMessage log;
    };
    struct ActiveSourceBreakpoint {
        std::int64_t id;
        std::uint32_t stop_on_hit;
        std::uint64_t hits = 0;
        LogMessage log;
    };
    struct SourceBreakpointGroup {
        Json source;
        std::vector<SourceBreakpoint> requested;
        Json responses = Json::array();
    };
    std::map<string, SourceBreakpointGroup> source_breakpoints_;
    struct FunctionBreakpoint {
        string name;
        std::int64_t id;
        std::uint32_t stop_on_hit;
    };
    std::vector<FunctionBreakpoint> function_breakpoints_;
    Json function_responses_ = Json::array();
    std::map<std::uint64_t, std::vector<ActiveSourceBreakpoint>> active_source_breakpoints_;
    std::vector<std::uint64_t> source_breakpoint_offsets_, instruction_breakpoint_offsets_;
    bool source_breakpoints_changed_ = false;
    bool resume_after_breakpoint_configuration_ = false;
    std::optional<std::uint64_t> unreported_resume_thread_;
    std::int64_t next_breakpoint_id_ = 1;
    Json deferred_source_breakpoints(const SourceBreakpointGroup& group) const;
    static bool parse_log_message(const string& message, LogMessage& parts);
    string render_log_message(const LogMessage& parts, const Event& stop);
    void rebind_source_breakpoints();
    void invalidate_frames(bool stopped = false);
    Json response(const Json& request, bool success, Json body = nullptr,
                  const string& message = {});
    Json event(const string& name, Json body = nullptr);
    std::vector<Json> translate(const std::vector<Event>& events);
};

int cxdap(const Options& options);
int cxdbg_cli(const Path& program, const Strings& arguments, const Path& cwd);
int cxdbg_cli(const LaunchOptions& options);

} // namespace cx::debug
