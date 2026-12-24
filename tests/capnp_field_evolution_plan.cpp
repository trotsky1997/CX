#if defined(NDEBUG)
#undef NDEBUG
#endif
// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_field_evolution_plan.hpp"
#include "../support/cx/model/capnp_schema_layout.hpp"
#include "../support/cx/model/capnp_schema.hpp"

#include <algorithm>
#include <cassert>
#include <string_view>

using namespace cx::model::capnp::schema;

static LayoutDocument layout(std::string_view text) {
    auto parsed=parse(text);
    assert(parsed);
    auto laid=layout_document(*parsed);
    assert(laid);
    return *laid;
}

int main() {
    constexpr std::string_view old_source=R"( @0xdeadbeefdeadbeef;
struct Root {
  oldValue @0 :UInt32;
  child @1 :Child;
  struct Child { label @0 :Text; }
}
)";
    constexpr std::string_view new_source=R"( @0xdeadbeefdeadbeef;
struct Root {
  renamedValue @0 :UInt32;
  child @1 :Child;
  added @2 :Text = "ready";
  struct Child { label @0 :Text; }
}
)";
    auto old_doc=parse(old_source),new_doc=parse(new_source);
    assert(old_doc && new_doc);
    auto old_layout=layout_document(*old_doc),new_layout=layout_document(*new_doc);
    assert(old_layout && new_layout);
    auto plan=plan_field_evolution(*old_layout,*new_layout,*old_doc,*new_doc);
    assert(plan.wire_preservation_known);
    assert(plan.structures.size()==2);
    const auto root=std::find_if(plan.structures.begin(),plan.structures.end(),[](const auto& s){return s.declaration=="Root";});
    assert(root!=plan.structures.end());
    assert(root->fields.size()==3);
    assert(root->fields[0].ordinal==0);
    assert(root->fields[0].status==FieldPlanStatus::safe_same_slot);
    assert(root->fields[0].old_name=="oldValue" && root->fields[0].new_name=="renamedValue");
    assert(root->fields[1].old_type.kind==WireType::structure);
    assert(root->fields[1].status==FieldPlanStatus::safe_same_slot);
    assert(root->fields[2].status==FieldPlanStatus::added_with_default);
    assert(root->fields[2].new_default.explicit_value);
    assert(root->fields[2].new_default.text=="ready");
    const auto child=std::find_if(plan.structures.begin(),plan.structures.end(),[](const auto& s){return s.declaration=="Root.Child";});
    assert(child!=plan.structures.end() && child->fields.size()==1);
    assert(child->fields[0].old_name=="label" && child->fields[0].status==FieldPlanStatus::safe_same_slot);
    auto before=parse("@0xdeadbeefdeadbeef; struct Root { value @0 :UInt32 = 7; }");
    auto after=parse("@0xdeadbeefdeadbeef; struct Root { value @0 :UInt32 = 9; }");
    assert(before&&after);
    auto before_layout=layout_document(*before),after_layout=layout_document(*after);
    assert(before_layout&&after_layout);
    auto defaults=plan_field_evolution(*before_layout,*after_layout,*before,*after);
    assert(!defaults.wire_preservation_known);
    const auto& changed=defaults.structures[0].fields[0];
    assert(changed.status==FieldPlanStatus::default_changed&&changed.requires_reencode);
    assert(changed.old_default.bits==7&&changed.new_default.bits==9);
    auto incompatible=parse("@0xdeadbeefdeadbeef; struct Root { value @0 :Text; }");
    assert(incompatible);
    auto incompatible_layout=layout_document(*incompatible);
    assert(incompatible_layout);
    auto types=plan_field_evolution(*before_layout,*incompatible_layout,*before,*incompatible);
    assert(!types.wire_preservation_known&&types.structures[0].fields[0].status==FieldPlanStatus::incompatible_type);

}
