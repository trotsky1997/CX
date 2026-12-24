#pragma once

#include "window.hpp"
#include "scene.hpp"
#include "image.hpp"

#include <memory>
#include <optional>
#include <cstdint>
#include <string>
#include <string_view>

namespace cx::gpui {

struct RenderOptions {
    Color background{255, 255, 255, 255};
    float scale = 1;
};
struct RendererResourceState {
    std::uint64_t target_generation{},completed_frames{},recovered_frames{};
    std::uint32_t pixel_width{},pixel_height{};
    float scale{1};
    bool target_ready{},suspended{};
};

class Renderer {
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    explicit Renderer(std::unique_ptr<Impl> impl);

public:
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    Renderer(Renderer&&) noexcept;
    Renderer& operator=(Renderer&&) noexcept;
    ~Renderer();

    // The NativeWindow is borrowed and must outlive this renderer. Native
    // creation/render/discard/destruction belong to its UI owner thread.
    static std::unique_ptr<Renderer> open(NativeWindow window, std::string& error);

    // Scene commands are consumed synchronously during this call. If the
    // logical size changes, the backend recreates its render resources or
    // reports the failure through error.
    bool render(const Scene& scene,
                const ImageStore& images,
                Size logicalSize,
                const RenderOptions& options,
                std::string& error);

    // Returns the precise name of the active rendering backend.
    std::string_view backend_name() const noexcept;
    // Backend image allocations kept across frames. D2D/X11 use synchronous
    // image temporaries; GLX retains texture objects until retirement.
    std::size_t resident_image_count() const noexcept;
    // The current native D2D target/frame state. Other current backends return
    // nullopt. Counts refer to actual target creation and complete successful
    // Scene submissions, including a successful EndDraw.
    std::optional<RendererResourceState> resource_state() const noexcept;
    // Releases this backend's disposable native drawing target on its UI
    // thread. D2D recreates it from the next ordinary complete Scene.
    // Unsupported backends return false with an explicit error.
    bool discard_resources(std::string& error);
};

} // namespace cx::gpui
