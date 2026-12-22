#pragma once
// SPDX-License-Identifier: Apache-2.0
// Bridge adapters integrating CX Core owning Text and Path with cx-model's
// reusable leaf codec customization hook. Baseline cxcore headers do not
// include this header or depend on cx-model/JSON.
#ifndef CX_CORE_MODEL_BUILDING_MODULE
#include <cx/core/path.hpp>

#include <cx/model.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#endif

namespace cx {

namespace detail {

inline void report_path_error(const PathError &err, model::leaf_context &ctx) {
    const std::optional<std::size_t> off =
        err.has_offset() ? std::optional<std::size_t>(err.offset()) : std::nullopt;
    switch (err.kind()) {
    case PathErrorCode::embedded_nul:
        ctx.error(err.code(), "Path must not contain an embedded NUL character", off);
        return;
    case PathErrorCode::invalid_utf8:
        ctx.error(err.code(), "Path must be valid UTF-8", off);
        return;
    case PathErrorCode::invalid_encoding:
        ctx.error(err.code(), "Native path cannot be losslessly encoded as UTF-8", off);
        return;
    case PathErrorCode::non_relative_join:
        ctx.error(err.code(), "Path join operand must be relative", off);
        return;
    }
    ctx.error(err.code(), "Invalid path value", off);
}

struct text_leaf_codec {
    static constexpr bool supports_length = true;
    static constexpr bool supports_bounds = false;

    static void decode(const json::value &v, Text &out, model::leaf_context &ctx,
                       const model::rules &r) {
        if (!v.is<std::string>()) {
            ctx.error("string_type", "Expected a string");
            return;
        }
        auto checked = Text::from_utf8(std::string_view(v.string()));
        if (!checked) {
            ctx.error(checked.error().code(), "Expected valid UTF-8",
                      checked.error().byte_offset());
            return;
        }
        if (!ctx.check_text_length(checked->code_points(), r)) {
            return;
        }
        out = std::move(*checked);
    }

    static json::value encode(const Text &in, model::leaf_context &ctx,
                              const model::rules &r) {
        if (!ctx.check_text_length(in.code_points(), r)) {
            return json::value(nullptr);
        }
        return json::value(std::string(in.utf8()));
    }

    static json::object schema(const model::rules &r) {
        json::object obj;
        obj["type"] = "string";
        if (r.shortest)
            obj.emplace("minLength", *r.shortest);
        if (r.longest)
            obj.emplace("maxLength", *r.longest);
        obj["x-cx-type"] = "cx.Text";
        return obj;
    }
};

struct path_leaf_codec {
    static constexpr bool supports_length = true;
    static constexpr bool supports_bounds = false;

    static void decode(const json::value &v, Path &out, model::leaf_context &ctx,
                       const model::rules &r) {
        if (!v.is<std::string>()) {
            ctx.error("string_type", "Expected a string");
            return;
        }
        const std::string_view raw(v.string());
        auto checked = Path::from_utf8(raw);
        if (!checked) {
            report_path_error(checked.error(), ctx);
            return;
        }
        if (r.shortest || r.longest) {
            auto tv = TextView::check(raw);
            if (!tv) {
                ctx.error(tv.error().code(), "Expected valid UTF-8",
                          tv.error().byte_offset());
                return;
            }
            if (!ctx.check_text_length(tv->code_points(), r)) {
                return;
            }
        }
        out = std::move(*checked);
    }

    static json::value encode(const Path &in, model::leaf_context &ctx,
                              const model::rules &r) {
        auto txt = in.to_text();
        if (!txt) {
            report_path_error(txt.error(), ctx);
            return json::value(nullptr);
        }
        if (!ctx.check_text_length(txt->code_points(), r)) {
            return json::value(nullptr);
        }
        return json::value(std::string(txt->utf8()));
    }

    static json::object schema(const model::rules &r) {
        json::object obj;
        obj["type"] = "string";
        if (r.shortest)
            obj.emplace("minLength", *r.shortest);
        if (r.longest)
            obj.emplace("maxLength", *r.longest);
        // Static JSON Schema expresses string type, Unicode scalar length
        // bounds, and NUL exclusion. Native platform encoding and separator
        // semantics are runtime/representation limits not statically
        // expressible in JSON Schema (`x-cx-unexpressible`). Filesystem
        // existence and directory containment are never checked by cx::Path or
        // cx-model (`x-cx-not-validated`).
        obj["pattern"] = "^[^\\u0000]*$";
        obj["x-cx-type"] = "cx.Path";
        obj["x-cx-unexpressible"] =
            json::array{"native_utf8_lossless_encoding",
                        "platform_separator_and_lexical_semantics"};
        obj["x-cx-not-validated"] =
            json::array{"filesystem_existence", "filesystem_containment"};
        return obj;
    }
};

} // namespace detail

[[nodiscard]] constexpr detail::text_leaf_codec
cx_leaf_codec(std::type_identity<Text>) noexcept {
    return {};
}

[[nodiscard]] constexpr detail::path_leaf_codec
cx_leaf_codec(std::type_identity<Path>) noexcept {
    return {};
}

} // namespace cx
