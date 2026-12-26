#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/core/bounded_utf8.hpp>
#include <cx/test/native_test_storage.hpp>

namespace cx::test {

enum class NativeTestState : int {unrun,passed,failed};
enum class NativeTestStatus : int {
    ok,invalid_id,invalid_name,invalid_callback,duplicate_id,duplicate_name,
    capacity,already_running,already_run
};

struct NativeTestResult {
    int id=0;
    ByteBuffer name;
    NativeTestState state=NativeTestState::unrun;
    unsigned int assertions=0;
    unsigned int failures=0;
    bool assertion_limit=false;
    bool diagnostic_valid=true;
    ByteBuffer first_diagnostic;
};

struct NativeTestSummary {
    unsigned int registered=0;
    unsigned int executed=0;
    unsigned int passed=0;
    unsigned int failed=0;
    unsigned int assertions=0;
    unsigned int failures=0;
    unsigned int limited_cases=0;
    unsigned int empty_cases=0;
    unsigned int invalid_diagnostic_cases=0;
    [[nodiscard]] bool all_passed() const noexcept {
        return registered!=0u&&registered==executed&&passed==executed&&failed==0u;
    }
};

class NativeTestRegistry;
class NativeTestCase {
    NativeTestResultStorage counts_{0u,0u,0u,0u};
    ByteBuffer first_diagnostic_;
    friend class NativeTestRegistry;
    NativeTestCase() noexcept = default;
    void finish(NativeTestResult& result) const noexcept {
        result.assertions=counts_[0];result.failures=counts_[1];
        result.assertion_limit=counts_[2]!=0u;result.diagnostic_valid=counts_[3]==0u;
        (void)result.first_diagnostic.try_replace(first_diagnostic_);
        result.state=(result.assertions!=0u&&result.failures==0u&&!result.assertion_limit)?
            NativeTestState::passed:NativeTestState::failed;
    }
public:
    NativeTestCase(const NativeTestCase&)=delete;
    NativeTestCase& operator=(const NativeTestCase&)=delete;
    [[nodiscard]] static constexpr unsigned int assertion_capacity() noexcept {return 64u;}
    // Count only admitted assertions. The first refused assertion marks the
    // case as limited/failed even if all admitted assertions passed.
    // First failed diagnostic is a checked owning UTF-8 value; no truncation,
    // no synthetic message and no access to later failure messages.
    [[nodiscard]] bool expect(bool condition,const ByteBuffer& diagnostic) noexcept {
        if(counts_[0]==assertion_capacity()){counts_[2]=1u;return false;}
        ++counts_[0];
        if(condition)return true;
        ++counts_[1];
        if(counts_[1]==1u) {
            if(!validate_utf8(diagnostic).valid()||!first_diagnostic_.try_replace(diagnostic))
                counts_[3]=1u;
        }
        return false;
    }
    [[nodiscard]] bool expect(bool condition) noexcept {
        ByteBuffer no_diagnostic;
        return expect(condition,no_diagnostic);
    }
};

using NativeTestFunction=void (*)(NativeTestCase&) noexcept;

namespace native_test_detail {
inline bool valid_name(const ByteBuffer& name) noexcept {
    if(name.size()<1||name.size()>32)return false;
    for(int i=0;i<name.size();++i) {
        unsigned int c=0;
        if(!name.try_read(i,c))return false;
        const bool alpha=(c>=65u&&c<=90u)||(c>=97u&&c<=122u);
        const bool digit=c>=48u&&c<=57u;
        if(!(alpha||digit||c==95u||(i!=0&&(c==45u||c==46u))))return false;
    }
    return true;
}
inline bool equal_name(const ByteBuffer& a,const ByteBuffer& b) noexcept {
    if(a.size()!=b.size())return false;
    for(int i=0;i<a.size();++i) {
        unsigned int x=0,y=0;
        if(!a.try_read(i,x)||!b.try_read(i,y)||x!=y)return false;
    }
    return true;
}
}

// Explicit task-authored in-process fixture callbacks only. Registration
// order is execution order. This owns the registry, result names and fresh
// per-case assertion state; arbitrary callback code is not sandboxed, nor
// is external/shared caller state isolated or a Strict indirect-call claim.
class NativeTestRegistry {
    NativeTestFunction callbacks_[8]{};
    NativeTestResult results_[8];
    int count_=0;
    int capacity_=8;
    bool running_=false;
    bool completed_=false;
public:
    NativeTestRegistry() noexcept = default;
    NativeTestRegistry(const NativeTestRegistry&)=delete;
    NativeTestRegistry& operator=(const NativeTestRegistry&)=delete;
    [[nodiscard]] static constexpr int maximum_capacity() noexcept {return 8;}
    [[nodiscard]] int size() const noexcept {return count_;}
    [[nodiscard]] int capacity() const noexcept {return capacity_;}
    [[nodiscard]] bool completed() const noexcept {return completed_;}
    [[nodiscard]] bool try_set_capacity(int n) noexcept {
        if(count_!=0||running_||completed_||n<0||n>maximum_capacity())return false;
        capacity_=n;return true;
    }
    [[nodiscard]] NativeTestStatus register_case(int id,const ByteBuffer& name,NativeTestFunction callback) noexcept {
        if(running_)return NativeTestStatus::already_running;
        if(completed_)return NativeTestStatus::already_run;
        if(id<=0)return NativeTestStatus::invalid_id;
        if(!native_test_detail::valid_name(name))return NativeTestStatus::invalid_name;
        if(!callback)return NativeTestStatus::invalid_callback;
        for(int i=0;i<count_;++i) {
            if(results_[i].id==id)return NativeTestStatus::duplicate_id;
            if(native_test_detail::equal_name(results_[i].name,name))return NativeTestStatus::duplicate_name;
        }
        if(count_==capacity_)return NativeTestStatus::capacity;
        if(!results_[count_].name.try_replace(name))return NativeTestStatus::invalid_name;
        results_[count_].id=id;callbacks_[count_]=callback;++count_;
        return NativeTestStatus::ok;
    }
    // A completed run returns ok even when real cases fail; all_passed()
    // is the separate predicate. An empty suite is not a passing suite.
    [[nodiscard]] NativeTestStatus run(NativeTestSummary& output) noexcept {
        if(running_)return NativeTestStatus::already_running;
        if(completed_)return NativeTestStatus::already_run;
        running_=true;
        NativeTestSummary summary;
        summary.registered=static_cast<unsigned int>(count_);
        for(int i=0;i<count_;++i) {
            NativeTestCase state;
            callbacks_[i](state);
            NativeTestResult& result=results_[i];
            state.finish(result);
            ++summary.executed;
            if(result.state==NativeTestState::passed)++summary.passed;
            else ++summary.failed;
            summary.assertions+=result.assertions;
            summary.failures+=result.failures;
            if(result.assertion_limit)++summary.limited_cases;
            if(result.assertions==0u)++summary.empty_cases;
            if(!result.diagnostic_valid)++summary.invalid_diagnostic_cases;
        }
        running_=false;completed_=true;output=summary;
        return NativeTestStatus::ok;
    }
    [[nodiscard]] bool try_result(int index,NativeTestResult& output) const noexcept {
        if(!completed_||index<0||index>=count_)return false;
        output=results_[index];return true;
    }
};
}
