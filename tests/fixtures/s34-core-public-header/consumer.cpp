#include <cx/core.hpp>

extern "C" int core_header_provider(int input);

int main() {
    const int first = core_header_provider(7);
    const int second = core_header_provider(8);
    if (first != 42 || second != 43) return 1;

    // Actual selected public text/CSV/regex API from the installed header.
    cx::ByteBuffer input;
    if (!input.try_append('4') || !input.try_append('2') ||
        !input.try_append(',') || !input.try_append('1') ||
        !input.try_append('7')) return 2;
    cx::ScalarCsvRecord record;
    cx::ScalarCsvWork csv_work{};
    if (record.decode(input, csv_work) != cx::ScalarCsvStatus::ok ||
        record.field_count() != 2 || csv_work.bytes_read != 5) return 3;
    unsigned int a = 0, b = 0;
    if (!record.try_byte(0, 0, a) || !record.try_byte(0, 1, b) ||
        a != '4' || b != '2') return 4;
    cx::ByteBuffer extracted;
    if (!extracted.try_append(a) || !extracted.try_append(b)) return 5;
    cx::ByteText copied(extracted);
    if (!extracted.try_replace(input) || copied.byte_size() != 2) return 6;
    unsigned int read = 0;
    if (!copied.try_read(1, read) || read != '2') return 7;

    cx::Utf8Text utf8;
    if (!utf8.try_append_scalar(0u) || !utf8.try_append_scalar(0x20acu) ||
        utf8.byte_size() != 4) return 8;
    cx::Utf8Validation valid = utf8.validate();
    cx::Utf8DecodeResult euro = utf8.decode_at(1u);
    if (!valid.valid() || valid.scalars != 2u || !euro.valid() ||
        euro.scalar != 0x20acu || euro.consumed != 3u) return 9;

    cx::ByteBuffer pattern, match_input;
    if (!pattern.try_append('4') || !pattern.try_append('.') ||
        !match_input.try_append(a) || !match_input.try_append(b)) return 10;
    cx::ScalarRegex regex;
    cx::RegexCompileResult compile_work{};
    cx::RegexMatchResult match_work{};
    if (regex.compile(pattern, compile_work) != cx::RegexCompileStatus::ok ||
        regex.full_match(match_input, match_work) != cx::RegexMatchStatus::matched ||
        compile_work.states != 3 || match_work.begin != 0 ||
        match_work.end != 2 || match_work.input_bytes != 2u) return 11;
    return first;
}
