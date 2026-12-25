// SPDX-License-Identifier: Apache-2.0
#include <cx/api/background_tasks.hpp>
#include <cassert>
#include <memory>
#include <utility>

int main() {
    using namespace cx::api;
    using cx::http::CompletionStatus;
    BackgroundTasks tasks({2});
    int invoked = 0;
    auto owned = std::make_shared<int>(7);
    std::weak_ptr<int> weak = owned;
    assert(tasks.add([capture = std::move(owned), &invoked] { ++invoked; }));
    assert(!weak.expired());
    assert(tasks.cancel_unattached());
    assert(weak.expired() && invoked == 0);
    const auto r = tasks.report();
    assert(r.registered == 1 && r.started == 0 && r.succeeded == 0 && r.failed == 0);
    assert(r.status == CompletionStatus::cancelled);
    auto repeated = tasks.cancel_unattached();
    assert(!repeated && repeated.error() == BackgroundTaskError::sealed);
    auto add_again = tasks.add([] {});
    assert(!add_again && add_again.error() == BackgroundTaskError::sealed);
    cx::http::Response response;
    auto attach = tasks.attach(response);
    assert(!attach && attach.error() == BackgroundTaskError::sealed);
    assert(!response.completion);

    BackgroundTasks attached;
    assert(attached.add([&invoked] { ++invoked; }));
    assert(attached.attach(response));
    auto forbidden = attached.cancel_unattached();
    assert(!forbidden && forbidden.error() == BackgroundTaskError::already_attached);
    assert(response.completion.status() == CompletionStatus::pending);
    assert(response.completion.complete());
    assert(invoked == 1 && attached.report().status == CompletionStatus::completed);
    auto moved = std::move(attached);
    auto absent = attached.cancel_unattached();
    assert(!absent && absent.error() == BackgroundTaskError::sealed);
}
