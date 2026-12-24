#include "cx/model/capnp_schema_emit.hpp"
#include <cassert>
#include <string>
using namespace cx::model::capnp::schema;
int main(){
 const std::string src=R"(@0x1234;
struct Box(T) { value @0 :T; }
struct Pair(A, B) { first @0 :A; second @1 :Box(List(B)); }
struct Uses { item @0 :sample.Box(Text); nested @1 :Box(Box(Text)); }
)";
 auto d=parse(src);assert(d);assert(d->declarations.size()==3);
 assert(d->declarations[0].generic_parameters.size()==1);assert(d->declarations[0].generic_parameters[0]=="T");
 const auto& nested=d->declarations[1].fields[1].type;assert(nested.name=="Box"&&nested.arguments.size()==1);assert(nested.arguments[0].name=="List"&&nested.arguments[0].arguments[0].name=="B");
 const auto& qualified=d->declarations[2].fields[0].type;assert(qualified.name=="sample.Box"&&qualified.arguments[0].name=="Text");
 assert(!parse("@1; struct Bad(T, T) {}"));
 assert(!parse("@1; struct Bad(T,) {}"));
 assert(!parse("@1; struct Bad { value @0 :Box(Text,); }"));
 assert(!parse("@1; struct Bad { value @0 :Box(Text; }"));
 auto text=emit(*d);assert(text);auto again=parse(*text);assert(again);
 assert(again->declarations[0].generic_parameters==d->declarations[0].generic_parameters);
 assert(again->declarations[1].fields[1].type.arguments[0].arguments[0].name=="B");
 assert(again->declarations[2].fields[0].type.name=="sample.Box");
}
