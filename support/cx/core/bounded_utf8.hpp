#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "byte_buffer.hpp"

namespace cx {
enum class Utf8Error {
    none, invalid_offset, truncated, invalid_lead, invalid_continuation,
    overlong, surrogate, out_of_range
};

struct Utf8DecodeResult {
    Utf8Error error;
    unsigned int scalar;
    unsigned int consumed;
    unsigned int examined;
    unsigned int error_offset;
    [[nodiscard]] bool valid() const noexcept { return error == Utf8Error::none; }
};

struct Utf8Validation {
    Utf8Error error;
    unsigned int scalars;
    unsigned int examined;
    unsigned int error_offset;
    [[nodiscard]] bool valid() const noexcept { return error == Utf8Error::none; }
};

// Decode a single scalar at a byte offset. An error consumes no scalar/bytes
// for the caller, but reports each actually read byte (including the offending
// byte). Truncation reports the first missing offset; success reports the next
// byte offset and exact code-unit width. No raw pointer or allocation.
[[nodiscard]] inline Utf8DecodeResult decode_utf8(const ByteBuffer& input,
                                                  unsigned int offset) noexcept {
    const unsigned int length = static_cast<unsigned int>(input.size());
    if (offset > length) return {Utf8Error::invalid_offset,0u,0u,0u,offset};
    unsigned int lead = 0;
    if (!input.try_read(static_cast<int>(offset),lead))
        return {Utf8Error::truncated,0u,0u,0u,offset};
    unsigned int examined = 1;
    if (lead <= 0x7fu) return {Utf8Error::none,lead,1u,examined,offset+1u};
    if (lead == 0xc0u || lead == 0xc1u)
        return {Utf8Error::overlong,0u,0u,examined,offset};
    if (lead >= 0xf5u && lead <= 0xf7u)
        return {Utf8Error::out_of_range,0u,0u,examined,offset};
    unsigned int width=0,scalar=0;
    if (lead >= 0xc2u && lead <= 0xdfu) {width=2;scalar=lead&0x1fu;}
    else if (lead >= 0xe0u && lead <= 0xefu) {width=3;scalar=lead&0x0fu;}
    else if (lead >= 0xf0u && lead <= 0xf4u) {width=4;scalar=lead&0x07u;}
    else return {Utf8Error::invalid_lead,0u,0u,examined,offset};

    for (unsigned int i=1;i<width;++i) {
        const unsigned int at=offset+i;
        unsigned int byte=0;
        if (!input.try_read(static_cast<int>(at),byte))
            return {Utf8Error::truncated,0u,0u,examined,at};
        ++examined;
        if (byte<0x80u || byte>0xbfu)
            return {Utf8Error::invalid_continuation,0u,0u,examined,at};
        if (i==1) {
            if ((lead==0xe0u && byte<0xa0u) || (lead==0xf0u && byte<0x90u))
                return {Utf8Error::overlong,0u,0u,examined,at};
            if (lead==0xedu && byte>=0xa0u)
                return {Utf8Error::surrogate,0u,0u,examined,at};
            if (lead==0xf4u && byte>0x8fu)
                return {Utf8Error::out_of_range,0u,0u,examined,at};
        }
        scalar=(scalar<<6u)|(byte&0x3fu);
    }
    return {Utf8Error::none,scalar,width,examined,offset+width};
}

// One sequential pass; sum the actual reads made by each decode. Empty input
// is valid. On failure scalars counts only the complete preceding scalars.
[[nodiscard]] inline Utf8Validation validate_utf8(const ByteBuffer& input) noexcept {
    unsigned int offset=0,scalars=0,examined=0;
    const unsigned int length=static_cast<unsigned int>(input.size());
    while (offset<length) {
        Utf8DecodeResult result=decode_utf8(input,offset);
        examined+=result.examined;
        if (!result.valid()) return {result.error,scalars,examined,result.error_offset};
        offset+=result.consumed;
        ++scalars;
    }
    return {Utf8Error::none,scalars,examined,offset};
}

// Encode one Unicode scalar in shortest form. Reject surrogate/out-of-range
// values and insufficient room before any byte is appended. Roll back the
// logical size if a checked append unexpectedly fails; old prefix is intact.
[[nodiscard]] inline bool append_utf8_scalar(ByteBuffer& output,
                                              unsigned int scalar) noexcept {
    if (scalar>0x10ffffu || (scalar>=0xd800u && scalar<=0xdfffu)) return false;
    unsigned int bytes[4]{0u,0u,0u,0u};
    int width=0;
    if (scalar<=0x7fu) {width=1;bytes[0]=scalar;}
    else if (scalar<=0x7ffu) {
        width=2;bytes[0]=0xc0u|(scalar>>6u);bytes[1]=0x80u|(scalar&0x3fu);
    } else if (scalar<=0xffffu) {
        width=3;bytes[0]=0xe0u|(scalar>>12u);
        bytes[1]=0x80u|((scalar>>6u)&0x3fu);bytes[2]=0x80u|(scalar&0x3fu);
    } else {
        width=4;bytes[0]=0xf0u|(scalar>>18u);
        bytes[1]=0x80u|((scalar>>12u)&0x3fu);
        bytes[2]=0x80u|((scalar>>6u)&0x3fu);bytes[3]=0x80u|(scalar&0x3fu);
    }
    const int before=output.size();
    if (width>output.capacity()-before) return false;
    for (int i=0;i<width;++i) {
        if (!output.try_append(bytes[i])) {
            (void)output.try_truncate(before);
            return false;
        }
    }
    return true;
}

// Validated text owns the same byte storage. Only complete validated UTF-8
// sequences may enter. Embedded U+0000 is a normal scalar, no sentinel.
// Byte offsets are not character counts; decode_at rejects a continuation
// as a starting byte. No mutable byte borrow is exposed.
class Utf8Text {
    ByteBuffer bytes_;
public:
    [[nodiscard]] int byte_size() const noexcept { return bytes_.size(); }
    [[nodiscard]] int capacity() const noexcept { return bytes_.capacity(); }
    [[nodiscard]] bool empty() const noexcept { return bytes_.size()==0; }
    [[nodiscard]] bool try_set_capacity(int capacity) noexcept {
        return bytes_.try_set_capacity(capacity);
    }
    [[nodiscard]] bool try_append_scalar(unsigned int scalar) noexcept {
        return append_utf8_scalar(bytes_,scalar);
    }
    [[nodiscard]] bool try_append_utf8(const ByteBuffer& input) noexcept {
        if (input.size()>bytes_.capacity()-bytes_.size()) return false;
        if (!validate_utf8(input).valid()) return false;
        return bytes_.try_append_bytes(input);
    }
    [[nodiscard]] bool try_replace_utf8(const ByteBuffer& input) noexcept {
        if (input.size()>bytes_.capacity() || !validate_utf8(input).valid()) return false;
        return bytes_.try_replace(input);
    }
    [[nodiscard]] Utf8DecodeResult decode_at(unsigned int offset) const noexcept {
        return decode_utf8(bytes_,offset);
    }
    [[nodiscard]] Utf8Validation validate() const noexcept { return validate_utf8(bytes_); }
    void clear() noexcept { bytes_.clear(); }
};
} // namespace cx
