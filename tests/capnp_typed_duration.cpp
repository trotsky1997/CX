// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>
#include <chrono>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace wire=cx::model::capnp::impl;
using Millis=std::chrono::duration<std::int32_t,std::milli>;
using Seconds=std::chrono::duration<double>;
using Unsigned=std::chrono::duration<std::uint16_t,std::micro>;
struct Timing {
    Millis delay;
    Seconds seconds;
    std::vector<Unsigned> events;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Timing::delay>("delay").range(-500,500),
            cx::model::field<&Timing::seconds>("seconds"),
            cx::model::field<&Timing::events>("events")};
    }
};
struct OptionalTiming {
    std::optional<Millis> delay;
    static constexpr auto cx_fields() {return std::tuple{cx::model::field<&OptionalTiming::delay>("delay")};}
};
int main() {
    constexpr std::uint64_t id=0xabcdef1234567890ULL;
    auto binding=schema::bind_model_fields<Timing>({"Timing",id},
        schema::field_options<&Timing::delay>(0),schema::field_options<&Timing::seconds>(1),
        schema::field_options<&Timing::events>(2));
    assert(binding);
    const auto& fields=binding->layout.structures.front().fields;
    assert(fields[0].type.kind==schema::WireType::int32 && fields[1].type.kind==schema::WireType::float64 &&
           fields[2].type.arguments.front().kind==schema::WireType::uint16);
    Timing original{Millis(-123),Seconds(1.5),{Unsigned(2),Unsigned(65535)}};
    auto encoded=schema::encode_typed_model(original,*binding);
    assert(encoded);
    auto decoded=schema::decode_typed_model<Timing>(encoded->bytes(),*binding);
    assert(decoded && decoded->delay==original.delay && decoded->seconds==original.seconds &&
           decoded->events==original.events);
    auto reader=wire::Reader::parse(*encoded);
    assert(reader);
    auto record=reader->root().as_struct();
    assert(record && *record->scalar<std::int32_t>(fields[0].bit_offset)==-123 &&
           *record->scalar<double>(fields[1].bit_offset)==1.5);
    auto list=record->pointer(fields[2].pointer_index).as_list();
    assert(list && list->element_size()==wire::ElementSize::two_bytes && list->size()==2 &&
           *list->scalar<std::uint16_t>(0)==2 && *list->scalar<std::uint16_t>(1)==65535);
    auto invalid=original; invalid.delay=Millis(501);
    auto rejected=schema::encode_typed_model(invalid,*binding);
    assert(!rejected && std::holds_alternative<cx::model::validation_error>(rejected.error()));
    const auto& errors=std::get<cx::model::validation_error>(rejected.error()).errors;
    assert(errors.size()==1 && std::get<std::string>(errors[0].loc.front())=="delay");
    auto optional=schema::bind_model_fields<OptionalTiming>({"OptionalTiming",id},
        schema::field_options<&OptionalTiming::delay>(0));
    assert(!optional && optional.error().size()==1 && optional.error()[0].field=="delay");
    std::cout<<"PASS Capnp typed duration counts native scalar/list wire representation\n"
             <<"Observed wire_bytes="<<encoded->bytes().size()<<" signed_count=-123 floating_count=1.5 unsigned_counts="<<list->size()
             <<" model_errors=1 nullable_scalar_errors=1\n";
}
