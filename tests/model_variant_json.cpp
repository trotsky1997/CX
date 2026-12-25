// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>

#include <cassert>
#include <cstddef>
#include <deque>
#include <optional>
#include <limits>
#include <string>
#include <type_traits>
#include <variant>
#include <unordered_map>
#include <iostream>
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

void owning_record_and_nested_errors() {
    std::string input = R"({"choice":{"index":1,"value":"owned"},"entries":[{"index":1,"value":5}]})";
    auto model = cx::model::validate_json<record>(input);
    assert(model);
    input.assign(input.size(), 'x');
    assert(std::get<1>(model->choice) == "owned");
    auto encoded = cx::model::dump_json(*model);
    assert(encoded);
    auto decoded = cx::model::validate_json<record>(*encoded);
    assert(decoded && std::get<1>(decoded->choice) == "owned");
    assert(decoded->entries.size() == 1 && decoded->entries[0].index() == 1);

    auto malformed = cx::model::validate_json<record>(
        R"({"choice":{"index":1},"entries":[{"index":1,"value":"wrong"}]})");
    assert(!malformed);
    assert(has_error(malformed.error(), "missing",
        {std::string("choice"), std::string("value")}));
    assert(has_error(malformed.error(), "int_type",
        {std::string("entries"), std::size_t(0), std::string("value")}));
}

void bounded_diagnostics() {
    constexpr auto input = R"({"index":0,"value":"not-an-integer-unique-marker"})";
    auto one = cx::model::validate_json<scalar>(input, {.max_errors = 1});
    assert(!one && one.error().errors.size() == 1 && !one.error().truncated);
    assert(has_error(one.error(), "int_type", {std::string("value")}));
    auto same = cx::model::validate_json<scalar>(input, {.max_errors = 0});
    assert(!same && same.error().errors.size() == 1 && !same.error().truncated);
    auto invalid = cx::model::validate_json<scalar>(R"({})", {.max_errors = 0});
    assert(!invalid && invalid.error().errors.size() == 1 && invalid.error().truncated);
    auto success = cx::model::validate_json<scalar>(R"({"index":0,"value":42})", {.max_errors = 0});
    assert(success && std::get<0>(*success) == 42);
    assert(same.error().json().find("cx.model.errors/1") != std::string::npos);
    assert(same.error().json().find("not-an-integer-unique-marker") == std::string::npos);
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
struct dictionary_record {
    std::unordered_map<std::string, int> counts;
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&dictionary_record::counts>("counts").length(1, 2));
    }
};

void unordered_dictionaries() {
    using map = std::unordered_map<std::string, int>;
    map first{{"z", 1}, {"a", 2}};
    map second{{"a", 2}, {"z", 1}};
    second.rehash(31);
    auto encoded = cx::model::dump_json(first);
    auto reordered = cx::model::dump_json(second);
    assert(encoded && reordered && *encoded == *reordered);
    assert(*encoded == R"({"a":2,"z":1})");
    auto decoded = cx::model::validate_json<map>(*encoded);
    assert(decoded && *decoded == first);
    auto bad = cx::model::validate_json<dictionary_record>(
        R"({"counts":{"a":"wrong"}})");
    assert(!bad && has_error(bad.error(), "int_type",
        {std::string("counts"), std::string("a")}));
    auto empty = cx::model::validate_json<dictionary_record>(R"({"counts":{}})");
    assert(!empty && has_error(empty.error(), "too_short", {std::string("counts")}));
    auto too_many = cx::model::validate_json<map>(*encoded, {.max_items = 1});
    assert(!too_many && has_error(too_many.error(), "collection_limit", {}));
    assert(!cx::model::dump_json(first, {.max_items = 1}));
    auto root_bad = cx::model::validate_json<map>("[]");
    assert(!root_bad && has_error(root_bad.error(), "dict_type", {}));
    auto schema = cx::model::schema<dictionary_record>();
    const auto& fields = schema.as<cx::json::impl::object>().at("properties")
        .as<cx::json::impl::object>();
    const auto& counts = fields.at("counts").as<cx::json::impl::object>();
    assert(counts.at("type").string() == "object");
    assert(counts.at("additionalProperties").as<cx::json::impl::object>()
        .at("type").string() == "integer");
    assert(counts.contains("minProperties") && counts.contains("maxProperties"));
    std::cout << "PASS unordered dictionary JSON roundtrip, schema, limits and paths\n";
}

struct deque_record {
    std::deque<std::optional<int>> pending;
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&deque_record::pending>("pending").length(2, 4));
    }
};

void deque_sequences() {
    auto input = cx::model::validate_json<deque_record>(
        R"({"pending":[1,null,1]})");
    assert(input && input->pending.size() == 3);
    assert(input->pending[0] == 1 && !input->pending[1] && input->pending[2] == 1);
    input->pending.push_front(9);
    auto wire = cx::model::dump_json(*input);
    assert(wire && *wire == R"({"pending":[9,1,null,1]})");
    auto bad = cx::model::validate_json<deque_record>(R"({"pending":[0,"bad"]})");
    assert(!bad && has_error(bad.error(), "int_type",
        {std::string("pending"), std::size_t(1)}));
    auto short_ = cx::model::validate_json<deque_record>(R"({"pending":[0]})");
    assert(!short_ && has_error(short_.error(), "too_short", {std::string("pending")}));
    input->pending.push_back(2);
    auto long_ = cx::model::dump_json(*input);
    assert(!long_ && has_error(long_.error(), "too_long", {std::string("pending")}));
    auto too_many = cx::model::validate_json<std::deque<int>>("[1,2]", {.max_items=1});
    assert(!too_many && has_error(too_many.error(), "collection_limit", {}));
    auto schema = cx::model::schema<deque_record>();
    const auto& field = schema.as<cx::json::impl::object>().at("properties")
        .as<cx::json::impl::object>().at("pending").as<cx::json::impl::object>();
    assert(field.at("type").string() == "array");
    assert(field.contains("minItems") && field.contains("maxItems"));
    assert(field.at("items").as<cx::json::impl::object>().contains("anyOf"));
    std::cout << "PASS deque typed JSON order, nullable entries, schema, limits and paths\n";
}

struct pair_record {
    std::pair<std::string, std::optional<int>> value;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&pair_record::value>("value"));
    }
};
void pair_sequences() {
    auto input = cx::model::validate_json<pair_record>(R"({"value":["owned",null]})");
    assert(input && input->value.first == "owned" && !input->value.second);
    input->value.second = 8;
    auto wire = cx::model::dump_json(*input);
    assert(wire && *wire == R"({"value":["owned",8]})");
    auto bad = cx::model::validate_json<pair_record>(R"({"value":[1,"bad"]})");
    assert(!bad && has_error(bad.error(), "string_type", {std::string("value"), std::size_t(0)}));
    assert(has_error(bad.error(), "int_type", {std::string("value"), std::size_t(1)}));
    using pair = std::pair<int, bool>;
    for (auto bytes : {"[1]", "[1,true,2]"}) {
        auto wrong_size = cx::model::validate_json<pair>(bytes);
        assert(!wrong_size && has_error(wrong_size.error(), "array_size", {}));
    }
    auto wrong = cx::model::validate_json<pair>("{}");
    assert(!wrong && has_error(wrong.error(), "list_type", {}));
    auto limit = cx::model::validate_json<pair>("[1,true]", {.max_items=1});
    assert(!limit && has_error(limit.error(), "collection_limit", {}));
    assert(!cx::model::dump_json(pair{1,true}, {.max_items=1}));
    auto schema = cx::model::schema<pair>();
    const auto& obj = schema.as<cx::json::impl::object>();
    const auto& slots = obj.at("prefixItems").as<cx::json::impl::array>();
    assert(slots.size() == 2);
    assert(slots[0].as<cx::json::impl::object>().at("type").string() == "integer");
    assert(slots[1].as<cx::json::impl::object>().at("type").string() == "boolean");
    assert(!obj.at("items").as<bool>());
    std::cout << "PASS pair typed JSON positional schema and errors\n";
}

} // namespace

int main() {
    scalar_roundtrips();
    invalid_inputs();
    records_and_limits();
    owning_record_and_nested_errors();
    bounded_diagnostics();
    schemas();
    unordered_dictionaries();
    deque_sequences();
    pair_sequences();
}
