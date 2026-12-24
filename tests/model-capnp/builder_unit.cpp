// SPDX-License-Identifier: Apache-2.0
#include "unit.hpp"
#include <array>
#include <bit>
namespace cp=cx::model::capnp;
using namespace std::string_view_literals;
int main() {
    cp::Builder builder({},4);
    auto root=builder.root().init_struct({2,3}); CHECK(root);
    CHECK(root->set_scalar<bool>(0,true));
    CHECK(root->set_scalar<std::int16_t>(16,-123));
    CHECK(root->set_scalar<std::uint32_t>(32,0xabcdef01u,7));
    CHECK(root->set_scalar<double>(64,-0.0,1.0));
    auto name=root->pointer(0); CHECK(name); CHECK(name->set_text("hello\0world"sv));
    auto bytes=root->pointer(1); CHECK(bytes);
    std::array<std::byte,3> data{std::byte{},std::byte{255},std::byte{1}}; CHECK(bytes->set_data(data));
    auto records=root->pointer(2); CHECK(records); auto list=records->init_struct_list({1,1},2); CHECK(list);
    for (std::size_t i=0;i<2;++i) {
        auto item=list->structure(i); CHECK(item); CHECK(item->set_scalar<std::uint64_t>(0,100+i));
        auto text=item->pointer(0); CHECK(text); CHECK(text->set_text(i==0?"first":"second"));
    }
    // Existing handles remain usable after arena vectors and segment tables grow.
    CHECK(root->set_scalar<std::int16_t>(16,-321));
    auto output=builder.finish(); CHECK(output); CHECK(builder.segment_count()>1);
    auto reader=cp::Reader::parse(*output); CHECK(reader); auto value=reader->root().as_struct(); CHECK(value);
    CHECK(*value->scalar<bool>(0)); CHECK(*value->scalar<std::int16_t>(16)==-321);
    CHECK(*value->scalar<std::uint32_t>(32,7)==0xabcdef01u);
    CHECK(std::bit_cast<std::uint64_t>(*value->scalar<double>(64,1.0))==std::bit_cast<std::uint64_t>(-0.0));
    CHECK(*value->pointer(0).text()=="hello\0world"sv);
    auto borrowed=value->pointer(1).data(); CHECK(borrowed); CHECK(std::equal(borrowed->begin(),borrowed->end(),data.begin(),data.end()));
    auto rows=value->pointer(2).as_list(); CHECK(rows); CHECK(rows->size()==2);
    auto last=rows->structure(1); CHECK(last); CHECK(*last->scalar<std::uint64_t>(0)==101); CHECK(*last->pointer(0).text()=="second");
    CHECK(!root->set_scalar<std::uint64_t>(128,1)); CHECK(!root->pointer(3));
    CHECK(!list->structure(2)); CHECK(!name->set_text(std::string_view("\xc0\x80",2)));
    // Scalar defaults are stored as XOR, including signed and floating bit patterns.
    cp::Builder exact;
    auto e=exact.root().init_struct({1,0}); CHECK(e); CHECK(e->set_scalar<std::uint64_t>(0,0x123456789abcdef0ull,0xfedcba9876543210ull));
    auto encoded=exact.finish(); CHECK(encoded);
    CHECK(unit::load(encoded->bytes(),8)==((std::uint64_t(1)<<32)|4));
    CHECK(unit::load(encoded->bytes(),24)==(0x123456789abcdef0ull^0xfedcba9876543210ull));
    // A non-null empty struct must not be encoded as the all-zero null pointer.
    cp::Builder empty;
    CHECK(empty.root().init_struct({0,0})); auto em=empty.finish(); CHECK(em);
    CHECK(unit::load(em->bytes(),8)==0xfffffffcull);
    auto emr=cp::Reader::parse(*em); CHECK(emr); CHECK(!emr->root().is_null()); CHECK(emr->root().as_struct());
    // Cross-segment aliases to inline-composite elements require a double-far landing pad.
    cp::Builder aliases({},2);
    auto ar=aliases.root().init_struct({0,1}); CHECK(ar); auto ap=ar->pointer(0); CHECK(ap);
    auto al=ap->init_struct_list({1,0},3); CHECK(al); auto middle=al->structure(1); CHECK(middle);
    CHECK(middle->set_scalar<std::uint64_t>(0,456)); CHECK(aliases.root().set(*middle));
    auto am=aliases.finish(); CHECK(am); CHECK((unit::load(am->bytes(),((aliases.segment_count()+2)&~std::size_t(1))*4)&7)==6);
    auto areader=cp::Reader::parse(*am); CHECK(areader); auto av=areader->root().as_struct(); CHECK(av); CHECK(*av->scalar<std::uint64_t>(0)==456);
    // Object handles cannot transfer ownership between unrelated arenas.
    cp::Builder foreign; CHECK(!foreign.root().set(*middle));
    cp::PointerBuilder expired;
    { cp::Builder temporary; expired=temporary.root(); }
    auto dead=expired.clear(); CHECK(!dead); CHECK(dead.error().kind==cp::ErrorCode::expired_builder);
    // Recursive references remain bounded during reading.
    cp::Builder cycle; auto c=cycle.root().init_struct({0,1}); CHECK(c); auto p=c->pointer(0); CHECK(p); CHECK(p->set(*c));
    auto cm=cycle.finish(); CHECK(cm); cp::Limits limits; limits.max_depth=2;
    auto cr=cp::Reader::parse(*cm,limits); CHECK(cr); auto c1=cr->root().as_struct(); CHECK(c1);
    auto c2=c1->pointer(0).as_struct(); CHECK(c2); auto c3=c2->pointer(0).as_struct(); CHECK(!c3); CHECK(c3.error().kind==cp::ErrorCode::limit);
    limits={}; limits.max_message_bytes=24; cp::Builder capped(limits); CHECK(!capped.root().init_struct({4,0}));
    // Pointer clearing changes reachability without exposing released backing addresses.
    CHECK(name->clear()); auto cleared=builder.finish(); CHECK(cleared); auto rr=cp::Reader::parse(*cleared); CHECK(rr);
    auto rroot=rr->root().as_struct(); CHECK(rroot); CHECK(rroot->pointer(0).is_null());

    // Reader metadata may end first; borrowed bytes, rather than Reader, are the storage lifetime boundary.
    cp::StructReader child_view;
    { auto transient=cp::Reader::parse(*encoded); CHECK(transient); auto object=transient->root().as_struct(); CHECK(object); child_view=*object; }
    CHECK(*child_view.scalar<std::uint64_t>(0,0xfedcba9876543210ull)==0x123456789abcdef0ull);
    // Raw floating payloads keep NaN bits; the model layer separately applies JSON's finite rule.
    cp::Builder fp; auto fr=fp.root().init_struct({1,0}); CHECK(fr);
    const auto nan=std::bit_cast<float>(std::uint32_t{0x7fc12345}); CHECK(fr->set_scalar<float>(0,nan,-0.0f));
    auto fm=fp.finish(); CHECK(fm); auto freader=cp::Reader::parse(*fm); CHECK(freader); auto fv=freader->root().as_struct(); CHECK(fv);
    CHECK(std::bit_cast<std::uint32_t>(*fv->scalar<float>(0,-0.0f))==0x7fc12345u);
}
