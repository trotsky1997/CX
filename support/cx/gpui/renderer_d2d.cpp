#define NOMINMAX
#include "renderer.hpp"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace cx::gpui {
namespace {
template<class T> struct Release {
    void operator()(T* p) const noexcept { if (p) p->Release(); }
};
template<class T> using Com = std::unique_ptr<T, Release<T>>;

std::string hr_error(const char* what, HRESULT hr) {
    return std::string(what) + " (HRESULT " + std::to_string(static_cast<unsigned long>(hr)) + ")";
}
D2D1_COLOR_F d2d_color(Color c) {
    constexpr float k = 1.0f / 255.0f;
    return D2D1::ColorF(c.r * k, c.g * k, c.b * k, c.a * k);
}
bool valid_rect(Rect r) {
    return std::isfinite(r.x) && std::isfinite(r.y) &&
           std::isfinite(r.width) && std::isfinite(r.height) &&
           r.width >= 0 && r.height >= 0;
}
D2D1_RECT_F d2d_rect(Rect r, float scale) {
    return D2D1::RectF(r.x * scale, r.y * scale,
                       (r.x + r.width) * scale, (r.y + r.height) * scale);
}
struct DrawScope {
    ID2D1RenderTarget* target;
    int clips{};
    bool active{true};
    explicit DrawScope(ID2D1RenderTarget* target):target(target) { target->BeginDraw(); }
    DrawScope(const DrawScope&)=delete;
    DrawScope& operator=(const DrawScope&)=delete;
    ~DrawScope() { if(active) (void)finish(); }
    void push(Rect bounds,float scale) {
        target->PushAxisAlignedClip(d2d_rect(bounds,scale),D2D1_ANTIALIAS_MODE_PER_PRIMITIVE); ++clips;
    }
    void pop() noexcept {
        if(clips>0) { target->PopAxisAlignedClip(); --clips; }
    }
    HRESULT finish() noexcept {
        while(clips) pop();
        active=false; return target->EndDraw();
    }
};
}

struct Renderer::Impl {
    HWND hwnd{};
    Com<ID2D1Factory> factory;
    Com<IDWriteFactory> write_factory;
    Com<ID2D1HwndRenderTarget> target;
    DWORD thread{};
    RendererResourceState resources;

    HRESULT ensure_target(UINT width,UINT height,std::string& error) {
        if (!target) {
            ID2D1HwndRenderTarget* raw = nullptr;
            HRESULT hr = factory->CreateHwndRenderTarget(
                D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                    D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN,D2D1_ALPHA_MODE_UNKNOWN),96.0F,96.0F),
                D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(width,height)), &raw);
            Com<ID2D1HwndRenderTarget> candidate(raw);
            if (FAILED(hr)) { error = hr_error("CreateHwndRenderTarget failed", hr); return hr; }
            target=std::move(candidate);
            resources.pixel_width=width; resources.pixel_height=height;
            if(++resources.target_generation==0) ++resources.target_generation;
        }
        return S_OK;
    }
    void discard() noexcept {
        target.reset(); resources.pixel_width=0; resources.pixel_height=0;
    }
    HRESULT resize(Size size, float scale, std::string& error) {
        const double w = std::ceil(static_cast<double>(size.width) * scale);
        const double h = std::ceil(static_cast<double>(size.height) * scale);
        if (!std::isfinite(w) || !std::isfinite(h) || w < 0 || h < 0 ||
            w > std::numeric_limits<UINT>::max() || h > std::numeric_limits<UINT>::max()) {
            error = "invalid logical render size"; return E_INVALIDARG;
        }
        resources.suspended=w==0 || h==0;
        if(resources.suspended) return S_OK;
        const auto created=ensure_target(static_cast<UINT>(w),static_cast<UINT>(h),error);
        if(FAILED(created)) return created;
        const HRESULT hr = target->Resize(D2D1::SizeU(static_cast<UINT>(w), static_cast<UINT>(h)));
        if (FAILED(hr)) {
            error = hr_error("render target resize failed", hr); return hr;
        }
        resources.pixel_width=static_cast<UINT>(w); resources.pixel_height=static_cast<UINT>(h);
        resources.scale=scale;
        return S_OK;
    }
};

Renderer::Renderer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Renderer::Renderer(Renderer&&) noexcept = default;
Renderer& Renderer::operator=(Renderer&&) noexcept = default;
Renderer::~Renderer() = default;

std::unique_ptr<Renderer> Renderer::open(NativeWindow window, std::string& error) {
    error.clear();
    HWND hwnd = reinterpret_cast<HWND>(window.handle);
    if (!hwnd || !IsWindow(hwnd)) { error = "invalid NativeWindow"; return {}; }
    const auto thread=GetWindowThreadProcessId(hwnd,nullptr);
    if(thread!=GetCurrentThreadId()) { error="renderer requires the window's UI thread"; return {}; }
    auto impl = std::make_unique<Impl>();
    impl->hwnd = hwnd;
    impl->thread=thread;
    ID2D1Factory* d2d = nullptr;
    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d);
    if (FAILED(hr)) { error = hr_error("D2D1CreateFactory failed", hr); return {}; }
    impl->factory.reset(d2d);
    IDWriteFactory* dw = nullptr;
    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                             reinterpret_cast<IUnknown**>(&dw));
    if (FAILED(hr)) { error = hr_error("DWriteCreateFactory failed", hr); return {}; }
    impl->write_factory.reset(dw);
    return std::unique_ptr<Renderer>(new Renderer(std::move(impl)));
}

bool Renderer::render(const Scene& scene, const ImageStore& images, Size logicalSize,
                      const RenderOptions& options, std::string& error) {
    error.clear();
    if (!impl_ || !impl_->hwnd) { error = "renderer is not open"; return false; }
    if(impl_->thread!=GetCurrentThreadId() || !IsWindow(impl_->hwnd)) {
        error="renderer requires its live native window and owning UI thread"; return false;
    }
    if(scene.owned_image_store() && scene.owned_image_store()!=&images) {
        error="scene owns images from another ImageStore"; return false;
    }
    const float scale = options.scale;
    if (!std::isfinite(scale) || scale <= 0 || !std::isfinite(logicalSize.width) ||
        !std::isfinite(logicalSize.height) || logicalSize.width < 0 || logicalSize.height < 0) {
        error = "invalid render size or scale"; return false;
    }
    if (!scene.complete()) { error = "scene has unclosed clip"; return false; }
    int depth = 0;
    for (const auto& cmd : scene.commands()) {
        if (const auto* c = std::get_if<PushClip>(&cmd)) {
            if (!valid_rect(c->bounds)) { error = "invalid clip bounds"; return false; }
            ++depth;
        } else if (std::holds_alternative<PopClip>(cmd)) {
            if (--depth < 0) { error = "scene has unmatched clip pop"; return false; }
        } else if (const auto* r = std::get_if<DrawRect>(&cmd)) {
            if (!valid_rect(r->bounds) || !std::isfinite(r->radius) || r->radius < 0) {
                error = "invalid rectangle"; return false;
            }
        } else if (const auto* t = std::get_if<SceneTextCommand>(&cmd)) {
            if (!std::isfinite(t->position.x) || !std::isfinite(t->position.y) ||
                !std::isfinite(t->size) || t->size <= 0) { error = "invalid text"; return false; }
        } else if (const auto* d = std::get_if<DrawImage>(&cmd)) {
            if (!valid_rect(d->bounds) || !std::isfinite(d->opacity) || d->opacity < 0 || d->opacity > 1) {
                error = "invalid image command"; return false;
            }
            const Image* image = images.find(d->image);
            if (!image || image->width == 0 || image->height == 0 ||
                static_cast<std::uint64_t>(image->width) * image->height >
                    std::numeric_limits<std::size_t>::max() / 4 ||
                image->rgba.size() != static_cast<std::size_t>(image->width) * image->height * 4) {
                error = "missing or invalid image"; return false;
            }
        }
    }
    if (depth != 0) { error = "scene has unclosed clip"; return false; }
    try {
    bool recovered=false;
    for(unsigned attempt=0;attempt<2;++attempt) {
    const auto resized=impl_->resize(logicalSize,scale,error);
    if(FAILED(resized)) {
        if(resized==D2DERR_RECREATE_TARGET) {
            impl_->discard();
            if(!attempt) { recovered=true; error.clear(); continue; }
        }
        return false;
    }
    if(impl_->resources.suspended) return true;
    auto* rt = impl_->target.get();
    DrawScope drawing(rt);
    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    rt->Clear(d2d_color(options.background));
    bool ok = true;
    HRESULT native_failure=S_OK;
    for (const auto& cmd : scene.commands()) {
        if (const auto* r = std::get_if<DrawRect>(&cmd)) {
            Com<ID2D1SolidColorBrush> brush;
            ID2D1SolidColorBrush* raw = nullptr;
            HRESULT hr = rt->CreateSolidColorBrush(d2d_color(r->color), &raw);
            if (FAILED(hr)) { error = hr_error("CreateSolidColorBrush failed", hr); native_failure=hr; ok = false; break; }
            brush.reset(raw);
            auto box = d2d_rect(r->bounds, scale);
            if (r->radius == 0) rt->FillRectangle(box, brush.get());
            else rt->FillRoundedRectangle(D2D1::RoundedRect(box, r->radius * scale, r->radius * scale), brush.get());
        } else if (const auto* t = std::get_if<SceneTextCommand>(&cmd)) {
            int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, t->text.data(),
                                               static_cast<int>(t->text.size()), nullptr, 0);
            if (needed < 0 || (needed == 0 && !t->text.empty())) { error = "invalid UTF-8 text"; ok = false; break; }
            std::wstring text(static_cast<std::size_t>(needed), L'\0');
            if (needed && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, t->text.data(),
                                               static_cast<int>(t->text.size()), text.data(), needed) != needed) {
                error = "UTF-8 conversion failed"; ok = false; break;
            }
            IDWriteTextFormat* format_raw = nullptr;
            HRESULT hr = impl_->write_factory->CreateTextFormat(L"Segoe UI", nullptr,
                DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                t->size * scale, L"en-us", &format_raw);
            if (FAILED(hr)) { error = hr_error("CreateTextFormat failed", hr); native_failure=hr; ok = false; break; }
            Com<IDWriteTextFormat> format(format_raw);
            hr=format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            if(FAILED(hr)) { error=hr_error("SetWordWrapping failed",hr); native_failure=hr; ok=false; break; }
            IDWriteTextLayout* layout_raw=nullptr;
            hr=impl_->write_factory->CreateTextLayout(text.data(),static_cast<UINT32>(text.size()),format.get(),
                std::max(1.0F,logicalSize.width*scale),std::max(1.0F,logicalSize.height*scale),&layout_raw);
            if(FAILED(hr)) { error=hr_error("CreateTextLayout failed",hr); native_failure=hr; ok=false; break; }
            Com<IDWriteTextLayout> layout(layout_raw);
            ID2D1SolidColorBrush* brush_raw = nullptr;
            hr = rt->CreateSolidColorBrush(d2d_color(t->color), &brush_raw);
            if (FAILED(hr)) { error = hr_error("CreateSolidColorBrush failed", hr); native_failure=hr; ok = false; break; }
            Com<ID2D1SolidColorBrush> brush(brush_raw);
            rt->DrawTextLayout(D2D1::Point2F(t->position.x*scale,t->position.y*scale),layout.get(),brush.get());
        } else if (const auto* d = std::get_if<DrawImage>(&cmd)) {
            const Image& image = *images.find(d->image);
            const std::size_t stride = static_cast<std::size_t>(image.width) * 4;
            std::vector<std::uint8_t> bgra(image.rgba.size());
            for (std::size_t i = 0; i < bgra.size(); i += 4) {
                const auto r = std::to_integer<std::uint8_t>(image.rgba[i]);
                const auto g = std::to_integer<std::uint8_t>(image.rgba[i + 1]);
                const auto b = std::to_integer<std::uint8_t>(image.rgba[i + 2]);
                const auto a = std::to_integer<std::uint8_t>(image.rgba[i + 3]);
                bgra[i] = static_cast<std::uint8_t>((b * a + 127) / 255);
                bgra[i + 1] = static_cast<std::uint8_t>((g * a + 127) / 255);
                bgra[i + 2] = static_cast<std::uint8_t>((r * a + 127) / 255);
                bgra[i + 3] = a;
            }
            ID2D1Bitmap* bitmap_raw = nullptr;
            HRESULT hr = rt->CreateBitmap(D2D1::SizeU(image.width, image.height), bgra.data(),
                static_cast<UINT32>(stride), D2D1::BitmapProperties(D2D1::PixelFormat(
                    DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),96.0F,96.0F), &bitmap_raw);
            if (FAILED(hr)) { error = hr_error("CreateBitmap failed", hr); native_failure=hr; ok = false; break; }
            Com<ID2D1Bitmap> bitmap(bitmap_raw);
            rt->DrawBitmap(bitmap.get(), d2d_rect(d->bounds, scale), d->opacity);
        } else if (const auto* c = std::get_if<PushClip>(&cmd)) {
            drawing.push(c->bounds,scale);
        } else if (std::holds_alternative<PopClip>(cmd)) {
            drawing.pop();
        }
    }
    const HRESULT hr = drawing.finish();
    if (hr == D2DERR_RECREATE_TARGET || native_failure==D2DERR_RECREATE_TARGET) {
        impl_->discard();
        if(!attempt && (ok || FAILED(native_failure))) { recovered=true; error.clear(); continue; }
        if (ok) error = "D2D target remained unavailable after one complete frame retry";
        return false;
    }
    if (FAILED(hr)) { if (ok) error = hr_error("EndDraw failed", hr); return false; }
    if(!ok) return false;
    ++impl_->resources.completed_frames;
    if(recovered) ++impl_->resources.recovered_frames;
    return true;
    }
    } catch(const std::exception& exception) { error=exception.what(); return false; }
    error="D2D could not complete its bounded target recovery"; return false;
}

std::string_view Renderer::backend_name() const noexcept { return "Direct2D/DirectWrite"; }
std::size_t Renderer::resident_image_count() const noexcept { return 0; }
std::optional<RendererResourceState> Renderer::resource_state() const noexcept {
    if(!impl_) return {};
    auto state=impl_->resources; state.target_ready=bool(impl_->target); return state;
}
bool Renderer::discard_resources(std::string& error) {
    error.clear();
    if(!impl_ || !impl_->hwnd || !IsWindow(impl_->hwnd) || impl_->thread!=GetCurrentThreadId()) {
        error="D2D resource discard requires the live native window's UI thread"; return false;
    }
    impl_->discard(); return true;
}

} // namespace cx::gpui
