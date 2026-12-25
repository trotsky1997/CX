// SPDX-License-Identifier: Apache-2.0

#include <array>
#include <algorithm>
#include <stop_token>
#include <cassert>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>
#include <optional>
#include <expected>
#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

namespace {
struct FakeReader {
    using error_type = int;
    std::string input;
    std::size_t at{};
    std::size_t fragment{1};
    std::stop_source* stop = nullptr;
    std::size_t stop_at = 0;
    std::size_t calls = 0;

    cx::Result<cx::io::Read, int> read_some(cx::MutableBytes out) {
        ++calls;
        const std::size_t count = std::min({out.size(), fragment, input.size() - at});
        for (std::size_t i = 0; i < count; ++i)
            out[i] = static_cast<std::byte>(static_cast<unsigned char>(input[at + i]));
        at += count;
        if (stop && at >= stop_at) stop->request_stop();
        return cx::io::Read{count, at == input.size()};
    }
};

void test_owned_result_retention() {
    std::vector<cx::io::OwnedLine> retained;
    {
        FakeReader reader{"caf\xC3\xA9\r\nnext\nlast", 0, 8};
        cx::io::OwnedLineStreamOptions options;
        options.line.buffer_bytes = 8;
        options.line.max_line_bytes = 16;
        options.max_source_bytes = reader.input.size();
        cx::io::OwnedLineStream stream(reader, options);
        for (int i = 0; i < 3; ++i) {
            auto next = stream.next();
            assert(next && *next);
            retained.push_back(std::move(**next));
        }
        const auto calls = reader.calls;
        auto end = stream.next();
        assert(end && !*end);
        assert(reader.calls == calls); // Exact source budget already observed EOF.
        reader.input.assign(reader.input.size(), '?');
        assert(retained.front().text.utf8() == "caf\xC3\xA9");
    }
    // All source/scratch storage has been released; the line values own text.
    assert(retained.size() == 3);
    assert(retained[0].text.utf8() == "caf\xC3\xA9" &&
           retained[0].source_offset == 0 && retained[0].line_number == 1 &&
           retained[0].terminated);
    assert(retained[1].text.utf8() == "next" &&
           retained[1].source_offset == 7 && retained[1].line_number == 2 &&
           retained[1].terminated);
    assert(retained[2].text.utf8() == "last" &&
           retained[2].source_offset == 12 && retained[2].line_number == 3 &&
           !retained[2].terminated);
}
void fragmented_source_error_and_owned_slice_trace() {
    using namespace cx::io;
    for (const auto fragment : {std::size_t{1},std::size_t{4}}) {
        auto retained=[&] {
            FakeReader source{std::string("A\xC3\xA9\r\n\nb\xff\n",9),0,fragment};
            OwnedLineStreamOptions options;
            options.line.buffer_bytes=4;
            options.line.max_line_bytes=6;
            options.max_source_bytes=9;
            OwnedLineStream stream(source,options);
            auto a=stream.next();
            auto empty=stream.next();
            assert(a && *a && (**a).source_offset==0 && (**a).line_number==1 &&
                   (**a).terminated && (**a).text.utf8()=="A\xC3\xA9");
            assert(empty && *empty && (**empty).source_offset==5 && (**empty).line_number==2 &&
                   (**empty).terminated && (**empty).text.empty());
            auto suffix=(**a).text.slice_bytes(1,2);
            assert(suffix && suffix->utf8()=="\xC3\xA9");
            auto bad=stream.next();
            assert(!bad && bad.error().reason==OwnedLineStreamFailure::line_reader_error);
            assert(bad.error().source_offset==6 && bad.error().line_number==3 && bad.error().line_error);
            const auto& error=*bad.error().line_error;
            assert(error.reason==LineFailure::invalid_utf8 && error.line_number==3 &&
                   error.consumed==9 && error.progressKnown && error.text_byte_offset==1);
            const auto calls=source.calls;
            assert(calls==(fragment==1 ? 9 : 3));
            assert(!stream.next() && source.calls==calls && source.at==9);
            source.input.assign(9,'?');
            std::cout << "TRACE owned_line fragment=" << fragment << " read_calls=" << calls
                      << " offsets=0,5 invalid_line=" << bad.error().line_number
                      << " line_start=" << bad.error().source_offset
                      << " relative_error=" << *error.text_byte_offset
                      << " absolute_error=" << bad.error().source_offset+*error.text_byte_offset
                      << " confirmed=" << error.consumed << " repeated_reads=0\n";
            return std::pair{std::move(*suffix),std::move(bad.error())};
        }();
        // Both the original line owner and borrowed reader/scratch are gone.
        assert(retained.first.utf8()=="\xC3\xA9" && retained.first.code_points()==1);
        assert(retained.second.source_offset==6 && retained.second.line_number==3 &&
               retained.second.line_error->text_byte_offset==1);
        std::cout << "TRACE owned_line retained_subslice_bytes=" << retained.first.byte_size()
                  << " retained_scalars=" << retained.first.code_points() << " retained_error_line="
                  << retained.second.line_number << '\n';
    }
    FakeReader budget{"a\nxy\n",0,4};
    OwnedLineStreamOptions options;
    options.line.buffer_bytes=4;
    options.line.max_line_bytes=6;
    options.max_source_bytes=4;
    OwnedLineStream stream(budget,options);
    auto first=stream.next();
    assert(first && *first && (**first).text.utf8()=="a" && (**first).source_offset==0);
    auto exhausted=stream.next();
    assert(!exhausted && exhausted.error().reason==OwnedLineStreamFailure::byte_budget_exceeded &&
           exhausted.error().source_offset==2 && exhausted.error().line_number==2);
    assert(budget.calls==1 && budget.at==4);
    assert(!stream.next() && budget.calls==1);
    std::cout << "TRACE owned_line budget_confirmed=" << budget.at << " read_calls=" << budget.calls
              << " partial_line_start=" << exhausted.error().source_offset
              << " partial_line_number=" << exhausted.error().line_number << " repeated_reads=0\n";
}
}

int main() {
    test_owned_result_retention();
    fragmented_source_error_and_owned_slice_trace();
    FakeReader reader{"one\r\ntwo\nlast", 0, 1};
    cx::io::OwnedLineStreamOptions options;
    options.line.buffer_bytes = 3;
    options.line.max_line_bytes = 16;
    cx::io::OwnedLineStream stream(reader, options);

    auto first = stream.next();
    assert(first && *first && (**first).text.utf8() == "one");
    assert((**first).source_offset == 0 && (**first).terminated);
    auto second = stream.next();
    assert(second && *second && (**second).text.utf8() == "two");
    assert((**second).source_offset == 5 && (**second).terminated);
    auto third = stream.next();
    assert(third && *third && (**third).text.utf8() == "last");
    assert((**third).source_offset == 9 && !(**third).terminated);
    auto end = stream.next();
    assert(end && !*end);

    FakeReader limited{"abc\ndef", 0, 2};
    options.max_source_bytes = 4;
    cx::io::OwnedLineStream bounded(limited, options);
    auto line = bounded.next();
    assert(line && *line && (**line).text.utf8() == "abc");
    auto exhausted = bounded.next();
    assert(!exhausted && exhausted.error().reason ==
           cx::io::OwnedLineStreamFailure::byte_budget_exceeded);

    FakeReader no_final{"tail", 0, 2};
    options.max_source_bytes = 16;
    options.allow_final_incomplete_line = false;
    cx::io::OwnedLineStream strict(no_final, options);
    auto ignored = strict.next();
    assert(ignored && !*ignored);

    options.allow_final_incomplete_line = true;
    // Cancellation during a successful LF-only read must win over emission.
    std::stop_source on_delimiter;
    FakeReader cancelled{"a\n", 0, 1, &on_delimiter, 2};
    cx::io::OwnedLineStream cancelled_stream(cancelled, options, on_delimiter.get_token());
    auto stopped = cancelled_stream.next();
    assert(!stopped && stopped.error().reason == cx::io::OwnedLineStreamFailure::cancelled);
    assert(stopped.error().source_offset == 0 && stopped.error().line_number == 1);
    assert(cancelled.calls == 2 && cancelled.at == 2);
    assert(!cancelled_stream.next() && cancelled.calls == 2);

    // Also observe cancellation during a successful zero-byte EOF read.
    std::stop_source on_eof;
    FakeReader empty{"", 0, 1, &on_eof, 0};
    cx::io::OwnedLineStream empty_stream(empty, options, on_eof.get_token());
    auto eof_stopped = empty_stream.next();
    assert(!eof_stopped && eof_stopped.error().reason == cx::io::OwnedLineStreamFailure::cancelled);
    assert(empty.calls == 1);

    // Contrast the same LF input without a stop request.
    FakeReader ordinary{"a\n", 0, 1};
    cx::io::OwnedLineStream ordinary_stream(ordinary, options);
    auto normal = ordinary_stream.next();
    assert(normal && *normal && (**normal).terminated && (**normal).text.utf8() == "a");
    assert(ordinary.calls == 2);
}
