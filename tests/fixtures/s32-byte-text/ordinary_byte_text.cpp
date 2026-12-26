#include <cx/core/byte_buffer.hpp>
#include <cx/core/byte_text.hpp>
#include <cx/core/bounded_utf8.hpp>
#include <cx/core/scalar_csv.hpp>

static bool same_bytes(const cx::ByteBuffer& first, const cx::ByteBuffer& second) {
    if (first.size() != second.size()) return false;
    for (int i=0; i<first.size(); ++i) {
        unsigned a=0, b=0;
        if (!first.try_read(i,a) || !second.try_read(i,b) || a!=b) return false;
    }
    return true;
}

static bool bytes() {
    cx::ByteBuffer b;
    if (!b.try_set_capacity(0) || !b.empty() || !b.full() || b.try_append(0)) return false;
    if (!b.try_set_capacity(64) || b.try_set_capacity(65) || b.try_set_capacity(-1)) return false;
    unsigned out=999;
    if (b.try_read(0,out) || out!=999 || b.try_append(256)) return false;
    for (int round=0; round<32; ++round) {
        for (int i=0; i<32; ++i)
            if (!b.try_append(static_cast<unsigned>((round*17+i*7)&255))) return false;
        if (!b.try_append_bytes(b) || b.size()!=64 || !b.full() || b.try_append_bytes(b)) return false;
        if (b.try_set_capacity(63) || b.try_set(-1,0) || b.try_set(64,0) || b.try_set(0,256)) return false;
        int cursor=0;
        for (int i=0; i<64; ++i) {
            const unsigned expected=static_cast<unsigned>((round*17+(i%32)*7)&255);
            if (!b.try_read(i,out) || out!=expected ||
                b.try_next(cursor).value_or(-1)!=static_cast<int>(expected) || cursor!=i+1) return false;
        }
        if (b.try_next(cursor).has_value() || cursor!=64) return false;
        if (b.try_truncate(65) || b.try_truncate(-1) || b.size()!=64) return false;
        if (!b.try_truncate(1) || b.size()!=1 || !b.try_set(0,255) || !b.try_read(0,out) || out!=255) return false;
        if (b.try_read(1,out) || out!=255) return false;
        b.clear();
    }
    cx::ByteText text;
    if (!text.try_set_capacity(2) || !text.try_append_byte(0) || !text.try_append_byte(255) ||
        text.try_append_byte(65) || text.byte_size()!=2 || !text.try_read(0,out) || out!=0 ||
        !text.try_read(1,out) || out!=255 || text.try_read(2,out) || out!=255 ||
        !text.try_truncate(0) || text.byte_size()!=0) return false;
    return true;
}

static bool check_utf8_error(unsigned a, unsigned b, unsigned c, unsigned d, int n, cx::Utf8Error kind, unsigned seen, unsigned at) {
    unsigned values[4]{a,b,c,d};
    cx::ByteBuffer invalid;
    for (int i=0; i<n; ++i) if (!invalid.try_append(values[i])) return false;
    auto dec=cx::decode_utf8(invalid,0u);
    auto validation=cx::validate_utf8(invalid);
    return dec.error==kind && dec.consumed==0 && dec.scalar==0 && dec.examined==seen && dec.error_offset==at && validation.error==kind &&
        validation.scalars==0 && validation.examined==dec.examined &&
        validation.error_offset==dec.error_offset;
}

static bool utf8() {
    const unsigned scalars[4]{0x7fu,0x7ffu,0x20acu,0x10ffffu};
    cx::ByteBuffer b;
    cx::Utf8Text text;
    for (int round=0; round<32; ++round) {
        for (int i=0; i<24; ++i) {
            const unsigned scalar=scalars[i%4];
            if (!cx::append_utf8_scalar(b,scalar) || !text.try_append_scalar(scalar)) return false;
        }
        if (!cx::append_utf8_scalar(b,0x1f642u) || !text.try_append_scalar(0x1f642u)) return false;
        if (b.size()!=64 || text.byte_size()!=64 || cx::append_utf8_scalar(b,65) ||
            text.try_append_scalar(65) || b.size()!=64 || text.byte_size()!=64) return false;
        auto valid=cx::validate_utf8(b);
        auto text_valid=text.validate();
        if (valid.error!=cx::Utf8Error::none || valid.examined!=64 || valid.scalars!=25 ||
            valid.error_offset!=64 || text_valid.error!=cx::Utf8Error::none || text_valid.examined!=64 ||
            text_valid.scalars!=25) return false;
        unsigned offset=0;
        unsigned examined=0;
        for (int i=0; i<25; ++i) {
            auto a=cx::decode_utf8(b,offset);
            auto t=text.decode_at(offset);
            const unsigned scalar=i==24?0x1f642u:scalars[i%4];
            const unsigned width=i==24?4u:static_cast<unsigned>(i%4+1);
            if (a.error!=cx::Utf8Error::none || t.error!=cx::Utf8Error::none || a.scalar!=scalar ||
                t.scalar!=scalar || a.consumed!=width || t.consumed!=width ||
                a.examined!=width || t.examined!=width || a.error_offset!=offset+width) return false;
            offset+=a.consumed;
            examined+=a.examined;
        }
        if (offset!=64 || examined!=64) return false;
        b.clear(); text.clear();
    }
    if (!check_utf8_error(0xe0,0x80,0x80,0,3,cx::Utf8Error::overlong,2,1) ||
        !check_utf8_error(0xed,0xa0,0x80,0,3,cx::Utf8Error::surrogate,2,1) ||
        !check_utf8_error(0xf4,0x90,0x80,0x80,4,cx::Utf8Error::out_of_range,2,1) ||
        !check_utf8_error(0xe2,0x28,0xa1,0,3,cx::Utf8Error::invalid_continuation,2,1) ||
        !check_utf8_error(0xf0,0x9f,0x99,0,3,cx::Utf8Error::truncated,3,3) ||
        !check_utf8_error(0x80,0,0,0,1,cx::Utf8Error::invalid_lead,1,0)) return false;
    if (!b.try_set_capacity(3) || !b.try_append(0x41) ||
        cx::append_utf8_scalar(b,0x20acu) || cx::append_utf8_scalar(b,0xd800u) ||
        cx::append_utf8_scalar(b,0x110000u) || b.size()!=1) return false;
    unsigned out=0;
    return b.try_read(0,out)&&out==0x41;
}

// One bounded RFC 4180 record carrying an opaque UTF-8 field.
static bool csv() {
    const unsigned wire[28]{65,44,34,98,44,99,34,44,34,120,34,34,121,34,44,34,109,13,10,110,34,44,240,159,153,130,13,10};
    cx::ByteBuffer input,output;
    for (int i=0;i<28;++i) if (!input.try_append(wire[i])) return false;
    cx::ScalarCsvRecord record;
    cx::ScalarCsvWork work{};
    const int lengths[5]{1,3,3,4,4};
    const unsigned payload[15]{65,98,44,99,120,34,121,109,13,10,110,240,159,153,130};
    for (int round=0;round<64;++round) {
        if (record.decode(input,work)!=cx::ScalarCsvStatus::ok ||
            record.field_count()!=5 || record.payload_size()!=15 ||
            work.bytes_read!=28 || work.bytes_written!=15 || work.quote_bytes!=8 || work.fields!=5 || work.quoted_fields!=3 ||
            work.escaped_quotes!=1 || work.record_terminators!=1 || work.error_offset!=-1) return false;
        int pos=0;
        for (int field=0;field<5;++field) {
            int length=-1; bool quoted=false;
            if (!record.field_info(field,length,quoted) || length!=lengths[field] || quoted!=(field>=1&&field<=3))
                return false;
            for (int i=0;i<length;++i) {
                unsigned value=999;
                if (!record.try_byte(field,i,value) || value!=payload[pos++]) return false;
            }
            unsigned value=999;
            if (record.try_byte(field,length,value) || value!=999) return false;
        }
        if (pos!=15 || record.encode(output,true,work)!=cx::ScalarCsvStatus::ok ||
            work.bytes_written!=28 || work.bytes_read!=15 || work.quote_bytes!=8 || work.quoted_fields!=3 || work.escaped_quotes!=1 || work.record_terminators!=1 || work.fields!=5 || work.error_offset!=-1 || !same_bytes(input,output)) return false;
        output.clear();
    }
    // Invalid records never replace the last accepted record or write output.
    cx::ByteBuffer malformed;
    if (!malformed.try_append(34) || !malformed.try_append(120)) return false;
    if (record.decode(malformed,work)!=cx::ScalarCsvStatus::truncated_quote || work.error_offset!=2 || work.bytes_read!=2 ||
        record.field_count()!=5 || record.payload_size()!=15) return false;
    malformed.clear();
    if (!malformed.try_append(65) || !malformed.try_append(13)) return false;
    if (record.decode(malformed,work)!=cx::ScalarCsvStatus::truncated_crlf || work.error_offset!=2 || work.bytes_read!=2 ||
        record.field_count()!=5 || record.payload_size()!=15) return false;
    malformed.clear();
    for (int i=0;i<9;++i) {
        if (i!=0 && !malformed.try_append(44)) return false;
        if (!malformed.try_append(65)) return false;
    }
    if (record.decode(malformed,work)!=cx::ScalarCsvStatus::capacity || work.error_offset!=16 || work.bytes_read!=16 ||
        record.field_count()!=5 || record.payload_size()!=15) return false;
    if (!output.try_set_capacity(27) || !output.try_append(99)) return false;
    if (record.encode(output,true,work)!=cx::ScalarCsvStatus::capacity || work.bytes_written!=27 || work.error_offset!=27 || output.size()!=1) return false;
    unsigned sentinel=0;
    if (!output.try_read(0,sentinel) || sentinel!=99) return false;
    output.clear();
    return output.try_set_capacity(64) && record.encode(output,true,work)==cx::ScalarCsvStatus::ok &&
        same_bytes(input,output);
}
int main() {
    if (!bytes()) return 1;
    if (!utf8()) return 2;
    if (!csv()) return 3;
    return 42;
}

