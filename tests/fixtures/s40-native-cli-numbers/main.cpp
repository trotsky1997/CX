// SPDX-License-Identifier: Apache-2.0
#include "arguments.hpp"
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

template<class T>
bool accepts(const cx::string& token, T expected) {
    T value{};
    cx::cli::Command command("test", "test");
    command.option("--value", value);
    return command.parse({"cx", "test", "--value=" + token}) && value == expected;
}

template<class T>
bool rejects(const cx::string& token, int status) {
    T value = 17;
    cx::cli::Command command("test", "test");
    command.option("--value", value);
    try {
        (void)command.parse({"cx", "test", "--value=" + token});
    } catch (const cx::cli::Invalid& error) {
        return value == 17 && error.status == status;
    }
    return false;
}

template<class T>
bool bounded(const cx::string& token, int low, int high, bool valid, T expected) {
    T value = 17;
    cx::cli::Command command("test", "test");
    command.option("--value", value)->between(low, high);
    try {
        return command.parse({"cx", "test", "--value=" + token}) && valid && value == expected;
    } catch (const cx::cli::Invalid& error) {
        return !valid && value == 17 && error.status == 105;
    }
}

int main() {
    const auto rejected_double = [](const cx::string& s) { return rejects<double>(s, 105); };
    if (!accepts(".5", 0.5)) return 1;
    if (!accepts("2.", 2.0)) return 2;
    if (!accepts("-1.25e+2", -125.0)) return 3;
    if (!accepts("+3.5", 3.5)) return 4;
    if (!accepts("0", 0.0)) return 5;
    if (!accepts("5e-324", std::numeric_limits<double>::denorm_min())) return 6;
    if (!rejected_double(" 1.5 ")) return 7;
    if (!rejected_double("1e")) return 8;
    if (!rejected_double("1e9999")) return 9;
    if (!rejected_double("1e-9999")) return 10;
    if (!rejected_double("0x1p2")) return 11;
    if (!rejected_double("--1")) return 12;
    if (!rejected_double("NaN")) return 13;
    if (!rejected_double("inf")) return 14;
    if (!rejected_double(cx::string("1.0\0x", 5))) return 15;

    if (!accepts("2147483647", std::numeric_limits<int>::max()) ||
        !accepts("-2147483648", std::numeric_limits<int>::min())) return 16;
    if (!accepts("+18446744073709551615", std::numeric_limits<std::uint64_t>::max())) return 17;
    if (!rejects<std::uint64_t>("18446744073709551616", 105) ||
        !rejects<unsigned>("-0", 105)) return 18;
    for (const auto& token : {"2147483648", "-2147483649", "+-3", "--2", "++1", "+", " 1", "5.2", ""})
        if (!rejects<int>(token, 104)) return 19;
    if (!rejects<int>(cx::string("2\0", 2), 104)) return 20;
    if (!accepts("0e-9999", 0.0) || !accepts("+000", 0)) return 21;
    if (accepts("+0", 0u) == false || !rejected_double("+-1") || !rejected_double("++1")) return 22;
    if (!bounded("+10", -4, 10, true, 10u) || !bounded("11", -4, 10, false, 0u)) return 23;
    if (!bounded("0", -4, -1, false, size_t{0}) ||
        !bounded("4", 5, 10, false, std::uint64_t{0})) return 24;
    if (!bounded("1.5", 1, 2, true, 1.5) || !bounded("1e2", 1, 2, false, 0.0)) return 25;
    double value = 17;
    cx::cli::Command positive("test", "test");
    positive.option("--value", value)->positive();
    try {
        (void)positive.parse({"cx", "test", "--value=-0.0"});
        return 26;
    } catch (const cx::cli::Invalid& error) {
        if (value != 17 || error.status != 105) return 27;
    }
    return 42;
}
