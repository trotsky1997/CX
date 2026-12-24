#include "cx/gpui/file_dialog_flow.hpp"

#include <cassert>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace cx::gpui;
using Flow = FileDialogFlow;
using Job = std::function<void()>;

FileDialogResult selected(std::filesystem::path path) {
    return {FileDialogStatus::selected, std::move(path), {}};
}

struct Queue {
    std::mutex mutex;
    std::vector<Job> jobs;

    Flow::Dispatch dispatch() {
        return [this](Job job) {
            std::lock_guard lock(mutex);
            jobs.push_back(std::move(job));
        };
    }

    void drain() {
        std::vector<Job> ready;
        {
            std::lock_guard lock(mutex);
            ready.swap(jobs);
        }
        for (auto& job : ready) job();
    }
};

struct Pending {
    Flow::Kind kind;
    NativeWindow window;
    std::vector<FileDialogFilter> filters;
    std::stop_token token;
    Flow::Completion complete;
};

struct Provider {
    std::vector<Pending> requests;
    Flow::AsyncProvider function() {
        return [this](auto kind, auto window, auto filters, auto token, auto complete) {
            requests.push_back({kind, window, std::move(filters), token, std::move(complete)});
        };
    }
};

void selected_path_is_applied_after_dispatch() {
    Queue queue;
    int calls = 0;
    Flow flow([&](Flow::Kind kind, NativeWindow, const std::vector<FileDialogFilter>&) {
        assert(kind == Flow::Kind::open);
        ++calls;
        return selected(L"chosen.txt");
    });
    flow.set_context(10, NativeWindow{});
    std::filesystem::path received;
    Flow::RequestId applied_id{};
    const auto id = flow.request_open({}, queue.dispatch(), [&](auto request, const auto& path) {
        applied_id = request;
        received = path;
    });
    assert(calls == 1);
    assert(flow.snapshot().state == Flow::State::pending);
    queue.drain();
    assert(applied_id == id);
    assert(received == std::filesystem::path(L"chosen.txt"));
    assert(flow.snapshot().state == Flow::State::completed);
}

void cancellation_and_failure_are_terminal() {
    Queue queue;
    auto no_apply = [](auto, const auto&) { assert(false); };
    Flow cancelled([](auto, auto, const auto&) {
        return FileDialogResult{FileDialogStatus::cancelled, std::nullopt, {}};
    });
    (void)cancelled.request_open({}, queue.dispatch(), no_apply);
    assert(cancelled.snapshot().state == Flow::State::cancelled);
    Flow failed([](auto, auto, const auto&) {
        return FileDialogResult{FileDialogStatus::failed, std::nullopt, "provider error"};
    });
    (void)failed.request_save({}, queue.dispatch(), no_apply);
    assert(failed.snapshot().state == Flow::State::failed);
    queue.drain();
}

void context_change_suppresses_queued_result() {
    Queue queue;
    int applied = 0;
    Flow flow([](auto, auto, const auto&) { return selected("stale.txt"); });
    flow.set_context(1, NativeWindow{});
    (void)flow.request_open({}, queue.dispatch(), [&](auto, const auto&) { ++applied; });
    flow.set_context(2, NativeWindow{});
    assert(flow.snapshot().state == Flow::State::stale);
    queue.drain();
    assert(applied == 0);
}

void cancellation_suppresses_queued_result() {
    Queue queue;
    int applied = 0;
    Flow flow([](auto, auto, const auto&) { return selected("chosen.txt"); });
    (void)flow.request_open({}, queue.dispatch(), [&](auto, const auto&) { ++applied; });
    flow.cancel();
    queue.drain();
    assert(applied == 0);
    assert(flow.snapshot().state == Flow::State::cancelled);
}

void async_completion_runs_on_owner() {
    Queue queue;
    Provider provider;
    Flow flow(provider.function());
    flow.set_context(73, NativeWindow{});
    std::vector<FileDialogFilter> filters{{"Images", {"png"}}};
    const auto owner = std::this_thread::get_id();
    int applied = 0;
    Flow::RequestId applied_id{};
    std::filesystem::path received;
    const auto id = flow.request_save(filters, queue.dispatch(), [&](auto request, const auto& path) {
        assert(std::this_thread::get_id() == owner);
        ++applied;
        applied_id = request;
        received = path;
    });
    filters.clear();
    assert(provider.requests.size() == 1);
    auto& pending = provider.requests.front();
    assert(pending.kind == Flow::Kind::save);
    assert(pending.window.display==nullptr && pending.window.handle==0);
    assert(pending.filters.size() == 1 && pending.filters[0].extensions[0] == "png");
    assert(!pending.token.stop_requested());
    assert(flow.snapshot().state == Flow::State::pending);
    auto complete = pending.complete;
    std::thread worker([complete] { complete(selected("owned.txt")); });
    worker.join();
    assert(applied == 0);
    assert(flow.snapshot().state == Flow::State::pending);
    queue.drain();
    assert(applied == 1 && applied_id == id && received == "owned.txt");
    assert(flow.snapshot().state == Flow::State::completed);
    assert(flow.snapshot().context_version == 73);
    complete(selected("duplicate.txt"));
    queue.drain();
    assert(applied == 1);
}

void async_cancel_and_supersede() {
    Queue queue;
    Provider provider;
    Flow flow(provider.function());
    int applied = 0;
    auto apply = [&](auto, const auto&) { ++applied; };
    const auto first = flow.request_open({}, queue.dispatch(), apply);
    auto first_token = provider.requests[0].token;
    auto first_complete = provider.requests[0].complete;
    const auto second = flow.request_save({}, queue.dispatch(), apply);
    assert(first != second && first_token.stop_requested());
    first_complete(selected("late.txt"));
    queue.drain();
    assert(applied == 0 && flow.snapshot().request_id == second);
    assert(flow.snapshot().state == Flow::State::pending);
    auto second_token = provider.requests[1].token;
    auto second_complete = provider.requests[1].complete;
    second_complete(selected("queued.txt"));
    flow.cancel();
    assert(second_token.stop_requested());
    queue.drain();
    assert(applied == 0 && flow.snapshot().state == Flow::State::cancelled);
}

void context_is_idempotent_and_changes_cancel() {
    Queue queue;
    Provider provider;
    Flow flow(provider.function());
    flow.set_context(42, NativeWindow{});
    int applied = 0;
    auto apply = [&](auto, const auto&) { ++applied; };
    const auto id = flow.request_open({}, queue.dispatch(), apply);
    auto token = provider.requests[0].token;
    auto complete = provider.requests[0].complete;
    flow.set_context(42, NativeWindow{});
    flow.set_context(42, NativeWindow{});
    assert(!token.stop_requested());
    assert(flow.snapshot().request_id == id && flow.snapshot().context_version == 42);
    assert(flow.snapshot().state == Flow::State::pending);
    complete(selected("old.txt"));
    flow.set_context(19, NativeWindow{});
    assert(token.stop_requested());
    assert(flow.snapshot().state == Flow::State::stale);
    assert(flow.snapshot().context_version == 42);
    queue.drain();
    assert(applied == 0);
    (void)flow.request_open({}, queue.dispatch(), apply);
    assert(flow.snapshot().context_version == 19);
    provider.requests[1].complete(selected("new.txt"));
    queue.drain();
    assert(applied == 1 && flow.snapshot().state == Flow::State::completed);
}

void async_failure_and_cancellation() {
    Queue queue;
    Provider provider;
    Flow flow(provider.function());
    auto no_apply = [](auto, const auto&) { assert(false); };
    (void)flow.request_open({}, queue.dispatch(), no_apply);
    provider.requests[0].complete({FileDialogStatus::failed, std::nullopt, "error"});
    assert(flow.snapshot().state == Flow::State::pending);
    queue.drain();
    assert(flow.snapshot().state == Flow::State::failed);
    (void)flow.request_save({}, queue.dispatch(), no_apply);
    provider.requests[1].complete({FileDialogStatus::cancelled, std::nullopt, {}});
    queue.drain();
    assert(flow.snapshot().state == Flow::State::cancelled);
    (void)flow.request_open({}, queue.dispatch(), no_apply);
    provider.requests[2].complete({FileDialogStatus::selected, std::nullopt, {}});
    queue.drain();
    assert(flow.snapshot().state == Flow::State::failed);
}

void destruction_invalidates_outstanding_completion() {
    Queue queue;
    Provider provider;
    int applied = 0;
    Flow::Completion complete;
    std::stop_token token;
    {
        Flow flow(provider.function());
        (void)flow.request_open({}, queue.dispatch(), [&](auto, const auto&) { ++applied; });
        complete = provider.requests[0].complete;
        token = provider.requests[0].token;
        complete(selected("queued.txt"));
    }
    assert(token.stop_requested());
    std::thread worker([complete] { complete(selected("late.txt")); });
    worker.join();
    queue.drain();
    assert(applied == 0);
}

void move_assignment_cancels_replaced_flow() {
    Queue queue;
    Provider provider;
    Flow first(provider.function());
    Flow second(provider.function());
    int applied = 0;
    auto apply = [&](auto, const auto&) { ++applied; };
    (void)first.request_open({}, queue.dispatch(), apply);
    (void)second.request_open({}, queue.dispatch(), apply);
    auto old_token = provider.requests[0].token;
    first = std::move(second);
    assert(old_token.stop_requested());
    provider.requests[0].complete(selected("old.txt"));
    provider.requests[1].complete(selected("active.txt"));
    queue.drain();
    assert(applied == 1 && first.snapshot().state == Flow::State::completed);
}
} // namespace

int main() {
    {
        Queue queue;
        Provider provider;
        Flow flow(provider.function());
        (void)flow.request_open({}, queue.dispatch(), [](auto,const auto&) { throw 1; });
        provider.requests.front().complete(selected("error.txt"));
        queue.drain();
        assert(flow.snapshot().state==Flow::State::failed);
    }
    selected_path_is_applied_after_dispatch();
    cancellation_and_failure_are_terminal();
    context_change_suppresses_queued_result();
    cancellation_suppresses_queued_result();
    async_completion_runs_on_owner();
    async_cancel_and_supersede();
    context_is_idempotent_and_changes_cancel();
    async_failure_and_cancellation();
    destruction_invalidates_outstanding_completion();
    move_assignment_cancels_replaced_flow();
}
