// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/linear.hpp>

using namespace cx;
int main() {
    LinearRegexProgram program;
    auto fresh = program.run("", 0, true);
    if (fresh || fresh.error().code != LinearRegexErrorCode::invalid_pattern)
        return 1;
    if (!program.compile(R"(^\^?[a-z]+\[[\-0-9]+\]$)"))
        return 2;
    const auto yes = program.run("^ab[-32]", 0, true);
    const auto no = program.run("ab[xyz]", 0, true);
    if (!yes || !yes->matched || yes->span.begin != 0 || yes->span.end != 8 || !no || no->matched)
        return 3;
    auto broken = program.compile("\\");
    if (broken || broken.error().code != LinearRegexErrorCode::invalid_pattern || broken.error().offset != 0)
        return 4;
    auto unsupported = program.compile("(a)\\1");
    if (unsupported || unsupported.error().code != LinearRegexErrorCode::unsupported ||
        unsupported.error().offset != 3)
        return 5;
    auto retained = program.run("^ab[-32]", 0, true);
    if (!retained || !retained->matched)
        return 6;
#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__
    std::stop_source source;
    source.request_stop();
    auto stop = source.get_token();
#else
    const bool requested = true;
    LinearRegexStop stop{&requested, [](const void *p) noexcept { return *static_cast<const bool *>(p); }};
#endif
    auto cancelled = program.run("^ab[-32]", 0, true, stop);
    if (cancelled || cancelled.error().code != LinearRegexErrorCode::cancelled)
        return 7;
    LinearRegexOptions options;
    options.max_steps = 1;
    if (!program.compile("ab", options))
        return 8;
    auto limit = program.run("ab", 0, true);
    return !limit && limit.error().code == LinearRegexErrorCode::step_limit ? 0 : 9;
}
