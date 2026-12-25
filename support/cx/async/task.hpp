#ifndef CX_ASYNC_TASK_HPP
#define CX_ASYNC_TASK_HPP

#ifndef CX_ASYNC_BUILDING_MODULE
#include <coroutine>
#include <exception>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#endif

namespace cx::async {

template <typename T = void>
class Task;

namespace detail {

/**
 * @brief Final suspension awaiter performing symmetric transfer to the awaiting
 *        continuation coroutine, or std::noop_coroutine() for top-level tasks.
 */
struct FinalAwaiter final {
    bool await_ready() const noexcept { return false; }

    template <typename PromiseType>
    std::coroutine_handle<> await_suspend(
        std::coroutine_handle<PromiseType> handle) const noexcept {
        if (const auto continuation = handle.promise().continuation()) {
            return continuation;
        }
        return std::noop_coroutine();
    }

    void await_resume() const noexcept {}
};

/**
 * @brief Shared coroutine promise state for cx::async::Task<T> and Task<void>.
 */
class PromiseBase {
public:
    [[nodiscard]] std::suspend_always initial_suspend() const noexcept {
        return {};
    }

    [[nodiscard]] FinalAwaiter final_suspend() const noexcept {
        return {};
    }

    void unhandled_exception() noexcept {
        exception_ = std::current_exception();
    }

    void set_continuation(std::coroutine_handle<> continuation) noexcept {
        continuation_ = continuation;
    }

    [[nodiscard]] std::coroutine_handle<> continuation() const noexcept {
        return continuation_;
    }

    [[nodiscard]] bool is_started() const noexcept {
        return started_;
    }

    void mark_started() noexcept {
        started_ = true;
    }

    void rethrow_if_exception() const {
        if (exception_) {
            std::rethrow_exception(exception_);
        }
    }

protected:
    PromiseBase() noexcept = default;
    ~PromiseBase() = default;

    PromiseBase(const PromiseBase&) = delete;
    PromiseBase& operator=(const PromiseBase&) = delete;
    PromiseBase(PromiseBase&&) = delete;
    PromiseBase& operator=(PromiseBase&&) = delete;

private:
    std::coroutine_handle<> continuation_{};
    std::exception_ptr exception_{};
    bool started_{false};
};

template <typename T>
class Promise final : public PromiseBase {
public:
    using value_type = T;

    Promise() noexcept = default;

    [[nodiscard]] Task<T> get_return_object() noexcept;

    void return_value(const T& value) noexcept(
        std::is_nothrow_copy_constructible_v<T>)
        requires std::is_copy_constructible_v<T>
    {
        value_.emplace(value);
    }

    void return_value(T&& value) noexcept(
        std::is_nothrow_move_constructible_v<T>)
        requires std::is_move_constructible_v<T>
    {
        value_.emplace(std::move(value));
    }

    template <typename U>
        requires (!std::is_same_v<std::remove_cvref_t<U>, std::remove_cvref_t<T>> &&
                  std::is_convertible_v<U&&, T>)
    void return_value(U&& value) noexcept(
        std::is_nothrow_constructible_v<T, U&&>) {
        value_.emplace(std::forward<U>(value));
    }

    [[nodiscard]] T& value_ref() & {
        ensure_value_present();
        return *value_;
    }

    [[nodiscard]] const T& value_ref() const & {
        ensure_value_present();
        return *value_;
    }

    [[nodiscard]] T take_value() {
        ensure_value_present();
        T out(std::move(*value_));
        value_.reset();
        return out;
    }

private:
    void ensure_value_present() const {
        rethrow_if_exception();
        if (!value_.has_value()) {
            throw std::logic_error(
                "cx::async::Task result already consumed or uninitialized");
        }
    }

    std::optional<T> value_{};
};

template <>
class Promise<void> final : public PromiseBase {
public:
    using value_type = void;

    Promise() noexcept = default;

    [[nodiscard]] Task<void> get_return_object() noexcept;

    void return_void() noexcept {
        completed_ = true;
    }

    void verify_completed() const {
        rethrow_if_exception();
        if (!completed_) {
            throw std::logic_error(
                "cx::async::Task<void> completed without return_void");
        }
    }

private:
    bool completed_{false};
};

template <typename PromiseType>
class AwaiterBase {
public:
    using handle_type = std::coroutine_handle<PromiseType>;

    bool await_ready() const noexcept { return false; }

    std::coroutine_handle<> await_suspend(std::coroutine_handle<> awaiting) const {
        if (!handle_) {
            throw std::logic_error("cannot co_await empty cx::async::Task");
        }
        if (handle_.done() || handle_.promise().is_started()) {
            throw std::logic_error(
                "cannot co_await already started or completed cx::async::Task");
        }
        handle_.promise().set_continuation(awaiting);
        handle_.promise().mark_started();
        return handle_;
    }

protected:
    explicit AwaiterBase(handle_type handle) noexcept : handle_(handle) {}
    ~AwaiterBase() = default;

    AwaiterBase(const AwaiterBase&) = delete;
    AwaiterBase& operator=(const AwaiterBase&) = delete;

    AwaiterBase(AwaiterBase&& other) noexcept
        : handle_(std::exchange(other.handle_, nullptr)) {}

    AwaiterBase& operator=(AwaiterBase&& other) noexcept {
        if (this != &other) {
            handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }

    PromiseType& promise_checked() const {
        if (!handle_) {
            throw std::logic_error("empty cx::async::Task awaiter");
        }
        return handle_.promise();
    }

    handle_type handle_{};
};

/**
 * @brief Non-owning awaiter produced by co_await on an lvalue Task.
 *
 * The lvalue Task retains frame ownership and must remain alive, undestroyed,
 * and unmoved until co_await resumes and completes.
 */
template <typename PromiseType>
class BorrowAwaiter final : public AwaiterBase<PromiseType> {
public:
    explicit BorrowAwaiter(std::coroutine_handle<PromiseType> handle) noexcept
        : AwaiterBase<PromiseType>(handle) {}

    decltype(auto) await_resume() const {
        if constexpr (std::is_void_v<typename PromiseType::value_type>) {
            this->promise_checked().verify_completed();
        } else {
            return this->promise_checked().value_ref();
        }
    }
};

/**
 * @brief Owning awaiter produced by co_await on an rvalue Task.
 *
 * Takes sole ownership of the coroutine handle for the duration of the
 * suspension and destroys the frame exactly once upon awaiter destruction.
 */
template <typename PromiseType>
class OwnedAwaiter final : public AwaiterBase<PromiseType> {
public:
    explicit OwnedAwaiter(std::coroutine_handle<PromiseType> handle) noexcept
        : AwaiterBase<PromiseType>(handle) {}

    OwnedAwaiter(OwnedAwaiter&&) noexcept = default;

    OwnedAwaiter& operator=(OwnedAwaiter&& other) noexcept {
        if (this != &other) {
            if (this->handle_) {
                this->handle_.destroy();
            }
            this->handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }

    ~OwnedAwaiter() {
        if (this->handle_) {
            this->handle_.destroy();
        }
    }

    typename PromiseType::value_type await_resume() {
        if constexpr (std::is_void_v<typename PromiseType::value_type>) {
            this->promise_checked().verify_completed();
        } else {
            return this->promise_checked().take_value();
        }
    }
};

template <typename PromiseType>
class TaskBase {
public:
    using promise_type = PromiseType;
    using handle_type = std::coroutine_handle<PromiseType>;

    [[nodiscard]] bool valid() const noexcept {
        return static_cast<bool>(handle_);
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return valid();
    }

    [[nodiscard]] bool done() const noexcept {
        return static_cast<bool>(handle_) && handle_.done();
    }

    /** Whether this owner refers to a coroutine already started or awaited. */
    [[nodiscard]] bool started() const noexcept {
        return handle_ && handle_.promise().is_started();
    }

    /**
     * @brief Eagerly starts a lazy, unstarted Task.
     *
     * Throws std::logic_error if the Task is empty, already started, or done.
     */
    void start() {
        ensure_startable();
        handle_.promise().mark_started();
        handle_.resume();
    }

    /**
     * @brief Awaits an lvalue Task without transferring frame ownership.
     *
     * Caller must keep the lvalue Task alive until completion.
     */
    BorrowAwaiter<PromiseType> operator co_await() & {
        ensure_startable();
        return BorrowAwaiter<PromiseType>{handle_};
    }

    /**
     * @brief Awaits an rvalue Task by transferring coroutine frame ownership
     *        into the awaiter.
     */
    OwnedAwaiter<PromiseType> operator co_await() && {
        ensure_startable();
        return OwnedAwaiter<PromiseType>{std::exchange(handle_, nullptr)};
    }

    void operator co_await() const & = delete;
    void operator co_await() const && = delete;

protected:
    TaskBase() noexcept = default;

    explicit TaskBase(handle_type handle) noexcept : handle_(handle) {}

    TaskBase(const TaskBase&) = delete;
    TaskBase& operator=(const TaskBase&) = delete;

    TaskBase(TaskBase&& other) noexcept
        : handle_(std::exchange(other.handle_, nullptr)) {}

    TaskBase& operator=(TaskBase&& other) noexcept {
        if (this != &other) {
            if (handle_) {
                handle_.destroy();
            }
            handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }

    ~TaskBase() {
        if (handle_) {
            handle_.destroy();
        }
    }

    void swap_handle(TaskBase& other) noexcept {
        std::swap(handle_, other.handle_);
    }

    void ensure_done() const {
        if (!handle_) {
            throw std::logic_error(
                "cx::async::Task::result() called on empty task");
        }
        if (!handle_.done()) {
            throw std::logic_error(
                "cx::async::Task::result() called on incomplete task");
        }
    }

    void ensure_startable() const {
        if (!handle_) {
            throw std::logic_error(
                "cx::async::Task cannot be started or awaited when empty");
        }
        if (handle_.done() || handle_.promise().is_started()) {
            throw std::logic_error(
                "cx::async::Task cannot be started or awaited more than once");
        }
    }

    handle_type handle_{};
};

} // namespace detail

/**
 * @brief Move-only lazy C++23 coroutine task returning T.
 *
 * Execution does not begin until awaited via co_await or started via start().
 * Concurrency invariant: must only be driven on a single event-loop thread;
 * callers must retain the Task until completion and never destroy or resume a
 * scheduled coroutine frame concurrently.
 */
template <typename T>
class [[nodiscard]] Task final : public detail::TaskBase<detail::Promise<T>> {
    using base_type = detail::TaskBase<detail::Promise<T>>;
    friend class detail::Promise<T>;

    explicit Task(typename base_type::handle_type handle) noexcept
        : base_type(handle) {}

public:
    static_assert(
        std::is_object_v<T> && !std::is_array_v<T>,
        "cx::async::Task<T> requires T to be void or a non-array object type");

    using value_type = T;
    using typename base_type::promise_type;
    using typename base_type::handle_type;

    Task() noexcept = default;
    Task(const Task&) = delete;
    Task& operator=(const Task&) = delete;
    Task(Task&&) noexcept = default;
    Task& operator=(Task&&) noexcept = default;
    ~Task() = default;

    void swap(Task& other) noexcept {
        this->swap_handle(other);
    }

    friend void swap(Task& lhs, Task& rhs) noexcept {
        lhs.swap(rhs);
    }

    [[nodiscard]] T& result() & {
        this->ensure_done();
        return this->handle_.promise().value_ref();
    }

    [[nodiscard]] const T& result() const & {
        this->ensure_done();
        return this->handle_.promise().value_ref();
    }

    [[nodiscard]] T result() && {
        this->ensure_done();
        return this->handle_.promise().take_value();
    }

    void result() const && = delete;
};

/**
 * @brief Move-only lazy C++23 coroutine task returning void.
 */
template <>
class [[nodiscard]] Task<void> final
    : public detail::TaskBase<detail::Promise<void>> {
    using base_type = detail::TaskBase<detail::Promise<void>>;
    friend class detail::Promise<void>;

    explicit Task(typename base_type::handle_type handle) noexcept
        : base_type(handle) {}

public:
    using value_type = void;
    using typename base_type::promise_type;
    using typename base_type::handle_type;

    Task() noexcept = default;
    Task(const Task&) = delete;
    Task& operator=(const Task&) = delete;
    Task(Task&&) noexcept = default;
    Task& operator=(Task&&) noexcept = default;
    ~Task() = default;

    void swap(Task& other) noexcept {
        this->swap_handle(other);
    }

    friend void swap(Task& lhs, Task& rhs) noexcept {
        lhs.swap(rhs);
    }

    void result() const {
        this->ensure_done();
        this->handle_.promise().verify_completed();
    }
};

namespace detail {

template <typename T>
Task<T> Promise<T>::get_return_object() noexcept {
    return Task<T>{std::coroutine_handle<Promise<T>>::from_promise(*this)};
}

inline Task<void> Promise<void>::get_return_object() noexcept {
    return Task<void>{std::coroutine_handle<Promise<void>>::from_promise(*this)};
}

} // namespace detail

} // namespace cx::async

#endif // CX_ASYNC_TASK_HPP
