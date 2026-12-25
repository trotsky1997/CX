// SPDX-License-Identifier: Apache-2.0
#include "cx/test/scoped_fixture.hpp"

#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

namespace cx::test {

void ScopedFixture::add(FixtureFactory factory) {
    factories_.push_back(std::move(factory));
}

void ScopedFixture::set_up(Context& context) {
    if (!setup_order_.empty()) {
        throw std::logic_error("scoped fixture setup called before teardown");
    }
    fixtures_.clear();
    fixtures_.reserve(factories_.size());
    setup_order_.reserve(factories_.size());

    for (const auto& factory : factories_) {
        if (!factory) {
            context.fail("scoped fixture factory is empty");
            return;
        }

        std::unique_ptr<Fixture> fixture;
        try {
            fixture = factory();
        } catch (const detail::AbortTest&) { throw; }
        catch (const detail::SkipTest&) { throw; }
        catch (const std::exception& error) {
            context.fail(std::string("scoped fixture construction threw: ") + error.what());
            return;
        } catch (...) {
            context.fail("scoped fixture construction threw a non-standard exception");
            return;
        }
        if (!fixture) {
            context.fail("scoped fixture factory returned null");
            return;
        }

        // A factory may record a nonfatal failure and still return an owned
        // object. Do not enter its setup; destroy it before earlier cleanup.
        if (context.failed() || context.skipped()) return;
        const auto index = fixtures_.size();
        fixtures_.push_back(std::move(fixture));
        // Register before entering setup so partial setup also gets teardown.
        setup_order_.push_back(index);
        fixtures_.back()->set_up(context);
        if (context.failed() || context.skipped()) return;
    }
}

std::vector<ScopedFixtureCleanupFailure> ScopedFixture::clean_up(Context& context) {
    std::vector<ScopedFixtureCleanupFailure> failures;
    failures.reserve(setup_order_.size());
    while (!setup_order_.empty()) {
        const auto index = setup_order_.back();
        setup_order_.pop_back();
        try {
            fixtures_[index]->tear_down(context);
        } catch (...) {
            failures.push_back({index, std::current_exception()});
        }
    }
    // Preserve ownership release order as well as explicit teardown order.
    // A dependent child may hold its resource until its destructor.
    while (!fixtures_.empty()) fixtures_.pop_back();
    return failures;
}

void ScopedFixture::tear_down(Context& context) {
    const auto failures = clean_up(context);
    std::exception_ptr control;
    for (const auto& failure : failures) {
        try {
            std::rethrow_exception(failure.exception);
        } catch (const detail::AbortTest&) {
            if (!control) control = failure.exception;
        } catch (const detail::SkipTest&) {
            if (!control) control = failure.exception;
        } catch (const std::exception& error) {
            context.fail(std::string("scoped fixture teardown threw: ") + error.what());
        } catch (...) {
            context.fail("scoped fixture teardown threw a non-standard exception");
        }
    }
    if (control) std::rethrow_exception(control);
}

ScopedFixtureResult ScopedFixture::run(Context& context, const TestFunction& body) {
    ScopedFixtureResult result;
    try {
        set_up(context);
        if (!context.failed() && !context.skipped()) {
            result.failure_phase = Phase::body;
            body(context);
        }
    } catch (...) {
        result.exception = std::current_exception();
    }
    result.cleanup_failures = clean_up(context);
    return result;
}

FixtureFactory scoped_fixture(std::vector<FixtureFactory> resources) {
    return [resources = std::move(resources)]() {
        auto scope = std::make_unique<ScopedFixture>();
        for (const auto& resource : resources) scope->add(resource);
        return scope;
    };
}

} // namespace cx::test
