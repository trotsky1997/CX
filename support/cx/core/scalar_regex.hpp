#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "bounded_regex.hpp"
#include "regex_match.hpp"

namespace cx {
// Concrete reusable owning Core regex, over bounded ByteBuffer input.
// All matching uses the actual bounded Thompson program/compiler and
// iterative executor. No implicit fallback or borrowed result is exposed.
class ScalarRegex {
    RegexProgram program_;
public:
    ScalarRegex() noexcept = default;
    ScalarRegex(const ScalarRegex&)=delete;
    ScalarRegex& operator=(const ScalarRegex&)=delete;
    bool ready() const noexcept {return program_.size()>0&&program_.start()>=0;}
    int state_count() const noexcept {return program_.size();}
    int pattern_capacity() const noexcept {return ByteBuffer::maximum_capacity();}
    int input_capacity() const noexcept {return ByteBuffer::maximum_capacity();}
    int state_capacity() const noexcept {return RegexProgram::maximum_states();}
    unsigned int match_budget_capacity() const noexcept {return 32768u;}

    // The compiler stages its candidate graph; a failed replacement keeps
    // the last accepted program, including an initially uncompiled state.
    RegexCompileStatus compile(const ByteBuffer& pattern,RegexCompileResult& result) noexcept {
        return compile_regex(pattern,program_,result);
    }
    RegexMatchStatus full_match(const ByteBuffer& input,RegexMatchResult& result,
                                unsigned int budget=32768u) const noexcept {
        return match_regex(program_,input,RegexMatchMode::full,result,budget);
    }
    RegexMatchStatus prefix_match(const ByteBuffer& input,RegexMatchResult& result,
                                  unsigned int budget=32768u) const noexcept {
        return match_regex(program_,input,RegexMatchMode::prefix,result,budget);
    }
    RegexMatchStatus search(const ByteBuffer& input,RegexMatchResult& result,
                            unsigned int budget=32768u) const noexcept {
        return match_regex(program_,input,RegexMatchMode::search,result,budget);
    }
};
} // namespace cx

