// SPDX-License-Identifier: Apache-2.0
#include "msvc_link_argument_roles.hpp"

#include <string_view>
#include <utility>

namespace cx::msvc {
namespace {

char ascii_lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool equal_ci(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (ascii_lower(a[i]) != ascii_lower(b[i])) return false;
    return true;
}

bool ends_ci(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() &&
           equal_ci(text.substr(text.size() - suffix.size()), suffix);
}

struct Option {
    std::string_view name;
    LinkArgumentRole role;
    bool takes_value;
};

// LINK options use ':' for joined values. Accept separate values as supplied
// by callers that already keep option names and data in distinct argv entries.
constexpr Option options[] = {
    {"out", LinkArgumentRole::output, true},
    {"implib", LinkArgumentRole::output, true},
    {"map", LinkArgumentRole::output, false},
    {"ilk", LinkArgumentRole::output, true},
    {"manifestfile", LinkArgumentRole::output, true},
    {"winmdfile", LinkArgumentRole::output, true},
    {"pgd", LinkArgumentRole::output, true},
    {"libpath", LinkArgumentRole::search_path, true},
    {"pdb", LinkArgumentRole::debug_pdb, true},
    {"pdbaltpath", LinkArgumentRole::debug_pdb, true},
    {"pdbstripped", LinkArgumentRole::debug_pdb, true},
    {"debug", LinkArgumentRole::debug_pdb, false},
    {"debugtype", LinkArgumentRole::debug_pdb, true},
    {"natvis", LinkArgumentRole::debug_pdb, true},
    {"defaultlib", LinkArgumentRole::library, true},
    {"nodefaultlib", LinkArgumentRole::library, false},
    {"wholearchive", LinkArgumentRole::library, false},
    {"delayload", LinkArgumentRole::dependency, true},
    {"def", LinkArgumentRole::dependency, true},
    {"manifestinput", LinkArgumentRole::dependency, true},
    {"include", LinkArgumentRole::dependency, true},
    {"manifestdependency", LinkArgumentRole::dependency, true},
    {"machine", LinkArgumentRole::machine_runtime, true},
    {"subsystem", LinkArgumentRole::machine_runtime, true},
    {"entry", LinkArgumentRole::machine_runtime, true},
    {"dll", LinkArgumentRole::machine_runtime, false},
    {"noentry", LinkArgumentRole::machine_runtime, false},
    {"incremental", LinkArgumentRole::machine_runtime, false},
    {"ltcg", LinkArgumentRole::machine_runtime, false},
    {"dynamicbase", LinkArgumentRole::machine_runtime, false},
    {"nxcompat", LinkArgumentRole::machine_runtime, false},
    {"safeseh", LinkArgumentRole::machine_runtime, false},
    {"md", LinkArgumentRole::machine_runtime, false},
    {"mdd", LinkArgumentRole::machine_runtime, false},
    {"mt", LinkArgumentRole::machine_runtime, false},
    {"mtd", LinkArgumentRole::machine_runtime, false}
};

const Option* find_option(std::string_view name) {
    for (const auto& option : options)
        if (equal_ci(name, option.name)) return &option;
    return nullptr;
}

bool recognized_switch(std::string_view value) {
    if (value.size() < 2 || (value.front() != '/' && value.front() != '-')) return false;
    const auto body = value.substr(1);
    return find_option(body.substr(0, body.find(':'))) != nullptr;
}

LinkArgumentRole positional_role(std::string_view value) {
    if (ends_ci(value, ".lib")) return LinkArgumentRole::library;
    if (ends_ci(value, ".obj") || ends_ci(value, ".res") ||
        ends_ci(value, ".def") || ends_ci(value, ".exp") ||
        ends_ci(value, ".dll")) return LinkArgumentRole::dependency;
    return LinkArgumentRole::other;
}

} // namespace

std::vector<LinkArgument> classify_msvc_link_arguments(
    const std::vector<std::string>& arguments) {
    std::vector<LinkArgument> result;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        LinkArgument item;
        item.index = i;
        item.spelling.push_back(arguments[i]);
        const std::string_view arg(arguments[i]);
        // A recognized option wins over a file extension in its value.
        if (arg.size() > 1 && (arg.front() == '/' || arg.front() == '-')) {
            const auto body = arg.substr(1);
            const auto colon = body.find(':');
            const auto name = body.substr(0, colon);
            if (const auto* option = find_option(name)) {
                item.role = option->role;
                if (colon != std::string_view::npos)
                    item.value = std::string(body.substr(colon + 1));
                if (option->takes_value && item.value.empty()) {
                    // A subsequent recognized switch is not the data of a
                    // missing value. Preserve it as an independent argv row.
                    if (i + 1 < arguments.size() && !recognized_switch(arguments[i + 1])) {
                        item.value = arguments[++i];
                        item.spelling.push_back(arguments[i]);
                    }
                    item.missing_value = item.value.empty();
                }
                result.push_back(std::move(item));
                continue;
            }
        }
        // Absolute paths may begin with '/' on Windows or POSIX hosts.
        // Unrecognized switch-shaped strings with ':' remain opaque.
        const bool switch_with_value = !arg.empty() &&
            (arg.front() == '/' || arg.front() == '-') &&
            arg.find(':') != std::string_view::npos &&
            !(arg.size() > 2 && arg[1] == ':');
        if (!switch_with_value) item.role = positional_role(arg);
        if (item.role != LinkArgumentRole::other) item.value = arguments[i];
        result.push_back(std::move(item));
    }
    return result;
}

std::vector<LinkArgument> classify_msvc_link_response(std::string_view bytes) {
    return classify_msvc_link_arguments(parse_msvc_response(bytes));
}

std::vector<LinkArgument> classify_msvc_link_arguments(
    const std::vector<std::string>& arguments,
    const ResponsePathResolver& resolve,
    const ResponseLimits& limits) {
    return classify_msvc_link_arguments(expand_msvc_responses(arguments, resolve, limits));
}

} // namespace cx::msvc
