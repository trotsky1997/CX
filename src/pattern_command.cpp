// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include "config_patterns.hpp"
#include "pattern_consumers.hpp"
#include "config_pattern_explain.hpp"
#include "manifest.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace cx {
namespace {
constexpr std::uintmax_t kMaxInputBytes = 16u * 1024u * 1024u;

[[noreturn]] void input_error(const string& message) {
    fail("pattern_input", message);
}

Json read_json_input(const Options& options, const Path& root) {
    if (options.pattern_input.empty()) {
        string bytes;
        bytes.reserve(4096);
        char buffer[8192];
        while (std::cin) {
            std::cin.read(buffer, sizeof(buffer));
            const auto count = std::cin.gcount();
            if (count > 0) {
                if (bytes.size() + static_cast<std::size_t>(count) > kMaxInputBytes)
                    input_error("JSON input exceeds the 16 MiB limit");
                bytes.append(buffer, static_cast<std::size_t>(count));
            }
        }
        try {
            return Json::parse(bytes);
        } catch (const Json::exception& e) {
            input_error(string("invalid JSON input: ") + e.what());
        }
    }

    Path supplied = path(options.pattern_input);
    if (supplied.is_relative()) supplied = root / supplied;
    Path file;
    try {
        file = fs::weakly_canonical(supplied);
    } catch (const std::exception& e) {
        input_error(string("cannot resolve input path: ") + e.what());
    }
    Path canonical_root;
    try {
        canonical_root = fs::weakly_canonical(root);
    } catch (const std::exception& e) {
        input_error(string("cannot resolve input root: ") + e.what());
    }

    auto root_it = canonical_root.begin();
    auto file_it = file.begin();
    for (; root_it != canonical_root.end() && file_it != file.end(); ++root_it, ++file_it) {
        if (*root_it != *file_it) input_error("input file must be inside the selected root");
    }
    if (root_it != canonical_root.end()) input_error("input file must be inside the selected root");

    std::error_code ec;
    if (fs::is_symlink(supplied, ec) || ec)
        input_error("input file cannot be a symbolic link");
    const auto size = fs::file_size(file, ec);
    if (ec || size > kMaxInputBytes) input_error("input file is unavailable or exceeds the 16 MiB limit");

    std::ifstream stream(file, std::ios::binary);
    if (!stream) input_error("cannot open JSON input file");
    string bytes(static_cast<std::size_t>(size), '\0');
    stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!stream && !stream.eof()) input_error("cannot read JSON input file");
    if (static_cast<std::size_t>(stream.gcount()) != bytes.size())
        input_error("JSON input file changed or could not be read completely");
    try {
        return Json::parse(bytes);
    } catch (const Json::exception& e) {
        input_error(string("invalid JSON input: ") + e.what());
    }
}

const Json& required_member(const Json& value, const char* key) {
    if (!value.is_object()) input_error("top-level JSON value must be an object");
    const auto it = value.find(key);
    if (it == value.end()) input_error(string("missing required field: ") + key);
    return *it;
}

Strings read_candidates(const Json& value) {
    if (!value.is_array()) input_error("candidates must be an array of strings");
    Strings result;
    result.reserve(value.size());
    for (const auto& item : value) {
        if (!item.is_string()) input_error("candidates must contain only strings");
        result.push_back(item.get<string>());
    }
    return result;
}
} // namespace

int pattern_command(const Options& options) {
    Path root;
    try {
        root = options.pattern_directory.empty() ? fs::current_path() : path(options.pattern_directory);
        root = fs::weakly_canonical(root);
    } catch (const std::exception& e) {
        fail("pattern_root", string("cannot resolve pattern root: ") + e.what());
    }

    if(!options.pattern_selector.empty() || !options.pattern_path.empty()) {
        if(options.pattern_operation!="explain" || options.pattern_input.empty() ||
           options.pattern_selector.empty() || options.pattern_path.empty())
            fail("pattern_input","TOML path explanation requires --from, --selector and --path");
        const Path file=root/path(options.pattern_input);
        const Json manifest=parse_toml(read(file),u8(file));
        if(!manifest.contains("native")) fail("pattern_input","manifest has no native table");
        const Json result=explain_native_config_path(manifest.at("native"), options.pattern_selector, options.pattern_path);
        std::cout<<result.dump()<<'\n';
        return std::cout?0:1;
    }
    const Json input = read_json_input(options, root);
    Json result;
    const string& operation = options.pattern_operation;
    if (operation == "explain") {
        const auto& specification = required_member(input, "specification");
        result = explain_patterns(specification, read_candidates(required_member(input, "candidates")));
    } else if (operation == "tests") {
        result = select_test_patterns(required_member(input, "cases"), required_member(input, "rules"));
    } else if (operation == "diagnostics") {
        result = select_diagnostic_patterns(required_member(input, "records"), required_member(input, "rules"));
    } else if (operation == "when") {
        const bool matches = match_configuration_patterns(required_member(input, "values"), required_member(input, "conditions"));
        result = Json{{"format", "cx-pattern-condition/1"}, {"matches", matches}};
    } else if (operation == "workspace") {
        result = workspace_pattern_members(root, required_member(input, "specification"));
    } else if (operation == "cxc-facts") {
        result = cxc_editor_facts(required_member(input, "observations"));
    } else if (operation == "source-map") {
        const auto& reverse_value = input.contains("reverse") ? input.at("reverse") : Json(false);
        if (!reverse_value.is_boolean()) input_error("reverse must be a boolean");
        result = cpp2_editor_location(required_member(input, "sourceMap"),
                                      required_member(input, "location"), reverse_value.get<bool>());
    } else {
        fail("pattern_operation", string("unknown pattern operation: ") + operation);
    }
    std::cout << result.dump() << '\n';
    if (!std::cout) fail("pattern_output", "failed to write pattern command output");
    return 0;
}
} // namespace cx
