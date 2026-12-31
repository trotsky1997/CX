// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_components.hpp"
#include "native_runtime_descriptor_text.hpp"
#include <vector>

int main() {
    using cx::native_runtime_descriptor_list_is;
    using nlohmann::json;

    const auto& components = cx::native_selected_runtime_components();
    if (components.size() != 16) return 1;

    json actual = json::array();
    for (const auto& value : components) actual.push_back(json(value));
    if (!native_runtime_descriptor_list_is(actual, components)) return 2;

    auto expected = components;
    expected[0] = components[1];
    expected[1] = components[0];
    if (native_runtime_descriptor_list_is(actual, expected)) return 3;

    expected = components;
    expected[2] = expected[1];
    if (native_runtime_descriptor_list_is(actual, expected)) return 4;

    expected = components;
    expected.pop_back();
    if (native_runtime_descriptor_list_is(actual, expected)) return 5;

    json wrong_kind = actual;
    wrong_kind[0] = 7;
    if (native_runtime_descriptor_list_is(wrong_kind, components)) return 6;

    wrong_kind = actual;
    wrong_kind[0] = nullptr;
    if (native_runtime_descriptor_list_is(wrong_kind, components)) return 7;

    wrong_kind = actual;
    wrong_kind[0] = true;
    if (native_runtime_descriptor_list_is(wrong_kind, components)) return 8;

    wrong_kind = actual;
    wrong_kind[0] = json::object();
    if (native_runtime_descriptor_list_is(wrong_kind, components)) return 9;

    wrong_kind = actual;
    wrong_kind[0] = json::array();
    if (native_runtime_descriptor_list_is(wrong_kind, components)) return 10;

    wrong_kind = actual;
    wrong_kind[0] = json::array({"core"});
    if (native_runtime_descriptor_list_is(wrong_kind, components)) return 11;

    std::vector<std::string> bytes_expected{std::string("a\0b", 3),
                                            std::string("\xFF", 1)};
    json bytes = json::array();
    for (const auto& value : bytes_expected) bytes.push_back(json(value));
    if (!native_runtime_descriptor_list_is(bytes, bytes_expected)) return 12;

    auto bytes_mismatch = bytes_expected;
    bytes_mismatch[0] = std::string("a\0c", 3);
    if (native_runtime_descriptor_list_is(bytes, bytes_mismatch)) return 13;

    bytes_mismatch = bytes_expected;
    bytes_mismatch[1] = std::string("\xFE", 1);
    if (native_runtime_descriptor_list_is(bytes, bytes_mismatch)) return 14;

    const std::vector<std::string> empty_expected;
    const json empty = json::array();
    if (!native_runtime_descriptor_list_is(empty, empty_expected)) return 15;
    if (native_runtime_descriptor_list_is(json::object(), empty_expected)) return 16;
    if (native_runtime_descriptor_list_is(json::array({""}), empty_expected)) return 17;

    const auto version = json(std::string("v1\0beta", 7));
    if (!cx::native_runtime_descriptor_view_is(version, std::string_view("v1\0beta", 7)) ||
        cx::native_runtime_descriptor_view_is(version, "v1") ||
        cx::native_runtime_descriptor_view_is(json::array(), "") ||
        !cx::native_runtime_descriptor_view_is(json(""), {})) return 18;
    for (std::size_t i = 0; i < components.size(); ++i) {
        auto changed = actual;
        changed[i] = 7;
        if (native_runtime_descriptor_list_is(changed, components)) return 19;
        changed[i] = json(components[i] + std::string("\x80", 1));
        if (native_runtime_descriptor_list_is(changed, components)) return 20;
        json missing = json::array();
        for (std::size_t j = 0; j < components.size(); ++j)
            if (j != i) missing.push_back(json(components[j]));
        if (native_runtime_descriptor_list_is(missing, components)) return 21;
        if (i + 1 < components.size()) {
            changed[i] = json(components[i + 1]);
            changed[i + 1] = json(components[i]);
            if (native_runtime_descriptor_list_is(changed, components)) return 22;
        }
    }
    actual.push_back(json("unexpected"));
    if (native_runtime_descriptor_list_is(actual, components)) return 23;
    return 42;
}
