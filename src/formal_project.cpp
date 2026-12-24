// SPDX-License-Identifier: Apache-2.0
#include "formal_project.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

namespace cx::formal {
namespace {
namespace disk = std::filesystem;
[[noreturn]] void invalid(const string& message) {
    throw std::runtime_error("cx-formal: " + message);
}
string relative_path(string value) {
    std::replace(value.begin(), value.end(), '\\', '/');
    if (value.empty() || value.front() == '/' || value.back() == '/' ||
        value.find_first_of(":\r\n") != string::npos || value.find('\0') != string::npos)
        invalid("expected a relative local path");
    std::size_t start = 0;
    while (start < value.size()) {
        auto end = value.find('/', start);
        auto part = value.substr(start, end == string::npos ? end : end - start);
        if (part.empty() || part == "." || part == "..") invalid("invalid path component: " + value);
        if (end == string::npos) break;
        start = end + 1;
    }
    return value;
}
bool identifier(const string& name) {
    if (name.empty()) return false;
    bool first = true;
    for (unsigned char c : name) {
        if (c == '.') {
            if (first) return false;
            first = true;
        } else {
            bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
            if (!letter && (first || !((c >= '0' && c <= '9') || c == '\''))) return false;
            first = false;
        }
    }
    return !first;
}
void keys(const Json& obj, const std::set<string>& allowed) {
    if (!obj.is_object()) invalid("expected an object");
    for (auto it = obj.begin(); it != obj.end(); ++it)
        if (!allowed.contains(it.key())) invalid("unknown field: " + it.key());
}
string text_value(const Json& value, const string& field) {
    if (!value.is_string() || value.get_ref<const string&>().empty()) invalid("expected string: " + field);
    return value.get<string>();
}
Strings names(const Json& value, const string& field) {
    if (!value.is_array()) invalid("expected array: " + field);
    Strings result;
    std::set<string> seen;
    for (const auto& item : value) {
        auto name = text_value(item, field);
        if (!identifier(name) || !seen.insert(name).second) invalid("invalid or duplicate name: " + name);
        result.push_back(name);
    }
    std::sort(result.begin(), result.end());
    return result;
}
Path checked_descriptor(const Path& descriptor) {
    auto spelling = u8(descriptor);
    if (spelling.empty() || spelling.find('\0') != string::npos || spelling.starts_with("//") || spelling.starts_with("\\\\"))
        invalid("expected a local descriptor path");
    return disk::absolute(descriptor).lexically_normal();
}
}

Path resolve(const Project& project, const string& relative) {
    auto root = disk::weakly_canonical(checked_descriptor(project.descriptor).parent_path());
    auto result = disk::weakly_canonical(root / Path(relative_path(relative)));
    auto it = result.begin();
    for (auto part = root.begin(); part != root.end(); ++part, ++it)
        if (it == result.end() || *it != *part) invalid("path escapes project: " + relative);
    return result;
}

Project parse(const string& source, const Path& descriptor) {
    // JSON objects normally discard repeated keys. Detect them during parsing.
    std::vector<std::set<string>> objects;
    auto callback = [&objects](int, Json::parse_event_t event, Json& value) {
        if (event == Json::parse_event_t::object_start) objects.emplace_back();
        else if (event == Json::parse_event_t::key) {
            if (!objects.back().insert(value.get<string>()).second) invalid("duplicate JSON key: " + value.get<string>());
        } else if (event == Json::parse_event_t::object_end) objects.pop_back();
        return true;
    };
    Json doc;
    try { doc = Json::parse(source, callback); }
    catch (const Json::exception& e) { invalid(string("invalid JSON: ") + e.what()); }
    keys(doc, {"schema", "roots", "modules", "toolchain", "theorems", "axioms"});
    if (!doc.contains("schema") || doc["schema"] != "cx-formal/1") invalid("unsupported or missing schema");
    if (!doc.contains("roots") || !doc["roots"].is_array() || doc["roots"].empty()) invalid("roots must be a nonempty array");
    if (!doc.contains("modules") || !doc["modules"].is_object() || doc["modules"].empty()) invalid("modules must be a nonempty object");
    Project project;
    project.descriptor = checked_descriptor(descriptor);
    std::set<string> roots, files;
    for (const auto& item : doc["roots"]) {
        auto root = relative_path(text_value(item, "roots"));
        if (!roots.insert(root).second) invalid("duplicate root: " + root);
        resolve(project, root);
        project.roots.push_back(root);
    }
    std::sort(project.roots.begin(), project.roots.end());
    for (auto it = doc["modules"].begin(); it != doc["modules"].end(); ++it) {
        if (!identifier(it.key())) invalid("invalid module name: " + it.key());
        auto file = relative_path(text_value(it.value(), "modules"));
        if (!file.ends_with(".lean") || !files.insert(file).second) invalid("invalid or duplicate module file: " + file);
        bool covered = false;
        for (const auto& root : project.roots)
            if (file.starts_with(root + "/")) covered = true;
        // A root may also designate a single Lean source file.
        if (roots.contains(file)) covered = true;
        if (!covered) invalid("module outside proof roots: " + file);
        resolve(project, file);
        project.modules.emplace(it.key(), file);
    }
    if (doc.contains("toolchain")) {
        const auto& tools = doc["toolchain"];
        keys(tools, {"lean", "lake"});
        if (tools.contains("lean")) project.toolchain.lean = relative_path(text_value(tools["lean"], "lean"));
        if (tools.contains("lake")) project.toolchain.lake = relative_path(text_value(tools["lake"], "lake"));
        if (!project.toolchain.lean.empty()) resolve(project, project.toolchain.lean);
        if (!project.toolchain.lake.empty()) resolve(project, project.toolchain.lake);
    }
    if (doc.contains("theorems")) project.theorems = names(doc["theorems"], "theorems");
    if (doc.contains("axioms")) project.axioms = names(doc["axioms"], "axioms");
    std::set<string> theorems(project.theorems.begin(), project.theorems.end());
    for (const auto& axiom : project.axioms)
        if (theorems.contains(axiom)) invalid("name declared as both theorem and axiom: " + axiom);
    return project;
}

Project load(const Path& descriptor) {
    auto file = checked_descriptor(descriptor);
    std::ifstream input(file, std::ios::binary);
    if (!input) invalid("cannot open descriptor: " + u8(file));
    string source((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (input.bad()) invalid("cannot read descriptor: " + u8(file));
    return parse(source, file);
}

Json describe(const Project& project) {
    Json modules = Json::object(), tools = Json::object();
    for (const auto& [name, file] : project.modules) modules[name] = file;
    if (!project.toolchain.lean.empty()) tools["lean"] = project.toolchain.lean;
    if (!project.toolchain.lake.empty()) tools["lake"] = project.toolchain.lake;
    Json result = {{"schema", "cx-formal/1"}, {"roots", project.roots}, {"modules", modules},
                   {"theorems", project.theorems}, {"axioms", project.axioms}};
    if (!tools.empty()) result["toolchain"] = std::move(tools);
    return result;
}
string canonical(const Project& project) {
    // Reparse to enforce the same invariants for manually constructed projects.
    auto normalized = parse(describe(project).dump(), project.descriptor);
    return describe(normalized).dump(2) + "\n";
}

std::map<string, string> initial_files(const Path& directory, const string& toolchain) {
    if (toolchain.empty() || toolchain.find_first_of("\r\n") != string::npos ||
        toolchain.find('\0') != string::npos ||
        std::any_of(toolchain.begin(), toolchain.end(), [](unsigned char c) { return std::isspace(c); }))
        invalid("expected a single nonempty Lean toolchain identifier");
    auto descriptor = checked_descriptor(directory / "cx-formal.json");
    std::map<string, string> files = {{"Proofs.lean", "namespace Proofs\n\ntheorem identity (p : Prop) : p → p := fun h => h\n\nend Proofs\n"},
                                      {"lean-toolchain", toolchain + "\n"}};
    Project project;
    project.descriptor = descriptor;
    project.roots = {"Proofs.lean"};
    project.modules = {{"Proofs", "Proofs.lean"}};
    project.theorems = {"Proofs.identity"};
    files["cx-formal.json"] = canonical(project);
    for (const auto& [name, content] : files) {
        std::error_code ec;
        auto status = disk::symlink_status(descriptor.parent_path() / name, ec);
        if (ec && ec != std::errc::no_such_file_or_directory) invalid("cannot inspect destination: " + name);
        if (status.type() != disk::file_type::not_found) invalid("destination already exists: " + name);
    }
    return files;
}
} // namespace cx::formal
