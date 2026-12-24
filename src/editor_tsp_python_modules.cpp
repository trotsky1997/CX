// SPDX-License-Identifier: Apache-2.0
#include "editor_tsp_python_modules.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <cctype>
#include <optional>

namespace cx::editor {
namespace {
[[noreturn]] void invalid(const string& field, const string& message) {
    throw RpcFault(-32602, field + ": " + message, {{"field", field}, {"provider", "explicit-local-python-modules"}});
}
bool remote(const string& value) {
    return value.empty() || value.find('\0') != string::npos || value.starts_with("\\\\") || value.starts_with("//") ||
        (value.find("://") != string::npos && !value.starts_with("file://"));
}
Path local_path(const Session& session, const string& value) {
    if (remote(value)) invalid("python.searchPaths", "only explicit local directories are supported");
    auto result = value.starts_with("file:") ? document_file_path(value) : path(value);
    if (remote(u8(result))) invalid("python.searchPaths", "network/device paths are unsupported");
    if (result.is_relative()) result = session.root / result;
    std::error_code error;
    result = fs::weakly_canonical(fs::absolute(result), error);
    if (error) invalid("python.searchPaths", "cannot resolve the configured local directory");
    return result;
}
bool inside(const Path& root, const Path& candidate) {
    auto part = candidate.begin();
    for (const auto& component : root) {
        if (part == candidate.end()) return false;
#ifdef _WIN32
        auto a = u8(component), b = u8(*part);
        std::transform(a.begin(), a.end(), a.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::transform(b.begin(), b.end(), b.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (a != b) return false;
#else
        if (component != *part) return false;
#endif
        ++part;
    }
    return true;
}
std::vector<Path> search_paths(const Session& session, const string& source_uri) {
    const Json* configured = nullptr;
    if (session.facts.is_object() && session.facts.contains("pythonSearchPaths"))
        configured = editor_document(session.facts.at("pythonSearchPaths"), source_uri);
    if ((!configured || configured->is_null()) && session.configuration.is_object() && session.configuration.contains("python") &&
        session.configuration.at("python").is_object() && session.configuration.at("python").contains("searchPaths"))
        configured = &session.configuration.at("python").at("searchPaths");
    if (!configured || configured->is_null()) return {};
    if (!configured->is_array() || configured->size() > 256) invalid("python.searchPaths", "expected at most 256 explicit directories");
    std::vector<Path> result;
    for (const auto& entry : *configured) {
        if (!entry.is_string() || entry.get_ref<const string&>().size() > 16384) invalid("python.searchPaths", "expected a bounded local directory string");
        auto current = local_path(session, entry.get_ref<const string&>());
        if (std::find(result.begin(), result.end(), current) == result.end()) result.push_back(std::move(current));
    }
    return result;
}
std::optional<Path> file(const Path& root, const Path& candidate) {
    std::error_code error;
    if (!fs::is_regular_file(candidate, error) || error) return std::nullopt;
    auto actual = fs::canonical(candidate, error);
    if (error || !inside(root, actual)) return std::nullopt;
    return actual;
}
std::optional<Path> package(const Path& root, const Path& directory) {
    if (auto stub = file(root, directory / "__init__.pyi")) return stub;
    return file(root, directory / "__init__.py");
}
bool identifier_part(const string& part) {
    if (part.empty() || part.size() > 4096) return false;
    for (std::size_t i = 0; i < part.size(); ++i) {
        const auto c = static_cast<unsigned char>(part[i]);
        if (c >= 128 || c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (i && c >= '0' && c <= '9')) continue;
        return false;
    }
    return true;
}
}
Json python_local_search_paths(const Session& session, const string& source_uri) {
    const auto roots = search_paths(session, source_uri);
    if (roots.empty()) return nullptr;
    Json result = Json::array();
    for (const auto& root : roots) result.push_back(u8(root));
    return result;
}
Json resolve_python_local_import(const Session& session, const string& source_uri, const Json& descriptor) {
    if (!descriptor.is_object() || !descriptor.contains("nameParts") || !descriptor.at("nameParts").is_array() || descriptor.at("nameParts").size() > 256)
        invalid("moduleDescriptor.nameParts", "expected bounded explicit module name parts");
    const auto dots_value = descriptor.contains("leadingDots") && !descriptor.at("leadingDots").is_null() ? descriptor.at("leadingDots") : Json(0);
    if (!dots_value.is_number_integer() || (!dots_value.is_number_unsigned() && dots_value.get<std::int64_t>() < 0) || dots_value.get<std::uint64_t>() > 256)
        invalid("moduleDescriptor.leadingDots", "expected a nonnegative relative-import depth no greater than 256");
    const auto dots = dots_value.get<std::uint64_t>();
    Strings parts;
    for (const auto& part : descriptor.at("nameParts")) {
        if (!part.is_string() || !identifier_part(part.get_ref<const string&>())) invalid("moduleDescriptor.nameParts", "name parts must be local Python identifiers");
        parts.push_back(part.get<string>());
    }
    const auto roots = search_paths(session, source_uri);
    if (roots.empty()) return nullptr;
    std::optional<Path> source;
    if (dots) {
        if (!source_uri.starts_with("file:")) invalid("sourceUri", "relative imports require an explicit local file URI");
        source = local_path(session, source_uri);
    }
    for (const auto& root : roots) {
        Path current = root;
        if (dots) {
            if (!inside(root, *source)) continue;
            current = source->parent_path();
            bool valid = true;
            for (std::uint64_t i = 0; i < dots; ++i) {
                if (!inside(root, current) || current == root || !package(root, current)) { valid = false; break; }
                if (i + 1 < dots) current = current.parent_path();
            }
            if (!valid) continue;
        }
        if (parts.empty()) {
            if (dots) if (auto found = package(root, current)) return document_file_uri(*found);
            continue;
        }
        bool missing_package = false;
        for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
            current /= path(parts[i]);
            if (!package(root, current)) { missing_package = true; break; }
        }
        if (missing_package) continue;
        const auto target = current / path(parts.back());
        if (auto found = package(root, target)) return document_file_uri(*found);
        if (auto found = file(root, path(u8(target) + ".pyi"))) return document_file_uri(*found);
        if (auto found = file(root, path(u8(target) + ".py"))) return document_file_uri(*found);
    }
    return nullptr;
}
}
