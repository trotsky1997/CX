// SPDX-License-Identifier: Apache-2.0
#include "unit.hpp"
#include <cx/model/capnp_model.hpp>
#include <string>
#include <variant>
#include <vector>
namespace cp=cx::model::capnp;
struct Choice {
    enum class Which:std::uint16_t{none=0,count=1,name=2};
    Which cx_which=Which::none;
    bool header=false;std::monostate none;
    std::uint32_t count=999;std::string name;std::uint8_t tail=0;
    static auto cx_capnp(){return cp::wire_schema({1,1},
        cp::scalar_field(0,0,cx::model::field<&Choice::header>("header")),
        cp::union_case<&Choice::cx_which>(16,0,cp::void_field(1,cx::model::field<&Choice::none>("none"))),
        cp::union_case<&Choice::cx_which>(16,1,cp::scalar_field(2,32,cx::model::field<&Choice::count>("count").range(0,100),std::uint32_t{7})),
        cp::union_case<&Choice::cx_which>(16,2,cp::pointer_field(3,0,cx::model::field<&Choice::name>("name").length(1,32))),
        cp::scalar_field(4,8,cx::model::field<&Choice::tail>("tail")));}
};
struct TextChoice {
    std::uint16_t which=0;std::string first,second;
    static auto cx_capnp(){return cp::wire_schema({1,1},
        cp::union_case<&TextChoice::which>(0,0,cp::pointer_field(0,0,cx::model::field<&TextChoice::first>("first").length(1,32))),
        cp::union_case<&TextChoice::which>(0,1,cp::pointer_field(1,0,cx::model::field<&TextChoice::second>("second").length(1,32))));}
};
struct VoidValues {
    std::monostate empty;
    std::vector<std::monostate> values;
    static auto cx_capnp(){return cp::wire_schema({0,1},cp::void_field(0,cx::model::field<&VoidValues::empty>("empty")),cp::pointer_field(1,0,cx::model::field<&VoidValues::values>("values")));}
};
struct BadTagOverlap {
    std::uint16_t which=0,field=0;std::monostate none;
    static auto cx_capnp(){return cp::wire_schema({1,0},
        cp::scalar_field(0,0,cx::model::field<&BadTagOverlap::field>("field")),
        cp::union_case<&BadTagOverlap::which>(0,0,cp::void_field(1,cx::model::field<&BadTagOverlap::none>("none"))));}
};
int main(){
    Choice absent;absent.header=true;absent.tail=9;
    auto none=cp::encode_model(absent);CHECK(none); // Inactive name/count rules do not run.
    auto n=cp::decode_model<Choice>(none->bytes());CHECK(n);CHECK(n->cx_which==Choice::Which::none);CHECK(n->header);CHECK(n->tail==9);
    Choice number;number.cx_which=Choice::Which::count;number.count=7;
    auto bytes=cp::encode_model(number);CHECK(bytes);auto reader=cp::Reader::parse(*bytes);CHECK(reader);auto raw=reader->root().as_struct();CHECK(raw);
    CHECK(*raw->scalar<std::uint16_t>(16)==1);CHECK(*raw->scalar<std::uint32_t>(32)==0); // XOR default 7.
    auto decoded=cp::decode_model<Choice>(bytes->bytes());CHECK(decoded);CHECK(decoded->cx_which==Choice::Which::count);CHECK(decoded->count==7);
    Choice text;text.cx_which=Choice::Which::name;text.name="selected";
    auto saved=cp::encode_model(text);CHECK(saved);auto loaded=cp::decode_model<Choice>(saved->bytes());CHECK(loaded);CHECK(loaded->name=="selected");
    saved->clear();CHECK(loaded->name=="selected");
    text.name="";CHECK(!cp::encode_model(text));
    Choice unknown;unknown.cx_which=static_cast<Choice::Which>(99);auto bad=cp::encode_model(unknown);CHECK(!bad);CHECK(bad.error().errors[0].type=="capnp_discriminant");
    cp::Builder invalid;auto invalid_root=invalid.root().init_struct({1,1});CHECK(invalid_root);CHECK(invalid_root->set_scalar<std::uint16_t>(16,99));
    auto invalid_message=invalid.finish();CHECK(invalid_message);auto unknown_wire=cp::decode_model<Choice>(invalid_message->bytes());CHECK(!unknown_wire);
    CHECK(unknown_wire.error().errors[0].type=="capnp_discriminant");CHECK(unknown_wire.error().errors[0].wire);CHECK(unknown_wire.error().errors[0].offset);
    TextChoice overlap;overlap.which=1;overlap.second="second";
    auto a=cp::encode_model(overlap);CHECK(a);auto b=cp::decode_model<TextChoice>(a->bytes());CHECK(b);CHECK(b->which==1);CHECK(b->second=="second");
    CHECK(!cp::encode_model(BadTagOverlap{}));
    VoidValues voids;voids.values.resize(5);auto v=cp::encode_model(voids);CHECK(v);
    auto vr=cp::Reader::parse(*v);CHECK(vr);auto root=vr->root().as_struct();CHECK(root);auto list=root->pointer(0).as_list();CHECK(list);
    CHECK(list->element_size()==cp::ElementSize::empty);CHECK(list->size()==5);
    auto back=cp::decode_model<VoidValues>(v->bytes());CHECK(back);CHECK(back->values.size()==5);
    cp::CodecOptions limited;limited.wire.max_list_elements=4;CHECK(!cp::decode_model<VoidValues>(v->bytes(),limited));
}
