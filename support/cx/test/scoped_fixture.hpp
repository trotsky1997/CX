// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx/test/fixture_hooks.hpp"

#include <cstddef>
#include <exception>
#include <memory>
#include <vector>

namespace cx::test {

struct ScopedFixtureCleanupFailure {
    std::size_t resource_index;
    std::exception_ptr exception;
};

struct ScopedFixtureResult {
    Phase failure_phase = Phase::setup;
    std::exception_ptr exception;
    std::vector<ScopedFixtureCleanupFailure> cleanup_failures;

    // Exceptions include framework abort and skip signals. Context assertions
    // and skips remain recorded in the supplied Context.
};

// Owns child fixtures and composes their existing Fixture hooks. Add resources
// before the runner invokes this fixture; each child is constructed once.
class ScopedFixture : public Fixture {
    std::vector<FixtureFactory> factories_;
    std::vector<std::unique_ptr<Fixture>> fixtures_;
    std::vector<std::size_t> setup_order_;

    std::vector<ScopedFixtureCleanupFailure> clean_up(Context&);

public:
    ScopedFixture() = default;
    ScopedFixture(const ScopedFixture&) = delete;
    ScopedFixture& operator=(const ScopedFixture&) = delete;
    ~ScopedFixture() override = default;

    // Factories are invoked during set_up, in registration order. Teardown
    // and ownership release of entered children occur in reverse order.
    void add(FixtureFactory factory);

    void set_up(Context&) override;
    void body(Context&) override {}
    void tear_down(Context&) override;

    // Run a body with these resources and return all thrown failures. The
    // caller is responsible for interpreting or rethrowing captured exceptions.
    ScopedFixtureResult run(Context&, const TestFunction& body);
};

// Make a normal runner fixture factory that owns and composes the supplied
// fixtures. The returned FixtureFactory can be registered with Registrar or
// Registry::add using the existing public interfaces.
FixtureFactory scoped_fixture(std::vector<FixtureFactory> resources);

} // namespace cx::test
