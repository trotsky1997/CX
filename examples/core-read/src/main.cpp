// SPDX-License-Identifier: Apache-2.0
import cx.core;

int main() {
    constexpr unsigned char bytes[] = {
        0x41, 0xC3, 0xA9, 0xE5, 0xB0, 0x8F, 0x00, 0xF0, 0x9F, 0x9A, 0x80,
    };
    auto source = cx::Buffer::with_size(sizeof bytes);
    auto scratch = cx::Buffer::with_size(2);
    {
        auto target = source.bytes();
        for (decltype(target.size()) i = 0; i < sizeof bytes; ++i)
            target[i] = static_cast<cx::MutableBytes::element_type>(bytes[i]);
    }
    {
        const cx::Buffer& input = source;
        cx::io::SpanReader reader(input.bytes());
        auto text = cx::io::read_text(reader, scratch.bytes(), {.max_bytes = 11});
        auto expected = cx::Text::from_utf8("Aé小\0🚀");
        if (!text || !expected || text->byte_size() != 11 || text->code_points() != 5 ||
            text->utf8().compare(expected->utf8()) != 0 || reader.position() != 11)
            return 1;
    }
    {
        const cx::Buffer& input = source;
        cx::io::SpanReader reader(input.bytes());
        auto limited = cx::io::read_bytes(reader, scratch.bytes(), {.max_bytes = 5});
        if (limited || limited.error().reason != cx::io::ReadFailure::limit_exceeded ||
            limited.error().consumed != 6 || !limited.error().progressKnown ||
            limited.error().cause || reader.position() != 6)
            return 2;
    }
    cx::io::SpanReader empty(cx::Bytes{});
    auto zero = cx::io::read_bytes(empty, scratch.bytes(), {.max_bytes = 0});
    return zero && zero->empty() ? 0 : 3;
}
