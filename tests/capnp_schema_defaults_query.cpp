// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_defaults_query.hpp>

#include <cassert>
#include <iostream>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using cx::model::capnp::schema::AbsentDefaultPolicy;
using cx::model::capnp::schema::DefaultQueryErrorCode;
using cx::model::capnp::schema::DefaultQueryOptions;
using cx::model::capnp::schema::DefaultValue;
using cx::model::capnp::schema::FieldLayout;
using cx::model::capnp::schema::FieldStorage;
using cx::model::capnp::schema::LayoutDocument;
using cx::model::capnp::schema::NestedDefaultPolicy;
using cx::model::capnp::schema::ResolvedType;
using cx::model::capnp::schema::StructureLayout;
using cx::model::capnp::schema::UnionDefaultPolicy;
using cx::model::capnp::schema::WireType;
using cx::model::capnp::schema::query_default;

LayoutDocument build_sample_layout() {
    LayoutDocument doc;
    doc.file_id = 0x8000000000000001ULL;

    StructureLayout inner;
    inner.name = "Inner";
    inner.discriminant_bit_offset = 64;
    inner.fields = {
        FieldLayout{
            .name = "x",
            .ordinal = 0,
            .type = ResolvedType{.kind = WireType::uint32},
            .default_value = DefaultValue{.explicit_value = true, .bits = 10},
            .storage = FieldStorage::data,
            .bit_offset = 0,
        },
        FieldLayout{
            .name = "y",
            .ordinal = 1,
            .type = ResolvedType{.kind = WireType::uint32},
            .default_value = DefaultValue{.explicit_value = true, .bits = 20},
            .storage = FieldStorage::data,
            .bit_offset = 32,
        },
        FieldLayout{
            .name = "z",
            .ordinal = 2,
            .type = ResolvedType{.kind = WireType::uint32},
            .default_value = DefaultValue{.explicit_value = false},
            .storage = FieldStorage::data,
            .bit_offset = 96,
        },
        FieldLayout{
            .name = "armA",
            .ordinal = 3,
            .type = ResolvedType{.kind = WireType::uint32},
            .default_value = DefaultValue{.explicit_value = true, .bits = 100},
            .storage = FieldStorage::data,
            .bit_offset = 128,
            .discriminant = std::uint16_t{0},
        },
        FieldLayout{
            .name = "armB",
            .ordinal = 4,
            .type = ResolvedType{.kind = WireType::text},
            .default_value = DefaultValue{.explicit_value = true, .text = "beta"},
            .storage = FieldStorage::pointer,
            .pointer_index = 0,
            .discriminant = std::uint16_t{1},
        },
    };

    StructureLayout outer;
    outer.name = "Outer";
    outer.fields = {
        FieldLayout{
            .name = "explicitInner",
            .ordinal = 0,
            .type = ResolvedType{.kind = WireType::structure, .declaration = "Inner"},
            .default_value = DefaultValue{
                .explicit_value = true,
                .elements = {
                    DefaultValue{.explicit_value = true, .bits = 99},
                    DefaultValue{.explicit_value = true, .text = "override-beta"},
                },
                .names = {"x", "armB"},
            },
            .storage = FieldStorage::pointer,
            .pointer_index = 0,
        },
        FieldLayout{
            .name = "absentInner",
            .ordinal = 1,
            .type = ResolvedType{.kind = WireType::structure, .declaration = "Inner"},
            .default_value = DefaultValue{.explicit_value = false},
            .storage = FieldStorage::pointer,
            .pointer_index = 1,
        },
        FieldLayout{
            .name = "scalar",
            .ordinal = 2,
            .type = ResolvedType{.kind = WireType::uint32},
            .default_value = DefaultValue{.explicit_value = true, .bits = 7},
            .storage = FieldStorage::data,
            .bit_offset = 0,
        },
        FieldLayout{
            .name = "tags",
            .ordinal = 3,
            .type = ResolvedType{
                .kind = WireType::list,
                .arguments = {ResolvedType{.kind = WireType::uint32}},
            },
            .default_value = DefaultValue{
                .explicit_value = true,
                .elements = {
                    DefaultValue{.explicit_value = true, .bits = 1},
                    DefaultValue{.explicit_value = true, .bits = 2},
                },
            },
            .storage = FieldStorage::pointer,
            .pointer_index = 2,
        },
        FieldLayout{
            .name = "absentText",
            .ordinal = 4,
            .type = ResolvedType{.kind = WireType::text},
            .default_value = DefaultValue{.explicit_value = false},
            .storage = FieldStorage::pointer,
            .pointer_index = 3,
        },
        FieldLayout{
            .name = "badUnionOverride",
            .ordinal = 5,
            .type = ResolvedType{.kind = WireType::structure, .declaration = "Inner"},
            .default_value = DefaultValue{
                .explicit_value = true,
                .elements = {
                    DefaultValue{.explicit_value = true, .bits = 1},
                    DefaultValue{.explicit_value = true, .text = "both"},
                },
                .names = {"armA", "armB"},
            },
            .storage = FieldStorage::pointer,
            .pointer_index = 4,
        },
    };

    doc.structures = {inner, outer};
    return doc;
}

void test_root_and_path_errors(const LayoutDocument& doc) {
    auto unknown_root = query_default(doc, "Missing", {"scalar"});
    assert(!unknown_root);
    assert(unknown_root.error().code == DefaultQueryErrorCode::unknown_root);
    assert(unknown_root.error().element == 0);

    auto empty_path = query_default(doc, "Outer", {});
    assert(!empty_path);
    assert(empty_path.error().code == DefaultQueryErrorCode::empty_path);
    assert(empty_path.error().element == 0);

    auto unknown_field = query_default(doc, "Outer", {"nope"});
    assert(!unknown_field);
    assert(unknown_field.error().code == DefaultQueryErrorCode::unknown_field);
    assert(unknown_field.error().element == 0);

    auto not_struct = query_default(doc, "Outer", {"scalar", "child"});
    assert(!not_struct);
    assert(not_struct.error().code == DefaultQueryErrorCode::not_a_structure);
    assert(not_struct.error().element == 0);

    DefaultQueryOptions depth_opts;
    depth_opts.max_depth = 1;
    auto depth_err = query_default(doc, "Outer", {"explicitInner", "x"}, depth_opts);
    assert(!depth_err);
    assert(depth_err.error().code == DefaultQueryErrorCode::depth_limit);
    assert(depth_err.error().element == 1);

    LayoutDocument dup_doc = doc;
    dup_doc.structures.push_back(dup_doc.structures.front());
    auto ambig_root = query_default(dup_doc, "Inner", {"x"});
    assert(!ambig_root);
    assert(ambig_root.error().code == DefaultQueryErrorCode::ambiguous_root);
}

void test_explicit_and_absent_defaults(const LayoutDocument& doc) {
    auto scalar = query_default(doc, "Outer", {"scalar"});
    assert(scalar.has_value());

    auto list_field = query_default(doc, "Outer", {"tags"});
    assert(list_field.has_value());

    auto absent_text = query_default(doc, "Outer", {"absentText"});
    assert(!absent_text);
    assert(absent_text.error().code == DefaultQueryErrorCode::absent_explicit_default);
    assert(absent_text.error().element == 0);

    auto absent_leaf = query_default(doc, "Outer", {"explicitInner", "z"});
    assert(!absent_leaf);
    assert(absent_leaf.error().code == DefaultQueryErrorCode::absent_explicit_default);
    assert(absent_leaf.error().element == 1);

    DefaultQueryOptions materialize_opts;
    materialize_opts.absent_default = AbsentDefaultPolicy::materialize;
    auto materialized_z = query_default(doc, "Outer", {"explicitInner", "z"}, materialize_opts);
    assert(materialized_z.has_value());
}

void test_nested_policies(const LayoutDocument& doc) {
    assert(query_default(doc, "Outer", {"explicitInner", "x"}).has_value());
    assert(query_default(doc, "Outer", {"explicitInner", "y"}).has_value());

    auto absent_parent = query_default(doc, "Outer", {"absentInner", "x"});
    assert(!absent_parent);
    assert(absent_parent.error().code == DefaultQueryErrorCode::absent_explicit_default);
    assert(absent_parent.error().element == 0);

    DefaultQueryOptions allow_implicit;
    allow_implicit.nested_policy = NestedDefaultPolicy::allow_implicit_parent;
    assert(query_default(doc, "Outer", {"absentInner", "x"}, allow_implicit).has_value());

    DefaultQueryOptions no_nested;
    no_nested.nested_policy = NestedDefaultPolicy::disallow_nested;
    auto disallowed = query_default(doc, "Outer", {"explicitInner", "x"}, no_nested);
    assert(!disallowed);
    assert(disallowed.error().code == DefaultQueryErrorCode::nested_disallowed);
    assert(disallowed.error().element == 1);

    const std::vector<std::string> str_path = {"explicitInner", "y"};
    assert(query_default(doc, "Outer", str_path).has_value());
}

void test_union_policies(const LayoutDocument& doc) {
    assert(query_default(doc, "Inner", {"armA"}).has_value());
    auto inactive_root_arm = query_default(doc, "Inner", {"armB"});
    assert(!inactive_root_arm);
    assert(inactive_root_arm.error().code == DefaultQueryErrorCode::inactive_union_field);
    assert(inactive_root_arm.error().element == 0);

    assert(query_default(doc, "Outer", {"explicitInner", "armB"}).has_value());
    auto inactive_nested_arm = query_default(doc, "Outer", {"explicitInner", "armA"});
    assert(!inactive_nested_arm);
    assert(inactive_nested_arm.error().code == DefaultQueryErrorCode::inactive_union_field);
    assert(inactive_nested_arm.error().element == 1);

    auto bad_override = query_default(doc, "Outer", {"badUnionOverride", "armA"});
    assert(!bad_override);
    assert(bad_override.error().code == DefaultQueryErrorCode::invalid_default);
    assert(bad_override.error().element == 1);

    DefaultQueryOptions reject_unions;
    reject_unions.union_policy = UnionDefaultPolicy::reject_union;
    auto rejected = query_default(doc, "Inner", {"armA"}, reject_unions);
    assert(!rejected);
    assert(rejected.error().code == DefaultQueryErrorCode::union_field_disallowed);
    assert(rejected.error().element == 0);
}

} // namespace

int main() {
    const LayoutDocument doc = build_sample_layout();
    test_root_and_path_errors(doc);
    test_explicit_and_absent_defaults(doc);
    test_nested_policies(doc);
    test_union_policies(doc);
    return 0;
}
