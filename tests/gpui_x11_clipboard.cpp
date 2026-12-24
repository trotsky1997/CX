#include "../support/cx/gpui/window.hpp"
#include "../support/cx/gpui/clipboard.hpp"

#include <X11/Xatom.h>
#include <X11/Xlib.h>

#include <cassert>

using namespace cx::gpui;
namespace {
struct Property { Atom type{}; std::string bytes; };
Property request(cx::gpui::Window& window,::Window requestor,Atom target) {
    const auto native=window.native();
    auto* display=static_cast<Display*>(native.display);
    const auto property=XInternAtom(display,"_CX_GPUI_CLIPBOARD_FIXTURE",False);
    const auto selection=XInternAtom(display,"CLIPBOARD",False);
    XDeleteProperty(display,requestor,property);
    XConvertSelection(display,selection,target,property,requestor,CurrentTime);
    XSync(display,False);
    std::vector<WindowEvent> events; std::string error;
    assert(window.poll(events,error));
    XSync(display,False);
    Atom actual{}; int format{}; unsigned long count{},after{}; unsigned char* data{};
    assert(XGetWindowProperty(display,requestor,property,0,16384,False,AnyPropertyType,
        &actual,&format,&count,&after,&data)==Success);
    Property result; result.type=actual;
    if(count) {
        assert(format==8 && !after);
        result.bytes.assign(reinterpret_cast<const char*>(data),static_cast<std::size_t>(count));
    }
    if(data) XFree(data);
    return result;
}
}
int main() {
    std::string error;
    auto window=cx::gpui::Window::open(WindowOptions{"GPUI clipboard fixture",80,60},error);
    if(!window) return 77;
    const auto native=window->native();
    auto* display=static_cast<Display*>(native.display);
    const auto requestor=XCreateSimpleWindow(display,DefaultRootWindow(display),0,0,1,1,0,0,0);
    struct Requestor { Display* display; ::Window window; ~Requestor() { XDestroyWindow(display,window); } } guard{display,requestor};
    const std::string text="caf\xc3\xa9 \xf0\x9f\x99\x82";
    assert(write_clipboard_text(native,text));
    const auto own=read_clipboard_text(native,64);
    assert(own && *own==text);
    assert(!read_clipboard_text(native,2));
    const auto utf8=XInternAtom(display,"UTF8_STRING",False);
    const auto received=request(*window,requestor,utf8);
    assert(received.type==utf8 && received.bytes==text);
    const auto unavailable=request(*window,requestor,XA_STRING);
    assert(unavailable.type==None);
    assert(!write_clipboard_text(native,std::string("a\0b",3)));
    assert(write_clipboard_text(native,"caf\xc3\xa9"));
    const auto latin1=request(*window,requestor,XA_STRING);
    assert(latin1.type==XA_STRING && latin1.bytes=="caf\xe9");
}
