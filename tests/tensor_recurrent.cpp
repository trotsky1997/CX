#include "cx/tensor/recurrent.hpp"
#include "cx/tensor/gru_cell_backward.hpp"

#include <cassert>
#include <cmath>
#include <cstdlib>
#include <span>
#include <limits>
#include <cstdio>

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
    auto too_small = lstm_cell(x.view(),h.view(),c.view(),lw,7);
    assert(!too_small&&too_small.error().code==ErrorCode::allocation);
    auto lstm = lstm_cell(x.view(), h.view(), c.view(), lw,8);
    assert(lstm);
    const std::size_t ix[] = {0, 0};
    auto lc = read_f32(lstm->cell.view(), ix);
    auto lh = read_f32(lstm->hidden.view(), ix);
    assert(lc && lh);
    near(*lc, 0.4f);
    near(*lh, 0.5f * std::tanh(0.4f));
    assert(write_f32(lstm->hidden.view(),ix,9));
    near(*read_f32(lstm->cell.view(),ix),.4f);
    assert(write_f32(c.view(),ix,4));
    near(*read_f32(lstm->cell.view(),ix),.4f);
    auto again=lstm_cell(x.view(),h.view(),c.view(),lw,8);
    assert(again);near(*read_f32(again->cell.view(),ix),2);
    near(*read_f32(lstm->cell.view(),ix),.4f);

    // GRU zero projections give z=r=0.5 and candidate=0, retaining half of
    // the previous hidden state. This checks state carry with zero weights.
    auto wi_g = make_tensor({3, 1}, zeros3, 3);
    auto wh_g = make_tensor({3, 1}, zeros3, 3);
    GruWeights gw{wi_g.view(), wh_g.view(), std::nullopt, std::nullopt};
    auto bad_gru=gru_cell(x.view(),h.view(),gw,3);
    assert(!bad_gru&&bad_gru.error().code==ErrorCode::allocation);
    auto gru = gru_cell(x.view(), h.view(), gw,4);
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

    // Valid finite gate projections whose F32 intermediate products overflow
    // and cancel. Both native candidate gates must see affine residual 1.
    const float hi=std::numeric_limits<float>::max();
    const float backing_data[]{hi,99,1,99,-hi,99};
    auto backing=make_tensor({1,6},backing_data,6);
    TensorView strided=backing.view();strided.layout.shape[1]=3;strided.layout.strides[1]*=2;
    const float zero[]{0},one[]{1};
    auto previous=make_tensor({1,1},zero,1),upstream=make_tensor({1,1},one,1);
    const float input_l[]{0,0,0,0,0,0,2,1,2,0,0,0};
    const float input_g[]{0,0,0,0,0,0,2,1,2};
    auto il=make_tensor({4,3},input_l,12),ig=make_tensor({3,3},input_g,9);
    auto lb=make_tensor({4},zeros4,4),gb=make_tensor({3},zeros3,3);
    LstmWeights accurate_l{il.view(),wh_l.view(),lb.view(),std::nullopt};
    GruWeights accurate_g{ig.view(),wh_g.view(),gb.view(),std::nullopt};
    auto lo=lstm_cell(strided,previous.view(),previous.view(),accurate_l,8);
    auto go=gru_cell(strided,previous.view(),accurate_g,4);
    assert(lo&&go);
    const float cand=std::tanh(1.f),expected=.5f*cand;
    near(*read_f32(lo->cell.view(),ix),expected);
    near(*read_f32(lo->hidden.view(),ix),.5f*std::tanh(expected));
    near(*read_f32(go->view(),ix),expected);
    auto lv=lstm_cell_backward(strided,previous.view(),previous.view(),accurate_l,upstream.view(),LstmOutput::cell);
    auto gv=gru_cell_backward(strided,previous.view(),accurate_g,upstream.view());
    assert(lv&&gv&&lv->input_bias&&gv->input_bias);
    const float derivative=.5f*(1-cand*cand);
    near(*read_f32(lv->input_bias->view(),Shape{2}),derivative);
    near(*read_f32(gv->input_bias->view(),Shape{2}),derivative);
    near(*read_f32(lv->input_weights.view(),Shape{2,1}),derivative);
    near(*read_f32(gv->input_weights.view(),Shape{2,1}),derivative);
    assert(lo->cell.view().storage.data()!=strided.storage.data());
    assert(gv->input_weights.view().storage.data()!=ig.view().storage.data());
    assert(write_f32(backing.view(),Shape{0,2},99));
    near(*read_f32(lo->cell.view(),ix),expected);
    near(*read_f32(gv->input_weights.view(),Shape{2,1}),derivative);
    std::puts("instrumentation: actual strided LSTM/GRU forward and backward recomputation preserve candidate affine residual and independent outputs");
    // Unit: candidate tanh(20) and sigmoid(20) round to one in F32,
    // but their weighted analytic derivatives do not vanish.
    const float tail_bias[]{20,0,20,20}, early_cell[]{1}, large_grad[]{1e10f};
    auto tb=make_tensor({4},tail_bias,4),old_cell=make_tensor({1,1},early_cell,1);
    auto seed=make_tensor({1,1},large_grad,1);
    LstmWeights tail{wi_l.view(),wh_l.view(),tb.view(),std::nullopt};
    auto cell_vjp=lstm_cell_backward(x.view(),previous.view(),old_cell.view(),tail,seed.view(),LstmOutput::cell);
    assert(cell_vjp&&cell_vjp->input_bias);
    const auto relative=[](float actual,double ref) {
        assert(ref>0&&actual>0&&std::abs(actual/ref-1)<1e-5);
    };
    const double t20=std::exp(-20.),t40=std::exp(-40.);
    relative(*read_f32(cell_vjp->input_bias->view(),Shape{0}),1e10*t20/((1+t20)*(1+t20)));
    relative(*read_f32(cell_vjp->input_bias->view(),Shape{2}),.5e10*4*t40/((1+t40)*(1+t40)));
    assert(*read_f32(cell_vjp->input_bias->view(),Shape{3})==0);
    // Real forward -> hidden VJP over a strided old-cell owner. The
    // exposed hidden is one, yet the cell-state gradient is nonzero.
    const float old_backing[]{19.5f,99},neutral_bias[]{20,0,20,20};
    auto cb=make_tensor({1,2},old_backing,2),nb=make_tensor({4},neutral_bias,4);
    TensorView cv=cb.view();cv.layout.shape[1]=1;cv.layout.strides[1]*=2;
    LstmWeights saturated{wi_l.view(),wh_l.view(),nb.view(),std::nullopt};
    auto sat=lstm_cell(x.view(),previous.view(),cv,saturated);
    assert(sat&&*read_f32(sat->cell.view(),ix)==20&&*read_f32(sat->hidden.view(),ix)==1);
    auto hvjp=lstm_cell_backward(x.view(),previous.view(),cv,saturated,seed.view(),LstmOutput::hidden);
    assert(hvjp&&hvjp->input_bias);
    relative(*read_f32(hvjp->previous_cell.view(),ix),1e10*4*t40/((1+t40)*(1+t40)));
    relative(*read_f32(hvjp->input_bias->view(),Shape{3}),1e10*t20/((1+t20)*(1+t20)));
    assert(hvjp->previous_cell.view().storage.data()!=cv.storage.data());
    assert(write_f32(cb.view(),Shape{0,0},0));
    assert(*read_f32(sat->cell.view(),ix)==20);
    relative(*read_f32(hvjp->previous_cell.view(),ix),1e10*4*t40/((1+t40)*(1+t40)));
    std::puts("instrumentation: saturated native LSTM forward/hidden VJP retain weighted derivative tails and owned gradients");
    return EXIT_SUCCESS;
}
