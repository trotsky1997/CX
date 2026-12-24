// SPDX-License-Identifier: Apache-2.0
#include <cx/api/dependencies.hpp>
#include <cassert>
#include <memory>
#include <string>

namespace {
using namespace cx;
using namespace cx::api;

struct Shared { int value = 42; };
struct Local {
    std::shared_ptr<Shared> shared;
    std::string target;
    int& alive;
    Local(std::shared_ptr<Shared> s, std::string t, int& count)
        : shared(std::move(s)), target(std::move(t)), alive(count) { ++alive; }
    ~Local() { --alive; }
};
struct Failing {};
struct A {};
struct B {};
struct Throwing {};
struct Null {};

void scopes_and_cleanup() {
    int alive = 0;
    int constructed = 0;
    DependencyRegistry registry;
    auto shared = std::make_shared<Shared>();
    assert(registry.singleton(shared));
    assert(registry.singleton(std::make_shared<Shared>(), "other"));
    assert(registry.scoped<Local>([&](DependencyScope& scope)
        -> Result<std::shared_ptr<Local>, DependencyError> {
        auto dependency = scope.resolve<Shared>();
        if (!dependency) return std::unexpected(dependency.error());
        ++constructed;
        return std::make_shared<Local>(*dependency, scope.request().target, alive);
    }));
    assert(registry.scoped<Failing>([](DependencyScope& scope)
        -> Result<std::shared_ptr<Failing>, DependencyError> {
        auto local = scope.resolve<Local>();
        if (!local) return std::unexpected(local.error());
        return std::unexpected(DependencyError{
            DependencyErrorCode::factory_failed, {typeid(Failing), {}}});
    }));

    http::Request first, second;
    first.target = "/first";
    second.target = "/second";
    std::weak_ptr<Local> previous;
    {
        auto scope = registry.scope(first);
        auto failure = scope.resolve<Failing>();
        assert(!failure && failure.error().code == DependencyErrorCode::factory_failed);
        assert(alive == 0 && constructed == 1);
        auto one = scope.resolve<Local>();
        auto two = scope.resolve<Local>();
        assert(one && two && *one == *two);
        assert((*one)->shared == shared && (*one)->target == "/first");
        assert(alive == 1 && constructed == 2);
        previous = *one;
        auto other = registry.scope(second);
        auto three = other.resolve<Local>();
        assert(three && *three != *one);
        assert((*three)->shared == shared && (*three)->target == "/second");
        assert(other.resolve<Shared>().value() == shared);
        assert(other.resolve<Shared>("other").value() != shared);
        assert(alive == 2 && constructed == 3);
    }
    assert(alive == 0 && previous.expired());
    {
        auto scope = registry.scope(first);
        auto local = scope.resolve<Local>();
        assert(local && alive == 1 && constructed == 4);
        auto failure = scope.resolve<Failing>();
        assert(!failure && alive == 1);
        assert(scope.resolve<Local>().value() == *local);
    }
    assert(alive == 0);
}

void errors() {
    DependencyRegistry registry;
    assert(registry.singleton(std::make_shared<Shared>()));
    auto duplicate = registry.singleton(std::make_shared<Shared>());
    assert(!duplicate && duplicate.error().code == DependencyErrorCode::duplicate);
    auto duplicate_factory = registry.scoped<Shared>([](DependencyScope&)
        -> Result<std::shared_ptr<Shared>, DependencyError> { return std::make_shared<Shared>(); });
    assert(!duplicate_factory && duplicate_factory.error().code == DependencyErrorCode::duplicate);
    auto null_registration = registry.singleton(std::shared_ptr<Shared>{}, "null");
    assert(!null_registration && null_registration.error().code == DependencyErrorCode::invalid_registration);
    assert(registry.scoped<A>([](DependencyScope& scope)
        -> Result<std::shared_ptr<A>, DependencyError> {
        auto b = scope.resolve<B>();
        if (!b) return std::unexpected(b.error());
        return std::make_shared<A>();
    }));
    assert(registry.scoped<B>([](DependencyScope& scope)
        -> Result<std::shared_ptr<B>, DependencyError> {
        auto a = scope.resolve<A>();
        if (!a) return std::unexpected(a.error());
        return std::make_shared<B>();
    }));
    assert(registry.scoped<Throwing>([](DependencyScope&)
        -> Result<std::shared_ptr<Throwing>, DependencyError> { throw 1; }));
    assert(registry.scoped<Null>([](DependencyScope&)
        -> Result<std::shared_ptr<Null>, DependencyError> { return std::shared_ptr<Null>{}; }));
    http::Request request;
    auto scope = registry.scope(request);
    auto missing = scope.resolve<Shared>("absent");
    assert(!missing && missing.error().code == DependencyErrorCode::missing);
    assert(missing.error().key.name == "absent");
    auto cycle = scope.resolve<A>();
    assert(!cycle && cycle.error().code == DependencyErrorCode::cycle);
    assert(cycle.error().key.type == typeid(A));
    assert(!scope.resolve<B>());
    auto thrown = scope.resolve<Throwing>();
    auto null = scope.resolve<Null>();
    assert(!thrown && thrown.error().code == DependencyErrorCode::factory_failed);
    assert(!null && null.error().code == DependencyErrorCode::factory_failed);
    assert(scope.resolve<Shared>());
}
} // namespace

int main() {
    scopes_and_cleanup();
    errors();
}
