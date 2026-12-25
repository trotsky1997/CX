// SPDX-License-Identifier: Apache-2.0
#include <cx/regex.hpp>
#include <cx/regex/compiled_pattern.hpp>
#include <cx/regex/replacement_template.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <string>
#include <variant>
#include <cassert>

namespace {

cx::TextView text(std::string_view bytes) {
    auto checked = cx::TextView::check(bytes);
    assert(checked);
    return *checked;
}

CX_TEST("regex", "ecmascript_captures") {
    cx::CompiledPatternOptions options;
    options.engine=cx::RegexEngine::ecmascript;
    auto compiled=cx::CompiledPattern::compile(text("([A-Za-z]+)-([0-9]+)"),options);
    CX_REQUIRE(compiled);
    CX_CHECK(compiled->engine()==cx::RegexEngine::ecmascript);
    CX_CHECK(compiled->captures_supported());
    auto found=compiled->search(text("id:abc-42!"));
    CX_REQUIRE(found);
    CX_REQUIRE(found->has_value());
    const auto& match=found->value();
    CX_CHECK(match.whole.begin==3);
    CX_CHECK(match.whole.end==9);
    CX_REQUIRE(match.groups.size()==2);
    CX_CHECK(match.groups[0].matched);
    CX_CHECK(match.groups[0].begin==3);
    CX_CHECK(match.groups[0].end==6);
    CX_CHECK(match.groups[1].begin==7);
    CX_CHECK(match.groups[1].end==9);
    auto full=compiled->full_match(text("abc-42"));
    CX_REQUIRE(full);
    CX_CHECK(full->has_value());
    auto partial=compiled->full_match(text("!abc-42"));
    CX_REQUIRE(partial);
    CX_CHECK(!partial->has_value());
    std::cout << "whole:" << match.whole.begin << "," << match.whole.end
              << ";captures:" << match.groups[0].begin << "," << match.groups[0].end
              << "," << match.groups[1].begin << "," << match.groups[1].end
              << ";full:" << full->has_value() << "," << partial->has_value() << ";";
}

CX_TEST("regex", "linear_engine_and_start") {
    cx::CompiledPatternOptions options;
    options.engine=cx::RegexEngine::linear;
    auto compiled=cx::CompiledPattern::compile(text("ab+c"),options);
    CX_REQUIRE(compiled);
    CX_CHECK(compiled->engine()==cx::RegexEngine::linear);
    CX_CHECK(!compiled->captures_supported());
    auto found=compiled->search(text("abbc abc"),5);
    CX_REQUIRE(found);
    CX_REQUIRE(found->has_value());
    CX_CHECK(found->value().whole.begin==5);
    CX_CHECK(found->value().whole.end==8);
    auto missing=compiled->search(text("abbc abc"),8);
    CX_REQUIRE(missing);
    CX_CHECK(!missing->has_value());
    auto full=compiled->full_match(text("abbbc"));
    CX_REQUIRE(full);
    CX_CHECK(full->has_value());
    std::cout << "linear:" << found->value().whole.begin << "," << found->value().whole.end
              << ";capture-support:" << compiled->captures_supported() << ";missing:"
              << missing->has_value() << ";full:" << full->has_value() << ";";
}

CX_TEST("regex", "common_modes") {
    cx::RegexOptions options;
    options.ignore_case=true;
    auto insensitive=cx::Regex::compile(text("hello"),options);
    CX_REQUIRE(insensitive);
    auto match=insensitive->full_match(text("HeLLo"));
    CX_REQUIRE(match);
    CX_CHECK(match->has_value());

    options.multiline=true;
    auto lines=cx::Regex::compile(text("^hello$"),options);
    CX_REQUIRE(lines);
    auto line=lines->search(text("before\nHELLO\nafter"));
    CX_REQUIRE(line);
    CX_REQUIRE(line->has_value());
    CX_CHECK(line->value().whole.begin==7);
    CX_CHECK(line->value().whole.end==12);

    cx::RegexOptions dot_options;
    dot_options.dot_matches_newline=true;
    auto dot=cx::Regex::compile(text("a.b"),dot_options);
    CX_REQUIRE(dot);
    auto newline=dot->full_match(text("a\nb"));
    CX_REQUIRE(newline);
    CX_CHECK(newline->has_value());
    std::cout << "case:" << match->has_value() << ";line:" << line->value().whole.begin
              << "," << line->value().whole.end << ";dot:" << newline->has_value() << ";";
}

CX_TEST("regex", "find_split_and_replace") {
    auto regex=cx::Regex::compile(text("[0-9]+"));
    CX_REQUIRE(regex);
    auto matches=regex->find_all(text("a12b345c"));
    CX_REQUIRE(matches);
    CX_REQUIRE(matches->size()==2);
    CX_CHECK((*matches)[0].whole.begin==1);
    CX_CHECK((*matches)[0].whole.end==3);
    auto parts=regex->split(text("a12b345c"));
    CX_REQUIRE(parts);
    CX_REQUIRE(parts->size()==3);
    CX_CHECK((*parts)[0]=="a");
    CX_CHECK((*parts)[1]=="b");
    CX_CHECK((*parts)[2]=="c");
    auto limited=regex->split(text("a12b345c"),2);
    CX_REQUIRE(limited);
    CX_REQUIRE(limited->size()==2);
    CX_CHECK((*limited)[1]=="b345c");
    auto replaced=regex->replace(text("a12b345c"),text("X"),1);
    CX_REQUIRE(replaced);
    CX_CHECK(*replaced=="aXb345c");
    std::cout << "match:" << (*matches)[0].whole.begin << "," << (*matches)[0].whole.end
              << ";" << (*matches)[1].whole.begin << "," << (*matches)[1].whole.end
              << ";split:" << (*parts)[0] << "," << (*parts)[1] << "," << (*parts)[2]
              << ";limit:" << (*limited)[1] << ";replace:" << *replaced << ";";
}

CX_TEST("regex", "replacement_template_expansion") {
    auto regex=cx::Regex::compile(text("([a-z]+)([0-9]+)"));
    CX_REQUIRE(regex);
    auto found=regex->search(text("x:abc42!"));
    CX_REQUIRE(found);
    CX_REQUIRE(found->has_value());
    auto parsed=cx::ReplacementTemplate::parse("$$:$2/$1/$0");
    auto* replacement=std::get_if<cx::ReplacementTemplate>(&parsed);
    CX_REQUIRE(replacement!=nullptr);
    auto expanded=replacement->expand("x:abc42!",found->value());
    auto* output=std::get_if<std::string>(&expanded);
    CX_REQUIRE(output!=nullptr);
    CX_CHECK(*output=="$:42/abc/abc42");
    std::cout << "expanded:" << *output << ";";
}

CX_TEST("regex", "unmatched_capture_policy") {
    auto regex=cx::Regex::compile(text("(a)?b"));
    CX_REQUIRE(regex);
    auto found=regex->full_match(text("b"));
    CX_REQUIRE(found);
    CX_REQUIRE(found->has_value());
    auto parsed=cx::ReplacementTemplate::parse("[$1]");
    auto* replacement=std::get_if<cx::ReplacementTemplate>(&parsed);
    CX_REQUIRE(replacement!=nullptr);
    auto empty=replacement->expand("b",found->value());
    auto* output=std::get_if<std::string>(&empty);
    CX_REQUIRE(output!=nullptr);
    CX_CHECK(*output=="[]");
    cx::ReplacementOptions options;
    options.unmatched=cx::UnmatchedCapturePolicy::error;
    auto strict=replacement->expand("b",found->value(),options);
    auto* error=std::get_if<cx::ReplacementError>(&strict);
    CX_REQUIRE(error!=nullptr);
    CX_CHECK(error->code==cx::ReplacementErrorCode::unmatched_capture);
    std::cout << "unmatched:" << *output << ";strict:"
              << (error->code == cx::ReplacementErrorCode::unmatched_capture) << ";";
}

CX_TEST("regex", "template_errors_and_output_budget") {
    auto invalid=cx::ReplacementTemplate::parse("abc$");
    auto* parse_error=std::get_if<cx::ReplacementError>(&invalid);
    CX_REQUIRE(parse_error!=nullptr);
    CX_CHECK(parse_error->code==cx::ReplacementErrorCode::invalid_reference);
    auto parsed=cx::ReplacementTemplate::parse("$0$0");
    auto* replacement=std::get_if<cx::ReplacementTemplate>(&parsed);
    CX_REQUIRE(replacement!=nullptr);
    cx::RegexMatch match;
    match.whole={0,3,true};
    cx::ReplacementOptions options;
    options.max_output_bytes=5;
    auto expanded=replacement->expand("abc",match,options);
    auto* error=std::get_if<cx::ReplacementError>(&expanded);
    CX_REQUIRE(error!=nullptr);
    CX_CHECK(error->code==cx::ReplacementErrorCode::output_limit);
    options.max_output_bytes=6;
    auto fits=replacement->expand("abc",match,options);
    auto* output=std::get_if<std::string>(&fits);
    CX_REQUIRE(output!=nullptr);
    CX_CHECK(*output=="abcabc");
    std::cout << "parse-error:" << (parse_error->code == cx::ReplacementErrorCode::invalid_reference)
              << ";budget:" << (error->code == cx::ReplacementErrorCode::output_limit)
              << ";fits:" << *output << ";";
}

CX_TEST("regex", "invalid_patterns_and_limits") {
    auto invalid=cx::Regex::compile(text("("));
    CX_CHECK(!invalid);
    cx::RegexOptions options;
    options.max_pattern_bytes=2;
    auto large=cx::Regex::compile(text("abc"),options);
    CX_REQUIRE(!large);
    CX_CHECK(large.error().code==cx::RegexErrorCode::pattern_limit);
    options.max_pattern_bytes=16;
    options.max_input_bytes=3;
    auto regex=cx::Regex::compile(text("a"),options);
    CX_REQUIRE(regex);
    auto input=regex->search(text("aaaa"));
    CX_REQUIRE(!input);
    CX_CHECK(input.error().code==cx::RegexErrorCode::input_limit);
    auto within=regex->search(text("aaa"));
    CX_REQUIRE(within);
    CX_CHECK(within->has_value());
    std::cout << "invalid:" << !invalid << ";pattern-limit:"
              << (large.error().code == cx::RegexErrorCode::pattern_limit)
              << ";input-limit:" << (input.error().code == cx::RegexErrorCode::input_limit)
              << ";within:" << within->has_value() << ";";
}

CX_TEST("regex", "compiled_error_identifies_engine") {
    cx::CompiledPatternOptions options;
    options.engine=cx::RegexEngine::ecmascript;
    auto invalid=cx::CompiledPattern::compile(text("("),options);
    CX_REQUIRE(!invalid);
    CX_CHECK(std::holds_alternative<cx::RegexError>(invalid.error()));
    options.engine=cx::RegexEngine::linear;
    options.linear_max_states=1;
    auto limited=cx::CompiledPattern::compile(text("abcdef"),options);
    CX_REQUIRE(!limited);
    CX_CHECK(std::holds_alternative<cx::LinearRegexError>(limited.error()));
    std::cout << "ecmascript-error:" << std::holds_alternative<cx::RegexError>(invalid.error())
              << ";linear-error:" << std::holds_alternative<cx::LinearRegexError>(limited.error()) << ";";
}

} // namespace

int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
