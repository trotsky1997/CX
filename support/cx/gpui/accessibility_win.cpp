#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <oleacc.h>
#include <oleauto.h>

#include "accessibility_win.hpp"
#include "accessibility_win_value.hpp"

#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "oleacc.lib")
#pragma comment(lib, "oleaut32.lib")
#endif

namespace cx::gpui {
namespace {

struct Connection {
    HWND hwnd{};
    DWORD thread{};
    double scale{1};
    std::shared_ptr<AccessibilitySnapshot> snapshot;

    bool live() const noexcept {
        return GetCurrentThreadId() == thread && hwnd && snapshot && snapshot->tree() &&
               GetWindowThreadProcessId(hwnd, nullptr) == thread;
    }
};

HRESULT text_bstr(const std::string& text, BSTR* out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (text.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return E_INVALIDARG;
    if (text.empty()) {
        *out = SysAllocStringLen(nullptr, 0);
        return *out ? S_OK : E_OUTOFMEMORY;
    }
    const int size = static_cast<int>(text.size());
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
    if (!count) return E_INVALIDARG;
    BSTR value = SysAllocStringLen(nullptr, static_cast<UINT>(count));
    if (!value) return E_OUTOFMEMORY;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, value, count)) {
        SysFreeString(value);
        return E_INVALIDARG;
    }
    *out = value;
    return S_OK;
}

void integer(VARIANT* out, LONG value) noexcept {
    VariantInit(out);
    out->vt = VT_I4;
    out->lVal = value;
}

bool coordinate(double value, LONG& out) noexcept {
    if (!std::isfinite(value)) return false;
    const double rounded = std::round(value);
    if (rounded < (std::numeric_limits<LONG>::min)() ||
        rounded > (std::numeric_limits<LONG>::max)()) return false;
    out = static_cast<LONG>(rounded);
    return true;
}

// Each entry owns one reference. Clones share the immutable list and keep
// independent cursors. Returned VARIANTs own their own references.
struct SelectionItems {
    std::vector<IDispatch*> items;
    ~SelectionItems() {
        for (auto* item : items) item->Release();
    }
};

class SelectionEnumerator final : public IEnumVARIANT {
public:
    explicit SelectionEnumerator(std::shared_ptr<const SelectionItems> items,
                                 std::size_t position = 0) noexcept
        : items_(std::move(items)), position_(position) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == IID_IEnumVARIANT) {
            *out = static_cast<IEnumVARIANT*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --refs_;
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE Next(ULONG count, VARIANT* out, ULONG* fetched) override {
        if (fetched) *fetched = 0;
        if (!out || (!fetched && count != 1)) return E_POINTER;
        ULONG copied = 0;
        while (copied < count && position_ < items_->items.size()) {
            auto* item = items_->items[position_++];
            VariantInit(&out[copied]);
            item->AddRef();
            out[copied].vt = VT_DISPATCH;
            out[copied].pdispVal = item;
            ++copied;
        }
        if (fetched) *fetched = copied;
        return copied == count ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG count) override {
        const auto remaining = items_->items.size() - position_;
        if (static_cast<std::size_t>(count) > remaining) {
            position_ = items_->items.size();
            return S_FALSE;
        }
        position_ += count;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Reset() override {
        position_ = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IEnumVARIANT** out) override {
        if (!out) return E_POINTER;
        *out = new (std::nothrow) SelectionEnumerator(items_, position_);
        return *out ? S_OK : E_OUTOFMEMORY;
    }
private:
    std::atomic<ULONG> refs_{1};
    std::shared_ptr<const SelectionItems> items_;
    std::size_t position_{};
};

class Accessible final : public IAccessible {
public:
    Accessible(std::shared_ptr<Connection> connection, std::uint64_t id)
        : connection_(std::move(connection)), id_(id) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == IID_IDispatch || iid == IID_IAccessible) {
            *out = static_cast<IAccessible*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = --refs_;
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* count) override {
        if (!count) return E_POINTER;
        *count = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*,
                                     EXCEPINFO*, UINT*) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        const auto* node = self();
        if (!node) return CO_E_OBJNOTCONNECTED;
        // The window's system parent is outside this adapter.
        if (!node->parent) return S_FALSE;
        return make_dispatch(node->parent, out);
    }
    HRESULT STDMETHODCALLTYPE get_accChildCount(long* out) override {
        if (!out) return E_POINTER;
        *out = 0;
        if (!self()) return CO_E_OBJNOTCONNECTED;
        return guarded([&] {
            const auto children = tree()->children(id_);
            if (children.size() > static_cast<std::size_t>((std::numeric_limits<LONG>::max)())) return E_FAIL;
            *out = static_cast<LONG>(children.size());
            return S_OK;
        });
    }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT child, IDispatch** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        return guarded([&] {
            const AccessibilityNode* node{};
            const HRESULT hr = resolve(child, node);
            if (FAILED(hr)) return hr;
            if (node->id == id_) return S_FALSE;
            return make_dispatch(node->id, out);
        });
    }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT child, BSTR* out) override {
        return get_text(child, out, false);
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT child, BSTR* out) override {
        return get_text(child, out, true);
    }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT child, VARIANT* out) override {
        return get_number(child, out, false);
    }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT child, VARIANT* out) override {
        return get_number(child, out, true);
    }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT, BSTR* out) override { return no_text(out); }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT, BSTR* out) override { return no_text(out); }
    HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR* file, VARIANT, long* topic) override {
        if (!file || !topic) return E_POINTER;
        *file = nullptr;
        *topic = -1;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT, BSTR* out) override { return no_text(out); }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT child, BSTR* out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        return guarded([&] {
            const AccessibilityNode* node{};
            const HRESULT hr = resolve(child, node);
            if (FAILED(hr)) return hr;
            if (node->role == AccessibilityRole::Button) return text_bstr("Press", out);
            if (node->role == AccessibilityRole::Checkbox) return text_bstr("Toggle", out);
            if (node->role == AccessibilityRole::RadioButton) return text_bstr("Select", out);
            if (node->role == AccessibilityRole::MenuItem) return text_bstr("Activate", out);
            if (node->role == AccessibilityRole::Tab) return text_bstr("Select", out);
            if (node->role == AccessibilityRole::Row) return text_bstr("Select", out);
            if (node->role == AccessibilityRole::ColumnHeader) return text_bstr("Sort", out);
            if (node->role == AccessibilityRole::Splitter) return text_bstr("Toggle first pane", out);
            if (node->role == AccessibilityRole::ComboBox) return text_bstr(node->expanded ? "Close" : "Open", out);
            if (node->role == AccessibilityRole::Option) return text_bstr("Select", out);
            return S_FALSE;
        });
    }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* out) override {
        if (!out) return E_POINTER;
        VariantInit(out);
        return guarded([&] {
            if (!self()) return CO_E_OBJNOTCONNECTED;
            const auto* focused = tree()->focused();
            return focused ? node_variant(focused->id, out) : S_FALSE;
        });
    }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* out) override {
        if (!out) return E_POINTER;
        VariantInit(out);
        return guarded([&]() -> HRESULT {
            if (!self()) return CO_E_OBJNOTCONNECTED;
            const auto selected = tree()->selected_children(id_);
            if (selected.empty()) return S_FALSE;
            if (selected.size() == 1) return node_variant(selected.front()->id, out);

            auto items = std::make_shared<SelectionItems>();
            items->items.reserve(selected.size());
            for (const auto* node : selected) {
                IDispatch* object{};
                const HRESULT hr = make_dispatch(node->id, &object);
                if (FAILED(hr)) return hr;
                items->items.push_back(object);
            }
            auto* enumerator = new (std::nothrow) SelectionEnumerator(std::move(items));
            if (!enumerator) return E_OUTOFMEMORY;
            out->vt = VT_UNKNOWN;
            out->punkVal = static_cast<IEnumVARIANT*>(enumerator);
            return S_OK;
        });
    }
    HRESULT STDMETHODCALLTYPE accSelect(long flags, VARIANT child) override {
        if (!flags) return E_INVALIDARG;
        std::optional<SelectionChangeMode> selection;
        switch (flags & ~SELFLAG_TAKEFOCUS) {
        case 0: break;
        case SELFLAG_TAKESELECTION: selection = SelectionChangeMode::Replace; break;
        case SELFLAG_ADDSELECTION: selection = SelectionChangeMode::Add; break;
        case SELFLAG_REMOVESELECTION: selection = SelectionChangeMode::Remove; break;
        case SELFLAG_EXTENDSELECTION: selection = SelectionChangeMode::Extend; break;
        default: return E_INVALIDARG;
        }
        return guarded([&]() -> HRESULT {
            const AccessibilityNode* node{};
            const HRESULT hr = resolve(child, node);
            if (FAILED(hr)) return hr;
            const auto id = node->id;
            auto snapshot = connection_->snapshot;
            if (selection && !snapshot->dispatch(AccessibilitySelectionChange{id, *selection})) return E_FAIL;
            if ((flags & SELFLAG_TAKEFOCUS) && !snapshot->dispatch(AccessibilityFocus{id})) return E_FAIL;
            return S_OK;
        });
    }
    HRESULT STDMETHODCALLTYPE accLocation(long* x, long* y, long* width, long* height,
                                          VARIANT child) override {
        if (!x || !y || !width || !height) return E_POINTER;
        *x = *y = *width = *height = 0;
        return guarded([&] {
            const AccessibilityNode* node{};
            const HRESULT hr = resolve(child, node);
            if (FAILED(hr)) return hr;
            POINT origin{};
            if (!ClientToScreen(connection_->hwnd, &origin)) return E_FAIL;
            const auto& b = node->bounds;
            const double s = connection_->scale;
            LONG left{}, top{}, right{}, bottom{};
            if (!coordinate(origin.x + b.x * s, left) || !coordinate(origin.y + b.y * s, top) ||
                !coordinate(origin.x + (b.x + b.width) * s, right) ||
                !coordinate(origin.y + (b.y + b.height) * s, bottom)) return E_INVALIDARG;
            const double w = static_cast<double>(right) - left;
            const double h = static_cast<double>(bottom) - top;
            if (w < 0 || h < 0 || w > (std::numeric_limits<LONG>::max)() ||
                h > (std::numeric_limits<LONG>::max)()) return E_INVALIDARG;
            *x = left;
            *y = top;
            *width = static_cast<LONG>(w);
            *height = static_cast<LONG>(h);
            return S_OK;
        });
    }
    HRESULT STDMETHODCALLTYPE accNavigate(long direction, VARIANT start, VARIANT* out) override {
        if (!out) return E_POINTER;
        VariantInit(out);
        return guarded([&] {
            const AccessibilityNode* node{};
            const HRESULT hr = resolve(start, node);
            if (FAILED(hr)) return hr;
            if (direction == NAVDIR_FIRSTCHILD || direction == NAVDIR_LASTCHILD) {
                const auto children = tree()->children(node->id);
                if (children.empty()) return S_FALSE;
                return node_variant((direction == NAVDIR_FIRSTCHILD ? children.front() : children.back())->id, out);
            }
            if (direction != NAVDIR_NEXT && direction != NAVDIR_PREVIOUS) return E_NOTIMPL;
            if (!node->parent) return S_FALSE;
            const auto siblings = tree()->children(node->parent);
            for (std::size_t i = 0; i < siblings.size(); ++i) {
                if (siblings[i]->id != node->id) continue;
                if (direction == NAVDIR_NEXT && i + 1 < siblings.size()) return node_variant(siblings[i + 1]->id, out);
                if (direction == NAVDIR_PREVIOUS && i) return node_variant(siblings[i - 1]->id, out);
                return S_FALSE;
            }
            return S_FALSE;
        });
    }
    HRESULT STDMETHODCALLTYPE accHitTest(long x, long y, VARIANT* out) override {
        if (!out) return E_POINTER;
        VariantInit(out);
        return guarded([&] {
            const auto* node = self();
            if (!node) return CO_E_OBJNOTCONNECTED;
            POINT origin{};
            if (!ClientToScreen(connection_->hwnd, &origin)) return E_FAIL;
            const double lx = (static_cast<double>(x) - origin.x) / connection_->scale;
            const double ly = (static_cast<double>(y) - origin.y) / connection_->scale;
            const auto* hit = tree()->hit_test(lx, ly);
            // Restrict results to this object's subtree.
            const auto* ancestor = hit;
            while (ancestor && ancestor->id != id_) ancestor = tree()->find(ancestor->parent);
            return ancestor && hit ? node_variant(hit->id, out) : S_FALSE;
        });
    }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT child) override {
        return guarded([&] {
            const AccessibilityNode* node{};
            const HRESULT hr = resolve(child, node);
            if (FAILED(hr)) return hr;
            return connection_->snapshot->dispatch(AccessibilityActivate{node->id}) ? S_OK : E_FAIL;
        });
    }
    HRESULT STDMETHODCALLTYPE put_accName(VARIANT, BSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE put_accValue(VARIANT child, BSTR value) override {
        return guarded([&] {
            const AccessibilityNode* node{};
            const HRESULT hr = resolve(child, node);
            if (FAILED(hr)) return hr;
            return dispatch_msaa_value(*connection_->snapshot, node->id, value);
        });
    }

private:
    std::atomic<ULONG> refs_{1};
    std::shared_ptr<Connection> connection_;
    std::uint64_t id_;

    template<class F> static HRESULT guarded(F&& fn) noexcept {
        try { return fn(); }
        catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
        catch (...) { return E_FAIL; }
    }
    const AccessibilityTree* tree() const noexcept { return connection_->snapshot->tree(); }
    const AccessibilityNode* self() const noexcept {
        return connection_->live() ? tree()->find(id_) : nullptr;
    }
    HRESULT resolve(const VARIANT& child, const AccessibilityNode*& node) const {
        node = self();
        if (!node) return CO_E_OBJNOTCONNECTED;
        if (child.vt != VT_I4 || child.lVal < 0) return E_INVALIDARG;
        if (child.lVal == CHILDID_SELF) return S_OK;
        const auto children = tree()->children(id_);
        const auto index = static_cast<std::size_t>(child.lVal - 1);
        if (index >= children.size()) return E_INVALIDARG;
        node = children[index];
        return S_OK;
    }
    HRESULT make_dispatch(std::uint64_t id, IDispatch** out) {
        auto* object = new (std::nothrow) Accessible(connection_, id);
        if (!object) return E_OUTOFMEMORY;
        *out = static_cast<IAccessible*>(object);
        return S_OK;
    }
    HRESULT node_variant(std::uint64_t id, VARIANT* out) {
        if (id == id_) { integer(out, CHILDID_SELF); return S_OK; }
        IDispatch* object{};
        const HRESULT hr = make_dispatch(id, &object);
        if (FAILED(hr)) return hr;
        out->vt = VT_DISPATCH;
        out->pdispVal = object;
        return S_OK;
    }
    static HRESULT no_text(BSTR* out) {
        if (!out) return E_POINTER;
        *out = nullptr;
        return E_NOTIMPL;
    }
    HRESULT get_text(VARIANT child, BSTR* out, bool value) {
        if (!out) return E_POINTER;
        *out = nullptr;
        return guarded([&] {
            const AccessibilityNode* node{};
            const HRESULT hr = resolve(child, node);
            if (FAILED(hr)) return hr;
            return text_bstr(value ? node->value : node->label, out);
        });
    }
    HRESULT get_number(VARIANT child, VARIANT* out, bool state) {
        if (!out) return E_POINTER;
        VariantInit(out);
        return guarded([&] {
            const AccessibilityNode* node{};
            const HRESULT hr = resolve(child, node);
            if (FAILED(hr)) return hr;
            integer(out, state ? msaa_state(*node) : msaa_role(node->role));
            return S_OK;
        });
    }
};

} // namespace

struct WinAccessibility::Impl {
    std::shared_ptr<Connection> connection;
    IAccessible* root{};
};

WinAccessibility::WinAccessibility() : impl_(std::make_unique<Impl>()) {}
WinAccessibility::~WinAccessibility() { disconnect(); }

bool WinAccessibility::connect(std::uintptr_t handle, const AccessibilityTree& tree,
                               AccessibilityActionCallback callback, double scale) {
    const HWND hwnd = reinterpret_cast<HWND>(handle);
    DWORD process{};
    const DWORD thread = GetWindowThreadProcessId(hwnd, &process);
    if (!hwnd || !thread || thread != GetCurrentThreadId() || process != GetCurrentProcessId() ||
        !tree.root() || !std::isfinite(scale) || scale <= 0) return false;
    try {
        if(impl_->root) {
            const auto& connection=impl_->connection;
            if(!connection || !connection->live() || connection->hwnd!=hwnd ||
               !connection->snapshot->replace(tree,std::move(callback))) return false;
            connection->scale=scale;
            NotifyWinEvent(EVENT_OBJECT_REORDER,hwnd,OBJID_CLIENT,CHILDID_SELF);
            return true;
        }
        auto connection = std::make_shared<Connection>();
        connection->hwnd = hwnd;
        connection->thread = thread;
        connection->scale = scale;
        connection->snapshot = std::make_shared<AccessibilitySnapshot>(tree, std::move(callback));
        auto* root = new (std::nothrow) Accessible(connection, tree.root()->id);
        if (!root) return false;
        impl_->connection = std::move(connection);
        impl_->root = root;
        NotifyWinEvent(EVENT_OBJECT_REORDER,hwnd,OBJID_CLIENT,CHILDID_SELF);
        return true;
    } catch (const std::bad_alloc&) { return false; }
}

void WinAccessibility::disconnect() noexcept {
    if (!impl_->connection) return;
    // The host must call this on the UI thread, before HWND destruction.
    if (GetCurrentThreadId() != impl_->connection->thread) std::terminate();
    impl_->connection->hwnd = nullptr;
    impl_->connection->snapshot->disconnect();
    impl_->root->Release();
    impl_->root = nullptr;
    impl_->connection.reset();
}

bool WinAccessibility::get_object(std::uintptr_t hwnd, std::uintptr_t wparam,
                                   std::intptr_t lparam, std::intptr_t& result) const noexcept {
    result = 0;
    const auto& connection = impl_->connection;
    if (!connection || !connection->live() || reinterpret_cast<std::uintptr_t>(connection->hwnd) != hwnd ||
        static_cast<LONG>(lparam) != OBJID_CLIENT) return false;
    // Hold a reference across the system call, which may reenter the host.
    IAccessible* root = impl_->root;
    root->AddRef();
    result = static_cast<std::intptr_t>(LresultFromObject(IID_IAccessible, static_cast<WPARAM>(wparam), root));
    root->Release();
    return true;
}

} // namespace cx::gpui
#endif
