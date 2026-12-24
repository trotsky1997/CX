#include "file_dialog_flow.hpp"

#include <stdexcept>
#include <utility>

namespace cx::gpui {

struct FileDialogFlow::Shared {
    Provider provider;
    AsyncProvider async_provider;
    RequestId next_id{1};
    std::uint64_t context_version{};
    NativeWindow window{};
    Snapshot current{};
    std::stop_source stop{std::nostopstate};
    bool alive{true};

    void invalidate(State terminal) noexcept {
        if (current.state != State::pending) return;
        current.state = terminal;
        auto previous = std::move(stop);
        previous.request_stop();
    }

    void close() noexcept {
        alive = false;
        invalidate(State::cancelled);
    }
};

FileDialogFlow::FileDialogFlow(Provider provider)
    : shared_(std::make_shared<Shared>()) {
    if (!provider) throw std::invalid_argument("FileDialogFlow requires a dialog provider");
    shared_->provider = std::move(provider);
}

FileDialogFlow::FileDialogFlow(AsyncProvider provider)
    : shared_(std::make_shared<Shared>()) {
    if (!provider) throw std::invalid_argument("FileDialogFlow requires a dialog provider");
    shared_->async_provider = std::move(provider);
}

FileDialogFlow::~FileDialogFlow() {
    if (shared_) shared_->close();
}

FileDialogFlow::FileDialogFlow(FileDialogFlow&& other) noexcept
    : shared_(std::move(other.shared_)) {}

FileDialogFlow& FileDialogFlow::operator=(FileDialogFlow&& other) noexcept {
    if (this != &other) {
        if (shared_) shared_->close();
        shared_ = std::move(other.shared_);
    }
    return *this;
}

void FileDialogFlow::set_context(std::uint64_t document_version, NativeWindow window) {
    if (!shared_ || !shared_->alive) return;
    auto state = shared_;
    if (state->context_version == document_version && state->window.display == window.display && state->window.handle == window.handle) return;
    state->context_version = document_version;
    state->window = window;
    state->invalidate(State::stale);
}

void FileDialogFlow::cancel() noexcept {
    if (shared_) {
        auto state = shared_;
        state->invalidate(State::cancelled);
    }
}

FileDialogFlow::RequestId FileDialogFlow::request_open(
    const std::vector<FileDialogFilter>& filters, Dispatch dispatch, Apply apply) {
    return request(Kind::open, filters, std::move(dispatch), std::move(apply));
}

FileDialogFlow::RequestId FileDialogFlow::request_save(
    const std::vector<FileDialogFilter>& filters, Dispatch dispatch, Apply apply) {
    return request(Kind::save, filters, std::move(dispatch), std::move(apply));
}

FileDialogFlow::RequestId FileDialogFlow::request(
    Kind kind, const std::vector<FileDialogFilter>& filters, Dispatch dispatch, Apply apply) {
    if (!shared_ || !shared_->alive) return 0;
    if (!dispatch || !apply) throw std::invalid_argument("FileDialogFlow requires dispatch and apply callbacks");

    auto state = shared_;
    // Allocate the new stop state before invalidating the previous request.
    std::stop_source next_stop;
    auto previous = std::move(state->stop);
    const auto id = state->next_id++;
    const auto context = state->context_version;
    const auto window = state->window;
    state->stop = std::move(next_stop);
    const auto token = state->stop.get_token();
    state->current = Snapshot{id, context, State::pending};
    previous.request_stop();
    // Stop callbacks can synchronously reenter the flow.
    if (!state->alive || state->current.request_id != id ||
        state->current.state != State::pending) return id;

    auto finish = [weak = std::weak_ptr<Shared>(state), id, context,
                   apply = std::move(apply)](FileDialogResult result) mutable {
        auto locked = weak.lock();
        if (!locked || !locked->alive || locked->current.request_id != id ||
            locked->context_version != context || locked->current.state != State::pending) return;
        if (result.status == FileDialogStatus::cancelled) {
            locked->current.state = State::cancelled;
            locked->stop = std::stop_source{std::nostopstate};
            return;
        }
        if (result.status != FileDialogStatus::selected || !result.path) {
            locked->current.state = State::failed;
            locked->stop = std::stop_source{std::nostopstate};
            return;
        }
        // Claim the result before calling user code so reentrant or duplicate
        // completions cannot apply it a second time.
        locked->current.state = State::completed;
        locked->stop = std::stop_source{std::nostopstate};
        try {
            apply(id, *result.path);
        } catch (...) {
            if (locked->current.request_id == id && locked->context_version == context &&
                locked->current.state == State::completed) locked->current.state = State::failed;
        }
    };

    if (state->async_provider) {
        // This callback never reads the flow. The weak reference is locked
        // only inside the owner-thread job, even for late completions.
        Completion complete = [dispatch = std::move(dispatch), finish = std::move(finish)]
            (FileDialogResult result) {
            dispatch([finish, result = std::move(result)]() mutable {
                finish(std::move(result));
            });
        };
        // Keep a callable copy alive if the provider reenters and destroys or
        // moves the flow during invocation.
        auto provider = state->async_provider;
        try {
            provider(kind, window, std::vector<FileDialogFilter>(filters), token, complete);
        } catch (...) {
            complete(FileDialogResult{FileDialogStatus::failed, std::nullopt, {}});
        }
        return id;
    }

    // Preserve synchronous provider invocation and immediate reporting of
    // cancellation/failure. Only a selected path needs dispatch in this API.
    auto provider = state->provider;
    auto result = provider(kind, window, filters);
    if (!state->alive || state->current.request_id != id ||
        state->current.state != State::pending) return id;
    if (result.status != FileDialogStatus::selected || !result.path) {
        finish(std::move(result));
        return id;
    }
    dispatch([finish = std::move(finish), result = std::move(result)]() mutable {
        finish(std::move(result));
    });
    return id;
}

FileDialogFlow::Snapshot FileDialogFlow::snapshot() const noexcept {
    return shared_ ? shared_->current : Snapshot{};
}

} // namespace cx::gpui
