#include "window.hpp"
#include "window_wheel.hpp"
#include "x11_preedit.hpp"
#include "x11_dpi.hpp"
#include "clipboard_x11_private.hpp"

#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xresource.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace cx::gpui {
namespace {

float screen_scale(Display* display, int screen) {
    unsigned char* bytes = nullptr;
    Atom type = None;
    int format = 0;
    unsigned long count = 0, remaining = 0;
    const int status = XGetWindowProperty(display, RootWindow(display, screen), XA_RESOURCE_MANAGER,
        0, 16384, False, XA_STRING, &type, &format, &count, &remaining, &bytes);
    auto release = [](unsigned char* data) noexcept { XFree(data); };
    const std::unique_ptr<unsigned char, decltype(release)> resource(bytes, release);
    std::string configured;
    if (status == Success && type == XA_STRING && format == 8 && count && remaining == 0 && bytes) {
        if (const auto database = XrmGetStringDatabase(reinterpret_cast<const char*>(bytes))) {
            char* value_type = nullptr;
            XrmValue value{};
            if (XrmGetResource(database, "Xft.dpi", "Xft.Dpi", &value_type, &value) && value.addr && value.size) {
                std::string_view text(value.addr, value.size);
                if (text.back() == '\0') text.remove_suffix(1);
                configured.assign(text);
            }
            XrmDestroyDatabase(database);
        }
    }
    return x11::dpi_scale(configured, DisplayWidth(display, screen), DisplayWidthMM(display, screen),
                         DisplayHeight(display, screen), DisplayHeightMM(display, screen));
}

int physical_extent(std::uint32_t logical, float scale) {
    return static_cast<int>(std::clamp(std::round(static_cast<double>(logical) * scale), 1.0, 65535.0));
}

struct PreeditState {
    std::vector<WindowEvent>* events{};
    bool active{};
    bool ending{};
    X11PreeditBuffer buffer;

    void emit(WindowEventKind kind, bool committed = false) {
        if (!events) return;
        WindowEvent e{};
        e.kind = kind;
        e.text = buffer.text();
        e.text_cursor = buffer.caret();
        e.ime_committed = committed;
        events->push_back(std::move(e));
    }
    void finish_end() {
        if(!ending) return;
        buffer.clear(); emit(WindowEventKind::ime_cancel);
        active=false; ending=false;
    }
};

int preedit_start(XIC, XPointer client, XPointer) {
    auto& state = *reinterpret_cast<PreeditState*>(client);
    state.active = true;
    state.ending=false;
    state.buffer.clear();
    state.emit(WindowEventKind::ime_start);
    return -1;
}

void preedit_done(XIC, XPointer client, XPointer) {
    auto& state = *reinterpret_cast<PreeditState*>(client);
    // The matching Xutf8LookupString may still return the committed text.
    // Defer cancellation until that lookup has had a chance to emit commit.
    state.ending=state.active;
}

void preedit_draw(XIC, XPointer client, XPointer call_data) {
    auto& state = *reinterpret_cast<PreeditState*>(client);
    const auto* draw = reinterpret_cast<const XIMPreeditDrawCallbackStruct*>(call_data);
    if (!draw) return;
    if (draw->chg_first < 0 || draw->chg_length < 0) return;
    std::string replacement;
    if (draw->text && draw->text->length > 0) {
        std::u32string characters;
        if (draw->text->encoding_is_wchar) {
            const auto* wide = draw->text->string.wide_char;
            if(!wide) return;
            for (int i = 0; i < draw->text->length; ++i) {
                characters.push_back(static_cast<char32_t>(wide[i]));
            }
        } else if (draw->text->encoding_is_wchar == False && draw->text->string.multi_byte) {
            auto bytes=draw->text->string.multi_byte;
            std::mbstate_t conversion{};
            for(int index=0;index<draw->text->length;++index) {
                wchar_t scalar{};
                const auto size=std::mbrtowc(&scalar,bytes,MB_CUR_MAX,&conversion);
                if(size==static_cast<std::size_t>(-1) || size==static_cast<std::size_t>(-2)) return;
                characters.push_back(static_cast<char32_t>(scalar));
                bytes+=size?size:1;
            }
        }
        const auto text=cx::text_from_utf32(characters);
        if(!text) return;
        replacement.assign(text->utf8());
    }
    if(!state.buffer.replace(static_cast<std::size_t>(draw->chg_first),
        static_cast<std::size_t>(draw->chg_length),replacement,static_cast<std::size_t>(std::max(0,draw->caret)))) return;
    state.active = true;
    state.emit(WindowEventKind::ime_update);
}

void preedit_caret(XIC, XPointer client, XPointer call_data) {
    auto& state = *reinterpret_cast<PreeditState*>(client);
    const auto* caret = reinterpret_cast<const XIMPreeditCaretCallbackStruct*>(call_data);
    if (!caret) return;
    if(!state.buffer.move_caret(static_cast<std::size_t>(std::max(0,caret->position)))) return;
    if (state.active) state.emit(WindowEventKind::ime_update);
}

} // namespace

struct Window::Impl {
    Display* display{};
    ::Window window{}, root{};
    int screen{}, width{}, height{};
    float scale{1};
    bool initial_geometry{true};
    XIM im{};
    XIC ic{};
    bool callback_style{};
    bool closed{};
    PreeditState preedit{};

    float logical(int pixels) const noexcept { return static_cast<float>(pixels) / scale; }

    WindowEvent geometry_event(WindowEventKind kind) const {
        WindowEvent event{kind};
        event.width = static_cast<std::uint32_t>(std::max(1L, std::lround(logical(width))));
        event.height = static_cast<std::uint32_t>(std::max(1L, std::lround(logical(height))));
        event.scale = scale;
        return event;
    }

    void end_preedit(std::vector<WindowEvent>* out) {
        if (preedit.active) {
            preedit.events = out;
            preedit.buffer.clear();
            preedit.emit(WindowEventKind::ime_cancel);
        }
        preedit.active = false;
        preedit.ending=false;
        preedit.events = nullptr;
    }

    void destroy() noexcept {
        if (ic) { XDestroyIC(ic); ic = nullptr; }
        if (im) { XCloseIM(im); im = nullptr; }
        if (display && window) {
            detail::forget_clipboard_window(display,window);
            XDestroyWindow(display, window); window = 0;
        }
        if (display) { XCloseDisplay(display); display = nullptr; }
        closed = true;
    }
};

Window::Window(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Window::~Window() { close(); }
Window::Window(Window&&) noexcept = default;
Window& Window::operator=(Window&&) noexcept = default;

std::unique_ptr<Window> Window::open(const WindowOptions& options, std::string& error) {
    auto impl = std::make_unique<Impl>();
    impl->display = XOpenDisplay(nullptr);
    if (!impl->display) { error = "cannot open X11 display"; return {}; }
    impl->screen = DefaultScreen(impl->display);
    impl->root = RootWindow(impl->display, impl->screen);
    XrmInitialize();
    impl->scale = screen_scale(impl->display, impl->screen);
    impl->width = physical_extent(options.width, impl->scale);
    impl->height = physical_extent(options.height, impl->scale);
    impl->window = XCreateSimpleWindow(impl->display, impl->root, 0, 0,
        static_cast<unsigned>(impl->width), static_cast<unsigned>(impl->height), 0,
        BlackPixel(impl->display, impl->screen), WhitePixel(impl->display, impl->screen));
    if (!impl->window) { error = "cannot create X11 window"; impl->destroy(); return {}; }
    XStoreName(impl->display, impl->window, options.title.c_str());
    XSelectInput(impl->display, impl->root, PropertyChangeMask);
    XSelectInput(impl->display, impl->window, ExposureMask | StructureNotifyMask | FocusChangeMask |
                 KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask);
    Atom wm_delete = XInternAtom(impl->display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(impl->display, impl->window, &wm_delete, 1);

    impl->im = XOpenIM(impl->display, nullptr, nullptr, nullptr);
    if (impl->im) {
        XIMCallback start{reinterpret_cast<XPointer>(&impl->preedit), reinterpret_cast<XIMProc>(preedit_start)};
        XIMCallback done{reinterpret_cast<XPointer>(&impl->preedit), reinterpret_cast<XIMProc>(preedit_done)};
        XIMCallback draw{reinterpret_cast<XPointer>(&impl->preedit), reinterpret_cast<XIMProc>(preedit_draw)};
        XIMCallback caret{reinterpret_cast<XPointer>(&impl->preedit), reinterpret_cast<XIMProc>(preedit_caret)};
        XVaNestedList attrs = XVaCreateNestedList(0, XNPreeditStartCallback, &start,
            XNPreeditDoneCallback, &done, XNPreeditDrawCallback, &draw,
            XNPreeditCaretCallback, &caret, nullptr);
        if (attrs) {
            impl->ic = XCreateIC(impl->im, XNInputStyle, XIMPreeditCallbacks | XIMStatusNothing,
                XNClientWindow, impl->window, XNFocusWindow, impl->window,
                XNPreeditAttributes, attrs, nullptr);
            XFree(attrs);
            impl->callback_style = impl->ic != nullptr;
        }
        if (!impl->ic) {
            impl->ic = XCreateIC(impl->im, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                XNClientWindow, impl->window, XNFocusWindow, impl->window, nullptr);
        }
    }
    XMapWindow(impl->display, impl->window);
    XFlush(impl->display);
    error.clear();
    return std::unique_ptr<Window>(new Window(std::move(impl)));
}

bool Window::poll(std::vector<WindowEvent>& events, std::string& error) {
    events.clear();
    if (!impl_ || impl_->closed) return true;
    detail::expire_clipboard_transfers(impl_->display);
    if (impl_->initial_geometry) {
        events.push_back(impl_->geometry_event(WindowEventKind::dpi));
        impl_->initial_geometry = false;
    }
    impl_->preedit.events = &events;
    while (XPending(impl_->display)) {
        XEvent x{};
        XNextEvent(impl_->display, &x);
        if(detail::handle_clipboard_event(impl_->display,x)) continue;
        if (x.type == PropertyNotify && x.xproperty.window == impl_->root &&
            x.xproperty.atom == XA_RESOURCE_MANAGER) {
            const auto scale = screen_scale(impl_->display, impl_->screen);
            if (scale != impl_->scale) {
                impl_->scale = scale;
                events.push_back(impl_->geometry_event(WindowEventKind::dpi));
            }
            continue;
        }

        if(impl_->ic && XFilterEvent(&x,impl_->window)) {
            impl_->preedit.finish_end(); continue;
        }
        if (x.type == ClientMessage && static_cast<Atom>(x.xclient.data.l[0]) ==
            XInternAtom(impl_->display, "WM_DELETE_WINDOW", False)) {
            WindowEvent e{}; e.kind = WindowEventKind::close; events.push_back(std::move(e));
            impl_->end_preedit(&events); impl_->closed = true;
        } else if (x.type == DestroyNotify && x.xdestroywindow.window == impl_->window) {
            impl_->end_preedit(&events);
            detail::forget_clipboard_window(impl_->display,impl_->window);
            impl_->window=0; impl_->closed = true;
        } else if (x.type == ConfigureNotify) {
            impl_->width = x.xconfigure.width;
            impl_->height = x.xconfigure.height;
            events.push_back(impl_->geometry_event(WindowEventKind::resize));
        } else if (x.type == Expose) {
            WindowEvent e{}; e.kind = WindowEventKind::redraw; events.push_back(std::move(e));
        } else if (x.type == FocusIn) {
            if (impl_->ic) XSetICFocus(impl_->ic);
            WindowEvent e{}; e.kind = WindowEventKind::focus; events.push_back(std::move(e));
        } else if (x.type == FocusOut) {
            if (impl_->ic) XUnsetICFocus(impl_->ic);
            impl_->end_preedit(&events);
            WindowEvent e{}; e.kind = WindowEventKind::blur; events.push_back(std::move(e));
        } else if(x.type==KeyPress || x.type==KeyRelease) {
            const bool pressed=x.type==KeyPress;
            const bool composing=impl_->preedit.active;
            KeySym symbol=XLookupKeysym(&x.xkey,0);
            std::string text;
            if(pressed) {
                char buffer[4096];
                if(impl_->ic) {
                    KeySym looked_up{}; Status status{};
                    int count=Xutf8LookupString(impl_->ic,&x.xkey,buffer,sizeof(buffer),&looked_up,&status);
                    if(status==XBufferOverflow) {
                        if(count<=0 || count>static_cast<int>(X11PreeditBuffer::max_bytes)) {
                            impl_->preedit.events=nullptr; error="X11 text input exceeds its byte bound"; return false;
                        }
                        std::vector<char> expanded(static_cast<std::size_t>(count));
                        const auto capacity=count;
                        count=Xutf8LookupString(impl_->ic,&x.xkey,expanded.data(),capacity,&looked_up,&status);
                        if(status==XBufferOverflow || count<0 || count>capacity) {
                            impl_->preedit.events=nullptr; error="X11 text input exceeds its byte bound"; return false;
                        }
                        if((status==XLookupChars || status==XLookupBoth) && count>0)
                            text.assign(expanded.data(),static_cast<std::size_t>(count));
                    } else if((status==XLookupChars || status==XLookupBoth) && count>0)
                        text.assign(buffer,static_cast<std::size_t>(count));
                    if(status==XLookupKeySym || status==XLookupBoth) symbol=looked_up;
                } else {
                    const auto count=XLookupString(&x.xkey,buffer,sizeof(buffer),&symbol,nullptr);
                    if(count>0) text=x11_latin1_text(std::string_view(buffer,static_cast<std::size_t>(count)));
                }
            }
            // A composition's confirming Enter/Escape must not also activate
            // a menu command or close the Find bar before its text arrives.
            if(!pressed || (!composing && !impl_->preedit.active)) {
                WindowEvent key{}; key.kind=pressed?WindowEventKind::key_down:WindowEventKind::key_up;
                key.code=static_cast<int>(symbol); events.push_back(std::move(key));
            }
            if(!text.empty()) {
                WindowEvent input{WindowEventKind::text}; input.text=std::move(text);
                input.text_cursor=input.text.size(); input.ime_committed=composing;
                events.push_back(std::move(input));
                if(composing) {
                    impl_->preedit.active=false; impl_->preedit.ending=false; impl_->preedit.buffer.clear();
                }
            }
        } else if (x.type == MotionNotify) {
            WindowEvent e{}; e.kind = WindowEventKind::mouse_move; e.x = impl_->logical(x.xmotion.x); e.y = impl_->logical(x.xmotion.y); events.push_back(std::move(e));
        } else if (x.type == ButtonPress || x.type == ButtonRelease) {
            const auto button=x.xbutton.button;
            const Point position{impl_->logical(x.xbutton.x),impl_->logical(x.xbutton.y)};
            if(button>=4 && button<=7) {
                if(auto wheel=x11_wheel_event(button,x.type==ButtonPress,position))
                    events.push_back(std::move(*wheel));
            } else {
                WindowEvent event{}; event.kind=x.type==ButtonPress?WindowEventKind::mouse_down:WindowEventKind::mouse_up;
                event.code=static_cast<int>(button); event.x=position.x; event.y=position.y;
                events.push_back(std::move(event));
            }
        }
        impl_->preedit.finish_end();
    }
    impl_->preedit.events = nullptr;
    error.clear();
    return true;
}

NativeWindow Window::native() const noexcept {
    return impl_ ? NativeWindow{impl_->display, static_cast<std::uintptr_t>(impl_->window)} : NativeWindow{};
}
bool Window::set_accessibility(const AccessibilityTree&, AccessibilityActionCallback) { return false; }
void Window::clear_accessibility() noexcept {}
bool Window::closed() const noexcept { return !impl_ || impl_->closed; }
void Window::request_redraw() { if (impl_ && !impl_->closed) XClearArea(impl_->display, impl_->window, 0, 0, 0, 0, True); }
void Window::close() noexcept { if (impl_) impl_->destroy(); }

} // namespace cx::gpui
