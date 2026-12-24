// SPDX-License-Identifier: Apache-2.0
#include <cx/regex.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {

void test_real_regex_search_owns_projected_captures() {
    auto pattern = cx::TextView::check("(key)=([a-z]+)");
    assert(pattern);
    auto regex = cx::Regex::compile(*pattern);
    assert(regex);
    std::string source = "prefix key=value suffix";
    auto input = cx::TextView::check(source); assert(input);
    auto searched = cx::search_captures(*regex, *input);
    assert(searched && searched->has_value());
    source.assign(source.size(), 'x');
    auto& captures = searched->value();
    assert(*captures.capture_text(0) == "key=value");
    assert(*captures.capture_text(1) == "key");
    assert(*captures.capture_text(2) == "value");
    auto missing = cx::TextView::check("absent"); assert(missing);
    auto none = cx::search_captures(*regex, *missing);
    assert(none && !none->has_value());
    cx::RegexOptions options; options.max_output_bytes = 2;
    auto limited = cx::Regex::compile(*pattern, options); assert(limited);
    auto matching = cx::TextView::check("key=value"); assert(matching);
    auto over = cx::search_captures(*limited, *matching);
    assert(!over && std::holds_alternative<cx::RegexError>(over.error()));
    assert(std::get<cx::RegexError>(over.error()).code == cx::RegexErrorCode::output_limit);
}

std::string bytes_to_string(cx::Bytes bytes) {
    std::string out;
    for (std::byte b : bytes) {
        out.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));
    }
    return out;
}

void test_owning_extraction_and_lifetime() {
    std::string caller_input = "prefix key=value suffix";
    cx::RegexMatch match{
        cx::RegexCapture{7, 16, true},
        {
            cx::RegexCapture{7, 10, true},
            cx::RegexCapture{11, 16, true},
        },
    };

    auto projected = cx::CaptureProjection::extract(match, caller_input);
    assert(projected.has_value());

    // Mutate and release the caller-owned UTF-8 buffer to verify ownership.
    std::fill(caller_input.begin(), caller_input.end(), 'Z');
    caller_input.clear();
    caller_input.shrink_to_fit();

    assert(projected->count() == 3);
    assert(projected->group_count() == 2);

    auto whole_text = projected->capture_text(0);
    assert(whole_text.has_value() && *whole_text == "key=value");
    auto g1_text = projected->capture_text(1);
    assert(g1_text.has_value() && *g1_text == "key");
    auto g2_text = projected->capture_text(2);
    assert(g2_text.has_value() && *g2_text == "value");

    auto g2_bytes = projected->capture_bytes(2);
    assert(g2_bytes.has_value() && bytes_to_string(*g2_bytes) == "value");

    auto cloned = projected->clone();
    assert(*cloned.capture_text(0) == "key=value");
    assert(*cloned.capture_text(1) == "key");
    assert(*cloned.capture_text(2) == "value");
}

void test_preserve_unmatched_and_empty_ranges() {
    const std::string input = "ab";
    cx::RegexMatch match{
        cx::RegexCapture{0, 2, true},
        {
            cx::RegexCapture{0, 0, true},   // matched empty at 0
            cx::RegexCapture{0, 0, false},  // unmatched default range
            cx::RegexCapture{2, 2, true},   // matched empty at end
            cx::RegexCapture{1, 1, false},  // unmatched with preserved range
        },
    };

    auto projected = cx::CaptureProjection::extract(match, input);
    assert(projected.has_value());
    assert(projected->count() == 5);

    auto g1_res = projected->at(1);
    assert(g1_res.has_value());
    const auto* g1 = *g1_res;
    assert(g1->matched());
    assert(g1->is_empty_match());
    assert(g1->begin() == 0 && g1->end() == 0);
    assert(g1->byte_size() == 0);
    assert(g1->text().has_value() && g1->text()->empty());
    assert(g1->bytes().has_value() && g1->bytes()->empty());
    assert(projected->capture_text(1).has_value() && projected->capture_text(1)->empty());
    assert(projected->capture_bytes(1).has_value() && projected->capture_bytes(1)->empty());

    auto g2_res = projected->at(2);
    assert(g2_res.has_value());
    const auto* g2 = *g2_res;
    assert(!g2->matched());
    assert(!g2->is_empty_match());
    assert(g2->begin() == 0 && g2->end() == 0);
    assert(!g2->text().has_value());
    assert(!g2->bytes().has_value());
    auto g2_err = projected->capture_text(2);
    assert(!g2_err.has_value());
    assert(g2_err.error().code == cx::CaptureProjectionErrorCode::unmatched_capture);
    assert(g2_err.error().has_capture_index && g2_err.error().capture_index == 2);
    assert(g2_err.error().has_range && !g2_err.error().range.matched);

    auto g3_res = projected->at(3);
    assert(g3_res.has_value());
    const auto* g3 = *g3_res;
    assert(g3->matched());
    assert(g3->is_empty_match());
    assert(g3->begin() == 2 && g3->end() == 2);
    assert(projected->capture_text(3).has_value() && projected->capture_text(3)->empty());

    auto g4_res = projected->at(4);
    assert(g4_res.has_value());
    const auto* g4 = *g4_res;
    assert(!g4->matched());
    assert(g4->begin() == 1 && g4->end() == 1);
    auto g4_bytes_err = projected->capture_bytes(4);
    assert(!g4_bytes_err.has_value());
    assert(g4_bytes_err.error().code == cx::CaptureProjectionErrorCode::unmatched_capture);
    assert(g4_bytes_err.error().capture_index == 4);
    assert(g4_bytes_err.error().has_range && g4_bytes_err.error().range.begin == 1 &&
           g4_bytes_err.error().range.end == 1);

    // Out-of-range capture index returns structured error.
    auto oob = projected->capture_text(5);
    assert(!oob.has_value());
    assert(oob.error().code == cx::CaptureProjectionErrorCode::capture_index_out_of_range);
    assert(oob.error().has_capture_index && oob.error().capture_index == 5);
    assert(projected->find(5) == nullptr);
}

void test_utf8_and_range_based_slices() {
    // "a" (1) + "\xc3\xa9" (2, U+00E9) + "\xf0\x9f\x98\x80" (4, U+1F600) + "z" (1) = 8 bytes.
    const std::string utf8 = "a\xc3\xa9\xf0\x9f\x98\x80z";
    cx::RegexMatch match{
        cx::RegexCapture{0, 8, true},
        {
            cx::RegexCapture{1, 7, true},
        },
    };

    auto projected = cx::CaptureProjection::extract(match, utf8);
    assert(projected.has_value());
    assert(*projected->capture_text(1) == "\xc3\xa9\xf0\x9f\x98\x80");

    // Valid UTF-8 sub-slice of group 1.
    auto sub_text = projected->slice_text(1, 2, 4);
    assert(sub_text.has_value() && *sub_text == "\xf0\x9f\x98\x80");

    // Byte slicing allows arbitrary byte offsets inside the capture.
    auto sub_bytes = projected->slice_bytes(1, 1, 2);
    assert(sub_bytes.has_value() && bytes_to_string(*sub_bytes) == "\xa9\xf0");

    // Text slicing rejects splitting inside a multi-byte UTF-8 scalar.
    auto split_text = projected->slice_text(1, 1, 2);
    assert(!split_text.has_value());
    assert(split_text.error().code == cx::CaptureProjectionErrorCode::invalid_utf8_boundary);
    assert(split_text.error().has_capture_index && split_text.error().capture_index == 1);

    // Overflowing subrange fails with invalid_range.
    auto overflow = projected->slice_bytes(1, std::numeric_limits<std::size_t>::max(), 1);
    assert(!overflow.has_value());
    assert(overflow.error().code == cx::CaptureProjectionErrorCode::invalid_range);

    // Standalone range-based byte slice extraction.
    auto raw_slice = cx::CaptureProjection::slice_utf8_bytes(utf8, 1, 3);
    assert(raw_slice.has_value() && bytes_to_string(raw_slice->bytes()) == "\xc3\xa9");

    auto bad_raw_slice = cx::CaptureProjection::slice_utf8_bytes(utf8, 1, 2);
    assert(!bad_raw_slice.has_value());
    assert(bad_raw_slice.error().code == cx::CaptureProjectionErrorCode::invalid_utf8_boundary);
}

void test_structured_validation_errors() {
    // Invalid UTF-8 sequences.
    const std::string bad_utf8_lead = std::string("abc") + '\xff' + "def";
    auto err_lead = cx::CaptureProjection::extract(
        cx::RegexMatch{cx::RegexCapture{0, 3, true}, {}}, bad_utf8_lead);
    assert(!err_lead.has_value());
    assert(err_lead.error().code == cx::CaptureProjectionErrorCode::invalid_utf8);
    assert(err_lead.error().has_byte_offset && err_lead.error().byte_offset == 3);

    const std::string bad_utf8_surrogate = "\xed\xa0\x80";
    auto err_surr = cx::CaptureProjection::extract(
        cx::RegexMatch{cx::RegexCapture{0, 0, true}, {}}, bad_utf8_surrogate);
    assert(!err_surr.has_value());
    assert(err_surr.error().code == cx::CaptureProjectionErrorCode::invalid_utf8);
    assert(err_surr.error().byte_offset == 0);

    // Capture splitting a UTF-8 sequence.
    const std::string valid_utf8 = "\xc3\xa9";
    auto err_boundary = cx::CaptureProjection::extract(
        cx::RegexMatch{cx::RegexCapture{0, 2, true}, {cx::RegexCapture{1, 2, true}}}, valid_utf8);
    assert(!err_boundary.has_value());
    assert(err_boundary.error().code == cx::CaptureProjectionErrorCode::invalid_utf8_boundary);
    assert(err_boundary.error().capture_index == 1);
    assert(err_boundary.error().byte_offset == 1);

    // Reversed and out-of-bounds ranges.
    auto err_reversed = cx::CaptureProjection::extract(
        cx::RegexMatch{cx::RegexCapture{2, 1, true}, {}}, "abc");
    assert(!err_reversed.has_value());
    assert(err_reversed.error().code == cx::CaptureProjectionErrorCode::invalid_range);
    assert(err_reversed.error().capture_index == 0);

    auto err_oob = cx::CaptureProjection::extract(
        cx::RegexMatch{cx::RegexCapture{0, 4, true}, {}}, "abc");
    assert(!err_oob.has_value());
    assert(err_oob.error().code == cx::CaptureProjectionErrorCode::invalid_range);

    // Unmatched whole with matched group is structurally invalid.
    auto err_match = cx::CaptureProjection::extract(
        cx::RegexMatch{cx::RegexCapture{0, 0, false}, {cx::RegexCapture{0, 1, true}}}, "abc");
    assert(!err_match.has_value());
    assert(err_match.error().code == cx::CaptureProjectionErrorCode::invalid_match);
    assert(err_match.error().capture_index == 1);

    // Unmatched whole with all unmatched groups preserves unavailable state.
    auto unmatched_whole = cx::CaptureProjection::extract(
        cx::RegexMatch{cx::RegexCapture{0, 0, false}, {cx::RegexCapture{0, 0, false}}}, "abc");
    assert(unmatched_whole.has_value());
    assert(!unmatched_whole->whole().matched());
    auto req_whole = unmatched_whole->require_matched(0);
    assert(!req_whole.has_value());
    assert(req_whole.error().code == cx::CaptureProjectionErrorCode::unmatched_capture);
}

void test_extract_all_and_regex_integration() {
    const std::string input = "a=1 b=2";
    auto pat_view = cx::TextView::check("([a-z]+)=([0-9]+)");
    assert(static_cast<bool>(pat_view));
    auto compiled = cx::Regex::compile(*pat_view);
    assert(compiled.has_value());

    auto input_view = cx::TextView::check(input);
    assert(static_cast<bool>(input_view));
    auto matches = compiled->find_all(*input_view);
    assert(matches.has_value());
    assert(matches->size() == 2);

    auto projections = cx::CaptureProjection::extract_all(*matches, input);
    assert(projections.has_value());
    assert(projections->size() == 2);
    assert(*(*projections)[0].capture_text(1) == "a");
    assert(*(*projections)[0].capture_text(2) == "1");
    assert(*(*projections)[1].capture_text(1) == "b");
    assert(*(*projections)[1].capture_text(2) == "2");
}

} // namespace

int main() {
    test_real_regex_search_owns_projected_captures();
    test_owning_extraction_and_lifetime();
    test_preserve_unmatched_and_empty_ranges();
    test_utf8_and_range_based_slices();
    test_structured_validation_errors();
    test_extract_all_and_regex_integration();
    return 0;
}
