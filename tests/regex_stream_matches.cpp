// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/stream_matches.hpp>
#include <cassert>
#include <string_view>
#include <utility>

namespace {

cx::CompiledPattern compile_pattern(std::string_view source) {
    auto view = cx::TextView::check(source);
    assert(view);
    auto pattern = cx::CompiledPattern::compile(*view);
    assert(pattern);
    return std::move(*pattern);
}

void unicode_chunks() {
    cx::StreamMatches stream(compile_pattern("\xc3\xa9"));
    auto first = stream.feed("x\xc3");
    assert(first && first->empty());
    auto second = stream.feed("\xa9\xc3");
    assert(second && second->empty());
    auto third = stream.feed("\xa9\nnext\n");
    assert(third && third->size() == 2);
    const auto& record = (*third)[0];
    assert(record.source_offset == 0 && record.terminated);
    assert(record.text == "x\xc3\xa9\xc3\xa9");
    assert(record.matches.size() == 2);
    assert(record.matches[0].whole.begin == 1 && record.matches[0].whole.end == 3);
    assert(record.matches[1].whole.begin == 3 && record.matches[1].whole.end == 5);
    assert((*third)[1].source_offset == 6 && (*third)[1].matches.empty());
    auto end = stream.finish();
    assert(end && end->empty());
}

void complete_records() {
    cx::StreamMatches stream(compile_pattern("^abc$"));
    auto a = stream.feed("ab");
    assert(a && a->empty());
    auto b = stream.feed("c\nabc");
    assert(b && b->size() == 1 && (*b)[0].matches.size() == 1);
    auto end = stream.finish();
    assert(end && end->size() == 1);
    assert((*end)[0].source_offset == 4 && !(*end)[0].terminated);
    assert((*end)[0].matches.size() == 1);
    auto again = stream.finish();
    assert(again && again->empty());
    auto closed = stream.feed("x");
    assert(!closed && closed.error().code == cx::StreamMatchErrorCode::closed);
}

void incomplete_input() {
    cx::StreamMatches stream(compile_pattern("."));
    auto part = stream.feed("a\xe2\x82");
    assert(part && part->empty());
    auto end = stream.finish();
    assert(!end && end.error().code == cx::StreamMatchErrorCode::invalid_utf8);
    assert(end.error().source_offset == 1);
    auto retry = stream.feed("\xac");
    assert(!retry && retry.error().code == cx::StreamMatchErrorCode::invalid_utf8);

    cx::StreamMatchOptions options;
    options.allow_final_unterminated = false;
    cx::StreamMatches strict(compile_pattern("a"), options);
    auto pending = strict.feed("a");
    assert(pending && pending->empty());
    auto unfinished = strict.finish();
    assert(!unfinished && unfinished.error().code == cx::StreamMatchErrorCode::unterminated_record);
}

void budgets() {
    cx::StreamMatchOptions options;
    options.max_record_bytes = 2;
    options.max_source_bytes = 4;
    cx::StreamMatches record_limited(compile_pattern("a"), options);
    auto record_error = record_limited.feed("abc");
    assert(!record_error && record_error.error().code == cx::StreamMatchErrorCode::record_limit);
    assert(record_error.error().source_offset == 2);
    cx::StreamMatches source_limited(compile_pattern("a"), options);
    auto exact = source_limited.feed("aa\n\n");
    assert(exact && exact->size() == 2);
    auto source_error = source_limited.feed("x");
    assert(!source_error && source_error.error().code == cx::StreamMatchErrorCode::source_limit);
    options.max_matches = 1;
    cx::StreamMatches match_limited(compile_pattern("a"), options);
    auto one = match_limited.feed("a\n");
    assert(one && (*one)[0].matches.size() == 1);
    auto match_error = match_limited.feed("a\n");
    assert(!match_error && match_error.error().code == cx::StreamMatchErrorCode::match_limit);
}

void empty_matches_progress() {
    cx::StreamMatches stream(compile_pattern("a*"));
    auto result = stream.feed("\xc3\xa9\n");
    assert(result && result->size() == 1);
    const auto& matches = (*result)[0].matches;
    assert(matches.size() == 2);
    assert(matches[0].whole.begin == 0 && matches[0].whole.end == 0);
    assert(matches[1].whole.begin == 2 && matches[1].whole.end == 2);
}

} // namespace

int main() {
    unicode_chunks();
    complete_records();
    incomplete_input();
    budgets();
    empty_matches_progress();
    cx::StreamMatches stream(compile_pattern("a"));
    assert(stream.feed("a"));
    std::stop_source source; source.request_stop();
    auto first=stream.finish(source.get_token()); auto retry=stream.feed("\n");
    assert(!first && !retry && first.error().code == cx::StreamMatchErrorCode::cancelled);
    assert(first.error().source_offset==1 && retry.error().source_offset==1);
    assert(retry.error().code == cx::StreamMatchErrorCode::cancelled);
}
