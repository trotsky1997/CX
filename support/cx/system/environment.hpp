#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/core/byte_buffer.hpp>

namespace cx::system {

enum class EnvironmentStatus {
    ok, invalid_key, invalid_value, too_large, full, not_found,
    insufficient_output, invalid_index, invalid_environment, native_failure
};

namespace environment_detail {
struct Key {
    char text[32];
    int length;
};

inline bool key_character(unsigned int byte,bool first) noexcept {
    return (byte>=65u&&byte<=90u)||(byte>=97u&&byte<=122u)||byte==95u||
           (!first&&byte>=48u&&byte<=57u);
}
inline EnvironmentStatus read_key(const cx::ByteBuffer& input,Key& key) noexcept {
    const int length=input.size();
    if(length<1)return EnvironmentStatus::invalid_key;
    if(length>31)return EnvironmentStatus::too_large;
    for(int i=0;i<length;++i){
        unsigned int byte=0;
        if(!input.try_read(i,byte)||!key_character(byte,i==0))return EnvironmentStatus::invalid_key;
        key.text[i]=static_cast<char>(byte);
    }
    key.text[length]=0;key.length=length;
    return EnvironmentStatus::ok;
}
} // namespace environment_detail

// Explicit owned environment, not the process-global environment. No
// implicit inheritance, ambient lookup, global mutation or persistent raw
// borrow. At most 8 records, ASCII identifier key length 1..31, total
// key=value length <=63 before NUL. Empty values and '=' in values are valid.
// Upsert retains insertion order; failed mutations do not change any record.
class Environment {
    struct Entry { char text[64]; int key_size; int value_size; };
    Entry entries_[8]{};
    int count_=0;

    int find(const environment_detail::Key& key) const noexcept {
        for(int i=0;i<count_;++i){
            if(entries_[i].key_size!=key.length)continue;
            int j=0;
            while(j<key.length&&entries_[i].text[j]==key.text[j])++j;
            if(j==key.length)return i;
        }
        return -1;
    }
public:
    [[nodiscard]] static constexpr int maximum_entries() noexcept {return 8;}
    [[nodiscard]] static constexpr int record_capacity() noexcept {return 64;}
    [[nodiscard]] int count() const noexcept {return count_;}

    [[nodiscard]] EnvironmentStatus set(const cx::ByteBuffer& input_key,
                                         const cx::ByteBuffer& value) noexcept {
        environment_detail::Key key;
        EnvironmentStatus status=environment_detail::read_key(input_key,key);
        if(status!=EnvironmentStatus::ok)return status;
        const int length=value.size();
        if(length<0||length>63-key.length-1)return EnvironmentStatus::too_large;
        char record[64];
        for(int i=0;i<key.length;++i)record[i]=key.text[i];
        record[key.length]='=';
        for(int i=0;i<length;++i){
            unsigned int byte=0;
            if(!value.try_read(i,byte)||byte==0u)return EnvironmentStatus::invalid_value;
            record[key.length+1+i]=static_cast<char>(static_cast<unsigned char>(byte));
        }
        const int end=key.length+1+length;
        record[end]=0;
        int index=find(key);
        if(index<0){
            if(count_==maximum_entries())return EnvironmentStatus::full;
            index=count_;
        }
        Entry& entry=entries_[index];
        for(int i=0;i<=end;++i)entry.text[i]=record[i];
        entry.key_size=key.length;entry.value_size=length;
        if(index==count_)++count_;
        return EnvironmentStatus::ok;
    }

    // Exact case-sensitive owned copy. A missing key, invalid key or
    // insufficient destination capacity leaves the old output unchanged.
    [[nodiscard]] EnvironmentStatus get(const cx::ByteBuffer& input_key,
                                         cx::ByteBuffer& output) const noexcept {
        environment_detail::Key key;
        EnvironmentStatus status=environment_detail::read_key(input_key,key);
        if(status!=EnvironmentStatus::ok)return status;
        const int index=find(key);
        if(index<0)return EnvironmentStatus::not_found;
        const Entry& entry=entries_[index];
        if(entry.value_size>output.capacity())return EnvironmentStatus::insufficient_output;
        cx::ByteBuffer replacement;
        for(int i=0;i<entry.value_size;++i)
            if(!replacement.try_append(static_cast<unsigned int>(static_cast<unsigned char>(entry.text[entry.key_size+1+i]))))
                return EnvironmentStatus::native_failure;
        return output.try_replace(replacement)?EnvironmentStatus::ok:EnvironmentStatus::insufficient_output;
    }

    // Explicit synchronous copy to a caller-owned buffer, including NUL.
    // Caller supplies a valid writable region of capacity bytes; no pointer
    // escapes. All validation is done before writing any byte.
    [[nodiscard]] bool try_entry(int index,char* output,int capacity) const noexcept {
        if(index<0||index>=count_||!output)return false;
        const Entry& entry=entries_[index];
        const int bytes=entry.key_size+1+entry.value_size+1;
        if(capacity<bytes)return false;
        for(int i=0;i<bytes;++i)output[i]=entry.text[i];
        return true;
    }
};
} // namespace cx::system
