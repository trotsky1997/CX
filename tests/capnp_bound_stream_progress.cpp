// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_bound_stream.hpp>
#include <cassert>
#include <sstream>
#include <iostream>
namespace cp=cx::model::capnp;
namespace wire=cx::model::capnp::impl;
struct Record {
    std::uint32_t id{};
    std::string name;
    static constexpr auto cx_capnp() {
        return cp::wire_schema({1,1},
            cp::scalar_field(0,0,cx::model::field<&Record::id>("id")),
            cp::pointer_field(1,0,cx::model::field<&Record::name>("name").length(1,32)));
    }
};
int main() {
    wire::Builder builder;
    auto root=builder.root().init_struct({1,1});
    assert(root && root->set_scalar<std::uint32_t>(0,8));
    auto name=root->pointer(0);assert(name && name->set_text(""));
    auto invalid_frame=builder.finish();
    assert(invalid_frame);
    std::size_t complete=0,accepted=0,rejected=0,bytes=0,writer_errors=0,transport_errors=0;
    for(bool packed:{false,true}) {
        cp::CodecOptions options;options.packed=packed;
        std::ostringstream output(std::ios::binary);
        assert(cp::write_bound_message(output,Record{7,"first"},options));
        auto before=output.str();
        auto denied=cp::write_bound_message(output,Record{0,""},options);
        assert(!denied && std::holds_alternative<cx::model::impl::validation_error>(denied.error()) &&
               output.str()==before); ++writer_errors;
        assert(cp::write_message(output,invalid_frame->bytes(),packed));
        assert(cp::write_bound_message(output,Record{9,"last"},options));
        const auto data=output.str();bytes+=data.size();
        std::istringstream input(data,std::ios::binary);
        cp::BoundStreamReader<Record> reader(input,options);
        auto first=reader.next();
        assert(first && *first && (*first)->id==7 && (*first)->name=="first" &&
               reader.complete_frames()==1 && reader.decoded_models()==1 && reader.rejected_frames()==0);
        auto error=reader.next();
        assert(!error && std::holds_alternative<cx::model::impl::validation_error>(error.error()) &&
               reader.complete_frames()==2 && reader.decoded_models()==1 && reader.rejected_frames()==1);
        auto last=reader.next();
        assert(last && *last && (*last)->id==9 && (*last)->name=="last" &&
               reader.complete_frames()==3 && reader.decoded_models()==2 && reader.rejected_frames()==1);
        auto end=reader.next();
        assert(end && !*end && (*first)->name=="first");
        assert(reader.complete_frames()==3 && reader.decoded_models()==2 && reader.rejected_frames()==1);
        complete+=reader.complete_frames();accepted+=reader.decoded_models();rejected+=reader.rejected_frames();
        std::istringstream broken(data,std::ios::binary);
        broken.setstate(std::ios::badbit);
        cp::BoundStreamReader<Record> failed(broken,options);
        auto failure=failed.next();
        assert(!failure && std::holds_alternative<wire::Error>(failure.error()) &&
               failed.complete_frames()==0 && failed.decoded_models()==0 && failed.rejected_frames()==0);
        ++transport_errors;
    }
    assert(complete==6 && accepted==4 && rejected==2 && writer_errors==2 && transport_errors==2);
    std::cout<<"PASS Capnp bound stream complete frames vs typed model progress\n"
             <<"Observed transport_bytes="<<bytes<<" complete_frames="<<complete<<" accepted_models="<<accepted
             <<" rejected_frames="<<rejected<<" writer_validation_errors="<<writer_errors
             <<" transport_errors_not_counted="<<transport_errors<<" retained_owned_models=2\n";
}
