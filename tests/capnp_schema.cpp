#include "support/cx/model/capnp_schema.hpp"
#include <cassert>
#include <string>
using namespace cx::model::capnp::schema;
int main(){
 auto a=parse("@0x1234; struct User { id @0 :UInt64; name @1 :Text = \"Ada\"; }");assert(a&&a->file_id==0x1234&&a->declarations[0].fields.size()==2);assert(a->declarations[0].fields[1].default_expression=="\"Ada\"");
 auto b=parse("struct Box { struct Item { values @0 :List(Text); } }");assert(b&&b->declarations[0].nested.size()==1);
 auto c=parse("struct Choice { union { text @0 :Text; num @1 :UInt32; } }");assert(c&&c->declarations[0].fields[0].union_member&&c->declarations[0].fields[1].union_member);
 auto d=parse("using X = import \"x.capnp\"; struct S {}");assert(d&&d->imports.size()==1&&d->imports[0].path=="x.capnp");
 auto e=parse("struct A { x @0 :Text");assert(!e&&e.error().location.line==1&&e.error().location.column>1);
 assert(!parse("struct A { x @65536 :Text; }"));assert(!parse("struct A { x @0 :Text; y @0 :Text; }"));assert(!parse("struct A { x @0 :Foo<Bar>; }"));
 ParseLimits q;q.max_depth=1;assert(!parse("struct A { struct B {} }",q));q={};q.max_tokens=1;assert(!parse("struct A {}",q));
 assert(!parse("interface I {}"));assert(!parse("struct A $foo {}"));
}
