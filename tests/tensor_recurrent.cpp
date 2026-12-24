#include "cx/tensor/recurrent.hpp"

#include <cassert>
#include <cmath>
#include <cstdlib>
#include <span>

using namespace cx::tensor;

namespace {
Tensor make_tensor(Shape shape, const float* values, std::size_t count) {
    auto made = Tensor::allocate(DType::f32, std::move(shape));
    assert(made);
    Tensor tensor = std::move(*made);
    auto view = tensor.view();
    for (std::size_t i = 0; i < count; ++i) {
        const auto ix = index_from_linear(tensor.shape(), i);
        auto wrote = write_f32(view, ix, values[i]);
        assert(wrote);
    }
    return tensor;
}

void near(float actual, float expected) {
    assert(std::fabs(actual - expected) < 1e-5f);
}
}

int main() {
    // Zero projections make every LSTM gate neutral/zero: cell is halved and
    // hidden is sigmoid(0) * tanh(new_cell), despite nonzero incoming state.
    const float x_data[] = {0.0f};
    const float h_data[] = {0.4f};
    const float c_data[] = {0.8f};
    const float zeros4[] = {0, 0, 0, 0};
    const float zeros3[] = {0, 0, 0};
    auto x = make_tensor({1, 1}, x_data, 1);
    auto h = make_tensor({1, 1}, h_data, 1);
    auto c = make_tensor({1, 1}, c_data, 1);
    auto wi_l = make_tensor({4, 1}, zeros4, 4);
    auto wh_l = make_tensor({4, 1}, zeros4, 4);
    LstmWeights lw{wi_l.view(), wh_l.view(), std::nullopt, std::nullopt};
    auto lstm = lstm_cell(x.view(), h.view(), c.view(), lw);
    assert(lstm);
    const std::size_t ix[] = {0, 0};
    auto lc = read_f32(lstm->cell.view(), ix);
    auto lh = read_f32(lstm->hidden.view(), ix);
    assert(lc && lh);
    near(*lc, 0.4f);
    near(*lh, 0.5f * std::tanh(0.4f));

    // GRU zero projections give z=r=0.5 and candidate=0, retaining half of
    // the previous hidden state. This checks state carry with zero weights.
    auto wi_g = make_tensor({3, 1}, zeros3, 3);
    auto wh_g = make_tensor({3, 1}, zeros3, 3);
    GruWeights gw{wi_g.view(), wh_g.view(), std::nullopt, std::nullopt};
    auto gru = gru_cell(x.view(), h.view(), gw);
    assert(gru);
    auto gh = read_f32(gru->view(), ix);
    assert(gh);
    near(*gh, 0.2f);

    // A nonzero candidate bias proves optional bias use and gate ordering.
    const float candidate_bias[] = {0.0f, 0.0f, 0.25f};
    auto bias = make_tensor({3}, candidate_bias, 3);
    GruWeights biased{wi_g.view(), wh_g.view(), bias.view(), std::nullopt};
    auto biased_gru = gru_cell(x.view(), h.view(), biased);
    assert(biased_gru);
    auto bgh = read_f32(biased_gru->view(), ix);
    assert(bgh);
    near(*bgh, 0.2f + 0.5f * std::tanh(0.25f));
    return EXIT_SUCCESS;
}
