// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include "msvc_response_import.hpp"
#include "msvc_pch.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace cx::msvc {
namespace {
using Args = std::vector<std::string>;

[[noreturn]] void invalid(const std::string& message) {
    fail("invalid_compile_request", message);
}

bool has_line_control(std::string_view value) {
    return value.find('\0') != std::string_view::npos ||
           value.find('\r') != std::string_view::npos ||
           value.find('\n') != std::string_view::npos;
}

std::string require_string(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key) || !object.at(key).is_string()) {
        invalid(std::string("expected string field '") + key + "'");
    }
    std::string value = object.at(key).get<std::string>();
    if (value.empty() || has_line_control(value)) invalid(std::string("invalid field '") + key + "'");
    return value;
}

Path require_path(const Json& object, const char* key) {
    return path(require_string(object, key));
}

std::vector<std::string> string_array(const Json& object, const char* key, bool allow_empty = true) {
    if (!object.contains(key)) {
        if (allow_empty) return {};
        invalid(std::string("missing array field '") + key + "'");
    }
    if (!object.at(key).is_array()) invalid(std::string("expected array field '") + key + "'");
    std::vector<std::string> values;
    for (const auto& item : object.at(key)) {
        if (!item.is_string()) invalid(std::string("expected strings in '") + key + "'");
        auto value = item.get<std::string>();
        if (has_line_control(value)) invalid(std::string("control character in '") + key + "'" );
        values.push_back(std::move(value));
    }
    return values;
}

std::string absolute_text(const Path& input, const Path& base) {
    std::error_code ec;
    Path result = input.is_absolute() ? input : base / input;
    result = fs::absolute(result, ec).lexically_normal();
    if (ec) invalid("cannot make path absolute");
    auto value = u8(result);
    if (value.empty() || has_line_control(value)) invalid("invalid path");
    return value;
}

bool option_is_owned(std::string_view option) {
    if (option.empty() || option.front() == '@') return true;
    std::string lower(option);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    // These switches alter the declared translation unit, output locations, or
    // working directory. They are represented by structured fields instead.
    if (lower == "/c" || lower == "/zs" || lower == "/link" || lower == "/md" || lower == "/mdd" ||
        lower == "/mt" || lower == "/mtd" || lower == "/zi" || lower == "/z7" || lower == "/interface" ||
        lower == "/internalpartition" || lower == "/exportheader") return true;
    static constexpr std::string_view prefixes[] = {
        "/tp", "/tc", "/fo", "/fd", "/fe", "/fi", "/sourcedependencies",
        "/std:", "/d", "/u", "/i", "/reference", "/scandependencies", "/headerunit",
        "/external:i", "/winsdkversion", "/vctoolsversion", "/yc", "/yu", "/fp", "/b1", "/b2", "/eh", "/gr", "/headername"
    };
    for (auto prefix : prefixes) {
        if (lower.rfind(prefix, 0) == 0) return true;
    }
    return false;
}

void append_path_args(Args& args, const std::vector<std::string>& values, std::string_view prefix, const Path& base) {
    for (const auto& value : values) {
        if (value.empty()) invalid("empty include or define value");
        if (has_line_control(value)) invalid("control character in include or define value");
        if (prefix == "/D" && value[0] == '/') invalid("invalid macro definition");
        args.emplace_back(std::string(prefix) + (prefix == "/D" ? value : absolute_text(path(value), base)));
    }
}
}

Json compile_action(const Json& toolchain, const Json& unit) {
    if (!toolchain.is_object() || !unit.is_object()) invalid("toolchain and unit must be objects");
    if (toolchain.value("format", std::string{}) != "cx-msvc-toolchain/1" ||
        toolchain.value("family", std::string{}) != "msvc") invalid("unsupported toolchain descriptor");
    if (!toolchain.contains("tools") || !toolchain.at("tools").is_object() ||
        !toolchain.at("tools").contains("cl") || !toolchain.at("tools").at("cl").is_string()) invalid("toolchain has no compiler path");

    const Path directory = require_path(unit, "directory");
    const Path source = path(require_string(unit, "source"));
    const Path object = path(require_string(unit, "object"));
    const auto dir_text = absolute_text(directory, directory);
    const auto source_text = absolute_text(source, directory);
    const auto object_text = absolute_text(object, directory);
    std::string language = unit.value("language", std::string("c++"));
    if (language != "c" && language != "c++") invalid("language must be c or c++");
    if (source.extension() == ".cpp2" || source.extension() == ".h2" || unit.value("cpp2", false))
        fail("msvc_cpp2", "the native MSVC compiler action does not implement Cpp2 or CXC Strict");
    if (unit.value("strict", false) || (unit.contains("safety") &&
        unit.at("safety").value("mode", std::string("strict")) != "legacy"))
        fail("msvc_strict", "MSVC cannot enforce CXC Strict");
    if (unit.contains("cpp2Frontend"))
        fail("msvc_cpp2","a pending Cpp2 frontend must complete translation and CXC Strict before constructing a cl action");
    const bool syntax_only = unit.value("syntaxOnly", false);
    const bool export_header = unit.contains("headerUnit");
    if (export_header && (language != "c++" || syntax_only || unit.contains("pch")))
        invalid("header-unit producers require a C++ IFC prerequisite compile without PCH");
    const auto architecture = toolchain.value("target", std::string("x64"));
    if (architecture != "x64" && architecture != "x86" && architecture != "arm64") invalid("unsupported MSVC target architecture");

    Args args{"/nologo", syntax_only ? "/Zs" : "/c"};
    if (!export_header) args.push_back(language == "c" ? "/TC" : "/TP");
    if (unit.contains("standard")) {
        const auto& s = unit.at("standard");
        std::string flag;
        if (s.is_number_integer()) {
            int n = s.get<int>();
            if (language == "c") {
                if (n == 11) flag = "/std:c11"; else if (n == 17) flag = "/std:c17";
                else invalid("unsupported C standard");
            } else {
                if (n == 14) flag = "/std:c++14";
                else if (n == 17) flag = "/std:c++17"; else if (n == 20) flag = "/std:c++20";
                else if (n == 23) {
                    if (!toolchain.contains("capabilities") || !toolchain["capabilities"].value("cxx23Preview", false)) invalid("C++23 preview is unavailable");
                    flag = "/std:c++23preview";
                } else fail("msvc_language", "the adapter does not declare MSVC C++26/C++29 or older C++11 mode support");
            }
        } else if (s.is_string() && s.get<std::string>() == "latest" && language == "c++") flag = "/std:c++latest";
        else invalid("invalid standard for language");
        args.push_back(flag);
    }
    args.insert(args.end(), {"/utf-8", "/diagnostics:column"});
    const int warning_level = unit.value("warningLevel", 4);
    if (warning_level < 0 || warning_level > 4) invalid("warningLevel must be between 0 and 4");
    args.push_back("/W" + std::to_string(warning_level));
    if (unit.value("warningsAsErrors", false)) args.push_back("/WX");
    const auto runtime = unit.value("runtime", std::string("MD"));
    if (runtime != "MD" && runtime != "MDd" && runtime != "MT" && runtime != "MTd") invalid("runtime must be MD, MDd, MT or MTd");
    args.push_back("/" + runtime);
    const auto exceptions = language == "c" ? std::string("none") : unit.value("exceptions", std::string("sc"));
    if (exceptions == "sc") args.push_back("/EHsc");
    else if (exceptions == "a") args.push_back("/EHa");
    else if (exceptions != "none") invalid("exceptions must be sc, a or none");
    if (language == "c++" && !unit.value("rtti", true)) args.push_back("/GR-");
    append_path_args(args, string_array(unit, "defines"), "/D", directory);
    for (const auto &name : string_array(unit, "undefines")) {
        if (name.empty() || name.front() == '/' || name.find('=') != std::string::npos) invalid("invalid macro name in undefines");
        args.push_back("/U" + name);
    }
    append_path_args(args, string_array(unit, "includes"), "/I", directory);
    append_path_args(args, string_array(unit, "systemIncludes"), "/I", directory);
    Json inputs = Json::array({source_text}), outputs = Json::array();
    for (const auto &header : string_array(unit, "forceIncludes")) {
        const auto file = absolute_text(path(header), directory);
        args.push_back("/FI" + file);
        inputs.push_back(file);
    }
    if (!syntax_only) {
        args.push_back("/Fo" + object_text);
        outputs.push_back(object_text);
        const auto optimization = unit.value("optimization", std::string("none"));
        if (optimization == "none") args.push_back("/Od");
        else if (optimization == "size") args.push_back("/O1");
        else if (optimization == "speed") args.push_back("/O2");
        else invalid("optimization must be none, size or speed");
        if (unit.value("debug", false)) {
            if (unit.contains("pdb")) {
                const auto pdb = absolute_text(require_path(unit, "pdb"), directory);
                args.insert(args.end(), {"/Zi", "/Fd" + pdb});
                outputs.push_back(pdb);
            } else args.push_back("/Z7");
        }
    }
    Json metadata = {{"source", source_text}, {"object", object_text}, {"syntaxOnly", syntax_only},
                     {"abi", {{"family", "msvc"}, {"target", architecture}, {"runtime", runtime},
                              {"toolsetVersion", toolchain.value("toolsetVersion", std::string{})},
                              {"sdkVersion", toolchain.value("sdkVersion", std::string{})},
                              {"configuration", unit.value("configuration", std::string{})},
                              {"exceptions", exceptions}, {"rtti", language == "c++" && unit.value("rtti", true)}}}};
    if (!syntax_only && unit.value("debug", false) && unit.contains("pdb"))
        metadata["compilerPdb"] = absolute_text(require_path(unit, "pdb"), directory);
    if(unit.contains("sourceLinks")) {
        if(!unit.at("sourceLinks").is_array() || unit.at("sourceLinks").size()>4096)
            invalid("sourceLinks must be a bounded explicit source-coordinate array");
        for(const auto& link:unit.at("sourceLinks")) {
            for(const char* field:{"generated","original"})
                if(!link.contains(field) || !link.at(field).is_string() || link.at(field).get_ref<const string&>().empty())
                    invalid("sourceLinks requires generated and original paths");
            for(const char* field:{"generatedLine","originalLine"})
                if(!link.contains(field) || !link.at(field).is_number_integer() || link.at(field).get<std::int64_t>()<=0 ||
                   link.at(field).get<std::int64_t>()>2147483647LL)
                    invalid("sourceLinks requires positive generated/original line coordinates");
            for(const char* field:{"generatedColumn","originalColumn"})
                if(link.contains(field) && (!link.at(field).is_number_integer() || link.at(field).get<std::int64_t>()<0 ||
                   link.at(field).get<std::int64_t>()>2147483647LL))
                    invalid("sourceLinks columns must be nonnegative explicit coordinates");
        }
        metadata["sourceLinks"]=unit.at("sourceLinks");
    }
    if (unit.contains("dependencyFacts")) {
        const auto& facts = unit.at("dependencyFacts");
        metadata["dependencyFacts"] = facts;
        metadata["dependencyReportSchema"] = unit.value("dependencyReportSchema", string{});
        for (const auto& include : facts.at("includes")) inputs.push_back(include);
        if (unit.contains("dependencyReportInput")) inputs.push_back(absolute_text(require_path(unit, "dependencyReportInput"), directory));
    }
    if (unit.contains("cpp2Translation")) {
        metadata["cpp2Translation"]=unit.at("cpp2Translation");
        for (const auto& input : unit.at("cpp2Translation").at("inputs")) inputs.push_back(input);
    }
    if (unit.contains("standard")) metadata["abi"]["standard"] = unit.at("standard");
    if (unit.contains("cpsModuleMetadata")) {
        metadata["cpsModuleMetadata"] = unit.at("cpsModuleMetadata");
        for (const auto& file : string_array(unit, "cpsModuleMetadata")) inputs.push_back(absolute_text(path(file), directory));
    }
    if (export_header) {
        const auto& header = unit.at("headerUnit");
        if (!header.is_object() || !header.contains("ifc")) invalid("headerUnit requires an IFC output");
        if (!unit.contains("standard") || (unit.at("standard").is_number_integer() && unit.at("standard").get<int>() < 20))
            invalid("header units require C++20 or newer");
        const auto kind = header.value("kind", std::string("quote"));
        if (kind != "quote" && kind != "angle") invalid("header-unit kind must be quote or angle");
        const auto ifc = absolute_text(require_path(header, "ifc"), directory);
        args.insert(args.end(), {"/exportHeader", "/ifcOutput", ifc});
        outputs.push_back(ifc);
        metadata["headerUnit"] = header;
        metadata["headerUnit"]["path"] = source_text;
        metadata["modulePrerequisite"] = unit.value("modulePrerequisite", false);
    }
    if (!syntax_only && unit.contains("dependencyFile")) {
        if (!toolchain.value("capabilities", Json::object()).value("sourceDependencies", false))
            invalid("sourceDependencies capability must be explicitly available for dependencyFile");
        const auto dependency_file = absolute_text(require_path(unit, "dependencyFile"), directory);
        args.insert(args.end(), {"/sourceDependencies", dependency_file});
        outputs.push_back(dependency_file);
        metadata["dependencyFile"] = dependency_file;
    }
    if (unit.contains("pch")) {
        Json records = Json::array();
        try { append_pch_arguments(unit, directory, args, metadata, records); }
        catch (const std::invalid_argument& error) { fail("msvc_pch", error.what()); }
        for (const auto& record : records)
            (record.at("kind") == "output" ? outputs : inputs).push_back(record.at("path"));
        const auto& header = unit.at("pch").at("header");
        inputs.push_back(absolute_text(path(header.get<std::string>()), directory));
    }
    if (unit.contains("module")) {
        const auto &module = unit.at("module");
        if (!module.is_object()) invalid("module must be an explicit object");
        if (language != "c++" || !unit.contains("standard") ||
            (unit.at("standard").is_number_integer() && unit.at("standard").get<int>() < 20))
            invalid("module and header-unit references require an explicit C++20 or newer language mode");
        if (export_header && module.value("interface", false)) invalid("a header unit is not a named module interface");
        if (syntax_only && module.value("interface", false)) invalid("module interface checks require an IFC prerequisite compile");
        if (module.value("interface", false)) {
            args.push_back(module.value("internalPartition", false) ? "/internalPartition" : "/interface");
            const auto ifc = absolute_text(require_path(module, "ifc"), directory);
            args.insert(args.end(), {"/ifcOutput", ifc});
            outputs.push_back(ifc);
        }
        const auto references = module.value("references", Json::object());
        auto append_reference = [&](const string& name, const Json& value) {
            if (name.empty() || name.find_first_of("=\r\n") != std::string::npos || !value.is_string()) invalid("invalid module reference");
            const auto ifc = absolute_text(path(value.get<std::string>()), directory);
            args.insert(args.end(), {"/reference", name + "=" + ifc});
            inputs.push_back(ifc);
        };
        if (module.contains("referenceOrder")) {
            std::set<string> selected;
            for (const auto& name : string_array(module, "referenceOrder")) {
                if (!references.contains(name) || !selected.insert(name).second) invalid("module referenceOrder must name each reference once");
                append_reference(name, references.at(name));
            }
            if (selected.size() != references.size()) invalid("module referenceOrder omits a required reference");
        } else for (const auto& [name, value] : references.items()) append_reference(name, value);
        for (const auto &header : module.value("headerUnits", Json::array())) {
            const auto kind = header.value("kind", std::string("quote"));
            if (kind != "quote" && kind != "angle") invalid("header-unit kind must be quote or angle");
            const auto name = absolute_text(require_path(header, "path"), directory);
            const auto ifc = absolute_text(require_path(header, "ifc"), directory);
            args.insert(args.end(), {"/headerUnit:" + kind, name + "=" + ifc});
            inputs.push_back(name); inputs.push_back(ifc);
        }
        metadata["module"] = module;
    } else if (source.extension() == ".ixx" || source.extension() == ".cppm")
        invalid("module source files require an explicit module action descriptor");
    const auto imported_options = import_response_arguments(unit.value("options", Json::array()), directory);
    for (const auto& response : imported_options.at("files")) inputs.push_back(response);
    if (!imported_options.at("files").empty()) metadata["responseImport"] = imported_options;
    for (const auto &option : imported_options.at("arguments").get<Strings>()) {
        if (option.empty() || option.front() != '/' || option_is_owned(option)) invalid("option is not available as a free MSVC compiler option: " + option);
        args.push_back(option);
    }
    args.push_back(source_text);
    Json environment = toolchain.value("environment", Json::object());
    if (!environment.is_object()) invalid("toolchain environment must be an object");
    // CL and _CL_ prepend/append hidden switches. Use the declared argv only.
    environment["CL"] = ""; environment["_CL_"] = "";
    return Json{{"format", "cx-msvc-action/1"}, {"kind", syntax_only ? "syntax-check" : "compile"},
        {"program", toolchain.at("tools").at("cl").get<std::string>()}, {"arguments", args},
        {"directory", dir_text}, {"environment", environment}, {"metadata", metadata},
        {"inputs", inputs}, {"outputs", outputs}};
}
} // namespace cx::msvc
