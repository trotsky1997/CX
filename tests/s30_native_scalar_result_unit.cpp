#include <cx/core/scalar_result.hpp>

int main() {
    cx::ScalarResult good(42);
    cx::ScalarResult bad(cx::ScalarUnexpected{cx::ScalarError::overflow});
    if (!good.has_value() || good.value() != 42 ||
        good.value_or(9) != 42) return 1;
    if (bad.has_value() || bad.error() != cx::ScalarError::overflow ||
        bad.value_or(9) != 9) return 2;

    cx::ScalarResult copied(bad);
    if (copied.has_value() || copied.error() != cx::ScalarError::overflow) return 3;
    copied = good;
    if (!copied.has_value() || copied.value() != 42) return 4;
    good = bad;
    if (good.has_value() || good.error() != cx::ScalarError::overflow) return 5;

    copied.set_error(cx::ScalarError::invalid_shift);
    if (copied.has_value() || copied.error() != cx::ScalarError::invalid_shift) return 6;
    copied.set_value(42);
    if (!copied.has_value() || copied.value() != 42) return 7;

    bool caught_value = false;
    try {
        (void)bad.value();
    } catch (const cx::BadScalarResultAccess& access) {
        caught_value = access.requested_value;
    }
    if (!caught_value || bad.has_value() ||
        bad.error() != cx::ScalarError::overflow) return 8;

    bool caught_error = false;
    try {
        (void)copied.error();
    } catch (const cx::BadScalarResultAccess& access) {
        caught_error = !access.requested_value;
    }
    if (!caught_error || !copied.has_value() || copied.value() != 42) return 9;

    // Move construction/assignment preserve the value of trivial scalar
    // alternatives; no owner or allocator is transferred.
    cx::ScalarResult moved(static_cast<cx::ScalarResult&&>(copied));
    if (!moved.has_value() || moved.value() != 42) return 10;
    moved = static_cast<cx::ScalarResult&&>(bad);
    if (moved.has_value() || moved.error() != cx::ScalarError::overflow) return 11;
    moved.set_value(42);
    return moved.value();
}
