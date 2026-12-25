// SPDX-License-Identifier: Apache-2.0
#include "unit.hpp"
#include "detail/seed_order.hpp"
#include "capture_streams.hpp"
#include "event_listener.hpp"
#include <algorithm>
#include <chrono>
#include <limits>
#include <stdexcept>
#include <tuple>

namespace cx::test {
namespace {
thread_local Context* bound_context = nullptr;
class Binding {
    Context* previous_;
public:
    explicit Binding(Context& context) : previous_(bound_context) { bound_context = &context; }
    ~Binding() { bound_context = previous_; }
};
bool info_less(const TestInfo& left, const TestInfo& right) {
    return std::tie(left.suite, left.name, left.id, left.source.file, left.source.line,
                    left.source.column, left.source.function, left.tags) <
           std::tie(right.suite, right.name, right.id, right.source.file, right.source.line,
                    right.source.column, right.source.function, right.tags);
}
bool failure_event(const Event& event) {
    return event.kind == EventKind::exception || (event.kind == EventKind::assertion && !event.passed);
}
std::uint64_t elapsed_since(std::chrono::steady_clock::time_point started) {
    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count();
    return elapsed > 0 ? static_cast<std::uint64_t>(elapsed) : 0;
}
class FunctionFixture final : public Fixture {
    TestFunction function_;
public:
    explicit FunctionFixture(TestFunction function) : function_(std::move(function)) {}
    void body(Context& context) override { function_(context); }
};
std::string escape_id(std::string_view text) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char byte : text) {
        if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
            (byte >= '0' && byte <= '9') || byte == '-' || byte == '_' || byte == '.') result.push_back(static_cast<char>(byte));
        else { result.push_back('%'); result.push_back(digits[byte >> 4]); result.push_back(digits[byte & 15]); }
    }
    return result;
}
}

std::string stable_id(std::string_view suite, std::string_view name) { return escape_id(suite) + '/' + escape_id(name); }
Context* active_context() noexcept { return bound_context; }
Context& current_context() {
    if (!bound_context) throw std::logic_error("cx-test assertions require an active test context");
    return *bound_context;
}
bool Context::failed() const noexcept {
    return std::any_of(result_->events.begin(), result_->events.end(), failure_event);
}
bool Context::skipped() const noexcept {
    return std::any_of(result_->events.begin(), result_->events.end(), [](const Event& event) { return event.kind == EventKind::skip; });
}
bool Context::assertion(bool condition, std::string_view expression, bool fatal,
                         SourceLocation source, std::string_view message) {
    result_->events.push_back({EventKind::assertion, phase_, std::move(source), std::string(expression),
                               std::string(message), condition, fatal});
    if (!condition && fatal) throw detail::AbortTest{};
    return condition;
}
bool Context::check(bool condition, std::string_view expression, SourceLocation source, std::string_view message) {
    return assertion(condition, expression, false, std::move(source), message);
}
void Context::require(bool condition, std::string_view expression, SourceLocation source, std::string_view message) {
    (void)assertion(condition, expression, true, std::move(source), message);
}
void Context::fail(std::string_view message, SourceLocation source, bool fatal) {
    (void)assertion(false, {}, fatal, std::move(source), message);
}
[[noreturn]] void Context::skip(std::string_view reason, SourceLocation source) {
    result_->events.push_back({EventKind::skip, phase_, std::move(source), {}, std::string(reason), false, true});
    throw detail::SkipTest{};
}
void Context::exception(std::string_view message) {
    // A C++ exception does not provide a source coordinate. Its phase is known;
    // the registration source remains separately available in TestResult.info.
    result_->events.push_back({EventKind::exception, phase_, {}, {}, std::string(message), false, true});
}
bool check(bool condition, std::string_view expression, SourceLocation source, std::string_view message) {
    return current_context().check(condition, expression, std::move(source), message);
}
void require(bool condition, std::string_view expression, SourceLocation source, std::string_view message) {
    current_context().require(condition, expression, std::move(source), message);
}
[[noreturn]] void skip(std::string_view reason, SourceLocation source) { current_context().skip(reason, std::move(source)); }

void Registry::rebuild_issues() {
    issues_ = invalid_;
    const auto ordered = list();
    for (std::size_t first = 0; first < ordered.size();) {
        std::size_t end = first + 1;
        while (end < ordered.size() && ordered[end].id == ordered[first].id) ++end;
        for (std::size_t index = first + 1; index < end; ++index)
            issues_.push_back({ordered[index], "duplicate test id: " + ordered[first].id, ordered[first].source});
        first = end;
    }
    std::sort(issues_.begin(), issues_.end(), [](const RegistrationIssue& left, const RegistrationIssue& right) {
        if (info_less(left.info, right.info)) return true;
        if (info_less(right.info, left.info)) return false;
        return std::tie(left.message, left.previous_source.file, left.previous_source.line, left.previous_source.column) <
               std::tie(right.message, right.previous_source.file, right.previous_source.line, right.previous_source.column);
    });
}
bool Registry::add(TestCase test) {
    const auto canonical = stable_id(test.info.suite, test.info.name);
    std::string error;
    if (test.info.suite.empty() || test.info.name.empty() || test.info.suite.find('\0') != std::string::npos || test.info.name.find('\0') != std::string::npos)
        error = "test suite and name must be nonempty strings without embedded NUL";
    else if (!test.info.id.empty() && test.info.id != canonical) error = "test id must equal stable_id(suite, name)";
    else if (!test.factory) error = "a test body or fixture factory must be supplied";
    else for (const auto& tag : test.info.tags)
        if (tag.empty() || tag.find('\0') != std::string::npos) { error = "test tags must be nonempty strings without embedded NUL"; break; }
    test.info.id = canonical;
    if (!error.empty()) {
        invalid_.push_back({std::move(test.info), std::move(error), {}});
        rebuild_issues(); return false;
    }
    const bool unique = std::none_of(tests_.begin(), tests_.end(), [&](const TestCase& existing) { return existing.info.id == test.info.id; });
    tests_.push_back(std::move(test));
    rebuild_issues();
    return unique;
}
bool Registry::add_function(std::string_view suite, std::string_view name, TestFunction body,
                            SourceLocation source, std::vector<std::string> tags) {
    TestInfo info{std::string(suite), std::string(name), {}, std::move(source), std::move(tags)};
    if (!body) return add({std::move(info), {}});
    return add({std::move(info), [body = std::move(body)]() -> std::unique_ptr<Fixture> { return std::make_unique<FunctionFixture>(body); }});
}
std::vector<TestInfo> Registry::list() const {
    std::vector<TestInfo> result;
    for (const auto& test : tests_) result.push_back(test.info);
    std::sort(result.begin(), result.end(), info_less);
    return result;
}
Registry& registry() { static Registry value; return value; }
Registrar::Registrar(std::string_view suite, std::string_view name, TestFunction body, SourceLocation source,
                     std::vector<std::string> tags)
    : registered_(registry().add_function(suite, name, std::move(body), std::move(source), std::move(tags))) {}
Registrar::Registrar(std::string_view suite, std::string_view name, FixtureFactory factory, SourceLocation source,
                     std::vector<std::string> tags)
    : registered_(registry().add({{std::string(suite), std::string(name), {}, std::move(source), std::move(tags)}, std::move(factory)})) {}

RunResult Runner::run(const Registry& source, const RunOptions& options) const {
    const auto started = std::chrono::steady_clock::now();
    RunResult result; result.repeat = options.repeat; result.seed = options.seed;
    auto finish = [&]() -> RunResult {
        if (result.cancelled && result.error.empty()) result.error = "test run cancelled";
        result.elapsed_ns = elapsed_since(started);
        return std::move(result);
    };
    try {
        result.registration_issues = source.issues();
        if (!result.registration_issues.empty()) return finish();
        if (!options.repeat) { result.error = "repeat must be at least one"; return finish(); }
        if (options.stop.stop_requested()) { result.cancelled = true; return finish(); }
        // Snapshot before selection or execution. Registration performed by a
        // test body participates only in a later explicit run.
        auto definitions = source.tests();
        std::sort(definitions.begin(), definitions.end(), [](const TestCase& left, const TestCase& right) { return info_less(left.info, right.info); });
        std::vector<TestCase> selected;
        for (const auto& definition : definitions) {
            if (options.stop.stop_requested()) { result.cancelled = true; return finish(); }
            if (!options.filter || options.filter(definition.info)) selected.push_back(definition);
            result.selected = selected.size();
            if (options.stop.stop_requested()) { result.cancelled = true; return finish(); }
        }
        result.selected = selected.size();
        if (options.stop.stop_requested()) { result.cancelled = true; return finish(); }
        if (selected.empty()) return finish();
        if (selected.size() > (std::numeric_limits<std::size_t>::max)() / options.repeat) {
            result.error = "selected test repetitions exceed the result count range"; return finish();
        }
        if (selected.size() * options.repeat > options.max_invocations) {
            result.error = "selected test invocations exceed the configured limit"; return finish();
        }
        detail::seed_order(selected, options.seed);
        for (std::size_t repetition = 0; repetition < options.repeat; ++repetition)
            for (const auto& definition : selected) {
                if (options.stop.stop_requested()) { result.cancelled = true; return finish(); }
                TestResult test; test.info = definition.info; test.repetition = repetition;
                if(options.listener)options.listener->on_start(test.info,repetition);
                const auto test_started = std::chrono::steady_clock::now();
                std::unique_ptr<StreamCapture> capture;
                if(options.capture_output)
                    capture=std::make_unique<StreamCapture>(options.max_stdout_bytes,options.max_stderr_bytes);
                {
                    Context context(test,options.stop); Binding binding(context);
                    auto phase = [&](Phase value, auto&& body) -> bool {
                        context.phase_ = value;
                        try { std::invoke(std::forward<decltype(body)>(body)); return true; }
                        catch (const detail::AbortTest&) {
                            if (!context.failed()) context.exception("test phase aborted without a recorded fatal assertion");
                        } catch (const detail::SkipTest&) {
                            if (!context.skipped()) context.exception("skip control has no recorded skip reason");
                        } catch (const std::exception& error) { context.exception(std::string("uncaught exception: ") + error.what()); }
                        catch (...) { context.exception("uncaught non-standard exception"); }
                        return false;
                    };
                    std::unique_ptr<Fixture> fixture;
                    const bool constructed = phase(Phase::construction, [&] {
                        fixture = definition.factory();
                        if (!fixture) context.exception("fixture factory returned null");
                    });
                    if (constructed && fixture && (options.stop.stop_requested() || context.failed() || context.skipped())) {
                        // A complete fixture is owned, but setup has not started.
                        // Destroy it normally without invoking its setup/teardown hooks.
                        if (!context.failed() && !context.skipped())
                            test.events.push_back({EventKind::skip, Phase::construction, {}, {},
                                "test cancelled after construction", false, true});
                    } else if (constructed && fixture) {
                        test.setup_started = true;
                        test.setup_completed = phase(Phase::setup, [&] { fixture->set_up(context); });
                        if (test.setup_completed && !context.failed() && !context.skipped()) {
                            if (options.stop.stop_requested()) {
                                // Setup actually ran, but a cooperative cancellation
                                // now prevents entry into the body; cleanup must still run.
                                test.events.push_back({EventKind::skip, Phase::setup, {}, {},
                                    "test cancelled after setup", false, true});
                            } else {
                                test.body_started = true;
                                test.body_completed = phase(Phase::body, [&] { fixture->body(context); });
                            }
                        }
                        test.teardown_started = true;
                        test.teardown_completed = phase(Phase::teardown, [&] { fixture->tear_down(context); });
                    }
                    fixture.reset();
                    test.status = context.failed() ? Status::failed : context.skipped() ? Status::skipped : Status::passed;
                }
                if(capture) {
                    auto bytes=capture->finish();
                    test.output=TestOutput{std::move(bytes.stdout_bytes),std::move(bytes.stderr_bytes),
                                           bytes.stdout_truncated,bytes.stderr_truncated};
                }
                test.elapsed_ns = elapsed_since(test_started);
                if (test.status == Status::failed) ++result.failed;
                else if (test.status == Status::skipped) ++result.skipped;
                else ++result.passed;
                const bool stop = options.fail_fast && test.status == Status::failed;
                result.tests.push_back(std::move(test));
                if(options.listener){
                    const auto& completed=result.tests.back();
                    for(const auto& event:completed.events)if(failure_event(event))
                        options.listener->on_failure(completed.info,completed.repetition,event);
                    options.listener->on_end(completed);
                }
                if (options.stop.stop_requested()) { result.cancelled = true; return finish(); }
                if (stop) return finish();
            }
    } catch (const std::exception& error) { result.error = std::string("cx-test runner could not complete: ") + error.what(); }
    catch (...) { result.error = "cx-test runner could not complete: non-standard exception"; }
    return finish();
}
RunResult run(const Registry& registry, const RunOptions& options) { return Runner{}.run(registry, options); }
RunResult run(const RunOptions& options) { return Runner{}.run(registry(), options); }
} // namespace cx::test
