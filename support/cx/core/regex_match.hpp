#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "bounded_regex.hpp"

namespace cx {
enum class RegexMatchMode { full, prefix, search };
enum class RegexMatchStatus { matched, no_match, invalid_program, budget_exceeded };

struct RegexMatchResult {
    RegexMatchStatus status = RegexMatchStatus::no_match;
    int begin = -1;
    int end = -1;
    unsigned int program_checks = 0;
    unsigned int state_visits = 0;
    unsigned int epsilon_visits = 0;
    unsigned int transition_checks = 0;
    unsigned int transition_matches = 0;
    unsigned int input_bytes = 0;
    unsigned int work_steps = 0;
    [[nodiscard]] bool matched() const noexcept { return status==RegexMatchStatus::matched; }
};

namespace regex_match_detail {
// All state and origin lists have exactly the public 64-state storage bound.
// At each input position, seeds are ordered by nondecreasing origin. Finish
// one seed's complete iterative epsilon closure before considering the next;
// the first visit to a state therefore has its least possible origin.
// A generation stamp deduplicates every state for that position, including
// cycles. Consuming successors retain the same origin order. A new search
// seed is appended after those successors, not restarted from each offset.
class Execution {
    RegexInstruction states_[64];
    RegexStateStorage seen_{};
    RegexStateStorage pending_;
    RegexStateStorage active_;
    RegexStateStorage active_origin_;
    RegexStateStorage seeds_;
    RegexStateStorage seed_origin_;
    int count_=0, start_=0;
    int pending_count_=0, active_count_=0, seed_count_=0;
    int best_start_=-1, best_end_=-1;
    RegexMatchMode mode_;
    unsigned int budget_;
    RegexMatchResult& result_;

    bool charge() noexcept {
        if(result_.work_steps>=budget_)return false;
        ++result_.work_steps;
        return true;
    }
    bool link(int state) const noexcept {return state>=0&&state<count_;}
    RegexMatchStatus finish(RegexMatchStatus status) noexcept {
        result_.status=status;
        if(status==RegexMatchStatus::matched){result_.begin=best_start_;result_.end=best_end_;}
        else {result_.begin=-1;result_.end=-1;}
        return status;
    }
    // Charge actual enqueue attempts (including duplicates) and stamp at
    // enqueue, so at most count_ states can be pending in any closure.
    bool offer(int state,int epoch) noexcept {
        if(!charge())return false;
        if(seen_[state]==epoch)return true;
        seen_[state]=epoch;
        pending_[pending_count_++]=state;
        return true;
    }
    void accept(int origin,int position,int length) noexcept {
        if(mode_==RegexMatchMode::full&&position!=length)return;
        if(best_start_<0||origin<best_start_||(origin==best_start_&&position>best_end_)){
            best_start_=origin;best_end_=position;
        }
    }
    bool closure(int seed,int origin,int position,int length) noexcept {
        const int epoch=position+1;
        pending_count_=0;
        if(!offer(seed,epoch))return false;
        while(pending_count_>0){
            if(!charge())return false;
            const int id=pending_[--pending_count_];
            ++result_.state_visits;
            const RegexInstruction& state=states_[id];
            if(state.op==RegexOp::byte||state.op==RegexOp::any){
                active_[active_count_]=id;
                active_origin_[active_count_++]=origin;
            }else if(state.op==RegexOp::accept){
                accept(origin,position,length);
            }else{
                ++result_.epsilon_visits;
                if(state.op==RegexOp::split){
                    if(!offer(state.second,epoch)||!offer(state.first,epoch))return false;
                }else if(state.op==RegexOp::jump||
                         (state.op==RegexOp::begin&&position==0)||
                         (state.op==RegexOp::end&&position==length)){
                    if(!offer(state.first,epoch))return false;
                }
            }
        }
        return true;
    }
public:
    Execution(RegexMatchMode mode,unsigned int budget,RegexMatchResult& result) noexcept
        :mode_(mode),budget_(budget>32768u?32768u:budget),result_(result){}

    RegexMatchStatus run(const RegexProgram& program,const ByteBuffer& input) noexcept {
        count_=program.size();start_=program.start();
        const int length=input.size();
        if(count_<=0||count_>64||!link(start_)||length<0||length>64||
           (mode_!=RegexMatchMode::full&&mode_!=RegexMatchMode::prefix&&mode_!=RegexMatchMode::search))
            return finish(RegexMatchStatus::invalid_program);
        int accepts=0;
        // Snapshot each actual typed instruction exactly once and verify all
        // used targets before any array indexing. Failed/empty compilation
        // cannot be mistaken for an executable program.
        for(int i=0;i<count_;++i){
            if(!charge())return finish(RegexMatchStatus::budget_exceeded);
            if(!program.try_state(i,states_[i]))return finish(RegexMatchStatus::invalid_program);
            ++result_.program_checks;
            const RegexInstruction& state=states_[i];
            if(state.op==RegexOp::accept){
                ++accepts;
                if(state.first!=-1||state.second!=-1)return finish(RegexMatchStatus::invalid_program);
            }else if(state.op==RegexOp::split){
                if(!link(state.first)||!link(state.second))return finish(RegexMatchStatus::invalid_program);
            }else if(state.op==RegexOp::byte||state.op==RegexOp::any||
                     state.op==RegexOp::jump||state.op==RegexOp::begin||state.op==RegexOp::end){
                if(!link(state.first)||state.second!=-1||
                   (state.op==RegexOp::byte&&state.byte>255u))
                    return finish(RegexMatchStatus::invalid_program);
            }else return finish(RegexMatchStatus::invalid_program);
        }
        if(accepts!=1)return finish(RegexMatchStatus::invalid_program);
        for(int position=0;position<=length;++position){
            active_count_=0;
            for(int i=0;i<seed_count_;++i)
                if(!closure(seeds_[i],seed_origin_[i],position,length))
                    return finish(RegexMatchStatus::budget_exceeded);
            if(mode_==RegexMatchMode::search||position==0)
                if(!closure(start_,position,position,length))
                    return finish(RegexMatchStatus::budget_exceeded);
            if(position==length)break;
            seed_count_=0;
            if(active_count_==0){
                if(mode_!=RegexMatchMode::search)break;
                continue;
            }
            if(!charge())return finish(RegexMatchStatus::budget_exceeded);
            unsigned int byte=0;
            if(!input.try_read(position,byte))return finish(RegexMatchStatus::invalid_program);
            ++result_.input_bytes;
            for(int i=0;i<active_count_;++i){
                if(!charge())return finish(RegexMatchStatus::budget_exceeded);
                ++result_.transition_checks;
                const RegexInstruction& state=states_[active_[i]];
                if((state.op==RegexOp::byte&&state.byte==byte)||
                   (state.op==RegexOp::any&&byte!=10u)){
                    ++result_.transition_matches;
                    seeds_[seed_count_]=state.first;
                    seed_origin_[seed_count_++]=active_origin_[i];
                }
            }
        }
        return finish(best_start_<0?RegexMatchStatus::no_match:RegexMatchStatus::matched);
    }
};
} // namespace regex_match_detail

// Byte-oriented matching. full requires the entire input; prefix chooses the
// longest match at offset zero; search chooses least beginning and, among
// matches from that beginning, greatest end. End is exclusive. Anchors are
// absolute input start/end and dot excludes LF, but not NUL or CR. No capture
// or Unicode semantics. State-set traversal is iterative and bounded:
// per input position at most S state visits, S consuming checks and at most
// 3S+1 enqueue attempts. Program validation costs S; input reads at most N.
// Work charges precisely those checks/attempts/visits/reads, with a fixed
// upper cap of 32768. No partial match is returned after budget exhaustion.
[[nodiscard]] inline RegexMatchStatus match_regex(const RegexProgram& program,
    const ByteBuffer& input,RegexMatchMode mode,RegexMatchResult& result,
    unsigned int budget=32768u) noexcept {
    result=RegexMatchResult{};
    regex_match_detail::Execution execution(mode,budget,result);
    return execution.run(program,input);
}
} // namespace cx
