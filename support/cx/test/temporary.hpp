// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/fs/temporary.hpp>
#include <cx/test/unit.hpp>

#include <memory>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

namespace cx::test {

// Owns one temporary directory per fixture invocation and any files created
// through make_file(). The parent must already exist and be owned by the
// caller's test environment. No contents are discovered or recursively removed.
//
// Override on_setup(), body(), and on_teardown() as needed. Files and the
// directory remain available throughout on_teardown(). References returned by
// make_file() and directory() expire when fixture cleanup begins.
class TemporaryFixture : public Fixture {
    Path parent_;
    std::string prefix_;
    std::optional<fs::TemporaryDirectory> directory_;
    std::vector<std::unique_ptr<fs::TemporaryFile>> files_;

    void cleanup(Context& context);

protected:
    virtual void on_setup(Context&) {}
    virtual void on_teardown(Context&) {}

public:
    explicit TemporaryFixture(Path parent, std::string prefix = "cx-test");
    ~TemporaryFixture() override;

    TemporaryFixture(const TemporaryFixture&) = delete;
    TemporaryFixture& operator=(const TemporaryFixture&) = delete;
    TemporaryFixture(TemporaryFixture&&) = delete;
    TemporaryFixture& operator=(TemporaryFixture&&) = delete;

    // The runner invokes these methods. If on_setup() skips or throws, its
    // acquired resources remain available through on_teardown() before cleanup.
    // A failure to acquire the directory invokes neither custom hook.
    void set_up(Context& context) final;
    void tear_down(Context& context) final;

    [[nodiscard]] const Path& directory() const &;
    void directory() && = delete;
    void directory() const && = delete;

    // Creates a file in the fixture directory. Creation failure is a fatal
    // assertion in the current phase. The fixture retains ownership.
    [[nodiscard]] fs::TemporaryFile& make_file(
        Context& context, std::string_view prefix = "cx-test-file",
        std::source_location source = std::source_location::current()) &;
    void make_file(Context&, std::string_view, std::source_location) && = delete;
};

} // namespace cx::test
