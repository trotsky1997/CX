#include "clipboard.hpp"
#include "clipboard_x11_private.hpp"
#include "clipboard_x11_incremental.hpp"
#include "../core/unicode.hpp"

#include <X11/Xatom.h>
#include <X11/Xutil.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cstdint>
#include <cstring>
#include <expected>
#include <iterator>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <poll.h>
#include <cerrno>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cx::gpui {
namespace {

struct OwnerData {
    std::string text;
    std::optional<std::string> latin1;
};

using WindowOwners = std::unordered_map<::Window, std::shared_ptr<const OwnerData>>;
std::unordered_map<Display*, WindowOwners> owners;

using Clock = std::chrono::steady_clock;
constexpr auto transfer_idle_limit = std::chrono::seconds(10);
constexpr std::size_t max_outgoing_transfers = 16;
constexpr long transfer_mask = PropertyChangeMask | StructureNotifyMask;

struct OutgoingTransfer {
    ::Window owner;
    ::Window requestor;
    Atom property;
    Atom type;
    std::shared_ptr<const OwnerData> data;
    std::size_t chunk_size;
    long added_mask;
    Clock::time_point expires;
    std::size_t offset = 0;

    const std::string& text() const { return type == XA_STRING ? *data->latin1 : data->text; }
};

using Transfers = std::vector<OutgoingTransfer>;
std::unordered_map<Display*, Transfers> outgoing;

Atom clipboard_atom(Display* d) { return XInternAtom(d, "CLIPBOARD", False); }
Atom utf8_atom(Display* d) { return XInternAtom(d, "UTF8_STRING", False); }
Atom targets_atom(Display* d) { return XInternAtom(d, "TARGETS", False); }
Atom incr_atom(Display* d) { return XInternAtom(d, "INCR", False); }

std::expected<std::string, std::string> fail(const char* message) {
    return std::unexpected(std::string(message));
}

struct PropertyData {
    unsigned char* ptr{};
    ~PropertyData() { if (ptr) XFree(ptr); }
};

struct RequestErrors {
    Display* display;
    unsigned long first_serial;
    bool failed = false;
};

std::mutex clipboard_error_lock;
std::atomic<XErrorHandler> previous_error_handler{};
thread_local RequestErrors* clipboard_errors = nullptr;

int clipboard_error_handler(Display* display, XErrorEvent* event) {
    if (clipboard_errors && clipboard_errors->display == display &&
        event->serial >= clipboard_errors->first_serial) {
        clipboard_errors->failed = true;
        return 0;
    }
    if (const auto previous = previous_error_handler.load()) return previous(display, event);
    return 0;
}

// A requestor can close between any two calls. Xlib reports those errors
// asynchronously, so catch only this operation's requests and forward others.
template<class Operation>
bool try_clipboard_request(Display* display, Operation operation) {
    const std::scoped_lock guard(clipboard_error_lock);
    XLockDisplay(display);
    RequestErrors errors{display, NextRequest(display)};
    clipboard_errors = &errors;
    const auto previous = XSetErrorHandler(clipboard_error_handler);
    previous_error_handler.store(previous);
    operation();
    XSync(display, False);
    XSetErrorHandler(previous);
    clipboard_errors = nullptr;
    XUnlockDisplay(display);
    return !errors.failed;
}

std::size_t clipboard_chunk_size(Display* display) {
    const auto units = XMaxRequestSize(display);
    return units > 8 ? static_cast<std::size_t>(units - 8) * 4 : 0;
}

void finish_transfer(Display* display, Transfers& transfers, Transfers::iterator entry, bool destroyed = false) {
    const auto requestor = entry->requestor;
    const auto added_mask = entry->added_mask;
    transfers.erase(entry);
    if (destroyed || !added_mask || std::ranges::any_of(transfers, [requestor](const auto& other) {
            return other.requestor == requestor;
        })) return;

    try_clipboard_request(display, [&] {
        XWindowAttributes attributes{};
        if (XGetWindowAttributes(display, requestor, &attributes))
            XSelectInput(display, requestor, attributes.your_event_mask & ~added_mask);
    });
}

bool start_transfer(Display* display, const XSelectionRequestEvent& request, Atom property,
                    const std::shared_ptr<const OwnerData>& data, std::size_t chunk_size) {
    auto& transfers = outgoing[display];
    if (transfers.size() >= max_outgoing_transfers) return false;
    const auto subscribed = std::ranges::find(transfers, request.requestor, &OutgoingTransfer::requestor);
    const bool first = subscribed == transfers.end();
    long added_mask = first ? 0 : subscribed->added_mask;
    long old_mask = 0;
    if (first) {
        XWindowAttributes attributes{};
        bool got_attributes = false;
        const auto ok = try_clipboard_request(display, [&] {
            got_attributes = XGetWindowAttributes(display, request.requestor, &attributes) != 0;
        });
        if (!ok || !got_attributes) return false;
        old_mask = attributes.your_event_mask;
        added_mask = transfer_mask & ~old_mask;
    }
    const auto incremental = incr_atom(display);
    auto& transfer = transfers.emplace_back(OutgoingTransfer{
        request.owner, request.requestor, property, request.target, data,
        chunk_size, added_mask, Clock::now() + transfer_idle_limit});
    const auto length = static_cast<unsigned long>(transfer.text().size());
    if (try_clipboard_request(display, [&] {
            if (first && added_mask) XSelectInput(display, request.requestor, old_mask | transfer_mask);
            XChangeProperty(display, request.requestor, property, incremental, 32, PropModeReplace,
                            reinterpret_cast<const unsigned char*>(&length), 1);
        })) return true;
    finish_transfer(display, transfers, std::prev(transfers.end()));
    return false;
}

bool handle_transfer_event(Display* display, const XEvent& event) {
    const auto found = outgoing.find(display);
    if (found == outgoing.end() || event.xany.send_event) return false;
    auto& transfers = found->second;
    bool handled = false;
    if (event.type == DestroyNotify) {
        const auto requestor = event.xdestroywindow.window;
        std::erase_if(transfers, [requestor](const auto& transfer) {
            return transfer.requestor == requestor;
        });
    } else if (event.type == PropertyNotify && event.xproperty.state == PropertyDelete) {
        const auto entry = std::ranges::find_if(transfers, [&](const auto& transfer) {
            return transfer.requestor == event.xproperty.window && transfer.property == event.xproperty.atom;
        });
        if (entry == transfers.end()) return false;
        const auto& bytes = entry->text();
        const auto count = std::min(entry->chunk_size, bytes.size() - entry->offset);
        const auto* chunk = reinterpret_cast<const unsigned char*>(bytes.data() + entry->offset);
        const auto ok = try_clipboard_request(display, [&] {
            XChangeProperty(display, entry->requestor, entry->property, entry->type,
                            8, PropModeAppend, chunk, static_cast<int>(count));
        });
        if (!ok || count == 0) finish_transfer(display, transfers, entry);
        else {
            entry->offset += count;
            entry->expires = Clock::now() + transfer_idle_limit;
        }
        handled = true;
    }
    if (transfers.empty()) outgoing.erase(found);
    return handled;
}

} // namespace

std::expected<void, std::string>
write_clipboard_text(NativeWindow native, std::string_view utf8) {
    auto* d = static_cast<Display*>(native.display);
    if (!d || native.handle == 0) return std::unexpected("invalid X11 window");
    if (utf8.size() > static_cast<std::size_t>(INT_MAX))
        return std::unexpected("clipboard text is too large");
    const auto text=cx::TextView::check(utf8);
    if(!text || utf8.find('\0')!=std::string_view::npos)
        return std::unexpected("clipboard text requires UTF-8 without NUL");
    if (clipboard_chunk_size(d) == 0)
        return std::unexpected("X11 clipboard cannot send properties on this server");
    const auto w = static_cast<::Window>(native.handle);
    auto data = std::make_shared<OwnerData>();
    data->text.assign(utf8);
    data->latin1.emplace();
    for(const auto scalar:cx::scalars(*text)) {
        if(scalar.value>255) { data->latin1.reset(); break; }
        data->latin1->push_back(static_cast<char>(scalar.value));
    }
    owners[d].insert_or_assign(w,std::move(data));
    XSetSelectionOwner(d, clipboard_atom(d), w, CurrentTime);
    XSync(d, False);
    if (XGetSelectionOwner(d, clipboard_atom(d)) != w) {
        owners[d].erase(w);
        if (owners[d].empty()) owners.erase(d);
        return std::unexpected("could not claim X11 clipboard ownership");
    }
    return {};
}

std::expected<std::string, std::string>
read_clipboard_text(NativeWindow native, std::size_t max_bytes) {
    auto* d = static_cast<Display*>(native.display);
    if (!d || native.handle == 0) return fail("invalid X11 window");
    const auto owner = XGetSelectionOwner(d, clipboard_atom(d));
    if (owner == None) return fail("clipboard has no owner");
    if(const auto display=owners.find(d);display!=owners.end())
        if(const auto entry=display->second.find(owner);entry!=display->second.end()) {
            if(entry->second->text.size()>max_bytes) return fail("clipboard text exceeds byte limit");
            return entry->second->text;
        }
    const ::Window requestor = XCreateSimpleWindow(d, DefaultRootWindow(d), 0, 0, 1, 1, 0, 0, 0);
    if (requestor == None) return fail("could not create clipboard request window");
    struct WindowGuard { Display* d; ::Window w; ~WindowGuard(){ XDestroyWindow(d,w); } } guard{d,requestor};
    XSelectInput(d, requestor, PropertyChangeMask);
    const Atom property = XInternAtom(d, "_CX_CLIPBOARD_TEXT", False);
    const Atom selection = clipboard_atom(d);
    XConvertSelection(d, selection, utf8_atom(d), property, requestor, CurrentTime);
    XFlush(d);
    struct Match { ::Window w; Atom selection; } match{requestor, selection};
    auto predicate = [](Display*, XEvent* e, XPointer arg) -> Bool {
        auto* m = reinterpret_cast<Match*>(arg);
        return e->type == SelectionNotify && e->xselection.requestor == m->w && e->xselection.selection == m->selection;
    };
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    XEvent event{};
    while (std::chrono::steady_clock::now() < deadline) {
        XEvent ownership{};
        const auto owned=[](Display*,XEvent* event,XPointer)->Bool {
            return event->type==SelectionRequest || event->type==SelectionClear;
        };
        while(XCheckIfEvent(d,&ownership,owned,nullptr)) (void)detail::handle_clipboard_event(d,ownership);
        if (XCheckIfEvent(d, &event, predicate, reinterpret_cast<XPointer>(&match))) break;
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (remaining.count() <= 0) break;
        // The display descriptor can exceed FD_SETSIZE. Use the same
        // bounded wait as the incremental transfer and retry within the deadline.
        pollfd connection{ConnectionNumber(d), POLLIN, 0};
        const int ready = ::poll(&connection, 1, static_cast<int>(remaining.count()));
        if (ready < 0 && errno == EINTR) continue;
        if (ready < 0 || (connection.revents & (POLLERR | POLLHUP | POLLNVAL)))
            return fail("X11 clipboard connection failed");
        if (!ready) break;
    }
    if (event.type != SelectionNotify) return fail("clipboard request timed out");
    if (event.xselection.property == None) return fail("clipboard owner refused text conversion");
    PropertyData data;
    Atom actual{}; int format{}; unsigned long nitems{}, after{};
    const auto requested=std::max<std::size_t>(1, max_bytes / 4 + (max_bytes % 4 != 0));
    const auto length=static_cast<long>(std::min<std::size_t>(requested,static_cast<std::size_t>(LONG_MAX)));
    if (XGetWindowProperty(d, requestor, property, 0, length, False,
                           AnyPropertyType, &actual, &format, &nitems, &after, &data.ptr) != Success)
        return fail("could not read clipboard property");
    std::string result;
    if (actual == incr_atom(d)) {
        if (format != 32 || nitems != 1 || after != 0 || !data.ptr)
            return fail("invalid X11 clipboard length hint");
        if (*reinterpret_cast<const unsigned long*>(data.ptr) > max_bytes)
            return fail("clipboard text exceeds byte limit");
        auto received = detail::receive_incremental_clipboard_text(d, requestor, property, utf8_atom(d), max_bytes, deadline);
        if (!received) return std::unexpected(std::move(received.error()));
        result = std::move(*received);
    } else {
        if ((actual != utf8_atom(d) && actual != XA_STRING) || format != 8 || after != 0 || nitems > max_bytes)
            return fail("invalid or oversized clipboard property");
        if (nitems) result.assign(reinterpret_cast<char*>(data.ptr), static_cast<std::size_t>(nitems));
    }
    if(actual==XA_STRING) {
        std::u32string characters;
        for(const auto byte:result) characters.push_back(static_cast<unsigned char>(byte));
        const auto converted=cx::text_from_utf32(characters);
        if(!converted) return fail("clipboard contains invalid Latin-1 text");
        result.assign(converted->utf8());
    }
    if(result.size()>max_bytes) return fail("clipboard text exceeds byte limit");
    if(!cx::TextView::check(result) || result.find('\0')!=std::string::npos)
        return fail("clipboard text requires UTF-8 without NUL");
    return result;
}

} // namespace cx::gpui

namespace cx::gpui::detail {
bool handle_clipboard_event(Display* d, XEvent& e) noexcept {
    if (!d) return false;
    if (handle_transfer_event(d, e)) return true;
    if (e.type == SelectionClear) {
        auto dit = owners.find(d);
        if (dit == owners.end() || e.xselectionclear.selection != clipboard_atom(d) ||
            !dit->second.contains(e.xselectionclear.window)) return false;
        if (XGetSelectionOwner(d, e.xselectionclear.selection) != e.xselectionclear.window)
            dit->second.erase(e.xselectionclear.window);
        if (dit->second.empty()) owners.erase(dit);
        return true;
    }
    if (e.type != SelectionRequest) return false;
    auto dit = owners.find(d);
    if (dit == owners.end()) return false;
    auto it = dit->second.find(e.xselectionrequest.owner);
    if (it == dit->second.end() || e.xselectionrequest.selection != clipboard_atom(d)) return false;
    const auto& req = e.xselectionrequest;
    XEvent response{};
    auto& reply = response.xselection;
    reply.type = SelectionNotify; reply.display = d; reply.requestor = req.requestor;
    reply.selection = req.selection; reply.target = req.target; reply.time = req.time;
    reply.property = req.property == None ? req.target : req.property;
    const auto transfers = outgoing.find(d);
    const auto in_progress = transfers != outgoing.end() &&
        std::ranges::any_of(transfers->second, [&](const auto& transfer) {
            return transfer.requestor == req.requestor && transfer.property == reply.property;
        });
    if (in_progress) reply.property = None;
    else if (req.target == targets_atom(d)) {
        Atom targets[] = {targets_atom(d), utf8_atom(d), XA_STRING};
        if (!try_clipboard_request(d, [&] {
                XChangeProperty(d, req.requestor, reply.property, XA_ATOM, 32, PropModeReplace,
                                reinterpret_cast<unsigned char*>(targets), it->second->latin1 ? 3 : 2);
            })) reply.property = None;
    } else if (req.target == utf8_atom(d) || (req.target == XA_STRING && it->second->latin1)) {
        const auto& text = req.target == XA_STRING ? *it->second->latin1 : it->second->text;
        const auto chunk_size = clipboard_chunk_size(d);
        if (text.size() <= chunk_size) {
            if (!try_clipboard_request(d, [&] {
                    XChangeProperty(d, req.requestor, reply.property, req.target, 8, PropModeReplace,
                                    reinterpret_cast<const unsigned char*>(text.data()), static_cast<int>(text.size()));
                })) reply.property = None;
        } else {
            try {
                if (!start_transfer(d, req, reply.property, it->second, chunk_size)) reply.property = None;
            } catch (const std::bad_alloc&) {
                reply.property = None;
            }
        }
    } else reply.property = None;
    try_clipboard_request(d, [&] { XSendEvent(d, req.requestor, False, 0, &response); });
    return true;
}

void expire_clipboard_transfers(Display* display) noexcept {
    const auto found = outgoing.find(display);
    if (found == outgoing.end()) return;
    auto& transfers = found->second;
    const auto now = Clock::now();
    for (std::size_t i = transfers.size(); i > 0; --i) {
        auto entry = transfers.begin() + (i - 1);
        if (entry->expires <= now) finish_transfer(display, transfers, entry);
    }
    if (transfers.empty()) outgoing.erase(found);
}

void forget_clipboard_window(Display* d, ::Window w) noexcept {
    if (auto it = owners.find(d); it != owners.end()) {
        it->second.erase(w);
        if (it->second.empty()) owners.erase(it);
    }
    if (auto it = outgoing.find(d); it != outgoing.end()) {
        auto& transfers = it->second;
        for (std::size_t i = transfers.size(); i > 0; --i) {
            auto entry = transfers.begin() + (i - 1);
            if (entry->owner == w || entry->requestor == w)
                finish_transfer(d, transfers, entry, entry->requestor == w);
        }
        if (transfers.empty()) outgoing.erase(it);
    }
}
} // namespace cx::gpui::detail
