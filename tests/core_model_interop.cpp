// SPDX-License-Identifier: Apache-2.0
// Compile this file twice: one ordinary header consumer and one module consumer.
#ifdef CX_MODEL_HEADER_SIDE
#include <cx/core/model.hpp>

// The codec parameter deliberately probes entity identity in the C++ ABI.
// A bridge class attached to the named module has a different mangled name.
bool core_model_header_check(cx::detail::text_leaf_codec, const cx::Text& text) {
    struct Label {
        cx::Text name;
        static constexpr auto cx_fields() {
            return cx::model::fields(cx::model::field<&Label::name>("name"));
        }
    };
    auto parsed = cx::model::validate_json<Label>(R"({"name":"header 小满"})");
    if (!parsed || parsed->name.utf8() != text.utf8()) return false;
    auto encoded = cx::model::dump_json(*parsed);
    if (!encoded) return false;
    auto again = cx::model::validate_json<Label>(*encoded);
    return again && again->name.utf8() == text.utf8() &&
           cx::model::schema<Label>().at("properties").at("name")
               .at("x-cx-type").string() == "cx.Text";
}
#else
import cx.core.model;

bool core_model_header_check(cx::detail::text_leaf_codec, const cx::Text&);

int main() {
    auto text = cx::Text::from_utf8("header 小满");
    if (!text || text->code_points() != 9) return 1;
    return core_model_header_check({}, *text) ? 0 : 2;
}
#endif
