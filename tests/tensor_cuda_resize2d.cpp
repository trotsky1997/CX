// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/cuda_resize2d.hpp>

#include <cassert>
#include <cmath>
#include <cstddef>
#include <vector>

using namespace cx::tensor;

int main() {
    constexpr std::size_t batches = 1, channels = 1, height = 2, width = 2;
    const std::vector<float> values{1.0f, 3.0f, 5.0f, 7.0f};
    auto source = Tensor::from_data(DType::f32, Shape{batches, channels, height, width}, values);
    assert(source);

    Resize2dOptions options;
    options.output_h = 3;
    options.output_w = 3;
    options.coordinates = Resize2dCoordinates::half_pixel;

    auto nearest = cuda_resize2d_nearest(source->view(), options);
    assert(nearest);
    const std::vector<float> expected_nearest{1, 3, 3, 5, 7, 7, 5, 7, 7};
    const auto* nearest_data = static_cast<const float*>(nearest->view().storage.data());
    for (std::size_t i = 0; i < expected_nearest.size(); ++i)
        assert(nearest_data[i] == expected_nearest[i]);

    auto bilinear = cuda_resize2d_bilinear(source->view(), options);
    assert(bilinear);
    const std::vector<float> expected_bilinear{1, 2, 3, 3, 4, 5, 5, 6, 7};
    const auto* bilinear_data = static_cast<const float*>(bilinear->view().storage.data());
    for (std::size_t i = 0; i < expected_bilinear.size(); ++i)
        assert(std::fabs(bilinear_data[i] - expected_bilinear[i]) < 1e-6f);

    options.coordinates = Resize2dCoordinates::align_corners;
    auto aligned = cuda_resize2d_bilinear(source->view(), options);
    assert(aligned);
    const std::vector<float> expected_aligned{1, 2, 3, 3, 4, 5, 5, 6, 7};
    const auto* aligned_data = static_cast<const float*>(aligned->view().storage.data());
    for (std::size_t i = 0; i < expected_aligned.size(); ++i)
        assert(std::fabs(aligned_data[i] - expected_aligned[i]) < 1e-6f);
    return 0;
}
