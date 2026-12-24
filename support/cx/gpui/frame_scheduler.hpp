#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>

namespace cx::gpui {

// Single-UI-thread frame scheduling. Time is supplied by the caller so frame
// eligibility and wake deadlines can be driven deterministically.
class FrameScheduler {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    struct Ticket {
        std::uint64_t id{};
        std::uint64_t generation{};

        friend bool operator==(const Ticket&, const Ticket&) = default;
    };

    FrameScheduler() = default;
    FrameScheduler(const FrameScheduler&) = delete;
    FrameScheduler& operator=(const FrameScheduler&) = delete;

    // Marks the scene dirty. Requests made while a frame is rendering receive
    // a newer generation and therefore remain pending after that frame ends.
    void request_redraw() noexcept {
        ++generation_;
        if (generation_ == 0) {
            ++generation_;
        }
    }

    // Replaces or clears the optional animation deadline. A deadline in the
    // past makes a frame immediately eligible; it does not cause polling.
    void set_animation_deadline(std::optional<TimePoint> deadline) noexcept {
        animation_deadline_ = deadline;
    }

    [[nodiscard]] std::optional<Ticket> begin_frame(TimePoint now) noexcept {
        if (closed_ || in_flight_) {
            return std::nullopt;
        }
        const bool deadline_due = animation_deadline_ && *animation_deadline_ <= now;
        if (generation_ == rendered_generation_ && !deadline_due) {
            return std::nullopt;
        }

        Ticket ticket{next_ticket_++, generation_};
        if (next_ticket_ == 0) {
            ++next_ticket_;
        }
        in_flight_ = ticket;
        if (deadline_due) {
            consumed_deadline_ = animation_deadline_;
            animation_deadline_.reset();
        } else {
            consumed_deadline_.reset();
        }
        return ticket;
    }

    // Returns false for stale, canceled, or already completed tickets. A failed
    // frame remains dirty; a consumed animation deadline is also restored unless
    // a newer deadline has since been installed.
    bool complete(Ticket ticket, bool success) noexcept {
        if (!in_flight_ || *in_flight_ != ticket) {
            return false;
        }
        if (success) {
            rendered_generation_ = std::max(rendered_generation_, ticket.generation);
        } else if (consumed_deadline_ && !animation_deadline_) {
            animation_deadline_ = consumed_deadline_;
        }
        in_flight_.reset();
        consumed_deadline_.reset();
        return true;
    }

    // Cancels the active frame, if any. Its generation remains dirty for retry.
    void cancel() noexcept {
        in_flight_.reset();
        if (consumed_deadline_ && !animation_deadline_) {
            animation_deadline_ = consumed_deadline_;
        }
        consumed_deadline_.reset();
    }

    // Closes permanently and invalidates any active ticket.
    void close() noexcept {
        closed_ = true;
        cancel();
        animation_deadline_.reset();
    }

    [[nodiscard]] std::optional<TimePoint> next_wake(TimePoint now) const noexcept {
        if (closed_ || in_flight_) {
            return std::nullopt;
        }
        if (generation_ != rendered_generation_) {
            return now;
        }
        if (!animation_deadline_) {
            return std::nullopt;
        }
        return std::max(now, *animation_deadline_);
    }

    [[nodiscard]] bool closed() const noexcept { return closed_; }
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }

private:
    std::uint64_t generation_{};
    std::uint64_t rendered_generation_{};
    std::uint64_t next_ticket_{1};
    std::optional<Ticket> in_flight_;
    std::optional<TimePoint> animation_deadline_;
    std::optional<TimePoint> consumed_deadline_;
    bool closed_{};
};

} // namespace cx::gpui
