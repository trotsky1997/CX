#pragma once
#include "element_tree.hpp"
#include "element_accessibility.hpp"
#include "dispatcher.hpp"
#include <concepts>
#include <cstdint>
#include <functional>
#include <memory>
#include <thread>
#include <type_traits>

namespace cx::gpui {
namespace view_detail {
template<class T> struct Storage {
    template<class... Arguments> explicit Storage(Arguments&&... arguments)
        : model(std::forward<Arguments>(arguments)...), owner(std::this_thread::get_id()) {}
    void require_owner() const {
        if (!alive) throw std::logic_error("view context has expired");
        if (owner != std::this_thread::get_id()) throw std::logic_error("view context must run on its UI owner thread");
    }
    void notify() {
        require_owner();
        if (++generation == 0) ++generation;
        if (wake) wake();
    }
    T model;
    std::thread::id owner;
    std::uint64_t generation{1};
    bool alive{true}, focus_pending{};
    std::uint64_t focus_revision{};
    std::string focus_request;
    std::function<void()> wake;
};
struct BusyGuard {
    explicit BusyGuard(bool& value) : value(value) {
        if (value) throw std::logic_error("reentrant view render or event dispatch");
        value = true;
    }
    ~BusyGuard() { value = false; }
    bool& value;
};
struct EventLease { EventContext* event; };
}

template<class T> class View;
class ViewAccessibilitySnapshot {
public:
    ViewAccessibilitySnapshot(const ViewAccessibilitySnapshot&)=default;
    ViewAccessibilitySnapshot(ViewAccessibilitySnapshot&&)=default;
    ViewAccessibilitySnapshot& operator=(const ViewAccessibilitySnapshot&)=default;
    ViewAccessibilitySnapshot& operator=(ViewAccessibilitySnapshot&&)=default;
    [[nodiscard]] const AccessibilityTree& tree() const noexcept { return elements_.tree; }
    [[nodiscard]] const ElementAccessibilitySnapshot& elements() const noexcept { return elements_; }
private:
    ViewAccessibilitySnapshot()=default;
    template<class> friend class View;
    ElementAccessibilitySnapshot elements_;
    std::weak_ptr<const void> owner_;
    std::uint64_t frame_{};
};

template<class T>
class Context {
public:
    [[nodiscard]] bool expired() const noexcept { return storage_.expired(); }
    // State mutations alone do not rebuild the tree. The caller explicitly
    // notifies after a mutation that changes rendered content.
    void notify() const { lock()->notify(); }
    void request_focus(std::string id) const {
        auto value = lock(); value->focus_request = std::move(id); value->focus_pending = true; ++value->focus_revision;
        if (value->wake) value->wake();
    }
    void stop_propagation() const { (void)lock(); if (const auto lease = event_.lock()) lease->event->stop_propagation(); }
    void propagate() const { (void)lock(); if (const auto lease = event_.lock()) lease->event->propagate(); }
    void prevent_default() const { (void)lock(); if (const auto lease = event_.lock()) lease->event->prevent_default(); }
    [[nodiscard]] DispatchPhase phase() const {
        (void)lock();
        const auto lease = event_.lock(); return lease ? lease->event->phase() : DispatchPhase::bubble;
    }
    template<class Function> auto listener(Function callback) const {
        const auto weak = storage_;
        return [weak, callback = std::move(callback)](const auto& event, EventContext& routing) mutable {
            const auto storage = weak.lock(); if (!storage || !storage->alive) return;
            storage->require_owner();
            const auto lease = std::make_shared<view_detail::EventLease>(view_detail::EventLease{&routing});
            Context context(storage,lease);
            std::invoke(callback,storage->model,event,context);
        };
    }
    template<class Function> bool post(Dispatcher& dispatcher, Function callback) const {
        const auto weak = storage_;
        return dispatcher.post([weak,callback = std::move(callback)]() mutable {
            const auto storage = weak.lock(); if (!storage || !storage->alive) return;
            storage->require_owner(); Context context(storage);
            std::invoke(callback,storage->model,context);
        });
    }
private:
    friend class View<T>;
    explicit Context(const std::shared_ptr<view_detail::Storage<T>>& storage,
                     std::weak_ptr<view_detail::EventLease> event = {})
        : storage_(storage), event_(event) {}
    std::shared_ptr<view_detail::Storage<T>> lock() const {
        auto storage = storage_.lock();
        if (!storage) throw std::logic_error("view context has expired");
        storage->require_owner(); return storage;
    }
    std::weak_ptr<view_detail::Storage<T>> storage_;
    std::weak_ptr<view_detail::EventLease> event_;
};

template<class T>
concept Render = requires(T& value, Context<T>& context) {
    { value.render(context) } -> std::convertible_to<Element>;
};
template<class T>
concept RenderOnce = requires(T&& value) {
    { std::forward<T>(value).render() } -> std::convertible_to<Element>;
};
template<RenderOnce T> [[nodiscard]] Element render_once(T&& component) {
    return std::forward<T>(component).render();
}

template<class T>
class View {
public:
    explicit View(T model) : storage_(std::make_shared<view_detail::Storage<T>>(std::move(model))) {
        static_assert(Render<T>, "View model must implement Element render(Context<Model>&)");
    }
    template<class... Arguments> explicit View(std::in_place_t, Arguments&&... arguments)
        : storage_(std::make_shared<view_detail::Storage<T>>(std::forward<Arguments>(arguments)...)) {
        static_assert(Render<T>, "View model must implement Element render(Context<Model>&)");
    }
    ~View() {
        // Focus observers release target-local state such as IME preedit.
        // User callback exceptions cannot escape a view destructor.
        storage_->wake = {};
        try { if(tree_) tree_->blur(); } catch(...) {}
        storage_->alive = false; storage_->wake = {};
    }
    View(const View&) = delete;
    View& operator=(const View&) = delete;
    View(View&&) = delete;
    View& operator=(View&&) = delete;
    [[nodiscard]] const T& model() const { storage_->require_owner(); return storage_->model; }
    [[nodiscard]] Context<T> context() const { storage_->require_owner(); return Context<T>(storage_); }
    template<class Function> void update(Function callback) {
        storage_->require_owner(); view_detail::BusyGuard guard(busy_); Context<T> context(storage_);
        if constexpr (std::is_invocable_v<Function,T&,Context<T>&>) std::invoke(callback,storage_->model,context);
        else std::invoke(callback,storage_->model);
    }
    void on_invalidate(std::function<void()> wake) { storage_->require_owner(); storage_->wake = std::move(wake); }
    [[nodiscard]] bool needs_frame() const {
        storage_->require_owner();
        return !tree_ || storage_->generation != rendered_generation_ || storage_->focus_pending || tree_->paint_dirty();
    }
    [[nodiscard]] std::uint64_t render_count() const noexcept { return render_count_; }
    [[nodiscard]] const ElementTree* tree() const noexcept { return tree_.get(); }
    void bind_keys(std::vector<KeyBinding> bindings) {
        storage_->require_owner(); bindings_ = std::move(bindings);
        if (tree_) tree_->bind_keys(bindings_);
    }
    void on_action(std::string name, ActionListener listener) {
        storage_->require_owner(); globals_.emplace_back(std::move(name),std::move(listener));
        if (tree_) tree_->on_global_action(globals_.back().first,globals_.back().second);
    }
    [[nodiscard]] bool focus(std::string_view id) { storage_->require_owner(); return tree_ && tree_->focus(id); }
    void blur() { storage_->require_owner(); if(tree_) tree_->blur(); }
    bool push_focus_scope(std::vector<std::string> order,std::string_view initial={}) {
        storage_->require_owner(); if(!tree_)return false; tree_->push_focus_scope(std::move(order),initial); return true;
    }
    bool pop_focus_scope() {storage_->require_owner(); return tree_ && tree_->pop_focus_scope();}
    void cancel_pointer() { storage_->require_owner(); if (tree_) tree_->cancel_pointer(); }
    [[nodiscard]] DispatchResult dispatch(const InputEvent& event) {
        storage_->require_owner(); view_detail::BusyGuard guard(busy_);
        return tree_ ? tree_->dispatch(event) : DispatchResult{};
    }
    [[nodiscard]] DispatchResult dispatch_action(const Action& action) {
        storage_->require_owner(); view_detail::BusyGuard guard(busy_);
        return tree_ ? tree_->dispatch_action(action) : DispatchResult{};
    }
    // Export the already-built frame, without invoking Model::render again.
    [[nodiscard]] ViewAccessibilitySnapshot accessibility_snapshot(const ElementAccessibilityMetadataLookup& metadata) {
        storage_->require_owner(); view_detail::BusyGuard guard(busy_);
        if(needs_frame()) throw std::logic_error("accessibility snapshot requires a settled drawn frame");
        ViewAccessibilitySnapshot result;
        result.elements_=build_element_accessibility(*tree_,metadata);
        result.owner_=storage_; result.frame_=frame_revision_;
        return result;
    }
    [[nodiscard]] AccessibilityActionResult dispatch_accessibility(
        const ViewAccessibilitySnapshot& snapshot,const AccessibilityAction& action,
        const ElementAccessibilityActionFactory& factory={}) {
        storage_->require_owner(); view_detail::BusyGuard guard(busy_);
        const auto owner=snapshot.owner_.lock();
        if(!owner || owner.get()!=static_cast<const void*>(storage_.get()) ||
           snapshot.frame_!=frame_revision_ || needs_frame()) {
            const auto id=std::visit([](const auto& request) { return request.node_id; },action);
            return AccessibilityActionError{AccessibilityActionErrorCode::StaleSnapshot,id,
                "Accessibility action requires this view's current drawn frame"};
        }
        return dispatch_element_accessibility_action(*tree_,snapshot.elements_,action,factory);
    }
    // The weak owner is examined before the captured View pointer is used.
    // Native providers may retain this callback after a window/view closes.
    [[nodiscard]] AccessibilityActionCallback accessibility_callback(
        ViewAccessibilitySnapshot snapshot,ElementAccessibilityActionFactory factory={}) {
        storage_->require_owner();
        return [self=this,weak=std::weak_ptr<view_detail::Storage<T>>(storage_),
                snapshot=std::move(snapshot),factory=std::move(factory)](
            const AccessibilityNode&,const AccessibilityAction& action) {
            const auto owner=weak.lock();
            if(!owner || !owner->alive) return false;
            try {
                return std::holds_alternative<std::monostate>(self->dispatch_accessibility(snapshot,action,factory));
            } catch(const std::exception&) { return false; }
        };
    }
    // The scene is appended transactionally. Applications may clear their
    // frame scene first; a failed draw leaves the supplied scene unchanged.
    [[nodiscard]] bool draw(Scene& scene, Rect viewport, std::string& error) {
        error.clear();
        try {
            storage_->require_owner(); view_detail::BusyGuard guard(busy_);
            const auto generation = storage_->generation;
            const bool rebuild = !tree_ || generation != rendered_generation_;
            std::unique_ptr<ElementTree> candidate;
            ElementTree* selected = tree_.get();
            const auto interaction = tree_ ? tree_->interaction() : ElementTree::InteractionState{};
            if (rebuild) {
                Context<T> context(storage_);
                candidate = std::make_unique<ElementTree>(Element(storage_->model.render(context)));
                candidate->bind_keys(bindings_);
                for (const auto& [name,listener] : globals_) candidate->on_global_action(name,listener);
                selected = candidate.get();
                ++render_count_;
            }
            viewport = detail::normalized(viewport);
            const bool changed = !viewport_ || viewport_->x != viewport.x || viewport_->y != viewport.y ||
                viewport_->width != viewport.width || viewport_->height != viewport.height;
            if (rebuild || changed) {
                selected->arrange(viewport);
                if (rebuild) selected->restore_interaction(interaction);
            }
            if (rebuild && tree_ && !interaction.pressed.empty() &&
                selected->interaction().pressed != interaction.pressed)
                tree_->cancel_pointer();
            const auto focus_revision = storage_->focus_revision;
            if (storage_->focus_pending) (void)selected->focus(storage_->focus_request);
            if (!selected->paint(scene,error)) return false;
            selected->acknowledge_paint();
            if(candidate && tree_ && tree_->focused_id()!=selected->focused_id()) tree_->blur(selected->focused_id());
            if (candidate) tree_ = std::move(candidate);
            viewport_ = viewport;
            rendered_generation_ = generation;
            if (storage_->focus_revision == focus_revision) storage_->focus_pending = false;
            if(++frame_revision_==0) ++frame_revision_;
            return true;
        } catch (const std::exception& exception) { error = exception.what(); return false; }
    }
private:
    std::shared_ptr<view_detail::Storage<T>> storage_;
    std::unique_ptr<ElementTree> tree_;
    std::optional<Rect> viewport_;
    std::uint64_t rendered_generation_{}, render_count_{},frame_revision_{};
    bool busy_{};
    std::vector<KeyBinding> bindings_;
    std::vector<std::pair<std::string,ActionListener>> globals_;
};
} // namespace cx::gpui
