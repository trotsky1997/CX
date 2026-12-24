// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_tools.hpp>
#include <array>
#include <stdexcept>
using namespace cx::model::capnp;
namespace {
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
std::shared_ptr<const schema::LayoutDocument> compile(std::string_view source){
    auto document=schema::parse(source);require(bool(document),"schema parse");
    auto layout=schema::layout_document(*document);require(bool(layout),"schema wire layout");
    return std::make_shared<const schema::LayoutDocument>(std::move(*layout));
}
template<class F>void rejected(F&& action){bool failed=false;try{action();}catch(const std::runtime_error&){failed=true;}require(failed,"expected cursor construction error");}
void owning_nested_list(){
    auto layout=compile("@0xa877112233445566; struct Root { nested @0 :Nested; struct Nested { items @0 :List(Item); struct Item { value @0 :UInt32; text @1 :Text; } } }");
    const std::array<dynamic::ListPathStep,2> path{{{std::string("nested"),0},{std::string("items"),0}}};
    auto cursor=[&]{
        cx::json::array rows{cx::json::object{{"value",10u},{"text","one"}},cx::json::object{{"value",20u},{"text","two"}},cx::json::object{{"value",30u},{"text","three"}}};
        cx::json::value root=cx::json::object{{"nested",cx::json::object{{"items",std::move(rows)}}}};
        auto message=dynamic::encode(root,*layout,"Root");require(bool(message),"ordinary framed message");
        dynamic::DynamicListStream result(message->bytes(),layout,"Root",path);
        message->clear(); // The returned cursor owns an independent image.
        return result;
    }();
    require(cursor.size()==3&&cursor.position()==0,"cursor count");
    std::stop_source stop;stop.request_stop();
    bool cancelled=false;try{cursor.next(stop.get_token());}catch(const dynamic::ListStreamCancelled&){cancelled=true;}
    require(cancelled&&cursor.position()==0,"stop does not consume");
    auto first=cursor.next();require(bool(first)&&bool(*first),"first owning element");
    require((**first).at("value").integer()==10&&(**first).at("text").string()=="one","first structure");
    auto second=cursor.next(),third=cursor.next();require(bool(second)&&bool(*second)&&bool(third)&&bool(*third),"remaining structures");
    require((**second).at("value").integer()==20&&(**third).at("value").integer()==30,"ordered cursor elements");
    require(!cursor.next()&&cursor.position()==3,"end of list");
    require((**first).at("text").string()=="one","earlier values stay owned");
    auto bad_path=path;bad_path[1].pointer_slot=1;
    cx::json::array small_rows;
    small_rows.emplace_back(cx::json::object{{"value",1u},{"text","data"}});
    cx::json::object nested{{"items",std::move(small_rows)}};
    cx::json::value root=cx::json::object{{"nested",std::move(nested)}};
    auto message=dynamic::encode(root,*layout,"Root");require(bool(message),"bounded fixture");
    rejected([&]{dynamic::DynamicListStream bad(message->bytes(),layout,"Root",bad_path);});
    dynamic::DynamicListStream bounded(message->bytes(),layout,"Root",path,{}, {1,64});
    auto limited=bounded.next();require(bool(limited)&&!*limited&&limited->error().code==dynamic::ErrorCode::limit,"inline body word allowance");
    require(bounded.position()==1&&!bounded.next(),"failed element consumed exactly once");
    auto truncated=message->clone();truncated.resize(truncated.size()-1);
    rejected([&]{dynamic::DynamicListStream bad(truncated.bytes(),layout,"Root",path);});
}
void null_defaults_and_far_messages(){
    auto layout=compile("@0xa877112233445567; struct Root { items @0 :List(UInt32) = [7, 8]; }");
    const std::array<dynamic::ListPathStep,1> path{{{std::string("items"),0}}};
    impl::Builder builder;auto root=builder.root().init_struct({0,1});require(bool(root),"default root");
    auto message=builder.finish();require(bool(message),"default wire image");
    dynamic::DynamicListStream defaults(message->bytes(),layout,"Root",path);
    require(defaults.size()==2,"schema list default count");
    auto first=defaults.next(),second=defaults.next();require(first&&*first&&second&&*second,"owning defaults");
    require((**first).integer()==7&&(**second).integer()==8,"schema default values");
    auto plain=compile("@0xa877112233445568; struct Root { items @0 :List(Text); }");
    dynamic::Options options;options.preferred_segment_words=1;
    cx::json::value data=cx::json::object{{"items",cx::json::array{"one","two","three"}}};
    auto far=dynamic::encode(data,*plain,"Root",options);require(bool(far),"segmented text-list image");
    dynamic::DynamicListStream cursor(far->bytes(),plain,"Root",path);
    for(const auto* expected:{"one","two","three"}){auto item=cursor.next();require(item&&*item&&(**item).string()==expected,"standard Reader handles far pointers");}
    require(!cursor.next(),"far list complete");
}
}
int main(){owning_nested_list();null_defaults_and_far_messages();}
