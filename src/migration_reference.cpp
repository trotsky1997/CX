// SPDX-License-Identifier: Apache-2.0
#include "migration_reference.hpp"
#include "migration_ir.hpp"
#include <algorithm>
#include <fstream>
#include <regex>

namespace cx::migration {
namespace {
constexpr size_t database_limit = 32 * 1024 * 1024, entry_limit = 50000, row_limit = 128;
constexpr size_t argument_limit = 4096, command_limit = 65536;
constexpr size_t path_limit = 128 * 1024 * 1024, row_path_limit = 512 * 1024;

// The caller supplies the only files we read. Directory, file, output and
// response-file paths inside each record remain untrusted strings.
string database_bytes(const Path &file) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(file, ec)) || ec)
        fail("migration-reference", "expected a regular compilation database file");
    auto size = fs::file_size(file, ec);
    if (ec || size > database_limit)
        fail("migration-reference", "compilation database exceeds the 32 MiB limit");
    std::ifstream stream(file, std::ios::binary);
    string bytes(static_cast<size_t>(size), '\0');
    if (!stream.read(bytes.data(), static_cast<std::streamsize>(size)) ||
        stream.peek() != std::char_traits<char>::eof() || stream.bad())
        fail("migration-reference", "cannot read a consistent compilation database");
    return bytes;
}
// The DOM callback parser in the bundled nlohmann/json scans all previous
// array elements after every object. Preflight via SAX to enforce limits and
// reject duplicate keys, then build the DOM without callbacks.
class DatabaseCheck final : public nlohmann::json_sax<Json> {
    size_t depth = 0, records = 0, events = 0;
    std::vector<std::set<string_t>> keys;
    bool event() {
        if (depth > 6 || ++events > 2000000)
            fail("migration-reference", "compilation database exceeds the parser limits");
        return true;
    }
    bool value(bool array = false) {
        if ((!depth && !array) || (depth == 1 && ++records > entry_limit))
            fail("migration-reference", "expected an array of at most 50000 compile commands");
        return event();
    }

  public:
    bool null() override { return value(); }
    bool boolean(bool) override { return value(); }
    bool number_integer(number_integer_t) override { return value(); }
    bool number_unsigned(number_unsigned_t) override { return value(); }
    bool number_float(number_float_t, const string_t &) override { return value(); }
    bool string(string_t &) override { return value(); }
    bool binary(binary_t &) override { return value(); }
    bool start_array(size_t) override {
        value(true);
        ++depth;
        return true;
    }
    bool end_array() override {
        --depth;
        return event();
    }
    bool start_object(size_t) override {
        value();
        ++depth;
        keys.emplace_back();
        return true;
    }
    bool key(string_t &name) override {
        if (!keys.back().insert(name).second)
            fail("migration-reference", "duplicate key in compilation database");
        return event();
    }
    bool end_object() override {
        keys.pop_back();
        --depth;
        return event();
    }
    bool parse_error(size_t, const std::string &, const Json::exception &) override {
        return false;
    }
};

Json parse_database(const string &bytes) {
    DatabaseCheck check;
    try {
        if (Json::sax_parse(bytes, &check))
            return Json::parse(bytes);
    } catch (const Json::exception &) {
        // The parser's message can contain a private command or argument.
    }
    fail("migration-reference", "invalid compilation database JSON");
}
bool sensitive_syntax(const string &value) {
    if (value.find_first_of("\r\n$\x60") != string::npos || value.contains('\0'))
        return true;
    auto first = value.find('%');
    return first != string::npos && value.find('%', first + 1) != string::npos;
}
string field(const Json &entry, const string &key) {
    if (!entry.contains(key) || !entry.at(key).is_string())
        return {};
    auto &value = entry.at(key).get_ref<const string &>();
    return value.size() <= command_limit ? value : string{};
}
struct Unsupported {
    string reason;
};
[[noreturn]] void unsupported(const string &why) { throw Unsupported{why}; }
string relative(const Path &base, const Path &directory, const string &name,
                const string &outside) {
    if (name.empty() || sensitive_syntax(name))
        unsupported("dynamic-path");
    auto file = (directory / path(name)).lexically_normal();
    if (!file.has_filename() && file != file.root_path())
        file = file.parent_path();
    auto rel = file.lexically_relative(base);
    if (rel.empty() || rel.has_root_path() || *rel.begin() == "..")
        unsupported(outside);
    return u8(rel);
}
Strings argv_of(const Json &entry) {
    bool argv = entry.contains("arguments");
    if (argv == entry.contains("command"))
        unsupported("command-shape");
    Strings args;
    if (argv) {
        auto &array = entry.at("arguments");
        if (!array.is_array() || array.size() > argument_limit)
            unsupported("argument-list");
        size_t bytes = 0;
        for (const auto &word : array) {
            if (!word.is_string())
                unsupported("argument-list");
            auto &value = word.get_ref<const string &>();
            if ((bytes += value.size() + 1) > command_limit)
                unsupported("command-limit");
            args.push_back(value);
        }
    } else {
        auto text = field(entry, "command");
        if (sensitive_syntax(text) || text.find_first_of("*?[]~#") != string::npos)
            unsupported("shell-or-environment");
#ifdef _WIN32
        // The supported MinGW subset uses ordinary paths and double quotes.
        // Do not guess at cmd.exe escaping or mixed quoting conventions.
        if (text.contains('\'') || text.contains('^') || text.contains('!') ||
            text.contains("\\\\\""))
            unsupported("shell-or-environment");
#endif
        try {
            args = words(text, Location{"compile_commands.json"}, true);
        } catch (const Error &) {
            unsupported("shell-or-environment");
        }
    }
    if (args.empty() || args.size() > argument_limit)
        unsupported("command-shape");
    for (const auto &word : args) {
        if (word.empty())
            unsupported("empty-argument");
        if (word.starts_with('@') || word.starts_with("-Wl,@") || word.starts_with("-Wp,@"))
            unsupported("response-file");
        if (word == "&&" || sensitive_syntax(word))
            unsupported("shell-or-environment");
    }
    return args;
}
bool cpp_driver(const string &program) {
    auto driver = u8(path(program).filename());
#ifdef _WIN32
    driver = lower(driver);
    if (driver.ends_with(".exe"))
        driver.resize(driver.size() - 4);
    constexpr std::string_view prefix = "x86_64-w64-mingw32-";
#else
    constexpr std::string_view prefix = "x86_64-linux-gnu-";
#endif
    if (driver.starts_with(prefix))
        driver.erase(0, prefix.size());
    static const std::regex known(R"((cc|gcc|clang|c\+\+|g\+\+|clang\+\+|cxc)(-[0-9.]+)?)");
    if (driver.size() > 96 || !std::regex_match(driver, known))
        unsupported("driver-dialect");
    return driver.contains("++") || driver == "cxc";
}
string dialect(string value) {
    static const std::map<string, string> aliases = {
        {"c++0x", "c++11"}, {"c++1y", "c++14"}, {"c++1z", "c++17"}, {"c++2a", "c++20"},
        {"c++2b", "c++23"}, {"c++2c", "c++26"}, {"c++2d", "c++29"}, {"c2x", "c23"},
        {"c18", "c17"},     {"c89", "c90"},     {"c9x", "c99"}};
    bool gnu = value.starts_with("gnu");
    if (gnu)
        value = "c" + value.substr(3);
    if (auto it = aliases.find(value); it != aliases.end())
        value = it->second;
    static const std::regex mode(R"(c(\+\+(11|14|17|20|23|26|29)|90|99|11|17|23))");
    if (value.size() > 12 || !std::regex_match(value, mode))
        unsupported("language-standard");
    return gnu ? "gnu" + value.substr(1) : value;
}

using Dimensions = std::map<string, Strings>;
struct ReferenceUnit {
    size_t index = 0;
    string source, target, issue;
    Dimensions settings;
};

// Keys are source-relative. Comparison never guesses the working directory,
// compiler dialect or language standard based on another record.
ReferenceUnit describe(const Json &row, size_t index, const Path &base, size_t &path_budget,
                       bool native, const string &target = {}) {
    ReferenceUnit result;
    result.index = index;
    result.target = target;
    try {
        string directory = field(row, "directory");
        if (directory.empty() || sensitive_syntax(directory) || !path(directory).is_absolute())
            unsupported("working-directory");
        auto cwd = path(directory).lexically_normal();
        // An entry can repeat thousands of short -I operands beneath a
        // long directory. Bound the expanded work before joining paths.
        size_t remaining = row_path_limit;
        auto resolve = [&](const string &name, const string &reason) {
            auto cost = directory.size() + name.size() + 1;
            if (cost > remaining || cost > path_budget)
                unsupported("normalization-limit");
            remaining -= cost;
            path_budget -= cost;
            return relative(base, cwd, name, reason);
        };
        result.source = resolve(field(row, native ? "source" : "file"), "external-source");
        if (result.source == ".")
            unsupported("source-path");
        if (!native) {
            result.target = field(row, "target");
            if (row.contains("target") &&
                (result.target.empty() || sensitive_syntax(result.target)))
                unsupported("target-identity");
            auto output = field(row, "output");
            if (row.contains("output") && (output.empty() || sensitive_syntax(output)))
                unsupported("output-identity");
            if (!output.empty()) {
                bool cmake = false;
                for (const auto &part : path(output)) {
                    auto component = u8(part);
                    if (cmake && component.size() > 4 && component.ends_with(".dir")) {
                        auto inferred = component.substr(0, component.size() - 4);
                        if (!result.target.empty() && result.target != inferred)
                            unsupported("target-identity");
                        result.target = inferred;
                    }
                    cmake = component == "CMakeFiles";
                }
            }
        }
        auto args = argv_of(row);
        const bool cpp = cpp_driver(args.front());
        auto &dims = result.settings;
        string language, standard;
        bool compile = false, seen_source = false, output = false;
        std::map<string, Strings> definitions;
        for (size_t i = 1; i < args.size(); ++i) {
            const auto &arg = args[i];
            auto operand = [&](size_t offset) -> string {
                if (arg.size() > offset)
                    return arg.substr(offset);
                if (++i == args.size() || args[i].empty())
                    unsupported("missing-operand");
                return args[i];
            };
            if (arg == "-c") {
                compile = true;
            } else if (arg.starts_with("-x")) {
                language = operand(2);
                if (seen_source || (language != "c" && language != "c++"))
                    unsupported("language-mode");
            } else if (arg.starts_with("-std=")) {
                if (!standard.empty())
                    unsupported("language-standard");
                standard = dialect(arg.substr(5));
            } else if (arg.starts_with("-I") || arg.starts_with("-isystem")) {
                bool system = arg.starts_with("-isystem");
                string name = operand(system ? 8 : 2);
                if (name.starts_with('=') || name == "-")
                    unsupported("include-path");
                dims[system ? "systemIncludes" : "includes"].push_back(
                    resolve(name, "external-include"));
            } else if (arg.starts_with("-D") || arg.starts_with("-U")) {
                auto def = operand(2);
                auto eq = def.find('=');
                auto key = def.substr(0, eq);
                static const std::regex simple(R"([a-zA-Z_][a-zA-Z_0-9]*)");
                if (key.size() > 256 || !std::regex_match(key, simple) ||
                    (arg[1] == 'U' && eq != string::npos))
                    unsupported("macro-syntax");
                if (eq == string::npos && arg[1] == 'D')
                    def += "=1";
                definitions[key].push_back(arg.substr(0, 2) + def);
            } else if (arg == "-o" ||
                       (arg.starts_with("-o") && (arg.ends_with(".o") || arg.ends_with(".obj")))) {
                if (output || operand(2).empty())
                    unsupported("output-operand");
                output = true;
            } else if (arg.starts_with("-MF") || arg.starts_with("-MT") || arg.starts_with("-MQ")) {
                (void)operand(3);
            } else if (arg == "-MD" || arg == "-MMD" || arg == "-MP" || arg == "-pipe" ||
                       arg == "-fdiagnostics-color" || arg == "-fdiagnostics-color=auto" ||
                       arg == "-fdiagnostics-color=never" || arg == "-fdiagnostics-color=always") {
                continue;
            } else if (arg.starts_with("-")) {
                // Only accept the same portable GNU options as the native builder.
                // Never include exception messages containing user flags.
                if (arg.size() > 512)
                    unsupported("unsupported-option");
                try {
                    validate_native_option(arg, false);
                } catch (const Error &) {
                    unsupported("unsupported-option");
                }
                auto category = arg.starts_with("-O")   ? "optimization"
                                : arg.starts_with("-g") ? "debug"
                                : (arg.starts_with("-W") || arg == "-w" || arg == "-pedantic" ||
                                   arg == "-pedantic-errors")
                                    ? "warnings"
                                : arg.starts_with("-m") ? "machine"
                                                        : "codeGeneration";
                dims[category].push_back(arg);
            } else {
                if (seen_source || resolve(arg, "source-operand") != result.source)
                    unsupported("source-operand");
                seen_source = true;
            }
        }
        if (!seen_source || !compile)
            unsupported("not-one-compilation");
        if (language.empty())
            language = !cpp && path(result.source).extension() == ".c" ? "c" : "c++";
        if (standard.empty())
            unsupported("implicit-standard");
        if ((language == "c++") != standard.contains("++"))
            unsupported("language-standard");
        dims["language"] = {language};
        dims["standard"] = {standard};
        // Independent macro names commute. Redefinitions of the same name
        // must remain in order, as must flags and search paths within a class.
        for (const auto &[key, actions] : definitions)
            extend(dims["definitions"], actions);
    } catch (const Unsupported &err) {
        result.issue = err.reason;
    } catch (const std::exception &) {
        result.issue = "invalid-record";
    }
    return result;
}

struct Comparison {
    size_t reference = 0, native = 0, matched = 0, differences = 0, uncovered = 0, excluded = 0;
    Json items = Json::array();
    bool truncated = false;
    void issue(const string &kind, const ReferenceUnit *left, const ReferenceUnit *right,
               const string &reason = {}, const Strings &dimensions = {}) {
        if (kind == "uncovered")
            ++uncovered;
        else
            ++differences;
        if (items.size() >= row_limit) {
            truncated = true;
            return;
        }
        Json event = {{"kind", kind}};
        // Never echo a command, macro, arbitrary path or target from an
        // external database. Only candidate-controlled labels are printable.
        if (left)
            event["record"] = left->index;
        if (right) {
            event["source"] = right->source;
            event["target"] = right->target;
        }
        if (!reason.empty())
            event["reason"] = reason;
        if (!dimensions.empty())
            event["dimensions"] = dimensions;
        items.push_back(std::move(event));
    }
    void pair(const ReferenceUnit &left, const ReferenceUnit &right) {
        if (!left.issue.empty() || !right.issue.empty()) {
            issue("uncovered", &left, &right, left.issue.empty() ? right.issue : left.issue);
            return;
        }
        Strings changed;
        if (!left.target.empty() && left.target != right.target)
            changed.push_back("target");
        for (const auto &[key, value] : left.settings) {
            auto other = right.settings.find(key);
            if (other == right.settings.end() || other->second != value)
                changed.push_back(key);
        }
        for (const auto &[key, _] : right.settings)
            if (!left.settings.contains(key))
                changed.push_back(key);
        if (changed.empty())
            ++matched;
        else
            issue("settings", &left, &right, {}, changed);
    }
    void compare(const std::vector<ReferenceUnit> &left, const std::vector<ReferenceUnit> &right,
                 bool unassigned) {
        if (left.empty()) {
            for (const auto &record : right)
                if (unassigned || !record.issue.empty())
                    issue("uncovered", nullptr, &record,
                          record.issue.empty() ? "unassigned-reference" : record.issue);
                else
                    issue("candidate-only", nullptr, &record);
            return;
        }
        if (right.empty()) {
            for (const auto &record : left)
                if (!record.issue.empty())
                    issue("uncovered", &record, nullptr, record.issue);
                else
                    issue("reference-only", &record, nullptr);
            return;
        }
        if (left.size() == 1 && right.size() == 1) {
            pair(left.front(), right.front());
            return;
        }
        // A source may be compiled more than once in one profile. Only pair
        // explicit, unique target identities. Never rely on array order.
        std::map<string, const ReferenceUnit *> by_reference, by_candidate;
        bool ambiguous = false;
        for (const auto &item : left)
            if (item.target.empty() || !by_reference.emplace(item.target, &item).second)
                ambiguous = true;
        for (const auto &item : right)
            if (!by_candidate.emplace(item.target, &item).second)
                ambiguous = true;
        if (ambiguous) {
            for (const auto &record : left)
                issue("uncovered", &record, nullptr, "ambiguous-source");
            return;
        }
        for (const auto &[id, record] : by_reference) {
            auto candidate = by_candidate.find(id);
            if (candidate != by_candidate.end())
                pair(*record, *candidate->second);
            else if (record->issue.empty())
                issue("reference-only", record, nullptr);
            else
                issue("uncovered", record, nullptr, record->issue);
        }
        for (const auto &[id, record] : by_candidate)
            if (!by_reference.contains(id))
                issue("candidate-only", nullptr, record);
    }
    Json result(const Json &digest) {
        return {{"format", "cx-reference-commands/1"},
                {"status", differences ? "different"
                           : uncovered ? "incomplete"
                                       : "match"},
                {"databaseSha256", digest},
                {"executed", false},
                {"referenceRecords", reference},
                {"otherConfigurations", excluded},
                {"candidateUnits", native},
                {"matched", matched},
                {"differences", differences},
                {"uncovered", uncovered},
                {"truncated", truncated},
                {"items", std::move(items)},
                {"scope", "selected source files and explicit GNU C/C++ compile settings"},
                {"notChecked",
                 {"source-version", "compiler-builtins", "toolchain", "environment",
                  "resolved-headers", "generated-bytes", "link", "abi", "install"}}};
    }
};
} // namespace

CommandDatabases read_command_databases(const Strings &inputs, const Strings &profiles) {
    CommandDatabases result;
    size_t bytes = 0, total = 0;
    if (inputs.size() > profiles.size() || inputs.size() > 16)
        fail("migration-reference", "supply at most one database for each configuration");
    for (const auto &value : inputs) {
        string file = value;
        Strings selected;
        for (const auto &profile : profiles)
            if (value.starts_with(profile + "=")) {
                selected.push_back(profile);
                file = value.substr(profile.size() + 1);
                break;
            }
        if (selected.empty()) {
            if (inputs.size() != 1)
                fail("migration-reference", "use CONFIG=FILE for every compilation database");
            selected = profiles;
        }
        if (file.empty())
            fail("migration-reference", "missing compilation database file");
        auto db = std::make_shared<CommandDatabase>();
        db->file = fs::absolute(path(file));
        auto data = database_bytes(db->file);
        if ((bytes += data.size()) > database_limit)
            fail("migration-reference", "combined databases exceed the 32 MiB limit");
        db->digest = hash(data);
        db->records = parse_database(data);
        if ((total += db->records.size()) > entry_limit)
            fail("migration-reference", "combined databases exceed 50000 commands");
        db->require_configuration = selected.size() > 1;
        for (const auto &name : selected)
            if (!result.emplace(name, db).second)
                fail("migration-reference", "duplicate reference configuration");
    }
    return result;
}
Json compare_commands(const CommandDatabases &databases, const string &profile, const Path &root,
                      const Path &candidate, const Json &receipt, const Json &snapshot) {
    Comparison summary;
    size_t path_budget = path_limit;
    struct Group {
        std::vector<ReferenceUnit> reference, native;
    };
    std::map<string, Group> sources;
    for (const auto &[alias, indices] : snapshot.at("targets").items()) {
        if (!receipt.at("origins").contains(alias))
            continue;
        const string target = receipt.at("origins").at(alias).at("target");
        for (const auto &index : indices) {
            const auto &unit = snapshot.at("units").at(index.get<size_t>());
            auto row = describe(unit, ++summary.native, candidate, path_budget, true, target);
            if (row.source.empty())
                summary.issue("uncovered", nullptr, nullptr, "candidate-source");
            else
                sources[row.source].native.push_back(std::move(row));
        }
    }
    if (!databases.contains(profile)) {
        summary.issue("uncovered", nullptr, nullptr, "missing-configuration");
        return summary.result(nullptr);
    }
    const auto &db = *databases.at(profile);
    bool unassigned = false;
    size_t index = 0;
    for (const auto &record : db.records) {
        ReferenceUnit row;
        row.index = ++index;
        auto config = field(record, "configuration");
        if (record.contains("configuration") && !config.empty() && !sensitive_syntax(config) &&
            profile != config) {
            ++summary.excluded;
            continue;
        }
        ++summary.reference;
        if (!record.is_object())
            row.issue = "invalid-record";
        else if ((record.contains("configuration") || db.require_configuration) &&
                 (config.empty() || sensitive_syntax(config)))
            row.issue = "configuration-unknown";
        else
            row = describe(record, index, root, path_budget, false);
        if (row.source.empty()) {
            unassigned = true;
            summary.issue("uncovered", &row, nullptr, row.issue);
        } else
            sources[row.source].reference.push_back(std::move(row));
    }
    if (!summary.native)
        summary.issue("uncovered", nullptr, nullptr, "no-candidate-units");
    for (const auto &[_, group] : sources)
        summary.compare(group.reference, group.native, unassigned);
    return summary.result(db.digest);
}
void recheck_command_databases(const CommandDatabases &databases, Json &verification) {
    bool passed = true;
    std::map<const CommandDatabase *, bool> fresh;
    for (auto &[name, config] : verification.at("profiles").items()) {
        auto &result = config.at("referenceCommands");
        if (databases.contains(name)) {
            const auto &db = *databases.at(name);
            if (!fresh.contains(&db)) {
                try {
                    fresh[&db] = db.digest == hash(database_bytes(db.file));
                } catch (const std::exception &) {
                    fresh[&db] = false;
                }
            }
            if (!fresh.at(&db)) {
                result["status"] = "incomplete";
                result["uncovered"] = result.at("uncovered").get<size_t>() + 1;
                if (result.at("items").size() < row_limit)
                    result["items"].push_back(
                        {{"kind", "uncovered"}, {"reason", "database-changed"}});
                else
                    result["truncated"] = true;
            }
        }
        passed &= result.at("status") == "match";
    }
    verification["referenceCommandsPassed"] = passed;
    verification["canStage"] = verification.at("canStage").get<bool>() && passed;
}
} // namespace cx::migration
