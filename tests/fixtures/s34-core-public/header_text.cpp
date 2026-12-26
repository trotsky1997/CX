#include <cx/core/byte_buffer.hpp>
#include <cx/core/byte_text.hpp>
#include <cx/core/bounded_utf8.hpp>
#include <cx/core/scalar_csv.hpp>

extern "C" int header_text() noexcept {
    cx::ByteBuffer bytes;
    if (!cx::append_utf8_scalar(bytes,0x1f642u) || !bytes.try_append(0) || bytes.size()!=5) return -1;
    auto valid=cx::validate_utf8(bytes);
    cx::ByteText text(bytes);
    unsigned byte=99;
    if (!valid.valid() || valid.scalars!=2 || valid.examined!=5 || text.byte_size()!=5 ||
        !text.try_read(4,byte) || byte!=0) return -2;
    cx::ByteBuffer csv,encoded;
    unsigned wire[8]{34,65,44,66,34,44,67,68};
    for (int i=0;i<8;++i) if (!csv.try_append(wire[i])) return -3;
    cx::ScalarCsvRecord record;
    cx::ScalarCsvWork work{};
    if (record.decode(csv,work)!=cx::ScalarCsvStatus::ok || record.field_count()!=2 ||
        record.payload_size()!=5 || work.bytes_read!=8 ||
        record.encode(encoded,false,work)!=cx::ScalarCsvStatus::ok || work.bytes_written!=8) return -4;
    for(int i=0;i<8;++i) if(!encoded.try_read(i,byte)||byte!=wire[i])return -5;
    return 11;
}
