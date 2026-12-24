// SPDX-License-Identifier: Apache-2.0
#include "lifespan_dependencies.hpp"

#include <algorithm>
#include <stdexcept>

namespace cx::api {

bool LifespanDependencies::add_provider(Provider provider) {
    if (std::any_of(providers_.begin(), providers_.end(), [&](const Provider& existing) {
            return existing.type == provider.type;
        })) return false;
    providers_.push_back(std::move(provider));
    return true;
}

std::vector<std::type_index> LifespanDependencies::dependency_order(
    const std::vector<Provider>& providers) {
    std::vector<std::type_index> order;
    std::vector<std::type_index> visiting;
    std::vector<std::type_index> visited;
    auto find = [&](std::type_index type) -> const Provider* {
        const auto it = std::find_if(providers.begin(), providers.end(),
            [&](const Provider& provider) { return provider.type == type; });
        return it == providers.end() ? nullptr : &*it;
    };
    auto visit = [&](auto&& self, std::type_index type) -> void {
        if (std::find(visited.begin(), visited.end(), type) != visited.end()) return;
        if (std::find(visiting.begin(), visiting.end(), type) != visiting.end())
            throw std::logic_error("cycle in lifespan dependency graph");
        const auto* provider = find(type);
        if (!provider) throw std::logic_error("missing lifespan dependency provider");
        visiting.push_back(type);
        for (const auto dependency : provider->dependencies) self(self, dependency);
        visiting.pop_back();
        visited.push_back(type);
        order.push_back(type);
    };
    for (const auto& provider : providers) visit(visit, provider.type);
    return order;
}

std::expected<LifespanSession, LifespanError> LifespanDependencies::start() const {
    // Resolve and validate the graph before starting resources. Validation
    // failures are represented through the existing lifespan error contract.
    LifespanRegistry registry;
    std::vector<std::type_index> order;
    try {
        order = dependency_order(providers_);
    } catch (...) {
        (void)registry.add([]() -> LifespanCleanup { throw; });
        return registry.start();
    }

    auto values = std::make_shared<Values>();
    for (const auto type : order) {
        const auto it = std::find_if(providers_.begin(), providers_.end(),
            [&](const Provider& provider) { return provider.type == type; });
        const Provider provider = *it;
        if (!registry.add([values, provider]() mutable -> LifespanCleanup {
                auto resource = provider.start(*values);
                values->emplace_back(provider.type, resource);
                return [values, type = provider.type] {
                    const auto found = std::find_if(values->begin(), values->end(),
                        [&](const auto& item) { return item.first == type; });
                    if (found != values->end()) values->erase(found);
                };
            })) {
            // Registry accepts every non-empty hook; this branch is unreachable.
            throw std::logic_error("failed to register lifespan provider");
        }
    }
    return registry.start();
}

bool LifespanDependencies::install(LifespanRegistry& registry,std::shared_ptr<const LifespanDependencies> graph){
    if(!graph)return false;
    return registry.add([graph=std::move(graph)]() -> LifespanCleanup {
        auto started=graph->start();
        if(!started){
            if(started.error().failure)std::rethrow_exception(started.error().failure);
            throw std::runtime_error("lifespan dependencies failed");
        }
        auto session=std::make_shared<LifespanSession>(std::move(*started));
        return [session]{
            auto failure=session->close();
            if(failure&&failure->failure)std::rethrow_exception(failure->failure);
        };
    });
}
} // namespace cx::api
