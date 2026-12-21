// SPDX-License-Identifier: Apache-2.0
#include "../src/objective.hpp"
#include <iostream>

int main() {
    using namespace dapo;
    require(correct("Wrong guess 8\n\\boxed{-003}", "-3", false), "boxed");
    require(correct("<think>1</think>Answer: 008.", "8", false), "final");
    require(!correct("8 or 7", "7", false), "ambiguous");
    require(!correct("42\n43", "42", false), "initial answer");
    require(!correct("\\boxed{4} or 5", "4", false), "boxed alternatives");
    require(!correct("<think>5", "5", false), "unfinished thought");
    require(!correct("", "5", false) && !correct("  \t \r\n", "5", false), "empty answer");
    auto alternatives = "\\boxed{4} or \\boxed{5}";
    auto indented = "\\boxed{11}\n  \t Final answer: -005.";
    require(!correct(alternatives, "5", false) && correct(indented, "-5", false),
            "score a single, final, possibly indented answer");
    require(correct("notes\n\t答案： 7", "7", false), "indented label");
    require(correct(alternatives, "5", false, IntegerReward::v1) &&
                !correct(indented, "-5", false, IntegerReward::v1),
            "legacy integer scoring on resume");
    require(integer("-0") == "0" && !integer("+"), "integer normalization");
    require(correct(" letter\n", "letter", true) && !correct("a letter", "letter", true), "exact");
    require(length_reward(4, 8, 4) == 0 && length_reward(6, 8, 4) == -.5 &&
                length_reward(8, 8, 4) == -1 && length_reward(9, 8, 4) == -1 &&
                length_reward(9, 8, 0) == 0,
            "length");
    std::vector<Outcome> group = {{false, -1}, {false, -1.25}, {false, -2}};
    require(!normalize(group), "all wrong");
    group[0] = {true, 1};
    require(normalize(group), "mixed group");
    double sum = 0, m2 = 0;
    for (auto &s : group) {
        sum += s.advantage;
        m2 += s.advantage * s.advantage;
    }
    require(std::abs(sum) < 1.e-10 && std::abs(m2 - 2) < 1.e-10, "normalization");
    for (double adv : {-1.5, 1.25})
        for (double ratio : {0.4, 0.81, 1.0, 1.24, 1.29, 1.75}) {
            auto metric = [&](double dx) {
                return objective(-3.0 + std::log(ratio) + dx, -3, adv, .2, .28, 7);
            };
            auto term = metric(0);
            double h = 1.e-6;
            double fd = (metric(h).loss - metric(-h).loss) / (2 * h);
            require(std::abs(fd - term.dlogp) < 1.e-8, "objective gradient");
            require(term.clipped == (adv > 0 ? ratio > 1.28 : ratio < .8), "clip direction");
        }
    auto one = objective(-2, -2, 1, .2, .28, 1);
    auto many = objective(-2, -2, 1, .2, .28, 9);
    require(std::abs(one.loss - 9 * many.loss) < 1.e-10, "token reduction");
    std::cout << "DAPO objective and reward checks passed\n";
}
