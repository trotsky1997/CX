#pragma once
#include "cx.hpp"
#include "native_language_policy.hpp"
#include <algorithm>
#include <deque>

namespace cx {
// Only translated executable consumers are admitted to the named-native path.
// Module providers still need explicit ordinary-C++ ownership declarations.
inline bool named_native_source_allowed(const Json &native, const string &file,
                                        bool selected_root) {
    const auto suffix = Path(file).extension();
    if (suffix == ".c" || suffix == ".cu" || suffix == ".h2") return false;
    if (suffix != ".cpp2") return true;
    const auto kind = native.at("kind").get<string>();
    return selected_root && (kind == "app" || kind == "test") &&
           !native.value("moduleInterfaces", Json::object()).contains(file);
}
inline void named_native_cpp2_consumer_scan(const string &module, const string &label) {
    if (!module.empty())
        fail("module", "native Cpp2 executable consumer cannot provide module " + module +
                       " in " + label);
}

// Named modules share the native option contract. Reject target facilities
// not implemented on this path rather than silently discarding them.
inline Json named_native_target(const Json &native, const string &target) {
    auto selected = native.value("target", Json::object()).value(target, Json::object());
    for (const auto &[key, _] : selected.items())
        if (key != "common" && key != "link")
            fail("module", "native module graph cannot represent native.target." + key);
    return selected;
}

// A workspace may develop the same public extension module that an SDK
// supplies. Only an explicitly exported compiler-reported PUBLIC interface
// may replace the SDK extension; std and cx.runtime are never replaceable.
inline bool named_local_extension_provider(const Node &node, const string &module,
                                            const string &file, bool is_interface) {
    if (!is_interface || node.is_host || !node.registry.is_null() ||
        module == "std" || module == "cx.runtime" || !native_public_module_library(node.cfg))
        return false;
    const auto names = node.cfg.value("exports", Strings{});
    if (std::find(names.begin(), names.end(), module) == names.end()) return false;
    const auto &scopes = node.cfg.at("native").at("moduleInterfaces");
    return scopes.contains(file) && scopes.at(file) == "PUBLIC";
}

// Include the complete reachable static library closure, consumers before
// providers. Discovery in explicit direct-dependency order breaks ties.
// Repeated explicit root operands are preserved as an additional pass.
inline Strings named_native_link_order(const Plan &plan, const Node &root) {
    auto direct = [](const Node &node) {
        const auto native = node.cfg.find("native");
        if (native == node.cfg.end() || !native->is_object())
            fail("module", "native module links require native metadata: " + node.id);
        auto result = node.deps;
        if (const auto order = native->find("linkOrder"); order != native->end()) {
            if (!order->is_array())
                fail("module", "native module linkOrder must be an array: " + node.id);
            result.clear();
            for (const auto &entry : *order) {
                if (!entry.is_string() || entry.get_ref<const string &>().empty())
                    fail("module", "native module linkOrder must contain nonempty dependency IDs: " + node.id);
                result.push_back(entry.get<string>());
            }
        }
        if (std::set<string>(result.begin(), result.end()) !=
            std::set<string>(node.deps.begin(), node.deps.end()))
            fail("module", "native module linkOrder must cover declared dependencies");
        return result;
    };
    const auto requested = direct(root);
    Strings discovered;
    std::map<string, size_t> incoming;
    std::map<string, Strings> edges;
    auto add = [&](const string &id) {
        const auto selected = plan.nodes.find(id);
        if (selected == plan.nodes.end() || id == root.id)
            fail("module", "native module links require selected static dependencies: " + id);
        const auto native = selected->second.cfg.find("native");
        if (native == selected->second.cfg.end() || !native->is_object() ||
            !native->contains("kind") || native->at("kind") != "static")
            fail("module", "native module links require selected static dependencies: " + id);
        if (selected->second.is_host != root.is_host)
            fail("module", "native module link dependency role mismatch: " + id);
        if (incoming.try_emplace(id, 0).second) discovered.push_back(id);
    };
    for (const auto &id : requested) add(id);
    for (size_t i = 0; i < discovered.size(); ++i) {
        const auto id = discovered[i];
        std::set<string> seen;
        for (const auto &dep : direct(plan.nodes.at(id))) {
            add(dep);
            if (seen.insert(dep).second) {
                edges[id].push_back(dep);
                ++incoming.at(dep);
            }
        }
    }
    Strings result;
    std::map<string, size_t> rank;
    for (size_t i=0;i<discovered.size();++i) rank.emplace(discovered[i],i);
    std::set<size_t> ready;
    for (const auto &id : discovered)
        if (incoming.at(id) == 0) ready.insert(rank.at(id));
    while (!ready.empty()) {
        auto id = discovered[*ready.begin()];
        ready.erase(ready.begin());
        result.push_back(id);
        for (const auto &dep : edges[id])
            if (--incoming.at(dep) == 0) ready.insert(rank.at(dep));
    }
    if (result.size() != discovered.size()) fail("module", "cycle in native static link graph");
    // An explicitly repeated archive may require its own providers again.
    std::set<string> seen;
    const auto topological = result;
    for (const auto &id : requested) {
        if (seen.insert(id).second) continue;
        std::set<string> closure;
        std::deque<string> queue{id};
        while (!queue.empty()) {
            auto current = queue.front();
            queue.pop_front();
            if (!closure.insert(current).second) continue;
            for (const auto &dep : edges[current]) queue.push_back(dep);
        }
        for (const auto &item : topological)
            if (closure.contains(item)) result.push_back(item);
    }
    return result;
}
} // namespace cx
