// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>

#include <cassert>
#include <cstddef>
#include <limits>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace {
using scalar = std::variant<int, std::string, std::monostate>;
using duplicate = std::variant<int, int, std::string>;
using nested = std::variant<scalar, bool>;

struct record {
    scalar choice{};
    std::vector<duplicate> entries;
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&record::choice>("choice"),
            cx::model::field<&record::entries>("entries"));
    }
};

struct recursive {
    std::variant<std::monostate, std::vector<recursive>> children;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&recursive::children>("children"));
    }
};

bool has_error(const cx::model::validation_error& error, const std::string& code,
               const cx::model::location& path) {
    for (const auto& issue : error.errors)
        if (issue.type == code && issue.loc == path) return true;
    return false;
}

void scalar_roundtrips() {
    scalar number(std::in_place_index<0>, 42);
    auto encoded = cx::model::dump_json(number);
    assert(encoded);
    auto decoded = cx::model::validate_json<scalar>(*encoded);
    assert(decoded && decoded->index() == 0 && std::get<0>(*decoded) == 42);
    auto canonical = cx::model::validate_json<scalar>(R"({"index":1,"value":"hello"})");
    assert(canonical && canonical->index() == 1 && std::get<1>(*canonical) == "hello");
    auto empty = cx::model::validate_json<scalar>(R"({"index":2,"value":null})");
    assert(empty && empty->index() == 2);
    auto empty_json = cx::model::dump_json(*empty);
    assert(empty_json);
    auto empty_again = cx::model::validate_json<scalar>(*empty_json);
    assert(empty_again && empty_again->index() == 2);

    duplicate second(std::in_place_index<1>, 17);
    auto dup_json = cx::model::dump_json(second);
    assert(dup_json);
    auto dup = cx::model::validate_json<duplicate>(*dup_json);
    assert(dup && dup->index() == 1 && std::get<1>(*dup) == 17);
}

void invalid_inputs() {
    auto wrong = cx::model::validate_json<scalar>(R"({"index":0,"value":"bad"})");
    assert(!wrong && has_error(wrong.error(), "int_type", {std::string("value")}));
    auto missing = cx::model::validate_json<scalar>(R"({})");
    assert(!missing);
    assert(has_error(missing.error(), "missing", {std::string("index")}));
    assert(has_error(missing.error(), "missing", {std::string("value")}));
    auto range = cx::model::validate_json<scalar>(R"({"index":3,"value":0})");
    assert(!range && has_error(range.error(), "variant_index", {std::string("index")}));
    auto fractional = cx::model::validate_json<scalar>(R"({"index":1.0,"value":"x"})");
    assert(!fractional && has_error(fractional.error(), "int_type", {std::string("index")}));
    auto negative = cx::model::validate_json<scalar>(R"({"index":-1,"value":null})");
    assert(!negative && has_error(negative.error(), "int_range", {std::string("index")}));
    auto text_tag = cx::model::validate_json<scalar>(R"({"index":"0","value":1})",
                                                    {.types = cx::model::typing::coerce});
    assert(!text_tag && has_error(text_tag.error(), "int_type", {std::string("index")}));
    auto extra = cx::model::validate_json<scalar>(R"({"index":0,"value":1,"other":2})");
    assert(!extra && has_error(extra.error(), "extra_forbidden", {std::string("other")}));
    auto ignored = cx::model::validate_json<scalar>(R"({"index":0,"value":1,"other":2})",
                                                  {.extra_fields = cx::model::extra::ignore});
    assert(ignored && std::get<0>(*ignored) == 1);
    auto null_wrong = cx::model::validate_json<scalar>(R"({"index":2,"value":false})");
    assert(!null_wrong && has_error(null_wrong.error(), "null_type", {std::string("value")}));
    auto untagged = cx::model::validate_json<scalar>("1");
    assert(!untagged && has_error(untagged.error(), "variant_type", {}));
}

void records_and_limits() {
    record original;
    original.choice.emplace<1>("sample");
    original.entries.emplace_back(std::in_place_index<1>, 9);
    auto encoded = cx::model::dump_json(original);
    assert(encoded);
    auto decoded = cx::model::validate_json<record>(*encoded);
    assert(decoded && std::get<1>(decoded->choice) == "sample");
    assert(decoded->entries.size() == 1 && decoded->entries[0].index() == 1);
    auto bad = cx::model::validate_json<record>(
        R"({"choice":{"index":0,"value":1},"entries":[{"index":1,"value":"bad"}]})");
    assert(!bad && has_error(bad.error(), "int_type",
        {std::string("entries"), std::size_t(0), std::string("value")}));
    nested n(std::in_place_index<0>, std::in_place_index<1>, "nested");
    auto nested_json = cx::model::dump_json(n);
    assert(nested_json);
    auto nested_result = cx::model::validate_json<nested>(*nested_json);
    assert(nested_result && std::get<1>(std::get<0>(*nested_result)) == "nested");
    auto nested_bad = cx::model::validate_json<nested>(
        R"({"index":0,"value":{"index":0,"value":"bad"}})");
    assert(!nested_bad && has_error(nested_bad.error(), "int_type",
        {std::string("value"), std::string("value")}));
    auto limited = cx::model::validate_json<scalar>(R"({"index":0,"value":1})", {.max_items = 1});
    assert(!limited && has_error(limited.error(), "collection_limit", {}));
    auto dump_limited = cx::model::dump_json(original.choice, {.max_items = 1});
    assert(!dump_limited && has_error(dump_limited.error(), "collection_limit", {}));
    auto deep = cx::model::validate_json<nested>(*nested_json, {.max_depth = 1});
    assert(!deep && has_error(deep.error(), "recursion_limit",
        {std::string("value"), std::string("index")}));
}

void schemas() {
    auto doc = cx::model::schema<scalar>();
    auto& branches = doc.as<cx::json::impl::object>().at("oneOf").as<cx::json::impl::array>();
    assert(branches.size() == 3);
    for (std::size_t i = 0; i < branches.size(); ++i) {
        const auto& branch = branches[i].as<cx::json::impl::object>();
        assert(!branch.at("additionalProperties").as<bool>());
        assert(branch.at("required").as<cx::json::impl::array>().size() == 2);
        const auto& props = branch.at("properties").as<cx::json::impl::object>();
        const auto& tag = props.at("index").as<cx::json::impl::object>().at("const");
        if (tag.is<std::uint64_t>()) assert(tag.as<std::uint64_t>() == i);
        else assert(tag.as<std::int64_t>() == static_cast<std::int64_t>(i));
    }
    const auto& last = branches[2].as<cx::json::impl::object>()
        .at("properties").as<cx::json::impl::object>().at("value").as<cx::json::impl::object>();
    assert(last.at("type").string() == "null");
    auto permissive = cx::model::schema<duplicate>({.extra_fields = cx::model::extra::ignore});
    for (const auto& branch : permissive.as<cx::json::impl::object>().at("oneOf").as<cx::json::impl::array>())
        assert(branch.as<cx::json::impl::object>().at("additionalProperties").as<bool>());
    auto record_schema = cx::model::schema<record>();
    assert(record_schema.as<cx::json::impl::object>().at("properties").as<cx::json::impl::object>()
        .at("choice").as<cx::json::impl::object>().contains("oneOf"));
    auto recursive_schema = cx::model::schema_json<recursive>();
    assert(recursive_schema.find("\"$ref\"") != std::string::npos);
    recursive tree;
    tree.children.emplace<1>().push_back(recursive{});
    auto tree_json = cx::model::dump_json(tree);
    assert(tree_json);
    auto tree_result = cx::model::validate_json<recursive>(*tree_json);
    assert(tree_result && std::get<1>(tree_result->children).size() == 1);
}
} // namespace

int main() {
    scalar_roundtrips();
    invalid_inputs();
    records_and_limits();
    schemas();
}
