// SPDX-License-Identifier: Apache-2.0
#include "shared_mailbox.hpp"
#include <algorithm>

namespace cx::ipc {
Result<SharedMailbox> SharedMailbox::create(std::string_view name,std::size_t capacity) {
    const std::string stem(name);
    auto record=SharedRecord::create(stem+".mailbox",capacity);
    if(!record)return std::unexpected(record.error());
    auto event=NamedEvent::create(stem+".mailbox.event",EventReset::automatic);
    if(!event)return std::unexpected(event.error());
    return SharedMailbox(std::move(*record),std::move(*event));
}
Result<SharedMailbox> SharedMailbox::open(std::string_view name,std::size_t capacity,
    std::chrono::milliseconds timeout,std::stop_token stop) {
    const std::string stem(name);
    auto record=SharedRecord::open(stem+".mailbox",capacity,timeout,stop);
    if(!record)return std::unexpected(record.error());
    auto event=NamedEvent::open(stem+".mailbox.event",EventReset::automatic);
    if(!event)return std::unexpected(event.error());
    return SharedMailbox(std::move(*record),std::move(*event));
}
Result<void> SharedMailbox::publish(::cx::Bytes bytes,std::chrono::milliseconds timeout,std::stop_token stop) {
    auto result=record_.publish(bytes,timeout,stop);
    if(!result)return result;
    return available_.signal();
}
Result<std::optional<SharedRecordSnapshot>> SharedMailbox::receive(std::chrono::milliseconds timeout,std::stop_token stop) {
    using Clock=std::chrono::steady_clock;
    if(!valid())return std::unexpected(Error{ErrorCode::closed,"shared_mailbox.receive","Mailbox is closed"});
    if(timeout.count()<0)return std::unexpected(Error{ErrorCode::timeout,"shared_mailbox.receive","Invalid negative timeout"});
    const auto start=Clock::now();
    auto remaining=[&] {
        const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start);
        return elapsed>=timeout?std::chrono::milliseconds::zero():timeout-elapsed;
    };
    for(;;) {
        if(stop.stop_requested())return std::unexpected(Error{ErrorCode::interrupted,"shared_mailbox.receive","Operation stopped"});
        auto snapshot=record_.read(remaining(),stop);
        if(!snapshot)return std::unexpected(snapshot.error());
        if(*snapshot && (**snapshot).generation!=last_generation_) {
            last_generation_=(**snapshot).generation;
            return std::move(*snapshot);
        }
        const auto left=remaining();
        if(left==std::chrono::milliseconds::zero())return std::optional<SharedRecordSnapshot>{};
        auto ready=available_.wait_for(left,stop);
        if(!ready)return std::unexpected(ready.error());
        if(!*ready) {
            // The producer may have published just before the deadline.
            auto final=record_.read(std::chrono::milliseconds::zero(),stop);
            if(!final)return std::unexpected(final.error());
            if(*final && (**final).generation!=last_generation_) {
                last_generation_=(**final).generation;return std::move(*final);
            }
            return std::optional<SharedRecordSnapshot>{};
        }
    }
}
}

