#include "window_session.hpp"

#include <cmath>
#include <exception>
#include <stdexcept>
#include <utility>
#include <vector>

namespace cx::gpui {

WindowSession::WindowSession(NativeKeySet keys, const ImageStore& images,
                             Builder builder, RenderOptions options)
    : owner_(std::this_thread::get_id()), images_(images), builder_(std::move(builder)),
      options_(options), events_(keys) {}
WindowSession::WindowSession(NativeKeySet keys,const ImageStore& images,
                             WindowViewFrame view,RenderOptions options)
    :owner_(std::this_thread::get_id()),images_(images),view_(std::move(view)),
     options_(options),events_(keys) {
    if(!view_.draw || !view_.input || !view_.needs_frame || !view_.tree || !view_.on_invalidate)
        throw std::invalid_argument("WindowSession requires a complete View frame binding");
    view_.on_invalidate([this] { request_rebuild(); });
}

WindowSession::~WindowSession() {
    // Native resources must never be destroyed on a different thread.
    if (std::this_thread::get_id() != owner_) std::terminate();
    release();
    if(view_.on_invalidate) view_.on_invalidate({});
}

void WindowSession::require_thread() const {
    if (std::this_thread::get_id() != owner_)
        throw std::logic_error("WindowSession must be used on its owning UI thread");
}

bool WindowSession::ready(std::string& error) const {
    error.clear();
    if (std::this_thread::get_id() != owner_) {
        error = "WindowSession must be used on its owning UI thread";
        return false;
    }
    if (!window_ || !renderer_) {
        error = "WindowSession is not open";
        return false;
    }
    return true;
}

void WindowSession::release() noexcept {
    scene_.clear();
    tree_.reset();
    renderer_.reset();
    if (window_) window_->close();
    window_.reset();
    rebuild_ = layout_dirty_ = paint_dirty_ = true;
    scene_ready_ = false;
}

bool WindowSession::open(const WindowOptions& options, std::string& error) {
    error.clear();
    if (std::this_thread::get_id() != owner_) {
        error = "WindowSession must be opened on its owning UI thread";
        return false;
    }
    if (window_) { error = "WindowSession is already open"; return false; }
    if (!builder_ && !view_.draw) { error = "WindowSession requires a builder or View"; return false; }
    if (!options.width || !options.height) { error = "Window dimensions must be positive"; return false; }
    if (!std::isfinite(options_.scale) || options_.scale <= 0) {
        error = "Render scale must be finite and positive";
        return false;
    }
    try {
        window_ = Window::open(options, error);
        if (!window_) {
            if (error.empty()) error = "Window open failed";
            return false;
        }
        renderer_ = Renderer::open(window_->native(), error);
        if (!renderer_) {
            if (error.empty()) error = "Renderer open failed";
            release();
            return false;
        }
        events_.reset(options.width, options.height);
        rebuild_ = layout_dirty_ = paint_dirty_ = true;
        scene_ready_ = false;
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
    } catch (...) {
        error = "WindowSession open failed";
    }
    release();
    return false;
}

void WindowSession::process(const WindowEvent& event) {
    const auto input = events_.consume(event);
    switch (event.kind) {
    case WindowEventKind::close:
        return;
    case WindowEventKind::resize:
        options_.scale=events_.scale();
        layout_dirty_ = paint_dirty_ = true;
        scene_ready_ = false;
        return;
    case WindowEventKind::dpi:
        options_.scale = events_.scale();
        layout_dirty_ = paint_dirty_ = true;
        scene_ready_ = false;
        return;
    case WindowEventKind::blur:
        if(view_.blur) view_.blur();
        if (tree_) {
            tree_->cancel_pointer();
            tree_->blur();
        }
        paint_dirty_ = true;
        scene_ready_ = false;
        return;
    case WindowEventKind::focus:
    case WindowEventKind::redraw:
        paint_dirty_ = true;
        scene_ready_ = false;
        return;
    default:
        if (input && (tree_ || view_.input)) {
            const auto filtered=before_input_?before_input_(*input):DispatchResult{};
            if(!filtered.handled) {
                if(view_.input) (void)view_.input(*input);
                else (void)tree_->dispatch(*input);
            }
            paint_dirty_ = true;
            scene_ready_ = false;
        }
        return;
    }
}

bool WindowSession::poll(std::string& error) {
    if (!ready(error)) return false;
    try {
        std::vector<WindowEvent> events;
        if (!window_->poll(events, error)) {
            if (error.empty()) error = "Window poll failed";
            return false;
        }
        for (const auto& event : events) {
            process(event);
            if (events_.closed()) break;
        }
        if (window_->closed() && !events_.closed()) {
            WindowEvent event{};
            event.kind = WindowEventKind::close;
            (void)events_.consume(event);
        }
        if (events_.closed()) release();
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
    } catch (...) {
        error = "Window event dispatch failed";
    }
    return false;
}

bool WindowSession::layout(std::string& error) {
    if (!ready(error)) return false;
    const auto extent = events_.size();
    if (extent.width <= 0 || extent.height <= 0) return true;
    try {
        if(view_.draw) {
            if(rebuild_ || layout_dirty_ || view_.needs_frame()) paint_dirty_=true;
            rebuild_=false; layout_dirty_=false;
            return true;
        }
        if (rebuild_ || !tree_) {
            const auto interaction = tree_ ? tree_->interaction() : ElementTree::InteractionState{};
            auto candidate = std::make_unique<ElementTree>(builder_());
            candidate->arrange({0, 0, extent.width, extent.height});
            candidate->restore_interaction(interaction);
            tree_ = std::move(candidate);
            rebuild_ = false;
            layout_dirty_ = false;
            paint_dirty_ = true;
            scene_ready_ = false;
        } else if (layout_dirty_) {
            tree_->arrange({0, 0, extent.width, extent.height});
            layout_dirty_ = false;
            paint_dirty_ = true;
            scene_ready_ = false;
        }
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
    } catch (...) {
        error = "Window layout failed";
    }
    return false;
}

bool WindowSession::paint(std::string& error) {
    if (!ready(error)) return false;
    const auto extent = events_.size();
    if (extent.width <= 0 || extent.height <= 0) return true;
    if(view_.draw) {
        if(!paint_dirty_ && !view_.needs_frame() && scene_ready_) return true;
        scene_ready_=false;
        try {
            Scene candidate;
            if(!view_.draw(candidate,{0,0,extent.width,extent.height},error)) return false;
            scene_=std::move(candidate); paint_dirty_=false; scene_ready_=true;
            if(after_frame_ && !view_.needs_frame() && !after_frame_(*this,error)) return false;
            return true;
        } catch(const std::exception& exception) { error=exception.what(); return false; }
    }
    if (!tree_ || rebuild_ || layout_dirty_) {
        error = "Layout must complete before painting";
        return false;
    }
    if (!paint_dirty_ && !tree_->paint_dirty() && scene_ready_) return true;
    scene_ready_ = false;
    try {
        scene_.clear();
        if (!tree_->paint(scene_, error)) return false;
        tree_->acknowledge_paint();
        paint_dirty_ = false;
        scene_ready_ = true;
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
    } catch (...) {
        error = "Window paint failed";
    }
    return false;
}

bool WindowSession::present(std::string& error) {
    if (!ready(error)) return false;
    const auto extent = events_.size();
    if (extent.width <= 0 || extent.height <= 0) return true;
    if (!scene_ready_ || rebuild_ || layout_dirty_ || paint_dirty_) {
        error = "A complete painted scene is required before presentation";
        return false;
    }
    try {
        if (!renderer_->render(scene_, images_, extent, options_, error)) {
            if (error.empty()) error = "Renderer submission failed";
            return false;
        }
        scene_ready_ = false;
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
    } catch (...) {
        error = "Window presentation failed";
    }
    return false;
}

bool WindowSession::step(std::string& error) {
    try {
        if(dispatcher_) (void)dispatcher_->run_pending(maximum_jobs_);
    } catch(const std::exception& exception) { error=exception.what(); return false; }
    if (!poll(error)) return false;
    if (!is_open() || !needs_frame()) return true;
    return layout(error) && paint(error) && present(error);
}

void WindowSession::request_rebuild() {
    require_thread();
    rebuild_ = layout_dirty_ = paint_dirty_ = true;
    scene_ready_ = false;
    if (window_) window_->request_redraw();
}

void WindowSession::request_redraw() {
    require_thread();
    paint_dirty_ = true;
    scene_ready_ = false;
    if (window_) window_->request_redraw();
}

void WindowSession::close() {
    require_thread();
    WindowEvent event{};
    event.kind = WindowEventKind::close;
    (void)events_.consume(event);
    release();
}

bool WindowSession::is_open() const noexcept { return window_ && renderer_; }

bool WindowSession::needs_frame() const noexcept {
    const auto extent = events_.size();
    return is_open() && extent.width > 0 && extent.height > 0 &&
           (rebuild_ || layout_dirty_ || paint_dirty_ || scene_ready_ || (tree_ && tree_->paint_dirty()) ||
            (view_.needs_frame && view_.needs_frame()));
}
void WindowSession::dispatcher(Dispatcher& dispatcher,std::size_t maximum_jobs) {
    require_thread();
    if(!dispatcher.is_owner() || !maximum_jobs) throw std::invalid_argument("Session dispatcher requires its UI owner and a positive job budget");
    dispatcher_=&dispatcher; maximum_jobs_=maximum_jobs;
}
void WindowSession::before_input(std::function<DispatchResult(const InputEvent&)> callback) {
    require_thread(); before_input_=std::move(callback);
}
void WindowSession::after_frame(std::function<bool(WindowSession&,std::string&)> callback) {
    require_thread(); after_frame_=std::move(callback);
}
NativeWindow WindowSession::native() const {
    require_thread(); return window_?window_->native():NativeWindow{};
}
bool WindowSession::set_accessibility(const AccessibilityTree& tree,AccessibilityActionCallback callback) {
    require_thread(); return window_ && window_->set_accessibility(tree,std::move(callback));
}
void WindowSession::clear_accessibility() {
    require_thread(); if(window_) window_->clear_accessibility();
}

} // namespace cx::gpui
