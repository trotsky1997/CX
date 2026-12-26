// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace cx::cps {
namespace {

Error merge_error(const Path& source, string code, string message) {
    return Error{std::move(code), std::move(message), source};
}

string path_name(const Path& path) {
    return path.filename().string();
}

bool valid_name(const string& value) {
    if (value.empty()) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-';
    });
}

struct Appendix {
    string package;
    string configuration;
    bool is_configuration = false;
};

std::optional<Appendix> appendix_name(const Path& path,const string& package) {
    string file=path_name(path);
    if(file.ends_with(".cps")) file.resize(file.size()-4);
    else if(file.ends_with(".json")) file.resize(file.size()-5);
    string lower=package;
    std::transform(lower.begin(),lower.end(),lower.begin(),[](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if ((!file.starts_with(package) && !file.starts_with(lower)) || file.size()<=package.size())
        return std::nullopt;
    const auto suffix=file.substr(package.size());
    if(suffix[0]=='@') {
        const auto configuration=suffix.substr(1);
        if(!valid_name(configuration)) return std::nullopt;
        return Appendix{package,configuration,true};
    }
    if(suffix[0]!='-' && suffix[0]!=':') return std::nullopt;
    const auto at=suffix.find('@');
    const auto appendix=suffix.substr(1,at==string::npos?string::npos:at-1);
    if(!valid_name(appendix)) return std::nullopt;
    if(at==string::npos) return Appendix{package,{},false};
    const auto configuration=suffix.substr(at+1);
    if(!valid_name(configuration)) return std::nullopt;
    return Appendix{package,configuration,true};
}

bool same_json(const Json& a, const Json& b) { return a == b; }

Result<void> merge_object(Json& into, const Json& from, const Path& source,
                          const string& where) {
    if (!from.is_object())
        return std::unexpected(merge_error(source, "invalid-appendix", where + " must be an object"));
    for (auto it = from.begin(); it != from.end(); ++it) {
        const string key = it.key();
        if (!into.contains(key)) {
            into[key] = it.value(); // JSON null is a value and must be retained.
        } else if (into[key].is_object() && it.value().is_object()) {
            auto nested = merge_object(into[key], it.value(), source, where + "." + key);
            if (!nested) return nested;
        } else if (!same_json(into[key], it.value())) {
            return std::unexpected(merge_error(source, "merge-conflict",
                "conflicting value for " + where + "." + key));
        }
    }
    return {};
}

Result<void> merge_components(Json& into, const Json& from, const Path& source) {
    if (!from.is_object())
        return std::unexpected(merge_error(source, "invalid-appendix", "components must be an object"));
    for (auto it = from.begin(); it != from.end(); ++it) {
        const string name = it.key();
        if (!into.contains(name)) {
            into[name] = it.value();
            continue;
        }
        auto merged = merge_object(into[name], it.value(), source, "components." + name);
        if (!merged) return merged;
    }
    return {};
}

Result<void> merge_ordinary(Json& target, const Json& addition, const Path& source) {
    if (!addition.is_object())
        return std::unexpected(merge_error(source, "invalid-appendix", "appendix root must be an object"));
    if(!addition.contains("name")||!addition["name"].is_string()||addition["name"]!=target["name"])
        return std::unexpected(merge_error(source,"identity-mismatch","appendix package name does not match base"));
    for(const auto& [key,value]:addition.items()) {
        if(key=="name"||key=="components"||key=="requires"||key.starts_with("x_"))continue;
        // A supplemental package may repeat base metadata unchanged; it
        // cannot override identity, prefix, version, or target.
        if(!target.contains(key)||target.at(key)!=value)
            return std::unexpected(merge_error(source,"merge-conflict","appendix conflicts with base attribute: "+key));
    }
    for (const auto* key : {"components", "requires"}) {
        if (!addition.contains(key)) continue;
        if (!target.contains(key)||target[key].is_null()) target[key] = Json::object();
        if (string(key) == "components") {
            auto result = merge_components(target[key], addition[key], source);
            if (!result) return result;
        } else {
            auto result = merge_object(target[key], addition[key], source, "requirements");
            if (!result) return result;
        }
    }
    return {};
}

Result<void> merge_configuration(Json& target, const Json& addition,
                                 const string& configuration, const Path& source) {
    if (!addition.is_object())
        return std::unexpected(merge_error(source, "invalid-appendix", "configuration appendix root must be an object"));
    for (auto it = addition.begin(); it != addition.end(); ++it) {
        if (it.key() != "name" && it.key() != "components" && it.key() != "configuration")
            return std::unexpected(merge_error(source, "invalid-appendix",
                "configuration appendix may contain only name, configuration, and components"));
    }
    if (!addition.contains("name") || !addition["name"].is_string() || addition["name"]!=target["name"])
        return std::unexpected(merge_error(source, "identity-mismatch", "appendix package name does not match base"));

    if(!addition.contains("configuration")||!addition.at("configuration").is_string()||
       !valid_name(addition.at("configuration").get<string>()))
        return std::unexpected(merge_error(source,"invalid-appendix","configuration appendix requires configuration identity"));
    const auto selected=addition.at("configuration").get<string>();
    if(selected!=configuration)
        return std::unexpected(merge_error(source,"identity-mismatch","configuration appendix identity disagrees with filename"));
    if (!addition.contains("components")) return {};
    if (!addition["components"].is_object())
        return std::unexpected(merge_error(source, "invalid-appendix", "components must be an object"));
    for (auto it = addition["components"].begin(); it != addition["components"].end(); ++it) {
        if (!it.value().is_object())
            return std::unexpected(merge_error(source, "invalid-appendix", "configuration component must be an object"));
        for (auto attr = it.value().begin(); attr != it.value().end(); ++attr) {
            if (attr.key() == "type" || attr.key()=="configurations" || attr.key()=="file_sets")
                return std::unexpected(merge_error(source, "invalid-appendix", "type is forbidden in configuration components"));
        }
        if (!target["components"].contains(it.key()))
            return std::unexpected(merge_error(source, "unknown-component", "configuration appendix refers to unknown component " + it.key()));
        Json& component = target["components"][it.key()];
        if (!component.is_object())
            return std::unexpected(merge_error(source, "invalid-base", "base component must be an object"));
        if (!component.contains("configurations")) component["configurations"] = Json::object();
        if (!component["configurations"].is_object())
            return std::unexpected(merge_error(source, "invalid-base", "component configurations must be an object"));
        if (!component["configurations"].contains(selected))
            component["configurations"][selected] = Json::object();
        auto result = merge_object(component["configurations"][selected], it.value(), source,
                                   "components." + it.key() + ".configurations." + selected);
        if (!result) return result;
    }
    return {};
}

} // namespace

Result<Json> merge_documents(const Json& base,
                             const std::vector<std::pair<Path, Json>>& supplements,
                             Limits limits) {
    if (!base.is_object())
        return std::unexpected(merge_error({}, "invalid-base", "base document must be an object"));
    if (!base.contains("name") || !base["name"].is_string())
        return std::unexpected(merge_error({}, "invalid-base", "base document must have a string name"));
    Json result = base;
    if (!result.contains("components")||!result["components"].is_object()||
        (result.contains("requires")&&!result["requires"].is_null()&&!result["requires"].is_object()))
        return std::unexpected(merge_error({}, "invalid-base", "components and requires must be objects"));

    if (supplements.size() > limits.max_packages)
        return std::unexpected(merge_error({}, "limit-exceeded", "too many appendix documents"));
    std::size_t bytes = base.dump().size();
    struct Item { const Path* path; const Json* document; Appendix appendix; };
    std::vector<Item> ordinary, configurations;
    for (const auto& [path, document] : supplements) {
        const auto added=document.dump().size();
        if(bytes>limits.max_bytes||added>limits.max_bytes-bytes)
            return std::unexpected(merge_error(path, "limit-exceeded", "merged documents exceed byte limit"));
        bytes += added;
        auto parsed = appendix_name(path,result["name"].get<string>());
        if (!parsed || parsed->package != result["name"].get<string>())
            return std::unexpected(merge_error(path, "invalid-appendix-name", "appendix filename must name the base package"));
        (parsed->is_configuration ? configurations : ordinary).push_back(Item{&path, &document, *parsed});
    }
    auto order = [](const Item& a, const Item& b) { return a.path->generic_string() < b.path->generic_string(); };
    std::sort(ordinary.begin(), ordinary.end(), order);
    std::sort(configurations.begin(), configurations.end(), order);
    for (const Item& item : ordinary) {
        auto merged = merge_ordinary(result, *item.document, *item.path);
        if (!merged) return std::unexpected(merged.error());
    }
    for (const Item& item : configurations) {
        auto merged = merge_configuration(result, *item.document, item.appendix.configuration, *item.path);
        if (!merged) return std::unexpected(merged.error());
    }
    if (result["components"].size() > limits.max_components)
        return std::unexpected(merge_error({}, "limit-exceeded", "component limit exceeded"));
    return result;
}

} // namespace cx::cps
