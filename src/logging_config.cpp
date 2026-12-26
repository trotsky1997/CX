// SPDX-License-Identifier: Apache-2.0
#include "logging_config.hpp"
#include <iostream>
#include "manifest.hpp"
#include <algorithm>
#include <array>
#include <limits>

namespace cx::logging_config {
namespace {
[[noreturn]] void invalid(const string &field, const string &reason) {
    fail("logging.config", "logging." + field + ": " + reason);
}

string text_value(const Json &value, const string &field) {
    if (!value.is_string()) invalid(field, "expected a string");
    auto result = value.get<string>();
    if (result.empty() || result.find('\0') != string::npos)
        invalid(field, "expected a nonempty string without NUL");
    return result;
}

logging::Level level_value(const Json& value,const string& field) {
    const auto name=text_value(value,field);
    const std::array<std::pair<const char*,logging::Level>,7> levels = {{
        {"trace",logging::Level::trace},{"debug",logging::Level::debug},
        {"info",logging::Level::info},{"warn",logging::Level::warn},
        {"error",logging::Level::error},{"fatal",logging::Level::fatal},
        {"off",logging::Level::off}}};
    for(const auto& entry:levels)
        if(name==entry.first) return entry.second;
    invalid(field,"expected trace, debug, info, warn, error, fatal or off");
}

logging::Level minimum_level(const Settings& settings) {
    auto level=settings.level;
    for(const auto& rule:settings.category_rules)
        level=std::min(level,rule.minimum);
    return level;
}

std::uint64_t unsigned_value(const Json &value, const string &field) {
    if (value.is_number_unsigned()) return value.get<std::uint64_t>();
    if (value.is_number_integer()) {
        auto n = value.get<std::int64_t>();
        if (n >= 0) return static_cast<std::uint64_t>(n);
    }
    invalid(field, "expected a nonnegative integer");
}

void check_settings(const Settings &s) {
    if (s.output == Settings::Output::file) {
        if (s.file.empty() || s.file.find('\0') != string::npos)
            invalid("file", "required for file output");
        auto p = path(s.file);
        if (p.has_root_path()) invalid("file", "must be relative to the project root");
        for (const auto &part : p)
            if (part == "..") invalid("file", "parent traversal is not allowed");
    } else if (!s.file.empty() || s.rotation.max_bytes || s.rotation.retained || s.rotation.max_age.count() != 0) {
        invalid("output", "file and rotation settings require file output");
    }
    if (s.rotation.max_age.count() < 0) invalid("rotate_seconds", "expected a nonnegative duration");
    const bool rotates = s.rotation.max_bytes != 0 || s.rotation.max_age.count() != 0;
    if (rotates != (s.rotation.retained != 0))
        invalid("rotation", "rotation requires at least one limit and positive retained");
}
} // namespace

Settings parse(const Json &j) {
    Settings s;
    if (j.is_null()) return s;
    if (!j.is_object()) invalid("section", "expected an object");
    const std::set<string> keys = {"level", "output", "file", "format", "category_regex",
                                     "max_bytes", "rotate_seconds", "retained", "categories", "async"};
    for (auto it = j.begin(); it != j.end(); ++it)
        if (!keys.count(it.key())) invalid(it.key(), "unknown setting");
    if (j.contains("level")) s.level=level_value(j.at("level"),"level");
    if (j.contains("output")) {
        auto name = text_value(j.at("output"), "output");
        if (name == "stderr") s.output = Settings::Output::stderr_stream;
        else if (name == "file") s.output = Settings::Output::file;
        else invalid("output", "expected stderr or file");
    }
    if (j.contains("format")) {
        auto name = text_value(j.at("format"), "format");
        if (name == "text") s.format = logging::Format::text;
        else if (name == "json-lines") s.format = logging::Format::json_lines;
        else invalid("format", "expected text or json-lines");
    }
    if (j.contains("file")) s.file = text_value(j.at("file"), "file");
    if (j.contains("category_regex") && !j.at("category_regex").is_null())
        s.category_regex = text_value(j.at("category_regex"), "category_regex");
    if(j.contains("async")) {
        const auto& configuration=j.at("async");
        if(!configuration.is_object()) invalid("async","expected an object");
        logging::AsyncOptions options;
        for(auto it=configuration.begin();it!=configuration.end();++it) {
            if(it.key()=="capacity") {
                const auto size=unsigned_value(it.value(),"async.capacity");
                if(!size || size>(std::numeric_limits<std::size_t>::max)())
                    invalid("async.capacity","expected a positive bounded capacity");
                options.capacity=static_cast<std::size_t>(size);
            } else if(it.key()=="overflow") {
                const auto mode=text_value(it.value(),"async.overflow");
                if(mode=="reject") options.overflow=logging::AsyncOverflow::reject;
                else if(mode=="drop-newest") options.overflow=logging::AsyncOverflow::drop_newest;
                else if(mode=="block") options.overflow=logging::AsyncOverflow::block;
                else invalid("async.overflow","expected reject, drop-newest or block");
            } else invalid("async."+it.key(),"unknown setting");
        }
        s.async=options;
    }
    if (j.contains("categories")) {
        const auto& rules=j.at("categories");
        if(!rules.is_array()) invalid("categories","expected an array");
        for(const auto& rule:rules) {
            if(!rule.is_object() || rule.size()!=2 || !rule.contains("pattern") || !rule.contains("level"))
                invalid("categories","each rule requires pattern and level");
            s.category_rules.push_back({text_value(rule.at("pattern"),"categories.pattern"),
                                        level_value(rule.at("level"),"categories.level")});
        }
    }
    if (j.contains("max_bytes"))
        s.rotation.max_bytes = unsigned_value(j.at("max_bytes"), "max_bytes");
    if (j.contains("rotate_seconds")) {
        auto n = unsigned_value(j.at("rotate_seconds"), "rotate_seconds");
        if (n > static_cast<std::uint64_t>(std::chrono::seconds::max().count()))
            invalid("rotate_seconds", "value too large");
        s.rotation.max_age = std::chrono::seconds(static_cast<std::chrono::seconds::rep>(n));
    }
    if (j.contains("retained")) {
        auto n = unsigned_value(j.at("retained"), "retained");
        if (n > std::numeric_limits<std::size_t>::max()) invalid("retained", "value too large");
        s.rotation.retained = static_cast<std::size_t>(n);
    }
    check_settings(s);
    return s;
}

std::shared_ptr<logging::Logger> make_logger(const Settings &s, const Path &project_directory,
                                             std::ostream &stderr_stream) {
    check_settings(s);
    const auto minimum=minimum_level(s);
    auto logger = std::make_shared<logging::Logger>(minimum);
    if (minimum == logging::Level::off) return logger;

    auto wrap=[&](std::shared_ptr<logging::Sink> sink,bool asynchronous) {
        if(asynchronous && s.async) sink=std::make_shared<logging::AsyncSink>(std::move(sink),*s.async);
        if(!s.category_rules.empty()) {
            auto rules=logging::CategoryLevelSink::create(sink,s.category_rules,s.level);
            if(!rules) invalid("categories","could not compile category level rules");
            sink=std::move(*rules);
        }
        if(s.category_regex) {
            auto pattern=::cx::TextView::check(*s.category_regex);
            if(!pattern) invalid("category_regex","expected valid UTF-8");
            auto filter=logging::FilteredSink::create(sink,minimum,*pattern);
            if(!filter) invalid("category_regex","invalid regular expression");
            sink=std::move(*filter);
        }
        return sink;
    };

    // Compile rules before opening an explicitly selected file.
    auto stream=std::make_shared<logging::StreamSink>(stderr_stream,s.format);
    auto sink=wrap(stream,false);
    if(s.output==Settings::Output::file) {
        auto resolved=local(project_directory,s.file,"logging.file");
        auto file=logging::FileSink::open(resolved,s.format,s.rotation);
        if(!file) fail("logging.file","logging.file: cannot open "+u8(resolved));
        sink=wrap(*file,true);
    } else if(s.async) {
        sink=wrap(stream,true);
    }
    if(!logger->add_sink(std::move(sink))) fail("logging.sink","logging: cannot attach sink");
    return logger;
}
namespace { thread_local logging::Logger* current_tool_logger=nullptr; }
ToolLogScope::ToolLogScope(logging::Logger* logger) noexcept
    : previous_(current_tool_logger) { current_tool_logger=logger; }
ToolLogScope::~ToolLogScope(){ current_tool_logger=previous_; }
void tool_event(logging::Level level,std::string_view category,std::string_view message,
                std::span<const logging::Field> fields) noexcept {
    if(!current_tool_logger)return;
    try { (void)current_tool_logger->log(level,category,message,fields); }
    catch(...) {}
}
void tool_process_finished(const Path& program,const internal::ProcessResult& result,
                           bool captured,std::chrono::microseconds elapsed) noexcept {
    if(!current_tool_logger)return;
    try {
        const std::array fields{
            logging::Field{"program",u8(program.filename())},
            logging::Field{"exitCode",static_cast<std::int64_t>(result.status)},
            logging::Field{"elapsedUs",static_cast<std::uint64_t>(elapsed.count())},
            logging::Field{"captured",captured},
            logging::Field{"stdoutBytes",static_cast<std::uint64_t>(result.out.size())},
            logging::Field{"stderrBytes",static_cast<std::uint64_t>(result.err.size())}
        };
        (void)current_tool_logger->log(result.status?logging::Level::warn:logging::Level::debug,
            "cx.process","process finished",fields);
    } catch(...) {}
}
int logged_operation(const Json& configuration,const Path& directory,const string& command,
                     const string& target,const std::function<int()>& action) {
    auto settings=parse(configuration);
    if(minimum_level(settings)==logging::Level::off) return action();
    auto logger=make_logger(settings,directory,std::cerr);
    ToolLogScope active(logger.get());
    const std::array base{logging::Field{"command",command},logging::Field{"target",target}};
    auto emit=[&](logging::Level level,std::string_view message,std::span<const logging::Field> fields) {
        auto result=logger->log(level,"cx.command",message,fields);
        if(!result || !result->failures.empty()) std::cerr<<"cx logging: failed to deliver command event\n";
    };
    emit(logging::Level::info,"command started",base);
    try {
        const auto status=action();
        const std::array fields{base[0],base[1],logging::Field{"exitCode",static_cast<std::int64_t>(status)}};
        emit(status?logging::Level::warn:logging::Level::info,"command finished",fields);
        if(!logger->flush().failures.empty()) std::cerr<<"cx logging: sink flush failed\n";
        return status;
    } catch(...) {
        emit(logging::Level::error,"command failed",base);
        (void)logger->flush();
        throw;
    }
}
int logged_tool(const Path& directory,const string& command,const string& target,
                const std::function<int()>& action) {
    const auto manifest=directory/"cx.toml";
    if (!fs::is_regular_file(manifest)) return action();
    auto raw=read_manifest(directory);
    if (!raw.contains("logging")) return action();
    auto configuration=check_manifest(raw,manifest,raw.contains("workspace"));
    return logged_operation(configuration.at("logging"),directory,command,target,action);
}
} // namespace cx::logging_config
