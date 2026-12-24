// SPDX-License-Identifier: Apache-2.0
#include <cx/core/json_lines.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct Row {
    int id = 0;
    std::string name;

    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&Row::id>("id"),
            cx::model::field<&Row::name>("name"));
    }
};

bool equal(const Row &a, const Row &b) {
    return a.id == b.id && a.name == b.name;
}

bool parse_chunked_input() {
    // Deterministic in-memory chunks model a reader whose records can cross
    // arbitrary read boundaries. Joining is only the adapter under test here;
    // parsing still exercises the public JSON-lines bridge.
    const std::vector<std::string_view> chunks{
        "{\"id\":1,", "\"name\":\"one\"}\n\n ",
        "\t\r\n{\"id\":2,\"name\":\"two\"}\n"};
    std::string input;
    for (const auto chunk : chunks) input.append(chunk);

    cx::JsonLinesParseOptions opts;
    auto parsed = cx::parse_json_lines<Row>(input, opts);
    if (!parsed || !parsed->ok() || parsed->records.size() != 2) return false;
    if (parsed->lines_processed != 4 || parsed->blank_lines_skipped != 2) return false;
    if (parsed->bytes_consumed != input.size()) return false;
    return parsed->records[0].line_number == 1 && parsed->records[0].ok() &&
           equal(*parsed->records[0].value, Row{1, "one"}) &&
           parsed->records[1].line_number == 4 && parsed->records[1].ok() &&
           equal(*parsed->records[1].value, Row{2, "two"});
}

bool empty_and_trailing_line_behavior() {
    auto empty = cx::parse_json_lines<Row>("");
    if (!empty || !empty->ok() || !empty->records.empty() ||
        empty->lines_processed != 0 || empty->bytes_consumed != 0) return false;

    auto trailing = cx::parse_json_lines<Row>("{\"id\":7,\"name\":\"seven\"}\n");
    return trailing && trailing->ok() && trailing->records.size() == 1 &&
           trailing->lines_processed == 1 &&
           trailing->bytes_consumed == std::string_view("{\"id\":7,\"name\":\"seven\"}\n").size() &&
           trailing->records[0].line_number == 1 &&
           equal(*trailing->records[0].value, Row{7, "seven"});
}

bool invalid_record_location_and_model_error() {
    const std::string input =
        "{\"id\":1,\"name\":\"ok\"}\n"
        "{\"id\":\"wrong\",\"name\":\"bad\"}\n"
        "{\"id\":3,\"name\":\"later\"}";
    cx::JsonLinesParseOptions opts;
    opts.continue_on_error = true;
    auto parsed = cx::parse_json_lines<Row>(input, opts);
    if (!parsed || parsed->ok() || !parsed->has_row_errors() ||
        parsed->error_count != 1 || parsed->records.size() != 3) return false;
    const auto &bad = parsed->records[1];
    if (bad.ok() || bad.line_number != 2 || bad.value.error().empty()) return false;
    // Model validation details are retained by the bridge, including the
    // codec's type error rather than being replaced with a generic line error.
    bool found_type_error = false;
    for (const auto &issue : bad.value.error()) {
        if (issue.code == "integer_type" || issue.code == "number_type")
            found_type_error = true;
    }
    return found_type_error && parsed->records[2].line_number == 3 &&
           equal(*parsed->records[2].value, Row{3, "later"});
}

bool bounded_parse() {
    const std::string two = "{\"id\":1,\"name\":\"a\"}\n{\"id\":2,\"name\":\"b\"}\n";
    cx::JsonLinesParseOptions opts;
    opts.max_records = 1;
    auto record_limit = cx::parse_json_lines<Row>(two, opts);
    if (record_limit || record_limit.error().code != cx::JsonLinesErrorCode::record_limit_exceeded ||
        record_limit.error().limit != 1 || record_limit.error().actual != 2) return false;

    opts.allow_partial = true;
    auto partial = cx::parse_json_lines<Row>(two, opts);
    if (!partial || !partial->truncated || partial->ok() ||
        partial->truncation_reason != cx::JsonLinesLimitKind::record_limit ||
        partial->records.size() != 1) return false;

    cx::JsonLinesParseOptions line_opts;
    line_opts.max_line_bytes = 3;
    auto line_limit = cx::parse_json_lines<Row>("{}  \n", line_opts);
    if (line_limit || line_limit.error().code != cx::JsonLinesErrorCode::line_bytes_exceeded ||
        line_limit.error().line_number != 1 || line_limit.error().limit != 3) return false;

    cx::JsonLinesParseOptions count_opts;
    count_opts.max_lines = 1;
    auto line_count = cx::parse_json_lines<Row>("\n\n", count_opts);
    return !line_count && line_count.error().code == cx::JsonLinesErrorCode::line_limit_exceeded &&
           line_count.error().line_number == 2;
}

bool bounded_dump_and_round_trip() {
    const std::vector<Row> rows{{1, "one"}, {2, "two"}};
    auto dumped = cx::dump_json_lines<Row>(rows);
    if (!dumped || !dumped->ok() || dumped->rows_written != 2 ||
        dumped->rows_processed != 2 || dumped->output.empty() ||
        dumped->output.back() != '\n') return false;
    auto round_trip = cx::parse_json_lines<Row>(dumped->output);
    if (!round_trip || round_trip->records.size() != rows.size()) return false;
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (!round_trip->records[i].ok() || !equal(*round_trip->records[i].value, rows[i])) return false;

    cx::JsonLinesDumpOptions opts;
    opts.max_records = 1;
    auto limit = cx::dump_json_lines<Row>(rows, opts);
    if (limit || limit.error().code != cx::JsonLinesErrorCode::record_limit_exceeded ||
        limit.error().row_index != 1) return false;

    opts.allow_partial = true;
    auto partial = cx::dump_json_lines<Row>(rows, opts);
    return partial && partial->truncated && partial->rows_written == 1 &&
           partial->truncation_reason == cx::JsonLinesLimitKind::record_limit;
}

} // namespace

int main() {
    return parse_chunked_input() && empty_and_trailing_line_behavior() &&
                   invalid_record_location_and_model_error() && bounded_parse() &&
                   bounded_dump_and_round_trip()
               ? 0
               : 1;
}
