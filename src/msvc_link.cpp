// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include "msvc_resource_dependencies.hpp"
#include "msvc_response_import.hpp"
#include "msvc_import_library_plan.hpp"
#include "msvc_manifest_inputs_plan.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace cx::msvc {
namespace {

using std::string;
using std::string_view;

[[noreturn]] void bad(const string& message) {
    fail("msvc_link_invalid", message);
}

bool has_control_or_quote(string_view value) {
    for (unsigned char c : value) {
        if (c < 0x20 || c == 0x7f || c == '"' || c == '\'') return true;
    }
    return false;
}

string checked_text(const Json& value, const string& label, bool allow_empty = false) {
    if (!value.is_string()) bad(label + " must be a string");
    string result = value.get<string>();
    if ((!allow_empty && result.empty()) || has_control_or_quote(result)) {
        bad(label + " is empty or contains a control/quote character");
    }
    return result;
}

Path checked_path(const Json& value, const string& label) {
    string text = checked_text(value, label);
    Path p = path(text);
    if (p.empty() || p.filename().empty()) bad(label + " must name a file");
    for (const auto& part : p) {
        if (part == "..") bad(label + " may not contain parent traversal");
    }
    return p.lexically_normal();
}

string directory_of(const Path& file, const string& label) {
    Path parent = file.parent_path();
    if (parent.empty()) parent = Path(".");
    parent = parent.lexically_normal();
    string result = u8(parent);
    if (result.empty() || has_control_or_quote(result)) bad(label + " has an unsafe directory");
    return result;
}

bool ends_with_ci(const string& s, string_view suffix) {
    if (s.size() < suffix.size()) return false;
    auto a = s.end() - static_cast<std::ptrdiff_t>(suffix.size());
    return std::equal(a, s.end(), suffix.begin(), [](unsigned char x, unsigned char y) {
        return static_cast<unsigned char>(std::tolower(x)) == static_cast<unsigned char>(std::tolower(y));
    });
}

string lower_ascii(string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

void append_unique_input(Json& inputs, std::set<string>& seen, const string& item) {
    if (seen.insert(lower_ascii(item)).second) inputs.push_back(item);
}

Json make_action(const string& kind, const string& program, Json arguments,
                 const string& directory, const Json& environment,
                 Json inputs, Json outputs) {
    return Json{{"format", "cx-msvc-action/1"}, {"kind", kind}, {"program", program},
                {"arguments", std::move(arguments)}, {"directory", directory},
                {"environment", environment}, {"inputs", std::move(inputs)},
                {"outputs", std::move(outputs)}};
}

Json string_array(const Json& value, const string& label) {
    if (!value.is_array()) bad(label + " must be an array");
    Json result = Json::array();
    for (const auto& item : value) result.push_back(checked_text(item, label + " entry"));
    return result;
}

void add_output(const Path& output, std::set<string>& outputs) {
    string normalized = lower_ascii(u8(output.lexically_normal()));
    if (!outputs.insert(normalized).second) bad("duplicate output path: " + u8(output));
}

} // namespace

Json link_actions(const Json& toolchain, const Json& target) {
    if (!toolchain.is_object() || !target.is_object()) bad("toolchain and target must be objects");
    if (toolchain.value("format", string{}) != "cx-msvc-toolchain/1" ||
        toolchain.value("family", string{}) != "msvc") bad("unsupported MSVC toolchain descriptor");
    if (!toolchain.contains("tools") || !toolchain.at("tools").is_object() ||
        !toolchain.contains("environment") || !toolchain.at("environment").is_object())
        bad("toolchain requires tools and an explicit child environment");
    if (target.value("family", string("msvc")) != "msvc") bad("a foreign backend target cannot use MSVC link actions");
    const string kind = checked_text(target.value("kind", Json()), "target.kind");
    if (kind != "app" && kind != "static" && kind != "shared") bad("unsupported target kind: " + kind);
    const auto raw_directory = path(target.value("directory", string(".")));
    const Path directory_path = fs::absolute(raw_directory).lexically_normal();
    const string directory = u8(directory_path);
    auto file = [&](const Json& value, const string& label) {
        auto result = checked_path(value, label);
        return (result.is_absolute() ? result : directory_path / result).lexically_normal();
    };
    const Path output = file(target.value("output", Json()), "target.output");
    if (!ends_with_ci(u8(output), kind == "app" ? ".exe" : kind == "shared" ? ".dll" : ".lib"))
        bad("target output extension does not match the declared MSVC artifact kind");
    const string architecture = toolchain.value("target", string("x64"));
    const string machine = architecture == "x64" ? "X64" : architecture == "x86" ? "X86" : architecture == "arm64" ? "ARM64" : "";
    if (machine.empty()) bad("unsupported target architecture");
    const auto& tools = toolchain.at("tools");
    auto tool = [&](const char* name) { return checked_text(tools.value(name, Json()), string("tool ") + name); };
    Json environment = toolchain.at("environment");
    Json objects = Json::array(), libraries = Json::array(), library_dirs = Json::array();
    std::set<string> object_names;
    for (const auto& entry : target.value("objects", Json::array())) {
        const auto object = file(entry, "object");
        if (!ends_with_ci(u8(object), ".obj")) bad("MSVC object inputs must be explicitly declared .obj files");
        if (!object_names.insert(lower_ascii(u8(object))).second) bad("duplicate object input");
        objects.push_back(u8(object));
    }
    for (const auto& entry : target.value("libraries", Json::array())) {
        const string name = checked_text(entry, "library");
        if (name.front() == '@' || name.front() == '-' || !ends_with_ci(name, ".lib"))
            bad("MSVC libraries require explicit .lib names; GNU archives/import libraries are not interchangeable");
        const auto library = path(name);
        libraries.push_back(library.has_parent_path() ? u8(file(entry, "library")) : name);
    }
    for (const auto& entry : target.value("libraryDirectories", Json::array()))
        library_dirs.push_back(u8(file(entry, "library directory")));
    const auto imported_options = import_response_arguments(target.value("options", Json::array()), path(directory));
    const auto& options = imported_options.at("arguments");
    for (const auto& option : options) {
        const auto value = checked_text(option, "link option");
        const auto folded = lower_ascii(value);
        if (value.front() != '/' || value.starts_with("//")) bad("link options must be individual slash options");
        for (const char* reserved : {"/out:", "/implib:", "/pdb:", "/machine:", "/def:", "/manifest", "/libpath:", "/dll"})
            if (folded.starts_with(reserved)) bad("link output, ABI, and manifest switches require structured fields");
    }
    if (kind == "static" && (target.contains("manifest") || target.contains("importLibrary") || target.contains("exp") ||
        !target.value("resources", Json::array()).empty() || !target.value("exports", Json::array()).empty() || target.contains("definitionFile")))
        bad("resource/manifest/exports belong to a final PE image, not a static archive");
    Json actions = Json::array(), resources = Json::array();
    std::set<string> output_names;
    for (const auto& resource : target.value("resources", Json::array())) {
        if (!resource.is_object()) bad("resource must be an explicit object");
        const auto source = file(resource.value("source", Json()), "resource source");
        const auto resource_output = file(resource.value("output", Json()), "resource output");
        if (!ends_with_ci(u8(source), ".rc") || !ends_with_ci(u8(resource_output), ".res"))
            bad("resource actions require .rc input and .res output");
        add_output(resource_output, output_names);
        Json args = Json::array({"/nologo", "/fo", u8(resource_output)});
        if (resource.contains("codePage")) {
            const int page = resource.at("codePage").get<int>();
            if (page <= 0 || page > 65535) bad("resource codePage must be 1..65535");
            args.push_back("/c" + std::to_string(page));
        }
        for (const auto& include : resource.value("includes", Json::array()))
            args.push_back("/I" + u8(file(include, "resource include directory")));
        for (const auto& define : resource.value("defines", Json::array()))
            args.push_back("/D" + checked_text(define, "resource definition"));
        args.push_back(u8(source));
        Json inputs = Json::array({u8(source)});
        for (const auto& input : resource.value("inputs", Json::array())) inputs.push_back(u8(file(input, "resource material")));
        Json dependency_graph;
        std::error_code resource_error;
        if (fs::is_regular_file(source, resource_error) && !resource_error) {
            Json search = Json::array();
            for (const auto& include : resource.value("includes", Json::array())) search.push_back(u8(file(include, "resource include directory")));
            for (const auto& include : toolchain.value("includeDirectories", Json::array())) search.push_back(include);
            dependency_graph = resource_dependency_closure(source, search);
            for (const auto& input : dependency_graph.at("inputs"))
                if (std::find(inputs.begin(), inputs.end(), input) == inputs.end()) inputs.push_back(input);
        } else dependency_graph = {{"format", "cx-msvc-resource-graph/1"}, {"source", u8(source)},
            {"complete", false}, {"status", "source-not-materialized"}};
        auto action = make_action("resource", tool("rc"), std::move(args),
            resource.contains("directory") ? u8(file(resource.at("directory"), "resource directory")) : directory,
            environment, std::move(inputs), Json::array({u8(resource_output)}));
        action["metadata"] = {{"targetKind", kind}, {"targetArchitecture", architecture}};
        action["metadata"]["resourceSource"] = u8(source);
        action["metadata"]["resourceObject"] = u8(resource_output);
        action["metadata"]["resourceDependencies"] = std::move(dependency_graph);
        actions.push_back(std::move(action));
        resources.push_back(u8(resource_output));
    }
    if (objects.empty() && resources.empty()) bad("a native artifact requires declared object or resource inputs");
    Json args = Json::array({"/nologo", "/MACHINE:" + machine, "/OUT:" + u8(output)});
    Json inputs = Json::array(), outputs = Json::array({u8(output)});
    std::set<string> inputs_seen;
    for (const auto& response : imported_options.at("files")) append_unique_input(inputs, inputs_seen, response.get<string>());
    for (const auto& object : objects) { args.push_back(object); append_unique_input(inputs, inputs_seen, object.get<string>()); }
    for (const auto& resource : resources) { args.push_back(resource); append_unique_input(inputs, inputs_seen, resource.get<string>()); }
    if (kind == "static") {
        if (!libraries.empty()) bad("archive dependencies are linked by final consumers, not merged into a static archive");
        for (const auto& option : options) args.push_back(option);
        actions.push_back(make_action("archive", tool("lib"), std::move(args), directory, environment,
                                      std::move(inputs), std::move(outputs)));
        return actions;
    }
    if (kind == "shared") args.push_back("/DLL");
    Json import_declaration = Json::object();
    if (kind == "shared") {
        const auto declaration = import_library_plan({{"configurations", Json::array({
            {{"name", target.value("abi", Json::object()).value("configuration", string("declared"))},
             {"targets", Json::array({target})}}})}}, directory_path);
        import_declaration = declaration.at("configurations").at(0);
    }
    if (target.contains("importLibrary")) {
        if (kind != "shared") bad("importLibrary requires a DLL target");
        const auto import_library = path(import_declaration.at("importLibrary").get<string>());
        if (!ends_with_ci(u8(import_library), ".lib")) bad("importLibrary must name an MSVC .lib");
        add_output(import_library, output_names);
        args.push_back("/IMPLIB:" + u8(import_library));
        outputs.push_back(u8(import_library));
    }
    if (target.contains("exp")) {
        if (kind != "shared" || !target.contains("importLibrary")) bad("an explicit EXP output requires a DLL with importLibrary");
        auto expected = path(import_declaration.at("importLibrary").get<string>()); expected.replace_extension(".exp");
        const auto declared = path(import_declaration.at("exp").get<string>());
        if (lower_ascii(u8(declared)) != lower_ascii(u8(expected))) bad("EXP output must use the explicit import library basename");
        if (target.value("exports", Json::array()).empty() && !target.contains("definitionFile")) bad("an explicit EXP output requires exports or a definitionFile");
        add_output(declared, output_names); outputs.push_back(u8(declared));
    }
    const bool debug = target.value("debug", false);
    if (debug) args.push_back("/DEBUG:FULL");
    if (target.contains("pdb")) {
        if (!debug) bad("a link PDB requires debug=true");
        const auto pdb = file(target.at("pdb"), "link PDB");
        add_output(pdb, output_names);
        args.push_back("/PDB:" + u8(pdb)); outputs.push_back(u8(pdb));
    }
    for (const auto& directory_value : library_dirs) args.push_back("/LIBPATH:" + directory_value.get<string>());
    for (const auto& library : libraries) {
        args.push_back(library);
        if (path(library.get<string>()).has_parent_path()) append_unique_input(inputs, inputs_seen, library.get<string>());
    }
    if (target.contains("definitionFile")) {
        const auto definition = file(target.at("definitionFile"), "module definition file");
        args.push_back("/DEF:" + u8(definition)); append_unique_input(inputs, inputs_seen, u8(definition));
    }
    for (const auto& symbol_value : target.value("exports", Json::array())) {
        const auto symbol = checked_text(symbol_value, "export symbol");
        if (symbol.find_first_of("=,;") != string::npos) bad("use an explicit .def file for export aliases or ordinals");
        args.push_back("/EXPORT:" + symbol);
    }
    const auto subsystem = target.value("subsystem", string("console"));
    if (subsystem != "console" && subsystem != "windows") bad("subsystem must be console or windows");
    if (kind == "app") args.push_back(subsystem == "windows" ? "/SUBSYSTEM:WINDOWS" : "/SUBSYSTEM:CONSOLE");
    const bool planned_manifest = target.contains("manifest") && target.at("manifest").is_object() &&
        (target.at("manifest").contains("mode") || target.at("manifest").contains("inputs") ||
         target.at("manifest").contains("generatedFile") || target.at("manifest").contains("generated-file"));
    if (target.contains("manifest") && !planned_manifest) {
        const auto& manifest = target.at("manifest");
        if (!manifest.is_object()) bad("manifest must be an explicit object");
        const auto source = file(manifest.value("source", Json()), "manifest source");
        const int resource_id = manifest.value("resourceId", kind == "shared" ? 2 : 1);
        if (resource_id != 1 && resource_id != 2) bad("manifest resourceId must be 1 or 2");
        args.push_back("/MANIFEST:EMBED,ID=" + std::to_string(resource_id));
        args.push_back("/MANIFESTINPUT:" + u8(source));
        append_unique_input(inputs, inputs_seen, u8(source));
    } else if (!planned_manifest) args.push_back("/MANIFEST:EMBED");
    for (const auto& option : options) args.push_back(option);
    add_output(output, output_names);
    if (planned_manifest) {
        auto request = target;
        auto manifest = request.at("manifest");
        if (!manifest.contains("generatedFile") && manifest.contains("generated-file")) manifest["generatedFile"] = manifest.at("generated-file");
        if (manifest.contains("source")) {
            if (!manifest.contains("inputs")) manifest["inputs"] = Json::array();
            if (!manifest.at("inputs").is_array()) bad("manifest.inputs must be an array");
            manifest["inputs"].push_back(manifest.at("source"));
        }
        request["manifest"] = std::move(manifest); request["linkInputs"] = inputs;
        request["linkArguments"] = Json::array();
        for (const auto& arg : args) {
            const auto value = arg.get<string>(), folded = lower_ascii(value);
            if (folded == "/nologo" || folded == "/dll" || folded.starts_with("/out:")) continue;
            request["linkArguments"].push_back(arg);
        }
        const auto planned = manifest_inputs_plan(toolchain, request);
        auto sequence = planned.at("actions");
        for (const auto& declared : outputs)
            if (std::find(sequence[0]["outputs"].begin(), sequence[0]["outputs"].end(), declared) == sequence[0]["outputs"].end()) sequence[0]["outputs"].push_back(declared);
        for (auto& action : sequence) {
            action["metadata"]["abi"] = target.value("abi", Json::object());
            action["metadata"]["targetArchitecture"] = architecture;
            action["metadata"]["importLibraryRequiresExports"] = target.contains("importLibrary");
            if (!import_declaration.empty()) action["metadata"]["importLibraryDeclaration"] = import_declaration;
            if (!imported_options.at("files").empty()) action["metadata"]["responseImport"] = imported_options;
            actions.push_back(std::move(action));
        }
        return actions;
    }
    auto link = make_action("link", tool("link"), std::move(args), directory, environment,
                            std::move(inputs), std::move(outputs));
    link["metadata"] = {{"targetKind", kind}, {"targetArchitecture", architecture},
                         {"importLibraryRequiresExports", target.contains("importLibrary")},
                         {"abi", target.value("abi", Json::object())}};
    if (!import_declaration.empty()) link["metadata"]["importLibraryDeclaration"] = import_declaration;
    if (!imported_options.at("files").empty()) link["metadata"]["responseImport"] = imported_options;
    actions.push_back(std::move(link));
    return actions;
}
} // namespace cx::msvc
