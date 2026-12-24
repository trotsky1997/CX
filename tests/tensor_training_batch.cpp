#include <cx/tensor/training_batch.hpp>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <vector>

namespace {

using namespace cx::tensor;

std::vector<std::int64_t> read_ids(const Tensor& tensor, std::size_t count) {
    assert(tensor.dtype() == DType::i64);
    std::vector<std::int64_t> result(count);
    if (count != 0) {
        const auto view = tensor.view();
        std::memcpy(result.data(), view.storage.data(), count * sizeof(std::int64_t));
    }
    return result;
}

template<class Exception, class F>
void expect_throw(F&& f) {
    bool caught = false;
    try { f(); }
    catch (const Exception&) { caught = true; }
    assert(caught);
}

void test_shift_and_padding() {
    TrainingBatch batch = [] {
        std::vector<std::int64_t> a{1, 0, 3, 4};
        std::vector<std::int64_t> b{5, 6};
        std::vector<std::int64_t> c{};
        std::vector<std::int64_t> d{7};
        const std::array<std::span<const std::int64_t>, 4> rows{a, b, c, d};
        return make_training_batch(rows, {8, 0, 99});
    }();
    assert(batch.batch_size == 4 && batch.time == 3);
    assert((batch.input_ids.shape() == Shape{4, 3}));
    assert((read_ids(batch.input_ids, 12) ==
            std::vector<std::int64_t>{1, 0, 3, 5, 0, 0, 0, 0, 0, 0, 0, 0}));
    assert((batch.labels == std::vector<std::size_t>{0u, 3, 4,
            6, 99, 99, 99, 99, 99, 99, 99, 99}));
    assert((batch.lengths == std::vector<std::size_t>{3, 1, 0, 0}));
}

void test_empty_and_singleton() {
    auto empty = make_training_batch({}, {4, 0, 9});
    assert(empty.batch_size == 0 && empty.time == 0);
    assert(empty.labels.empty() && empty.lengths.empty());
    const std::array<std::int64_t, 1> token{2};
    const std::array<std::span<const std::int64_t>, 1> rows{token};
    auto single = make_training_batch(rows, {4, 0, 9});
    assert(single.time == 0 && single.labels.empty());
    assert((single.lengths == std::vector<std::size_t>{0}));
}

void test_invalid_inputs() {
    const std::array<std::int64_t, 2> negative{1, -1};
    const std::array<std::int64_t, 2> outside{1, 4};
    const std::array<std::int64_t, 2> valid{1, 2};
    const std::array<std::span<const std::int64_t>, 1> a{negative}, b{outside}, c{valid};
    expect_throw<std::invalid_argument>([&] { make_training_batch(a, {4, 0, 9}); });
    expect_throw<std::invalid_argument>([&] { make_training_batch(b, {4, 0, 9}); });
    expect_throw<std::invalid_argument>([&] { make_training_batch(c, {0, 0, 9}); });
    expect_throw<std::invalid_argument>([&] { make_training_batch(c, {4, 4, 9}); });
    expect_throw<std::invalid_argument>([&] { make_training_batch(c, {4, 0, 2}); });
    expect_throw<std::length_error>([&] { make_training_batch(c, {4, 0, 9, 1}); });
}

} // namespace

int main() {
    test_shift_and_padding();
    test_empty_and_singleton();
    test_invalid_inputs();
}
