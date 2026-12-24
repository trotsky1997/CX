// SPDX-License-Identifier: Apache-2.0
// Source-only test executable. Link with rollout_tensor_batch.cpp and the
// cx-tensor implementation. No model, tokenizer files or network are needed.
#include "../examples/lfm2-dapo/src/rollout_tensor_batch.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void expect(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
template <class F> void invalid(F &&f) {
    try {
        f();
    } catch (const std::invalid_argument &) {
        return;
    }
    throw std::runtime_error("expected invalid_argument");
}
void test_rollout_tensor_batch() {
    using namespace dapo;
    std::vector<Problem> problems{{{1, 2, 3}, "a"}, {{4}, "b"}};
    std::vector<Rollout> rows(4);
    rows[0].ids = {1, 2, 3, 5, 0};
    rows[0].old = {-0.5f, -1.5f};
    rows[0].outcome.advantage = 0.75;
    rows[0].stopped = true;
    rows[1].ids = {1, 2, 3};
    rows[1].outcome.advantage = -0.75;
    rows[2].ids = {4, 6, 7, 0};
    rows[2].old = {-2.f, -3.f, -4.f};
    rows[3].ids = {4, 0};
    rows[3].old = {-0.25f};
    std::vector<std::size_t> groups{2, 2};
    cx::tensor::TrainingBatchOptions options;
    options.vocab_size = 10;
    options.pad_id = 0;
    auto batch = make_rollout_tensor_batch(problems, rows, groups, options);
    expect(batch.training.batch_size == 4 && batch.training.time == 4, "shape");
    expect(batch.group_offsets == std::vector<std::size_t>({0, 2, 4}), "groups");
    expect(batch.training.lengths == std::vector<std::size_t>({4, 2, 3, 1}), "lengths");
    const std::vector<std::uint8_t> mask{0,0,1,1, 0,0,0,0, 1,1,1,0, 1,0,0,0};
    const std::vector<float> old{0,0,-0.5f,-1.5f, 0,0,0,0, -2,-3,-4,0, -0.25f,0,0,0};
    expect(batch.response_mask == mask && batch.old_logp == old, "causal alignment");
    expect(batch.advantages == std::vector<double>({0.75,-0.75,0,0}), "advantages");
    const auto ignore = options.ignore_label;
    expect(batch.training.labels == std::vector<std::size_t>({
        2,3,5,0, 2,3,ignore,ignore, 6,7,0,ignore, 0,ignore,ignore,ignore}), "labels");
    auto view = batch.training.input_ids.view();
    expect(view.dtype() == cx::tensor::DType::i64, "input dtype");
    std::int64_t first = -1;
    expect(view.storage.size() >= sizeof(first), "input storage");
    std::memcpy(&first, view.storage.data(), sizeof(first));
    expect(first == 1, "input token");
    rows[0].ids[0] = 9;
    expect(batch.training.labels[0] == 2 && batch.old_logp == old, "ownership");
    invalid([&] { make_rollout_tensor_batch(problems, rows, groups, options); });
    rows[0].ids[0] = 1;
    rows[0].old.pop_back();
    invalid([&] { make_rollout_tensor_batch(problems, rows, groups, options); });
    rows[0].old.push_back(-1.5f);
    rows[0].old[0] = std::numeric_limits<float>::quiet_NaN();
    invalid([&] { make_rollout_tensor_batch(problems, rows, groups, options); });
    rows[0].old[0] = -0.5f;
    rows[2].ids[1] = 10;
    invalid([&] { make_rollout_tensor_batch(problems, rows, groups, options); });
    rows[2].ids[1] = 6;
    groups = {1, 2};
    invalid([&] { make_rollout_tensor_batch(problems, rows, groups, options); });
    groups = {0, 4};
    invalid([&] { make_rollout_tensor_batch(problems, rows, groups, options); });
    groups = {2, 2};
    problems[0].ids.clear();
    invalid([&] { make_rollout_tensor_batch(problems, rows, groups, options); });
}
void test_empty_response() {
    using namespace dapo;
    std::vector<Problem> problems{{{3}, ""}};
    std::vector<Rollout> rows(1);
    rows[0].ids = {3};
    std::vector<std::size_t> groups{1};
    cx::tensor::TrainingBatchOptions options;
    options.vocab_size = 4;
    auto batch = make_rollout_tensor_batch(problems, rows, groups, options);
    expect(batch.training.batch_size == 1 && batch.training.time == 0, "empty response shape");
    expect(batch.response_mask.empty() && batch.old_logp.empty(), "empty response mask");
    expect(batch.group_offsets == std::vector<std::size_t>({0,1}), "empty response group");
}
} // namespace

int main() {
    try {
        test_rollout_tensor_batch();
        test_empty_response();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
