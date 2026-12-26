#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "byte_buffer.hpp"

namespace cx {
// Concrete bounded byte-oriented CSV record. Error offsets are zero-based
// input positions for decode and would-be output positions for encode.
enum class ScalarCsvStatus {
    ok, unexpected_quote, invalid_character, invalid_line_end, truncated_quote,
    truncated_crlf, unexpected_after_quote, trailing_record, capacity, invalid_record
};
struct ScalarCsvWork {
    int bytes_read;
    int bytes_written;
    int fields;
    int quote_bytes;
    int quoted_fields;
    int escaped_quotes;
    int record_terminators;
    int error_offset;
};

class ScalarCsvRecord {
    enum class State { start, unquoted, quoted, after_quote, expect_lf, done };
    ByteStorage payload_;
    int starts_[8];
    int lengths_[8];
    int quoted_[8];
    int payload_size_;
    int field_count_;

    static void reset_work(ScalarCsvWork& work) noexcept {
        work.bytes_read=0;work.bytes_written=0;work.fields=0;work.quote_bytes=0;
        work.quoted_fields=0;work.escaped_quotes=0;work.record_terminators=0;
        work.error_offset=-1;
    }
    static ScalarCsvStatus fail(ScalarCsvStatus status,int offset,ScalarCsvWork& work) noexcept {
        work.error_offset=offset;return status;
    }
    // ASCII printable text plus opaque non-ASCII bytes; encoding validity
    // belongs to the separate UTF-8 API. Never silently accept NUL/control.
    static bool text_byte(unsigned int byte) noexcept {
        return byte>=32u&&byte!=127u&&byte<=255u;
    }
    bool append_payload(unsigned int byte,ScalarCsvWork& work) noexcept {
        if(payload_size_>=64||byte>255u)return false;
        payload_[payload_size_]=static_cast<unsigned char>(byte);
        ++payload_size_;++work.bytes_written;return true;
    }
    bool finish(int start,bool quoted,ScalarCsvWork& work) noexcept {
        if(field_count_>=8||start<0||start>payload_size_)return false;
        starts_[field_count_]=start;lengths_[field_count_]=payload_size_-start;
        quoted_[field_count_]=quoted?1:0;
        ++field_count_;++work.fields;return true;
    }
    void commit(const ScalarCsvRecord& staged) noexcept {
        for(int i=0;i<staged.payload_size_;++i)payload_[i]=staged.payload_[i];
        for(int i=0;i<staged.field_count_;++i){
            starts_[i]=staged.starts_[i];lengths_[i]=staged.lengths_[i];quoted_[i]=staged.quoted_[i];
        }
        payload_size_=staged.payload_size_;field_count_=staged.field_count_;
    }
    static bool emit(ByteBuffer& output,unsigned int byte,ScalarCsvWork& work) noexcept {
        if(!output.try_append(byte))return false;
        ++work.bytes_written;if(byte==34u)++work.quote_bytes;
        return true;
    }
public:
    ScalarCsvRecord() noexcept : payload_size_(0),field_count_(0) {}
    ScalarCsvRecord(const ScalarCsvRecord&)=delete;
    ScalarCsvRecord& operator=(const ScalarCsvRecord&)=delete;
    int field_count() const noexcept {return field_count_;}
    int payload_size() const noexcept {return payload_size_;}
    int field_capacity() const noexcept {return 8;}
    int payload_capacity() const noexcept {return 64;}
    bool field_info(int field,int& length,bool& quoted) const noexcept {
        if(field<0||field>=field_count_)return false;
        length=lengths_[field];quoted=quoted_[field]!=0;return true;
    }
    bool try_byte(int field,int offset,unsigned int& out) const noexcept {
        if(field<0||field>=field_count_||offset<0||offset>=lengths_[field])return false;
        // Both descriptors were constructed from the bounded staged payload.
        int index=starts_[field]+offset;
        if(index<0||index>=payload_size_)return false;
        out=static_cast<unsigned int>(payload_[index]);return true;
    }
    // Decode exactly one record, optionally terminated by CRLF. The prior
    // record remains untouched until a complete valid record is accepted.
    ScalarCsvStatus decode(const ByteBuffer& input,ScalarCsvWork& work) noexcept {
        reset_work(work);
        ScalarCsvRecord staged;
        State state=State::start;
        int start=0;
        bool was_quoted=false;
        const int size=input.size();
        for(int i=0;i<size;++i){
            unsigned int byte=0u;
            if(!input.try_read(i,byte))return fail(ScalarCsvStatus::invalid_record,i,work);
            ++work.bytes_read;
            if(byte==34u)++work.quote_bytes;
            if(state==State::done)return fail(ScalarCsvStatus::trailing_record,i,work);
            if(state==State::expect_lf){
                if(byte!=10u)return fail(ScalarCsvStatus::invalid_line_end,i,work);
                ++work.record_terminators;state=State::done;continue;
            }
            if(state==State::quoted){
                if(byte==34u){state=State::after_quote;continue;}
                if(byte!=13u&&byte!=10u&&!text_byte(byte))
                    return fail(ScalarCsvStatus::invalid_character,i,work);
                if(!staged.append_payload(byte,work))return fail(ScalarCsvStatus::capacity,i,work);
                continue;
            }
            if(state==State::after_quote&&byte==34u){
                if(!staged.append_payload(34u,work))return fail(ScalarCsvStatus::capacity,i,work);
                ++work.escaped_quotes;state=State::quoted;continue;
            }
            // These are field separators only outside a quoted field.
            if(byte==44u||byte==13u){
                if(!staged.finish(start,was_quoted,work))return fail(ScalarCsvStatus::capacity,i,work);
                if(byte==13u){state=State::expect_lf;continue;}
                if(staged.field_count_==8)return fail(ScalarCsvStatus::capacity,i+1,work);
                start=staged.payload_size_;was_quoted=false;state=State::start;continue;
            }
            if(byte==10u)return fail(ScalarCsvStatus::invalid_line_end,i,work);
            if(state==State::after_quote)return fail(ScalarCsvStatus::unexpected_after_quote,i,work);
            if(byte==34u){
                if(state!=State::start)return fail(ScalarCsvStatus::unexpected_quote,i,work);
                was_quoted=true;++work.quoted_fields;state=State::quoted;continue;
            }
            if(!text_byte(byte))return fail(ScalarCsvStatus::invalid_character,i,work);
            if(!staged.append_payload(byte,work))return fail(ScalarCsvStatus::capacity,i,work);
            state=State::unquoted;
        }
        if(state==State::quoted)return fail(ScalarCsvStatus::truncated_quote,size,work);
        if(state==State::expect_lf)return fail(ScalarCsvStatus::truncated_crlf,size,work);
        if(state!=State::done&&!staged.finish(start,was_quoted,work))
            return fail(ScalarCsvStatus::capacity,size,work);
        commit(staged);return ScalarCsvStatus::ok;
    }
    // Serialize the accepted fields, preserving their actual quoted form.
    // Destination logical capacity is honored and no partial bytes publish.
    ScalarCsvStatus encode(ByteBuffer& output,bool terminate_crlf,ScalarCsvWork& work) const noexcept {
        reset_work(work);
        if(field_count_==0)return fail(ScalarCsvStatus::invalid_record,0,work);
        ByteBuffer staged;
        if(!staged.try_set_capacity(output.capacity()))return fail(ScalarCsvStatus::capacity,0,work);
        for(int field=0;field<field_count_;++field){
            if(field!=0&&!emit(staged,44u,work))return fail(ScalarCsvStatus::capacity,work.bytes_written,work);
            bool quote=quoted_[field]!=0;
            if(quote){
                if(!emit(staged,34u,work))return fail(ScalarCsvStatus::capacity,work.bytes_written,work);
                ++work.quoted_fields;
            }
            for(int j=0;j<lengths_[field];++j){
                unsigned int byte=0u;
                if(!try_byte(field,j,byte))return fail(ScalarCsvStatus::invalid_record,work.bytes_written,work);
                ++work.bytes_read;
                if(!emit(staged,byte,work))return fail(ScalarCsvStatus::capacity,work.bytes_written,work);
                if(quote&&byte==34u){
                    if(!emit(staged,34u,work))return fail(ScalarCsvStatus::capacity,work.bytes_written,work);
                    ++work.escaped_quotes;
                }
            }
            if(quote&&!emit(staged,34u,work))return fail(ScalarCsvStatus::capacity,work.bytes_written,work);
            ++work.fields;
        }
        if(terminate_crlf){
            if(!emit(staged,13u,work)||!emit(staged,10u,work))
                return fail(ScalarCsvStatus::capacity,work.bytes_written,work);
            ++work.record_terminators;
        }
        if(!output.try_replace(staged))return fail(ScalarCsvStatus::capacity,work.bytes_written,work);
        return ScalarCsvStatus::ok;
    }
    template<class I,class L,class Q> bool field_info(I,L&,Q&) const=delete;
    template<class F,class I,class O> bool try_byte(F,I,O&) const=delete;
};
} // namespace cx

