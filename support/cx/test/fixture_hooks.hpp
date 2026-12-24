// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx/test/parameterized.hpp"

#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

// Register a fresh fixture for every parameter and every repetition. The
// parameter body replaces Fixture::body and receives the live fixture.
template<class T>
using FixtureParameterBody = std::function<void(Context&, Fixture&, const T&)>;

template<class T>
bool add_scoped_parameterized(Registry& target, std::string_view suite, std::string_view name,
                              std::vector<ParameterCase<T>> cases, FixtureFactory factory,
                              FixtureParameterBody<T> body,
                              SourceLocation source = SourceLocation::current(),
                              std::vector<std::string> tags = {}) {
    if (!factory || !body) {
        TestInfo info{std::string(suite), std::string(name), stable_id(suite, name), source, tags};
        return target.add(TestCase{std::move(info), {}});
    }
    bool registered = true;
    for (auto& item : cases) {
        auto case_name = detail::parameterized_name(name, item.name);
        auto value = std::move(item.value);
        TestFunction callback = [factory, body, value = std::move(value)](Context& context) {
            if (!value) {
                context.fail("parameter case has no value");
                return;
            }
            detail::run_scoped_fixture(context, factory, [&](Fixture& fixture) {
                body(context, fixture, *value);
            });
        };
        registered = target.add_function(suite, case_name, std::move(callback), source, tags) && registered;
    }
    return registered;
}

} // namespace cx::test
