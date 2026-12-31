// SPDX-License-Identifier: Apache-2.0
#include "cli_argument_lists.hpp"
#include "cli_paths.hpp"

using Strings = std::vector<std::string>;
using cx::cli::normalize_wasm_exports;
using cx::cli::split_command_arguments;

static bool rejects_empty_part(const std::string& input) {
    Strings names = {"z,a", input};
    return !normalize_wasm_exports(names) && names.size() == 2 &&
           names[0] == "z,a" && names[1] == input;
}

static bool export_matrix() {
    const char alphabet[] = {'a', 'b', ','};
    for (std::size_t length = 0; length <= 6; ++length) {
        std::size_t cases = 1;
        for (std::size_t i = 0; i < length; ++i) cases *= 3;
        for (std::size_t code = 0; code < cases; ++code) {
            std::string input(length, ' ');
            std::size_t value = code;
            for (std::size_t i = 0; i < length; ++i) {
                input[i] = alphabet[value % 3];
                value /= 3;
            }

            Strings exports = {"b,a", input};
            Strings expected = {"a", "b"};
            bool valid = true;
            std::string token;
            for (std::size_t i = 0; i <= length; ++i) {
                if (i < length && input[i] != ',') {
                    token.push_back(input[i]);
                    continue;
                }
                if (token.empty()) { valid = false; break; }
                bool seen = false;
                for (const auto& name : expected)
                    if (name == token) seen = true;
                if (!seen) expected.push_back(token);
                token.clear();
            }

            const auto original = exports;
            const bool result = cx::cli::normalize_wasm_exports(exports);
            if (result != valid) return false;
            if (!valid) {
                if (exports.size() != original.size()) return false;
                for (std::size_t i = 0; i < exports.size(); ++i)
                    if (exports[i] != original[i]) return false;
                continue;
            }

            for (std::size_t i = 0; i < expected.size(); ++i)
                for (std::size_t j = i + 1; j < expected.size(); ++j)
                    if (expected[j] < expected[i]) {
                        std::string temp = expected[i];
                        expected[i] = expected[j];
                        expected[j] = temp;
                    }
            if (exports.size() != expected.size()) return false;
            for (std::size_t i = 0; i < exports.size(); ++i) {
                if (exports[i] != expected[i]) return false;
                if (i && !(exports[i - 1] < exports[i])) return false;
            }
            if (!cx::cli::normalize_wasm_exports(exports)) return false;
            if (exports.size() != expected.size()) return false;
            for (std::size_t i = 0; i < exports.size(); ++i)
                if (exports[i] != expected[i]) return false;
        }
    }
    return true;
}

static bool child_matrix() {
    const std::string tokens[] = {"-Wname", "", "--", "--json",
                                  std::string("n\0x", 3)};
    for (std::size_t length = 0; length <= 4; ++length) {
        std::size_t cases = 1;
        for (std::size_t i = 0; i < length; ++i) cases *= 5;
        for (std::size_t code = 0; code < cases; ++code) {
            std::size_t value = code;
            Strings tail;
            for (std::size_t i = 0; i < length; ++i) {
                tail.push_back(tokens[value % 5]);
                value /= 5;
            }
            Strings run = {"cx", "run", "--"};
            for (const auto& token : tail) run.push_back(token);
            Strings child;
            if (!split_command_arguments(run, child) || run.size() != 2 ||
                run[0] != "cx" || run[1] != "run" || child.size() != tail.size())
                return false;
            for (std::size_t i = 0; i < tail.size(); ++i)
                if (child[i] != tail[i]) return false;

            Strings explain = {"cx", "explain", "--", "-Walpha", "--"};
            for (const auto& token : tail) explain.push_back(token);
            child.clear();
            if (!split_command_arguments(explain, child) || explain.size() != 3 ||
                explain[0] != "cx" || explain[1] != "explain" ||
                explain[2] != "Walpha" || child.size() != tail.size())
                return false;
            for (std::size_t i = 0; i < tail.size(); ++i)
                if (child[i] != tail[i]) return false;
        }
    }
    return true;
}

int main() {
    Strings empty, child;
    if (split_command_arguments(empty, child) || !normalize_wasm_exports(empty)) return 1;
    Strings explain = {"cx", "inspect", "explain", "--", "-Wdangling", "-W", "-w", "--json"};
    if (!cx::cli::resolve_path(explain) || explain[1] != "explain") return 2;
    if (split_command_arguments(explain, child) || explain.size() != 6 ||
        explain[2] != "Wdangling" || explain[3] != "W" || explain[4] != "-w" ||
        explain[5] != "--json" || !child.empty()) return 3;
    Strings twice = {"cx", "explain", "--", "-Wformat", "--", "-Wchild"};
    if (!split_command_arguments(twice, child) || twice.size() != 3 || twice[2] != "Wformat" ||
        child.size() != 1 || child[0] != "-Wchild") return 4;
    const char raw[] = {'a', '\0', static_cast<char>(255)};
    const std::string value(raw, 3);
    Strings run = {"cx", "run", "-Wprefix", "--", "--json", "", value, "--", "-Wtail"};
    if (!split_command_arguments(run, child) || run.size() != 3 || run[2] != "-Wprefix" ||
        child.size() != 5 || child[0] != "--json" || !child[1].empty() ||
        child[2] != value || child[3] != "--" || child[4] != "-Wtail") return 5;
    Strings trailing = {"cx", "run", "--"};
    if (!split_command_arguments(trailing, child) || trailing.size() != 2 || !child.empty()) return 6;
    Strings names = {"z,a", "b,a,z", value};
    if (!normalize_wasm_exports(names) || names.size() != 4 ||
        names[0] != "a" || names[1] != value || names[2] != "b" || names[3] != "z") return 7;
    if (!rejects_empty_part("") || !rejects_empty_part(",a") ||
        !rejects_empty_part("a,") || !rejects_empty_part("a,,b")) return 8;
    Strings modules = {"beta", "alpha", "beta", "", ""};
    cx::cli::sort_distinct_names(modules);
    if (modules.size() != 3 || !modules[0].empty() || modules[1] != "alpha" || modules[2] != "beta") return 9;
    const std::string command("explain");
    if (cx::cli::canonical_command(std::string_view(command.data(), command.size())) != "inspect explain") return 10;
    const char* flags[] = {"--entry", "--cwd", "--argv", "--argv0", "--max-steps",
                           "--max-depth", "--max-memory", "--max-objects", "--max-output"};
    const char* keys[] = {"entry", "cwd", "argv", "argv0", "steps", "depth", "memory", "objects", "output"};
    for (unsigned i = 0; i < 9; ++i) {
        const char* key = cx::cli::interpreter_override_key(flags[i]);
        if (!key || std::string(key) != keys[i]) return 11;
    }
    if (cx::cli::interpreter_override_key("--mode") || cx::cli::interpreter_override_key("--max-") ||
        cx::cli::interpreter_override_key("--max-bytes") || cx::cli::interpreter_override_key("--argv0x") ||
        cx::cli::interpreter_override_key(std::string("--cwd\0tail", 10))) return 12;
    if (!export_matrix()) return 13;
    if (!child_matrix()) return 14;
    return 42;
}
