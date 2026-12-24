// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
import cx.model.capnp.schema;
namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
namespace wire=cx::model::capnp;
int main(){
    auto document=schema::parse("@0x9182736455463728; struct Root { items @0 :List(UInt32); }");
    if(!document)throw std::runtime_error("module schema parse");
    auto computed=schema::layout_document(*document);
    if(!computed)throw std::runtime_error("module schema layout");
    auto layout=std::make_shared<const schema::LayoutDocument>(std::move(*computed));
    wire::Builder builder;
    auto root=builder.root().init_struct({0,1});
    if(!root)throw std::runtime_error("module builder root");
    auto pointer=root->pointer(0);
    if(!pointer)throw std::runtime_error("module builder field");
    auto list=pointer->init_list(wire::ElementSize::four_bytes,2);
    if(!list||!list->set_scalar<std::uint32_t>(0,7)||!list->set_scalar<std::uint32_t>(1,9))
        throw std::runtime_error("module builder list");
    auto image=builder.finish();if(!image)throw std::runtime_error("module wire image");
    const std::array<dynamic::ListPathStep,1> path{{{std::string("items"),0}}};
    dynamic::DynamicListStream cursor(image->bytes(),layout,"Root",path);
    auto first=cursor.next(),second=cursor.next();
    if(!first||!*first||!second||!*second||(**first).integer()!=7||(**second).integer()!=9||cursor.next())
        throw std::runtime_error("public schema module list cursor");
}
