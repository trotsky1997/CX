// SPDX-License-Identifier: Apache-2.0
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <oleacc.h>
#include <oleauto.h>
#include <cx/gpui/accessibility_win.hpp>

#include <array>
#include <cassert>
#include <string>
using namespace cx::gpui;

namespace {
LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* bridge=reinterpret_cast<WinAccessibility*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(message==WM_GETOBJECT && bridge) {
        std::intptr_t result{};
        if(bridge->get_object(reinterpret_cast<std::uintptr_t>(hwnd),wparam,lparam,result)) return result;
    }
    return DefWindowProcW(hwnd,message,wparam,lparam);
}
AccessibilityNode make_node(std::uint64_t id,std::uint64_t parent,AccessibilityRole role,
                            std::string name,bool selected=false) {
    AccessibilityNode node{};
    node.id=id; node.parent=parent; node.role=role; node.label=std::move(name); node.selected=selected;
    return node;
}
std::wstring name_of(IDispatch* dispatch) {
    IAccessible* item=nullptr;
    assert(SUCCEEDED(dispatch->QueryInterface(IID_IAccessible,reinterpret_cast<void**>(&item))));
    VARIANT self; VariantInit(&self); self.vt=VT_I4; self.lVal=CHILDID_SELF;
    BSTR name{};
    assert(SUCCEEDED(item->get_accName(self,&name)));
    std::wstring result(name,SysStringLen(name));
    SysFreeString(name);
    item->Release();
    return result;
}
}
int main() {
    const auto initialized=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    assert(SUCCEEDED(initialized));
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.lpfnWndProc=window_proc; cls.hInstance=instance; cls.lpszClassName=L"CXGPUISelectionTest";
    assert(RegisterClassW(&cls) || GetLastError()==ERROR_CLASS_ALREADY_EXISTS);
    HWND hwnd=CreateWindowExW(0,cls.lpszClassName,L"",WS_OVERLAPPED,0,0,100,100,nullptr,nullptr,instance,nullptr);
    assert(hwnd);
    WinAccessibility bridge;
    SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(&bridge));
    std::array<AccessibilityNode,5> nodes{
        make_node(1,0,AccessibilityRole::Window,"Root"),
        make_node(2,1,AccessibilityRole::ListBox,"Choices"),
        make_node(3,2,AccessibilityRole::Option,"First",true),
        make_node(4,2,AccessibilityRole::Option,"Second",true),
        make_node(5,2,AccessibilityRole::Option,"Third",false)
    };
    AccessibilityTree tree;
    assert(tree.replace(nodes));
    std::optional<std::uint64_t> anchor{3};
    AccessibilityActionCallback callback;
    callback = [&](const AccessibilityNode& node, const AccessibilityAction& action) {
        if (const auto* change = std::get_if<AccessibilitySelectionChange>(&action)) {
            const std::array<std::uint64_t,3> ids{3,4,5};
            std::vector<std::uint64_t> current;
            for (const auto& item : nodes) if (item.selected) current.push_back(item.id);
            const auto next = apply_selection_change(ids,current,anchor,change->mode,change->node_id,true);
            if (!next) return false;
            anchor = next->anchor_id;
            for (auto& item : nodes) item.selected = std::find(next->selected_ids.begin(),next->selected_ids.end(),item.id) != next->selected_ids.end();
        } else if (std::holds_alternative<AccessibilityFocus>(action)) {
            for (auto& item : nodes) item.focused = item.id == node.id;
        } else return false;
        return tree.replace(nodes) && bridge.connect(reinterpret_cast<std::uintptr_t>(hwnd),tree,callback);
    };
    assert(bridge.connect(reinterpret_cast<std::uintptr_t>(hwnd),tree,callback));
    IAccessible* root=nullptr;
    assert(SUCCEEDED(AccessibleObjectFromWindow(hwnd,OBJID_CLIENT,IID_IAccessible,reinterpret_cast<void**>(&root))));
    VARIANT first; VariantInit(&first); first.vt=VT_I4; first.lVal=1;
    IDispatch* child=nullptr;
    assert(SUCCEEDED(root->get_accChild(first,&child)));
    IAccessible* list=nullptr;
    assert(SUCCEEDED(child->QueryInterface(IID_IAccessible,reinterpret_cast<void**>(&list))));
    child->Release();
    VARIANT third; VariantInit(&third); third.vt=VT_I4; third.lVal=3;
    assert(list->accSelect(SELFLAG_ADDSELECTION,third)==S_OK && nodes[4].selected);
    assert(list->accSelect(SELFLAG_REMOVESELECTION,third)==S_OK && !nodes[4].selected);
    assert(list->accSelect(SELFLAG_TAKESELECTION|SELFLAG_TAKEFOCUS,third)==S_OK);
    assert(nodes[4].selected && nodes[4].focused && !nodes[2].selected && !nodes[3].selected);
    assert(list->accSelect(SELFLAG_ADDSELECTION,first)==S_OK && nodes[2].selected);
    VARIANT second_item; VariantInit(&second_item); second_item.vt=VT_I4; second_item.lVal=2;
    assert(list->accSelect(SELFLAG_EXTENDSELECTION,second_item)==S_OK);
    assert(nodes[2].selected && nodes[3].selected && !nodes[4].selected);
    assert(list->accSelect(SELFLAG_ADDSELECTION|SELFLAG_REMOVESELECTION,third)==E_INVALIDARG);
    VARIANT selection; VariantInit(&selection);
    assert(list->get_accSelection(&selection)==S_OK && selection.vt==VT_UNKNOWN);
    IEnumVARIANT* values=nullptr;
    assert(SUCCEEDED(selection.punkVal->QueryInterface(IID_IEnumVARIANT,reinterpret_cast<void**>(&values))));
    VARIANT items[3]; ULONG fetched=0;
    assert(values->Next(3,items,&fetched)==S_FALSE && fetched==2);
    assert(items[0].vt==VT_DISPATCH && name_of(items[0].pdispVal)==L"First");
    assert(items[1].vt==VT_DISPATCH && name_of(items[1].pdispVal)==L"Second");
    for(ULONG i=0;i<fetched;++i) VariantClear(&items[i]);
    assert(values->Reset()==S_OK && values->Skip(1)==S_OK);
    IEnumVARIANT* clone=nullptr;
    assert(values->Clone(&clone)==S_OK);
    assert(clone->Next(1,items,&fetched)==S_OK && fetched==1 && name_of(items[0].pdispVal)==L"Second");
    VariantClear(&items[0]); clone->Release(); values->Release(); VariantClear(&selection);
    nodes[2].selected=false;
    assert(tree.replace(nodes) && bridge.connect(reinterpret_cast<std::uintptr_t>(hwnd),tree,{}));
    assert(list->get_accSelection(&selection)==S_OK && selection.vt==VT_DISPATCH);
    assert(name_of(selection.pdispVal)==L"Second");
    VariantClear(&selection);
    nodes[3].selected=false;
    assert(tree.replace(nodes) && bridge.connect(reinterpret_cast<std::uintptr_t>(hwnd),tree,{}));
    assert(list->get_accSelection(&selection)==S_FALSE && selection.vt==VT_EMPTY);
    list->Release(); root->Release();
    bridge.disconnect();
    SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
    DestroyWindow(hwnd);
    UnregisterClassW(cls.lpszClassName,instance);
    CoUninitialize();
    return 0;
}
#else
int main() { return 0; }
#endif
