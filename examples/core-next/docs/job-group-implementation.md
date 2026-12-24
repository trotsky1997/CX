# Structured blocking JobGroup

`support/cx/async/job_group.hpp` provides an optional structured blocking `JobGroup` in `cx::async` built atop `cx::async::Executor` for 18.6. It is a synchronous/blocking structured-concurrency helper and is not a coroutine runtime or I/O event loop.

These implementation files are newly written and have not been compiled, run, or tested.

## API

```cpp
enum class cx::async::JobGroupError {
    zero_capacity, closed, full,
    executor_closed, executor_full,
    startup_failure, submission_failure, self_join
};

template <class T>
class [[nodiscard]] cx::async::Join {
  public:
    Join() noexcept = default;
    Join(const Join&) = delete;
    Join& operator=(const Join&) = delete;
    Join(Join&&) noexcept = default;
    Join& operator=(Join&&) noexcept = default;
    ~Join() = default;

    [[nodiscard]] bool valid() const noexcept;
    void wait() const;
    T get();
};

class cx::async::JobGroup {
  public:
    JobGroup(const JobGroup&) = delete;
    JobGroup& operator=(const JobGroup&) = delete;
    JobGroup(JobGroup&&) = delete;
    JobGroup& operator=(JobGroup&&) = delete;

    static Result<std::unique_ptr<JobGroup>, JobGroupError>
    create(Executor& executor, std::size_t max_jobs) noexcept;

    ~JobGroup();

    template <class F>
    auto spawn(F&& function)
        -> Result<Join<std::invoke_result_t<std::decay_t<F>&, std::stop_token>>,
                  JobGroupError>;

    void request_stop() noexcept;
    Result<void, JobGroupError> join();
};
```

## Semantics and lifetime

- `JobGroup::create(executor, max_jobs)` borrows a live `Executor&`, owns shared cancellation and completion state, and rejects `max_jobs == 0` with `zero_capacity`. Allocation failure during creation returns `startup_failure`.
- `JobGroup` is non-copyable and non-movable. The externally owned `Executor` must outlive the `JobGroup` and remain valid through all spawned jobs and `~JobGroup()`.
- `spawn(fn)` requires an owning callable invocable as `fn(std::stop_token)`. It bounds registered jobs to `max_jobs`, rejecting closed admission with `closed` and capacity saturation with `full`.
- `spawn` reserves a group registration slot before calling `Executor::try_submit` and rolls back the registration on submission error or exception, propagating `ExecutorError::full` as `executor_full`, `ExecutorError::closed` as `executor_closed`, and other submission/construction errors as `submission_failure`.
- While a job executes, a stack-local `std::stop_source` and two `std::stop_callback` registrations bridge both the executor's `std::stop_token` and the group's `std::stop_token` to the callable. Both `std::stop_callback` objects are destroyed before the local `std::stop_source` and before the callable returns or unwinds, so no callback references outlive the job invocation.
- `Join<T>` is move-only and yields the owning future result once via `get()` (throwing `std::future_error(std::future_errc::no_state)` if `!valid()`). Exceptions thrown by the job callable are captured in the promise and rethrown by `Join<T>::get()`. `wait()` waits for readiness without consuming `T` (no-op if `!valid()`). Dropping a `Join<T>` handle does not detach the job from the `JobGroup`; the group continues to track, cancel, and drain it.
- Group completion cleanup decrements the active job counter and notifies `join()` waiters on all return and exception paths, after the promise has been resolved and the moved job callable has been destroyed.
- `request_stop()` is idempotent and `noexcept`. `join()` closes new admission and blocks until all registered jobs complete.
- `join()` must be called outside worker callbacks to avoid pool starvation. Calling `join()` from inside a job callback belonging to the same `JobGroup` is detected via a thread-local scope stack and returns `self_join` without closing admission.
- `~JobGroup()` calls `request_stop()` and drains via `join()` rather than detaching; `JobGroup` must be destroyed outside its own job callbacks (`join()` is used directly when `self_join` must be observed).

## Module integration

The public header [`support/cx/async/job_group.hpp`](../../support/cx/async/job_group.hpp) guards all `#include` directives with `CX_ASYNC_BUILDING_MODULE`. No native wrappers or platform headers are used.

The owning `cx.async` module unit must define `CX_ASYNC_BUILDING_MODULE` and provide Core `Result` declarations (`../core/result.hpp`), `executor.hpp`, and these standard-library headers in its global module fragment: `<concepts>`, `<condition_variable>`, `<cstddef>`, `<exception>`, `<functional>`, `<future>`, `<memory>`, `<mutex>`, `<stop_token>`, `<type_traits>`, and `<utility>`.

Parent integration owns updating the async umbrella header, module interface, package manifest, roadmap docs, and registering [`examples/core-job-group/main.cpp`](../../examples/core-job-group/main.cpp).
