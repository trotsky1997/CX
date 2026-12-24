// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <limits>
#include <optional>
#include <stop_token>
#include <source_location>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::test {
struct SourceLocation {
    std::string file, function;
    std::uint32_t line = 0, column = 0; // Zero and empty strings mean unknown.
    static SourceLocation current(std::source_location value = std::source_location::current()) {
        return {value.file_name(), value.function_name(), static_cast<std::uint32_t>(value.line()),
                static_cast<std::uint32_t>(value.column())};
    }
};
enum class Phase { construction, setup, body, teardown };
enum class Status { passed, failed, skipped };
enum class EventKind { assertion, exception, skip };
struct Event {
    EventKind kind = EventKind::assertion;
    Phase phase = Phase::body;
    SourceLocation source;
    std::string expression, message;
    bool passed = false, fatal = false;
};
struct TestInfo {
    std::string suite, name, id;
    SourceLocation source;
    std::vector<std::string> tags;
};
struct TestOutput {
    std::string stdout_bytes, stderr_bytes;
    bool stdout_truncated = false, stderr_truncated = false;
};
struct TestResult {
    TestInfo info;
    std::size_t repetition = 0; // Zero-based iteration, independent of test id.
    Status status = Status::passed;
    std::vector<Event> events;
    bool setup_started = false, setup_completed = false;
    bool body_started = false, body_completed = false;
    bool teardown_started = false, teardown_completed = false;
    std::uint64_t elapsed_ns = 0; // Actual steady-clock duration, construction through destruction.
    std::optional<TestOutput> output;
};
struct RegistrationIssue {
    TestInfo info;
    std::string message;
    SourceLocation previous_source;
};
struct RunResult {
    std::vector<TestResult> tests;
    std::vector<RegistrationIssue> registration_issues;
    std::string error;
    std::size_t selected = 0, repeat = 1, passed = 0, failed = 0, skipped = 0;
    std::uint64_t elapsed_ns = 0; // Whole serial run, including selection and result collection.
    std::optional<std::uint64_t> seed;
    bool cancelled = false;
    bool ok() const noexcept { return !cancelled && error.empty() && registration_issues.empty() && failed == 0; }
    int exit_code() const noexcept { return cancelled || !error.empty() || !registration_issues.empty() ? 2 : failed ? 1 : 0; }
};

namespace detail { struct AbortTest {}; struct SkipTest {}; }
class Runner;
class Context {
    TestResult* result_;
    Phase phase_ = Phase::construction;
    std::stop_token stop_;
    explicit Context(TestResult& result, std::stop_token stop = {}) : result_(&result), stop_(stop) {}
    bool assertion(bool, std::string_view, bool, SourceLocation, std::string_view);
    void exception(std::string_view);
    friend class Runner;
public:
    const TestInfo& info() const noexcept { return result_->info; }
    Phase phase() const noexcept { return phase_; }
    std::stop_token stop_token() const noexcept { return stop_; }
    bool stop_requested() const noexcept { return stop_.stop_requested(); }
    bool failed() const noexcept;
    bool skipped() const noexcept;
    bool check(bool condition, std::string_view expression,
               SourceLocation source = SourceLocation::current(), std::string_view message = {});
    void require(bool condition, std::string_view expression,
                 SourceLocation source = SourceLocation::current(), std::string_view message = {});
    [[noreturn]] void skip(std::string_view reason, SourceLocation source = SourceLocation::current());
    void fail(std::string_view message, SourceLocation source = SourceLocation::current(), bool fatal = false);

    template<class Predicate>
    bool evaluate(Predicate&& predicate, std::string_view expression, bool fatal,
                  SourceLocation source = SourceLocation::current()) {
        bool condition;
        try {
            condition = static_cast<bool>(std::invoke(std::forward<Predicate>(predicate)));
        } catch (const detail::AbortTest&) { throw; }
        catch (const detail::SkipTest&) { throw; }
        catch (const std::exception& error) {
            return assertion(false, expression, fatal, std::move(source), std::string("expression threw: ") + error.what());
        } catch (...) {
            return assertion(false, expression, fatal, std::move(source), "expression threw a non-standard exception");
        }
        return assertion(condition, expression, fatal, std::move(source), {});
    }
};
Context* active_context() noexcept;
Context& current_context();
bool check(bool condition, std::string_view expression,
           SourceLocation source = SourceLocation::current(), std::string_view message = {});
void require(bool condition, std::string_view expression,
             SourceLocation source = SourceLocation::current(), std::string_view message = {});
[[noreturn]] void skip(std::string_view reason, SourceLocation source = SourceLocation::current());

class Fixture {
public:
    virtual ~Fixture() = default;
    virtual void set_up(Context&) {}
    virtual void body(Context&) = 0;
    virtual void tear_down(Context&) {}
};
using TestFunction = std::function<void(Context&)>;
using FixtureFactory = std::function<std::unique_ptr<Fixture>()>;
struct TestCase { TestInfo info; FixtureFactory factory; };

// UTF-8 byte escaping makes suite/name ids unambiguous and stable without a hash.
std::string stable_id(std::string_view suite, std::string_view name);
class Registry {
    std::vector<TestCase> tests_;
    std::vector<RegistrationIssue> invalid_, issues_;
    void rebuild_issues();
public:
    bool add(TestCase);
    bool add_function(std::string_view suite, std::string_view name, TestFunction,
                      SourceLocation source = SourceLocation::current(), std::vector<std::string> tags = {});
    const std::vector<TestCase>& tests() const noexcept { return tests_; }
    const std::vector<RegistrationIssue>& issues() const noexcept { return issues_; }
    std::vector<TestInfo> list() const;
};
Registry& registry();
class Registrar {
    bool registered_;
public:
    Registrar(std::string_view suite, std::string_view name, TestFunction,
              SourceLocation source = SourceLocation::current(), std::vector<std::string> tags = {});
    Registrar(std::string_view suite, std::string_view name, FixtureFactory,
              SourceLocation source = SourceLocation::current(), std::vector<std::string> tags = {});
    bool registered() const noexcept { return registered_; }
};
class EventListener;
struct RunOptions {
    std::function<bool(const TestInfo&)> filter;
    std::size_t repeat = 1;
    bool fail_fast = false;
    std::optional<std::uint64_t> seed;
    std::stop_token stop;
    std::size_t max_invocations = (std::numeric_limits<std::size_t>::max)();
    bool capture_output = false;
    std::size_t max_stdout_bytes = 65536, max_stderr_bytes = 65536;
    EventListener* listener = nullptr; // Borrowed during a serial Runner invocation.
};
class Runner {
public:
    RunResult run(const Registry&, const RunOptions& = {}) const;
};
RunResult run(const Registry&, const RunOptions& = {});
RunResult run(const RunOptions& = {});
} // namespace cx::test

#define CX_TEST_DETAIL_JOIN_INNER(a, b) a##b
#define CX_TEST_DETAIL_JOIN(a, b) CX_TEST_DETAIL_JOIN_INNER(a, b)
#if defined(__COUNTER__)
#define CX_TEST_DETAIL_UNIQUE __COUNTER__
#else
#define CX_TEST_DETAIL_UNIQUE __LINE__
#endif
#define CX_CHECK(...) (::cx::test::current_context().evaluate([&]() -> bool { return static_cast<bool>((__VA_ARGS__)); }, #__VA_ARGS__, false, ::cx::test::SourceLocation::current()))
#define CX_REQUIRE(...) (::cx::test::current_context().evaluate([&]() -> bool { return static_cast<bool>((__VA_ARGS__)); }, #__VA_ARGS__, true, ::cx::test::SourceLocation::current()))
#define CX_SKIP(reason) (::cx::test::current_context().skip((reason), ::cx::test::SourceLocation::current()))
#define CX_TEST_DETAIL_CASE(suite_name, test_name, number) \
    static void CX_TEST_DETAIL_JOIN(cx_test_body_, number)(::cx::test::Context&); \
    namespace { const ::cx::test::Registrar CX_TEST_DETAIL_JOIN(cx_test_registration_, number)( \
        (suite_name), (test_name), ::cx::test::TestFunction(CX_TEST_DETAIL_JOIN(cx_test_body_, number)), ::cx::test::SourceLocation::current()); } \
    static void CX_TEST_DETAIL_JOIN(cx_test_body_, number)([[maybe_unused]] ::cx::test::Context& cx_test_context)
#define CX_TEST(suite_name, test_name) CX_TEST_DETAIL_CASE(suite_name, test_name, CX_TEST_DETAIL_UNIQUE)
#define CX_TEST_DETAIL_FIXTURE(fixture_type, suite_name, test_name, number) \
    namespace { class CX_TEST_DETAIL_JOIN(cx_test_fixture_, number) final : public fixture_type { \
        public: void body(::cx::test::Context&) override; }; \
        const ::cx::test::Registrar CX_TEST_DETAIL_JOIN(cx_test_registration_, number)((suite_name), (test_name), \
            ::cx::test::FixtureFactory([] { return std::make_unique<CX_TEST_DETAIL_JOIN(cx_test_fixture_, number)>(); }), \
            ::cx::test::SourceLocation::current()); } \
    void CX_TEST_DETAIL_JOIN(cx_test_fixture_, number)::body([[maybe_unused]] ::cx::test::Context& cx_test_context)
#define CX_TEST_F(fixture_type, suite_name, test_name) CX_TEST_DETAIL_FIXTURE(fixture_type, suite_name, test_name, CX_TEST_DETAIL_UNIQUE)
