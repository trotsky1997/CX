#include <cx/tensor/gguf_model_loader.hpp>
#include <cx/tensor/gguf_write.hpp>

#include <cassert>
#include <cstdint>
#include <vector>
#include <utility>

using namespace cx::tensor;

int main() {
    const Shape shape{3, 2};
    auto tensor = Tensor::zeros(DType::f32, shape);
    assert(tensor);
    const std::vector<NamedTensorView> tensors{
        {"layer.weight", std::as_const(*tensor).view()}
    };
    auto image = write_gguf("test", tensors);
    assert(image);
    auto loader = GgufModelLoader::from_image(image->bytes());
    assert(loader);
    image->clear();

    auto descriptor = loader->tensor_descriptor("layer.weight");
    assert(descriptor);
    assert(descriptor->name == "layer.weight");
    assert((descriptor->dimensions == std::vector<std::uint64_t>{2, 3}));
    assert(descriptor->type == 0);
    const auto& original = loader->document().tensors.front();
    assert(descriptor->offset == original.offset);

    gguf::TensorInfo blocked; blocked.dimensions={32,2}; blocked.type=2;
    auto quantized=gguf::encoded_tensor_bytes(blocked);
    assert(quantized && *quantized==36);
    auto declaration = loader->tensor_declaration("layer.weight");
    assert(declaration);
    assert(declaration->descriptor.name == original.name);
    assert(declaration->descriptor.dimensions == original.dimensions);
    assert(declaration->descriptor.type == original.type);
    assert(declaration->descriptor.offset == original.offset);
    assert(declaration->encoded_bytes == 6 * sizeof(float));

    auto missing_descriptor = loader->tensor_descriptor("missing.weight");
    auto missing_declaration = loader->tensor_declaration("missing.weight");
    auto missing_parameter = loader->load_parameter("missing.weight");
    assert(!missing_descriptor && !missing_declaration && !missing_parameter);
    assert(missing_descriptor.error().code == ErrorCode::invalid_data);
    assert(missing_declaration.error().code == ErrorCode::invalid_data);
    assert(missing_parameter.error().code == ErrorCode::invalid_data);

    auto architecture = loader->architecture();
    assert(architecture && architecture->architecture == "test");
    auto parameter = loader->load_parameter("layer.weight");
    assert(parameter);
    assert(parameter->descriptor.dimensions == original.dimensions);
    return 0;
}
