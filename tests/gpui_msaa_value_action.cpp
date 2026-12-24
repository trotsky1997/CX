#include "../support/cx/gpui/accessibility_win_value.hpp"

#ifdef _WIN32

#include <oleacc.h>
#include <objbase.h>
#include <cassert>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

using namespace cx::gpui;

namespace {

class ScopedBstr {
public:
    ScopedBstr(const wchar_t* text, UINT length) : value_(SysAllocStringLen(text, length)) {
        assert(value_);
    }
    ~ScopedBstr() { SysFreeString(value_); }
    ScopedBstr(const ScopedBstr&) = delete;
    ScopedBstr& operator=(const ScopedBstr&) = delete;
    [[nodiscard]] BSTR get() const noexcept { return value_; }
private:
    BSTR value_;
};

} // namespace

void gpui_msaa_value_action_source_checks() {
    std::vector<AccessibilityNode> nodes(5);
    nodes[0].id = 1;
    nodes[0].role = AccessibilityRole::Window;
    for (std::uint64_t i = 1; i < nodes.size(); ++i) {
        nodes[i].id = i + 1;
        nodes[i].parent = 1;
        nodes[i].role = AccessibilityRole::TextInput;
        nodes[i].text_selection = AccessibilityTextSelection{};
    }
    nodes[2].enabled = false;
    nodes[3].text_selection->read_only = true;
    nodes[4].role = AccessibilityRole::Label;

    AccessibilityTree tree;
    const bool replaced = tree.replace(nodes);
    assert(replaced);
    if (!replaced) return;

    int calls = 0;
    bool accept = true;
    std::string received;
    AccessibilitySnapshot snapshot(tree, [&](const AccessibilityNode& node, const AccessibilityAction& action) {
        ++calls;
        const auto* change = std::get_if<AccessibilityValueChange>(&action);
        if (!change || node.id != 2 || change->node_id != node.id) return false;
        received = change->value;
        return accept;
    });

    // Explicit UTF-16 length includes the newline and the surrogate pair.
    constexpr wchar_t text[] = L"Caf\u00e9\n\u4e16\u754c\U0001f600";
    ScopedBstr multiline(text, static_cast<UINT>(sizeof(text) / sizeof(text[0]) - 1));
    const auto result = dispatch_msaa_value(snapshot, 2, multiline.get());
    assert(result == S_OK && calls == 1);
    assert(received == "Caf\xc3\xa9\n\xe4\xb8\x96\xe7\x95\x8c\xf0\x9f\x98\x80");

    const auto disabled = dispatch_msaa_value(snapshot, 3, multiline.get());
    const auto read_only = dispatch_msaa_value(snapshot, 4, multiline.get());
    const auto unsupported = dispatch_msaa_value(snapshot, 5, multiline.get());
    const auto missing = dispatch_msaa_value(snapshot, 99, multiline.get());
    const auto null_value = dispatch_msaa_value(snapshot, 2, nullptr);
    assert(disabled == E_ACCESSDENIED && read_only == E_ACCESSDENIED);
    assert(unsupported == E_ACCESSDENIED && missing == E_INVALIDARG);
    assert(null_value == E_INVALIDARG && calls == 1);

    const wchar_t embedded_nul[] = {L'a', 0, L'b'};
    const wchar_t high_surrogate[] = {static_cast<wchar_t>(0xD800)};
    const wchar_t low_surrogate[] = {static_cast<wchar_t>(0xDC00)};
    const wchar_t bad_pair[] = {static_cast<wchar_t>(0xD800), L'x'};
    ScopedBstr nul(embedded_nul, 3);
    ScopedBstr high(high_surrogate, 1);
    ScopedBstr low(low_surrogate, 1);
    ScopedBstr bad(bad_pair, 2);
    const auto nul_result = dispatch_msaa_value(snapshot, 2, nul.get());
    const auto high_result = dispatch_msaa_value(snapshot, 2, high.get());
    const auto low_result = dispatch_msaa_value(snapshot, 2, low.get());
    const auto bad_result = dispatch_msaa_value(snapshot, 2, bad.get());
    assert(nul_result == E_INVALIDARG && high_result == E_INVALIDARG);
    assert(low_result == E_INVALIDARG && bad_result == E_INVALIDARG && calls == 1);

    ScopedBstr empty(L"", 0);
    const auto cleared = dispatch_msaa_value(snapshot, 2, empty.get());
    assert(cleared == S_OK && received.empty() && calls == 2);

    accept = false;
    const auto rejected = dispatch_msaa_value(snapshot, 2, multiline.get());
    assert(rejected == E_FAIL && calls == 3);
    snapshot.disconnect();
    const auto disconnected = dispatch_msaa_value(snapshot, 2, multiline.get());
    assert(disconnected == E_FAIL && calls == 3);
}

// A hidden window created exclusively by this test owns the COM bridge.
LRESULT CALLBACK fixture_window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_GETOBJECT) {
        auto* adapter = reinterpret_cast<WinAccessibility*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        std::intptr_t result{};
        if (adapter && adapter->get_object(reinterpret_cast<std::uintptr_t>(hwnd),
                static_cast<std::uintptr_t>(wparam), static_cast<std::intptr_t>(lparam), result))
            return static_cast<LRESULT>(result);
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}
void gpui_msaa_own_window_value_action() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    assert(SUCCEEDED(com));
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    const wchar_t window_class[] = L"CXGPUI-MsaaValueFixture";
    WNDCLASSW definition{};
    definition.hInstance = instance;
    definition.lpfnWndProc = fixture_window_proc;
    definition.lpszClassName = window_class;
    assert(RegisterClassW(&definition));
    const HWND window = CreateWindowExW(0, window_class, L"CX GPUI test", WS_OVERLAPPED,
        0, 0, 160, 90, nullptr, nullptr, instance, nullptr);
    assert(window);
    WinAccessibility adapter;
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&adapter));
    std::vector<AccessibilityNode> nodes(2);
    nodes[0].id = 1;
    nodes[0].role = AccessibilityRole::Window;
    nodes[1].id = 2;
    nodes[1].parent = 1;
    nodes[1].role = AccessibilityRole::TextInput;
    nodes[1].text_selection = AccessibilityTextSelection{};
    AccessibilityTree tree;
    assert(tree.replace(nodes));
    std::string received;
    assert(adapter.connect(reinterpret_cast<std::uintptr_t>(window), tree,
        [&](const AccessibilityNode& node, const AccessibilityAction& action) {
            if (node.id != 2) return false;
            const auto* change = std::get_if<AccessibilityValueChange>(&action);
            if (!change) return false;
            received = change->value;
            return true;
        }));
    IAccessible* accessible{};
    const HRESULT acquired = AccessibleObjectFromWindow(window, OBJID_CLIENT, IID_IAccessible,
        reinterpret_cast<void**>(&accessible));
    assert(SUCCEEDED(acquired) && accessible);
    VARIANT child{};
    VariantInit(&child);
    child.vt = VT_I4;
    child.lVal = 1;
    ScopedBstr value(L"new value", 9);
    assert(accessible->put_accValue(child, value.get()) == S_OK);
    assert(received == "new value");
    accessible->Release();
    adapter.disconnect();
    SetWindowLongPtrW(window, GWLP_USERDATA, 0);
    DestroyWindow(window);
    UnregisterClassW(window_class, instance);
    CoUninitialize();
}

#endif // _WIN32

int main() {
#ifdef _WIN32
    gpui_msaa_value_action_source_checks();
    gpui_msaa_own_window_value_action();
#endif
}
