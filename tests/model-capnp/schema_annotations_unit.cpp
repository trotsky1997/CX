#include "cx/model/capnp_schema_emit.hpp"
#include <cassert>
#include <string>
#include <iostream>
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
 // Reject an absent first expression, without disallowing nested comma use.
 for (const std::string bad : {"@1; $x(,);", "@1; $x(,1);",
                               "@1; struct A { x @0 :Text $x(,); }"}) {
     const auto invalid = parse(bad);
     assert(!invalid);
     assert(invalid.error().message == "annotation argument cannot begin with a comma");
     assert(invalid.error().location.offset == bad.find(','));
 }
 const auto nested = parse("@1; $x([1,2]); $y((first=1,second=2)); $z(\",\");");
 assert(nested && nested->annotations.size() == 3);
 assert(nested->annotations[0].expression == "[1,2]");
 assert(nested->annotations[1].expression.has_value());
 assert(nested->annotations[2].expression == "\",\"");
 const auto nested_emitted = emit(*nested);
 assert(nested_emitted);
 const auto nested_again = parse(*nested_emitted);
 assert(nested_again && nested_again->annotations.size() == nested->annotations.size());
 for (std::size_t i = 0; i < nested->annotations.size(); ++i)
     assert(nested_again->annotations[i].expression == nested->annotations[i].expression);
 std::cout << "PASS Capnp annotation arguments reject leading comma and preserve nested expressions\n";
 const std::string original_argument = "  [1, /* note */ 2,\n    3]  ";
 const std::string spelling_source = "@1; $data(" + original_argument + ");";
 const auto spelling = parse(spelling_source);
 assert(spelling && spelling->annotations.size() == 1);
 assert(spelling->annotations[0].expression == original_argument);
 assert(spelling->annotations[0].location.offset == spelling_source.find('$'));
 const auto spelling_emitted = emit(*spelling);
 assert(spelling_emitted && spelling_emitted->find(original_argument) != std::string::npos);
 const auto spelling_again = parse(*spelling_emitted);
 assert(spelling_again && spelling_again->annotations[0].expression == original_argument);
 const auto comment_only = parse("@1; $data( /* comment only */ );");
 assert(!comment_only); // raw spelling never turns a missing argument into a value.
 std::cout << "PASS Capnp annotation exact source argument spelling roundtrip\n";
}