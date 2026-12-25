// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>
#include <chrono>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace wire=cx::model::capnp::impl;
using namespace std::chrono;
struct Calendar {
    year_month_day date;
    std::optional<sys_days> recorded;
    std::vector<year_month_day> holidays;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Calendar::date>("date"),
            cx::model::field<&Calendar::recorded>("recorded"),
            cx::model::field<&Calendar::holidays>("holidays")};
    }
};
int main() {
    constexpr std::uint64_t id=0xabcdef1234567890ULL;
    auto binding=schema::bind_model_fields<Calendar>({"Calendar",id},
        schema::field_options<&Calendar::date>(0),schema::field_options<&Calendar::recorded>(1),
        schema::field_options<&Calendar::holidays>(2));
    assert(binding);
    const auto& fields=binding->layout.structures.front().fields;
    assert(fields[0].type.kind==schema::WireType::text && fields[1].type.kind==schema::WireType::text &&
           fields[2].type.arguments.front().kind==schema::WireType::text);
    const Calendar original{year(2024)/2/29,sys_days(year(1970)/1/1),{year(2026)/12/25}};
    auto encoded=schema::encode_typed_model(original,*binding);
    assert(encoded);
    auto decoded=schema::decode_typed_model<Calendar>(encoded->bytes(),*binding);
    assert(decoded && decoded->date==original.date && decoded->recorded==original.recorded &&
           decoded->holidays==original.holidays);
    auto reader=wire::Reader::parse(*encoded);
    assert(reader);
    auto root=reader->root().as_struct();
    assert(root);
    assert(*root->pointer(fields[0].pointer_index).text()=="2024-02-29");
    assert(*root->pointer(fields[1].pointer_index).text()=="1970-01-01");
    auto list=root->pointer(fields[2].pointer_index).as_list();
    assert(list && list->element_size()==wire::ElementSize::pointer && list->size()==1);
    auto entry=list->pointer(0);
    assert(entry && *entry->text()=="2026-12-25");
    auto absent=original; absent.recorded.reset();
    auto absent_frame=schema::encode_typed_model(absent,*binding);
    assert(absent_frame);
    auto absent_read=wire::Reader::parse(*absent_frame);
    assert(absent_read && absent_read->root().as_struct()->pointer(fields[1].pointer_index).is_null());
    auto absent_value=schema::decode_typed_model<Calendar>(absent_frame->bytes(),*binding);
    assert(absent_value && !absent_value->recorded);
    auto invalid=original; invalid.date=year(2023)/2/29;
    auto rejected=schema::encode_typed_model(invalid,*binding);
    assert(!rejected && std::holds_alternative<cx::model::validation_error>(rejected.error()));
    const auto& errors=std::get<cx::model::validation_error>(rejected.error()).errors;
    assert(errors.size()==1 && errors[0].type=="date_range");
    auto raw=cx::json::parse(R"({"date":"2023-02-29","recorded":null,"holidays":[]})");
    assert(raw);
    auto invalid_frame=schema::encode_model_with_aliases(*raw,*binding);
    assert(invalid_frame);
    auto invalid_decoded=schema::decode_typed_model<Calendar>(invalid_frame->bytes(),*binding);
    assert(!invalid_decoded && std::holds_alternative<cx::model::validation_error>(invalid_decoded.error()));
    const auto& decode_errors=std::get<cx::model::validation_error>(invalid_decoded.error()).errors;
    assert(decode_errors.size()==1 && decode_errors[0].type=="date_range");
    std::cout<<"PASS Capnp calendar date typed Text binding\n"
             <<"Observed wire_bytes="<<encoded->bytes().size()+absent_frame->bytes().size()
             <<" date_texts=3 null_optional=1 encode_date_errors=1 decode_date_errors=1\n";
}
