// SPDX-License-Identifier: Apache-2.0
#include "cps_link_usage_split.hpp"

#include <algorithm>

namespace cx::cps {
namespace {

Error invalid_selection(string message, const Path& source = {}) {
    return {"cps-link-usage-split", std::move(message), source};
}

void append_values(Strings& destination, const Strings& source, bool unique) {
    for (const auto& value : source) {
        if (!unique || std::find(destination.begin(), destination.end(), value) == destination.end())
            destination.push_back(value);
    }
}

// Match resolve()'s field-specific ordering and deduplication rules.
void append_usage(Usage& destination, const Usage& source) {
    append_values(destination.includes, source.includes, true);
    append_values(destination.embeds, source.embeds, true);
    append_values(destination.definitions, source.definitions, true);
    append_values(destination.compile_flags, source.compile_flags, false);
    append_values(destination.compile_features, source.compile_features, true);
    append_values(destination.module_metadata, source.module_metadata, true);
    append_values(destination.link_libraries, source.link_libraries, false);
    append_values(destination.link_flags, source.link_flags, false);
    append_values(destination.link_features, source.link_features, true);
    append_values(destination.link_languages, source.link_languages, true);
    append_values(destination.runtime_files, source.runtime_files, true);
    append_values(destination.tools, source.tools, true);
}

Usage enabled_usage(const Usage& source, bool compile, bool link, bool runtime) {
    Usage result;
    if (compile) {
        result.includes = source.includes;
        result.embeds = source.embeds;
        result.definitions = source.definitions;
        result.compile_flags = source.compile_flags;
        result.compile_features = source.compile_features;
        result.module_metadata = source.module_metadata;
    }
    if (link) {
        result.link_libraries = source.link_libraries;
        result.link_flags = source.link_flags;
        result.link_features = source.link_features;
        result.link_languages = source.link_languages;
    }
    if (runtime) {
        result.runtime_files = source.runtime_files;
        result.tools = source.tools;
    }
    return result;
}

Result<string> string_field(const Json& node, const char* field) {
    const auto it = node.find(field);
    if (it == node.end() || !it->is_string())
        return std::unexpected(invalid_selection(string("selected node requires string field ") + field));
    return it->get<string>();
}

Result<bool> mode_field(const Json& node, const char* field) {
    const auto it = node.find(field);
    if (it == node.end() || !it->is_boolean())
        return std::unexpected(invalid_selection(string("selected node requires boolean field ") + field));
    return it->get<bool>();
}

} // namespace

Result<LinkUsageSplit> split_link_usage(const std::vector<Package>& packages,
                                       const Resolution& resolution,
                                       const ResolveOptions& options) {
    if (!resolution.selected.is_array())
        return std::unexpected(invalid_selection("selected must be an array"));
    if (!options.target.is_object())
        return std::unexpected(invalid_selection("target must be an object"));
    const auto kernel = options.target.find("kernel");
    if (kernel != options.target.end() && !kernel->is_string() && !kernel->is_null())
        return std::unexpected(invalid_selection("target kernel must be a string"));
    const bool windows = kernel != options.target.end() && kernel->is_string() &&
                         kernel->get<string>() == "windows";
    LinkUsageSplit result;
    for (const auto& node : resolution.selected) {
        if (!node.is_object())
            return std::unexpected(invalid_selection("selected node must be an object"));
        auto package_name = string_field(node, "package");
        if (!package_name) return std::unexpected(package_name.error());
        auto descriptor = string_field(node, "descriptor");
        if (!descriptor) return std::unexpected(descriptor.error());
        auto version = string_field(node, "version");
        if (!version) return std::unexpected(version.error());
        auto component = string_field(node, "component");
        if (!component) return std::unexpected(component.error());
        auto configuration = string_field(node, "configuration");
        if (!configuration) return std::unexpected(configuration.error());
        auto name = string_field(node, "name");
        if (!name) return std::unexpected(name.error());
        auto compile = mode_field(node, "compile");
        if (!compile) return std::unexpected(compile.error());
        auto link = mode_field(node, "link");
        if (!link) return std::unexpected(link.error());
        auto runtime = mode_field(node, "runtime");
        if (!runtime) return std::unexpected(runtime.error());
        const auto attributes = node.find("attributes");
        if (attributes == node.end() || !attributes->is_object())
            return std::unexpected(invalid_selection("selected node requires attributes"));

        const Package* package = nullptr;
        for (const auto& candidate : packages) {
            if (candidate.name == *package_name && candidate.version == *version &&
                u8(candidate.descriptor) == *descriptor) {
                package = &candidate;
                break;
            }
        }
        if (!package)
            return std::unexpected(invalid_selection("selected package is absent: " + *package_name));
        if (*name != *package_name + ":" + *component)
            return std::unexpected(invalid_selection("selected component name is inconsistent", package->descriptor));

        // The resolver supplies the selected attributes, including configuration
        // overrides. Do not select again or infer paths from artifact names.
        SelectedComponent selected{*component, *configuration, *attributes};
        auto usage = component_usage(*package, selected, options.language, windows);
        if (!usage) return std::unexpected(usage.error());
        LinkUsageEntry entry{*name, *configuration, *compile, *link, *runtime,
                             enabled_usage(*usage, *compile, *link, *runtime)};
        append_usage(result.ordered_usage, entry.usage);
        // A node reached by public compile requirements is public even when
        // another path also reaches it through a link-only requirement.
        append_usage(*compile ? result.public_usage : result.private_usage, entry.usage);
        result.entries.push_back(std::move(entry));
    }
    return result;
}

Result<LinkUsageSplit> resolve_link_usage_split(const std::vector<Package>& packages,
                                                const Strings& requested_components,
                                                const ResolveOptions& options) {
    auto resolution = resolve(packages, requested_components, options);
    if (!resolution) return std::unexpected(resolution.error());
    return split_link_usage(packages, *resolution, options);
}

} // namespace cx::cps
