// SPDX-License-Identifier: Apache-2.0
#include <cx/core/model.hpp>

#include <cstddef>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace m = cx::model;

// Reusability check: a non-cx domain leaf type in its own namespace using the
// documented ADL cx_leaf_codec(std::type_identity<T>) hook.
namespace app {

struct TagId {
    std::string raw;
    bool operator==(const TagId &) const = default;
};

struct TagIdCodec {
    static constexpr bool supports_length = true;

    static void decode(const cx::json::value &v, TagId &out, m::leaf_context &ctx,
                       const m::rules &r) {
        if (!v.is<std::string>()) {
            ctx.error("string_type", "Expected a string");
            return;
        }
        const std::string &s = v.string();
        if (!ctx.check_text_length(s.size(), r)) {
            return;
        }
        for (std::size_t i = 0; i < s.size(); ++i) {
            const char c = s[i];
            const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
            if (!ok) {
                ctx.error("tag_format", "Expected lowercase ASCII tag characters", i);
                return;
            }
        }
        out.raw = s;
    }

    static cx::json::value encode(const TagId &in, m::leaf_context &ctx, const m::rules &r) {
        if (!ctx.check_text_length(in.raw.size(), r)) {
            return cx::json::value(nullptr);
        }
        for (std::size_t i = 0; i < in.raw.size(); ++i) {
            const char c = in.raw[i];
            const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
            if (!ok) {
                ctx.error("tag_format", "Expected lowercase ASCII tag characters", i);
                return cx::json::value(nullptr);
            }
        }
        return cx::json::value(in.raw);
    }

    static cx::json::object schema(const m::rules &r) {
        cx::json::object obj;
        obj["type"] = "string";
        if (r.shortest)
            obj.emplace("minLength", *r.shortest);
        if (r.longest)
            obj.emplace("maxLength", *r.longest);
        obj["pattern"] = "^[a-z0-9-]*$";
        obj["x-app-type"] = "app.TagId";
        return obj;
    }
};

constexpr TagIdCodec cx_leaf_codec(std::type_identity<TagId>) noexcept { return {}; }

} // namespace app

namespace {

void check(int &failures, bool cond, std::string_view msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << '\n';
        ++failures;
    }
}

struct Target {
    cx::Text label;
    cx::Path root;
    std::optional<cx::Path> output;

    static constexpr auto cx_fields() {
        return m::fields(
            m::field<&Target::label>("label").length(1, 32),
            m::field<&Target::root>("root").length(2, 16).describe("Workspace root path"),
            m::field<&Target::output>("output").defaulted());
    }

    bool operator==(const Target &) const = default;
};

struct Job {
    cx::Text title;
    Target target;
    std::optional<cx::Text> note;
    std::vector<cx::Text> tags;
    std::vector<cx::Path> extras;
    std::map<std::string, cx::Text> env_notes;
    app::TagId id{"job-0"};

    static constexpr auto cx_fields() {
        return m::fields(
            m::field<&Job::title>("title").length(2, 6),
            m::field<&Job::target>("target"),
            m::field<&Job::note>("note").defaulted(),
            m::field<&Job::tags>("tags").defaulted(),
            m::field<&Job::extras>("extras").defaulted(),
            m::field<&Job::env_notes>("envNotes").defaulted(),
            m::field<&Job::id>("id").length(1, 16).defaulted());
    }

    bool operator==(const Job &) const = default;
};

struct DefaultInvalidPath {
    cx::Path p;

    static constexpr auto cx_fields() {
        return m::fields(m::field<&DefaultInvalidPath::p>("p").length(2, 8).defaulted());
    }
};

bool has_array_string(const cx::json::array &arr, std::string_view needle) {
    for (std::size_t i = 0; i < arr.size(); ++i) {
        if (arr[i].is<std::string>() && arr[i].string() == needle) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    int failures = 0;
    auto expect = [&](bool cond, std::string_view msg) { check(failures, cond, msg); };

    // 1. Valid nested + optional Text/Path round-trip with multilingual UTF-8.
    {
        const std::string_view raw =
            R"({"title":"小满🚀","target":{"label":"café","root":"src/小满","output":"out/🚀.bin"},)"
            R"("note":"hello 世界","tags":["a","β"],"extras":["sub/file.txt"],)"
            R"("envNotes":{"k":"v"},"id":"job-1"})";
        auto parsed = m::validate_json<Job>(raw);
        expect(parsed.has_value(), "valid nested Job should parse");
        if (parsed) {
            expect(parsed->title.code_points() == 3, "multilingual title code_points == 3");
            expect(parsed->title.byte_size() == 10, "multilingual title byte_size == 10");
            expect(parsed->target.output.has_value(), "optional output should be engaged");
            expect(parsed->note.has_value(), "optional note should be engaged");
            expect(parsed->tags.size() == 2, "vector<Text> size == 2");
            expect(parsed->extras.size() == 1, "vector<Path> size == 1");
            expect(parsed->id.raw == "job-1", "reusable custom leaf TagId decoded");

            auto root_text = parsed->target.root.to_text();
            expect(root_text.has_value(), "valid Path::to_text succeeds");
            if (root_text) {
                expect(root_text->utf8() == "src/小满", "Path preserves UTF-8 content");
            }

            auto wire = m::dump_json(*parsed);
            expect(wire.has_value(), "dump_json succeeds for valid Job");
            if (wire) {
                auto roundtrip = m::validate_json<Job>(*wire);
                expect(roundtrip.has_value(), "validate_json round-trip succeeds");
                if (roundtrip) {
                    expect(*roundtrip == *parsed, "JSON round-trip equals original Job");
                }
            }

            auto val = m::dump(*parsed);
            expect(val.has_value(), "dump(value) succeeds for valid Job");
            if (val) {
                auto roundtrip_val = m::validate<Job>(*val);
                expect(roundtrip_val.has_value(), "validate(value) round-trip succeeds");
                if (roundtrip_val) {
                    expect(*roundtrip_val == *parsed, "value round-trip equals original Job");
                }
            }
        }
    }

    // 2. Null optional Text/Path and defaulted fields.
    {
        const std::string_view raw =
            R"({"title":"ok","target":{"label":"x","root":"ab","output":null},"note":null})";
        auto parsed = m::validate_json<Job>(raw);
        expect(parsed.has_value(), "null optional Text/Path should parse");
        if (parsed) {
            expect(!parsed->target.output.has_value(), "null output yields nullopt");
            expect(!parsed->note.has_value(), "null note yields nullopt");
            expect(parsed->tags.empty(), "defaulted vector<Text> is empty");
            expect(parsed->extras.empty(), "defaulted vector<Path> is empty");
        }
    }

    // 3. Embedded NUL in cx::Text round-trip (must be preserved faithfully).
    {
        const std::string_view raw =
            R"({"title":"a\u0000b\u0000🚀","target":{"label":"l\u0000r","root":"ab"}})";
        auto parsed = m::validate_json<Job>(raw);
        expect(parsed.has_value(), "embedded-NUL Text should parse");
        if (parsed) {
            expect(parsed->title.code_points() == 5, "embedded-NUL title code_points == 5");
            expect(parsed->title.byte_size() == 8, "embedded-NUL title byte_size == 8");
            expect(parsed->title.utf8()[1] == '\0' && parsed->title.utf8()[3] == '\0',
                   "embedded NUL bytes preserved in Text");
            expect(parsed->target.label.byte_size() == 3 && parsed->target.label.utf8()[1] == '\0',
                   "embedded NUL preserved in nested Text");
            auto wire = m::dump_json(*parsed);
            expect(wire.has_value(), "dump_json preserves embedded-NUL Text");
            if (wire) {
                expect(wire->find("\\u0000") != std::string::npos,
                       "serialized JSON escapes embedded NUL as \\u0000");
                auto rt = m::validate_json<Job>(*wire);
                expect(rt.has_value(), "re-parsing embedded-NUL JSON succeeds");
                if (rt) {
                    expect(*rt == *parsed, "embedded-NUL Text round-trips bit-for-bit");
                }
            }
        }
    }

    // 4. cx::Path embedded-NUL rejection with exact field loc, offset, and non-echoing privacy.
    {
        const std::string_view raw =
            R"({"title":"ok","target":{"label":"x","root":"dir/\u0000SECRET_PATH"}})";
        auto parsed = m::validate_json<Job>(raw);
        expect(!parsed.has_value(), "Path with embedded NUL must fail");
        if (!parsed) {
            const auto &errs = parsed.error().errors;
            expect(errs.size() == 1, "exactly one Path NUL error");
            if (errs.size() == 1) {
                expect(errs[0].type == "cx.path.embedded_nul", "error code is cx.path.embedded_nul");
                expect(errs[0].loc == m::location({"target", "root"}),
                       "error loc points to target.root");
                expect(errs[0].offset.has_value(), "error offset present");
                if (errs[0].offset) {
                    expect(*errs[0].offset == 4, "error offset reports NUL byte index 4");
                }
                expect(parsed.error().json().find("SECRET_PATH") == std::string::npos,
                       "Path error JSON never echoes secret input bytes");
            }
        }
    }

    // 5. Invalid UTF-8 bytes in programmatic json::value for Text and Path.
    {
        std::string bad_text = "ok";
        bad_text.push_back(static_cast<char>(0xC0));
        bad_text.push_back(static_cast<char>(0xAF));
        bad_text.append("SECRET_TXT");

        std::string bad_path = "dir";
        bad_path.push_back(static_cast<char>(0xFF));
        bad_path.append("SECRET_PTH");

        cx::json::object target_obj{{"label", "ok"}, {"root", bad_path}};
        cx::json::object job_obj{{"title", bad_text}, {"target", std::move(target_obj)}};
        auto parsed = m::validate<Job>(cx::json::value(std::move(job_obj)));
        expect(!parsed.has_value(), "invalid UTF-8 in json::value must fail");
        if (!parsed) {
            const auto &errs = parsed.error().errors;
            expect(errs.size() == 2, "two invalid UTF-8 errors reported");
            if (errs.size() == 2) {
                expect(errs[0].type == "cx.text.invalid_utf8", "Text invalid UTF-8 code");
                expect(errs[0].loc == m::location({"title"}), "Text invalid UTF-8 loc");
                expect(errs[0].offset.has_value(), "Text invalid UTF-8 offset present");
                if (errs[0].offset) {
                    expect(*errs[0].offset == 2, "Text invalid UTF-8 byte offset == 2");
                }
                expect(errs[1].type == "cx.path.invalid_utf8", "Path invalid UTF-8 code");
                expect(errs[1].loc == m::location({"target", "root"}), "Path invalid UTF-8 loc");
                expect(errs[1].offset.has_value(), "Path invalid UTF-8 offset present");
                if (errs[1].offset) {
                    expect(*errs[1].offset == 3, "Path invalid UTF-8 byte offset == 3");
                }
                const std::string err_json = parsed.error().json();
                expect(err_json.find("SECRET_TXT") == std::string::npos &&
                           err_json.find("SECRET_PTH") == std::string::npos,
                       "UTF-8 error JSON never echoes offending bytes");
            }
        }
    }

    // 6. Wrong input types (strict and coerce modes must NEVER coerce numbers/bools to Text/Path).
    {
        const m::options coerce_opts{.types = m::typing::coerce};
        const std::string_view raw =
            R"({"title":12345,"target":{"label":true,"root":999,"output":false}})";
        for (int pass = 0; pass < 2; ++pass) {
            const m::options opts = (pass == 0) ? m::options{} : coerce_opts;
            auto parsed = m::validate_json<Job>(raw, opts);
            expect(!parsed.has_value(), "non-string Text/Path inputs must be rejected");
            if (!parsed) {
                const auto &errs = parsed.error().errors;
                expect(errs.size() == 4, "all four wrong-type fields reported");
                if (errs.size() == 4) {
                    expect(errs[0].type == "string_type" && errs[0].loc == m::location({"title"}),
                           "number rejected for Text");
                    expect(errs[1].type == "string_type" &&
                               errs[1].loc == m::location({"target", "label"}),
                           "bool rejected for nested Text");
                    expect(errs[2].type == "string_type" &&
                               errs[2].loc == m::location({"target", "root"}),
                           "number rejected for Path");
                    expect(errs[3].type == "string_type" &&
                               errs[3].loc == m::location({"target", "output"}),
                           "bool rejected for optional Path");
                }
            }
        }
        auto null_req = m::validate_json<Job>(
            R"({"title":null,"target":{"label":"ok","root":null}})", coerce_opts);
        expect(!null_req.has_value(), "null for required Text/Path rejected");
        if (!null_req) {
            expect(null_req.error().errors.size() == 2,
                   "two string_type errors for required nulls");
        }
    }

    // 7. Unicode-scalar length rules on decode and encode.
    {
        auto too_short = m::validate_json<Job>(
            R"({"title":"🚀","target":{"label":"ok","root":"🚀"}})");
        expect(!too_short.has_value(), "1-scalar emoji fails minLength=2 on Text and Path");
        if (!too_short) {
            const auto &errs = too_short.error().errors;
            expect(errs.size() == 2, "both title and target.root fail string_too_short");
            if (errs.size() == 2) {
                expect(errs[0].type == "string_too_short" && errs[0].loc == m::location({"title"}),
                       "Text uses Unicode scalar length, not UTF-8 byte count");
                expect(errs[1].type == "string_too_short" &&
                           errs[1].loc == m::location({"target", "root"}),
                       "Path uses Unicode scalar length, not UTF-8 byte count");
            }
        }

        auto too_long = m::validate_json<Job>(
            R"({"title":"1234567","target":{"label":"ok","root":"12345678901234567"}})");
        expect(!too_long.has_value(), "overlong Text and Path fail maxLength");
        if (!too_long) {
            const auto &errs = too_long.error().errors;
            expect(errs.size() == 2, "both title and target.root fail string_too_long");
            if (errs.size() == 2) {
                expect(errs[0].type == "string_too_long", "Text too long");
                expect(errs[1].type == "string_too_long", "Path too long");
            }
        }

        auto bad_default = m::validate_json<DefaultInvalidPath>("{}");
        expect(!bad_default.has_value(), "defaulted empty Path violates length(2, 8)");
        if (!bad_default) {
            expect(bad_default.error().errors.size() == 1 &&
                       bad_default.error().errors[0].type == "string_too_short",
                   "defaulted Path validated via encode");
        }

        auto title_res = cx::Text::from_utf8("1234567");
        auto label_res = cx::Text::from_utf8("ok");
        auto root_res = cx::Path::from_utf8("a");
        expect(title_res.has_value() && label_res.has_value() && root_res.has_value(),
               "construct Core values for encode length test");
        if (title_res && label_res && root_res) {
            Job bad_job{};
            bad_job.title = std::move(*title_res);
            bad_job.target.label = std::move(*label_res);
            bad_job.target.root = std::move(*root_res);
            auto dumped = m::dump_json(bad_job);
            expect(!dumped.has_value(), "dump_json enforces length constraints");
            if (!dumped) {
                const auto &errs = dumped.error().errors;
                expect(errs.size() == 2, "encode catches both title and root length errors");
                if (errs.size() == 2) {
                    expect(errs[0].type == "string_too_long" &&
                               errs[0].loc == m::location({"title"}),
                           "encode reports title string_too_long");
                    expect(errs[1].type == "string_too_short" &&
                               errs[1].loc == m::location({"target", "root"}),
                           "encode reports target.root string_too_short");
                }
            }
        }
    }

    // 8. Error budget (max_errors + truncated), max_depth, max_items, and privacy.
    {
        const std::string_view raw =
            R"({"title":1,"target":{"label":2,"root":"a\u0000SECRET_BUDGET"},"extra":"SECRET_EXTRA"})";
        auto limited = m::validate_json<Job>(raw, m::options{.max_errors = 2});
        expect(!limited.has_value(), "max_errors budget triggers on multiple failures");
        if (!limited) {
            expect(limited.error().errors.size() == 2, "error count capped at max_errors=2");
            expect(limited.error().truncated, "truncated flag set when budget exceeded");
            const std::string err_json = limited.error().json();
            expect(err_json.find("SECRET_BUDGET") == std::string::npos &&
                       err_json.find("SECRET_EXTRA") == std::string::npos,
                   "budgeted error output preserves privacy");
        }

        auto shallow = m::validate_json<Job>(
            R"({"title":"ok","target":{"label":"ok","root":"ab"}})", m::options{.max_depth = 1});
        expect(!shallow.has_value(), "max_depth=1 rejects nested target fields");
        if (!shallow) {
            expect(!shallow.error().errors.empty() &&
                       shallow.error().errors[0].type == "recursion_limit",
                   "max_depth reports recursion_limit");
        }

        auto many_items = m::validate_json<Job>(
            R"({"title":"ok","target":{"label":"ok","root":"ab"},"tags":["a","b"]})",
            m::options{.max_items = 1});
        expect(!many_items.has_value(), "max_items=1 rejects oversized tags/object");
        if (!many_items) {
            expect(!many_items.error().errors.empty() &&
                       many_items.error().errors[0].type == "collection_limit",
                   "max_items reports collection_limit");
        }
    }

    // 9. Native non-UTF-8 Path encoding failure (never replaces bytes).
    {
        auto title_res = cx::Text::from_utf8("ok");
        auto label_res = cx::Text::from_utf8("ok");
#ifdef _WIN32
        std::wstring native_bad = L"dir\\";
        native_bad.push_back(static_cast<wchar_t>(0xD800));
        native_bad.append(L"SECRET_NATIVE.txt");
        auto bad_path_res = cx::Path::native(std::filesystem::path(native_bad));
        constexpr std::string_view expected_code = "cx.path.invalid_encoding";
#else
        std::string native_bad = "dir/";
        native_bad.push_back(static_cast<char>(0xFF));
        native_bad.append("SECRET_NATIVE.txt");
        auto bad_path_res = cx::Path::native(std::filesystem::path(native_bad));
        constexpr std::string_view expected_code = "cx.path.invalid_utf8";
#endif
        expect(title_res.has_value() && label_res.has_value() && bad_path_res.has_value(),
               "native non-UTF-8 Path constructs without NUL");
        if (title_res && label_res && bad_path_res) {
            Job job{};
            job.title = std::move(*title_res);
            job.target.label = std::move(*label_res);
            job.target.root = std::move(*bad_path_res);
            auto dumped = m::dump_json(job);
            expect(!dumped.has_value(),
                   "dump_json rejects native non-UTF-8 Path with structured error");
            if (!dumped) {
                const auto &errs = dumped.error().errors;
                expect(errs.size() == 1, "exactly one native encoding error");
                if (errs.size() == 1) {
                    expect(errs[0].type == expected_code, "native encoding error code matches");
                    expect(errs[0].loc == m::location({"target", "root"}),
                           "native encoding error loc points to target.root");
                    expect(errs[0].offset.has_value(), "native encoding error offset present");
                    if (errs[0].offset) {
                        expect(*errs[0].offset == 4, "native encoding error offset == 4");
                    }
                    expect(dumped.error().json().find("SECRET_NATIVE") == std::string::npos,
                           "native encoding error never echoes path bytes");
                }
            }
        }
    }

    // 10. Schema assertions for Text, Path, optional wrappers, and unexpressible markers.
    {
        const cx::json::value doc = m::schema<Job>();
        expect(doc.at("$schema").string() == "https://json-schema.org/draft/2020-12/schema",
               "schema dialect is Draft 2020-12");

        const auto &props = doc.at("properties");
        const auto &title_schema = props.at("title");
        expect(title_schema.at("type").string() == "string", "Text schema type == string");
        expect(title_schema.at("minLength").integer() == 2, "Text schema minLength == 2");
        expect(title_schema.at("maxLength").integer() == 6, "Text schema maxLength == 6");
        expect(title_schema.at("x-cx-type").string() == "cx.Text", "Text x-cx-type == cx.Text");

        const auto &target_props = props.at("target").at("properties");
        const auto &root_schema = target_props.at("root");
        expect(root_schema.at("type").string() == "string", "Path schema type == string");
        expect(root_schema.at("minLength").integer() == 2, "Path schema minLength == 2");
        expect(root_schema.at("maxLength").integer() == 16, "Path schema maxLength == 16");
        expect(root_schema.at("pattern").string() == "^[^\\u0000]*$",
               "Path schema expresses NUL exclusion pattern");
        expect(root_schema.at("description").string() == "Workspace root path",
               "Path field description preserved alongside leaf schema");
        expect(root_schema.at("x-cx-type").string() == "cx.Path", "Path x-cx-type == cx.Path");
        const auto &unexpr = root_schema.at("x-cx-unexpressible").as<cx::json::array>();
        expect(unexpr.size() == 2, "Path x-cx-unexpressible lists only encoding/separator limits");
        expect(has_array_string(unexpr, "native_utf8_lossless_encoding"),
               "Path schema marks native_utf8_lossless_encoding as unexpressible");
        expect(has_array_string(unexpr, "platform_separator_and_lexical_semantics"),
               "Path schema marks platform_separator_and_lexical_semantics as unexpressible");
        expect(!has_array_string(unexpr, "filesystem_existence_and_containment"),
               "Path x-cx-unexpressible must not imply filesystem checks");

        const auto &not_val = root_schema.at("x-cx-not-validated").as<cx::json::array>();
        expect(not_val.size() == 2, "Path x-cx-not-validated explicitly lists unchecked properties");
        expect(has_array_string(not_val, "filesystem_existence"),
               "Path schema labels filesystem_existence as not validated");
        expect(has_array_string(not_val, "filesystem_containment"),
               "Path schema labels filesystem_containment as not validated");

        const auto &output_any = target_props.at("output").at("anyOf").as<cx::json::array>();
        expect(output_any.size() == 2, "optional Path uses anyOf[Path, null]");
        if (output_any.size() == 2) {
            expect(output_any[0].at("type").string() == "string" &&
                       output_any[0].at("pattern").string() == "^[^\\u0000]*$" &&
                       output_any[0].at("x-cx-type").string() == "cx.Path" &&
                       has_array_string(output_any[0].at("x-cx-not-validated").as<cx::json::array>(),
                                        "filesystem_containment"),
                   "optional Path branch preserves Path schema and x-cx-not-validated");
            expect(output_any[1].at("type").string() == "null", "optional Path allows null");
        }

        const auto &note_any = props.at("note").at("anyOf").as<cx::json::array>();
        expect(note_any.size() == 2, "optional Text uses anyOf[Text, null]");
        if (note_any.size() == 2) {
            expect(note_any[0].at("type").string() == "string" &&
                       note_any[0].at("x-cx-type").string() == "cx.Text",
                   "optional Text branch preserves Text schema");
            expect(note_any[1].at("type").string() == "null", "optional Text allows null");
        }

        // 11. Non-cx domain leaf (app::TagId) decode, encode, and schema verification.
        {
            const auto &id_schema = props.at("id");
            expect(id_schema.at("type").string() == "string", "app::TagId schema type == string");
            expect(id_schema.at("minLength").integer() == 1 &&
                       id_schema.at("maxLength").integer() == 16,
                   "app::TagId schema length bounds");
            expect(id_schema.at("pattern").string() == "^[a-z0-9-]*$",
                   "app::TagId schema pattern");
            expect(id_schema.at("x-app-type").string() == "app.TagId",
                   "app::TagId custom schema metadata");
            expect(id_schema.at("default").string() == "job-0", "app::TagId default value");

            auto direct_ok = m::validate_json<app::TagId>(R"("release-42")");
            expect(direct_ok.has_value(), "app::TagId top-level decode succeeds");
            if (direct_ok) {
                expect(direct_ok->raw == "release-42", "app::TagId decoded value");
                auto dumped = m::dump_json(*direct_ok);
                expect(dumped.has_value(), "app::TagId top-level encode succeeds");
                if (dumped) {
                    expect(*dumped == R"("release-42")", "app::TagId top-level encode round-trips");
                }
            }

            auto bad_tag = m::validate_json<Job>(
                R"({"title":"ok","target":{"label":"ok","root":"ab"},"id":"ok_BAD"})");
            expect(!bad_tag.has_value(), "app::TagId rejects invalid character on decode");
            if (!bad_tag) {
                const auto &errs = bad_tag.error().errors;
                expect(errs.size() == 1, "app::TagId decode produces one error");
                if (errs.size() == 1) {
                    expect(errs[0].type == "tag_format" && errs[0].loc == m::location({"id"}),
                           "app::TagId decode reports tag_format at field id");
                    expect(errs[0].offset.has_value(), "app::TagId decode offset present");
                    if (errs[0].offset) {
                        expect(*errs[0].offset == 2, "app::TagId decode offset == 2");
                    }
                }
            }

            auto bad_enc = m::dump_json(app::TagId{"bad!"});
            expect(!bad_enc.has_value(), "app::TagId rejects invalid character on encode");
            if (!bad_enc) {
                const auto &errs = bad_enc.error().errors;
                expect(errs.size() == 1, "app::TagId encode produces one error");
                if (errs.size() == 1) {
                    expect(errs[0].type == "tag_format", "app::TagId encode reports tag_format");
                    expect(errs[0].offset.has_value(), "app::TagId encode offset present");
                    if (errs[0].offset) {
                        expect(*errs[0].offset == 3, "app::TagId encode offset == 3");
                    }
                }
            }
        }

        const std::string json_text = m::schema_json<Job>();
        expect(!json_text.empty(), "schema_json produces non-empty JSON");
        std::cout << json_text << '\n';
    }

    if (failures != 0) {
        std::cerr << "TOTAL FAILURES: " << failures << '\n';
        return 1;
    }
    std::cout << "CORE_MODEL_OK\n";
    return 0;
}
