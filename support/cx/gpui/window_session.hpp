#pragma once

#include "element_tree.hpp"
#include "platform_events.hpp"
#include "renderer.hpp"
#include "view_context.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace cx::gpui {
// The borrowed View and its image store outlive the session. The View keeps
// its real tree, routing, Context ownership and transactional draw behavior.
struct WindowViewFrame {
    std::function<bool(Scene&,Rect,std::string&)> draw;
    std::function<DispatchResult(const InputEvent&)> input;
    std::function<void()> blur;
    std::function<bool()> needs_frame;
    std::function<const ElementTree*()> tree;
    std::function<void(std::function<void()>)> on_invalidate;
};
template<class Model> WindowViewFrame window_session_view(View<Model>& view) {
    return {
        [&view](Scene& scene,Rect bounds,std::string& error) { return view.draw(scene,bounds,error); },
        [&view](const InputEvent& event) { return view.dispatch(event); },
        [&view] { view.cancel_pointer(); view.blur(); },
        [&view] { return view.needs_frame(); },
        [&view] { return view.tree(); },
        [&view](std::function<void()> wake) { view.on_invalidate(std::move(wake)); }
    };
}

// Window-level state and native input conversion. Also usable without a window.
class WindowSessionEvents {
public:
    explicit WindowSessionEvents(NativeKeySet keys);
    void reset(std::uint32_t width, std::uint32_t height);
    [[nodiscard]] std::optional<InputEvent> consume(const WindowEvent& event);
    [[nodiscard]] Size size() const noexcept { return size_; }
    [[nodiscard]] float scale() const noexcept { return scale_; }
    [[nodiscard]] bool focused() const noexcept { return focused_; }
    [[nodiscard]] bool closed() const noexcept { return closed_; }
private:
    PlatformEventAdapter adapter_;
    Size size_{};
    float scale_{1};
    bool focused_{};
    bool closed_{};
};

// Construct, open, drive and destroy on the same UI thread. The image store
// must outlive the session. The builder captures or otherwise accesses the
// application's persistent view state and returns a fresh element root.
class WindowSession final {
public:
    using Builder = std::function<Element()>;

    WindowSession(NativeKeySet keys, const ImageStore& images, Builder builder,
                  RenderOptions options = {});
    WindowSession(NativeKeySet keys,const ImageStore& images,WindowViewFrame,
                  RenderOptions options={});
    ~WindowSession();
    WindowSession(const WindowSession&) = delete;
    WindowSession& operator=(const WindowSession&) = delete;
    WindowSession(WindowSession&&) = delete;
    WindowSession& operator=(WindowSession&&) = delete;

    [[nodiscard]] bool open(const WindowOptions& options, std::string& error);
    // Nonblocking. Dispatches all events returned by Window::poll.
    [[nodiscard]] bool poll(std::string& error);
    // Rebuild if requested, then arrange for the current logical client size.
    [[nodiscard]] bool layout(std::string& error);
    // Build a complete scene from the arranged tree.
    [[nodiscard]] bool paint(std::string& error);
    // Submit the painted scene synchronously to the native renderer.
    [[nodiscard]] bool present(std::string& error);
    // Convenience for the ordinary poll/layout/paint/present loop.
    [[nodiscard]] bool step(std::string& error);

    void request_rebuild();
    void request_redraw();
    void close();
    [[nodiscard]] bool is_open() const noexcept;
    [[nodiscard]] bool closed() const noexcept { return events_.closed(); }
    [[nodiscard]] bool focused() const noexcept { return events_.focused(); }
    [[nodiscard]] Size size() const noexcept { return events_.size(); }
    [[nodiscard]] float scale() const noexcept { return events_.scale(); }
    [[nodiscard]] bool needs_frame() const noexcept;
    void dispatcher(Dispatcher&,std::size_t maximum_jobs=64);
    void before_input(std::function<DispatchResult(const InputEvent&)> callback);
    void after_frame(std::function<bool(WindowSession&,std::string&)> callback);
    [[nodiscard]] const ElementTree* tree() const noexcept { return view_.tree?view_.tree():tree_.get(); }
    [[nodiscard]] NativeWindow native() const;
    bool set_accessibility(const AccessibilityTree&,AccessibilityActionCallback);
    void clear_accessibility();
    [[nodiscard]] const Scene& scene() const noexcept { return scene_; }

private:
    void require_thread() const;
    void release() noexcept;
    void process(const WindowEvent& event);
    [[nodiscard]] bool ready(std::string& error) const;

    const std::thread::id owner_;
    const ImageStore& images_;
    Builder builder_;
    WindowViewFrame view_;
    Dispatcher* dispatcher_{};
    std::size_t maximum_jobs_{64};
    std::function<DispatchResult(const InputEvent&)> before_input_;
    std::function<bool(WindowSession&,std::string&)> after_frame_;
    RenderOptions options_;
    WindowSessionEvents events_;
    // Destruction must release the renderer before its borrowed native window.
    std::unique_ptr<Window> window_;
    std::unique_ptr<Renderer> renderer_;
    std::unique_ptr<ElementTree> tree_;
    Scene scene_;
    bool rebuild_{true};
    bool layout_dirty_{true};
    bool paint_dirty_{true};
    bool scene_ready_{};
};

} // namespace cx::gpui
