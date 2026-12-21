#include "feedback_policy.hpp"
#include <cstdio>

int main() {
    for (unsigned i = 0; i < 64; ++i) {
        auto bit = [i](unsigned mask) { return (i & mask) != 0; };
        auto facts = cx::feedback::Facts{bit(1), bit(2), bit(4), bit(8), bit(16), bit(32)};
        std::printf("gate %u %s %d\n", i, facts.status(), int(facts.complete()));
    }
    for (unsigned i = 0; i < 8; ++i) {
        std::printf("count %u %d\n", i, int(cx::feedback::count_reproduction(i & 1, i & 2, i & 4)));
    }
}
