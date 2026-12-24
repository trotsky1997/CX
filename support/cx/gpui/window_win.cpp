#ifndef _WIN32
#error "window_win.cpp requires Win32"
#endif

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>

#include "window.hpp"
#include "window_wheel.hpp"
#include "accessibility_win.hpp"
#include "ime_win.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <utility>

namespace cx::gpui {

struct Window::Impl {
    HWND hwnd{};
    std::vector<WindowEvent> events;
    UINT dpi{96};
    bool is_closed{};
    bool resizable{true};
    bool redraw_pending{};
    WCHAR pending_high_surrogate{};
    WinAccessibility accessibility;
    WinIme ime;

    static constexpr wchar_t class_name[] = L"CX.GPUI.Window";

    static std::wstring widen(const std::string& value) {
        if (value.empty()) return {};
        const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                               static_cast<int>(value.size()), nullptr, 0);
        if (count <= 0) return {};
        std::wstring result(static_cast<std::size_t>(count), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), result.data(), count);
        return result;
    }

    float scale() const noexcept { return static_cast<float>(dpi) / 96.0F; }
    float logical(LONG value) const noexcept { return static_cast<float>(value) / scale(); }

    void push(WindowEvent event) { events.push_back(std::move(event)); }

    void text_codepoint(std::uint32_t cp) {
        WindowEvent e{WindowEventKind::text};
        if (cp <= 0x7f) e.text.push_back(static_cast<char>(cp));
        else if (cp <= 0x7ff) {
            e.text.push_back(static_cast<char>(0xc0 | (cp >> 6)));
            e.text.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        } else if (cp <= 0xffff) {
            e.text.push_back(static_cast<char>(0xe0 | (cp >> 12)));
            e.text.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
            e.text.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        } else {
            e.text.push_back(static_cast<char>(0xf0 | (cp >> 18)));
            e.text.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
            e.text.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
            e.text.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        }
        push(std::move(e));
    }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        Impl* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = static_cast<Impl*>(create->lpCreateParams);
            self->hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        switch (msg) {
        case WM_GETOBJECT: {
            std::intptr_t result{};
            if (self->accessibility.get_object(reinterpret_cast<std::uintptr_t>(hwnd),
                                               static_cast<std::uintptr_t>(wp), static_cast<std::intptr_t>(lp), result))
                return static_cast<LRESULT>(result);
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_IME_STARTCOMPOSITION: case WM_IME_COMPOSITION: case WM_IME_ENDCOMPOSITION: {
            bool committed = false;
            for (auto& item : self->ime.handle(hwnd, msg, wp, lp)) {
                WindowEvent event{};
                switch (item.kind) {
                case ImeKind::start: event.kind = WindowEventKind::ime_start; break;
                case ImeKind::update: event.kind = WindowEventKind::ime_update; break;
                case ImeKind::cancel: event.kind = WindowEventKind::ime_cancel; break;
                case ImeKind::commit:
                    event.kind = WindowEventKind::text; event.ime_committed = true; committed = true; break;
                }
                event.text = std::move(item.value.text);
                event.text_cursor = item.value.cursor;
                self->push(std::move(event));
            }
            if (committed) return 0;
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_SIZE: {
            RECT r{}; GetClientRect(hwnd, &r);
            WindowEvent e{WindowEventKind::resize}; e.width = static_cast<std::uint32_t>(self->logical(r.right-r.left));
            e.height = static_cast<std::uint32_t>(self->logical(r.bottom-r.top)); e.scale = self->scale(); self->push(std::move(e)); return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{}; BeginPaint(hwnd, &ps); EndPaint(hwnd, &ps);
            if (self->redraw_pending) { self->redraw_pending = false; self->push(WindowEvent{WindowEventKind::redraw}); }
            return 0;
        }
        case WM_CLOSE: self->push(WindowEvent{WindowEventKind::close}); DestroyWindow(hwnd); return 0;
        case WM_NCDESTROY: self->accessibility.disconnect(); self->ime.reset(); self->hwnd = nullptr; self->is_closed = true; SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0); return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_SETFOCUS: self->push(WindowEvent{WindowEventKind::focus}); return 0;
        case WM_KILLFOCUS: self->pending_high_surrogate = 0; self->ime.reset(); self->push(WindowEvent{WindowEventKind::ime_cancel}); self->push(WindowEvent{WindowEventKind::blur}); return 0;
        case WM_MOUSEMOVE: { WindowEvent e{WindowEventKind::mouse_move}; e.x=self->logical(GET_X_LPARAM(lp)); e.y=self->logical(GET_Y_LPARAM(lp)); self->push(std::move(e)); return 0; }
        case WM_LBUTTONDOWN: case WM_MBUTTONDOWN: case WM_RBUTTONDOWN: {
            SetCapture(hwnd); WindowEvent e{WindowEventKind::mouse_down}; e.code=msg==WM_LBUTTONDOWN?1:msg==WM_MBUTTONDOWN?2:3; e.x=self->logical(GET_X_LPARAM(lp)); e.y=self->logical(GET_Y_LPARAM(lp)); self->push(std::move(e)); return 0;
        }
        case WM_LBUTTONUP: case WM_MBUTTONUP: case WM_RBUTTONUP: {
            WindowEvent e{WindowEventKind::mouse_up}; e.code=msg==WM_LBUTTONUP?1:msg==WM_MBUTTONUP?2:3; e.x=self->logical(GET_X_LPARAM(lp)); e.y=self->logical(GET_Y_LPARAM(lp)); self->push(std::move(e)); if (!(wp & (MK_LBUTTON|MK_MBUTTON|MK_RBUTTON))) ReleaseCapture(); return 0;
        }
        case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: {
            POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd,&point);
            self->push(win32_wheel_event(GET_WHEEL_DELTA_WPARAM(wp),
                {self->logical(point.x),self->logical(point.y)},msg==WM_MOUSEHWHEEL));
            return 0;
        }
        case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: { WindowEvent e{(msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN)?WindowEventKind::key_down:WindowEventKind::key_up}; e.code=static_cast<int>(wp); self->push(std::move(e)); return (msg==WM_SYSKEYDOWN||msg==WM_SYSKEYUP)?DefWindowProcW(hwnd,msg,wp,lp):0; }
        case WM_CHAR: {
            const WCHAR c=static_cast<WCHAR>(wp);
            if (c>=0xd800 && c<=0xdbff) { if (self->pending_high_surrogate) self->text_codepoint(0xfffd); self->pending_high_surrogate=c; }
            else if (c>=0xdc00 && c<=0xdfff) { if (self->pending_high_surrogate) { self->text_codepoint(0x10000+((self->pending_high_surrogate-0xd800)<<10)+(c-0xdc00)); self->pending_high_surrogate=0; } else self->text_codepoint(0xfffd); }
            else { if (self->pending_high_surrogate) { self->text_codepoint(0xfffd); self->pending_high_surrogate=0; } self->text_codepoint(c); }
            return 0;
        }
        case WM_DPICHANGED: {
            self->dpi=HIWORD(wp); auto* r=reinterpret_cast<RECT*>(lp); SetWindowPos(hwnd,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOACTIVATE|SWP_NOZORDER);
            RECT cr{}; GetClientRect(hwnd,&cr); WindowEvent e{WindowEventKind::dpi}; e.width=static_cast<std::uint32_t>(self->logical(cr.right-cr.left)); e.height=static_cast<std::uint32_t>(self->logical(cr.bottom-cr.top)); e.scale=self->scale(); self->push(std::move(e)); return 0;
        }
        default: return DefWindowProcW(hwnd,msg,wp,lp);
        }
    }
};

constexpr wchar_t Window::Impl::class_name[];

Window::Window(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Window::~Window() { close(); }
Window::Window(Window&&) noexcept = default;
Window& Window::operator=(Window&&) noexcept = default;

std::unique_ptr<Window> Window::open(const WindowOptions& options, std::string& error) {
    error.clear();
    auto impl=std::unique_ptr<Impl>(new (std::nothrow) Impl);
    if (!impl) { error="out of memory"; return {}; }
    impl->resizable=options.resizable;
    using GetDpiForSystemFn=UINT (WINAPI*)();
    if (auto user=GetModuleHandleW(L"user32.dll")) if (auto fn=reinterpret_cast<GetDpiForSystemFn>(GetProcAddress(user,"GetDpiForSystem"))) impl->dpi=fn();
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)}; wc.lpfnWndProc=&Impl::wnd_proc; wc.hInstance=instance; wc.hCursor=LoadCursor(nullptr,IDC_ARROW); wc.lpszClassName=Impl::class_name;
    if (!RegisterClassExW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) { error="RegisterClassExW failed"; return {}; }
    DWORD style=WS_OVERLAPPEDWINDOW; if (!options.resizable) style &= ~(WS_THICKFRAME|WS_MAXIMIZEBOX);
    const float s=impl->scale(); RECT r{0,0,static_cast<LONG>(std::lround(options.width*s)),static_cast<LONG>(std::lround(options.height*s))};
    if (!AdjustWindowRectEx(&r,style,FALSE,0)) { error="AdjustWindowRectEx failed"; return {}; }
    const auto title=Impl::widen(options.title);
    HWND hwnd=CreateWindowExW(0,Impl::class_name,title.empty()?L"CX":title.c_str(),style,CW_USEDEFAULT,CW_USEDEFAULT,r.right-r.left,r.bottom-r.top,nullptr,nullptr,instance,impl.get());
    if (!hwnd) { error="CreateWindowExW failed"; return {}; }
    ShowWindow(hwnd,SW_SHOW); UpdateWindow(hwnd);
    return std::unique_ptr<Window>(new Window(std::move(impl)));
}

bool Window::poll(std::vector<WindowEvent>& events, std::string& error) {
    error.clear(); if (!impl_) { error="window is unavailable"; return false; }
    MSG msg{}; while (PeekMessageW(&msg,impl_->hwnd,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    events.insert(events.end(),std::make_move_iterator(impl_->events.begin()),std::make_move_iterator(impl_->events.end())); impl_->events.clear(); return true;
}
NativeWindow Window::native() const noexcept { return {nullptr,impl_?reinterpret_cast<std::uintptr_t>(impl_->hwnd):0}; }
bool Window::closed() const noexcept { return !impl_ || impl_->is_closed; }
void Window::request_redraw() { if (impl_ && impl_->hwnd) { impl_->redraw_pending=true; InvalidateRect(impl_->hwnd,nullptr,FALSE); } }
void Window::close() noexcept { if (impl_ && impl_->hwnd) DestroyWindow(impl_->hwnd); }

bool Window::set_accessibility(const AccessibilityTree& tree, AccessibilityActionCallback callback) {
    return impl_ && impl_->hwnd && impl_->accessibility.connect(
        reinterpret_cast<std::uintptr_t>(impl_->hwnd), tree, std::move(callback), impl_->scale());
}
void Window::clear_accessibility() noexcept { if (impl_) impl_->accessibility.disconnect(); }

} // namespace cx::gpui
