#ifndef CX_SUPPORT_CX_ASYNC_ASYNC_CHANNEL_HPP
#define CX_SUPPORT_CX_ASYNC_ASYNC_CHANNEL_HPP

#ifndef CX_ASYNC_BUILDING_MODULE
#include <concepts>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>
#endif

namespace cx::async {

template <typename T>
concept AsyncChannelElement =
    std::is_object_v<T> &&
    !std::is_const_v<T> &&
    !std::is_volatile_v<T> &&
    std::is_nothrow_move_constructible_v<T> &&
    std::is_nothrow_destructible_v<T>;

enum class ChannelErrorCode : std::uint8_t {
  Closed = 0,
  Empty,
  Full,
  WaiterLimitExceeded,
};

struct AsyncChannelError {
  ChannelErrorCode code{ChannelErrorCode::Closed};

  [[nodiscard]] constexpr std::string_view code_string() const noexcept {
    switch (code) {
      case ChannelErrorCode::Closed:
        return "channel_closed";
      case ChannelErrorCode::Empty:
        return "channel_empty";
      case ChannelErrorCode::Full:
        return "channel_full";
      case ChannelErrorCode::WaiterLimitExceeded:
        return "channel_waiter_limit_exceeded";
    }
    return "channel_unknown";
  }

  [[nodiscard]] constexpr std::string_view message() const noexcept {
    switch (code) {
      case ChannelErrorCode::Closed:
        return "async channel is closed";
      case ChannelErrorCode::Empty:
        return "async channel is empty";
      case ChannelErrorCode::Full:
        return "async channel is full";
      case ChannelErrorCode::WaiterLimitExceeded:
        return "async channel waiter limit exceeded";
    }
    return "unknown async channel error";
  }

  friend constexpr bool operator==(const AsyncChannelError&, const AsyncChannelError&) noexcept = default;
  friend constexpr bool operator==(const AsyncChannelError& lhs, ChannelErrorCode rhs) noexcept {
    return lhs.code == rhs;
  }
};

struct AsyncChannelOptions {
  static constexpr std::size_t kDefaultMaxWaiters = 1024;

  std::size_t capacity = 1;
  std::size_t max_send_waiters = kDefaultMaxWaiters;
  std::size_t max_receive_waiters = kDefaultMaxWaiters;
};

// Single-threaded, coroutine-only bounded async channel with same-thread inline
// continuations. Not thread-safe; callers must not access or resume across threads.
template <AsyncChannelElement T>
class AsyncChannel {
 private:
  enum class WaiterOutcome : std::uint8_t {
    Pending = 0,
    Ok,
    Closed,
    WaiterLimitExceeded,
  };

  struct WaiterNode {
    WaiterNode* prev = nullptr;
    WaiterNode* next = nullptr;
    bool queued = false;
    WaiterOutcome outcome = WaiterOutcome::Pending;
    std::coroutine_handle<> handle{};
    std::optional<T> value{};

    [[nodiscard]] std::coroutine_handle<> take_handle() noexcept {
      return std::exchange(handle, {});
    }
  };

  struct WaiterList {
    WaiterNode* head = nullptr;
    WaiterNode* tail = nullptr;
    std::size_t count = 0;

    [[nodiscard]] bool empty() const noexcept { return count == 0; }
    [[nodiscard]] std::size_t size() const noexcept { return count; }

    void push_back(WaiterNode* node) noexcept {
      node->prev = tail;
      node->next = nullptr;
      if (tail != nullptr) {
        tail->next = node;
      } else {
        head = node;
      }
      tail = node;
      node->queued = true;
      ++count;
    }

    [[nodiscard]] WaiterNode* pop_front() noexcept {
      if (head == nullptr) {
        return nullptr;
      }
      WaiterNode* node = head;
      unlink(node);
      return node;
    }

    void unlink(WaiterNode* node) noexcept {
      if (!node->queued) {
        return;
      }
      if (node->prev != nullptr) {
        node->prev->next = node->next;
      } else {
        head = node->next;
      }
      if (node->next != nullptr) {
        node->next->prev = node->prev;
      } else {
        tail = node->prev;
      }
      node->prev = nullptr;
      node->next = nullptr;
      node->queued = false;
      --count;
    }
  };

  class RingBuffer {
   public:
    explicit RingBuffer(std::size_t capacity)
        : capacity_(capacity),
          slots_(capacity > 0 ? std::make_unique<std::optional<T>[]>(capacity) : nullptr) {}

    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t size() const noexcept { return count_; }
    [[nodiscard]] bool empty() const noexcept { return count_ == 0; }
    [[nodiscard]] bool full() const noexcept { return count_ == capacity_; }

    void push_back(T&& value) noexcept {
      slots_[tail_].emplace(std::move(value));
      tail_ = (tail_ + 1) % capacity_;
      ++count_;
    }

    [[nodiscard]] T pop_front() noexcept {
      T value(std::move(*slots_[head_]));
      slots_[head_].reset();
      head_ = (head_ + 1) % capacity_;
      --count_;
      return value;
    }

   private:
    std::size_t capacity_ = 0;
    std::unique_ptr<std::optional<T>[]> slots_{};
    std::size_t head_ = 0;
    std::size_t tail_ = 0;
    std::size_t count_ = 0;
  };

  struct State {
    explicit State(AsyncChannelOptions options)
        : buffer_(options.capacity),
          max_send_waiters_(options.max_send_waiters),
          max_receive_waiters_(options.max_receive_waiters) {}

    [[nodiscard]] std::optional<ChannelErrorCode> try_send_immediate(T& value) noexcept {
      if (closed_) {
        return ChannelErrorCode::Closed;
      }
      if (WaiterNode* receiver = receive_waiters_.pop_front()) {
        receiver->value.emplace(std::move(value));
        receiver->outcome = WaiterOutcome::Ok;
        const auto handle = receiver->take_handle();
        if (handle) {
          handle.resume();
        }
        return std::nullopt;
      }
      if (!buffer_.full()) {
        buffer_.push_back(std::move(value));
        return std::nullopt;
      }
      return ChannelErrorCode::Full;
    }

    [[nodiscard]] std::optional<ChannelErrorCode> try_receive_immediate(
        std::optional<T>& out) noexcept {
      if (!buffer_.empty()) {
        out.emplace(buffer_.pop_front());
        if (!closed_) {
          promote_waiting_sender();
        }
        return std::nullopt;
      }
      if (closed_) {
        return ChannelErrorCode::Closed;
      }
      if (WaiterNode* sender = send_waiters_.pop_front()) {
        out.emplace(std::move(*sender->value));
        sender->value.reset();
        sender->outcome = WaiterOutcome::Ok;
        const auto handle = sender->take_handle();
        if (handle) {
          handle.resume();
        }
        return std::nullopt;
      }
      return ChannelErrorCode::Empty;
    }

    void promote_waiting_sender() noexcept {
      if (WaiterNode* sender = send_waiters_.pop_front()) {
        buffer_.push_back(std::move(*sender->value));
        sender->value.reset();
        sender->outcome = WaiterOutcome::Ok;
        const auto handle = sender->take_handle();
        if (handle) {
          handle.resume();
        }
      }
    }

    void close() noexcept {
      if (std::exchange(closed_, true)) {
        return;
      }
      drain_waiters_closed(send_waiters_);
      drain_waiters_closed(receive_waiters_);
    }

    static void drain_waiters_closed(WaiterList& list) noexcept {
      while (WaiterNode* waiter = list.pop_front()) {
        waiter->value.reset();
        waiter->outcome = WaiterOutcome::Closed;
        const auto handle = waiter->take_handle();
        if (handle) {
          handle.resume();
        }
      }
    }

    RingBuffer buffer_;
    std::size_t max_send_waiters_ = 0;
    std::size_t max_receive_waiters_ = 0;
    WaiterList send_waiters_{};
    WaiterList receive_waiters_{};
    bool closed_ = false;
  };

 public:
  using value_type = T;
  using error_type = AsyncChannelError;
  using send_result = std::expected<void, AsyncChannelError>;
  using receive_result = std::expected<T, AsyncChannelError>;

  class SendAwaiter : private WaiterNode {
   public:
    SendAwaiter(const SendAwaiter&) = delete;
    SendAwaiter& operator=(const SendAwaiter&) = delete;
    SendAwaiter(SendAwaiter&&) = delete;
    SendAwaiter& operator=(SendAwaiter&&) = delete;

    ~SendAwaiter() {
      if (this->queued && state_) {
        state_->send_waiters_.unlink(this);
      }
      this->handle = {};
      this->value.reset();
    }

    [[nodiscard]] bool await_ready() noexcept {
      if (!state_) {
        this->value.reset();
        this->outcome = WaiterOutcome::Closed;
        return true;
      }
      std::shared_ptr<State> guard = state_;
      const auto err = guard->try_send_immediate(*this->value);
      if (!err.has_value()) {
        this->value.reset();
        this->outcome = WaiterOutcome::Ok;
        return true;
      }
      if (*err == ChannelErrorCode::Closed) {
        this->value.reset();
        this->outcome = WaiterOutcome::Closed;
        return true;
      }
      if (guard->send_waiters_.size() >= guard->max_send_waiters_) {
        this->value.reset();
        this->outcome = WaiterOutcome::WaiterLimitExceeded;
        return true;
      }
      return false;
    }

    [[nodiscard]] bool await_suspend(std::coroutine_handle<> coroutine) noexcept {
      if (!coroutine || !state_) {
        this->value.reset();
        this->outcome = WaiterOutcome::Closed;
        return false;
      }
      this->handle = coroutine;
      state_->send_waiters_.push_back(this);
      return true;
    }

    [[nodiscard]] send_result await_resume() noexcept {
      switch (this->outcome) {
        case WaiterOutcome::Ok:
          return {};
        case WaiterOutcome::WaiterLimitExceeded:
          return std::unexpected(AsyncChannelError{ChannelErrorCode::WaiterLimitExceeded});
        case WaiterOutcome::Closed:
        case WaiterOutcome::Pending:
          return std::unexpected(AsyncChannelError{ChannelErrorCode::Closed});
      }
      return std::unexpected(AsyncChannelError{ChannelErrorCode::Closed});
    }

   private:
    friend class AsyncChannel;

    SendAwaiter(std::shared_ptr<State> state, T&& val) noexcept
        : state_(std::move(state)) {
      this->value.emplace(std::move(val));
    }

    std::shared_ptr<State> state_{};
  };

  class ReceiveAwaiter : private WaiterNode {
   public:
    ReceiveAwaiter(const ReceiveAwaiter&) = delete;
    ReceiveAwaiter& operator=(const ReceiveAwaiter&) = delete;
    ReceiveAwaiter(ReceiveAwaiter&&) = delete;
    ReceiveAwaiter& operator=(ReceiveAwaiter&&) = delete;

    ~ReceiveAwaiter() {
      if (this->queued && state_) {
        state_->receive_waiters_.unlink(this);
      }
      this->handle = {};
      this->value.reset();
    }

    [[nodiscard]] bool await_ready() noexcept {
      if (!state_) {
        this->outcome = WaiterOutcome::Closed;
        return true;
      }
      std::shared_ptr<State> guard = state_;
      const auto err = guard->try_receive_immediate(this->value);
      if (!err.has_value()) {
        this->outcome = WaiterOutcome::Ok;
        return true;
      }
      if (*err == ChannelErrorCode::Closed) {
        this->outcome = WaiterOutcome::Closed;
        return true;
      }
      if (guard->receive_waiters_.size() >= guard->max_receive_waiters_) {
        this->outcome = WaiterOutcome::WaiterLimitExceeded;
        return true;
      }
      return false;
    }

    [[nodiscard]] bool await_suspend(std::coroutine_handle<> coroutine) noexcept {
      if (!coroutine || !state_) {
        this->outcome = WaiterOutcome::Closed;
        return false;
      }
      this->handle = coroutine;
      state_->receive_waiters_.push_back(this);
      return true;
    }

    [[nodiscard]] receive_result await_resume() noexcept {
      switch (this->outcome) {
        case WaiterOutcome::Ok:
          if (this->value.has_value()) {
            T out(std::move(*this->value));
            this->value.reset();
            return out;
          }
          return std::unexpected(AsyncChannelError{ChannelErrorCode::Closed});
        case WaiterOutcome::WaiterLimitExceeded:
          return std::unexpected(AsyncChannelError{ChannelErrorCode::WaiterLimitExceeded});
        case WaiterOutcome::Closed:
        case WaiterOutcome::Pending:
          return std::unexpected(AsyncChannelError{ChannelErrorCode::Closed});
      }
      return std::unexpected(AsyncChannelError{ChannelErrorCode::Closed});
    }

   private:
    friend class AsyncChannel;

    explicit ReceiveAwaiter(std::shared_ptr<State> state) noexcept
        : state_(std::move(state)) {}

    std::shared_ptr<State> state_{};
  };

  AsyncChannel() : AsyncChannel(AsyncChannelOptions{}) {}

  explicit AsyncChannel(AsyncChannelOptions options)
      : state_(std::make_shared<State>(options)) {}

  explicit AsyncChannel(
      std::size_t capacity,
      std::size_t max_send_waiters = AsyncChannelOptions::kDefaultMaxWaiters,
      std::size_t max_receive_waiters = AsyncChannelOptions::kDefaultMaxWaiters)
      : AsyncChannel(AsyncChannelOptions{
            .capacity = capacity,
            .max_send_waiters = max_send_waiters,
            .max_receive_waiters = max_receive_waiters,
        }) {}

  AsyncChannel(const AsyncChannel&) = delete;
  AsyncChannel& operator=(const AsyncChannel&) = delete;

  AsyncChannel(AsyncChannel&& other) noexcept
      : state_(std::move(other.state_)) {}

  AsyncChannel& operator=(AsyncChannel&& other) noexcept {
    if (this != &other) {
      close();
      state_ = std::move(other.state_);
    }
    return *this;
  }

  ~AsyncChannel() {
    close();
  }

  [[nodiscard]] SendAwaiter send(T value) noexcept {
    return SendAwaiter(state_, std::move(value));
  }

  [[nodiscard]] ReceiveAwaiter receive() noexcept {
    return ReceiveAwaiter(state_);
  }

  [[nodiscard]] send_result try_send(const T& value)
    requires std::copy_constructible<T>
  {
    if (!state_) {
      return std::unexpected(AsyncChannelError{ChannelErrorCode::Closed});
    }
    std::shared_ptr<State> guard = state_;
    if (guard->closed_) {
      return std::unexpected(AsyncChannelError{ChannelErrorCode::Closed});
    }
    if (guard->receive_waiters_.empty() && guard->buffer_.full()) {
      return std::unexpected(AsyncChannelError{ChannelErrorCode::Full});
    }
    T copy(value);
    const auto err = guard->try_send_immediate(copy);
    if (err.has_value()) {
      return std::unexpected(AsyncChannelError{*err});
    }
    return {};
  }

  [[nodiscard]] send_result try_send(T&& value) noexcept {
    if (!state_) {
      return std::unexpected(AsyncChannelError{ChannelErrorCode::Closed});
    }
    std::shared_ptr<State> guard = state_;
    const auto err = guard->try_send_immediate(value);
    if (err.has_value()) {
      return std::unexpected(AsyncChannelError{*err});
    }
    return {};
  }

  [[nodiscard]] receive_result try_receive() noexcept {
    if (!state_) {
      return std::unexpected(AsyncChannelError{ChannelErrorCode::Closed});
    }
    std::shared_ptr<State> guard = state_;
    std::optional<T> out{};
    const auto err = guard->try_receive_immediate(out);
    if (err.has_value()) {
      return std::unexpected(AsyncChannelError{*err});
    }
    return std::move(*out);
  }

  void close() noexcept {
    if (!state_) {
      return;
    }
    std::shared_ptr<State> guard = state_;
    guard->close();
  }

  [[nodiscard]] bool is_closed() const noexcept {
    return !state_ || state_->closed_;
  }

  [[nodiscard]] bool is_drained() const noexcept {
    return is_closed() && empty();
  }

  [[nodiscard]] std::size_t capacity() const noexcept {
    return state_ ? state_->buffer_.capacity() : 0;
  }

  [[nodiscard]] std::size_t size() const noexcept {
    return state_ ? state_->buffer_.size() : 0;
  }

  [[nodiscard]] bool empty() const noexcept {
    return size() == 0;
  }

  [[nodiscard]] bool full() const noexcept {
    return !state_ || state_->buffer_.full();
  }

  [[nodiscard]] std::size_t send_waiter_count() const noexcept {
    return state_ ? state_->send_waiters_.size() : 0;
  }

  [[nodiscard]] std::size_t receive_waiter_count() const noexcept {
    return state_ ? state_->receive_waiters_.size() : 0;
  }

  [[nodiscard]] std::size_t max_send_waiters() const noexcept {
    return state_ ? state_->max_send_waiters_ : 0;
  }

  [[nodiscard]] std::size_t max_receive_waiters() const noexcept {
    return state_ ? state_->max_receive_waiters_ : 0;
  }

 private:
  std::shared_ptr<State> state_{};
};

}  // namespace cx::async

#endif  // CX_SUPPORT_CX_ASYNC_ASYNC_CHANNEL_HPP
