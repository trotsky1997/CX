// SPDX-License-Identifier: Apache-2.0
#include "cmake_presets.hpp"
#include "cmake_frontend.hpp"
#include "migration_json.hpp"
#include <array>

namespace cx::migration {
namespace {
constexpr size_t file_limit = 32, preset_limit = 512, field_limit = 16384;

[[noreturn]] void invalid(const Location &at, const string &message) {
    at.error(message, "preset");
}
void keys(const Json &object, const Location &at, std::initializer_list<std::string_view> allowed) {
    if (!object.is_object())
        invalid(at, "expected an object in the shared configure presets");
    for (const auto &[key, value] : object.items())
        if (std::ranges::find(allowed, key) == allowed.end())
            invalid(at, "unsupported field in shared configure presets");
}
const Json &member(const Json &obj, const string &key, const Location &at) {
    if (!obj.is_object() || !obj.contains(key))
        invalid(at, "missing required preset field " + key);
    return obj.at(key);
}
string text(const Json &value, const Location &at) {
    if (!value.is_string())
        invalid(at, "expected a string in shared configure presets");
    const auto &s = value.get_ref<const string &>();
    if (s.size() > field_limit || s.contains('\0') || s.find_first_of("\r\n") != string::npos)
        invalid(at, "oversized or multiline preset field");
    return s;
}
string preset_name(const Json &value, const Location &at) {
    auto name = text(value, at);
    if (name.empty() || name.size() > 128 || name.starts_with('-') ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                               "0123456789_+-.") != string::npos ||
        credential(name + "="))
        invalid(at, "use a public preset name with letters, digits or _ + - .");
    return name;
}
int version_field(const Json &number, const Location &at) {
    if (!number.is_number_integer() || number < 0 || number > 100000)
        invalid(at, "invalid CMake preset schema or required version");
    return number.get<int>();
}
struct Declaration {
    Json fields;
    Location at;
    int version;
};

// Keep the metadata and diagnostic location of each inherited field.
// Expansion uses the final selection, after merging every parent.
using Origins = std::map<string, const Declaration *>;
struct Resolved {
    Origins settings, cache, environment;
    Strings ancestors;
};
class Presets {
    Context &ctx;
    Path source;
    std::map<string, Declaration> definitions;
    std::map<string, std::set<string>> includes;
    std::set<string> loading, resolving;
    std::map<string, Resolved> resolved;
    size_t total = 0, inherited_entries = 0;

    void load(const string &file, int depth) {
        Location at{file};
        if (loading.contains(file))
            invalid(at, "cycle in configure preset includes");
        if (includes.contains(file))
            return;
        if (depth > 12 || includes.size() >= file_limit)
            invalid(at, "configure preset include limit exceeded");
        auto filename = path(file);
        if (lower(u8(filename.filename())) == "cmakeuserpresets.json" ||
            lower(u8(filename.extension())) != ".json")
            invalid(at, "include only shared JSON files. User presets are private");
        auto body = ctx.load(ctx.root / filename, at);
        if ((total += body.size()) > 2 * 1024 * 1024)
            invalid(at, "shared configure presets exceed 2 MiB");
        Json doc;
        try {
            doc = parse_migration_json(body, {JsonRoot::object, 128, 40, 200000});
        } catch (JsonIssue issue) {
            if (issue == JsonIssue::duplicate)
                invalid(at, "duplicate key in shared configure presets");
            invalid(at, "invalid or oversized shared configure presets JSON");
        }
        keys(doc, at,
             {"version", "cmakeMinimumRequired", "vendor", "include", "configurePresets",
              "buildPresets", "testPresets", "packagePresets", "workflowPresets", "$schema",
              "$comment"});
        auto version = version_field(member(doc, "version", at), at);
        if (version < 1 || version > 10)
            invalid(at, "this frontend supports CMake preset schema versions 1 through 10");
        if (doc.contains("cmakeMinimumRequired")) {
            const auto &required = doc.at("cmakeMinimumRequired");
            keys(required, at, {"major", "minor", "patch"});
            std::array<int, 3> parts{};
            size_t i = 0;
            for (auto part : {"major", "minor", "patch"})
                parts[i++] = required.contains(part) ? version_field(required.at(part), at) : 0;
            if (parts > std::array{3, 31, 0})
                invalid(at, "preset requires a newer language model than CMake 3.31.0");
        }
        loading.insert(file);
        auto &visible = includes[file];
        visible.insert(file);
        if (doc.contains("include")) {
            const auto &paths = doc.at("include");
            if (version < 4 || !paths.is_array() || paths.size() > file_limit)
                invalid(at, "preset includes require a bounded list in schema version 4 or later");
            for (const auto &item : paths) {
                auto name = text(item, at);
                if (name.empty() || name.size() > 512 || path(name).has_root_path() ||
                    name.find_first_of("$\\:") != string::npos || credential(name))
                    invalid(at,
                            "include a literal shared JSON path relative to the declaring file");
                if (lower(u8(path(name).filename())) == "cmakeuserpresets.json")
                    invalid(at, "user presets are private and cannot be included");
                auto child = ctx.file(ctx.root / filename.parent_path(), name, at);
                load(child, depth + 1);
                visible.insert(includes.at(child).begin(), includes.at(child).end());
            }
        }
        if (doc.contains("configurePresets")) {
            auto &list = doc.at("configurePresets");
            if (!list.is_array() || list.size() + definitions.size() > preset_limit)
                invalid(at, "expected at most 512 shared configure presets");
            for (auto &item : list) {
                auto id = preset_name(member(item, "name", at), at);
                if (item.contains("hidden") && !item.at("hidden").is_boolean())
                    invalid(at, "hidden must be a boolean");
                if (!definitions.emplace(id, Declaration{std::move(item), at, version}).second)
                    invalid(at, "duplicate shared configure preset name");
            }
        }
        loading.erase(file);
    }

    const Resolved &resolve(const string &id, const Location &from, int depth) {
        auto it = definitions.find(id);
        if (it == definitions.end() || !includes.at(from.file).contains(it->second.at.file))
            invalid(from, "missing configure preset in this file or its shared includes");
        if (resolved.contains(id))
            return resolved.at(id);
        if (depth > 32 || !resolving.insert(id).second)
            invalid(from, "cyclic or excessive configure preset inheritance");
        const auto &decl = it->second;
        const auto &obj = decl.fields;
        const auto &at = decl.at;
        keys(obj, at,
             {"name", "hidden", "inherits", "condition", "displayName", "description", "vendor",
              "generator", "binaryDir", "cacheVariables", "environment", "warnings", "errors",
              "debug", "$comment"});
        if (decl.version < 3 && obj.contains("condition"))
            invalid(at, "preset conditions require schema version 3 or later");
        Resolved result;
        std::set<string> seen;
        auto remember = [&](const string &name) {
            if (seen.insert(name).second)
                result.ancestors.push_back(name);
        };
        auto inherit = [&](const Json &parent) {
            auto name = preset_name(parent, at);
            const auto &base = resolve(name, at, depth + 1);
            ctx.tick(at, 1 + base.settings.size() + base.cache.size() + base.environment.size() +
                             base.ancestors.size());
            // The first parent wins. Null cache variables mask inherited
            // values, whereas a null condition is never inherited.
            for (const auto &[key, origin] : base.settings)
                if (key != "condition" || !origin->fields.at(key).is_null())
                    result.settings.try_emplace(key, origin);
            result.cache.insert(base.cache.begin(), base.cache.end());
            result.environment.insert(base.environment.begin(), base.environment.end());
            remember(name);
            for (const auto &ancestor : base.ancestors)
                remember(ancestor);
        };
        if (obj.contains("inherits")) {
            const auto &parents = obj.at("inherits");
            if (parents.is_array()) {
                if (parents.size() > 32)
                    invalid(at, "too many direct parents in a configure preset");
                for (const auto &parent : parents)
                    inherit(parent);
            } else
                inherit(parents);
        }
        for (auto key : {"condition", "generator", "binaryDir"})
            if (obj.contains(key))
                result.settings[key] = &decl;
        auto overlay = [&](const string &key, Origins &items) {
            if (!obj.contains(key))
                return;
            const auto &map = obj.at(key);
            if (!map.is_object() || map.size() > 2048)
                invalid(at, "expected a bounded map of preset variables");
            for (const auto &[name, ignored] : map.items()) {
                if (name.empty() || name.size() > 128)
                    invalid(at, "invalid preset variable name");
                items[name] = &decl;
            }
        };
        overlay("environment", result.environment);
        overlay("cacheVariables", result.cache);
        size_t count = result.cache.size() + result.environment.size() + result.settings.size();
        if (count > 4096 || (inherited_entries += count) > 100000)
            invalid(at, "preset inheritance exceeds the variable limit");
        resolving.erase(id);
        return resolved.emplace(id, std::move(result)).first->second;
    }

    struct Evaluation {
        Context &ctx;
        const Path &source;
        const Declaration &selected;
        string name, generator;

        string expand(const Json &raw, const Declaration &origin) const {
            const auto &at = origin.at;
            auto input = text(raw, at);
            string result;
            for (size_t i = 0; i < input.size();) {
                if (input[i] != '$' || i + 1 == input.size()) {
                    result += input[i++];
                    continue;
                }
                auto end = input.find('}', i + 2);
                if (input[i + 1] != '{' || end == string::npos)
                    invalid(at, "environment and vendor expansions are disabled in shared presets");
                auto key = input.substr(i + 2, end - i - 2);
                if (key == "sourceDir")
                    result += u8(source);
                else if (key == "sourceParentDir")
                    result += u8(source.parent_path());
                else if (key == "sourceDirName")
                    result += u8(source.filename());
                else if (key == "presetName")
                    result += name;
                else if (key == "generator")
                    result += generator;
                else if (key == "dollar")
                    result += '$';
                else if (key == "fileDir" && origin.version >= 4)
                    // Schemas through 10 use the selected preset's file,
                    // including when the value was inherited from another file.
                    result += u8((ctx.root / path(selected.at.file)).parent_path());
                else if (key == "hostSystemName" && origin.version >= 3)
#ifdef _WIN32
                    result += "Windows";
                else if (key == "pathListSep" && origin.version >= 5)
                    result += ';';
#else
                    result += "Linux";
                else if (key == "pathListSep" && origin.version >= 5)
                    result += ':';
#endif
                else
                    invalid(at, "unsupported or unavailable preset macro");
                if (result.size() > field_limit)
                    invalid(at, "preset expansion exceeds size limit");
                i = end + 1;
            }
            if (result.size() > field_limit)
                invalid(at, "preset expansion exceeds size limit");
            ctx.tick(at, 1 + result.size());
            return result;
        }

        bool condition(const Json &obj, const Declaration &origin, unsigned depth = 0) const {
            const auto &at = origin.at;
            if (depth > 20)
                invalid(at, "excessive condition nesting");
            if (obj.is_boolean())
                return obj.get<bool>();
            if (obj.is_null() && !depth)
                return true;
            auto get = [&](const string &key) -> const Json & { return member(obj, key, at); };
            auto type = text(get("type"), at);
            if (type == "const") {
                keys(obj, at, {"type", "value"});
                if (!get("value").is_boolean())
                    invalid(at, "a constant condition requires a boolean");
                return get("value").get<bool>();
            }
            if (type == "equals" || type == "notEquals") {
                keys(obj, at, {"type", "lhs", "rhs"});
                return (expand(get("lhs"), origin) == expand(get("rhs"), origin)) ==
                       (type == "equals");
            }
            if (type == "inList" || type == "notInList") {
                keys(obj, at, {"type", "string", "list"});
                auto query = expand(get("string"), origin);
                const auto &list = get("list");
                if (!list.is_array())
                    invalid(at, "membership condition requires an array");
                for (const auto &item : list)
                    if (query == expand(item, origin))
                        return type == "inList";
                return type == "notInList";
            }
            if (type == "matches" || type == "notMatches") {
                keys(obj, at, {"type", "string", "regex"});
                auto value = expand(get("string"), origin);
                auto pattern = expand(get("regex"), origin);
                auto result = cmake::match(pattern, value, at, ctx);
                return (result.start != string::npos) == (type == "matches");
            }
            if (type == "allOf" || type == "anyOf") {
                keys(obj, at, {"type", "conditions"});
                const auto &items = get("conditions");
                if (!items.is_array())
                    invalid(at, "compound condition requires an array");
                for (const auto &item : items)
                    if (condition(item, origin, depth + 1) != (type == "allOf"))
                        return type == "anyOf";
                return type == "allOf";
            }
            if (type == "not") {
                keys(obj, at, {"type", "condition"});
                return !condition(get("condition"), origin, depth + 1);
            }
            invalid(at, "unsupported preset condition");
        }

        static void validate_key(const string &key, const Location &at) {
            if (key.empty() ||
                (key.front() != '_' && !((key.front() >= 'a' && key.front() <= 'z') ||
                                         (key.front() >= 'A' && key.front() <= 'Z'))) ||
                key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                      "0123456789_+-.") != string::npos ||
                credential(key + "="))
                invalid(at, "invalid or sensitive cache variable name");
            auto upper_key = upper(key);
            if (upper_key == "CMAKE_TOOLCHAIN_FILE" || upper_key == "CMAKE_MAKE_PROGRAM" ||
                upper_key == "CMAKE_PROJECT_TOP_LEVEL_INCLUDES" ||
                upper_key == "CMAKE_CONFIGURATION_TYPES" ||
                upper_key.starts_with("CMAKE_USER_MAKE_RULES_OVERRIDE") ||
                (upper_key.starts_with("CMAKE_PROJECT_") &&
                 (upper_key.ends_with("_INCLUDE") || upper_key.ends_with("_INCLUDE_BEFORE"))) ||
                upper_key.ends_with("_COMPILER_LAUNCHER") ||
                upper_key.ends_with("_LINKER_LAUNCHER"))
                invalid(at, "external tools and project hooks are not supported by static presets");
        }

        string cache_value(const string &key, const Declaration &origin) const {
            const auto &at = origin.at;
            validate_key(key, at);
            const auto &raw = origin.fields.at("cacheVariables").at(key);
            const Json *value = &raw;
            if (raw.is_object()) {
                keys(raw, at, {"type", "value"});
                if (raw.contains("type")) {
                    auto type = text(raw.at("type"), at);
                    if (type != "BOOL" && type != "STRING" && type != "PATH" &&
                        type != "FILEPATH" && type != "INTERNAL")
                        invalid(at, "unsupported preset cache variable type");
                }
                value = &member(raw, "value", at);
            }
            if (value->is_boolean())
                return value->get<bool>() ? "TRUE" : "FALSE";
            auto s = expand(*value, origin);
            if (credential(s))
                invalid(at, "sensitive preset variable requires a local configuration");
            return s;
        }
    };

    void select(const string &id, const Location &main, PresetChoices &choices, Json &selected) {
        const auto &fields = resolve(id, main, 0);
        const auto &decl = definitions.at(id);
        const auto &at = decl.at;
        if (decl.fields.value("hidden", false))
            invalid(at, "a hidden preset may be inherited but not selected");
        if (!fields.settings.contains("generator"))
            invalid(at, "select a preset with an explicit GNU-compatible generator");
        const auto &gen = *fields.settings.at("generator");
        auto generator = text(gen.fields.at("generator"), gen.at);
#ifdef _WIN32
        if (generator != "Ninja" && generator != "MinGW Makefiles")
#else
        if (generator != "Ninja" && generator != "Unix Makefiles")
#endif
            invalid(gen.at, "choose a supported single-configuration generator such as Ninja");
        Evaluation eval{ctx, source, decl, id, generator};
        if (fields.settings.contains("condition")) {
            const auto &origin = *fields.settings.at("condition");
            if (!eval.condition(origin.fields.at("condition"), origin))
                invalid(at, "configure preset is disabled by its condition");
        }
        if (fields.settings.contains("binaryDir")) {
            const auto &origin = *fields.settings.at("binaryDir");
            // Validate macro dependencies but never use the upstream path.
            eval.expand(origin.fields.at("binaryDir"), origin);
        } else if (decl.version < 3)
            invalid(at, "binaryDir is required in preset schema versions 1 and 2");
        for (const auto &[key, origin] : fields.environment)
            if (!origin->fields.at("environment").at(key).is_null())
                invalid(origin->at,
                        "the preset depends on an environment. Select a self-contained preset");

        Variables cache;
        Strings keys, overridden;
        for (const auto &[key, origin] : fields.cache) {
            if (origin->fields.at("cacheVariables").at(key).is_null())
                continue;
            cache[key] = eval.cache_value(key, *origin);
            keys.push_back(key);
        }
        for (const auto &[key, value] : ctx.overrides) {
            Evaluation::validate_key(key, at);
            if (cache.contains(key))
                overridden.push_back(key);
            cache[key] = value;
        }
        auto config = ctx.opts.profile;
        if (cache.contains("CMAKE_BUILD_TYPE")) {
            auto value = cache.at("CMAKE_BUILD_TYPE");
            if (!config.empty() && lower(config) != lower(value))
                invalid(at, "--config conflicts with the preset's effective CMAKE_BUILD_TYPE");
            config = value;
        }
        string profile;
        for (string mode : {"Debug", "Release", "MinSizeRel", "RelWithDebInfo"})
            if (lower(config) == lower(mode))
                profile = mode;
        if (profile.empty())
            invalid(at, "use a supported CMAKE_BUILD_TYPE or supply --config for this preset");
        if (!choices.emplace(profile, ConfigurePreset{generator, std::move(cache)}).second)
            invalid(at, "multiple configure presets select the same configuration");
        selected.push_back(
            {{"name", id},
             {"configuration", profile},
             {"file", at.file},
             {"generator", generator},
             {"ancestors", fields.ancestors},
             {"cacheVariables", keys},
             {"commandLineOverrides", overridden},
             {"conditionChecked",
              fields.settings.contains("condition") &&
                  !fields.settings.at("condition")->fields.at("condition").is_null()}});
    }

  public:
    explicit Presets(Context &context)
        : ctx(context), source((ctx.root / path(ctx.entry)).parent_path()) {}
    PresetChoices read(Json &report) {
        Location main{u8((source / "CMakePresets.json").lexically_relative(ctx.root))};
        if (ctx.opts.candidates.size() > 2)
            invalid(main, "select one configure preset or a Debug and Release pair");
        load(main.file, 0);
        PresetChoices choices;
        auto selected = Json::array();
        for (const auto &id : ctx.opts.candidates)
            select(id, main, choices, selected);
        if (choices.size() == 2 && (!choices.contains("Debug") || !choices.contains("Release")))
            invalid(main, "two presets must select Debug and Release");
        report = {{"format", "cx-cmake-presets/1"}, {"selected", std::move(selected)},
                  {"inputs", ctx.sources},          {"executed", false},
                  {"userPresets", false},           {"binaryDirectory", "cx-generated"}};
        ctx.note("Shared CMake configure presets supply explicit cache values and generator names. "
                 "CX keeps its own virtual binary directory and does not run the generator, "
                 "build, test, package or workflow presets.");
        return choices;
    }
};
} // namespace

PresetChoices read_presets(Context &ctx, Json &report) { return Presets(ctx).read(report); }
} // namespace cx::migration
