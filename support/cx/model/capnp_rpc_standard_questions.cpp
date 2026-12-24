// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_standard_questions.hpp"

#include <limits>

namespace cx::model::capnp::rpc::standard {

Questions::Questions(std::size_t max_outgoing, std::size_t max_incoming)
    : max_outgoing_(max_outgoing), max_incoming_(max_incoming) {}

Questions::Table& Questions::table(Direction direction) {
    return direction == Direction::outgoing ? outgoing_ : incoming_;
}
const Questions::Table& Questions::table(Direction direction) const {
    return direction == Direction::outgoing ? outgoing_ : incoming_;
}

Questions::Reservation Questions::insert(std::uint32_t id, Direction direction) {
    if (closed_) return {Error::closed, std::nullopt};
    auto& entries = table(direction);
    if (entries.find(id) != entries.end()) return {Error::duplicate, std::nullopt};
    const auto limit = direction == Direction::outgoing ? max_outgoing_ : max_incoming_;
    if (entries.size() >= limit || next_generation_ == 0)
        return {Error::capacity, std::nullopt};
    const auto generation = next_generation_++;
    entries.emplace(id, Entry{generation, {}});
    return {Error::none, Handle{id, generation, direction}};
}

Questions::Reservation Questions::reserve(std::uint32_t id) {
    return insert(id, Direction::outgoing);
}

Questions::Reservation Questions::reserve() {
    if (closed_) return {Error::closed, std::nullopt};
    if (outgoing_.size() >= max_outgoing_ || next_generation_ == 0 ||
        static_cast<std::uint64_t>(outgoing_.size()) >=
            (std::uint64_t{1} << 32))
        return {Error::capacity, std::nullopt};
    // At most size + 1 probes are needed while a free ID exists.
    while (outgoing_.find(next_id_) != outgoing_.end()) ++next_id_;
    const auto id = next_id_++;
    return reserve(id);
}

Questions::Reservation Questions::begin(const Bootstrap& message) {
    return insert(message.question, Direction::incoming);
}
Questions::Reservation Questions::begin(const Call& message) {
    return insert(message.question, Direction::incoming);
}

Questions::Entry* Questions::lookup(Handle handle) {
    auto& entries = table(handle.direction);
    const auto it = entries.find(handle.id);
    if (it == entries.end() || it->second.generation != handle.generation) return nullptr;
    return &it->second;
}

void Questions::retire_if_complete(Table& entries, std::uint32_t id) {
    const auto it = entries.find(id);
    if (it == entries.end()) return;
    const auto& s = it->second.state;
    // noFinishNeeded explicitly removes the requirement for a Finish.
    if (s.returned && (s.finished || s.no_finish_needed)) entries.erase(it);
}

Questions::Error Questions::receive(const Return& message) {
    if (closed_) return Error::closed;
    auto it = outgoing_.find(message.answer);
    if (it == outgoing_.end()) return Error::stale;
    auto& s = it->second.state;
    if (s.returned) return Error::duplicate;
    s.returned = true;
    s.no_finish_needed = message.no_finish_needed;
    if (message.kind == ReturnKind::canceled) s.cancelled = true;
    retire_if_complete(outgoing_, message.answer);
    return Error::none;
}

Questions::Error Questions::receive(const Finish& message) {
    if (closed_) return Error::closed;
    auto it = incoming_.find(message.question);
    if (it == incoming_.end()) return Error::stale;
    auto& s = it->second.state;
    if (s.finished) return Error::duplicate;
    s.finished = true;
    // Early Finish signals that the caller no longer needs the answer.
    if (!s.returned) s.cancelled = true;
    retire_if_complete(incoming_, message.question);
    return Error::none;
}

Questions::Error Questions::sent(Handle handle, const Finish& message) {
    if (closed_) return Error::closed;
    if (handle.direction != Direction::outgoing || handle.id != message.question)
        return Error::invalid;
    auto* entry = lookup(handle);
    if (!entry) return Error::stale;
    if (entry->state.finished) return Error::duplicate;
    entry->state.finished = true;
    retire_if_complete(outgoing_, handle.id);
    return Error::none;
}

Questions::Error Questions::sent(Handle handle, const Return& message) {
    if (closed_) return Error::closed;
    if (handle.direction != Direction::incoming || handle.id != message.answer)
        return Error::invalid;
    auto* entry = lookup(handle);
    if (!entry) return Error::stale;
    if (entry->state.returned) return Error::duplicate;
    entry->state.returned = true;
    entry->state.no_finish_needed = message.no_finish_needed;
    if (message.kind == ReturnKind::canceled) entry->state.cancelled = true;
    retire_if_complete(incoming_, handle.id);
    return Error::none;
}

Questions::Error Questions::cancel(Handle handle) {
    if (closed_) return Error::closed;
    auto* entry = lookup(handle);
    if (!entry) return Error::stale;
    if (entry->state.cancelled) return Error::duplicate;
    entry->state.cancelled = true;
    return Error::none;
}

std::optional<Questions::State> Questions::state(Handle handle) const {
    const auto& entries = table(handle.direction);
    const auto it = entries.find(handle.id);
    if (it == entries.end() || it->second.generation != handle.generation)
        return std::nullopt;
    return it->second.state;
}

std::size_t Questions::outgoing_count() const { return outgoing_.size(); }
std::size_t Questions::incoming_count() const { return incoming_.size(); }

void Questions::close() {
    closed_ = true;
    outgoing_.clear();
    incoming_.clear();
}

} // namespace cx::model::capnp::rpc::standard
