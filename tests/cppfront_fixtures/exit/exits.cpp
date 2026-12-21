#include "exits.hpp"

// A C++ sink can throw 77 after the Cpp2 parameter takes ownership.
// The explicit Cpp2 throw carries 42. Ordinary returns use other values.
static int combination(bool flag, bool fail) {
    int thrown = fail ? 77 : 42;
    int returned = fail ? 17 : 19;
    try {
        if (throw_true(flag, fail) != returned || flag) return 1;
    } catch (int code) {
        if (!flag || code != thrown) return 2;
    }
    try {
        if (throw_false(flag, fail) != returned || !flag) return 3;
    } catch (int code) {
        if (flag || code != thrown) return 4;
    }
    try {
        if (throw_nested(flag, fail) != returned || flag) return 5;
    } catch (int code) {
        if (!flag || code != thrown) return 6;
    }
    if (catch_exit(flag, fail) != (flag ? thrown : returned)) return 7;
    if (reset_after_catch(flag, fail) != 91) return 8;
    return 0;
}

int check_exits() {
    if (int result = combination(false, false)) return result;
    if (int result = combination(false, true)) return 10 + result;
    if (int result = combination(true, false)) return 20 + result;
    return combination(true, true);
}
