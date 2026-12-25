// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_emit.hpp>
#include <cassert>
#include <iostream>
#include <string>
using namespace cx::model::capnp::schema;
int main(){
    const std::string source=R"(@0xabcdef1234567890;
using dep = import "dep.capnp";
struct Root @0xabcdef1234567891 {
  name @0 :Text = "Ada";
  children @1 :List(dep.Child);
  union {
    empty @2 :Void;
    number @3 :UInt32;
  }
  struct Local {
    value @0 :List(UInt16);
  }
  enum State {
    idle @0;
    ready @1;
  }
}
enum Mode { none @0; active @1; }
)";
    auto parsed=parse(source);
    assert(parsed&&parsed->file_id==0xabcdef1234567890ULL&&parsed->file_id_location);
    assert(parsed->file_id_location->offset==0);
    assert(parsed->imports.size()==1&&parsed->imports[0].alias=="dep"&&parsed->imports[0].path=="dep.capnp");
    assert(parsed->imports[0].location.offset==source.find("using dep"));
    const auto& root=parsed->declarations[0];
    assert(root.kind==Kind::structure&&root.name=="Root"&&root.id==0xabcdef1234567891ULL);
    assert(root.location.offset==source.find("struct Root"));
    assert(root.fields.size()==4&&root.nested.size()==2);
    assert(root.fields[0].default_expression=="\"Ada\""&&root.fields[0].location.offset==source.find("name @0"));
    assert(root.fields[0].location.line==4&&root.fields[0].location.column==3);
    for(unsigned i=0;i<4;++i) assert(root.fields[i].ordinal==i);
    assert(root.fields[1].type.name=="List"&&root.fields[1].type.arguments[0].name=="dep.Child");
    assert(root.fields[2].union_member&&root.fields[3].union_member&&!root.fields[1].union_member);
    assert(root.nested[0].kind==Kind::structure&&root.nested[0].fields[0].type.arguments[0].name=="UInt16");
    assert(root.nested[1].kind==Kind::enumeration&&root.nested[1].enumerators[1].ordinal==1);
    assert(parsed->declarations[1].kind==Kind::enumeration&&parsed->declarations[1].enumerators[1].name=="active");
    auto emitted=emit(*parsed); assert(emitted);
    auto round=parse(*emitted); assert(round&&round->file_id==parsed->file_id);
    const auto& rr=round->declarations[0];
    assert(rr.id==root.id&&rr.fields.size()==4&&rr.nested.size()==2);
    assert(rr.fields[0].default_expression==root.fields[0].default_expression&&rr.fields[1].type.arguments[0].name=="dep.Child");
    assert(rr.fields[2].union_member&&rr.fields[3].union_member&&rr.nested[1].enumerators[1].ordinal==1);
    assert(round->imports[0].path=="dep.capnp");
    const std::string incomplete="@0xabcdef1234567890;\nstruct A { x @0 :Text";
    auto bad=parse(incomplete); assert(!bad&&bad.error().location.line==2&&bad.error().location.column>1);
    const std::string prefix="@0xabcdef1234567890; ";
    assert(!parse(prefix+"struct A { x @65536 :Text; }"));
    assert(!parse(prefix+"struct A { x @0 :Text; y @0 :Text; }"));
    assert(!parse(prefix+"struct A { x @0x0 :Text; }"));
    // The current native parser accepts angle-bracket type spelling as a
    // CX source extension. The emitter canonicalizes it to standard IDL.
    auto extension=parse(prefix+"struct A { x @0 :Foo<Bar>; }");
    assert(extension&&extension->declarations[0].fields[0].type.arguments[0].name=="Bar");
    auto canonical=emit(*extension);
    assert(canonical&&canonical->find("Foo(Bar)")!=std::string::npos);
    assert(!parse(prefix+"struct A { x @0 :Foo<Bar; }"));
    assert(!parse("struct MissingId {}"));
    ParseLimits limits; limits.max_depth=1;
    assert(!parse(prefix+"struct A { struct B { struct C {} } }",limits));
    limits={}; limits.max_tokens=1; assert(!parse(prefix+"struct A {}",limits));
    std::cout<<"PASS native IDL parse/emit/reparse structured source workflow\n"
             <<"Observed source_bytes="<<source.size()<<" emitted_bytes="<<emitted->size()
             <<" fields="<<rr.fields.size()<<" nested="<<rr.nested.size()
             <<" imported_references="<<round->imports.size()<<" ordinal_max="<<rr.fields.back().ordinal
             <<" field_line="<<root.fields[0].location.line<<" field_column="<<root.fields[0].location.column
             <<" incomplete_line="<<bad.error().location.line<<" incomplete_column="<<bad.error().location.column<<"\n";
}
