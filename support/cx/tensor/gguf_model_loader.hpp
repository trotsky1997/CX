#pragma once

#include "gguf.hpp"
#include "gguf_vocabulary.hpp"
#include "gguf_bpe_tokenizer.hpp"
#include "tensor.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace cx::tensor {

// A descriptor mirrors declarations in the GGUF metadata and tensor table.
// Tensor dimensions retain GGML's fastest-first order.
struct GgufTensorDescriptor {
    std::string name;
    std::vector<std::uint64_t> dimensions;
    std::uint32_t type = 0;
    std::uint64_t offset = 0;
};

struct GgufArchitectureDescriptor {
    std::string architecture;
    std::vector<GgufTensorDescriptor> tensors;
};

struct GgufModelParameter {
    GgufTensorDescriptor descriptor;
    Tensor value;
};

struct GgufTensorDeclaration {
    GgufTensorDescriptor descriptor;
    std::size_t encoded_bytes = 0;
};

struct GgufModelLoaderOptions {
    std::size_t max_tensor_bytes = default_max_bytes;
    // Explicit independent budget for retaining the complete owned GGUF image.
    // Default preserves existing support for models larger than one tensor.
    std::size_t max_image_bytes = std::numeric_limits<std::size_t>::max();
};

// Owns its source image and loaded tensor values.
// Loading is explicit by tensor name; no architecture-specific names or
// required-tensor conventions are inferred.
class GgufModelLoader {
    gguf::Document document_;
    cx::Buffer image_;
    GgufModelLoaderOptions options_;

    GgufModelLoader(gguf::Document document, cx::Buffer image,
                    GgufModelLoaderOptions options)
        : document_(std::move(document)), image_(std::move(image)), options_(options) {}

public:
    static Result<GgufModelLoader> from_image(
        cx::Bytes image, GgufModelLoaderOptions options = {},
        gguf::Limits limits = {});

    const gguf::Document& document() const noexcept { return document_; }
    Result<gguf::Vocabulary> vocabulary(gguf::VocabularyLimits limits={}) const {
        return gguf::Vocabulary::from_document(document_,limits);
    }
    Result<GgufBpeTokenizer> byte_bpe_tokenizer(GgufBpeOptions options={}) const {
        return GgufBpeTokenizer::from_document(document_,options);
    }

    // Returns the declared architecture string and every declared tensor.
    // An absent general.architecture entry is reported as an error.
    Result<GgufArchitectureDescriptor> architecture() const;

    // The declaration is owned and remains available even for unsupported encodings.
    Result<GgufTensorDescriptor> tensor_descriptor(std::string_view name) const;
    // Reports the exact known storage size under the loader's byte budget.
    Result<GgufTensorDeclaration> tensor_declaration(std::string_view name) const;

    // Loads the named tensor into owned storage through the existing GGUF
    // tensor loader. Missing names and unsupported encodings propagate its
    // typed errors.
    Result<GgufModelParameter> load_parameter(std::string_view name) const;
};

} // namespace cx::tensor
