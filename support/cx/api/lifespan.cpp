// SPDX-License-Identifier: Apache-2.0
#include "lifespan.hpp"

namespace cx::api {

std::optional<LifespanError> LifespanSession::close() noexcept {
    std::optional<LifespanError> first_error;
    while(!cleanups_.empty()) {
        const auto index=cleanups_.size()-1;
        auto cleanup=std::move(cleanups_.back());
        cleanups_.pop_back();
        if(!cleanup) continue;
        try { cleanup(); }
        catch(...) {
            if(!first_error)
                first_error=LifespanError{LifespanStage::shutdown,index,
                    std::current_exception(),{}};
        }
    }
    return first_error;
}

bool LifespanRegistry::add(LifespanHook hook) {
    if(!hook) return false;
    hooks_.push_back(std::move(hook));
    return true;
}

std::expected<LifespanSession,LifespanError> LifespanRegistry::start() const {
    LifespanSession session;
    std::size_t index=0;
    try {
        session.cleanups_.reserve(hooks_.size());
        for(const auto& hook:hooks_) {
            session.cleanups_.push_back(hook());
            ++index;
        }
    } catch(...) {
        auto failure=std::current_exception();
        auto rollback=session.close();
        return std::unexpected(LifespanError{LifespanStage::startup,index,
            std::move(failure),rollback?rollback->failure:std::exception_ptr{}});
    }
    return std::move(session);
}

} // namespace cx::api
