// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"
#include "cps_version_expression.hpp"
#include "cps_conditional_usage.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <set>
#include <tuple>

namespace cx::cps {
namespace {
enum Mode : unsigned { compile = 1, link = 2, runtime = 4, all = 7 };
Error error(string code, string message, const Path& source = {}) {
    return {std::move(code), std::move(message), source};
}

Result<Strings> references(const Json& object, const char* field, const Path& source) {
    const auto entry = object.find(field);
    if (entry == object.end() || entry->is_null()) return Strings{};
    if (!entry->is_array()) return std::unexpected(error("cps-requires", string(field) + " must be an array", source));
    Strings result;
    for (const auto& value : *entry) {
        if (!value.is_string()) return std::unexpected(error("cps-requires", string(field) + " requires strings", source));
        result.push_back(value.get<string>());
    }
    return result;
}

void extend(Strings& target, const Strings& source, bool unique = false) {
    for (const auto& item : source)
        if (!unique || std::find(target.begin(), target.end(), item) == target.end()) target.push_back(item);
}
void merge_usage(Usage& target, const Usage& source, unsigned mode) {
    if (mode & compile) {
        extend(target.includes, source.includes, true);
        extend(target.embeds, source.embeds, true);
        extend(target.definitions, source.definitions, true);
        extend(target.compile_flags, source.compile_flags);
        extend(target.compile_features, source.compile_features, true);
        extend(target.module_metadata, source.module_metadata, true);
        extend(target.tools, source.tools, true);
    }
    if (mode & link) {
        extend(target.link_libraries, source.link_libraries);
        extend(target.link_flags, source.link_flags);
        extend(target.link_features, source.link_features, true);
        extend(target.link_languages, source.link_languages, true);
    }
    if (mode & runtime) {
        extend(target.runtime_files, source.runtime_files, true);
        extend(target.tools, source.tools, true);
    }
}

struct Vertex {
    const Package* package;
    SelectedComponent component;
    unsigned modes = 0;
    std::set<std::size_t> edges;
};
} // namespace

Result<Resolution> resolve(const std::vector<Package>& packages, const Strings& requested,
                            const ResolveOptions& options) {
    if (packages.size() > options.limits.max_packages)
        return std::unexpected(error("cps-limit", "package count exceeds resolve budget"));
    std::map<string, std::vector<const Package*>> candidates;
    for (const auto& package : packages) candidates[package.name].push_back(&package);
    std::map<string, const Package*> selected_packages;
    ModelWork work;
    const auto budget = std::min(options.limits.max_edges, std::size_t{65536});
    const auto depth_budget = std::min(options.limits.max_depth, std::size_t{64});
    if (requested.empty() || requested.size() > budget || options.preferences.size() > budget)
        return std::unexpected(error("cps-limit", "component request or preference count exceeds resolve budget"));
    if (options.language != "c" && options.language != "cpp" && options.language != "fortran")
        return std::unexpected(error("cps-language", "unsupported CPS consumer language: " + options.language));
    // One metadata observation per supplied package per invocation, not a
    // platform probe or inferred host/runtime capability.
    std::map<std::size_t, Result<bool>> platforms;
    using SelectionKey = std::tuple<std::size_t,string,string>;
    std::map<SelectionKey, Result<SelectedComponent>> selections;
    auto select = [&](const Package& package, const string& name, const string& config)
            -> Result<const SelectedComponent*> {
        if (work.component_selections + work.component_selection_reuses >= budget)
            return std::unexpected(error("cps-limit", "component selection work exceeds resolve budget", package.descriptor));
        SelectionKey key{static_cast<std::size_t>(&package-packages.data()), name, config};
        auto found=selections.find(key);
        if (found == selections.end()) {
            ++work.component_selections;
            found=selections.emplace(std::move(key), select_component(package,name,options.preferences,config)).first;
        } else ++work.component_selection_reuses;
        if (!found->second) return std::unexpected(found->second.error());
        return &*found->second;
    };
    auto platform = [&](const Package& package) -> Result<bool> {
        auto key=static_cast<std::size_t>(&package-packages.data());
        auto found=platforms.find(key);
        if (found==platforms.end()) {
            ++work.platform_checks;
            found=platforms.emplace(key,platform_matches(package.platform,options.target)).first;
        } else ++work.platform_reuses;
        if (!found->second) {
            auto diagnostic=found->second.error();
            diagnostic.source=package.descriptor;
            return std::unexpected(std::move(diagnostic));
        }
        return *found->second;
    };

    auto choose = [&](const ComponentRef& reference, const Package* requester) -> Result<const Package*> {
        const auto& name = reference.package;
        Json requirement = Json::object();
        if (requester && requester->name != name) {
            if (!requester->requirements.contains(name))
                return std::unexpected(error("cps-requires", "undeclared package requirement: " + name, requester->descriptor));
            const auto& entry = requester->requirements.at(name);
            if (!entry.is_null()) {
                if (!entry.is_object())
                    return std::unexpected(error("cps-requires", "package requirement must be an object or null", requester->descriptor));
                requirement = entry;
            }
        }
        string version;
        if (requirement.contains("version") && !requirement.at("version").is_null()) {
            if (!requirement.at("version").is_string())
                return std::unexpected(error("cps-requires", "required version must be a string"));
            version = requirement.at("version").get<string>();
        }
        auto names = references(requirement, "components", requester ? requester->descriptor : Path{});
        if (!names) return std::unexpected(names.error());
        // Empty mismatch means compatible; evaluation errors remain distinct
        // from an ordinary unsatisfied constraint.
        auto mismatch = [&](const Package& package) -> Result<string> {
            auto match = platform(package);
            if (!match) return std::unexpected(match.error());
            if (!*match) return string("target platform does not match");
            auto version_ok = version_requirement_matches(package, version);
            if (!version_ok) return std::unexpected(version_ok.error());
            if (!*version_ok) return "version requirement '" + version + "' is not satisfied";
            for (const auto& component : *names)
                if (!package.components.contains(component)) return "required component '" + component + "' is missing";
            return string{};
        };
        if (const auto prior = selected_packages.find(name); prior != selected_packages.end()) {
            auto reason = mismatch(*prior->second);
            if (!reason) return std::unexpected(reason.error());
            if (!reason->empty()) {
                const auto& chosen = *prior->second;
                string message = "selected package " + name +
                    (chosen.version.empty() ? string(" (unversioned)") : "@" + chosen.version) +
                    " does not satisfy another requirement";
                if (requester) message += " from " + requester->name;
                return std::unexpected(error("cps-conflict", message + ": " + *reason, chosen.descriptor));
            }
            return prior->second;
        }
        const auto found = candidates.find(name);
        if (found == candidates.end()) return std::unexpected(error("cps-missing-package", "package not supplied: " + name));
        std::optional<Error> missing_component;
        for (const auto* candidate : found->second) {
            auto reason = mismatch(*candidate);
            if (!reason) return std::unexpected(reason.error());
            if (reason->empty()) {
                // Component/configuration eligibility applies to both an
                // explicit request and the descriptor's default component set.
                const auto requested_components = reference.component.empty()
                    ? candidate->default_components : Strings{reference.component};
                if (requested_components.empty()) {
                    if (!missing_component)
                        missing_component = error("cps-component", "package has no default components", candidate->descriptor);
                    continue;
                }
                bool available = true;
                for (const auto& requested_component : requested_components) {
                    auto component = select(*candidate, requested_component, reference.configuration);
                    if (!component) {
                        const auto& diagnostic = component.error();
                        // A declared default component that does not exist is
                        // malformed, not merely an unavailable request.
                        if ((diagnostic.code != "component-not-found" || reference.component.empty()) &&
                            diagnostic.code != "configuration-not-found")
                            return std::unexpected(diagnostic);
                        if (!missing_component) missing_component = diagnostic;
                        available = false;
                    }
                }
                if (!available) continue;
                selected_packages.emplace(name, candidate);
                return candidate;
            }
        }
        if (missing_component) return std::unexpected(*missing_component);
        return std::unexpected(error("cps-missing-package", "no compatible CPS package supplied: " + name));
    };

    std::vector<Vertex> nodes;
    std::map<std::tuple<string, string, string>, std::size_t> index;
    std::vector<std::size_t> active;
    using Ids = std::vector<std::size_t>;
    std::function<Result<Ids>(const ComponentRef&, const Package*, unsigned, std::size_t)> visit;
    visit = [&](const ComponentRef& reference, const Package* requester,
                unsigned modes, std::size_t depth) -> Result<Ids> {
        if (depth > depth_budget)
            return std::unexpected(error("cps-limit", "component dependency depth exceeded"));
        if (work.reference_visits >= budget)
            return std::unexpected(error("cps-limit", "component reference visits exceed resolve budget"));
        ++work.reference_visits;
        auto package_result = choose(reference, requester);
        if (!package_result) return std::unexpected(package_result.error());
        const Package* package = *package_result;
        const auto names = reference.component.empty() ? package->default_components : Strings{reference.component};
        if (names.empty()) return std::unexpected(error("cps-component", "package has no default components", package->descriptor));
        Ids result;
        for (const auto& name : names) {
            auto selected = select(*package, name, reference.configuration);
            if (!selected) return std::unexpected(selected.error());
            const auto key = std::make_tuple(package->name, name, (*selected)->configuration);
            auto [position, new_node] = index.emplace(key, nodes.size());
            const auto id = position->second;
            if (new_node) {
                if (nodes.size() >= options.limits.max_components)
                    return std::unexpected(error("cps-limit", "component count exceeds resolve budget"));
                auto attributes=conditional_usage(*package,**selected,options);
                if(!attributes) return std::unexpected(attributes.error());
                nodes.push_back({package, std::move(*attributes), 0, {}});
            }
            if (const auto cycle = std::find(active.begin(), active.end(), id); cycle != active.end()) {
                const auto coordinate = [&](std::size_t node_id) {
                    const auto& node = nodes[node_id];
                    return node.package->name + ":" + node.component.name +
                        (node.component.configuration.empty() ? string{} : "@" + node.component.configuration);
                };
                string message = "component dependency cycle: ";
                for (auto it = cycle; it != active.end(); ++it)
                    message += coordinate(*it) + " -> ";
                message += coordinate(id);
                return std::unexpected(error("cps-cycle", std::move(message), package->descriptor));
            }
            result.push_back(id);
            const auto additional = modes & ~nodes[id].modes;
            if (!additional) continue;
            nodes[id].modes |= additional;
            active.push_back(id);
            const auto attributes = nodes[id].component.attributes;
            const auto configuration = nodes[id].component.configuration;
            struct Edge { const char* field; unsigned child; };
            for (const auto& edge : {
                    Edge{"requires", additional},
                    Edge{"compile_requires", additional & compile},
                    Edge{"link_requires", (additional & link) ? unsigned(link | runtime) : 0u},
                    Edge{"dyld_requires", (additional & (link | runtime)) ? unsigned(runtime) : 0u}}) {
                if (!edge.child) continue;
                auto deps = references(attributes, edge.field, package->descriptor);
                if (!deps) return std::unexpected(deps.error());
                for (const auto& spelling : *deps) {
                    auto ref = parse_component(spelling, package->name, configuration);
                    if (!ref) return std::unexpected(ref.error());
                    auto ids = visit(*ref, package, edge.child, depth + 1);
                    if (!ids) return std::unexpected(ids.error());
                    for (auto child : *ids) {
                        auto& outgoing = nodes[id].edges;
                        if (outgoing.insert(child).second) {
                            if (work.dependency_edges >= budget)
                                return std::unexpected(error("cps-limit", "component dependency edges exceed resolve budget"));
                            ++work.dependency_edges;
                        }
                    }
                }
            }
            active.pop_back();
        }
        return result;
    };

    for (const auto& spelling : requested) {
        auto reference = parse_component(spelling);
        if (!reference) return std::unexpected(reference.error());
        auto ids = visit(*reference, nullptr, all, 0);
        if (!ids) return std::unexpected(ids.error());
    }

    // Requesters precede their dependencies in native static link order.
    std::vector<std::size_t> incoming(nodes.size(), 0);
    for (const auto& node : nodes) for (auto dependency : node.edges) ++incoming[dependency];
    std::set<std::size_t> ready;
    for (std::size_t id = 0; id < nodes.size(); ++id) if (!incoming[id]) ready.insert(id);
    Resolution result;
    string kernel;
    const auto kernel_it = options.target.find("kernel");
    if (kernel_it != options.target.end() && kernel_it->is_string()) kernel = kernel_it->get<string>();
    std::transform(kernel.begin(),kernel.end(),kernel.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    const bool windows = kernel == "windows";
    while (!ready.empty()) {
        const auto id = *ready.begin();
        ready.erase(ready.begin());
        const auto& node = nodes[id];
        auto usage = component_usage(*node.package, node.component, options.language, windows);
        if (!usage) return std::unexpected(usage.error());
        merge_usage(result.usage, *usage, node.modes);
        result.selected.push_back({
            {"package", node.package->name}, {"name", node.package->name + ":" + node.component.name},
            {"version", node.package->version}, {"descriptor", u8(node.package->descriptor)},
            {"component", node.component.name}, {"configuration", node.component.configuration},
            {"attributes", node.component.attributes}, {"compile", bool(node.modes & compile)},
            {"link", bool(node.modes & link)}, {"runtime", bool(node.modes & runtime)}
        });
        for (auto dependency : node.edges) if (!--incoming[dependency]) ready.insert(dependency);
    }
    if (result.selected.size() != nodes.size())
        return std::unexpected(error("cps-cycle", "component dependency cycle"));
    result.work=work;
    return result;
}

} // namespace cx::cps
