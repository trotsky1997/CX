#include "api.hpp"
#include <utility>

namespace bridge {
int cpp_rollback(const Tracked& token) {
    if (token.use_count() != 2) throw 19;
    throw 17;
}

int cpp_adjust(int value, int& total, bool& enabled) {
    total += value;
    enabled = !enabled;
    return by_copy(total);
}
int cpp_probe(int& value) { ++value; return 1; }
int cpp_probe(int&& value) { return value + 2; }
std::string cpp_greet(const std::string& name) { return "hello " + name; }
int cpp_raise(int status) { throw status; }

int checks() {
    int x = 32;
    bool flag = false;
    if (adjust(6, x, flag) != 42 || x != 41 || flag) return 1;
    if (read_ref(x) != 41 || by_copy(x) != 42 || x != 41) return 2;
    if (consume(42) != 42) return 3;
    if (greet("world") != "hello world") return 4;
    std::string payload = "owned";
    if (transfer(std::move(payload)) != "owned") return 5;
    if (with_output() != 42) return 6;
    if (forwarding() != 44) return 7;
    if (second_unit(37) != 42) return 8;
    try {
        (void)route_exception(23);
        return 9;
    } catch (int status) {
        if (status != 23) return 10;
    }
    try {
        (void)raise_in_cpp2(31);
        return 11;
    } catch (int status) {
        if (status != 31) return 12;
    }
    auto token = std::make_shared<int>(7);
    if (token.use_count() != 1) return 13;
    try {
        (void)rollback_probe(token);
        return 14;
    } catch (int status) {
        if (status != 17 || token.use_count() != 1) return 15;
    }
    if (existing_after_exception() != 9) return 16;
    return 0;
}
} // namespace bridge
