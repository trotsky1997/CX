// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <variant>
import cx.model.capnp.bound_stream;

namespace cp=cx::model::capnp;
struct Record {
    std::uint32_t id{};
    std::string name;
    static constexpr auto cx_capnp() {
        return cp::wire_schema({1,1},
            cp::scalar_field(0,0,cx::model::field<&Record::id>("id")),
            cp::pointer_field(1,0,cx::model::field<&Record::name>("name").length(1,32)));
    }
};
static void require(bool good,const char* reason) {
    if(!good)throw std::runtime_error(reason);
}
int main(){
    // All Capnp API names arrive via the imported public bound-stream module.
    cp::Builder builder;
    auto root=builder.root().init_struct({1,1});
    require(root&&root->set_scalar<std::uint32_t>(0,8),"wire model");
    auto name=root->pointer(0);
    require(name&&name->set_text(""),"wire-valid model-rejected name");
    auto invalid_frame=builder.finish(); require(bool(invalid_frame),"wire valid frame");
    std::size_t complete=0,accepted=0,rejected=0,bytes=0,writer_errors=0,transport_errors=0;
    for(bool packed:{false,true}){
        cp::CodecOptions options;options.packed=packed;
        std::ostringstream output(std::ios::binary);
        require(bool(cp::write_bound_message(output,Record{7,"first"},options)),"typed first write");
        const auto before=output.str();
        auto failed_write=cp::write_bound_message(output,Record{0,""},options);
        require(!failed_write&&std::holds_alternative<cx::model::validation_error>(failed_write.error())&&output.str()==before,"model writer rejection preserves stream");
        ++writer_errors;
        require(bool(cp::write_message(output,invalid_frame->bytes(),packed)),"wire valid invalid model");
        require(bool(cp::write_bound_message(output,Record{9,"last"},options)),"typed last write");
        const auto transport=output.str();bytes+=transport.size();
        auto surviving=[&] {
            std::istringstream input(transport,std::ios::binary);
            cp::BoundStreamReader<Record> stream(input,options);
            auto first=stream.next();
            require(first&&*first&&(*first)->id==7&&(*first)->name=="first","first owning model");
            auto bad=stream.next();
            require(!bad&&std::holds_alternative<cx::model::validation_error>(bad.error()),"separate model diagnostic");
            auto last=stream.next();
            require(last&&*last&&(*last)->id==9&&(*last)->name=="last","continues after model rejection");
            auto end=stream.next();
            require(end&&!*end,"clean EOF");
            require(stream.complete_frames()==3&&stream.decoded_models()==2&&stream.rejected_frames()==1,"actual distinct counts");
            complete+=stream.complete_frames();accepted+=stream.decoded_models();rejected+=stream.rejected_frames();
            return std::move(**first);
        }();
        require(surviving.id==7&&surviving.name=="first","model survives input destruction");
        std::istringstream broken(transport,std::ios::binary);broken.setstate(std::ios::badbit);
        cp::BoundStreamReader<Record> reader(broken,options);
        auto fault=reader.next();
        require(!fault&&std::holds_alternative<cp::Error>(fault.error()),"separate normal transport I/O diagnostic");
        require(reader.complete_frames()==0&&reader.decoded_models()==0&&reader.rejected_frames()==0,"transport error not a complete frame");
        ++transport_errors;
    }
    require(complete==6&&accepted==4&&rejected==2&&writer_errors==2&&transport_errors==2,"module aggregate observations");
    std::cout<<"PASS public cx.model.capnp.bound_stream import workflow\n"
             <<"Observed transport_bytes="<<bytes<<" complete_frames="<<complete<<" decoded_models="<<accepted
             <<" rejected_frames="<<rejected<<" writer_errors="<<writer_errors<<" transport_errors="<<transport_errors<<" owned_survivors=2\n";
}
