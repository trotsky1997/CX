// SPDX-License-Identifier: Apache-2.0
#include "native_capnp_workflow.hpp"
#include "native_capnp_generation.hpp"
#include <set>
#include <variant>
namespace cx {
namespace {
string text(const Json& value, const char* name, bool required = false) {
    if (!value.contains(name)) { if (required) fail("native_capnp_generation", string("capnp.") + name + " is required"); return {}; }
    if (!value.at(name).is_string() || value.at(name).get_ref<const string&>().find('\0') != string::npos)
        fail("native_capnp_generation", string("capnp.") + name + " must be a string without NUL");
    const auto result = value.at(name).get<string>();
    if (required && result.empty()) fail("native_capnp_generation", string("capnp.") + name + " must not be empty");
    return result;
}
Path relative(const string& spelling) {
    const auto value = path(spelling);
    if (value.empty() || value.is_absolute() || value.has_root_name() || value.has_root_directory() || spelling.find("://") != string::npos)
        fail("native_capnp_generation", "schema identities must be local paths relative to the generator root");
    for (const auto& part : value.lexically_normal()) if (part == "..") fail("native_capnp_generation", "schema identity cannot escape the generator root");
    return value.lexically_normal();
}
}
Json builtin_capnp_files(const Path& directory, const Json& specification) {
    if (!specification.is_object()) fail("native_capnp_generation", "capnp must be an explicit schema generation object");
    const auto root = fs::canonical(directory);
    NativeCapnpGenerationOptions selected;
    selected.input = u8(relative(text(specification, "input", true)));
    selected.stem = text(specification, "stem", true); selected.configuration = text(specification, "configuration");
    selected.cpp_namespace = text(specification, "namespace", true); selected.module_name = text(specification, "module");
    const auto mode = text(specification, "mode");
    if (!mode.empty() && mode != "standalone" && mode != "bound") fail("native_capnp_generation", "capnp.mode must be standalone or bound");
    if (mode == "bound") selected.module_mode = model::capnp::schema::ModuleCodegenMode::bound;
    if (specification.contains("header") && !specification.at("header").is_boolean()) fail("native_capnp_generation", "capnp.header must be boolean");
    selected.emit_header = specification.value("header", true);
    std::set<string> observed;
    std::size_t total = 0;
    const auto load = [&](const string& identity) {
        const auto file = root / relative(identity);
        std::error_code error; const auto actual = fs::canonical(file, error);
        if (error || !inside(root, actual) || !fs::is_regular_file(actual)) fail("native_capnp_generation", "schema input must be an existing local file inside the generator root: " + u8(file));
        const auto bytes = fs::file_size(actual, error);
        if (error || bytes > 8u*1024u*1024u) fail("native_capnp_generation", "schema input must be at most 8 MiB: " + u8(file));
        if (observed.insert(identity).second) {
            if (observed.size() > 512 || bytes > 16u*1024u*1024u-total) fail("native_capnp_generation", "schema import graph exceeds the local input budget");
            total += static_cast<std::size_t>(bytes);
        }
        return read(actual);
    };
    const auto source = load(selected.input);
    const model::capnp::schema::ImportSourceLoader loader = [&](std::string_view key, std::string_view containing)
        -> std::expected<model::capnp::schema::ImportSource, model::capnp::schema::Error> {
        const auto spelling = string(key); const auto imported = path(spelling);
        if (imported.is_absolute() || imported.has_root_name() || imported.has_root_directory() || spelling.find("://") != string::npos || spelling.find('\0') != string::npos)
            fail("native_capnp_generation", "schema imports must be explicit relative local paths");
        const auto identity = u8(relative(u8(path(string(containing)).parent_path() / imported)));
        return model::capnp::schema::ImportSource{identity, load(identity)};
    };
    const auto generated = plan_native_capnp_generation(selected, source, loader);
    if (!generated) {
        std::visit([&](const auto& reason) {
            internal::Failure failure("native_capnp_generation", reason.message);
            Json at{{"code", failure.code}, {"field", "native.generators.actions[].capnp.input"}, {"input", selected.input},
                {"file", nullptr}, {"locationKnown", false}, {"message", reason.message}};
            if constexpr (requires { reason.location.line; reason.location.column; }) {
                Json reported{{"line", reason.location.line}, {"column", reason.location.column}};
                bool positioned = reason.location.line > 1 || reason.location.column > 1;
                if constexpr (requires { reason.location.offset; }) { reported["offset"] = reason.location.offset; positioned = positioned || reason.location.offset != 0; }
                at["reportedLocation"] = reported;
                if (observed.size() == 1 && positioned) {
                    at["file"] = u8(root / path(selected.input)); at["locationKnown"] = true;
                    for (const auto& [key, value] : reported.items()) at[key] = value;
                }
            }
            failure.diagnostics = Json::array({std::move(at)}); throw failure;
        }, generated.error());
    }
    Json files = Json::object(), outputs = Json::array(); std::size_t output_bytes = 0;
    for (const auto& file : generated->outputs) {
        relative(file.record.path);
        if (file.source.size() > 16u*1024u*1024u-output_bytes) fail("native_capnp_generation", "generated source exceeds the output byte budget");
        output_bytes += file.source.size();
        files[file.record.path] = {{"source", file.source}, {"sourceIdentity", file.record.source_identity}, {"dependencies", file.record.dependencies}};
        outputs.push_back(file.record.path);
    }
    return {{"format", "cx-native-capnp-generation/1"}, {"input", generated->source_identity}, {"inputs", generated->inputs},
        {"outputs", outputs}, {"files", std::move(files)}, {"configuration", generated->configuration}, {"materialized", false}};
}
}
