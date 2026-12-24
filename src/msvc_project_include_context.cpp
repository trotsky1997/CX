// SPDX-License-Identifier: Apache-2.0
#include "msvc_project_include_context.hpp"

#include <stdexcept>
#include <string_view>
#include <utility>

namespace cx::msvc {
namespace {

std::string resolved(const Path& directory, const std::string& value) {
    Path p = cx::path(value);
    if (p.is_relative()) p = directory / p;
    return p.lexically_normal().string();
}

bool starts(std::string_view value, std::string_view prefix) {
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

struct Option {
    std::string_view spelling;
    const char* kind;
    bool path;
    bool assignment;
};

// Longer spellings precede shorter ones. MSVC option spelling is case sensitive:
// /FI is a forced include, while /Fi names preprocessor output.
constexpr Option options[] = {
    {"external:I", "externalInclude", true, false},
    {"ifcSearchDir", "moduleSearchDirectory", true, false},
    {"headerUnit:angle", "headerUnitAngle", false, true},
    {"headerUnit:quote", "headerUnitQuote", false, true},
    {"reference", "moduleReference", false, true},
    {"FI", "forcedInclude", true, false},
    {"I", "include", true, false},
};

Json string_array(const Json& value, const char* name) {
    if (!value.is_array()) throw std::invalid_argument(std::string(name) + " must be an array");
    for (const auto& item : value) {
        if (!item.is_string()) throw std::invalid_argument(std::string(name) + " must contain strings");
    }
    return value;
}

std::string required_string(const Json& object, const char* name) {
    if (!object.is_object() || !object.contains(name) || !object.at(name).is_string())
        throw std::invalid_argument(std::string("missing or invalid ") + name);
    std::string value = object.at(name).get<std::string>();
    if (value.empty()) throw std::invalid_argument(std::string(name) + " is empty");
    return value;
}

} // namespace

Json project_include_context(const Path& directory, const Path& source,
                             const std::vector<std::string>& arguments) {
    if (directory.empty() || source.empty())
        throw std::invalid_argument("directory and source must be supplied");

    Json entries = Json::array();
    Json unclassified = Json::array();
    Json uncertainties = Json::array();
    bool suppress_standard = false;
    bool suppress_environment = false;

    auto unknown = [&](std::size_t index, const std::string& reason) {
        unclassified.push_back({{"index", index}, {"argument", arguments[index]}});
        if (!reason.empty()) uncertainties.push_back({{"index", index}, {"reason", reason}});
    };

    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& arg = arguments[i];
        if (!arg.empty() && arg[0] == '@') {
            unknown(i, "unexpandedResponseFile");
            continue;
        }
        if (arg.size() < 2 || (arg[0] != '/' && arg[0] != '-')) {
            unknown(i, "");
            continue;
        }
        const std::string_view body(arg.data() + 1, arg.size() - 1);
        if (body == "X") {
            suppress_standard = true;
            entries.push_back({{"index", i}, {"option", arg}, {"kind", "suppressStandardIncludes"}});
            continue;
        }
        if (body == "X-" || body == "Fi" || starts(body, "Fi")) {
            // /Fi is an output option and can have a joined filename.
            if (body == "Fi" && i + 1 < arguments.size()) {
                unknown(i, "");
                ++i;
            }
            unknown(i, "");
            continue;
        }
        if (body == "external:env" || starts(body, "external:env:")) {
            suppress_environment = false;
            entries.push_back({{"index", i}, {"option", arg}, {"kind", "externalIncludeEnvironment"}});
            uncertainties.push_back({{"index", i}, {"reason", "environmentNotSupplied"}});
            continue;
        }
        bool matched = false;
        for (const Option& option : options) {
            if (!starts(body, option.spelling)) continue;
            std::string_view tail = body.substr(option.spelling.size());
            // Long option names require a separator or a separate operand.
            if (option.spelling.size() > 2 && !tail.empty() && tail.front() != ':' && tail.front() != '=') continue;
            const std::size_t index = i;
            std::string value;
            if (!tail.empty()) {
                if (option.spelling.size() > 2 && (tail.front() == ':' || tail.front() == '=')) tail.remove_prefix(1);
                value = std::string(tail);
            } else if (i + 1 < arguments.size()) {
                const std::string& next = arguments[i + 1];
                // A following recognized switch is not an operand. Absolute
                // POSIX-style paths remain usable as operands on other hosts.
                bool next_option = !next.empty() && next.front()=='@';
                if (next.size() > 1 && (next[0] == '/' || next[0] == '-')) {
                    std::string_view next_body(next.data() + 1, next.size() - 1);
                    for (const Option& candidate : options) {
                        if (next_body == candidate.spelling) next_option = true;
                    }
                }
                if (!next_option) value = arguments[++i];
            }
            if (value.empty()) {
                unknown(index, "missingOptionOperand");
                matched = true;
                break;
            }
            Json entry = {{"index", index}, {"option", arg}, {"kind", option.kind}, {"value", value}};
            if (option.path) entry["path"] = resolved(directory, value);
            if (option.assignment) {
                const auto separator = value.find('=');
                if (separator != std::string::npos && separator + 1 < value.size()) {
                    entry["name"] = value.substr(0, separator);
                    entry["path"] = resolved(directory, value.substr(separator + 1));
                } else if (std::string_view(option.kind) == "moduleReference" && separator == std::string::npos) {
                    // /reference also accepts an unnamed IFC path.
                    entry["path"] = resolved(directory, value);
                } else {
                    uncertainties.push_back({{"index", index}, {"reason", "unresolvedModuleBinding"}});
                }
            }
            entries.push_back(std::move(entry));
            matched = true;
            break;
        }
        if (!matched) {
            // Consume operands of other MSVC options that can otherwise look
            // like include switches. Preserve them as unclassified arguments.
            const bool takes_operand = body == "Tc" || body == "Tp" || body == "Fo" ||
                body == "Fd" || body == "Fe" || body == "Fp" || body == "Yc" || body == "Yu";
            unknown(i, "");
            if (takes_operand && i + 1 < arguments.size()) unknown(++i, "");
        }
    }

    return {{"directory", directory.string()}, {"source", source.string()},
            {"resolvedSource", resolved(directory, source.string())},
            {"arguments", arguments}, {"options", std::move(entries)},
            {"standardIncludesSuppressed", suppress_standard},
            {"includeEnvironmentSuppressed", suppress_environment},
            {"implicitSearchPathsKnown", false},
            {"unclassifiedArguments", std::move(unclassified)},
            {"uncertainties", std::move(uncertainties)}};
}

Json project_include_context(const Json& action) {
    const std::string kind = required_string(action, "kind");
    if (kind != "compile" && kind != "syntax-check")
        throw std::invalid_argument("expected a native compile or syntax-check action");
    const Path directory = cx::path(required_string(action, "directory"));
    if (!action.contains("metadata")) throw std::invalid_argument("missing metadata.source");
    const Path source = cx::path(required_string(action.at("metadata"), "source"));
    if (!action.contains("arguments")) throw std::invalid_argument("missing arguments");
    Json args = string_array(action.at("arguments"), "arguments");
    if (args.size() == 1 && args.at(0).get<std::string>().size() > 1 &&
        args.at(0).get<std::string>()[0] == '@') {
        const Json& metadata = action.at("metadata");
        if (metadata.contains("originalArguments"))
            args = string_array(metadata.at("originalArguments"), "metadata.originalArguments");
    }
    return project_include_context(directory, source, args.get<std::vector<std::string>>());
}

} // namespace cx::msvc
