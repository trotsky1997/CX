// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/regex/regex_base.hpp>
#include <cx/regex/linear.hpp>
#include <variant>
#include <stop_token>
namespace cx {
enum class RegexEngine { ecmascript, linear };
struct CompiledPatternOptions {
    RegexEngine engine=RegexEngine::ecmascript;
    RegexOptions common{};
    std::size_t linear_max_states=4096,linear_max_steps=4000000;
};
using PatternError=std::variant<RegexError,LinearRegexError>;
class CompiledPattern {
    std::variant<Regex,LinearRegex> implementation_;
    explicit CompiledPattern(Regex regex):implementation_(std::move(regex)){}
    explicit CompiledPattern(LinearRegex regex):implementation_(std::move(regex)){}
public:
    static Result<CompiledPattern,PatternError> compile(TextView pattern,CompiledPatternOptions options={});
    RegexEngine engine()const noexcept{
        return std::holds_alternative<Regex>(implementation_)?RegexEngine::ecmascript:RegexEngine::linear;
    }
    bool captures_supported()const noexcept{return engine()==RegexEngine::ecmascript;}
    Result<std::optional<RegexMatch>,PatternError> search(TextView input,std::size_t start=0,std::stop_token stop={})const;
    Result<std::optional<RegexMatch>,PatternError> full_match(TextView input,std::stop_token stop={})const;
};
}
