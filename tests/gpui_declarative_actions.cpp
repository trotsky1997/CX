#include "../support/cx/gpui/element_tree.hpp"
#include <cstdlib>
#include <string>
#include <vector>
using namespace cx::gpui;
namespace {
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
struct Save { static constexpr std::string_view action_name="editor.save"; int revision{1}; };
}
int main() {
    {
        std::vector<std::string> order; bool bubble=false, intercept=false;
        Element root=div().capture_action<Save>([&](const Save&,EventContext& context) {
                require(context.phase()==DispatchPhase::capture); order.push_back("root-capture");
                if (intercept) context.stop_propagation();
            }).on_action<Save>([&](const Save&,EventContext&){order.push_back("root-bubble");});
        root.child(div().id("branch").capture_action<Save>([&](const Save&,EventContext&){order.push_back("branch-capture");})
            .on_action<Save>([&](const Save&,EventContext&){order.push_back("branch-bubble");})
            .child(div().id("editor").h(30).focusable().on_action<Save>([&](const Save& action,EventContext& context) {
                require(action.revision==7); order.push_back("editor"); if (bubble) context.propagate();
            })));
        root.child(div().id("unrelated").h(30).focusable().on_action<Save>([&](const Save&,EventContext&){order.push_back("unrelated");}));
        ElementTree tree(std::move(root)); tree.arrange({0,0,200,100}); require(tree.focus("editor"));
        require(tree.dispatch_action(Action::of(Save{7})).handled);
        require((order==std::vector<std::string>{"root-capture","branch-capture","editor"}));
        order.clear(); bubble=true; require(tree.dispatch_action(Action::of(Save{7})).handled);
        require((order==std::vector<std::string>{"root-capture","branch-capture","editor","branch-bubble"}));
        order.clear(); intercept=true; require(tree.dispatch_action(Action::of(Save{7})).handled);
        require((order==std::vector<std::string>{"root-capture"}));
        order.clear(); require(!tree.dispatch_action(Action("editor.save")).handled); // Typed payload mismatch.
        require(order.empty());
    }
    {
        std::vector<std::string> calls;
        ElementTree tree(div().key_context("Outer")
            .on_action("outer",[&](const Action&,EventContext&){calls.push_back("outer");})
            .on_action("inner",[&](const Action&,EventContext&){calls.push_back("inner");})
            .on_action("last",[&](const Action&,EventContext&){calls.push_back("last");})
            .child(div().id("field").h(30).focusable().key_context("Inner"))
            .child(div().id("other").h(30).focusable().key_context("Other")));
        tree.arrange({0,0,200,100}); require(tree.focus("field"));
        tree.bind_keys({{"space",Action("outer"),"Outer"},{"space",Action("inner"),"Inner"},
                        {"space",Action("last"),"Inner",false}});
        require(tree.dispatch(KeyEvent{Key::space,true,0,false}).handled);
        require((calls==std::vector<std::string>{"last"}));
        calls.clear(); require(tree.dispatch(KeyEvent{Key::space,true,0,true}).handled);
        require((calls==std::vector<std::string>{"inner"}));
        calls.clear(); require(tree.focus("other")); require(tree.dispatch(KeyEvent{Key::space,true}).handled);
        require((calls==std::vector<std::string>{"outer"}));
        tree.bind_keys({{"space",Action("inner"),"Outer"},{"space",Action("unhandled"),"Outer"}});
        calls.clear(); require(tree.dispatch(KeyEvent{Key::space,true}).handled);
        require((calls==std::vector<std::string>{"inner"}));
    }
    {
        int global=0, action=0;
        ElementTree tree(div().on_action("local",[&](const Action&,EventContext&){++action;})
            .child(div().id("blocked").h(30).focusable().capture_input([](const InputEvent&,EventContext& context){context.prevent_default();})));
        tree.arrange({0,0,100,50}); require(tree.focus("blocked"));
        tree.bind_keys({{"enter",Action("local")}});
        tree.on_global_action("global",[&](const Action&,EventContext&){++global;});
        const auto blocked=tree.dispatch(KeyEvent{Key::enter,true});
        require(blocked.default_prevented && !blocked.handled && action==0);
        require(tree.dispatch_action(Action("global")).handled && global==1);
        require(!tree.dispatch_action(Action("missing")).handled);
    }
    {
        int clicks=0;
        ElementTree tree(div().child(div().id("button").size(80,30).on_click([&](const ClickEvent&,EventContext&){++clicks;})));
        tree.arrange({0,0,100,100});
        (void)tree.dispatch(PointerEvent{PointerEvent::Kind::down,{5,5},MouseButton::left});
        (void)tree.dispatch(PointerEvent{PointerEvent::Kind::up,{90,90},MouseButton::left}); require(clicks==0);
        (void)tree.dispatch(PointerEvent{PointerEvent::Kind::down,{5,5},MouseButton::left});
        require(tree.dispatch(PointerEvent{PointerEvent::Kind::up,{5,5},MouseButton::left}).handled && clicks==1);
        require(tree.focus("button")); require(tree.dispatch(KeyEvent{Key::enter,true}).handled && clicks==2);
    }
    {
        const auto stroke=KeyStroke::parse("ctrl-shift-enter");
        require(stroke.matches(KeyEvent{Key::enter,true,Modifier::control|Modifier::shift}));
        require(!stroke.matches(KeyEvent{Key::enter,false,Modifier::control|Modifier::shift}));
        bool unsupported=false, sequence=false;
        try { (void)KeyStroke::parse("ctrl-k"); } catch (const std::invalid_argument&) { unsupported=true; }
        try { (void)KeyStroke::parse("ctrl-c ctrl-v"); } catch (const std::invalid_argument&) { sequence=true; }
        require(unsupported && sequence);
    }
}
