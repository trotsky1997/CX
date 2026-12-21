// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "../src/rollout.hpp"

namespace dapo {
inline Options test_settings() {
    std::vector<std::string> args = {
        "lfm2-dapo",   "train", "--model",  ".", "--data",       "data",
        "--out",       ".",     "--groups", "2", "--group-size", "4",
        "--minibatch", "3",     "--epochs", "2", "--save-every", "2"};
    std::vector<char *> argv;
    for (auto &arg : args)
        argv.push_back(arg.data());
    return Options(int(argv.size()), argv.data());
}
} // namespace dapo
