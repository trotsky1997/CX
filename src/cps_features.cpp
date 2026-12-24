// SPDX-License-Identifier: Apache-2.0
#include "cps_features.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace cx::cps {
namespace {
struct Standard { const char* name; const char* language; int version; };
constexpr Standard standards[] = {
    {"c_std_90", "c", 90}, {"c_std_99", "c", 99}, {"c_std_11", "c", 11},
    {"c_std_17", "c", 17}, {"c_std_23", "c", 23},
    {"cxx_std_98", "c++", 98}, {"cxx_std_11", "c++", 11}, {"cxx_std_14", "c++", 14},
    {"cxx_std_17", "c++", 17}, {"cxx_std_20", "c++", 20}, {"cxx_std_23", "c++", 23},
    {"cxx_std_26", "c++", 26}
};

Error error(string code, string message) { return Error{std::move(code), std::move(message), {}}; }

bool has_control(std::string_view s) {
    return std::any_of(s.begin(), s.end(), [](unsigned char c) { return c == 0 || c == '\r' || c == '\n'; });
}

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

const Standard* find_standard(std::string_view name) {
    for (const auto& s : standards) if (name == s.name) return &s;
    return nullptr;
}

std::string standard_flag(const string& backend, const Standard& s) {
    const auto b = lower(backend);
    if (s.language == "c") {
        if (b == "msvc") {
            if (s.version == 11) return "/std:c11";
            if (s.version == 17) return "/std:c17";
            return {};
        }
        if (b == "gnu" || b == "clang" || b == "appleclang")
            return "-std=c" + std::to_string(s.version);
        return {};
    }
    if (b == "msvc") {
        if (s.version == 14) return "/std:c++14";
        if (s.version == 17) return "/std:c++17";
        if (s.version == 20) return "/std:c++20";
        if (s.version == 23) return "/std:c++23preview";
        return {};
    }
    if (b == "gnu" || b == "clang" || b == "appleclang")
        return "-std=c++" + std::to_string(s.version);
    return {};
}

Result<void> append_unique(Strings& to, const Strings& from) {
    for (const auto& value : from) {
        if (value.empty() || has_control(value)) return std::unexpected(error("invalid_feature_mapping", "feature mappings must contain nonempty single-line flags"));
        if (std::find(to.begin(), to.end(), value) == to.end()) to.push_back(value);
    }
    return {};
}

Result<void> append_json_flags(Json& target, const Strings& flags) {
    if (!target.is_array()) return std::unexpected(error("invalid_native_arguments", "native argument flags must be arrays"));
    for (const auto& flag : flags) {
        if (std::find(target.begin(), target.end(), Json(flag)) == target.end()) target.push_back(flag);
    }
    return {};
}
}

Result<FeatureTranslation> translate_features(const Usage& usage, const FeatureOptions& options) {
    if (options.language != "c" && options.language != "c++")
        return std::unexpected(error("invalid_feature_language", "language must be c or c++"));
    FeatureTranslation out;
    std::map<string, int, std::less<>> minimum;
    std::set<string, std::less<>> enabled, disabled;
    auto consume = [&](const Strings& names, bool link) -> Result<void> {
        for (const auto& raw : names) {
            if (raw.empty() || has_control(raw)) return std::unexpected(error("invalid_feature", "feature requirement is empty or contains a line break"));
            bool on = true;
            std::string_view name(raw);
            if (name.front() == '+' || name.front() == '-') {
                on = name.front() != '-';
                name.remove_prefix(1);
            }
            if (name.empty()) return std::unexpected(error("invalid_feature", "feature sign must be followed by a name"));
            const string key(name);
            auto& own = on ? enabled : disabled;
            auto& opposite = on ? disabled : enabled;
            if (opposite.contains(key)) return std::unexpected(error("incompatible_feature", "feature is both enabled and disabled: " + key));
            own.insert(key);
            if (const auto* standard = find_standard(name)) {
                if (standard->language != options.language) return std::unexpected(error("incompatible_feature", "standard requirement does not match requested language: " + key));
                if (!on) return std::unexpected(error("incompatible_feature", "a standard minimum requirement cannot be disabled: " + key));
                auto it = minimum.find(standard->language);
                if (it == minimum.end() || standard->version > it->second) minimum[standard->language] = standard->version;
                continue;
            }
            auto it = options.supported.find(key);
            if (it == options.supported.end()) return std::unexpected(error("unknown_feature", "feature is not in the caller support registry: " + key));
            if (!it->second.language.empty() && it->second.language != options.language)
                return std::unexpected(error("incompatible_feature", "registered feature does not match requested language: " + key));
            auto r = append_unique(link ? out.link_flags : out.compile_flags, link ? it->second.link_flags : it->second.compile_flags);
            if (!r) return r;
        }
        return {};
    };
    auto c = consume(usage.compile_features, false); if (!c) return std::unexpected(c.error());
    auto l = consume(usage.link_features, true); if (!l) return std::unexpected(l.error());

    if (!minimum.empty()) {
        const int required = minimum.begin()->second;
        const Standard* selected = nullptr;
        for (const auto& s : standards) if (s.language == options.language && s.version >= required && (!selected || s.version < selected->version)) selected = &s;
        if (!selected) return std::unexpected(error("unsupported_standard", "no known standard satisfies the requested minimum"));
        const auto flag = standard_flag(options.backend, *selected);
        if (flag.empty()) return std::unexpected(error("incompatible_feature", "backend has no declared mapping for required standard"));
        out.compile_flags.push_back(flag);
    }
    out.enabled.assign(enabled.begin(), enabled.end());
    out.disabled.assign(disabled.begin(), disabled.end());
    return out;
}

Result<Json> native_arguments_with_features(const Usage& usage, const string& backend,
                                             const string& language, const FeatureRegistry& registry) {
    auto translated = translate_features(usage, FeatureOptions{backend, language, registry});
    if (!translated) return std::unexpected(translated.error());
    auto native = native_arguments(usage, backend);
    if (!native) return std::unexpected(native.error());
    if (!native->is_object()) return std::unexpected(error("invalid_native_arguments", "native_arguments must return an object"));
    if (!native->contains("compileFlags")) (*native)["compileFlags"] = Json::array();
    if (!native->contains("linkFlags")) (*native)["linkFlags"] = Json::array();
    auto c = append_json_flags((*native)["compileFlags"], translated->compile_flags); if (!c) return std::unexpected(c.error());
    auto l = append_json_flags((*native)["linkFlags"], translated->link_flags); if (!l) return std::unexpected(l.error());
    return *native;
}

} // namespace cx::cps
