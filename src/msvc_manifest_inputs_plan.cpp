// SPDX-License-Identifier: Apache-2.0
#include "msvc_manifest_inputs_plan.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <string>
#include <utility>

namespace cx::msvc {
namespace {

using std::string;

[[noreturn]] void invalid(const string& message) {
    fail("msvc_manifest_inputs_invalid", message);
}

string folded(string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

string text(const Json& value, const string& label) {
    if (!value.is_string()) invalid(label + " must be a string");
    const auto result = value.get<string>();
    if (result.empty()) invalid(label + " must not be empty");
    for (unsigned char c : result) {
        if (c < 0x20 || c == 0x7f || c == '"' || c == '\'')
            invalid(label + " contains a control or quote character");
    }
    return result;
}

Path checked_path(const Json& value, const string& label) {
    const auto result = path(text(value, label));
    if (result.empty()) invalid(label + " must be a path");
    for (const auto& part : result)
        if (part == "..") invalid(label + " may not contain parent traversal");
    return result.lexically_normal();
}

bool extension_is(const Path& value, const string& extension) {
    return folded(u8(value.extension())) == extension;
}

Json action(const string& kind, const string& program, Json arguments,
            const string& directory, const Json& environment,
            Json inputs, Json outputs) {
    return Json{{"format", "cx-msvc-action/1"}, {"kind", kind},
                {"program", program}, {"arguments", std::move(arguments)},
                {"directory", directory}, {"environment", environment},
                {"inputs", std::move(inputs)}, {"outputs", std::move(outputs)}};
}

} // namespace

Json manifest_inputs_plan(const Json& toolchain, const Json& target) {
    if (!toolchain.is_object() || !target.is_object())
        invalid("toolchain and target must be objects");
    if (toolchain.value("format", string{}) != "cx-msvc-toolchain/1" ||
        toolchain.value("family", string{}) != "msvc")
        invalid("unsupported MSVC toolchain descriptor");
    if (!toolchain.contains("tools") || !toolchain.at("tools").is_object() ||
        !toolchain.contains("environment") || !toolchain.at("environment").is_object())
        invalid("toolchain requires tools and an explicit child environment");
    if (target.value("family", string("msvc")) != "msvc")
        invalid("target must use the MSVC backend");
    const auto kind = text(target.value("kind", Json()), "target.kind");
    if (kind != "app" && kind != "shared")
        invalid("manifests belong to an application or DLL");

    const auto directory_path = fs::absolute(checked_path(target.value("directory", Json(".")),
                                                          "target.directory")).lexically_normal();
    const auto directory = u8(directory_path);
    auto resolve = [&](const Json& value, const string& label) {
        auto result = checked_path(value, label);
        if (result.filename().empty() || result.filename() == ".")
            invalid(label + " must name a file");
        return (result.is_absolute() ? result : directory_path / result).lexically_normal();
    };
    const auto image = resolve(target.value("output", Json()), "target.output");
    if (!extension_is(image, kind == "shared" ? ".dll" : ".exe"))
        invalid("target.output extension does not match target.kind");

    const auto manifest = target.value("manifest", Json::object());
    if (!manifest.is_object()) invalid("manifest must be an object");
    const auto mode = text(manifest.value("mode", Json("link")), "manifest.mode");
    if (mode != "link" && mode != "mt") invalid("manifest.mode must be link or mt");
    const int resource_id = kind == "shared" ? 2 : 1;
    if (manifest.contains("resourceId") &&
        (!manifest.at("resourceId").is_number_integer() ||
         manifest.at("resourceId") != resource_id))
        invalid("manifest.resourceId must match the target kind");

    auto tool = [&](const char* name) {
        return text(toolchain.at("tools").value(name, Json()), string("tool ") + name);
    };
    const auto& environment = toolchain.at("environment");
    Json manifest_inputs = Json::array();
    std::set<string> seen_manifests;
    const auto sources = manifest.value("inputs", Json::array());
    if (!sources.is_array()) invalid("manifest.inputs must be an array");
    for (const auto& source : sources) {
        const auto file = resolve(source, "manifest input");
        if (!extension_is(file, ".manifest")) invalid("manifest input must name a .manifest file");
        if (seen_manifests.insert(folded(u8(file))).second) manifest_inputs.push_back(u8(file));
    }

    Json args = Json::array({"/nologo", "/OUT:" + u8(image)});
    if (kind == "shared") args.push_back("/DLL");
    Json link_inputs = Json::array();
    std::set<string> seen_inputs;
    auto add_input = [&](const string& file) {
        if (seen_inputs.insert(folded(file)).second) link_inputs.push_back(file);
    };
    const auto declared_inputs = target.value("linkInputs", Json::array());
    if (!declared_inputs.is_array()) invalid("linkInputs must be an array");
    for (const auto& input : declared_inputs) {
        const auto file = resolve(input, "link input");
        if (folded(u8(file)) == folded(u8(image))) invalid("image cannot be a link input");
        add_input(u8(file));
    }
    const auto link_arguments = target.value("linkArguments", Json::array());
    if (!link_arguments.is_array()) invalid("linkArguments must be an array");
    for (const auto& argument : link_arguments) {
        const auto token = text(argument, "link argument");
        const auto lower = folded(token);
        if (lower.starts_with("/manifest") || lower.starts_with("-manifest") ||
            lower.starts_with("/out:") || lower.starts_with("-out:") ||
            lower == "/dll" || lower == "-dll" || token.front() == '@')
            invalid("link output and manifest switches require structured fields");
        args.push_back(token);
    }

    Json actions = Json::array();
    Json link_outputs = Json::array({u8(image)});
    Json mt_inputs = Json::array();
    string generated;
    if (mode == "link") {
        if (manifest.contains("generatedFile")) invalid("generatedFile requires mt mode");
        args.push_back("/MANIFEST:EMBED,ID=" + std::to_string(resource_id));
        for (const auto& input : manifest_inputs) {
            const auto file = input.get<string>();
            if (folded(file) == folded(u8(image))) invalid("manifest input collides with image");
            args.push_back("/MANIFESTINPUT:" + file);
            add_input(file);
        }
    } else {
        const auto file = resolve(manifest.value("generatedFile", Json()), "manifest.generatedFile");
        if (!extension_is(file, ".manifest")) invalid("generatedFile must name a .manifest file");
        generated = u8(file);
        if (seen_manifests.contains(folded(generated)) ||
            seen_inputs.contains(folded(generated)) || folded(generated) == folded(u8(image)))
            invalid("generated manifest collides with an input or image");
        for (const auto& input : manifest_inputs)
            if (folded(input.get<string>()) == folded(u8(image)) ||
                seen_inputs.contains(folded(input.get<string>())))
                invalid("manifest input collides with a link input or image");
        args.push_back("/MANIFEST");
        args.push_back("/MANIFESTFILE:" + generated);
        link_outputs.push_back(generated);
        mt_inputs.push_back(u8(image));
        mt_inputs.push_back(generated);
        for (const auto& input : manifest_inputs) mt_inputs.push_back(input);
    }
    auto link = action("link", tool("link"), std::move(args), directory, environment,
                       std::move(link_inputs), std::move(link_outputs));
    link["metadata"] = {{"targetKind", kind}, {"manifestMode", mode}, {"resourceId", resource_id}};
    link["metadata"]["manifestInputs"] = manifest_inputs;
    if (!generated.empty()) link["metadata"]["generatedManifest"] = generated;
    actions.push_back(std::move(link));
    if (mode == "mt") {
        Json mt_args = Json::array({"-nologo", "-manifest", generated});
        for (const auto& input : manifest_inputs) mt_args.push_back(input);
        mt_args.push_back("-outputresource:" + u8(image) + ";#" + std::to_string(resource_id));
        auto embed = action("manifest", tool("mt"), std::move(mt_args), directory, environment,
                            std::move(mt_inputs), Json::array({u8(image)}));
        embed["metadata"] = {{"targetKind", kind}, {"manifestMode", mode}, {"resourceId", resource_id},
                             {"inPlace", true}};
        embed["metadata"]["manifestInputs"] = manifest_inputs;
        embed["metadata"]["generatedManifest"] = generated;
        actions.push_back(std::move(embed));
    }
    return Json{{"format", "cx-msvc-manifest-inputs-plan/1"}, {"mode", mode},
                {"resourceId", resource_id}, {"manifestInputs", std::move(manifest_inputs)},
                {"actions", std::move(actions)}};
}

} // namespace cx::msvc
