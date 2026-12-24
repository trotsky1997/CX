#include <cx/tensor/gguf_model_loader.hpp>
#include <cx/tensor/gguf_write.hpp>

#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

using namespace cx::tensor;

int main() {
    // A source-only contract test: build a tiny local GGUF image, inspect its
    // declared architecture and tensor descriptor, and load owned parameter
    // material using the public loader interface.
    const Shape shape{2};
    auto tensor = Tensor::zeros(DType::f32, shape);
    assert(tensor);
    std::vector<NamedTensorView> tensors;
    tensors.push_back({"token_embd.weight", tensor.value().view()});

    GgufWriteOptions write_options;

    auto image = write_gguf("test", tensors, write_options);
    assert(image);

    GgufModelLoaderOptions loader_options;
    auto loader = GgufModelLoader::from_image(image.value().bytes(), loader_options);
    assert(loader);
    image->clear();

    auto architecture = loader.value().architecture();
    assert(architecture);
    assert(architecture.value().architecture == "test");
    assert(architecture.value().tensors.size() == 1);
    assert(architecture.value().tensors.front().name == "token_embd.weight");

    auto parameter = loader.value().load_parameter("token_embd.weight");
    assert(parameter);
    assert(parameter.value().descriptor.dimensions == std::vector<std::uint64_t>{2});

    auto absent = loader.value().load_parameter("missing.weight");
    assert(!absent);
    return 0;
}
