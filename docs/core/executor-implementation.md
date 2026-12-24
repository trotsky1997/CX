# Bounded blocking-job executor

`cx/async/executor.hpp` provides an optional fixed worker pool for blocking jobs. It is not an I/O event loop or coroutine runtime. It uses `std::jthread`, a mutex/condition variable, `std::packaged_task`, and futures. There are no detached threads or global pool.

## API

```cpp
enum class cx::async::ExecutorError {
    zero_workers, zero_capacity, closed, full,
    startup_failure, submission_failure, self_join
};

static Result<std::unique_ptr<Executor>, ExecutorError>
Executor::create(std::size_t worker_count, std::size_t queue_capacity) noexcept;

template<class F>
Result<std::future<std::invoke_result_t<std::decay_t<F>&, std::stop_token>>,
       ExecutorError>
Executor::try_submit(F&& function);

void Executor::request_stop() noexcept;
Result<void, ExecutorError> Executor::shutdown();
```

Callables are owning and must be invocable as `F(std::stop_token)`. `try_submit` returns a future for the callable's return type, including `void`. Exceptions thrown by the callable are retained in the future and rethrown by `get()`. Full and closed rejection happens before invocation.

Both counts must be nonzero. Queue capacity counts waiting jobs only; running jobs are excluded. `request_stop` requests cooperative cancellation; it does not cancel queued work. `shutdown` closes admission, drains queued jobs, and joins every worker. Calling it on a worker returns `self_join` without closing admission. The owner must retain the executor through shutdown and must destroy it on a non-worker thread; destroying it inside one of its jobs violates the lifetime contract.

Startup allocation/thread exceptions become `startup_failure`; started workers are closed and joined before return. Submission construction/allocation exceptions become `submission_failure`. As with the rest of Core, no claim is made that `Result` prevents every possible allocation failure (including allocation used while constructing the result itself).

## Integration

The public header guards its Core Result include with `CX_ASYNC_BUILDING_MODULE`. The owning module must provide `<condition_variable>`, `<cstddef>`, `<deque>`, `<functional>`, `<future>`, `<memory>`, `<mutex>`, `<stop_token>`, `<thread>`, `<type_traits>`, `<utility>`, and `<vector>` as standard-library imports/includes. No native wrapper or platform header is required. Parent integration should expose the header through the async manifest/umbrella and register `examples/core-executor/main.cpp`.
