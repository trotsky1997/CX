// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace dapo {
struct Architecture {
    int width = 1024, inner = 4608, vocab = 65536, valid = 64402, heads = 16, kv = 8, taps = 3;
    float theta = 1000000.f, epsilon = 1.e-5f;
    std::vector<bool> attention = {false, false, true, false, false, true,  false, false,
                                   true,  false, true, false, true,  false, true,  false};
    int head() const { return width / heads; }
    int projected() const { return kv * head(); }
    static Architecture tiny() {
        Architecture a;
        a.width = 16;
        a.inner = 32;
        a.vocab = 32;
        a.valid = 31;
        a.heads = 4;
        a.kv = 2;
        a.attention = {false, true};
        return a;
    }
};

struct ParamShape {
    std::string name;
    std::vector<int> shape;
    std::size_t count() const {
        std::size_t n = 1;
        for (int d : shape)
            n *= std::size_t(d);
        return n;
    }
};

inline std::vector<ParamShape> layout(const Architecture &a) {
    int d = a.width, m = a.inner;
    std::vector<ParamShape> result = {{"model.embed_tokens.weight", {a.vocab, d}},
                                      {"model.embedding_norm.weight", {d}}};
    for (std::size_t i = 0; i < a.attention.size(); ++i) {
        auto layer = [&](std::string name, std::vector<int> dims) {
            result.push_back(
                {"model.layers." + std::to_string(i) + "." + name + ".weight", std::move(dims)});
        };
        layer("operator_norm", {d});
        layer("ffn_norm", {d});
        if (a.attention[i]) {
            layer("self_attn.q_proj", {d, d});
            layer("self_attn.k_proj", {a.projected(), d});
            layer("self_attn.v_proj", {a.projected(), d});
            layer("self_attn.q_layernorm", {a.head()});
            layer("self_attn.k_layernorm", {a.head()});
            layer("self_attn.out_proj", {d, d});
        } else {
            layer("conv.in_proj", {3 * d, d});
            layer("conv.conv", {d, 1, a.taps});
            layer("conv.out_proj", {d, d});
        }
        layer("feed_forward.w1", {m, d});
        layer("feed_forward.w3", {m, d});
        layer("feed_forward.w2", {d, m});
    }
    return result;
}

enum class Tune { none, lora, full };
struct Setup {
    Tune mode = Tune::lora;
    int rank = 4;
    float alpha = 8;
    bool fp32 = false, offload = false, host_optimizer = false, training = true;
    int max_context = 512;
    std::uint64_t seed = 42;
};
struct Stats {
    double grad_norm = 0, clip_scale = 1, delta_norm = 0;
};
struct Device {
    std::string name;
    std::uint64_t free_bytes{}, total_bytes{}, parameters{}, trainable{}, cudnn{};
    int major{}, minor{};
    std::uint64_t peak_pool_used{}, peak_pool_reserved{};
};
struct LayerError {
    std::string name;
    double actual{}, numerical{}, relative{};
};

using Loader = std::function<std::vector<std::uint16_t>(const ParamShape &)>;
using Sink = std::function<void(const ParamShape &, std::span<const float>)>;
using Source = std::function<std::vector<float>(const ParamShape &)>;

class Network {
    struct State;
    std::unique_ptr<State> state;

  public:
    Network(Architecture arch, const Setup &setup, const Loader &read);
    ~Network();
    Network(const Network &) = delete;
    Network &operator=(const Network &) = delete;
    Device inspect() const;
    void zero_grad();
    // Save the last forward pass only when a backward pass will follow.
    std::vector<float> next(std::span<const int> ids, float temperature);
    // Start a prompt once, then branch repeatedly from the saved prefix.
    // Parameter updates and restores invalidate the decoding state.
    std::vector<float> begin(std::span<const int> prompt, float temperature);
    std::vector<float> append(int token, float temperature);
    void rewind();
    void finish();
    std::vector<float> score(std::span<const int> ids, int prefix, float temperature,
                             bool gradients);
    void backward(std::span<const float> dlogp);
    Stats step(float lr, float max_norm, float weight_decay, std::uint64_t index);
    void save(const Sink &write, bool optimizer) const;
    void restore(const Source &read, bool optimizer);
    std::vector<ParamShape> fields(bool optimizer) const;
    std::vector<LayerError> check_gradients();
};
} // namespace dapo
