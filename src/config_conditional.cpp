// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"

#include <array>
#include <cstddef>
#include <string_view>
#include <utility>

namespace cx {
namespace {

bool is_conditional_key(std::string_view key) {
    return key == "when" || key == "set" || key == "overlays" ||
           key == "conditions" || key == "conditional";
}

void reject_nested_conditionals(const Json& value, const string& path) {
    if (value.is_object()) {
        for (auto it = value.begin(); it != value.end(); ++it) {
            if (is_conditional_key(it.key())) {
                fail("config_overlay_nested_condition", path + "." + it.key() +
                     " is not allowed inside an overlay set");
            }
            reject_nested_conditionals(it.value(), path + "." + it.key());
        }
    } else if (value.is_array()) {
        for (std::size_t i = 0; i < value.size(); ++i) {
            reject_nested_conditionals(value[i], path + "[" + std::to_string(i) + "]");
        }
    }
}

void validate_when(const Json& when, const string& field) {
    if (!when.is_object()) {
        fail("config_overlay_when", field + " must be an object");
    }
    for (auto it = when.begin(); it != when.end(); ++it) {
        const string& group = it.key();
        if (group != "all" && group != "any" && group != "none") {
            fail("config_overlay_when", field + " has unknown condition group '" + group + "'");
        }
        if (!it.value().is_array()) {
            fail("config_overlay_when", field + "." + group + " must be an array");
        }
        for (std::size_t i = 0; i < it.value().size(); ++i) {
            const Json& predicate = it.value()[i];
            const string predicate_field = field + "." + group + "[" + std::to_string(i) + "]";
            if (!predicate.is_object() || predicate.size() != 2 ||
                !predicate.contains("field") || !predicate.contains("pattern")) {
                fail("config_overlay_predicate", predicate_field +
                     " must contain exactly field and pattern");
            }
            if (!predicate.at("field").is_string() || predicate.at("field").get<string>().empty()) {
                fail("config_overlay_predicate", predicate_field + ".field must be a non-empty string");
            }
            try {
                (void)parse_config_pattern(predicate.at("pattern"), predicate_field + ".pattern");
            } catch (const internal::Failure&) {
                throw;
            }
        }
    }
}

} // namespace

Json apply_pattern_overlays(const Json& configuration, const Json& context,
                            const Json& overlays) {
    if (!overlays.is_array()) {
        fail("config_overlays_type", "configuration overlays must be an array");
    }
    if (overlays.size() > 128) {
        fail("config_overlays_limit", "at most 128 configuration overlays are allowed");
    }

    Json result = configuration;
    Json applied = Json::array();
    for (std::size_t i = 0; i < overlays.size(); ++i) {
        const Json& overlay = overlays[i];
        const string prefix = "overlays[" + std::to_string(i) + "]";
        if (!overlay.is_object()) {
            fail("config_overlay_type", prefix + " must be an object");
        }
        for (auto it = overlay.begin(); it != overlay.end(); ++it) {
            if (it.key() != "id" && it.key() != "when" && it.key() != "set") {
                fail("config_overlay_field", prefix + " has unknown field '" + it.key() + "'");
            }
        }
        if (!overlay.contains("when") || !overlay.contains("set")) {
            fail("config_overlay_required", prefix + " requires when and set");
        }
        string id;
        if (overlay.contains("id")) {
            if (!overlay.at("id").is_string() || overlay.at("id").get<string>().empty()) {
                fail("config_overlay_id", prefix + ".id must be a non-empty string");
            }
            id = overlay.at("id").get<string>();
        }
        const Json& when = overlay.at("when");
        validate_when(when, prefix + ".when");
        const Json& patch = overlay.at("set");
        if (!patch.is_object()) {
            fail("config_overlay_set", prefix + ".set must be an object");
        }
        reject_nested_conditionals(patch, prefix + ".set");

        // A patch may update known configuration roots, but cannot introduce a
        // new root that could represent an unsupported project configuration shape.
        for (auto it = patch.begin(); it != patch.end(); ++it) {
            if (!result.is_object() || !result.contains(it.key())) {
                fail("config_overlay_new_root", prefix + ".set cannot introduce top-level key '" +
                     it.key() + "'");
            }
        }
        if (match_configuration_patterns(context, when)) {
            result.merge_patch(patch);
            if (overlay.contains("id")) {
                applied.push_back(id);
            } else {
                applied.push_back(i);
            }
        }
    }
    return Json{{"configuration", std::move(result)}, {"applied", std::move(applied)}};
}

} // namespace cx
