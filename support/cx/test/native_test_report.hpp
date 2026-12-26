#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "native_test.hpp"
#include <cx/model/bounded_json.hpp>

namespace cx::test {

enum class NativeTestReportStatus {ok,invalid_suite,invalid_options,invalid_model,serialization_failure,capacity};
struct NativeTestReportResult {
    NativeTestReportStatus status=NativeTestReportStatus::ok;
    unsigned int case_records=0,diagnostic_records=0,summary_records=0;
    unsigned int truncated_diagnostics=0,invalid_diagnostic_records=0;
    unsigned int model_nodes=0,json_bytes=0,escape_sequences=0;
    unsigned int candidate_bytes=0,committed_bytes=0;
};

// Bounded owned sink. No stdout, filesystem or ambient state. Replacing
// the whole report preserves the caller's configured capacity.
class NativeTestReportBuffer {
    unsigned char bytes_[4096]{};
    int size_=0,capacity_=4096;
public:
    [[nodiscard]] static constexpr int maximum_capacity() noexcept{return 4096;}
    [[nodiscard]] int size() const noexcept{return size_;}
    [[nodiscard]] int capacity() const noexcept{return capacity_;}
    void clear() noexcept{size_=0;}
    [[nodiscard]] bool try_set_capacity(int capacity) noexcept{
        if(size_!=0||capacity<0||capacity>maximum_capacity())return false;
        capacity_=capacity;return true;
    }
    [[nodiscard]] bool try_append(unsigned int byte) noexcept{
        if(byte>255u||size_==capacity_)return false;
        bytes_[size_++]=static_cast<unsigned char>(byte);return true;
    }
    [[nodiscard]] bool try_read(int index,unsigned int& byte) const noexcept{
        if(index<0||index>=size_)return false;
        byte=bytes_[index];return true;
    }
    [[nodiscard]] bool try_replace(const NativeTestReportBuffer& source) noexcept{
        if(source.size_>capacity_)return false;
        for(int i=0;i<source.size_;++i)bytes_[i]=source.bytes_[i];
        size_=source.size_;return true;
    }
};

namespace native_test_report_detail {
inline ByteBuffer literal(const char* text) noexcept{
    // Fixed authored JSON field names and status tokens only.
    ByteBuffer value;for(int i=0;text[i]!=0;++i)(void)value.try_append(static_cast<unsigned char>(text[i]));
    return value;
}
inline ByteBuffer decimal(unsigned int number) noexcept{
    unsigned int digits[10];int count=0;
    do{digits[count++]=48u+number%10u;number/=10u;}while(number!=0u);
    ByteBuffer value;while(count>0)(void)value.try_append(digits[--count]);return value;
}
inline bool root(ModelArena& model,ModelHandle& handle) noexcept{
    ByteBuffer empty;return model.add_root(ModelKind::object,false,empty,handle)==ModelStatus::ok;
}
inline bool field(ModelArena& model,ModelHandle parent,const char* name,ModelKind kind,
    bool flag,const ByteBuffer& value) noexcept{
    ModelHandle added;return model.append(parent,true,literal(name),kind,flag,value,added)==ModelStatus::ok;
}
inline bool string(ModelArena& model,ModelHandle parent,const char* name,const ByteBuffer& value) noexcept{
    return field(model,parent,name,ModelKind::string,false,value);
}
inline bool number(ModelArena& model,ModelHandle parent,const char* name,unsigned int value) noexcept{
    return field(model,parent,name,ModelKind::number,false,decimal(value));
}
inline bool boolean(ModelArena& model,ModelHandle parent,const char* name,bool value) noexcept{
    ByteBuffer empty;return field(model,parent,name,ModelKind::boolean,value,empty);
}

// A diagnostic is already validated by the registry. If a display limit
// splits a UTF-8 scalar, walk back only over its continuation octets.
// Copy the exact shown prefix; no replacement characters, no silent
// byte clipping and no claim of an original length for invalid data.
inline bool preview(const ByteBuffer& input,int limit,ByteBuffer& output,bool& truncated) noexcept{
    int shown=input.size();if(shown>limit)shown=limit;
    if(shown<input.size()){
        while(shown>0){
            unsigned int byte=0;if(!input.try_read(shown,byte))return false;
            if(byte<0x80u||byte>0xbfu)break;
            --shown;
        }
    }
    for(int i=0;i<shown;++i){
        unsigned int byte=0;if(!input.try_read(i,byte)||!output.try_append(byte))return false;
    }
    truncated=shown<input.size();return true;
}
inline bool same_summary(const NativeTestSummary& a,const NativeTestSummary& b) noexcept{
    return a.registered==b.registered&&a.executed==b.executed&&a.passed==b.passed&&a.failed==b.failed&&
           a.assertions==b.assertions&&a.failures==b.failures&&a.limited_cases==b.limited_cases&&
           a.empty_cases==b.empty_cases&&a.invalid_diagnostic_cases==b.invalid_diagnostic_cases;
}

class Serializer {
    NativeTestReportBuffer& staged_;
    NativeTestReportResult& result_;
    int diagnostic_limit_;

    bool fail(NativeTestReportStatus status) noexcept{result_.status=status;return false;}
    bool emit(const ModelArena& model) noexcept{
        JsonWire wire;JsonSerializeResult actual;
        const auto status=serialize_json(model,wire,actual);
        result_.model_nodes+=static_cast<unsigned int>(actual.nodes);
        result_.json_bytes+=static_cast<unsigned int>(actual.bytes_written);
        result_.escape_sequences+=static_cast<unsigned int>(actual.escape_sequences);
        if(status!=JsonSerializeStatus::ok)return fail(NativeTestReportStatus::serialization_failure);
        if(wire.size()+1>staged_.capacity()-staged_.size())return fail(NativeTestReportStatus::capacity);
        for(int i=0;i<wire.size();++i){
            unsigned int byte=0;
            if(!wire.try_read(i,byte)||!staged_.try_append(byte))return fail(NativeTestReportStatus::capacity);
        }
        if(!staged_.try_append(10u))return fail(NativeTestReportStatus::capacity);
        result_.candidate_bytes=static_cast<unsigned int>(staged_.size());
        return true;
    }
    bool case_record(const NativeTestResult& item) noexcept{
        ModelArena model;ModelHandle object;
        if(!root(model,object)||!string(model,object,"kind",literal("case"))||
           !number(model,object,"id",static_cast<unsigned int>(item.id))||
           !string(model,object,"name",item.name)||
           !string(model,object,"state",literal(item.state==NativeTestState::passed?"passed":"failed"))||
           !number(model,object,"assertions",item.assertions)||!number(model,object,"failures",item.failures)||
           !boolean(model,object,"assertionLimit",item.assertion_limit)||
           !boolean(model,object,"diagnosticValid",item.diagnostic_valid))return fail(NativeTestReportStatus::invalid_model);
        if(!emit(model))return false;
        ++result_.case_records;return true;
    }
    bool diagnostic_record(const NativeTestResult& item) noexcept{
        ModelArena model;ModelHandle object;bool truncated=false;
        if(!root(model,object)||!string(model,object,"kind",literal("diagnostic"))||
           !number(model,object,"id",static_cast<unsigned int>(item.id))||
           !boolean(model,object,"diagnosticValid",item.diagnostic_valid))return fail(NativeTestReportStatus::invalid_model);
        if(item.diagnostic_valid){
            ByteBuffer shown;
            if(!preview(item.first_diagnostic,diagnostic_limit_,shown,truncated)||
               !string(model,object,"message",shown)||
               !number(model,object,"originalBytes",static_cast<unsigned int>(item.first_diagnostic.size()))||
               !number(model,object,"shownBytes",static_cast<unsigned int>(shown.size()))||
               !boolean(model,object,"truncated",truncated))return fail(NativeTestReportStatus::invalid_model);
        }
        if(!emit(model))return false;
        ++result_.diagnostic_records;
        if(truncated)++result_.truncated_diagnostics;
        if(!item.diagnostic_valid)++result_.invalid_diagnostic_records;
        return true;
    }
    bool summary_record(const NativeTestSummary& summary) noexcept{
        ModelArena model;ModelHandle object;
        if(!root(model,object)||!string(model,object,"kind",literal("summary"))||
           !number(model,object,"registered",summary.registered)||!number(model,object,"executed",summary.executed)||
           !number(model,object,"passed",summary.passed)||!number(model,object,"failed",summary.failed)||
           !number(model,object,"assertions",summary.assertions)||!number(model,object,"failures",summary.failures)||
           !number(model,object,"limitedCases",summary.limited_cases)||!number(model,object,"emptyCases",summary.empty_cases)||
           !number(model,object,"invalidDiagnosticCases",summary.invalid_diagnostic_cases))
            return fail(NativeTestReportStatus::invalid_model);
        if(!emit(model))return false;
        ++result_.summary_records;return true;
    }
public:
    Serializer(NativeTestReportBuffer& staged,NativeTestReportResult& result,int diagnostic_limit) noexcept
        :staged_(staged),result_(result),diagnostic_limit_(diagnostic_limit){}
    bool run(const NativeTestRegistry& registry,const NativeTestSummary& claimed) noexcept{
        const int count=registry.size();
        if(!registry.completed()||count<0||count>8||claimed.registered!=static_cast<unsigned int>(count)||
           claimed.executed!=static_cast<unsigned int>(count))return fail(NativeTestReportStatus::invalid_suite);
        NativeTestSummary observed{};observed.registered=static_cast<unsigned int>(count);
        // The completed registry is the source of case truth. Read each
        // result once, derive counts instead of trusting a caller summary.
        for(int i=0;i<count;++i){
            NativeTestResult item;
            if(!registry.try_result(i,item)||item.id<=0||item.name.empty()||
               item.assertions>64u||item.failures>item.assertions||
               (item.assertion_limit&&item.assertions!=64u)||
               (!item.diagnostic_valid&&(!item.first_diagnostic.empty()||item.failures==0u))||
               (item.failures==0u&&!item.first_diagnostic.empty()))return fail(NativeTestReportStatus::invalid_suite);
            const bool failed=item.assertions==0u||item.failures!=0u||item.assertion_limit||!item.diagnostic_valid;
            if(item.state!=(failed?NativeTestState::failed:NativeTestState::passed))
                return fail(NativeTestReportStatus::invalid_suite);
            ++observed.executed;
            if(failed)++observed.failed;else ++observed.passed;
            observed.assertions+=item.assertions;observed.failures+=item.failures;
            if(item.assertion_limit)++observed.limited_cases;
            if(item.assertions==0u)++observed.empty_cases;
            if(!item.diagnostic_valid)++observed.invalid_diagnostic_cases;
            if(!case_record(item))return false;
            if(item.failures!=0u&&!diagnostic_record(item))return false;
        }
        if(!same_summary(observed,claimed))return fail(NativeTestReportStatus::invalid_suite);
        return summary_record(observed);
    }
};
} // namespace native_test_report_detail

// Each line is a real S37 JSON serialization; separate diagnostic records
// keep worst-case independently escaped fields bounded. A configured
// diagnostic display limit is explicit and scalar-safe. The whole sequence
// (case, optional diagnostic, final summary) commits only on success.
[[nodiscard]] inline NativeTestReportStatus serialize_test_report(const NativeTestRegistry& registry,
    const NativeTestSummary& summary,NativeTestReportBuffer& output,NativeTestReportResult& result,
    int diagnostic_byte_limit=64) noexcept{
    result=NativeTestReportResult{};
    if(diagnostic_byte_limit<0||diagnostic_byte_limit>64){
        result.status=NativeTestReportStatus::invalid_options;return result.status;
    }
    NativeTestReportBuffer staged;
    if(!staged.try_set_capacity(output.capacity())){
        result.status=NativeTestReportStatus::capacity;return result.status;
    }
    native_test_report_detail::Serializer serializer(staged,result,diagnostic_byte_limit);
    if(!serializer.run(registry,summary))return result.status;
    if(!output.try_replace(staged)){result.status=NativeTestReportStatus::capacity;return result.status;}
    result.committed_bytes=static_cast<unsigned int>(output.size());return result.status;
}
} // namespace cx::test
