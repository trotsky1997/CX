// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "io.hpp"
#include "network.hpp"
#include <bit>
#include <map>

namespace dapo {
static_assert(std::endian::native == std::endian::little);

inline Architecture check_config(const fs::path &root) {
    Architecture a;
    auto config = document(root / "config.json");
    auto positive = [&](std::string_view k, int expected) {
        require(config.at(k).integer() == expected, "incompatible config field " + std::string(k));
    };
    positive("hidden_size", a.width);
    positive("intermediate_size", 6656);
    positive("block_ff_dim", 6656);
    positive("block_multiple_of", 256);
    positive("num_hidden_layers", int(a.attention.size()));
    positive("num_attention_heads", a.heads);
    positive("num_key_value_heads", a.kv);
    positive("conv_L_cache", a.taps);
    positive("conv_dim", a.width);
    positive("vocab_size", a.vocab);
    positive("bos_token_id", 1);
    positive("eos_token_id", 7);
    positive("pad_token_id", 0);
    positive("max_position_embeddings", 128000);
    auto &rope = config.at("rope_parameters");
    require(config.at("model_type").string() == "lfm2" &&
                config.at("architectures").at(0).string() == "Lfm2ForCausalLM" &&
                config.at("dtype").string() == "bfloat16" &&
                config.at("tie_embedding").as<bool>() && config.at("use_pos_enc").as<bool>() &&
                !config.at("conv_bias").as<bool>() && config.at("block_use_swiglu").as<bool>() &&
                config.at("block_auto_adjust_ff_dim").as<bool>() &&
                number(config.at("block_ffn_dim_multiplier")) == 1. &&
                float(number(config.at("norm_eps"))) == a.epsilon &&
                rope.at("rope_type").string() == "default" &&
                number(rope.at("rope_theta")) == a.theta,
            "expected the LiquidAI LFM2.5-350M architecture");
    auto &layers = config.at("layer_types").as<Array>();
    require(layers.size() == a.attention.size(), "layer type count");
    for (std::size_t i = 0; i < layers.size(); i++)
        require(layers[i].string() == (a.attention[i] ? "full_attention" : "conv"),
                "unexpected layer " + std::to_string(i));
    return a;
}

inline std::uint64_t length(std::ifstream &stream) {
    stream.seekg(0, std::ios::end);
    auto n = stream.tellg();
    require(n >= 0, "cannot determine file size");
    stream.seekg(0);
    return n;
}
inline void read_exact(std::ifstream &input, void *to, std::size_t n) {
    require(bool(input.read(static_cast<char *>(to), std::streamsize(n))),
            "unexpected end of binary input");
}
inline void write_exact(std::ofstream &output, const void *data, std::size_t n) {
    require(bool(output.write(static_cast<const char *>(data), std::streamsize(n))),
            "failed writing binary data");
}

class TensorFile {
    struct Slice {
        std::uint64_t offset, bytes;
    };
    std::ifstream stream;
    std::map<std::string, Slice> slices;
    std::uint64_t header = 0;
    int unit;

  public:
    Json metadata = Object{};
    TensorFile(const fs::path &file, const std::vector<ParamShape> &shapes, bool bf16)
        : stream(file, std::ios::binary), unit(bf16 ? 2 : 4) {
        require(stream.good(), "cannot open " + file.string());
        auto n = length(stream);
        require(n >= 10, "truncated safetensors file");
        std::uint64_t count;
        read_exact(stream, &count, 8);
        require(count >= 2 && count <= 16U << 20 && count <= n - 8 && count % 8 == 0,
                "malformed safetensors header size");
        std::string data(count, ' ');
        read_exact(stream, data.data(), count);
        require(data.front() == '{', "malformed safetensors JSON");
        auto doc = parse(data, file.string());
        auto &fields = doc.as<Object>();
        if (fields.contains("__metadata__")) {
            metadata = std::move(fields.at("__metadata__"));
            fields.erase("__metadata__");
            for (auto &[k, v] : metadata.as<Object>())
                require(v.is<std::string>(), "invalid metadata");
        }
        require(fields.size() == shapes.size(), "unexpected number of tensors");
        header = 8 + count;
        std::vector<std::pair<std::uint64_t, std::uint64_t>> ranges;
        for (auto &shape : shapes) {
            require(fields.contains(shape.name), "missing tensor " + shape.name);
            const auto &tensor = fields.at(shape.name);
            auto &dims = tensor.at("shape").as<Array>();
            auto &offsets = tensor.at("data_offsets").as<Array>();
            require(tensor.at("dtype").string() == (bf16 ? "BF16" : "F32") &&
                        dims.size() == shape.shape.size() && offsets.size() == 2,
                    "incorrect type or rank in " + shape.name);
            for (std::size_t i = 0; i < dims.size(); ++i)
                require(dims[i].integer() == shape.shape[i],
                        "incorrect dimension in " + shape.name);
            auto p = offsets[0].integer(), q = offsets[1].integer();
            require(p >= 0 && q > p && p % unit == 0 && std::uint64_t(q) <= n - header &&
                        std::uint64_t(q - p) == unit * shape.count(),
                    "invalid layout of " + shape.name);
            require(
                slices.emplace(shape.name, Slice{header + std::uint64_t(p), std::uint64_t(q - p)})
                    .second,
                "duplicate tensor " + shape.name);
            ranges.emplace_back(p, q);
        }
        std::uint64_t cursor = 0;
        std::sort(ranges.begin(), ranges.end());
        for (auto [p, q] : ranges) {
            require(p == cursor, "safetensors overlap or gap");
            cursor = q;
        }
        require(header + cursor == n, "trailing tensor bytes");
    }

    template <class T> std::vector<T> read(const ParamShape &shape) {
        auto slice = slices.at(shape.name);
        require(sizeof(T) == std::size_t(unit) && slice.bytes == shape.count() * sizeof(T),
                "invalid tensor request");
        std::vector<T> result(shape.count());
        stream.seekg(slice.offset);
        read_exact(stream, result.data(), slice.bytes);
        if constexpr (std::is_same_v<T, float>) {
            require(
                std::all_of(result.begin(), result.end(), [](float x) { return std::isfinite(x); }),
                "non-finite checkpoint field " + shape.name);
        } else {
            require(std::all_of(result.begin(), result.end(),
                                [](std::uint16_t x) { return (x & 0x7f80) != 0x7f80; }),
                    "non-finite base weight " + shape.name);
        }
        return result;
    }
};
} // namespace dapo
