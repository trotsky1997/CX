#pragma once
#include <cx/json_profile.hpp>
#include <cmath>

namespace cx {
// Absolute tolerance is opt-in. Keys and sequence lengths are always exact.
inline bool value_matches(const nlohmann::json &actual, const nlohmann::json &expected,
                          double tolerance = 0) {
    if (!std::isfinite(tolerance) || tolerance < 0)
        return false;
    if (actual == expected)
        return true;
    if (!tolerance)
        return false;
    if (actual.is_number() && expected.is_number()) {
        auto a = actual.get<long double>(), b = expected.get<long double>();
        return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= tolerance;
    }
    if (actual.size() != expected.size())
        return false;
    if (actual.is_array() && expected.is_array()) {
        for (size_t i = 0; i < actual.size(); ++i)
            if (!value_matches(actual[i], expected[i], tolerance))
                return false;
        return true;
    }
    if (actual.is_object() && expected.is_object()) {
        for (auto &[key, value] : expected.items())
            if (!actual.contains(key) || !value_matches(actual.at(key), value, tolerance))
                return false;
        return true;
    }
    return false;
}
} // namespace cx
