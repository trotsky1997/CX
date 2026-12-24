#include "cx/async/job_group.hpp"

#include <atomic>
#include <cassert>
#include <future>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <utility>

using cx::async::Executor;
using cx::async::ExecutorError;
using cx::async::JobGroup;
using cx::async::JobGroupError;

namespace {

void test_successful_results_and_task_exception() {
    auto executor_result = Executor::create(2, 4);
    assert(executor_result);
    auto executor = std::move(*executor_result);
    auto group_result = JobGroup::create(*executor, 4);
    assert(group_result);
    auto group = std::move(*group_result);

    auto value_job = group->spawn([](std::stop_token) { return 42; });
    assert(value_job);
    assert(value_job->valid());
    assert(value_job->get() == 42);

    auto void_job = group->spawn([](std::stop_token) {});
    assert(void_job);
    void_job->get();

    auto failed_job = group->spawn([](std::stop_token) -> int {
        throw std::runtime_error("task failed");
    });
    assert(failed_job);
    bool observed_exception = false;
    try {
        (void)failed_job->get();
    } catch (const std::runtime_error& error) {
        observed_exception = std::string(error.what()) == "task failed";
    }
    assert(observed_exception);

    assert(group->join());
    auto rejected = group->spawn([](std::stop_token) { return 1; });
    assert(!rejected && rejected.error() == JobGroupError::closed);
    assert(executor->shutdown());
}

void test_cancel_queued_task_before_dispatch() {
    auto executor_result = Executor::create(1, 2);
    assert(executor_result);
    auto executor = std::move(*executor_result);
    auto group_result = JobGroup::create(*executor, 2);
    assert(group_result);
    auto group = std::move(*group_result);

    std::promise<void> running_started;
    auto running_started_future = running_started.get_future();
    std::promise<void> release_running;
    auto release_running_future = release_running.get_future().share();
    auto running = group->spawn([&](std::stop_token) {
        running_started.set_value();
        release_running_future.wait();
        return 7;
    });
    assert(running);
    running_started_future.wait();

    std::promise<bool> queued_saw_stop;
    auto queued_saw_stop_future = queued_saw_stop.get_future();
    auto queued = group->spawn([&](std::stop_token token) {
        queued_saw_stop.set_value(token.stop_requested());
        return 9;
    });
    assert(queued);
    group->request_stop();

    release_running.set_value();
    assert(running->get() == 7);
    assert(queued_saw_stop_future.get());
    assert(queued->get() == 9);
    assert(group->join());
    assert(executor->shutdown());
}

void test_job_group_capacity_and_executor_queue_full() {
    auto zero_worker = Executor::create(0, 1);
    assert(!zero_worker && zero_worker.error() == ExecutorError::zero_workers);
    auto executor_result = Executor::create(1, 1);
    assert(executor_result);
    auto executor = std::move(*executor_result);

    std::promise<void> running_started;
    auto running_started_future = running_started.get_future();
    std::promise<void> release_running;
    auto release_running_future = release_running.get_future().share();
    auto running = executor->try_submit([&](std::stop_token) {
        running_started.set_value();
        release_running_future.wait();
        return 3;
    });
    assert(running);
    running_started_future.wait();

    auto group_result = JobGroup::create(*executor, 2);
    assert(group_result);
    auto group = std::move(*group_result);
    auto queued = group->spawn([](std::stop_token) { return 5; });
    assert(queued);

    // The worker is held and the executor queue now contains the group's job.
    auto executor_full = group->spawn([](std::stop_token) { return 8; });
    assert(!executor_full && executor_full.error() == JobGroupError::executor_full);
    auto active_limit = group->spawn([](std::stop_token) { return 11; });
    assert(!active_limit && active_limit.error() == JobGroupError::full);

    release_running.set_value();
    assert(running->get() == 3);
    assert(queued->get() == 5);
    assert(group->join());
    assert(executor->shutdown());

    auto after_shutdown = JobGroup::create(*executor, 1);
    assert(after_shutdown);
    auto closed_executor_submission = (*after_shutdown)->spawn([](std::stop_token) { return 1; });
    assert(!closed_executor_submission &&
           closed_executor_submission.error() == JobGroupError::executor_closed);
    assert((*after_shutdown)->join());
}

void test_close_join_and_owned_resource_release() {
    auto executor_result = Executor::create(1, 2);
    assert(executor_result);
    auto executor = std::move(*executor_result);
    auto group_result = JobGroup::create(*executor, 1);
    assert(group_result);
    auto group = std::move(*group_result);

    std::promise<void> started;
    auto started_future = started.get_future();
    std::promise<void> release;
    auto release_future = release.get_future().share();
    std::atomic<int> resource_released{0};
    auto resource = std::make_shared<int>(17);
    std::weak_ptr<int> weak_resource = resource;
    std::promise<void> function_released;
    auto function_released_future = function_released.get_future();

    auto job = group->spawn([resource, &started, release_future,
                             &resource_released, &function_released](std::stop_token) mutable {
        started.set_value();
        release_future.wait();
        struct ReleaseNotice {
            std::shared_ptr<int>& held;
            std::atomic<int>& count;
            std::promise<void>& done;
            ~ReleaseNotice() {
                held.reset();
                ++count;
                done.set_value();
            }
        } notice{resource, resource_released, function_released};
        return *resource;
    });
    assert(job);
    resource.reset();
    started_future.wait();

    std::promise<void> join_started;
    auto join_started_future = join_started.get_future();
    std::promise<void> join_finished;
    auto join_finished_future = join_finished.get_future();
    std::thread joiner([&] {
        join_started.set_value();
        assert(group->join());
        join_finished.set_value();
    });
    join_started_future.wait();

    // The running callback still owns its capture until it is released.
    assert(!weak_resource.expired());
    release.set_value();
    assert(job->get() == 17);
    function_released_future.wait();
    join_finished_future.wait();
    joiner.join();
    assert(resource_released.load() == 1);
    assert(weak_resource.expired());

    auto closed = group->spawn([](std::stop_token) { return 0; });
    assert(!closed && closed.error() == JobGroupError::closed);
    assert(executor->shutdown());
}

} // namespace

int main() {
    test_successful_results_and_task_exception();
    test_cancel_queued_task_before_dispatch();
    test_job_group_capacity_and_executor_queue_full();
    test_close_join_and_owned_resource_release();
}
