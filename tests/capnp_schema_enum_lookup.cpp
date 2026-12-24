// SPDX-License-Identifier: Apache-2.0
#if __has_include("cx/model/capnp_schema_enum_lookup.hpp")
#include "cx/model/capnp_schema_enum_lookup.hpp"
#else
#include "support/cx/model/capnp_schema_enum_lookup.hpp"
#endif

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace cx::model::capnp::schema;

void fail_check(const char* expr, const char* file, int line) {
    std::cerr << file << ':' << line << ": check failed: " << expr << '\n';
    std::abort();
}

#define CHECK(expr)                                                                                \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            fail_check(#expr, __FILE__, __LINE__);                                                 \
        }                                                                                          \
    } while (false)

constexpr std::string_view kSchemaFixture = R"capnp(
@0x9123456789abcdef;

enum Color @0x9123456789abcd01 $Meta.palette("rgb") {
  red @0 $Meta.primary("true");
  green @1;
  blue @2 $Meta.cool;
}

struct Outer @0x9123456789abcd02 {
  enum LocalMode $Meta.local {
    disabled @0;
    enabled @1 $Meta.defaultFlag;
  }
  struct Inner {
    enum DeepEnum @0x9123456789abcd04 {
      zero @0;
      one @1;
    }
    deep @0 :DeepEnum;
  }
  mode @0 :LocalMode;
}
)capnp";

Document parse_fixture(std::string_view source) {
    auto parsed = parse(source);
    CHECK(parsed.has_value());
    return std::move(*parsed);
}

void test_top_level_enum_by_path_and_id() {
    const Document doc = parse_fixture(kSchemaFixture);
    const std::vector<std::string> color_path{"Color"};
    constexpr std::uint64_t kColorId = 0x9123456789abcd01ULL;

    const auto by_path = lookup_enum(doc, DeclarationIdentity{color_path});
    const auto by_id = lookup_enum(doc, DeclarationIdentity{kColorId});
    CHECK(by_path.has_value());
    CHECK(by_id.has_value());
    CHECK(by_path->name == "Color");
    CHECK(by_path->declaration_path == color_path);
    CHECK(by_path->declaration_id == kColorId);
    CHECK(by_path->location.line > 1);
    CHECK(by_path->location.offset > 0);
    CHECK(by_path->annotations.size() == 1);
    CHECK(by_path->annotations[0].name == "Meta.palette");
    CHECK(by_path->annotations[0].expression.has_value());
    CHECK(by_path->annotations[0].expression->find("rgb") != std::string::npos);
    CHECK(by_path->enumerators.size() == 3);

    CHECK(by_id->name == by_path->name);
    CHECK(by_id->declaration_path == by_path->declaration_path);
    CHECK(by_id->declaration_id == by_path->declaration_id);
    CHECK(by_id->location.offset == by_path->location.offset);

    const auto red_by_name = lookup_enumerator(doc, DeclarationIdentity{color_path}, EnumeratorIdentity{std::string{"red"}});
    const auto red_by_ord = lookup_enumerator(doc, DeclarationIdentity{kColorId}, EnumeratorIdentity{std::uint16_t{0}});
    CHECK(red_by_name.has_value());
    CHECK(red_by_ord.has_value());
    CHECK(red_by_name->declaration_path == color_path);
    CHECK(red_by_name->declaration_id == kColorId);
    CHECK(red_by_name->declaration_location.offset == by_path->location.offset);
    CHECK(red_by_name->declaration_annotations.size() == 1);
    CHECK(red_by_name->enumerator.name == "red");
    CHECK(red_by_name->enumerator.ordinal == 0);
    CHECK(red_by_name->enumerator.location.line > by_path->location.line);
    CHECK(red_by_name->enumerator.annotations.size() == 1);
    CHECK(red_by_name->enumerator.annotations[0].name == "Meta.primary");
    CHECK(red_by_name->enumerator.annotations[0].expression.has_value());

    CHECK(red_by_ord->enumerator.name == "red");
    CHECK(red_by_ord->enumerator.location.offset == red_by_name->enumerator.location.offset);

    const auto blue_by_name = lookup_enumerator(doc, DeclarationIdentity{kColorId}, EnumeratorIdentity{std::string{"blue"}});
    CHECK(blue_by_name.has_value());
    CHECK(blue_by_name->enumerator.ordinal == 2);
    CHECK(blue_by_name->enumerator.location.offset > red_by_name->enumerator.location.offset);
    CHECK(blue_by_name->enumerator.annotations.size() == 1);
    CHECK(blue_by_name->enumerator.annotations[0].name == "Meta.cool");
    CHECK(!blue_by_name->enumerator.annotations[0].expression.has_value());
}

void test_nested_enum_lookup() {
    const Document doc = parse_fixture(kSchemaFixture);
    const std::vector<std::string> local_mode_path{"Outer", "LocalMode"};
    const std::vector<std::string> deep_enum_path{"Outer", "Inner", "DeepEnum"};
    constexpr std::uint64_t kDeepEnumId = 0x9123456789abcd04ULL;

    const auto local_mode = lookup_enum(doc, DeclarationIdentity{local_mode_path});
    CHECK(local_mode.has_value());
    CHECK(local_mode->name == "LocalMode");
    CHECK(local_mode->declaration_path == local_mode_path);
    CHECK(!local_mode->declaration_id.has_value());
    CHECK(local_mode->annotations.size() == 1);
    CHECK(local_mode->annotations[0].name == "Meta.local");

    const auto enabled = lookup_enumerator(doc, DeclarationIdentity{local_mode_path}, EnumeratorIdentity{std::uint16_t{1}});
    CHECK(enabled.has_value());
    CHECK(!enabled->declaration_id.has_value());
    CHECK(enabled->enumerator.name == "enabled");
    CHECK(enabled->enumerator.ordinal == 1);
    CHECK(enabled->enumerator.annotations.size() == 1);
    CHECK(enabled->enumerator.annotations[0].name == "Meta.defaultFlag");

    const auto deep_by_path = lookup_enum(doc, DeclarationIdentity{deep_enum_path});
    const auto deep_by_id = lookup_enum(doc, DeclarationIdentity{kDeepEnumId});
    CHECK(deep_by_path.has_value());
    CHECK(deep_by_id.has_value());
    CHECK(deep_by_id->declaration_path == deep_enum_path);
    CHECK(deep_by_id->declaration_id == kDeepEnumId);

    const auto one = lookup_enumerator(doc, DeclarationIdentity{kDeepEnumId}, EnumeratorIdentity{std::string{"one"}});
    CHECK(one.has_value());
    CHECK(one->declaration_path == deep_enum_path);
    CHECK(one->enumerator.ordinal == 1);
}

void test_owned_results_survive_document_destruction() {
    std::optional<EnumDescription> owned_enum;
    std::optional<EnumeratorDescription> owned_enumerator;

    {
        std::string source{kSchemaFixture};
        Document doc = parse_fixture(source);
        auto enum_res = lookup_enum(doc, DeclarationIdentity{std::vector<std::string>{"Color"}});
        auto item_res = lookup_enumerator(
            doc,
            DeclarationIdentity{std::uint64_t{0x9123456789abcd01ULL}},
            EnumeratorIdentity{std::string{"green"}});
        CHECK(enum_res.has_value());
        CHECK(item_res.has_value());
        owned_enum = std::move(*enum_res);
        owned_enumerator = std::move(*item_res);
    }

    CHECK(owned_enum->name == "Color");
    CHECK(owned_enum->enumerators.size() == 3);
    CHECK(owned_enum->annotations.size() == 1);
    CHECK(owned_enumerator->declaration_path == std::vector<std::string>{"Color"});
    CHECK(owned_enumerator->declaration_annotations.size() == 1);
    CHECK(owned_enumerator->enumerator.name == "green");
    CHECK(owned_enumerator->enumerator.ordinal == 1);
}

void test_unknown_and_not_an_enumeration() {
    const Document doc = parse_fixture(kSchemaFixture);
    constexpr std::uint64_t kOuterStructId = 0x9123456789abcd02ULL;
    constexpr std::uint64_t kColorId = 0x9123456789abcd01ULL;

    const auto empty_path = lookup_enum(doc, DeclarationIdentity{std::vector<std::string>{}});
    CHECK(!empty_path.has_value());
    CHECK(empty_path.error() == EnumLookupError::unknown_declaration);

    const auto partial_path = lookup_enum(doc, DeclarationIdentity{std::vector<std::string>{"LocalMode"}});
    CHECK(!partial_path.has_value());
    CHECK(partial_path.error() == EnumLookupError::unknown_declaration);

    const auto missing_id = lookup_enumerator(
        doc,
        DeclarationIdentity{std::uint64_t{0x1234567890abcdefULL}},
        EnumeratorIdentity{std::uint16_t{0}});
    CHECK(!missing_id.has_value());
    CHECK(missing_id.error() == EnumLookupError::unknown_declaration);

    const auto struct_by_path = lookup_enum(doc, DeclarationIdentity{std::vector<std::string>{"Outer"}});
    CHECK(!struct_by_path.has_value());
    CHECK(struct_by_path.error() == EnumLookupError::not_an_enumeration);

    const auto struct_by_id = lookup_enumerator(
        doc,
        DeclarationIdentity{kOuterStructId},
        EnumeratorIdentity{std::string{"mode"}});
    CHECK(!struct_by_id.has_value());
    CHECK(struct_by_id.error() == EnumLookupError::not_an_enumeration);

    const auto unknown_name = lookup_enumerator(
        doc,
        DeclarationIdentity{kColorId},
        EnumeratorIdentity{std::string{"yellow"}});
    CHECK(!unknown_name.has_value());
    CHECK(unknown_name.error() == EnumLookupError::unknown_enumerator);

    const auto empty_name = lookup_enumerator(
        doc,
        DeclarationIdentity{kColorId},
        EnumeratorIdentity{std::string{}});
    CHECK(!empty_name.has_value());
    CHECK(empty_name.error() == EnumLookupError::unknown_enumerator);

    const auto unknown_ord = lookup_enumerator(
        doc,
        DeclarationIdentity{kColorId},
        EnumeratorIdentity{std::uint16_t{42}});
    CHECK(!unknown_ord.has_value());
    CHECK(unknown_ord.error() == EnumLookupError::unknown_enumerator);
}

void test_ambiguous_declaration_and_enumerator() {
    Document doc = parse_fixture(kSchemaFixture);
    Document extra = parse_fixture(R"capnp(
@0x9123456789abcde0;
enum Color @0x9123456789abcd01 {
  red @0;
}
)capnp");

    CHECK(extra.declarations.size() == 1);
    doc.declarations.push_back(extra.declarations.front());

    const auto ambig_decl_path = lookup_enum(doc, DeclarationIdentity{std::vector<std::string>{"Color"}});
    CHECK(!ambig_decl_path.has_value());
    CHECK(ambig_decl_path.error() == EnumLookupError::ambiguous_declaration);

    const auto ambig_decl_id = lookup_enumerator(
        doc,
        DeclarationIdentity{std::uint64_t{0x9123456789abcd01ULL}},
        EnumeratorIdentity{std::uint16_t{0}});
    CHECK(!ambig_decl_id.has_value());
    CHECK(ambig_decl_id.error() == EnumLookupError::ambiguous_declaration);

    const std::vector<std::string> local_mode_path{"Outer", "LocalMode"};
    CHECK(doc.declarations.size() >= 2);
    auto& local_mode = doc.declarations[1].nested[0];
    CHECK(local_mode.name == "LocalMode");
    Enumerator dup_name = local_mode.enumerators[0];
    dup_name.ordinal = 99;
    local_mode.enumerators.push_back(std::move(dup_name));

    Enumerator dup_ord = local_mode.enumerators[1];
    dup_ord.name = "alternateEnabled";
    local_mode.enumerators.push_back(std::move(dup_ord));

    const auto ambig_name = lookup_enumerator(
        doc,
        DeclarationIdentity{local_mode_path},
        EnumeratorIdentity{std::string{"disabled"}});
    CHECK(!ambig_name.has_value());
    CHECK(ambig_name.error() == EnumLookupError::ambiguous_enumerator);

    const auto ambig_ord = lookup_enumerator(
        doc,
        DeclarationIdentity{local_mode_path},
        EnumeratorIdentity{std::uint16_t{1}});
    CHECK(!ambig_ord.has_value());
    CHECK(ambig_ord.error() == EnumLookupError::ambiguous_enumerator);

    const auto still_unique = lookup_enumerator(
        doc,
        DeclarationIdentity{local_mode_path},
        EnumeratorIdentity{std::string{"alternateEnabled"}});
    CHECK(still_unique.has_value());
    CHECK(still_unique->enumerator.ordinal == 1);
}

} // namespace

int main() {
    test_top_level_enum_by_path_and_id();
    test_nested_enum_lookup();
    test_owned_results_survive_document_destruction();
    test_unknown_and_not_an_enumeration();
    test_ambiguous_declaration_and_enumerator();
    return 0;
}
