// SPDX-License-Identifier: Apache-2.0
import multigroup.tail;
int main() {
    if (tail_value(42) != 42) return 1;
    if (tail_value(41) != 41) return 1;
    if (tail_guard(42) != 42) return 1;
    if (tail_guard(41) != 0) return 1;
    if (tail_value(42) != 42) return 2;
    if (tail_value(41) != 41) return 2;
    if (tail_guard(42) != 42) return 2;
    if (tail_guard(41) != 0) return 2;
    if (tail_value(42) != 42) return 3;
    if (tail_value(41) != 41) return 3;
    if (tail_guard(42) != 42) return 3;
    if (tail_guard(41) != 0) return 3;
    if (tail_value(42) != 42) return 4;
    if (tail_value(41) != 41) return 4;
    if (tail_guard(42) != 42) return 4;
    if (tail_guard(41) != 0) return 4;
    if (tail_value(42) != 42) return 5;
    if (tail_value(41) != 41) return 5;
    if (tail_guard(42) != 42) return 5;
    if (tail_guard(41) != 0) return 5;
    if (tail_value(42) != 42) return 6;
    if (tail_value(41) != 41) return 6;
    if (tail_guard(42) != 42) return 6;
    if (tail_guard(41) != 0) return 6;
    if (tail_value(42) != 42) return 7;
    if (tail_value(41) != 41) return 7;
    if (tail_guard(42) != 42) return 7;
    if (tail_guard(41) != 0) return 7;
    if (tail_value(42) != 42) return 8;
    if (tail_value(41) != 41) return 8;
    if (tail_guard(42) != 42) return 8;
    if (tail_guard(41) != 0) return 8;
    return 42;
}
