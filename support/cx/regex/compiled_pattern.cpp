#include <cx/regex/compiled_pattern.hpp>
#include <algorithm>
namespace cx {
Result<CompiledPattern,PatternError> CompiledPattern::compile(TextView pattern,CompiledPatternOptions options){
    if(options.engine==RegexEngine::ecmascript){
        auto value=Regex::compile(pattern,options.common);
        if(!value)return std::unexpected(PatternError{value.error()});
        return CompiledPattern(std::move(*value));
    }
    LinearRegexOptions linear;
    linear.ignore_case=options.common.ignore_case;linear.multiline=options.common.multiline;
    linear.dot_matches_newline=options.common.dot_matches_newline;
    linear.max_input_bytes=options.common.max_input_bytes;
    linear.max_pattern_bytes=std::min(linear.max_pattern_bytes,options.common.max_pattern_bytes);
    linear.max_states=options.linear_max_states;linear.max_steps=options.linear_max_steps;
    auto value=LinearRegex::compile(pattern.utf8(),linear);
    if(!value)return std::unexpected(PatternError{value.error()});
    return CompiledPattern(std::move(*value));
}
namespace {
Result<std::optional<RegexMatch>,PatternError> transform(
    std::expected<std::optional<LinearRegexMatch>,LinearRegexError> result){
    if(!result)return std::unexpected(PatternError{result.error()});
    if(!*result)return std::optional<RegexMatch>{};
    return std::optional<RegexMatch>{RegexMatch{{(**result).begin,(**result).end,true},{}}};
}
auto cancelled(RegexEngine engine) {
    return std::unexpected(engine == RegexEngine::linear
        ? PatternError{LinearRegexError{LinearRegexErrorCode::cancelled, 0}}
        : PatternError{RegexError{RegexErrorCode::cancelled}});
}
}
Result<std::optional<RegexMatch>,PatternError> CompiledPattern::search(TextView input,std::size_t start,std::stop_token stop)const{
    if(stop.stop_requested())return cancelled(engine());
    if(const auto* linear=std::get_if<LinearRegex>(&implementation_))return transform(linear->search(input.utf8(),start,stop));
    auto result=std::get<Regex>(implementation_).search(input,start);
    if(stop.stop_requested())return cancelled(engine());
    if(!result)return std::unexpected(PatternError{result.error()});
    return std::move(*result);
}
Result<std::optional<RegexMatch>,PatternError> CompiledPattern::full_match(TextView input,std::stop_token stop)const{
    if(stop.stop_requested())return cancelled(engine());
    if(const auto* linear=std::get_if<LinearRegex>(&implementation_))return transform(linear->full_match(input.utf8(),stop));
    auto result=std::get<Regex>(implementation_).full_match(input);
    if(stop.stop_requested())return cancelled(engine());
    if(!result)return std::unexpected(PatternError{result.error()});
    return std::move(*result);
}
}
