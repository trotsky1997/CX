#include <cx/regex.hpp>
#include <cassert>
#include <string_view>

int main() {
    auto pattern = cx::TextView::check(std::string_view("(?<word>[a-z]+)(?:-(?<digit>[0-9]))?"));
    auto input = cx::TextView::check(std::string_view("alpha-3 beta"));
    auto replace = cx::TextView::check(std::string_view("$<word>1:${digit}:$$"));
    assert(pattern && input && replace);
    auto regex = cx::NamedRegex::compile(*pattern);
    assert(regex);
    auto output = regex->replace(*input,*replace);
    assert(output && *output=="alpha1:3:$ beta1::$");
    auto unknown = cx::TextView::check(std::string_view("$<missing>"));
    auto failure = regex->replace(*input,*unknown);
    assert(!failure && failure.error().has_offset && failure.error().offset==0);
    auto split = regex->split(*input);
    assert(split && split->size()==3 && (*split)[1]==" ");
    auto dot = cx::TextView::check(std::string_view("x.y"));
    auto multiline = cx::TextView::check(std::string_view("x\ny"));
    cx::RegexOptions opts; opts.dot_matches_newline=true;
    auto across = cx::Regex::compile(*dot,opts);
    assert(across);
    auto matched=across->full_match(*multiline);
    assert(matched && matched->has_value());
}
