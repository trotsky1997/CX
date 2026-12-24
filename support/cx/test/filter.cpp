// SPDX-License-Identifier: Apache-2.0
#include <cx/test/filter.hpp>

#include <algorithm>
#include <string_view>
#include <utility>

namespace cx::test {
namespace {
std::string_view view(const std::string& value) noexcept { return value; }
std::string_view view(const char* value) noexcept { return value ? std::string_view(value) : std::string_view{}; }


}

struct Filter::Impl {
    struct CompiledRegex {
        RegexRule rule;
        cx::Regex regex;
    };
    std::vector<FilterRule> literals;
    std::vector<CompiledRegex> regexes;
    std::vector<FilterDiagnostic> diagnostics;
    std::size_t rule_count = 0;
};

Filter::Filter() : impl_(std::make_unique<Impl>()) {}
Filter::Filter(Filter&&) noexcept = default;
Filter& Filter::operator=(Filter&&) noexcept = default;
Filter::~Filter() = default;

void Filter::add(FilterRule rule) {
    if (!impl_) impl_ = std::make_unique<Impl>();
    ++impl_->rule_count;
    impl_->literals.push_back(std::move(rule));
}

void Filter::add(RegexRule rule) {
    if (!impl_) impl_ = std::make_unique<Impl>();
    const auto index = impl_->rule_count++;
    auto text=cx::TextView::check(rule.pattern);
    if(!text) {
        if(impl_->diagnostics.size()<diagnostic_limit) impl_->diagnostics.push_back({index,RegexError{RegexErrorCode::invalid_pattern}});
        return;
    }
    auto compiled=cx::Regex::compile(*text);
    if (!compiled) {
        if (impl_->diagnostics.size() < diagnostic_limit)
            impl_->diagnostics.push_back({index, compiled.error()});
        // An invalid include cannot match; an invalid exclusion cannot exclude.
        return;
    }
    impl_->regexes.push_back({std::move(rule), std::move(*compiled)});
}

bool Filter::matches(const TestInfo& test) const noexcept {
    if (!impl_) return true;
    if (!impl_->diagnostics.empty()) return false;
    const auto name = view(test.name);
    const auto id = view(test.id);
    bool has_include = false;
    bool included = false;

    for (const auto& rule : impl_->literals) {
        if (rule.action == FilterAction::include) has_include = true;
        bool hit = false;
        const auto expected = std::string_view(rule.value);
        switch (rule.field) {
        case FilterField::name: hit = name == expected; break;
        case FilterField::id: hit = id == expected; break;
        case FilterField::tag:
            hit = std::any_of(test.tags.begin(), test.tags.end(), [&](const auto& tag) {
                return view(tag) == expected;
            });
            break;
        }
        if (hit && rule.action == FilterAction::exclude) return false;
        if (hit && rule.action == FilterAction::include) included = true;
    }

    for (const auto& entry : impl_->regexes) {
        const auto& rule = entry.rule;
        if (rule.action == FilterAction::include) has_include = true;
        bool selected=false, any=false, all=true;
        auto check=[&](std::string_view input) {
            auto text=cx::TextView::check(input);
            bool matched=false;
            if(text) {
                auto result=entry.regex.search(*text);
                matched=result && result->has_value();
            }
            selected=true; any=any||matched; all=all&&matched;
        };
        if(rule.name) check(name);
        if(rule.id) check(id);
        const bool hit=selected && (rule.scope==RegexScope::any?any:all);
        if (hit && rule.action == FilterAction::exclude) return false;
        if (hit && rule.action == FilterAction::include) included = true;
    }
    return !has_include || included;
}

std::vector<TestInfo> Filter::select(const std::vector<TestInfo>& tests) const {
    std::vector<TestInfo> result;
    for (const auto& test : tests) if (matches(test)) result.push_back(test);
    return result;
}

const std::vector<FilterDiagnostic>& Filter::diagnostics() const noexcept {
    static const std::vector<FilterDiagnostic> empty;
    return impl_ ? impl_->diagnostics : empty;
}

} // namespace cx::test
