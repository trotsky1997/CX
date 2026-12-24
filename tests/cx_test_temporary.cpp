// SPDX-License-Identifier: Apache-2.0
#include <cx/test/temporary.hpp>

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

namespace {

// CX_TEST_TEMP_PARENT may name an existing test-owned directory. Otherwise
// use the OS temporary directory as the parent of our owned resources.
cx::Path test_parent(cx::test::Context& context) {
    std::filesystem::path native;
    if (const char* configured = std::getenv("CX_TEST_TEMP_PARENT")) {
        auto path = cx::Path::from_utf8(configured);
        context.require(static_cast<bool>(path), "valid CX_TEST_TEMP_PARENT");
        return std::move(*path);
    }
    std::error_code ec;
    native = std::filesystem::temp_directory_path(ec);
    context.require(!ec, "OS temporary directory is available");
    auto path = cx::Path::native(std::move(native));
    context.require(static_cast<bool>(path), "valid OS temporary directory path");
    return std::move(*path);
}

bool entry_exists(const cx::Path& path) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path.native(), ec);
    return !ec && status.type() != std::filesystem::file_type::not_found;
}

enum class Scenario {
    normal,
    setup_failure,
    setup_skip,
    body_failure,
    body_skip,
    teardown_failure,
    invalid_directory_prefix,
    invalid_file_prefix
};

struct Observations {
    cx::Path directory;
    cx::Path first;
    cx::Path second;
    bool setup_entered = false;
    bool body_entered = false;
    bool teardown_entered = false;
    bool teardown_had_resources = false;
};

class ProbeFixture final : public cx::test::TemporaryFixture {
    Scenario scenario_;
    std::shared_ptr<Observations> observed_;

    void on_setup(cx::test::Context& context) override {
        observed_->setup_entered = true;
        observed_->directory = directory();
        auto& first = make_file(context, scenario_ == Scenario::invalid_file_prefix ? "bad/name" : "first");
        observed_->first = first.path();
        auto& second = make_file(context, "second");
        observed_->second = second.path();
        if (scenario_ == Scenario::setup_failure)
            throw std::runtime_error("setup failure");
        if (scenario_ == Scenario::setup_skip)
            context.skip("setup skip");
    }

public:
    ProbeFixture(cx::Path parent, Scenario scenario, std::shared_ptr<Observations> observed)
        : TemporaryFixture(std::move(parent), scenario == Scenario::invalid_directory_prefix ? "bad/name" : "probe"),
          scenario_(scenario), observed_(std::move(observed)) {}

    void body(cx::test::Context& context) override {
        observed_->body_entered = true;
        context.check(entry_exists(observed_->directory), "directory exists during body");
        context.check(entry_exists(observed_->first), "first file exists during body");
        context.check(entry_exists(observed_->second), "second file exists during body");
        context.check(observed_->first != observed_->second, "files have distinct paths");
        if (scenario_ == Scenario::body_failure)
            throw std::runtime_error("body failure");
        if (scenario_ == Scenario::body_skip)
            context.skip("body skip");
    }

    void on_teardown(cx::test::Context&) override {
        observed_->teardown_entered = true;
        observed_->teardown_had_resources = entry_exists(observed_->directory) &&
            entry_exists(observed_->first) && entry_exists(observed_->second);
        if (scenario_ == Scenario::teardown_failure)
            throw std::runtime_error("teardown failure");
    }
};

void exercise(cx::test::Context& context, Scenario scenario, cx::test::Status expected) {
    auto parent = test_parent(context);
    auto observed = std::make_shared<Observations>();
    cx::test::Registry registry;
    const bool registered = registry.add({
        {"temporary", "probe", cx::test::stable_id("temporary", "probe"), cx::test::SourceLocation::current(), {}},
        [parent, scenario, observed]() -> std::unique_ptr<cx::test::Fixture> {
            return std::make_unique<ProbeFixture>(parent, scenario, observed);
        }
    });
    context.require(registered, "probe registered");
    const auto result = cx::test::run(registry);
    context.require(result.tests.size() == 1, "one probe result");
    context.check(result.tests.front().status == expected, "expected probe status");

    if (!observed->directory.empty())
        context.check(!entry_exists(observed->directory), "directory removed");
    if (!observed->first.empty())
        context.check(!entry_exists(observed->first), "first file removed");
    if (!observed->second.empty())
        context.check(!entry_exists(observed->second), "second file removed");
    if (observed->teardown_entered && scenario != Scenario::invalid_file_prefix)
        context.check(observed->teardown_had_resources, "resources available in teardown");
}

} // namespace

CX_TEST("temporary fixture", "normal lifecycle") {
    exercise(cx_test_context, Scenario::normal, cx::test::Status::passed);
}

CX_TEST("temporary fixture", "setup exception cleans up") {
    exercise(cx_test_context, Scenario::setup_failure, cx::test::Status::failed);
}

CX_TEST("temporary fixture", "setup skip cleans up") {
    exercise(cx_test_context, Scenario::setup_skip, cx::test::Status::skipped);
}

CX_TEST("temporary fixture", "body exception cleans up") {
    exercise(cx_test_context, Scenario::body_failure, cx::test::Status::failed);
}

CX_TEST("temporary fixture", "body skip cleans up") {
    exercise(cx_test_context, Scenario::body_skip, cx::test::Status::skipped);
}

CX_TEST("temporary fixture", "teardown exception cleans up") {
    exercise(cx_test_context, Scenario::teardown_failure, cx::test::Status::failed);
}

CX_TEST("temporary fixture", "directory creation failure is reported") {
    exercise(cx_test_context, Scenario::invalid_directory_prefix, cx::test::Status::failed);
}

CX_TEST("temporary fixture", "file creation failure is reported") {
    exercise(cx_test_context, Scenario::invalid_file_prefix, cx::test::Status::failed);
}

int main() { return cx::test::run().exit_code(); }
