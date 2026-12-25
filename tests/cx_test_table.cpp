// SPDX-License-Identifier: Apache-2.0
#include "cx/test/table.hpp"

#include <expected>
#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {
using cx::model::impl::array;
using cx::model::impl::object;
using cx::model::impl::value;
using namespace cx::test;

struct Record {
    int input;
    int expected;
};

// Decode the fields through cx-model and construct the owned record only when
// both required fields are present.
std::expected<Record, std::string> decode_record(const value& row) {
    auto fields = cx::model::impl::validate<std::map<std::string, int>>(row);
    if (!fields) return std::unexpected(std::string("Invalid field type"));
    auto input = fields->find("input");
    auto expected = fields->find("expected");
    if (input == fields->end() || expected == fields->end())
        return std::unexpected(std::string("Missing required field"));
    return Record{input->second, expected->second};
}

value record_value(int input, int expected) {
    object fields;
    fields.emplace("input", value(input));
    fields.emplace("expected", value(expected));
    return value(std::move(fields));
}

ParameterBody<Record> record_body() {
    return [](Context& context, const Record& row) {
        context.check(row.input * 2 == row.expected, "input * 2 == expected");
    };
}
} // namespace

CX_TEST("table", "owned records run through runner") {
    Registry local;
    {
        array rows;
        rows.push_back(record_value(2, 4));
        rows.push_back(record_value(7, 14));
        auto registration = add_table<Record>(local, "suite", "double", value(std::move(rows)),
                                               record_body(), decode_record);
        CX_CHECK(registration.ok());
        CX_CHECK(registration.registered == 2);
    }
    auto listed = local.list();
    CX_REQUIRE(listed.size() == 2);
    CX_CHECK(listed[0].id != listed[1].id);
    CX_CHECK(listed[0].id == stable_id("suite", "double/case:9:index:1:0"));
    auto result = Runner{}.run(local);
    CX_CHECK(result.ok());
    CX_CHECK(result.passed == 2);
    CX_CHECK(result.tests.size() == 2);
}

CX_TEST("table", "invalid rows retain valid registrations") {
    Registry local;
    object missing;
    missing.emplace("input", value(1));
    object wrong;
    wrong.emplace("input", value("wrong"));
    wrong.emplace("expected", value(2));
    array rows;
    rows.push_back(record_value(3, 6));
    rows.emplace_back(std::move(missing));
    rows.emplace_back(std::move(wrong));
    auto registration = add_table<Record>(local, "suite", "decode", value(std::move(rows)),
                                           record_body(), decode_record);
    CX_CHECK(!registration.ok());
    CX_CHECK(registration.registered == 1);
    CX_REQUIRE(registration.issues.size() == 2);
    CX_CHECK(registration.issues[0].kind == TableIssueKind::decode);
    CX_CHECK(registration.issues[0].index == 1);
    CX_CHECK(registration.issues[1].index == 2);
    auto result = Runner{}.run(local);
    CX_CHECK(result.ok());
    CX_CHECK(result.passed == 1);
}

CX_TEST("table", "named rows and duplicate names") {
    Registry local;
    std::vector<NamedTableRow> rows;
    rows.push_back({"a/b", record_value(1, 2)});
    rows.push_back({"a/b", record_value(2, 4)});
    rows.push_back({"index:0", record_value(3, 6)});
    auto registration = add_table<Record>(local, "suite", "named", std::span<const NamedTableRow>(rows),
                                           record_body(), decode_record);
    CX_CHECK(registration.registered == 2);
    CX_REQUIRE(registration.issues.size() == 1);
    CX_CHECK(registration.issues[0].kind == TableIssueKind::duplicate_name);
    CX_CHECK(registration.issues[0].index == 1);
    auto result = Runner{}.run(local);
    CX_CHECK(result.ok());
    CX_CHECK(result.passed == 2);
}

CX_TEST("table", "object tables use model decoding") {
    Registry local;
    using Fields = std::map<std::string, int>;
    object rows;
    rows.emplace("first", record_value(4, 8));
    rows.emplace("second", record_value(5, 10));
    ParameterBody<Fields> body = [](Context& context, const Fields& fields) {
        context.check(fields.at("input") * 2 == fields.at("expected"), "decoded fields agree");
    };
    auto registration = add_table<Fields>(local, "suite", "object", value(std::move(rows)), body);
    CX_CHECK(registration.ok());
    CX_CHECK(registration.registered == 2);
    auto result = Runner{}.run(local);
    CX_CHECK(result.ok());
    CX_CHECK(result.passed == 2);
}

CX_TEST("table", "empty and bounded tables") {
    Registry local;
    auto empty = add_table<Record>(local, "suite", "empty", value(array{}), record_body(), decode_record);
    CX_CHECK(empty.ok());
    CX_CHECK(empty.registered == 0);
    array rows;
    rows.push_back(record_value(1, 2));
    rows.push_back(record_value(2, 4));
    value table(std::move(rows));
    auto rejected = add_table<Record>(local, "suite", "over", table, record_body(), decode_record, TableOptions{1});
    CX_CHECK(rejected.registered == 0);
    CX_REQUIRE(rejected.issues.size() == 1);
    CX_CHECK(rejected.issues[0].kind == TableIssueKind::row_limit);
    auto accepted = add_table<Record>(local, "suite", "max", table, record_body(), decode_record, TableOptions{2});
    CX_CHECK(accepted.ok());
    CX_CHECK(accepted.registered == 2);
    auto result = Runner{}.run(local);
    CX_CHECK(result.ok());
    CX_CHECK(result.passed == 2);
}

CX_TEST("table", "registry collisions and invalid tables") {
    Registry local;
    auto invalid = add_table<Record>(local, "suite", "invalid", value(42), record_body(), decode_record);
    CX_REQUIRE(invalid.issues.size() == 1);
    CX_CHECK(invalid.issues[0].kind == TableIssueKind::invalid_table);
    array rows;
    rows.push_back(record_value(1, 2));
    value table(std::move(rows));
    auto first = add_table<Record>(local, "suite", "same", table, record_body(), decode_record);
    auto second = add_table<Record>(local, "suite", "same", table, record_body(), decode_record);
    CX_CHECK(first.ok());
    CX_CHECK(second.registered == 0);
    CX_REQUIRE(second.issues.size() == 1);
    CX_CHECK(second.issues[0].kind == TableIssueKind::registration);
}

CX_TEST("table", "JSON text rows own decoded values and retain original indices") {
    Registry local;
    std::vector<int> executed;
    int decodes = 0;
    {
        auto parsed = cx::model::impl::json::parse(
            R"([{"input":2,"expected":4},{"input":"bad","expected":6},{"input":5,"expected":10}])");
        CX_REQUIRE(parsed);
        ParameterBody<Record> body = [&](Context& context, const Record& row) {
            context.check(row.input * 2 == row.expected, "decoded JSON fields");
            executed.push_back(row.input);
        };
        auto decode = [&](const value& row) {
            ++decodes;
            return decode_record(row);
        };
        auto rejected = add_table<Record>(local, "suite", "json", *parsed, body,
                                          decode, TableOptions{2});
        CX_REQUIRE(rejected.issues.size() == 1);
        CX_CHECK(rejected.issues[0].kind == TableIssueKind::row_limit);
        CX_CHECK(decodes == 0 && rejected.registered == 0);
        auto registered = add_table<Record>(local, "suite", "json", *parsed,
                                            body, decode, TableOptions{3});
        CX_REQUIRE(registered.issues.size() == 1);
        CX_CHECK(registered.issues[0].kind == TableIssueKind::decode);
        CX_CHECK(registered.issues[0].index == 1 && registered.registered == 2);
        CX_CHECK(decodes == 3 && executed.empty());
    }
    // Original parse tree no longer exists; select only the third source row
    // twice by its original index-bearing stable name.
    RunOptions options;
    options.repeat = 2;
    options.filter = [](const TestInfo& info) { return info.name == "json/case:9:index:1:2"; };
    auto result = Runner{}.run(local, options);
    CX_CHECK(result.ok() && result.passed == 2);
    CX_CHECK(executed == std::vector<int>({5, 5}));
    CX_CHECK(decodes == 3);
}
