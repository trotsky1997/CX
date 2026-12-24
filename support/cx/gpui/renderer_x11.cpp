#include "renderer.hpp"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#ifdef CX_GPUI_USE_XFT
#include <X11/Xft/Xft.h>
#endif

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace cx::gpui {
namespace {

int pixel_coord(float value) noexcept {
    if (!std::isfinite(value)) return 0;
    const double rounded = std::floor(static_cast<double>(value) + 0.5);
    return static_cast<int>(std::clamp(rounded,
        static_cast<double>(std::numeric_limits<int>::min() / 2),
        static_cast<double>(std::numeric_limits<int>::max() / 2)));
}

unsigned pixel_extent(float value) noexcept {
    if (!std::isfinite(value) || value <= 0) return 0;
    return static_cast<unsigned>(std::clamp(std::ceil(static_cast<double>(value)), 0.0, 65535.0));
}

unsigned long rgb_pixel(const Visual* visual, Color c) noexcept {
    const auto component = [](std::uint8_t value, unsigned long mask) {
        if (!mask) return 0UL;
        unsigned shift = 0;
        while (((mask >> shift) & 1UL) == 0UL && shift < sizeof(mask) * 8 - 1) ++shift;
        const unsigned long max = mask >> shift;
        return ((static_cast<unsigned long>(value) * max + 127UL) / 255UL << shift) & mask;
    };
    return component(c.r, visual->red_mask) | component(c.g, visual->green_mask) |
           component(c.b, visual->blue_mask);
}

struct Clip { int x, y; unsigned w, h; };

XRectangle clip_rectangle(const Clip& clip) noexcept {
    return {static_cast<short>(std::clamp(clip.x, -32768, 32767)),
            static_cast<short>(std::clamp(clip.y, -32768, 32767)),
            static_cast<unsigned short>(std::min(clip.w, 65535u)),
            static_cast<unsigned short>(std::min(clip.h, 65535u))};
}

#ifdef CX_GPUI_USE_XFT
bool valid_utf8(const std::string& text) noexcept {
    const auto* bytes = reinterpret_cast<const unsigned char*>(text.data());
    std::size_t i = 0;
    while (i < text.size()) {
        const unsigned lead = bytes[i++];
        if (lead < 0x80) continue;
        unsigned count, value, minimum;
        if (lead >= 0xc2 && lead <= 0xdf) {
            count = 1; value = lead & 0x1f; minimum = 0x80;
        } else if (lead >= 0xe0 && lead <= 0xef) {
            count = 2; value = lead & 0x0f; minimum = 0x800;
        } else if (lead >= 0xf0 && lead <= 0xf4) {
            count = 3; value = lead & 0x07; minimum = 0x10000;
        } else return false;
        if (text.size() - i < count) return false;
        for (unsigned n = 0; n < count; ++n) {
            const unsigned next = bytes[i++];
            if ((next & 0xc0) != 0x80) return false;
            value = (value << 6) | (next & 0x3f);
        }
        if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) return false;
    }
    return true;
}

struct XftResources {
    Display* display;
    Visual* visual;
    Colormap colormap;
    XftDraw* draw{};
    XftFont* font{};
    XftColor color{};
    bool has_color{};

    ~XftResources() {
        if (has_color) XftColorFree(display, visual, colormap, &color);
        if (font) XftFontClose(display, font);
        if (draw) XftDrawDestroy(draw);
    }
};
#endif

} // namespace

struct Renderer::Impl {
    NativeWindow window{};
    Display* display{};
    Drawable drawable{};
    int screen{};
    Visual* visual{};
    unsigned depth{};
    Pixmap buffers[2]{};
    GC gc{};
    unsigned front{};
    unsigned width{}, height{};

    ~Impl() {
        if (!display) return;
        if (gc) XFreeGC(display, gc);
        for (Pixmap p : buffers) if (p) XFreePixmap(display, p);
    }

    bool resize(unsigned w, unsigned h, std::string& error) {
        w = std::max(1u, w); h = std::max(1u, h);
        if (w == width && h == height && buffers[0] && buffers[1]) return true;
        Pixmap next[2]{};
        for (auto& p : next) {
            p = XCreatePixmap(display, drawable, w, h, depth);
            if (!p) {
                for (auto made : next) if (made) XFreePixmap(display, made);
                error = "XCreatePixmap failed";
                return false;
            }
        }
        for (auto old : buffers) if (old) XFreePixmap(display, old);
        buffers[0] = next[0]; buffers[1] = next[1]; width = w; height = h; front = 0;
        return true;
    }

    void fill_rect(Rect r, Color c, unsigned radius, const Clip& clip) {
        const int x = pixel_coord(r.x), y = pixel_coord(r.y);
        const unsigned w = pixel_extent(r.width), h = pixel_extent(r.height);
        if (!w || !h) return;
        XSetForeground(display, gc, rgb_pixel(visual, c));
        XRectangle xr = clip_rectangle(clip);
        XSetClipRectangles(display, gc, 0, 0, &xr, 1, Unsorted);
        radius = std::min(radius, std::min(w, h) / 2);
        const Pixmap buffer = buffers[1-front];
        if (!radius) XFillRectangle(display, buffer, gc, x, y, w, h);
        else {
            const unsigned d = radius * 2;
            XFillRectangle(display, buffer, gc, x + static_cast<int>(radius), y, w-d, h);
            XFillRectangle(display, buffer, gc, x, y + static_cast<int>(radius), w, h-d);
            XFillArc(display, buffer, gc, x, y, d, d, 0, 360*64);
            XFillArc(display, buffer, gc, x + static_cast<int>(w-d), y, d, d, 0, 360*64);
            XFillArc(display, buffer, gc, x, y + static_cast<int>(h-d), d, d, 0, 360*64);
            XFillArc(display, buffer, gc, x + static_cast<int>(w-d), y + static_cast<int>(h-d), d, d, 0, 360*64);
        }
    }
};

Renderer::Renderer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Renderer::Renderer(Renderer&&) noexcept = default;
Renderer& Renderer::operator=(Renderer&&) noexcept = default;
Renderer::~Renderer() = default;

std::unique_ptr<Renderer> Renderer::open(NativeWindow window, std::string& error) {
    error.clear();
    if (!window.display || !window.handle) { error = "invalid X11 native window"; return {}; }
    auto impl = std::make_unique<Impl>();
    impl->window = window; impl->display = static_cast<Display*>(window.display);
    impl->drawable = static_cast<Drawable>(window.handle);
    impl->screen = DefaultScreen(impl->display); impl->visual = DefaultVisual(impl->display, impl->screen);
    impl->depth = static_cast<unsigned>(DefaultDepth(impl->display, impl->screen));
    impl->gc = XCreateGC(impl->display, impl->drawable, 0, nullptr);
    if (!impl->gc) { error = "XCreateGC failed"; return {}; }
    return std::unique_ptr<Renderer>(new Renderer(std::move(impl)));
}

bool Renderer::render(const Scene& scene, const ImageStore& images, Size logicalSize,
                      const RenderOptions& options, std::string& error) {
    error.clear();
    if (!impl_ || !impl_->display || !scene.complete()) { error = "invalid renderer or unbalanced clip stack"; return false; }
    if(scene.owned_image_store() && scene.owned_image_store()!=&images) {
        error="scene owns images from another ImageStore"; return false;
    }
    const float scale = std::isfinite(options.scale) && options.scale > 0 ? options.scale : 1.0f;
    const unsigned w = pixel_extent(logicalSize.width * scale), h = pixel_extent(logicalSize.height * scale);
    if (!impl_->resize(w, h, error)) return false;
    auto& p = *impl_;
    const unsigned back = 1 - p.front;
#ifdef CX_GPUI_USE_XFT
    XftResources xft{p.display, p.visual, DefaultColormap(p.display, p.screen)};
#endif
    XSetClipMask(p.display, p.gc, None);
    XSetForeground(p.display, p.gc, rgb_pixel(p.visual, options.background));
    XFillRectangle(p.display, p.buffers[back], p.gc, 0, 0, p.width, p.height);
    std::vector<Clip> clips{{0, 0, p.width, p.height}};
    for (const auto& command : scene.commands()) {
        if (const auto* push = std::get_if<PushClip>(&command)) {
            Rect r = push->bounds;
            Clip parent = clips.back();
            int x = pixel_coord(r.x * scale), y = pixel_coord(r.y * scale);
            unsigned rw = pixel_extent(r.width * scale), rh = pixel_extent(r.height * scale);
            int left = std::max(parent.x, x), top = std::max(parent.y, y);
            int right = static_cast<int>(std::min<long long>(static_cast<long long>(parent.x)+parent.w, static_cast<long long>(x)+rw));
            int bottom = static_cast<int>(std::min<long long>(static_cast<long long>(parent.y)+parent.h, static_cast<long long>(y)+rh));
            clips.push_back({left, top, static_cast<unsigned>(std::max(0, right-left)), static_cast<unsigned>(std::max(0, bottom-top))});
        } else if (std::holds_alternative<PopClip>(command)) {
            if (clips.size() > 1) clips.pop_back();
        } else if (const auto* rect = std::get_if<DrawRect>(&command)) {
            Rect r{rect->bounds.x*scale, rect->bounds.y*scale, rect->bounds.width*scale, rect->bounds.height*scale};
            p.fill_rect(r, rect->color, pixel_extent(rect->radius*scale), clips.back());
        } else if (const auto* text = std::get_if<DrawText>(&command)) {
            XRectangle xr = clip_rectangle(clips.back());
#ifdef CX_GPUI_USE_XFT
            if (text->text.size() > INT_MAX || !valid_utf8(text->text)) {
                error = "invalid or oversized UTF-8 text"; return false;
            }
            const double size = static_cast<double>(text->size) * scale;
            if (!std::isfinite(size) || size <= 0) { error = "invalid Xft font size"; return false; }
            if (text->text.empty() || !xr.width || !xr.height) continue;
            if (!xft.draw) {
                xft.draw = XftDrawCreate(p.display, p.buffers[back], p.visual, xft.colormap);
                if (!xft.draw) { error = "XftDrawCreate failed"; return false; }
            }
            if (!XftDrawSetClipRectangles(xft.draw, 0, 0, &xr, 1)) {
                error = "Xft clip setup failed"; return false;
            }
            xft.font = XftFontOpen(p.display, p.screen, XFT_FAMILY, XftTypeString, "sans",
                                   XFT_PIXEL_SIZE, XftTypeDouble, size, nullptr);
            if (!xft.font) { error = "Xft could not open sans font at requested size"; return false; }
            const auto expand = [](std::uint8_t v) { return static_cast<unsigned short>(v * 257u); };
            XRenderColor rgba{expand(text->color.r), expand(text->color.g),
                              expand(text->color.b), expand(text->color.a)};
            xft.has_color = XftColorAllocValue(p.display, p.visual, xft.colormap, &rgba, &xft.color);
            if (!xft.has_color) { error = "XftColorAllocValue failed"; return false; }
            XftDrawStringUtf8(xft.draw, &xft.color, xft.font,
                pixel_coord(text->position.x*scale), pixel_coord(text->position.y*scale),
                reinterpret_cast<const FcChar8*>(text->text.data()), static_cast<int>(text->text.size()));
            XftColorFree(p.display, p.visual, xft.colormap, &xft.color);
            xft.has_color = false;
            XftFontClose(p.display, xft.font);
            xft.font = nullptr;
#else
            XSetClipRectangles(p.display, p.gc, 0, 0, &xr, 1, Unsorted);
            XSetForeground(p.display, p.gc, rgb_pixel(p.visual, text->color));
            char** missing = nullptr;
            int missing_count = 0;
            char* default_string = nullptr;
            XFontSet font = XCreateFontSet(p.display, "fixed", &missing, &missing_count, &default_string);
            if (missing) XFreeStringList(missing);
            if (!font) { error = "XCreateFontSet failed"; return false; }
            Xutf8DrawString(p.display, p.buffers[back], font, p.gc,
                pixel_coord(text->position.x*scale), pixel_coord(text->position.y*scale),
                text->text.data(), static_cast<int>(std::min<std::size_t>(text->text.size(), INT_MAX)));
            XFreeFontSet(p.display, font);
#endif
        } else if (const auto* draw = std::get_if<DrawImage>(&command)) {
            const Image* image = images.find(draw->image);
            if (!image || image->width == 0 || image->height == 0) continue;
            const unsigned dw = pixel_extent(draw->bounds.width*scale), dh = pixel_extent(draw->bounds.height*scale);
            if (!dw || !dh) continue;
            XImage* xi = XCreateImage(p.display, p.visual, p.depth, ZPixmap, 0, nullptr, dw, dh, 32, 0);
            if (!xi) continue;
            const std::size_t bytes = static_cast<std::size_t>(xi->bytes_per_line)*dh;
            xi->data = static_cast<char*>(std::calloc(bytes, 1));
            if (!xi->data) { xi->data = nullptr; XDestroyImage(xi); continue; }
            const double opacity = std::clamp(std::isfinite(draw->opacity) ? draw->opacity : 0.0f, 0.0f, 1.0f);
            for (unsigned y=0; y<dh; ++y) for (unsigned x=0; x<dw; ++x) {
                const std::size_t sx = std::min<std::size_t>(image->width-1, static_cast<std::size_t>(static_cast<double>(x)*image->width/dw));
                const std::size_t sy = std::min<std::size_t>(image->height-1, static_cast<std::size_t>(static_cast<double>(y)*image->height/dh));
                const std::size_t i = (sy*image->width+sx)*4;
                if (i+3 >= image->rgba.size()) continue;
                Color c{std::to_integer<std::uint8_t>(image->rgba[i]), std::to_integer<std::uint8_t>(image->rgba[i+1]),
                        std::to_integer<std::uint8_t>(image->rgba[i+2]), std::to_integer<std::uint8_t>(image->rgba[i+3])};
                c.r = static_cast<std::uint8_t>(c.r*opacity*c.a/255);
                c.g = static_cast<std::uint8_t>(c.g*opacity*c.a/255);
                c.b = static_cast<std::uint8_t>(c.b*opacity*c.a/255);
                XPutPixel(xi, x, y, rgb_pixel(p.visual, c));
            }
            XRectangle xr = clip_rectangle(clips.back());
            XSetClipRectangles(p.display, p.gc, 0, 0, &xr, 1, Unsorted);
            XPutImage(p.display, p.buffers[back], p.gc, xi, 0, 0,
                      pixel_coord(draw->bounds.x*scale), pixel_coord(draw->bounds.y*scale), dw, dh);
            XDestroyImage(xi);
        }
    }
    XSetClipMask(p.display, p.gc, None);
    XCopyArea(p.display, p.buffers[back], p.drawable, p.gc, 0, 0, p.width, p.height, 0, 0);
    p.front = back; XFlush(p.display); return true;
}

std::string_view Renderer::backend_name() const noexcept { return "x11-software"; }
std::size_t Renderer::resident_image_count() const noexcept { return 0; }
std::optional<RendererResourceState> Renderer::resource_state() const noexcept { return {}; }
bool Renderer::discard_resources(std::string& error) { error="Explicit D2D target discard is unavailable on the X11 software backend"; return false; }

} // namespace cx::gpui
