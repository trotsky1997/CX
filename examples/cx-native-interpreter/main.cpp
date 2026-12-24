// SPDX-License-Identifier: Apache-2.0

// Implemented in implementation.cpp.
int order_total(int quantity, bool express);
int fulfill_pair(int stock, int first_quantity, int second_quantity);

// Source-only regression tests. Monetary amounts are in cents.
static bool test_order_totals() {
    return order_total(1, false) == 1500
        && order_total(9, false) == 11500
        && order_total(10, false) == 11500
        && order_total(10, true) == 12250
        && order_total(0, false) == -1
        && order_total(1001, false) == -1;
}

static bool test_fulfillment() {
    return fulfill_pair(20, 7, 8) == 5
        && fulfill_pair(15, 7, 8) == 0
        && fulfill_pair(14, 7, 8) == -1
        && fulfill_pair(20, 0, 8) == -1
        && fulfill_pair(-1, 1, 1) == -1;
}

int main() {
    if (!test_order_totals()) return 1;
    if (!test_fulfillment()) return 2;

    // Example caller: fulfill two orders from a shared starting stock.
    const int remaining = fulfill_pair(30, 12, 8);
    return remaining == 10 ? 0 : 3;
}
