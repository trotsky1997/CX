#include "cx/model/capnp_schema_emit.hpp"
#include <cassert>
#include <string>
using namespace cx::model::capnp::schema;
int main(){
 const std::string src=R"(@0x1234;
annotation label @0x9000000000000001 (file, struct, field, enum, enumerant) :Text;
$label("workspace");
struct Box $label("container") {
  value @0 :Text $label("payload");
  enum State $label("kind") { ready @0 $label; }
})";
 auto d=parse(src);assert(d);assert(d->annotation_declarations.size()==1);assert(d->annotations.size()==1);assert(d->declarations[0].annotations[0].expression=="\"container\"");assert(d->declarations[0].fields[0].annotations[0].name=="label");assert(d->declarations[0].nested[0].enumerators[0].annotations.size()==1);
 auto text=emit(*d);assert(text);auto again=parse(*text);assert(again);assert(again->annotation_declarations[0].targets.size()==5);assert(again->declarations[0].fields[0].annotations[0].expression=="\"payload\"");
 assert(!parse("@1; struct A $unknown() {}"));
 assert(!parse("@1; annotation x @2 (unknown) :Text;"));
 assert(!parse("@1; struct A { $x; }"));
 assert(!parse("@1; struct A { x @0 :Text $x(,); }"));
 assert(!parse("@1; annotation x @2 (field, field) :Text;"));
}