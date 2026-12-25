// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx/test/unit.hpp"
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace cx::test {
namespace detail {

// Execute a fixture within the current test invocation. Once setup has been
// entered, teardown runs exactly once, including on a failed or aborted setup.
template<class Body>
void run_scoped_fixture(Context& context, const FixtureFactory& factory, Body&& body) {
    std::unique_ptr<Fixture> fixture;
    try {
        fixture = factory();
    } catch (const AbortTest&) { throw; }
    catch (const SkipTest&) { throw; }
    catch (const std::exception& error) {
        context.fail(std::string("fixture construction threw: ") + error.what());
        return;
    } catch (...) {
        context.fail("fixture construction threw a non-standard exception");
        return;
    }
    if (!fixture) {
        context.fail("fixture factory returned null");
        return;
    }

    // A returned object is not permission to start setup after a recorded
    // construction failure. Its local owner performs normal destruction.
    if (context.failed() || context.skipped()) return;

    // Preserve framework control flow until cleanup has finished. Ordinary
    // exceptions are recorded immediately so a teardown failure cannot hide them.
    std::exception_ptr control;
    auto capture = [&](auto&& operation, std::string_view stage) {
        try {
            std::invoke(operation);
        } catch (const AbortTest&) {
            if (!control) control = std::current_exception();
        } catch (const SkipTest&) {
            if (!control) control = std::current_exception();
        } catch (const std::exception& error) {
            context.fail(std::string(stage) + " threw: " + error.what());
        } catch (...) {
            context.fail(std::string(stage) + " threw a non-standard exception");
        }
    };

    capture([&] {
        fixture->set_up(context);
        if (!context.failed() && !context.skipped()) {
            std::invoke(std::forward<Body>(body), *fixture);
        }
    }, "fixture setup or body");
    capture([&] { fixture->tear_down(context); }, "fixture teardown");
    if (control) std::rethrow_exception(control);
}

} // namespace detail
} // namespace cx::test
