#include "manifest.hpp"
#ifdef CX_EMBED_SCHEMA
namespace cx {
inline constexpr unsigned char schema[] = {
#embed "../schema/cx.schema.json" suffix(, )
    0};
} // namespace cx
#else
#include "schema.hpp"
#endif
#include <algorithm>
#include <regex>

namespace cx {
const Json &manifest_schema() {
    static const auto spec = Json::parse(schema, schema + sizeof(schema) - 1);
    return spec;
}
namespace {
const Json &definition(const string &name) { return manifest_schema().at("$defs").at(name); }
} // namespace

namespace {
struct FieldError : internal::Failure {
    string field, reason;
    bool key;
    FieldError(const string &path, const string &message, bool key_position)
        : internal::Failure("toml", path + ": " + message), field(path), reason(message),
          key(key_position) {}
};
[[noreturn]] void invalid(const string &field, const string &reason, bool key = false) {
    throw FieldError(field, reason, key);
}
string child_path(const string &prefix, const string &name) {
    return (prefix.empty() ? "" : prefix + ".") + toml_key(name);
}

[[noreturn]] void locate(const FieldError &issue, const Path &main, const Path &conflict = {}) {
    Json at = {{"file", u8(main)}, {"field", issue.field}};
    Json related = Json::array();
    size_t best = 0;
    // Re-read source ranges only on the error path. A valid build does no
    // extra parsing, and a concurrently edited file cannot hide the error.
    try {
        for (auto &file :
             manifest_files(main.parent_path().empty() ? Path(".") : main.parent_path())) {
            auto place = manifest_location(file, issue.field, issue.key);
            if (!place.is_null()) {
                auto found = place.at("field").get<string>();
                if (!conflict.empty() && file != conflict) {
                    if (found == issue.field)
                        related.push_back(place);
                } else if (found.size() > best) {
                    best = found.size();
                    at = place;
                    at["field"] = issue.field;
                }
            }
            if (file == conflict || (conflict.empty() && best == issue.field.size()))
                break;
        }
    } catch (const std::exception &) {
        // Keep the original validation error even if the source disappeared.
    }
    throw ManifestProblem(issue.reason, std::move(at), std::move(related));
}
// These are the schema keywords used by cx.schema.json. Both directions use
// the same descriptors. Domain data (case inputs, names and user maps) is
// deliberately left untouched by the public field-name translation.
Json project_value(const Json &rule, const Json &v, const string &where, bool reverse) {
    if (rule.contains("$ref")) {
        auto ref = rule.at("$ref").get<string>();
        auto result = project_value(definition(ref.substr(ref.rfind('/') + 1)), v, where, reverse);
        for (const auto &key : rule.value("required", Strings{}))
            if (!(reverse ? result : v).contains(key))
                invalid(child_path(where, key), "required field is missing");
        return result;
    }
    if (rule.contains("oneOf")) {
        for (auto &r : rule.at("oneOf"))
            if ((v.is_string() && r.at("type") == "string") ||
                (v.is_array() && r.at("type") == "array") ||
                (v.is_object() && r.at("type") == "object" &&
                 (!r.contains("x-cx-when") || v.contains(r.at("x-cx-when").get<string>()))))
                return project_value(r, v, where, reverse);
        invalid(where, rule.at("oneOf").at(0).at("type") == "string"
                           ? "expected a dependency version, registry coordinate or Git table"
                           : "expected a table or an array of tables");
    }
    if (rule.contains("enum") &&
        std::find(rule.at("enum").begin(), rule.at("enum").end(), v) == rule.at("enum").end())
        invalid(where, "expected one of " + rule.at("enum").dump());
    if (rule.contains("type") && rule.at("type").is_array()) {
        // Current generator provenance is a type union: unstructured
        // object or array. Select its declared type before normal projection.
        for (const auto &choice : rule.at("type")) {
            if ((choice == "object" && v.is_object()) ||
                (choice == "array" && v.is_array())) {
                auto selected = rule;
                selected["type"] = choice;
                return project_value(selected, v, where, reverse);
            }
        }
        invalid(where, "expected a table or an array");
    }
    const auto type = rule.value("type", "");
    if (type.empty())
        return v;
    if (type == "number" || type == "integer") {
        if (type == "integer" && !v.is_number_integer())
            invalid(where, "expected an integer");
        if (!v.is_number())
            invalid(where, "expected a number in the declared range");
        const auto minimum = rule.find("minimum"), maximum = rule.find("maximum");
        const bool below = minimum != rule.end() && v < *minimum;
        const bool above = maximum != rule.end() && v > *maximum;
        if (below || above) {
            if (type == "number") invalid(where, "expected a number in the declared range");
            if (minimum != rule.end() && maximum != rule.end())
                invalid(where, "outside " + minimum->dump() + ".." + maximum->dump());
            if (below) invalid(where, "must be at least " + minimum->dump());
            invalid(where, "must be at most " + maximum->dump());
        }
    } else if (type == "boolean") {
        if (!v.is_boolean())
            invalid(where, "expected true or false");
    } else if (type == "string") {
        if (!v.is_string())
            invalid(where, "expected a string");
        const auto &text = v.get_ref<const string &>();
        if (text.size() > rule.value("maxLength", text.size()))
            invalid(where, "string exceeds maximum length");
        if (text.size() < rule.value("minLength", 0u))
            invalid(where, "must not be empty");
        if (rule.contains("pattern")) {
            thread_local std::map<string, std::regex> patterns;
            const auto &p = rule.at("pattern").get_ref<const string &>();
            if (text.size() > 2048 ||
                !std::regex_match(text, patterns.try_emplace(p, p).first->second))
                invalid(where, "expected a string matching " + p);
        }
    } else if (type == "array") {
        if (!v.is_array())
            invalid(where, "expected an array");
        if (v.size() < rule.value("minItems", 0u))
            invalid(where, "array must not be empty");
        if (!rule.contains("items"))
            return v; // Opaque provenance arrays have no item schema.
        Json result = Json::array();
        for (size_t i = 0; i < v.size(); ++i)
            result.push_back(project_value(rule.at("items"), v.at(i),
                                           where + "[" + std::to_string(i) + "]", reverse));
        return result;
    } else if (type == "object") {
        if (!v.is_object())
            invalid(where, "expected a table");
        if (v.size() < rule.value("minProperties", 0u))
            invalid(where, "table must not be empty");
        if (!rule.contains("properties") && !rule.contains("additionalProperties"))
            return v;
        Json result = Json::object();
        for (auto &[key, item] : v.items()) {
            string field = key;
            const Json *sub = nullptr;
            if (rule.contains("properties")) {
                const auto &props = rule.at("properties");
                if (reverse) {
                    for (auto &[public_name, r] : props.items())
                        if (key == r.value("x-cx-field", public_name)) {
                            field = public_name;
                            sub = &r;
                            break;
                        }
                } else if (props.contains(key)) {
                    sub = &props.at(key);
                    field = sub->value("x-cx-field", key);
                }
            }
            if (!sub) {
                if (!rule.contains("additionalProperties") ||
                    rule.at("additionalProperties") == false)
                    invalid(child_path(where, key), "unknown field", true);
                if (rule.contains("propertyNames"))
                    project_value(rule.at("propertyNames"), key, child_path(where, key), reverse);
                sub = &rule.at("additionalProperties");
            }
            result[field] = project_value(*sub, item, child_path(where, key), reverse);
        }
        for (auto &key : rule.value("required", Strings{}))
            if (!(reverse ? result : v).contains(key))
                invalid(child_path(where, key), "required field is missing");
        return result;
    } else
        invalid(where, "unsupported schema type " + type);
    return v;
}
// Normalize each document before overlaying fragments. A managed pin uses
// the canonical name even when the project uses a target triple.
void canonical_targets(Json &table, bool families = false) {
    if (!table.is_object())
        return; // The schema will diagnose incorrect types.
    Json entries = Json::object();
    for (const auto &[key, value] : table.items()) {
        bool family =
            families && (key == "linux" || key == "windows" || key == "macos" || key == "wasi");
        const auto id = family ? key : machine(key).id;
        if (entries.contains(id))
            fail("target", "use just one spelling of " + id);
        entries[id] = value;
    }
    table = std::move(entries);
}
void canonical_manifest_targets(Json &doc) {
    if (doc.contains("target"))
        canonical_targets(doc["target"], true);
    if (doc.contains("release"))
        canonical_targets(doc["release"]);
    for (auto parent : {"policy", "native"})
        if (doc.contains(parent) && doc.at(parent).contains("target"))
            canonical_targets(doc[parent]["target"]);
}
void merge_file(Json &base, const Json &extra, const string &location) {
    for (auto &[key, value] : extra.items()) {
        if (!base.contains(key))
            base[key] = value;
        else if (base.at(key).is_object() && value.is_object())
            merge_file(base[key], value, child_path(location, key));
        else
            invalid(child_path(location, key),
                    "field was already declared in another manifest fragment", true);
    }
}
} // namespace
std::vector<Path> manifest_files(const Path &folder) {
    auto primary = folder / "cx.toml";
    if (!fs::is_regular_file(primary))
        fail("manifest", "missing " + u8(primary));
    std::vector<Path> fragments{primary};
    for (const auto &f : fs::directory_iterator(folder)) {
        auto name = u8(f.path().filename());
        if (name != "cx.toml" && name.starts_with("cx.") && name.ends_with(".toml"))
            fragments.push_back(f.path());
    }
    std::sort(fragments.begin() + 1, fragments.end());
    return fragments;
}
Json read_manifest(const Path &folder) {
    Json result = Json::object();
    for (auto &file : manifest_files(folder)) {
        if (fs::is_symlink(file) || !fs::is_regular_file(file) ||
            fs::file_size(file) > 32 * 1024 * 1024)
            fail("toml", "expected an ordinary manifest file " + u8(file));
        try {
            auto part = parse_toml(read(file), u8(file));
            canonical_manifest_targets(part);
            merge_file(result, part, "");
        } catch (const FieldError &issue) {
            locate(issue, folder / "cx.toml", file);
        }
    }
    return result;
}
Json check_manifest(const Json &raw, const Path &source, bool workspace) {
    Json doc;
    try {
        doc = project_value(definition(workspace ? "root" : "project"), raw, "", false);
    } catch (const FieldError &issue) {
        locate(issue, source);
    }
    if (!workspace) {
        auto package = doc.at("package");
        doc.erase("package");
        doc.update(package);
        if (!doc.contains("version"))
            doc["version"] = "0.1.0";
    } else {
        if (doc.at("workspace").contains("publish")) {
            doc["publish"] = doc.at("workspace").at("publish");
            doc["workspace"].erase("publish");
        } else
            doc["publish"] = Json::array();
        for (auto key : {"experiments", "release", "sources", "policy"})
            if (!doc.contains(key))
                doc[key] = Json::object();
    }
    return doc;
}
Json manifest_document(const Json &config, bool workspace) {
    Json data = config;
    if (workspace) {
        if (data.contains("publish")) {
            data["workspace"]["publish"] = data.at("publish");
            data.erase("publish");
        }
    } else {
        data["package"] = Json::object();
        for (auto &[key, _] : definition("package").at("properties").items())
            if (data.contains(key)) {
                data["package"][key] = data.at(key);
                data.erase(key);
            }
    }
    return project_value(definition(workspace ? "root" : "project"), data, "cx.toml", true);
}
} // namespace cx
