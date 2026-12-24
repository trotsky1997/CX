// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_bound_stream.hpp>
#include <cassert>
#include <sstream>
#include <string>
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
int main() {
    for(bool packed:{false,true}) {
        std::stringstream stream;
        cp::CodecOptions options; options.packed=packed;
        assert(cp::write_bound_message(stream,Record{7,"alpha"},options));
        assert(cp::write_bound_message(stream,Record{11,"beta"},options));
        cp::BoundStreamReader<Record> reader(stream,options);
        auto first=reader.next(); assert(first && *first && (*first)->id==7 && (*first)->name=="alpha");
        auto second=reader.next(); assert(second && *second && (*second)->id==11 && (*second)->name=="beta");
        auto end=reader.next(); assert(end && !*end);
    }
    std::stringstream stream;
    auto invalid=cp::write_bound_message(stream,Record{1,""});
    assert(!invalid && std::holds_alternative<cx::model::impl::validation_error>(invalid.error()));
    assert(stream.str().empty());
    assert(cp::write_bound_message(stream,Record{19,"truncated"}));
    auto complete=stream.str(); complete.pop_back();
    std::stringstream broken(complete);
    cp::BoundStreamReader<Record> reader(broken);
    auto error=reader.next(); assert(!error && std::holds_alternative<cp::impl::Error>(error.error()));
}
