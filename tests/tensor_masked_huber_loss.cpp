// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/masked_huber_loss.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace {

using cx::tensor::DType;
using cx::tensor::EmptyLossPolicy;
using cx::tensor::Layout;
using cx::tensor::LossResult;
using cx::tensor::MeanLossOptions;
using cx::tensor::Shape;
using cx::tensor::TensorView;
using cx::tensor::index_from_linear;
using cx::tensor::masked_huber_loss;
using cx::tensor::read_f32;

bool approx_equal(float a, float b, float tol = 1e-5f) {
    return std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= tol;
}

// NOTE: Layout/TensorView construction helpers assume tensor.hpp layout/view
// structure (omitted from provided source references).
TensorView make_f32_view(std::span<const float> data, Shape shape,
                         std::vector<std::size_t> strides = {}) {
    if (strides.empty()) {
        return TensorView{*contiguous_layout(DType::f32, std::move(shape)),
                          std::as_bytes(data)};
    }
    for(auto& stride:strides)stride*=sizeof(float);
    return TensorView{Layout{DType::f32, std::move(shape), std::move(strides)},
                      std::as_bytes(data)};
}

std::vector<float> read_all_f32(TensorView view, std::size_t count) {
    std::vector<float> out;
    out.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        auto val = read_f32(view, index_from_linear(view.layout.shape, i));
        assert(val.has_value());
        out.push_back(*val);
    }
    return out;
}

void test_quadratic_linear_boundary_and_excluded_gradients() {
    // Included differences: -0.5 (quad), +1.0 (boundary), +2.5 (linear), -3.0 (linear)
    // Excluded positions have large/nonzero diffs and must yield zero gradient.
    const std::array<float, 6> pred{1.5f, 100.0f, 3.0f, 4.5f, -50.0f, -1.0f};
    const std::array<float, 6> tgt{2.0f, -100.0f, 2.0f, 2.0f, 50.0f, 2.0f};
    const std::array<std::uint8_t, 6> u8_mask{1, 0, 1, 1, 0, 1};
    const std::array<bool, 6> bool_mask{true, false, true, true, false, true};
    const std::array<float, 6> f32_mask{1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f};

    const float delta = 1.0f;
    // Losses: 0.5*0.25 = 0.125; 0.5*1 = 0.5; 1*(2.5-0.5) = 2.0; 1*(3.0-0.5) = 2.5
    // Mean over 4 included elements: (0.125 + 0.5 + 2.0 + 2.5) / 4 = 1.28125
    const float expected_loss = 1.28125f;
    const std::array<float, 6> expected_grad{
        -0.5f / 4.0f, 0.0f, 1.0f / 4.0f, 1.0f / 4.0f, 0.0f, -1.0f / 4.0f};

    auto p_view = make_f32_view(pred, {2, 3});
    auto t_view = make_f32_view(tgt, {2, 3});
    auto m_view = make_f32_view(f32_mask, {2, 3});

    auto check_result = [&](const LossResult& res) {
        assert(approx_equal(res.value, expected_loss));
        assert(res.gradient.view().layout.shape == (Shape{2, 3}));
        auto grads = read_all_f32(res.gradient.view(), 6);
        for (std::size_t i = 0; i < 6; ++i) {
            assert(approx_equal(grads[i], expected_grad[i]));
        }
    };

    auto res_u8 = masked_huber_loss(p_view, t_view, u8_mask, delta);
    assert(res_u8.has_value());
    check_result(*res_u8);

    auto res_bool = masked_huber_loss(p_view, t_view, bool_mask, delta);
    assert(res_bool.has_value());
    check_result(*res_bool);

    auto res_f32 = masked_huber_loss(p_view, t_view, m_view, delta);
    assert(res_f32.has_value());
    check_result(*res_f32);
}

void test_strided_views_and_owning_contiguous_result() {
    // Logical [2, 2] views extracted with non-unit strides.
    // pred logical: [[1.0, 4.0], [2.0, -2.0]]
    // tgt  logical: [[0.5, 1.0], [2.0,  0.0]]
    // mask logical: [[1.0, 0.0], [1.0,  1.0]]
    const std::array<float, 8> pred_buf{1.0f, 999.0f, 4.0f, 999.0f,
                                        2.0f, 999.0f, -2.0f, 999.0f};
    const std::array<float, 8> tgt_buf{0.5f, 1.0f, 2.0f, 0.0f,
                                       888.0f, 888.0f, 888.0f, 888.0f};
    const std::array<float, 8> mask_buf{1.0f, 777.0f, 0.0f, 777.0f,
                                        1.0f, 777.0f, 1.0f, 777.0f};

    // Strides in elements: pred/mask [4, 2], tgt [2, 1]
    auto p_view = make_f32_view(pred_buf, {2, 2}, {4, 2});
    auto t_view = make_f32_view(tgt_buf, {2, 2}, {2, 1});
    auto m_view = make_f32_view(mask_buf, {2, 2}, {4, 2});

    const float delta = 1.5f;
    // Included diffs: 0.5 (quad -> 0.125), 0.0 (quad -> 0.0), -2.0 (linear -> 1.5*(2.0-0.75)=1.875)
    // Mean over 3: 2.0 / 3.0
    auto res = masked_huber_loss(p_view, t_view, m_view, delta);
    assert(res.has_value());
    assert(approx_equal(res->value, 2.0f / 3.0f));
    assert(res->gradient.view().layout.shape == (Shape{2, 2}));

    auto grads = read_all_f32(res->gradient.view(), 4);
    assert(approx_equal(grads[0], 0.5f / 3.0f));
    assert(approx_equal(grads[1], 0.0f));
    assert(approx_equal(grads[2], 0.0f));
    assert(approx_equal(grads[3], -1.5f / 3.0f));
}

void test_large_difference_stability() {
    const std::array<float, 2> pred{1e38f, -1e38f};
    const std::array<float, 2> tgt{-1e38f, 1e38f};
    const std::array<bool, 2> mask{true, true};

    auto res = masked_huber_loss(make_f32_view(pred, {2}), make_f32_view(tgt, {2}),
                                 mask, 0.5f);
    assert(res.has_value());
    assert(std::isfinite(res->value));
    auto grads = read_all_f32(res->gradient.view(), 2);
    assert(approx_equal(grads[0], 0.25f));
    assert(approx_equal(grads[1], -0.25f));
}

void test_empty_and_all_excluded_policies() {
    const std::array<float, 0> empty_buf{};
    const std::array<std::uint8_t, 0> empty_mask{};
    auto e_view = make_f32_view(empty_buf, {2, 0});

    assert(!masked_huber_loss(e_view, e_view, empty_mask, 1.0f,
                              {.empty_policy = EmptyLossPolicy::error})
                .has_value());

    auto e_zero = masked_huber_loss(e_view, e_view, empty_mask, 1.0f,
                                    {.empty_policy = EmptyLossPolicy::zero});
    assert(e_zero.has_value());
    assert(e_zero->value == 0.0f);
    assert(e_zero->gradient.view().layout.shape == (Shape{2, 0}));

    const std::array<float, 3> pred{1.0f, 2.0f, 3.0f};
    const std::array<float, 3> tgt{0.0f, 0.0f, 0.0f};
    const std::array<std::uint8_t, 3> all_zero_mask{0, 0, 0};
    auto p_view = make_f32_view(pred, {3});
    auto t_view = make_f32_view(tgt, {3});

    assert(!masked_huber_loss(p_view, t_view, all_zero_mask, 1.0f,
                              {.empty_policy = EmptyLossPolicy::error})
                .has_value());

    auto z_res = masked_huber_loss(p_view, t_view, all_zero_mask, 1.0f,
                                   {.empty_policy = EmptyLossPolicy::zero});
    assert(z_res.has_value());
    assert(z_res->value == 0.0f);
    auto grads = read_all_f32(z_res->gradient.view(), 3);
    for (float g : grads) {
        assert(g == 0.0f);
    }
}

void test_validation_rejects_bad_delta_mask_shapes_and_nonfinite() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();

    const std::array<float, 2> ok_a{1.0f, 2.0f};
    const std::array<float, 2> ok_b{1.5f, 2.5f};
    const std::array<bool, 2> ok_bool{true, false};
    auto a_view = make_f32_view(ok_a, {2});
    auto b_view = make_f32_view(ok_b, {2});

    // Invalid deltas
    assert(!masked_huber_loss(a_view, b_view, ok_bool, 0.0f).has_value());
    assert(!masked_huber_loss(a_view, b_view, ok_bool, -1.0f).has_value());
    assert(!masked_huber_loss(a_view, b_view, ok_bool, nan).has_value());
    assert(!masked_huber_loss(a_view, b_view, ok_bool, inf).has_value());

    // Shape / mask length mismatches
    auto b_other_shape = make_f32_view(ok_b, {1, 2});
    assert(!masked_huber_loss(a_view, b_other_shape, ok_bool, 1.0f).has_value());
    const std::array<std::uint8_t, 3> wrong_len_mask{1, 0, 1};
    assert(!masked_huber_loss(a_view, b_view, wrong_len_mask, 1.0f).has_value());
    const std::array<float, 2> ok_f32_mask{1.0f, 0.0f};
    assert(!masked_huber_loss(a_view, b_view,
                              make_f32_view(ok_f32_mask, {1, 2}), 1.0f)
                .has_value());

    // Invalid mask values (must be 0 or 1)
    const std::array<std::uint8_t, 2> bad_u8_mask{1, 2};
    assert(!masked_huber_loss(a_view, b_view, bad_u8_mask, 1.0f).has_value());
    const std::array<float, 2> bad_f32_mask_frac{1.0f, 0.5f};
    assert(!masked_huber_loss(a_view, b_view,
                              make_f32_view(bad_f32_mask_frac, {2}), 1.0f)
                .has_value());
    const std::array<float, 2> bad_f32_mask_nan{1.0f, nan};
    assert(!masked_huber_loss(a_view, b_view,
                              make_f32_view(bad_f32_mask_nan, {2}), 1.0f)
                .has_value());

    // Nonfinite inputs rejected even at excluded positions and in zero-reduction mode
    const std::array<float, 2> bad_pred{1.0f, nan};
    const std::array<std::uint8_t, 2> exclude_second{1, 0};
    assert(!masked_huber_loss(make_f32_view(bad_pred, {2}), b_view,
                              exclude_second, 1.0f)
                .has_value());
    const std::array<float, 2> bad_tgt{1.0f, inf};
    const std::array<std::uint8_t, 2> exclude_all{0, 0};
    assert(!masked_huber_loss(a_view, make_f32_view(bad_tgt, {2}), exclude_all,
                              1.0f, {.empty_policy = EmptyLossPolicy::zero})
                .has_value());
}

} // namespace

int main() {
    test_quadratic_linear_boundary_and_excluded_gradients();
    test_strided_views_and_owning_contiguous_result();
    test_large_difference_stability();
    test_empty_and_all_excluded_policies();
    test_validation_rejects_bad_delta_mask_shapes_and_nonfinite();
    return 0;
}
