// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_evolution.hpp"
#include <cassert>
#include <iostream>
#include <string_view>

using namespace cx::model::capnp::schema;

void capnp_evolution_source_cases() {
    constexpr auto before=R"(@0xabc;
struct Item { value @0 :UInt32 = 1; old @1 :Text; }
enum Mode { off @0; on @1; }
struct Outer { child @0 :UInt32; struct Inner { x @0 :Bool; } }
)";
    constexpr auto after=R"(@0xabc;
struct Item { value @0 :UInt64 = 2; fresh @2 :Text; }
enum Mode { disabled @0; on @1; idle @2; }
struct Outer { child @0 :UInt32; struct Inner { x @0 :Text; y @1 :Bool; } }
)";
    auto old_schema=parse(before); auto new_schema=parse(after);
    assert(old_schema && new_schema);
    const auto report=compare(*old_schema,*new_schema);
    assert(!report.changes.empty());
}

void declaration_identity_changes() {
    constexpr std::string_view before = R"capnp(@0xaabbccddeeff0011;
struct Outer {
  struct Entry @0xaabbccddeeff0012 { value @0 :UInt16; }
}
interface Service @0xaabbccddeeff0014 {}
enum Mode { ready @0; }
)capnp";
    constexpr std::string_view after = R"capnp(@0xaabbccddeeff0011;
struct Outer {
  struct Entry @0xaabbccddeeff0013 { value @0 :UInt16; }
}
interface Service @0xaabbccddeeff0014 {}
enum Mode { ready @0; }
)capnp";
    const auto old_doc = parse(before), new_doc = parse(after);
    assert(old_doc && new_doc);
    const auto unchanged = compare(*old_doc, *old_doc);
    assert(unchanged.changes.empty() && unchanged.compatibility == Compatibility::compatible);
    const auto changed = compare(*old_doc, *new_doc);
    assert(changed.compatibility == Compatibility::incompatible && changed.changes.size() == 1);
    const auto& event = changed.changes.front();
    assert(event.kind == EvolutionKind::declaration_id_changed && event.declaration == "Outer.Entry");
    assert(event.compatibility == Compatibility::incompatible && event.has_old_location && event.has_new_location);
    assert(event.old_location.offset == before.find("struct Entry") &&
           event.new_location.offset == after.find("struct Entry"));
    const auto implicit = parse("@0xaabbccddeeff0011; interface Service {}");
    const auto explicit_id = parse("@0xaabbccddeeff0011; interface Service @0xaabbccddeeff0014 {}");
    assert(implicit && explicit_id);
    for (auto report : {compare(*implicit, *explicit_id), compare(*explicit_id, *implicit)}) {
        assert(report.compatibility == Compatibility::unknown && report.changes.size() == 1);
        assert(report.changes.front().kind == EvolutionKind::declaration_id_changed);
        assert(report.changes.front().compatibility == Compatibility::unknown);
    }
    std::cout << "PASS Capnp evolution explicit declaration identity changes\n";
}

void interface_method_changes() {
    constexpr std::string_view before = R"capnp(@1;
interface Service {
    fetch @0 (values :List(UInt16)) -> (count :UInt32);
    remove @1 () -> ();
}
)capnp";
    constexpr std::string_view after = R"capnp(@1;
interface Service {
    fetch @0 (values :List(UInt32)) -> (count :UInt32);
    added @2 () -> (ready :Bool);
}
)capnp";
    auto a=parse(before), b=parse(after);
    assert(a && b);
    const auto report=compare(*a,*b);
    assert(report.compatibility==Compatibility::unknown && report.changes.size()==3);
    const auto& changed=report.changes[0];
    assert(changed.kind==EvolutionKind::method_signature_changed && changed.subject=="fetch" &&
           changed.declaration=="Service" && changed.has_old_location && changed.has_new_location);
    assert(changed.old_location.offset==before.find("fetch") && changed.new_location.offset==after.find("fetch"));
    const auto& removed=report.changes[1];
    assert(removed.kind==EvolutionKind::method_removed && removed.subject=="remove" &&
           removed.has_old_location && !removed.has_new_location && removed.old_location.offset==before.find("remove"));
    const auto& added=report.changes[2];
    assert(added.kind==EvolutionKind::method_added && added.subject=="added" &&
           !added.has_old_location && added.has_new_location && added.new_location.offset==after.find("added"));
    const auto reordered=parse("@1; interface Service { remove @1 () -> (); fetch @0(values:List(UInt16))->(count:UInt32); }");
    assert(reordered);
    assert(compare(*a,*reordered).changes.empty());
    const auto result_change=parse("@1; interface Service { remove @1 () -> (); fetch @0(values:List(UInt16))->(count:UInt16); }");
    assert(result_change && compare(*a,*result_change).changes.size()==1);
    assert(compare(*a,*result_change).changes.front().kind==EvolutionKind::method_signature_changed);
    std::cout << "PASS Capnp evolution interface method source signature and ordinal changes\n";
}

void generic_declaration_changes() {
    constexpr std::string_view before=R"capnp(@1;
struct Box(T,U) { value @0 :UInt16; }
interface Service(T) { ping @0 () -> (); }
)capnp";
    constexpr std::string_view after=R"capnp(@1;
struct Box(U,T) { value @0 :UInt16; }
interface Service(T,V) { ping @0 () -> (); }
)capnp";
    const auto a=parse(before), b=parse(after);
    assert(a && b);
    const auto report=compare(*a,*b);
    assert(report.compatibility==Compatibility::unknown && report.changes.size()==2);
    const auto& box=report.changes[0];
    assert(box.kind==EvolutionKind::generic_parameters_changed && box.declaration=="Box" &&
           box.has_old_location && box.has_new_location);
    assert(box.old_location.offset==before.find("struct Box") && box.new_location.offset==after.find("struct Box"));
    const auto& service=report.changes[1];
    assert(service.kind==EvolutionKind::generic_parameters_changed && service.declaration=="Service" &&
           service.has_old_location && service.has_new_location);
    const auto formatted=parse("@1; interface Service ( T ) { ping @0()->(); } struct Box ( T , U ) { value @0:UInt16; }");
    assert(formatted && compare(*a,*formatted).changes.empty());
    const auto nongeneric=parse("@1; struct Box { value @0 :UInt16; }");
    const auto generic=parse("@1; struct Box(T) { value @0 :UInt16; }");
    assert(nongeneric && generic);
    for(const auto& change : {compare(*nongeneric,*generic),compare(*generic,*nongeneric)}) {
        assert(change.changes.size()==1 && change.compatibility==Compatibility::unknown);
        assert(change.changes.front().kind==EvolutionKind::generic_parameters_changed);
    }
    std::cout << "PASS Capnp evolution generic declaration parameter changes\n";
}

void interface_base_changes() {
    constexpr std::string_view before=R"capnp(@1;
interface A {}
interface B {}
interface Service extends(A,B) { ping @0 () -> (); }
)capnp";
    constexpr std::string_view after=R"capnp(@1;
interface A {}
interface B {}
interface Service extends(B,A) { ping @0 () -> (); }
)capnp";
    const auto a=parse(before), b=parse(after);
    assert(a && b);
    const auto report=compare(*a,*b);
    assert(report.compatibility==Compatibility::unknown && report.changes.size()==1);
    const auto& bases=report.changes.front();
    assert(bases.kind==EvolutionKind::interface_bases_changed && bases.declaration=="Service" &&
           bases.compatibility==Compatibility::unknown && bases.has_old_location && bases.has_new_location);
    assert(bases.old_location.offset==before.find("interface Service") &&
           bases.new_location.offset==after.find("interface Service"));
    const auto formatted=parse("@1; interface B {} interface Service extends ( A , B ) { ping @0()->(); } interface A {}");
    assert(formatted && compare(*a,*formatted).changes.empty());
    const auto removed=parse("@1; interface A {} interface B {} interface Service { ping @0()->(); }");
    assert(removed);
    for(const auto& changed : {compare(*a,*removed),compare(*removed,*a)}) {
        assert(changed.changes.size()==1 && changed.compatibility==Compatibility::unknown);
        assert(changed.changes.front().kind==EvolutionKind::interface_bases_changed);
    }
    const auto renamed=parse("@1; interface A {} interface B {} interface Service extends(A, External.Reader) { ping @0()->(); }");
    assert(renamed && compare(*a,*renamed).changes.size()==1);
    assert(compare(*a,*renamed).changes.front().kind==EvolutionKind::interface_bases_changed);
    std::cout << "PASS Capnp evolution ordered interface base source names\n";
}

void annotation_declaration_changes() {
    constexpr std::string_view before=R"capnp(@1;
annotation value @2 (struct, field) :List(UInt16);
annotation removed @3 (file) :Void;
)capnp";
    constexpr std::string_view after=R"capnp(@1;
annotation value @2 (struct, field) :List(UInt32);
annotation added @4 (file) :Void;
)capnp";
    const auto a=parse(before), b=parse(after);
    assert(a && b);
    const auto report=compare(*a,*b);
    assert(report.compatibility==Compatibility::unknown && report.changes.size()==3);
    const auto& removed=report.changes[0];
    assert(removed.kind==EvolutionKind::annotation_declaration_removed && removed.subject=="removed" &&
           removed.has_old_location && !removed.has_new_location && removed.old_location.offset==before.find("annotation removed"));
    const auto& changed=report.changes[1];
    assert(changed.kind==EvolutionKind::annotation_declaration_changed && changed.subject=="value" &&
           changed.has_old_location && changed.has_new_location &&
           changed.old_location.offset==before.find("annotation value") && changed.new_location.offset==after.find("annotation value"));
    const auto& added=report.changes[2];
    assert(added.kind==EvolutionKind::annotation_declaration_added && added.subject=="added" &&
           !added.has_old_location && added.has_new_location && added.new_location.offset==after.find("annotation added"));
    const auto formatted=parse("@1; annotation removed @3(file):Void; annotation value @2(struct,field):List(UInt16);");
    assert(formatted && compare(*a,*formatted).changes.empty());
    for (const auto source : {"@1; annotation removed @3(file):Void; annotation value @5(struct,field):List(UInt16);",
                              "@1; annotation removed @3(file):Void; annotation value @2(field,struct):List(UInt16);"}) {
        const auto mutated=parse(source);
        assert(mutated);
        auto single=compare(*a,*mutated);
        assert(single.changes.size()==1 && single.compatibility==Compatibility::unknown);
        assert(single.changes.front().kind==EvolutionKind::annotation_declaration_changed);
    }
    std::cout << "PASS Capnp evolution annotation declaration source metadata\n";
}

void annotation_application_changes() {
    constexpr std::string_view before=R"capnp(@1;
$tag("file");
struct Box $tag("old-struct") {
  value @0 :UInt16 $tag("old-field");
}
enum Mode $tag("old-enum") { ready @0 $tag("old-member"); }
interface Service $tag("old-interface") {}
)capnp";
    constexpr std::string_view after=R"capnp(@1;
$tag("new-file");
struct Box $tag("new-struct") {
  value @0 :UInt16;
}
enum Mode $tag("new-enum") { ready @0 $other("new-member"); }
interface Service $tag("new-interface") {}
)capnp";
    auto a=parse(before), b=parse(after);
    assert(a && b);
    const auto report=compare(*a,*b);
    assert(report.compatibility==Compatibility::unknown && report.changes.size()==6);
    const std::pair<std::string_view,std::string_view> sites[]={{"", "file"},{"Box","Box"},{"Box","value"},
        {"Mode","Mode"},{"Mode","ready"},{"Service","Service"}};
    for(std::size_t i=0;i<report.changes.size();++i) {
        const auto& c=report.changes[i];
        assert(c.kind==EvolutionKind::annotation_applications_changed && c.compatibility==Compatibility::unknown);
        assert(c.declaration==sites[i].first && c.subject==sites[i].second && c.has_old_location && c.has_new_location);
    }
    assert(report.changes[0].old_location.offset==before.find("$tag") &&
           report.changes[0].new_location.offset==after.find("$tag"));
    assert(report.changes[2].old_location.offset==before.find("value") &&
           report.changes[2].new_location.offset==after.find("value"));
    auto empty=parse("@1;"), one=parse("@1; $tag;");
    assert(empty && one);
    auto added=compare(*empty,*one), removed=compare(*one,*empty);
    assert(added.changes.size()==1 && !added.changes[0].has_old_location && added.changes[0].has_new_location);
    assert(removed.changes.size()==1 && removed.changes[0].has_old_location && !removed.changes[0].has_new_location);
    auto formatted=parse("@1; $tag;\n");
    assert(formatted && compare(*one,*formatted).changes.empty());
    auto spaced=parse("@1; $tag( 1 );"), compact=parse("@1; $tag(1);");
    assert(spaced && compact && compare(*spaced,*compact).changes.size()==1);
    std::cout << "PASS Capnp evolution annotation application source metadata\n";
}

void file_identity_changes() {
    const auto a=parse("@0xaabbccddeeff0011; struct Box { value @0 :UInt16; }");
    const auto b=parse("@0xaabbccddeeff0012; struct Box { value @0 :UInt16; }");
    assert(a && b);
    const auto report=compare(*a,*b);
    assert(report.compatibility==Compatibility::unknown && report.changes.size()==1);
    const auto& event=report.changes.front();
    assert(event.kind==EvolutionKind::file_id_changed && event.declaration.empty() &&
           event.subject=="file" && event.compatibility==Compatibility::unknown);
    assert(event.message=="File ID changed from 0xaabbccddeeff0011 to 0xaabbccddeeff0012");
    assert(event.has_old_location && event.has_new_location);
    assert(event.old_location.offset==0 && event.new_location.offset==0);
    auto synthetic=*a;
    synthetic.file_id_location.reset();
    auto partial=compare(synthetic,*b);
    assert(!partial.changes.front().has_old_location && partial.changes.front().has_new_location);
    const std::string_view shifted_source="# comment\n  @0xaabbccddeeff0012;";
    auto shifted=parse(shifted_source);
    assert(shifted && shifted->file_id_location);
    assert(shifted->file_id_location->offset==shifted_source.find('@') &&
           shifted->file_id_location->line==2 && shifted->file_id_location->column==3);
    const auto formatted=parse("@0xAABBCCDDEEFF0011;\nstruct Box{value @0:UInt16;}");
    assert(formatted && compare(*a,*formatted).changes.empty());
    const auto no_declarations1=parse("@1;"), no_declarations2=parse("@2;");
    assert(no_declarations1 && no_declarations2);
    assert(compare(*no_declarations1,*no_declarations2).changes.size()==1);
    const auto mixed=parse("@0xaabbccddeeff0012; struct Box { value @0 :UInt32; }");
    assert(mixed);
    const auto combined=compare(*a,*mixed);
    assert(combined.changes.size()==2 && combined.compatibility==Compatibility::incompatible);
    assert(combined.changes.front().kind==EvolutionKind::file_id_changed);
    assert(combined.changes[1].kind==EvolutionKind::field_type_changed);
    std::cout << "PASS Capnp evolution file identity change reporting\n";
}

void import_metadata_changes() {
    constexpr std::string_view before=R"capnp(@1;
using A = import "a.capnp";
using B = import "b.capnp";
struct Box { item @0 :A.Item; }
)capnp";
    constexpr std::string_view after=R"capnp(@1;
using A = import "other.capnp";
using B = import "b.capnp";
struct Box { item @0 :A.Item; }
)capnp";
    auto a=parse(before), b=parse(after);
    assert(a && b);
    auto report=compare(*a,*b);
    assert(report.compatibility==Compatibility::unknown && report.changes.size()==1);
    auto& event=report.changes.front();
    assert(event.kind==EvolutionKind::import_metadata_changed && event.declaration.empty() &&
           event.subject=="imports" && event.has_old_location && event.has_new_location);
    assert(event.old_location.offset==before.find("using") && event.new_location.offset==after.find("using"));
    auto formatted=parse("@1; using A=import \"a.capnp\"; using B=import \"b.capnp\"; struct Box{item @0:A.Item;}");
    assert(formatted && compare(*a,*formatted).changes.empty());
    auto reordered=parse("@1; using B=import \"b.capnp\"; using A=import \"a.capnp\"; struct Box{item @0:A.Item;}");
    assert(reordered && compare(*a,*reordered).changes.size()==1);
    auto alias_changed=parse("@1; using A=import \"a.capnp\"; using Other=import \"b.capnp\"; struct Box{item @0:A.Item;}");
    assert(alias_changed && compare(*a,*alias_changed).changes.size()==1);
    auto empty=parse("@1;"), imported=parse("@1; using A=import \"a.capnp\";");
    assert(empty && imported);
    auto added=compare(*empty,*imported), removed=compare(*imported,*empty);
    assert(added.changes.size()==1 && !added.changes.front().has_old_location && added.changes.front().has_new_location);
    assert(removed.changes.size()==1 && removed.changes.front().has_old_location && !removed.changes.front().has_new_location);
    std::cout << "PASS Capnp evolution unresolved import source metadata\n";
}

void field_ordinal_changes() {
    constexpr std::string_view before="@1; struct Box { value @0 :UInt16; keep @1 :Text; }";
    constexpr std::string_view after="@1; struct Box { keep @1 :Text; value @2 :UInt32; }";
    auto a=parse(before), b=parse(after);
    assert(a && b);
    const auto report=compare(*a,*b);
    assert(report.compatibility==Compatibility::incompatible && report.changes.size()==2);
    const auto& ordinal=report.changes[0];
    assert(ordinal.kind==EvolutionKind::field_ordinal_changed && ordinal.declaration=="Box" && ordinal.subject=="value");
    assert(ordinal.message=="Field ordinal changed from 0 to 2" && ordinal.compatibility==Compatibility::incompatible);
    assert(ordinal.has_old_location && ordinal.has_new_location &&
           ordinal.old_location.offset==before.find("value") && ordinal.new_location.offset==after.find("value"));
    assert(report.changes[1].kind==EvolutionKind::field_type_changed);
    const auto reverse=compare(*b,*a);
    assert(reverse.changes.size()==2 && reverse.changes[0].kind==EvolutionKind::field_ordinal_changed);
    auto unrelated=parse("@1; struct Box { keep @1 :Text; different @2 :UInt16; }");
    assert(unrelated);
    auto unpaired=compare(*a,*unrelated);
    assert(unpaired.changes.size()==2 && unpaired.changes[0].kind==EvolutionKind::field_removed &&
           unpaired.changes[1].kind==EvolutionKind::field_added);
    auto occupied=parse("@1; struct Box { other @0 :UInt16; keep @1 :Text; value @2 :UInt16; }");
    assert(occupied);
    auto conflict=compare(*a,*occupied);
    assert(conflict.changes.size()==2 && conflict.changes[0].kind==EvolutionKind::field_renamed &&
           conflict.changes[1].kind==EvolutionKind::field_added);
    auto reordered=parse("@1; struct Box { keep @1 :Text; value @0 :UInt16; }");
    assert(reordered && compare(*a,*reordered).changes.empty());
    std::cout << "PASS Capnp evolution unambiguous field ordinal move reporting\n";
}

void enumerator_ordinal_changes() {
    constexpr std::string_view before="@1; enum Mode { ready @0 $flag; keep @1; }";
    constexpr std::string_view after="@1; enum Mode { keep @1; ready @2 $changed; }";
    auto a=parse(before), b=parse(after);
    assert(a && b);
    const auto report=compare(*a,*b);
    assert(report.compatibility==Compatibility::incompatible && report.changes.size()==2);
    const auto& ordinal=report.changes[0];
    assert(ordinal.kind==EvolutionKind::enumerator_ordinal_changed && ordinal.declaration=="Mode" && ordinal.subject=="ready");
    assert(ordinal.message=="Enumerator ordinal changed from 0 to 2" && ordinal.compatibility==Compatibility::incompatible);
    assert(ordinal.has_old_location && ordinal.has_new_location &&
           ordinal.old_location.offset==before.find("ready") && ordinal.new_location.offset==after.find("ready"));
    assert(report.changes[1].kind==EvolutionKind::annotation_applications_changed);
    const auto reverse=compare(*b,*a);
    assert(reverse.changes.size()==2 && reverse.changes[0].kind==EvolutionKind::enumerator_ordinal_changed);
    auto unrelated=parse("@1; enum Mode { keep @1; different @2; }");
    assert(unrelated);
    auto unpaired=compare(*a,*unrelated);
    assert(unpaired.changes.size()==2 && unpaired.changes[0].kind==EvolutionKind::enumerator_removed &&
           unpaired.changes[1].kind==EvolutionKind::enumerator_added);
    auto occupied=parse("@1; enum Mode { other @0 $flag; keep @1; ready @2; }");
    assert(occupied);
    auto conflict=compare(*a,*occupied);
    assert(conflict.changes.size()==2 && conflict.changes[0].kind==EvolutionKind::enumerator_renamed &&
           conflict.changes[1].kind==EvolutionKind::enumerator_added);
    auto reordered=parse("@1; enum Mode { keep @1; ready @0 $flag; }");
    assert(reordered && compare(*a,*reordered).changes.empty());
    std::cout << "PASS Capnp evolution unambiguous enumerator ordinal move reporting\n";
}

int main() {
    capnp_evolution_source_cases();
    declaration_identity_changes();
    interface_method_changes();
    generic_declaration_changes();
    interface_base_changes();
    annotation_declaration_changes();
    annotation_application_changes();
    file_identity_changes();
    import_metadata_changes();
    field_ordinal_changes();
    enumerator_ordinal_changes();
}
