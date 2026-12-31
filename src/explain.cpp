#include "service.hpp"
#include <iostream>
#include <algorithm>
#include <functional>
#include <numeric>
#include <set>

namespace cx {
namespace {
string identity(const Json &u) {
    return u.at("group").get<string>() + "/" + u.at("label").get<string>();
}
string module_id(const Json &u, const string &name) {
    return u.at("group").get<string>() + "/" + name;
}
struct NodeCost {
    int64_t own = 0, total = 0;
    Strings needs;
    string previous;
    bool selected = false;
};
Json path_cost(std::map<string, NodeCost> &nodes) {
    std::map<string, Strings> children;
    Strings ready;
    std::map<string, size_t> pending;
    for (auto &[key, node] : nodes) {
        for (const auto &p : node.needs)
            if (nodes.contains(p)) {
                children[p].push_back(key);
                ++pending[key];
            }
        if (!pending[key])
            ready.push_back(key);
    }
    string terminal;
    int64_t longest = 0;
    for (size_t i = 0; i < ready.size(); ++i) {
        auto current = ready[i];
        auto &u = nodes.at(current);
        u.total += u.own;
        if (u.selected && (terminal.empty() || u.total > longest)) {
            longest = u.total;
            terminal = current;
        }
        for (auto &id : children[current]) {
            auto &child = nodes.at(id);
            if (child.previous.empty() || u.total > child.total) {
                child.total = u.total;
                child.previous = current;
            }
            if (!--pending[id])
                ready.push_back(id);
        }
    }
    if (ready.size() != nodes.size())
        fail("why", "invalid dependency cycle in recorded graph");
    Json path = Json::array();
    while (!terminal.empty()) {
        auto &u = nodes.at(terminal);
        path.push_back({{"id", terminal}, {"microseconds", u.own}, {"cumulativeUs", u.total}});
        terminal = u.previous;
    }
    std::reverse(path.begin(), path.end());
    return {{"microseconds", longest},
            {"nodes", path},
            {"scope", "longest dependency chain of recorded compilation, prefix and link actions. "
                      "Excludes scanning, generators and queue delays."}};
}
} // namespace

void explain_build(const Path &root, const Options &opt) {
    auto pair = read_build_pair(root);
    const auto &before = pair.at(0), &now = pair.at(1);
    if (!now.is_object() || !now.contains("units"))
        fail("why", "no recorded build in this project");
    bool compare = before.is_object() && before.contains("units");
    const auto &graph = now.at("units");
    std::map<string, const Json *> old;
    std::map<string, string> providers, nodes_key;
    std::map<string, NodeCost> nodes;
    Strings unit_names;
    if (compare)
        for (const auto &u : before.at("units"))
            old[identity(u)] = &u;
    for (auto &u : graph) {
        auto id = identity(u);
        auto m = u.value("module", "");
        if (!m.empty())
            providers[module_id(u, m)] = id;
        unit_names.push_back(id);
        nodes_key[id] = u.at("key").get<string>();
    }
    // A prefix id identifies its action slot, not the current closure.
    // Compare only producer keys present in both recorded observations.
    const auto prefix_keys = [](const Json& report) {
        std::map<string, string> keys;
        std::set<string> ambiguous;
        const auto entries = report.find("precompiledHeaders");
        if (entries != report.end() && entries->is_array())
            for (const auto& prefix : *entries) {
                if (!prefix.is_object() || !prefix.contains("id") || !prefix.at("id").is_string() ||
                    !prefix.contains("key") || !prefix.at("key").is_string())
                    continue;
                const auto id = prefix.at("id").get<string>();
                const auto key = prefix.at("key").get<string>();
                if (id.empty() || key.empty()) continue;
                if (!keys.emplace(id, key).second) ambiguous.insert(id);
            }
        for (const auto& id : ambiguous) keys.erase(id);
        return keys;
    };
    const auto old_prefixes = compare ? prefix_keys(before) : std::map<string, string>{};
    const auto new_prefixes = prefix_keys(now);
    if (now.contains("precompiledHeaders"))
        for (auto &prefix : now.at("precompiledHeaders"))
            if (prefix.contains("id"))
                nodes["prefix/" + prefix.value("id", "")].own = prefix.value("microseconds", 0LL);

    Json units = Json::array(), links = Json::object(), causes = Json::object(),
         misses = Json::array();
    int64_t busy = 0, queue = 0, blocked = 0;
    size_t measured = 0;
    bool compiler = compare && before.at("compiler") != now.at("compiler");
    bool target = compare && before.at("plan").at("target") != now.at("plan").at("target");
    for (const auto &u : graph) {
        auto id = identity(u);
        auto &step = nodes["compile/" + id];
        step.own = u.at("microseconds");
        step.selected = opt.label.empty() || id == opt.label ||
                        u.value("source", "") == opt.label ||
                        u.at("group") == opt.label || u.at("package") == opt.label ||
                        u.value("label", "").contains(opt.label);
        const Json *prev = old.contains(id) ? old.at(id) : nullptr;
        Strings upstream, changed;
        if (prev) {
            if (target)
                changed.push_back("target");
            if (compiler)
                changed.push_back("compiler");
            for (auto key :
                 {"sourceSha256", "arguments", "imports", "module", "prefix", "syntaxOnly"})
                if (prev->contains(key) && u.contains(key) && prev->at(key) != u.at(key))
                    changed.push_back(key);
        } else if (compare)
            changed.push_back("added");
        else
            changed.push_back("no-baseline");
        for (auto &m : u.at("imports")) {
            auto ref = module_id(u, m.get<string>());
            if (!providers.contains(ref))
                continue;
            auto provider = providers.at(ref);
            step.needs.push_back("compile/" + provider);
            if (compare &&
                (!old.contains(provider) || old.at(provider)->at("key") != nodes_key.at(provider)))
                upstream.push_back(provider);
        }
        const auto prefix = u.value("prefix", "");
        bool prefix_changed = false;
        if (!prefix.empty()) {
            step.needs.push_back("prefix/" + prefix);
            if (prev && prev->value("prefix", "") == prefix &&
                old_prefixes.contains(prefix) && new_prefixes.contains(prefix) &&
                old_prefixes.at(prefix) != new_prefixes.at(prefix)) {
                prefix_changed = true;
                changed.push_back("precompiled-header");
            }
        }
        bool modified = prev && prev->at("key") != u.at("key");
        if (modified && changed.empty() &&
            (upstream.empty() || (u.contains("localKey") && prev->contains("localKey") &&
                                  prev->at("localKey") != u.at("localKey"))))
            changed.push_back("preprocessing-or-environment");
        if (!upstream.empty())
            changed.push_back("imported-module");
        if (changed.empty())
            changed.push_back(u.at("cached").get<bool>() ? "unchanged" : "same-key");
        causes[id] = {{"changed", changed},
                      {"upstream", upstream},
                      {"reason", u.at("reason")},
                      {"keyChanged", prev ? Json(modified) : Json(nullptr)},
                      {"cached", u.at("cached")}};
        if (prefix_changed)
            causes[id]["upstreamPrefix"] = "prefix/" + prefix;
        if (!step.selected)
            continue;
        units.push_back(u);
        units.back()["id"] = id;
        units.back()["cause"] = causes.at(id);
        if (!u.at("cached").get<bool>())
            misses.push_back(id);
        busy += step.own;
        if (u.contains("schedule")) {
            ++measured;
            blocked += u.at("schedule").value("readyUs", 0LL);
            queue += u.at("schedule").value("queueUs", 0LL);
        }
    }
    if (units.empty())
        fail("why", "no recorded units match " + opt.label);
    if (now.contains("linkDetails"))
        for (auto &[id, link] : now.at("linkDetails").items()) {
            if (!link.is_object())
                continue;
            auto &step = nodes["link/" + id];
            step.own = link.value("microseconds", 0LL);
            step.selected = opt.label.empty() || id == opt.label || id.starts_with(opt.label + "/");
            if (link.contains("units"))
                for (auto &unit : link.at("units"))
                    step.needs.push_back("compile/" + unit.get<string>());
            else if (now.contains("targets") && now.at("targets").contains(id))
                for (auto &idx : now.at("targets").at(id))
                    step.needs.push_back("compile/" + unit_names.at(idx.get<size_t>()));
            for (auto &lib : link.value("libraries", Strings{}))
                step.needs.push_back("link/" + lib);
            if (!step.selected)
                continue;
            links[id] = link;
            if (compare && before.contains("linkDetails") &&
                before.at("linkDetails").contains(id)) {
                auto &prior = before.at("linkDetails").at(id);
                if (prior.is_object())
                    links[id]["outputChanged"] =
                        link.at("outputSha256") != prior.at("outputSha256");
            }
        }
    if (opt.arg == "slow")
        std::stable_sort(units.begin(), units.end(), [](const Json &a, const Json &b) {
            return a.at("microseconds") > b.at("microseconds");
        });
    auto critical = path_cost(nodes);
    auto timings = now.value("timings", Json::object());
    if (opt.json) {
        std::cout << Json{{"schema", "cx-why/1"},
                     {"question", opt.arg},
                     {"hasBaseline", compare},
                     {"units", units},
                     {"timings", timings},
                     {"causes", causes},
                     {"links", links},
                     {"cacheMisses", misses},
                     {"criticalPath", critical},
                     {"compileWorkUs", busy},
                     {"waits",
                      {{"measuredUnits", measured},
                       {"sumQueueUs", queue},
                       {"sumDependencyUs", blocked}}}}
                    .dump(2)
             << "\n";
        return;
    }
    if (opt.arg == "slow") {
        std::cout << "Build " << timings.value("buildUs", 0LL) << " us, measured critical path "
             << critical.at("microseconds").dump() << " us, " << misses.size() << " cache misses, "
             << queue << " us total ready-queue wait\n";
        for (auto &node : critical.at("nodes"))
            std::cout << "  -> " << node.at("id").get<string>() << "  " << node.at("microseconds").dump()
                 << " us\n";
    }
    for (auto &u : units) {
        auto &cause = u.at("cause");
        std::cout << u.at("microseconds").dump() << " us  " << u.at("label").get<string>() << "  "
             << u.at("reason").get<string>();
        if (opt.arg == "rebuild") {
            std::cout << " (" << join(cause.at("changed").get<Strings>(), ", ") << ")";
            if (!cause.at("upstream").empty())
                std::cout << " <- " << join(cause.at("upstream").get<Strings>(), ", ");
        }
        std::cout << "\n";
    }
    for (auto &[id, link] : links.items())
        std::cout << link.at("microseconds").dump() << " us  link/" << id << "  "
             << link.value("status", "unknown") << "\n";
}
} // namespace cx
