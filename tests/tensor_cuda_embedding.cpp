#include <cx/tensor/cuda_embedding.hpp>

#include <array>
#include <cstdint>
#include <gtest/gtest.h>

namespace cx::tensor {
namespace {

TEST(CudaEmbedding, GathersRowsOnDeviceAndPreservesRequestedOrder) {
    auto device_count = cuda_device_count();
    ASSERT_TRUE(device_count);
    if (*device_count == 0) GTEST_SKIP() << "CUDA device unavailable";

    auto table = Tensor::allocate(DType::f32, Shape{3, 2});
    ASSERT_TRUE(table);
    auto values = table->view().as<float>();
    values[0] = 1.0f; values[1] = 2.0f;
    values[2] = 3.0f; values[3] = 4.0f;
    values[4] = 5.0f; values[5] = 6.0f;

    auto embedding = CudaEmbedding::from_view(std::as_const(*table).view());
    ASSERT_TRUE(embedding);
    const std::array<std::int64_t, 3> indices{2, 0, 1};
    auto result = embedding->gather_rows(indices);
    ASSERT_TRUE(result);
    EXPECT_EQ(result->shape(), (Shape{3, 2}));
    const auto actual = std::as_const(*result).view().as<float>();
    const std::array<float, 6> expected{5.0f, 6.0f, 1.0f, 2.0f, 3.0f, 4.0f};
    for (std::size_t i = 0; i < expected.size(); ++i) EXPECT_FLOAT_EQ(actual[i], expected[i]);
}

TEST(CudaEmbedding, RejectsOutOfBoundsIndices) {
    auto device_count = cuda_device_count();
    ASSERT_TRUE(device_count);
    if (*device_count == 0) GTEST_SKIP() << "CUDA device unavailable";
    auto table = Tensor::allocate(DType::f32, Shape{2, 1});
    ASSERT_TRUE(table);
    auto embedding = CudaEmbedding::from_view(std::as_const(*table).view());
    ASSERT_TRUE(embedding);
    const std::array<std::int64_t, 1> indices{2};
    auto result = embedding->gather_rows(indices);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::bounds);
}

} // namespace
} // namespace cx::tensor
