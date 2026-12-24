// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "lifespan.hpp"

#include <expected>
#include <functional>
#include <memory>
#include <stdexcept>
#include <typeindex>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::api {

// Owns a typed graph of application resources. Providers are registered before
// startup; each provider's template arguments declare its dependencies.
// Returned shared pointers remain alive until the session closes.
class LifespanDependencies {
public:
    LifespanDependencies() = default;
    LifespanDependencies(const LifespanDependencies&) = delete;
    LifespanDependencies& operator=(const LifespanDependencies&) = delete;

    template<class T, class... Dependencies, class Factory>
    bool provide(Factory factory) {
        static_assert((std::is_object_v<T> && ... && std::is_object_v<Dependencies>));
        using TypedFactory = std::function<std::shared_ptr<T>(std::shared_ptr<Dependencies>...)>;
        TypedFactory typed(std::move(factory));
        if (!typed) return false;
        Provider provider;
        provider.type = std::type_index(typeid(T));
        provider.dependencies = {std::type_index(typeid(Dependencies))...};
        provider.start = [typed = std::move(typed)](Values& values) -> std::shared_ptr<void> {
            return invoke<T, Dependencies...>(typed, values);
        };
        return add_provider(std::move(provider));
    }

    [[nodiscard]] std::expected<LifespanSession, LifespanError> start() const;
    static bool install(LifespanRegistry&,std::shared_ptr<const LifespanDependencies>);

private:
    using Values = std::vector<std::pair<std::type_index, std::shared_ptr<void>>>;
    struct Provider {
        std::type_index type{typeid(void)};
        std::vector<std::type_index> dependencies;
        std::function<std::shared_ptr<void>(Values&)> start;
    };

    bool add_provider(Provider provider);
    static std::vector<std::type_index> dependency_order(const std::vector<Provider>& providers);

    template<class T, class... Dependencies, class Factory>
    static std::shared_ptr<void> invoke(const Factory& factory, Values& values) {
        auto get = [&]<class D>() -> std::shared_ptr<D> {
            for (const auto& [type, value] : values)
                if (type == std::type_index(typeid(D))) return std::static_pointer_cast<D>(value);
            throw std::logic_error("lifespan dependency is unavailable");
        };
        auto value = [&]<class... D>(std::type_identity<D>...) {
            return factory(get.template operator()<D>()...);
        }(std::type_identity<Dependencies>{}...);
        if (!value) throw std::runtime_error("lifespan provider returned an empty resource");
        return value;
    }

    std::vector<Provider> providers_;
};

} // namespace cx::api
