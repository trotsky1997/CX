// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>
#include <complex>
#include <iostream>
#include <limits>
namespace schema=cx::model::capnp::schema;
namespace wire=cx::model::capnp::impl;
struct Signal {
    std::complex<float> sample;
    std::optional<std::complex<double>> reference;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Signal::sample>("sample"),
            cx::model::field<&Signal::reference>("reference")};
    }
};
int main() {
    constexpr std::uint64_t id=0xabcdef1234567890ULL;
    auto binding=schema::bind_model_fields<Signal>({"Signal",id},
        schema::field_options<&Signal::sample>(0),schema::field_options<&Signal::reference>(1));
    assert(binding);
    const auto& fields=binding->layout.structures.front().fields;
    assert(fields[0].type.arguments.front().kind==schema::WireType::float32 &&
           fields[1].type.arguments.front().kind==schema::WireType::float64);
    const Signal original{{1.25f,-2.5f},std::complex<double>{3.125,0.5}};
    auto encoded=schema::encode_typed_model(original,*binding);
    assert(encoded);
    auto decoded=schema::decode_typed_model<Signal>(encoded->bytes(),*binding);
    assert(decoded && decoded->sample==original.sample && decoded->reference==original.reference);
    auto reader=wire::Reader::parse(*encoded);
    assert(reader);
    auto record=reader->root().as_struct();
    assert(record);
    auto sample=record->pointer(fields[0].pointer_index).as_list();
    auto reference=record->pointer(fields[1].pointer_index).as_list();
    assert(sample && sample->element_size()==wire::ElementSize::four_bytes && sample->size()==2 &&
           *sample->scalar<float>(0)==1.25f && *sample->scalar<float>(1)==-2.5f);
    assert(reference && reference->element_size()==wire::ElementSize::eight_bytes && reference->size()==2 &&
           *reference->scalar<double>(0)==3.125 && *reference->scalar<double>(1)==0.5);
    auto absent=original; absent.reference.reset();
    auto absent_frame=schema::encode_typed_model(absent,*binding);
    assert(absent_frame);
    auto absent_reader=wire::Reader::parse(*absent_frame);
    assert(absent_reader && absent_reader->root().as_struct()->pointer(fields[1].pointer_index).is_null());
    auto absent_value=schema::decode_typed_model<Signal>(absent_frame->bytes(),*binding);
    assert(absent_value && !absent_value->reference);
    auto invalid=original; invalid.sample={std::numeric_limits<float>::infinity(),0};
    auto rejected=schema::encode_typed_model(invalid,*binding);
    assert(!rejected && std::holds_alternative<cx::model::validation_error>(rejected.error()));
    auto json=cx::json::parse(R"({"sample":[1.25],"reference":null})");
    assert(json);
    auto short_frame=schema::encode_model_with_aliases(*json,*binding);
    assert(short_frame);
    auto short_result=schema::decode_typed_model<Signal>(short_frame->bytes(),*binding);
    assert(!short_result && std::holds_alternative<cx::model::validation_error>(short_result.error()));
    const auto& errors=std::get<cx::model::validation_error>(short_result.error()).errors;
    assert(errors.size()==1 && errors[0].type=="array_size");
    std::cout<<"PASS Capnp typed complex pair Float32/Float64 list binding\n"
             <<"Observed wire_bytes="<<encoded->bytes().size()+absent_frame->bytes().size()
             <<" float32_components="<<sample->size()<<" float64_components="<<reference->size()
             <<" null_optional=1 nonfinite_errors=1 arity_errors=1\n";
}
