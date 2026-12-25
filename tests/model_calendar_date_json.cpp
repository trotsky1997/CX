// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <chrono>
#include <iostream>
using namespace cx::model;
using std::chrono::year_month_day;
struct Invoice {
    year_month_day due;
    static constexpr auto cx_fields() { return fields(field<&Invoice::due>("due")); }
};
void sys_day_dates() {
    using namespace std::chrono;
    auto epoch = validate_json<sys_days>(R"("1970-01-01")");
    assert(epoch && epoch->time_since_epoch() == days(0));
    auto previous = validate_json<sys_days>(R"("1969-12-31")");
    assert(previous && previous->time_since_epoch() == days(-1));
    auto leap = validate_json<sys_days>(R"("2024-02-29")");
    assert(leap && year_month_day(*leap) == year(2024)/February/day(29));
    assert(dump_json(*leap).value() == R"("2024-02-29")");
    auto first = validate_json<sys_days>(R"("0001-01-01")");
    auto last = validate_json<sys_days>(R"("9999-12-31")");
    assert(first && last && dump_json(*first).value() == R"("0001-01-01")");
    assert(dump_json(*last).value() == R"("9999-12-31")");
    auto invalid = validate_json<sys_days>(R"("2023-02-29")");
    assert(!invalid && invalid.error().errors[0].type == "date_range");
    auto low = dump_json(*first - days(1));
    assert(!low && low.error().errors[0].type == "date_range");
    auto high = dump_json(*last + days(1));
    assert(!high && high.error().errors[0].type == "date_range");
    assert(!dump_json(sys_days{days::max()}));
    assert(!dump_json(sys_days{days::min()}));
    auto schema_ = schema<sys_days>();
    assert(schema_.at("format").string() == "date");
    std::cout << "PASS chrono sys_days typed JSON date and bounded epoch-day conversion\n";
}

int main() {
    auto invoice = validate_json<Invoice>(R"({"due":"2024-02-29"})");
    assert(invoice && invoice->due.ok() && invoice->due.day() == std::chrono::day(29));
    assert(dump_json(*invoice).value() == R"({"due":"2024-02-29"})");
    auto first = validate_json<year_month_day>(R"("0001-01-01")");
    auto last = validate_json<year_month_day>(R"("9999-12-31")");
    assert(first && last && dump_json(*first).value() == R"("0001-01-01")");
    for (auto text : {R"("2023-02-29")",R"("2024-13-01")",R"("2024-04-31")",R"("0000-01-01")"}) {
        auto invalid = validate_json<year_month_day>(text);
        assert(!invalid && invalid.error().errors[0].type == "date_range");
    }
    auto malformed = validate_json<Invoice>(R"({"due":"202x-02-29"})");
    assert(!malformed && malformed.error().errors[0].type == "date_format");
    assert(malformed.error().errors[0].offset == 3);
    assert(malformed.error().errors[0].loc == location({std::string("due")}));
    auto short_ = validate_json<year_month_day>(R"("2024-2-3")");
    assert(!short_ && short_.error().errors[0].type == "date_format");
    auto wrong = validate_json<year_month_day>("20240229");
    assert(!wrong && wrong.error().errors[0].type == "string_type");
    invoice->due = std::chrono::year(2023)/std::chrono::February/std::chrono::day(29);
    auto invalid_date = dump_json(*invoice);
    assert(!invalid_date && invalid_date.error().errors[0].type == "date_range");
    auto schema_ = schema<year_month_day>();
    assert(schema_.at("type").string() == "string" && schema_.at("format").string() == "date");
    sys_day_dates();
    std::cout << "PASS chrono calendar date typed JSON Gregorian validation and schema\n";
}
