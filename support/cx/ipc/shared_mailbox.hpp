// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "shared_record.hpp"
#include "named_event.hpp"

namespace cx::ipc {
// One producer and one consumer, latest-value mailbox. Multiple publishes
// before receive can coalesce. Each received snapshot owns its payload.
class SharedMailbox {
    SharedRecord record_;
    NamedEvent available_;
    std::uint64_t last_generation_=0;
    SharedMailbox(SharedRecord record,NamedEvent available)
        : record_(std::move(record)),available_(std::move(available)) {}
public:
    SharedMailbox(SharedMailbox&&) noexcept=default;
    SharedMailbox& operator=(SharedMailbox&&) noexcept=default;
    SharedMailbox(const SharedMailbox&)=delete;
    SharedMailbox& operator=(const SharedMailbox&)=delete;

    static Result<SharedMailbox> create(std::string_view,std::size_t capacity);
    static Result<SharedMailbox> open(std::string_view,std::size_t capacity,
        std::chrono::milliseconds timeout=std::chrono::milliseconds{1000},std::stop_token stop={});
    // If signalling fails after a publish, the record has been published and
    // a later receive can still observe it directly.
    Result<void> publish(::cx::Bytes,std::chrono::milliseconds,std::stop_token={});
    // Successful empty optional means the deadline expired without a new value.
    Result<std::optional<SharedRecordSnapshot>> receive(std::chrono::milliseconds,std::stop_token={});
    bool valid()const noexcept{return record_.valid()&&available_.valid();}
    void close() noexcept {available_.close();record_.close();}
};
}

