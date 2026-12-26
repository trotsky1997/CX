// SPDX-License-Identifier: Apache-2.0
#include "cps_appendix_export.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace cx::cps {
namespace {
Error export_error(string message) { return {"cps-export", std::move(message), {}}; }

bool valid_name(const string& value) {
    return !value.empty() && std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return (c>='a' && c<='z') || (c>='A' && c<='Z') ||
               (c>='0' && c<='9') || c=='_' || c=='-';
    });
}
} // namespace

Result<std::map<string, Json>> export_split_documents(const Json& description) {
    auto base_result = export_package(description);
    if(!base_result)return std::unexpected(base_result.error());
    Json base=std::move(*base_result);
    const string name=base.at("name").get<string>();
    if(!valid_name(name))return std::unexpected(export_error("package name is not portable for a CPS filename"));
    std::map<string, Json> documents;
    std::map<string, Json> overrides;
    std::set<string> split;
    const std::set<string> supported{"interface","symbolic","archive","dylib","module","executable","jar"};

    for (auto it = base["components"].begin(); it != base["components"].end(); ++it) {
        if (!it.value().is_object() || !supported.contains(it.value().value("type",string{})) ||
            !it.value().contains("configurations") || it.value()["configurations"].is_null())
            continue;
        const Json& configurations = it.value()["configurations"];
        if (!configurations.is_object())
            return std::unexpected(export_error("component configurations must be an object: " + it.key()));
        if(!configurations.empty())split.insert(it.key());
        for (auto cfg = configurations.begin(); cfg != configurations.end(); ++cfg) {
            if (!valid_name(cfg.key()))
                return std::unexpected(export_error("configuration name is not valid for a CPS filename: " + cfg.key()));
            if (!cfg.value().is_object() || cfg.value().contains("type"))
                return std::unexpected(export_error("configuration requires attribute overrides without type"));
            if (!overrides.contains(cfg.key())) overrides[cfg.key()] = Json::object();
            overrides[cfg.key()][it.key()] = cfg.value();
        }
    }

    if(overrides.size()>=Limits{}.max_packages)
        return std::unexpected(export_error("split document count exceeds model budget"));
    for (auto cfg = overrides.begin(); cfg != overrides.end(); ++cfg) {
        Json appendix = {{"name", name}, {"configuration", cfg->first}, {"components", cfg->second}};
        documents.emplace(name + "@" + cfg->first + ".cps", std::move(appendix));
    }
    // Configuration attributes are deliberately absent from the base document.
    for(const auto& component:split)base["components"][component].erase("configurations");
    documents.emplace(name + ".cps", std::move(base));
    return documents;
}

} // namespace cx::cps
