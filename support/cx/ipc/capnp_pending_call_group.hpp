// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/ipc/capnp_multiplex.hpp>
#include <map>
#include <optional>
#include <stop_token>
#include <utility>
namespace cx::ipc {
// Exclusive, single-threaded, caller-pumped ownership of calls. The supplied
// multiplexer outlives this group. Limits include completed, untaken results.
// A stopped pump interrupts that wait; close() explicitly ends every call.
// A session accepts correlated replies only, not unsolicited notifications.
template<class Multiplexer> class BasicCapnpPendingCallGroup {
public:
    explicit BasicCapnpPendingCallGroup(Multiplexer& multiplexer,std::size_t max_calls=128,
        std::size_t max_result_bytes=16u*1024u*1024u)
        :multiplexer_(multiplexer),max_calls_(max_calls),max_result_bytes_(max_result_bytes){}
    BasicCapnpPendingCallGroup(const BasicCapnpPendingCallGroup&)=delete;
    BasicCapnpPendingCallGroup& operator=(const BasicCapnpPendingCallGroup&)=delete;
    ~BasicCapnpPendingCallGroup(){close();}
    SessionResult<std::uint64_t> submit(CapnpMethodId method,::cx::Bytes message,std::stop_token stop={}){
        if(closed_||stop.stop_requested())return cancelled<std::uint64_t>();
        if(entries_.size()>=max_calls_)return limited<std::uint64_t>();
        try{
            auto id=multiplexer_.submit(method,message,stop);if(!id)return std::unexpected(id.error());
            if(!entries_.try_emplace(*id).second){close();return std::unexpected(SessionError{SessionDiagnostic{SessionFault::invalid_id,method}});}
            ++pending_;return *id;
        }catch(...){close();throw;}
    }
    SessionResult<void> pump(std::stop_token stop={}){
        if(closed_||stop.stop_requested())return cancelled<void>();
        if(!pending_)return {};
        return complete_pump(multiplexer_.pump(stop));
    }
    SessionResult<void> pump_for(std::chrono::milliseconds timeout,std::stop_token stop={})
        requires requires(Multiplexer& m){m.pump_for(timeout,stop);}{
        if(closed_||stop.stop_requested())return cancelled<void>();
        if(!pending_)return {};
        return complete_pump(multiplexer_.pump_for(timeout,stop));
    }
    SessionResult<std::optional<::cx::Buffer>> take(std::uint64_t id){
        auto entry=entries_.find(id);
        if(entry==entries_.end())return std::optional<::cx::Buffer>{};
        if(!entry->second){
            if(!closed_)return std::optional<::cx::Buffer>{};
            entries_.erase(entry);return cancelled<std::optional<::cx::Buffer>>();
        }
        auto result=std::move(*entry->second);entries_.erase(entry);
        if(!result)return std::unexpected(std::move(result.error()));
        retained_bytes_-=result->size();
        return std::optional<::cx::Buffer>{std::move(*result)};
    }
    SessionResult<bool> cancel(std::uint64_t id,std::stop_token stop={}){
        if(stop.stop_requested())return cancelled<bool>();
        auto entry=entries_.find(id);if(entry==entries_.end()||entry->second)return false;
        auto result=multiplexer_.cancel(id,stop);
        if(!result)return std::unexpected(result.error());
        entry->second.emplace(cancelled<::cx::Buffer>());--pending_;return true;
    }
    SessionResult<bool> cancel_for(std::uint64_t id,std::chrono::milliseconds timeout,std::stop_token stop={})
        requires requires(Multiplexer& m){m.cancel_for(id,timeout,stop);}{
        if(stop.stop_requested())return cancelled<bool>();
        auto entry=entries_.find(id);if(entry==entries_.end()||entry->second)return false;
        auto result=multiplexer_.cancel_for(id,timeout,stop);
        if(!result)return std::unexpected(result.error());
        entry->second.emplace(cancelled<::cx::Buffer>());--pending_;return true;
    }
    void close() noexcept{
        if(closed_)return;closed_=true;multiplexer_.close();
        for(auto& [id,result]:entries_)if(!result)result.emplace(cancelled<::cx::Buffer>());
        pending_=0;
    }
    std::size_t pending() const noexcept{return pending_;}
    std::size_t retained() const noexcept{return entries_.size();}
    std::size_t retained_bytes() const noexcept{return retained_bytes_;}
    bool closed() const noexcept{return closed_;}
private:
    template<class T>static SessionResult<T> cancelled(){return std::unexpected(SessionError{SessionDiagnostic{SessionFault::cancelled,{}}});}
    template<class T>static SessionResult<T> limited(){return std::unexpected(SessionError{Error{ErrorCode::limit,"capnp-call-group","retained call or response byte limit reached"}});}
    void fail_pending(const SessionError& error){
        closed_=true;multiplexer_.close();pending_=0;
        for(auto& [id,result]:entries_)if(!result)result.emplace(std::unexpected(error));
    }
    SessionResult<void> complete_pump(SessionResult<std::optional<RequestMultiplexer::Event>> event){
        if(!event){
            const auto* transport=std::get_if<Error>(&event.error());
            const auto* diagnostic=std::get_if<SessionDiagnostic>(&event.error());
            const bool interrupted=(transport&&(transport->code==ErrorCode::timeout||transport->code==ErrorCode::interrupted))||
                (diagnostic&&diagnostic->fault==SessionFault::cancelled);
            if(!interrupted)fail_pending(event.error());
            return std::unexpected(event.error());
        }
        if(*event&&(**event).kind==RequestMultiplexer::Event::Kind::notification){
            SessionError error=SessionDiagnostic{SessionFault::wrong_kind,{}};
            fail_pending(error);return std::unexpected(std::move(error));
        }
        collect();return {};
    }
    void collect(){
        for(auto& [id,result]:entries_){
            if(result)continue;
            auto response=multiplexer_.take(id);
            if(!response){result.emplace(std::unexpected(std::move(response.error())));--pending_;}
            else if(*response){
                if((**response).size()>max_result_bytes_-retained_bytes_)result.emplace(limited<::cx::Buffer>());
                else{retained_bytes_+=(**response).size();result.emplace(std::move(**response));}
                --pending_;
            }
        }
    }
    Multiplexer& multiplexer_;
    std::map<std::uint64_t,std::optional<SessionResult<::cx::Buffer>>> entries_;
    std::size_t max_calls_,max_result_bytes_,pending_=0,retained_bytes_=0;
    bool closed_=false;
};
using CapnpPendingCallGroup=BasicCapnpPendingCallGroup<CapnpMultiplexer>;
extern template class BasicCapnpPendingCallGroup<CapnpMultiplexer>;
} // namespace cx::ipc
