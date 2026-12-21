// SPDX-License-Identifier: Apache-2.0
#include "initialization.hpp"
#include "network.hpp"
#include "ops.cuh"
#include <cublas_v2.h>
#include <cudnn.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <random>
#include <stdexcept>
#include <utility>

namespace dapo {
namespace impl {
namespace k = kernels;
using k::block;
using k::blocks;

inline void expect(bool ok, const std::string &why) {
    if (!ok)
        throw std::runtime_error(why);
}
inline void check(cudaError_t status, const char *operation) {
    if (status != cudaSuccess)
        throw std::runtime_error(std::string(operation) + " (" + cudaGetErrorString(status) + ")");
}
inline void check(cublasStatus_t status, const char *operation) {
    if (status != CUBLAS_STATUS_SUCCESS)
        throw std::runtime_error(std::string(operation) + " cuBLAS " + std::to_string(int(status)));
}
inline void check(cudnnStatus_t status, const char *operation) {
    if (status != CUDNN_STATUS_SUCCESS)
        throw std::runtime_error(std::string(operation) + " cuDNN " + cudnnGetErrorString(status));
}
#define DAPO_CALL(expr) ::dapo::impl::check((expr), #expr)

struct Handles {
    cublasHandle_t blas = nullptr;
    cudnnHandle_t dnn = nullptr;
    cudnnTensorDescriptor_t desc = nullptr;
    ~Handles() {
        if (desc)
            cudnnDestroyTensorDescriptor(desc);
        if (dnn)
            cudnnDestroy(dnn);
        if (blas)
            cublasDestroy(blas);
    }
    void open() {
        DAPO_CALL(cublasCreate(&blas));
        DAPO_CALL(cublasSetAtomicsMode(blas, CUBLAS_ATOMICS_NOT_ALLOWED));
        DAPO_CALL(cublasSetMathMode(blas, CUBLAS_DEFAULT_MATH));
        DAPO_CALL(cudnnCreate(&dnn));
        DAPO_CALL(cudnnCreateTensorDescriptor(&desc));
        expect(cudnnGetVersion() == CUDNN_VERSION, "cuDNN headers and runtime differ");
    }
};

template <class T> struct Array {
    T *p = nullptr;
    std::vector<T> resident;
    int n = 0;
    Array() = default;
    explicit Array(int size) { alloc(size); }
    Array(const Array &) = delete;
    Array &operator=(const Array &) = delete;
    ~Array() {
        if (p)
            cudaFreeAsync(p, 0);
    }
    void alloc(int size) {
        expect(!p && size > 0, "invalid device allocation");
        n = size;
        DAPO_CALL(cudaMallocAsync(reinterpret_cast<void **>(&p), n * sizeof(T), 0));
    }
    void init(int size) {
        alloc(size);
        clear();
    }
    void moment(int size, bool host) {
        if (!host) {
            init(size);
            return;
        }
        n = size;
        resident.resize(n);
    }
    void clear() {
        if (!resident.empty())
            std::fill(resident.begin(), resident.end(), T{});
        else
            DAPO_CALL(cudaMemsetAsync(p, 0, n * sizeof(T), 0));
    }
    T *slice(int offset, int count, Array<T> &tile) const {
        expect(offset >= 0 && count > 0 && count <= n - offset, "invalid optimizer slice");
        if (p)
            return p + offset;
        expect(count <= tile.n && !resident.empty(), "missing optimizer staging buffer");
        DAPO_CALL(cudaMemcpy(tile.p, resident.data() + offset, count * sizeof(T),
                             cudaMemcpyHostToDevice));
        return tile.p;
    }
    void commit(int offset, int count, const Array<T> &tile) {
        if (!p)
            DAPO_CALL(cudaMemcpy(resident.data() + offset, tile.p, count * sizeof(T),
                                 cudaMemcpyDeviceToHost));
    }
    void upload(const T *v) {
        if (!resident.empty())
            std::copy_n(v, n, resident.data());
        else
            DAPO_CALL(cudaMemcpy(p, v, n * sizeof(T), cudaMemcpyHostToDevice));
    }
    std::vector<T> download() const {
        if (!resident.empty())
            return resident;
        std::vector<T> out(n);
        DAPO_CALL(cudaMemcpy(out.data(), p, n * sizeof(T), cudaMemcpyDeviceToHost));
        return out;
    }
};

struct Matrix {
    int rows, cols, size;
    bool trainable = false;
    Array<float> value, grad, m, v;
    Array<k::Bf> bf;
    std::vector<std::uint16_t> host_bf;
    Matrix(int r, int c, bool half = false, bool stream = false) : rows(r), cols(c), size(0) {
        expect(r > 0 && c > 0 && r <= std::numeric_limits<int>::max() / c,
               "matrix extent overflow");
        size = r * c;
        if (stream)
            return;
        if (half)
            bf.alloc(size);
        else
            value.alloc(size);
    }
    float *x() const { return value.p; }
    float *g() {
        expect(grad.resident.empty(), "streamed gradient requires a staging buffer");
        if (!grad.p)
            grad.init(size);
        return grad.p;
    }
    void train(bool host) {
        trainable = true;
        grad.moment(size, !value.resident.empty());
        m.moment(size, host);
        v.moment(size, host);
    }
};
using T = std::shared_ptr<Matrix>;
inline T tensor(int r, int c, bool half = false) { return std::make_shared<Matrix>(r, c, half); }

struct Param {
    ParamShape shape;
    T value;
};

inline void gemm(cublasHandle_t h, int m, int n, int inner, const void *a, const void *b,
                 bool trans_a, bool trans_b, float *out, bool bf16 = false, bool add = false) {
    // Inputs and output are row-major. BLAS computes the transposed product.
    float alpha = 1.f, beta = add ? 1.f : 0.f;
    auto input = bf16 ? CUDA_R_16BF : CUDA_R_32F;
    DAPO_CALL(cublasGemmEx(h, trans_b ? CUBLAS_OP_T : CUBLAS_OP_N,
                           trans_a ? CUBLAS_OP_T : CUBLAS_OP_N, n, m, inner, &alpha, b, input,
                           trans_b ? inner : n, a, input, trans_a ? m : inner, &beta, out,
                           CUDA_R_32F, n, CUBLAS_COMPUTE_32F, CUBLAS_GEMM_DEFAULT));
}

inline void project(cublasHandle_t h, const float *x, const T &w, float *y, int rows, bool trans,
                    bool add) {
    const bool bf = bool(w->bf.p) || !w->host_bf.empty();
    const int inner = trans ? w->cols : w->rows;
    const int cols = trans ? w->rows : w->cols;
    const void *source = x, *weight = w->x();
    Array<k::Bf> scratch, transfer;
    Array<float> full;
    if (!w->value.resident.empty()) {
        full.alloc(w->size);
        full.upload(w->value.resident.data());
        weight = full.p;
    }
    if (bf) {
        scratch.alloc(rows * inner);
        k::cast_bf<<<blocks(scratch.n), block>>>(scratch.p, x, scratch.n);
        source = scratch.p;
        weight = w->bf.p;
        if (!w->host_bf.empty()) {
            transfer.alloc(w->size);
            DAPO_CALL(cudaMemcpy(transfer.p, w->host_bf.data(), w->size * sizeof(k::Bf),
                                 cudaMemcpyHostToDevice));
            weight = transfer.p;
        }
    }
    gemm(h, rows, cols, inner, source, weight, false, trans, y, bf, add);
}
} // namespace impl
using namespace impl;

struct Network::State {
    Architecture a;
    Setup cfg;
    Handles handles;
    Device info;
    std::map<std::string, T> matrices;
    std::vector<Param> params;
    std::vector<std::function<void()>> tape;
    bool tracing = false;
    T log_probs;
    std::shared_ptr<Array<int>> actions;
    float recorded_temp = 1.f;

    // Prompt K/V values are immutable during a rollout group. Only the
    // convolution's last taps need a snapshot when starting another branch.
    struct LayerCache {
        T keys, values, tail, prompt_tail;
    };
    std::vector<LayerCache> cache;
    int prefix = 0, position = 0;

    static constexpr int moment_tile = 1 << 22;
    static void copy_device(float *to, const float *from, int count) {
        DAPO_CALL(cudaMemcpyAsync(to, from, sizeof(float) * count, cudaMemcpyDeviceToDevice, 0));
    }
    static std::vector<float> read_next(const T &y, int valid) {
        auto host = y->value.download();
        host.resize(valid);
        expect(std::all_of(host.begin(), host.end(), [](float x) { return std::isfinite(x); }),
               "invalid log probability");
        return host;
    }

    State(Architecture arch, const Setup &options, const Loader &read)
        : a(std::move(arch)), cfg(options) {
        expect(cfg.max_context >= 2 && cfg.max_context <= 2048 && cfg.rank >= 1 &&
                   cfg.rank <= 128 && std::isfinite(cfg.alpha) && cfg.alpha > 0,
               "invalid network setup");
        cudaDeviceProp p{};
        int id = 0;
        DAPO_CALL(cudaGetDevice(&id));
        DAPO_CALL(cudaGetDeviceProperties(&p, id));
        expect(p.major >= 8 && p.memoryPoolsSupported,
               "GPU requires sm_80 or later and CUDA memory pools");
        handles.open();
        info.name = p.name;
        info.major = p.major;
        info.minor = p.minor;
        info.cudnn = cudnnGetVersion();
        auto shapes = layout(a);
        if (cfg.training && cfg.mode == Tune::full && cfg.offload)
            cfg.host_optimizer = true;
        auto stream = [&](const ParamShape &s) {
            return cfg.offload && s.shape.size() == 2 && s.name != "model.embed_tokens.weight";
        };
        std::size_t needed = 0, scratch = 0;
        const int optimizer_bytes = cfg.training ? (cfg.host_optimizer ? 8 : 16) : 4;
        int max_trainable = 0;
        for (auto &s : shapes) {
            info.parameters += s.count();
            const auto bytes = s.count() * (cfg.mode == Tune::full            ? optimizer_bytes
                                            : cfg.fp32 || s.shape.size() != 2 ? 4
                                                                              : 2);
            if (cfg.mode == Tune::full)
                max_trainable = std::max(max_trainable, int(s.count()));
            if (stream(s))
                scratch = std::max(scratch, bytes);
            else
                needed += bytes;
            if (cfg.mode == Tune::lora && s.shape.size() == 2 &&
                s.name != "model.embed_tokens.weight") {
                needed += std::size_t(s.shape[0] + s.shape[1]) * cfg.rank * optimizer_bytes;
                max_trainable =
                    std::max(max_trainable, std::max(s.shape[0], s.shape[1]) * cfg.rank);
            }
        }
        if (cfg.training && cfg.host_optimizer)
            scratch =
                std::max(scratch, sizeof(float) * (cfg.offload && cfg.mode == Tune::full ? 4 : 2) *
                                      std::min(max_trainable, moment_tile));
        needed += scratch;
        std::size_t free = 0, total = 0;
        DAPO_CALL(cudaMemGetInfo(&free, &total));
        expect(free > needed + (192u << 20), "insufficient free GPU memory for parameters and "
                                             "optimizer, reduce rank or select LoRA");
        cudaMemPool_t pool{};
        DAPO_CALL(cudaDeviceGetDefaultMemPool(&pool, id));
        std::uint64_t threshold = needed + std::min<std::size_t>(384u << 20, (free - needed) / 3);
        DAPO_CALL(cudaMemPoolSetAttribute(pool, cudaMemPoolAttrReleaseThreshold, &threshold));

        std::mt19937_64 random(cfg.seed);
        for (auto &s : shapes) {
            auto packed = read(s);
            expect(packed.size() == s.count(), "invalid number of weights for " + s.name);
            int r = s.shape.front(), c = int(s.count() / r);
            bool compressed = !cfg.fp32 && cfg.mode != Tune::full && s.shape.size() == 2;
            auto w = std::make_shared<Matrix>(r, c, compressed, stream(s));
            if (compressed && stream(s))
                w->host_bf = std::move(packed);
            else if (compressed) {
                static_assert(sizeof(k::Bf) == sizeof(std::uint16_t));
                DAPO_CALL(
                    cudaMemcpy(w->bf.p, packed.data(), packed.size() * 2, cudaMemcpyHostToDevice));
            } else {
                std::vector<float> decoded(packed.size());
                std::transform(packed.begin(), packed.end(), decoded.begin(),
                               [](auto x) { return std::bit_cast<float>(std::uint32_t(x) << 16); });
                if (stream(s)) {
                    w->value.resident = std::move(decoded);
                    w->value.n = w->size;
                } else
                    w->value.upload(decoded.data());
            }
            matrices.emplace(s.name, w);
            if (cfg.mode == Tune::full)
                train(s, w);
            if (cfg.mode == Tune::lora && s.shape.size() == 2 &&
                s.name != "model.embed_tokens.weight") {
                auto left = tensor(cfg.rank, c), right = tensor(r, cfg.rank);
                float radius = 1.f / std::sqrt(float(c));
                std::vector<float> init(left->size);
                for (auto &v : init)
                    v = adapter_weight(random(), radius);
                left->value.upload(init.data());
                right->value.clear();
                auto prefix = s.name.substr(0, s.name.size() - 7);
                auto l = prefix + ".lora_A.weight", b = prefix + ".lora_B.weight";
                matrices.emplace(l, left);
                matrices.emplace(b, right);
                train({l, {cfg.rank, c}}, left);
                train({b, {r, cfg.rank}}, right);
            }
        }
        DAPO_CALL(cudaDeviceSynchronize());
    }
    void train(ParamShape shape, const T &w) {
        if (cfg.training)
            w->train(cfg.host_optimizer);
        params.push_back({std::move(shape), w});
        info.trainable += w->size;
    }
    template <class F> void remember(F task) {
        if (tracing)
            tape.emplace_back(std::move(task));
    }
    T add(const T &x, const T &y, float scale = 1.f) {
        expect(x->rows == y->rows && x->cols == y->cols, "shape error in residual addition");
        auto z = tensor(x->rows, x->cols);
        k::add<<<blocks(z->size), block>>>(z->x(), x->x(), y->x(), scale, z->size);
        remember([=] {
            k::accumulate<<<blocks(x->size), block>>>(x->g(), z->g(), 1.f, x->size);
            k::accumulate<<<blocks(y->size), block>>>(y->g(), z->g(), scale, y->size);
        });
        return z;
    }
    T linear(const T &x, const T &w, int start = 0) {
        expect(w->cols == x->cols && start >= 0 && start < x->rows, "invalid projection");
        int rows = x->rows - start, offset = start * x->cols;
        auto y = tensor(rows, w->rows);
        auto h = handles.blas;
        project(h, x->x() + offset, w, y->x(), rows, true, false);
        remember([=] {
            project(h, y->g(), w, x->g() + offset, rows, false, true);
            if (w->trainable) {
                Array<float> staging;
                if (!w->grad.p)
                    staging.alloc(w->size);
                auto target = w->grad.slice(0, w->size, staging);
                gemm(h, w->rows, w->cols, rows, y->g(), x->x() + offset, true, false, target, false,
                     true);
                w->grad.commit(0, w->size, staging);
            }
        });
        return y;
    }
    T dense(const T &x, const std::string &name) {
        auto y = linear(x, matrices.at(name + ".weight"));
        if (cfg.mode != Tune::lora)
            return y;
        auto a1 = linear(x, matrices.at(name + ".lora_A.weight"));
        return add(y, linear(a1, matrices.at(name + ".lora_B.weight")), cfg.alpha / cfg.rank);
    }
    T norm(const T &x, const std::string &name) {
        auto w = matrices.at(name + ".weight");
        int d = w->size, rows = x->size / d;
        auto y = tensor(x->rows, x->cols);
        float eps = a.epsilon;
        k::rms<<<rows, block>>>(y->x(), x->x(), w->x(), d, eps);
        remember([=] {
            Array<float> inv;
            if (w->trainable)
                inv.alloc(rows);
            k::d_rms<<<rows, block>>>(x->g(), inv.p, y->g(), x->x(), w->x(), d, eps);
            if (inv.p)
                k::d_rms_weight<<<blocks(d), block>>>(w->g(), inv.p, y->g(), x->x(), d, rows);
        });
        return y;
    }
    T silu(const T &gate, const T &up) {
        int n = gate->size;
        auto y = tensor(gate->rows, gate->cols);
        k::swiglu<<<blocks(n), block>>>(y->x(), gate->x(), up->x(), n);
        remember([=] {
            k::d_swiglu<<<blocks(n), block>>>(gate->g(), up->g(), y->g(), gate->x(), up->x(), n);
        });
        return y;
    }
    T short_conv(const T &x, const std::string &layer, LayerCache *slot) {
        auto p = dense(x, layer + ".in_proj");
        auto w = matrices.at(layer + ".conv.weight");
        int d = a.width, taps = a.taps, n = x->size;
        auto y = tensor(x->rows, d);
        int history = 0;
        if (slot) {
            int stride = 3 * d;
            if (slot->tail) {
                history = slot->tail->rows;
                auto combined = tensor(history + p->rows, stride);
                copy_device(combined->x(), slot->tail->x(), slot->tail->size);
                copy_device(combined->x() + slot->tail->size, p->x(), p->size);
                p = std::move(combined);
            }
            int count = std::min(taps - 1, p->rows);
            if (count > 0) {
                slot->tail = tensor(count, stride);
                copy_device(slot->tail->x(), p->x() + p->size - count * stride, count * stride);
            }
        }
        k::conv<<<blocks(n), block>>>(y->x(), p->x(), w->x(), d, taps, n, history);
        remember([=] {
            k::d_conv<<<blocks(n), block>>>(p->g(), y->g(), p->x(), w->x(), d, taps, n);
            if (w->trainable)
                k::d_conv_weight<<<blocks(d * taps), block>>>(w->g(), y->g(), p->x(), d, taps, n);
        });
        return dense(y, layer + ".out_proj");
    }

    T rotate(const T &x, int heads, int offset = 0) {
        int dim = a.head(), pairs = x->size / 2;
        float theta = a.theta;
        auto y = tensor(x->rows, x->cols);
        k::rope<<<blocks(pairs), block>>>(y->x(), x->x(), heads, dim, theta, pairs, false, offset);
        remember([=] {
            k::rope<<<blocks(pairs), block>>>(x->g(), y->g(), heads, dim, theta, pairs, true,
                                              offset);
        });
        return y;
    }
    T attention(const T &x, const std::string &layer, LayerCache *slot) {
        int h = a.heads, kv = a.kv, d = a.head(), t = x->rows;
        int offset = slot ? position : 0;
        auto q = rotate(norm(dense(x, layer + ".q_proj"), layer + ".q_layernorm"), h, offset);
        auto key = rotate(norm(dense(x, layer + ".k_proj"), layer + ".k_layernorm"), kv, offset);
        auto v = dense(x, layer + ".v_proj");
        if (slot) {
            if (!slot->keys) {
                slot->keys = tensor(cfg.max_context, kv * d);
                slot->values = tensor(cfg.max_context, kv * d);
            }
            copy_device(slot->keys->x() + offset * kv * d, key->x(), key->size);
            copy_device(slot->values->x() + offset * kv * d, v->x(), v->size);
            key = slot->keys;
            v = slot->values;
        }
        auto scores = tensor(t * h, t + offset);
        auto y = tensor(t, h * d);
        k::attention_scores<<<t * h, block>>>(scores->x(), q->x(), key->x(), t + offset, h, kv, d,
                                              offset);
        k::attention_values<<<blocks(y->size), block>>>(y->x(), scores->x(), v->x(), t + offset, h,
                                                        kv, d, offset);
        remember([=] {
            auto ds = scores->g();
            k::attention_derivative<<<t * h, block>>>(ds, scores->x(), y->g(), v->x(), t, h, kv, d);
            k::d_query<<<blocks(q->size), block>>>(q->g(), ds, key->x(), t, h, kv, d);
            k::d_kv<<<blocks(v->size), block>>>(key->g(), v->g(), ds, scores->x(), q->x(), y->g(),
                                                t, h, kv, d);
        });
        return dense(y, layer + ".out_proj");
    }

    T forward(std::span<const int> input, int start, float temp, bool grad, bool decoding = false) {
        expect(!decoding || (!grad && input.size() <= std::size_t(cfg.max_context - position) &&
                             cache.size() == a.attention.size()),
               "invalid decode state or context exhausted");
        expect(!log_probs && tape.empty(), "previous backward call missing");
        expect(!input.empty() && input.size() <= std::size_t(cfg.max_context) && start >= 0 &&
                   start < int(input.size()),
               "input exceeds context");
        expect(std::isfinite(temp) && temp > 0.f, "temperature must be positive");
        expect(std::all_of(input.begin(), input.end(),
                           [this](int t) { return t >= 0 && t < a.valid; }),
               "token outside vocabulary");
        expect(!grad || (cfg.training && !params.empty()), "model has no trainable parameters");
        tracing = grad;
        int rows = int(input.size()), d = a.width;
        auto indices = std::make_shared<Array<int>>(rows);
        indices->upload(input.data());
        auto w = matrices.at("model.embed_tokens.weight");
        auto x = tensor(rows, d);
        k::embed<<<blocks(x->size), block>>>(x->x(), indices->p, w->x(), w->bf.p, d, x->size);
        if (w->trainable)
            remember(
                [=] { k::d_embed<<<blocks(d), block>>>(w->g(), x->g(), indices->p, d, x->size); });
        for (std::size_t i = 0; i < a.attention.size(); ++i) {
            auto layer = "model.layers." + std::to_string(i) + ".";
            auto pre = norm(x, layer + "operator_norm");
            auto slot = decoding ? &cache[i] : nullptr;
            x = add(x, a.attention[i] ? attention(pre, layer + "self_attn", slot)
                                      : short_conv(pre, layer + "conv", slot));
            auto n = norm(x, layer + "ffn_norm");
            auto ffn = layer + "feed_forward.";
            auto gate = dense(n, ffn + "w1");
            auto up = dense(n, ffn + "w3");
            x = add(x, dense(silu(gate, up), ffn + "w2"));
        }
        auto logits = linear(norm(x, "model.embedding_norm"), w, start);
        auto logs = tensor(logits->rows, a.vocab);
        int n = logits->size;
        k::temperature<<<blocks(n), block>>>(logits->x(), a.vocab, a.valid, temp, n);
        DAPO_CALL(cudaGetLastError());
        float one = 1.f, zero = 0.f;
        DAPO_CALL(cudnnSetTensor4dDescriptor(handles.desc, CUDNN_TENSOR_NCHW, CUDNN_DATA_FLOAT,
                                             logits->rows, a.vocab, 1, 1));
        DAPO_CALL(cudnnSoftmaxForward(handles.dnn, CUDNN_SOFTMAX_LOG, CUDNN_SOFTMAX_MODE_INSTANCE,
                                      &one, handles.desc, logits->x(), &zero, handles.desc,
                                      logs->x()));
        remember([this, logits, logs, one, zero] {
            DAPO_CALL(cudnnSoftmaxBackward(
                handles.dnn, CUDNN_SOFTMAX_LOG, CUDNN_SOFTMAX_MODE_INSTANCE, &one, handles.desc,
                logs->x(), handles.desc, logs->g(), &zero, handles.desc, logits->g()));
        });
        return logs;
    }

    template <class F> void visit(bool optimizer, F fn) const {
        for (auto &p : params) {
            auto s = p.shape;
            fn(s, p.value->value);
            if (optimizer) {
                s.name = "optimizer.m." + p.shape.name;
                fn(s, p.value->m);
                s.name = "optimizer.v." + p.shape.name;
                fn(s, p.value->v);
            }
        }
    }
};

Network::Network(Architecture a, const Setup &setup, const Loader &read)
    : state(std::make_unique<State>(std::move(a), setup, read)) {}
Network::~Network() = default;

Device Network::inspect() const {
    auto d = state->info;
    std::size_t free{}, total{};
    DAPO_CALL(cudaMemGetInfo(&free, &total));
    int id = 0;
    cudaMemPool_t pool{};
    DAPO_CALL(cudaGetDevice(&id));
    DAPO_CALL(cudaDeviceGetMemPool(&pool, id));
    // These counters retain the maxima across prior cudaFreeAsync calls.
    DAPO_CALL(cudaMemPoolGetAttribute(pool, cudaMemPoolAttrUsedMemHigh, &d.peak_pool_used));
    DAPO_CALL(cudaMemPoolGetAttribute(pool, cudaMemPoolAttrReservedMemHigh, &d.peak_pool_reserved));
    d.free_bytes = free;
    d.total_bytes = total;
    return d;
}

std::vector<float> Network::next(std::span<const int> ids, float temperature) {
    auto y = state->forward(ids, int(ids.size()) - 1, temperature, false);
    return State::read_next(y, state->a.valid);
}

std::vector<float> Network::begin(std::span<const int> prompt, float temperature) {
    finish();
    auto &s = *state;
    s.cache.resize(s.a.attention.size());
    auto y = s.forward(prompt, int(prompt.size()) - 1, temperature, false, true);
    auto out = State::read_next(y, s.a.valid);
    s.position = s.prefix = int(prompt.size());
    for (auto &slot : s.cache)
        slot.prompt_tail = slot.tail;
    return out;
}

std::vector<float> Network::append(int token, float temperature) {
    auto &s = *state;
    expect(s.prefix > 0, "start the prompt before appending a token");
    auto y = s.forward(std::span<const int>(&token, 1), 0, temperature, false, true);
    auto out = State::read_next(y, s.a.valid);
    ++s.position;
    return out;
}

void Network::rewind() {
    auto &s = *state;
    expect(s.prefix > 0, "no prompt to rewind");
    for (auto &slot : s.cache)
        slot.tail = slot.prompt_tail;
    s.position = s.prefix;
}

void Network::finish() {
    state->cache.clear();
    state->position = state->prefix = 0;
}

std::vector<float> Network::score(std::span<const int> ids, int prefix, float temperature,
                                  bool gradients) {
    auto &s = *state;
    expect(prefix > 0 && prefix < int(ids.size()), "empty prompt or completion");
    auto targets = ids.subspan(prefix);
    int n = int(targets.size());
    expect(std::all_of(targets.begin(), targets.end(),
                       [&s](int t) { return t >= 0 && t < s.a.valid; }),
           "invalid response token");
    auto logs = s.forward(ids.first(ids.size() - 1), prefix - 1, temperature, gradients);
    auto actions = std::make_shared<Array<int>>(n);
    actions->upload(targets.data());
    Array<float> selected(n);
    k::select_log<<<blocks(n), block>>>(selected.p, logs->x(), actions->p, s.a.vocab, n);
    DAPO_CALL(cudaGetLastError());
    auto result = selected.download();
    expect(std::all_of(result.begin(), result.end(), [](float x) { return std::isfinite(x); }),
           "non-finite log probability");
    if (gradients) {
        s.actions = actions;
        s.log_probs = logs;
        s.recorded_temp = temperature;
    }
    return result;
}

void Network::backward(std::span<const float> signal) {
    auto &s = *state;
    expect(s.log_probs && signal.size() == std::size_t(s.log_probs->rows),
           "unexpected backward shape");
    expect(std::all_of(signal.begin(), signal.end(), [](float x) { return std::isfinite(x); }),
           "non-finite token gradient");
    Array<float> seed(int(signal.size()));
    seed.upload(signal.data());
    k::seed_log<<<blocks(seed.n), block>>>(s.log_probs->g(), seed.p, s.actions->p, s.a.vocab,
                                           seed.n, s.recorded_temp);
    while (!s.tape.empty()) {
        s.tape.back()();
        s.tape.pop_back();
    }
    DAPO_CALL(cudaGetLastError());
    s.log_probs.reset();
    s.actions.reset();
    s.tracing = false;
}

void Network::zero_grad() {
    expect(state->cfg.training && !state->log_probs,
           "cannot reset gradients without a trainable idle model");
    for (auto &p : state->params)
        p.value->grad.clear();
}

Stats Network::step(float lr, float max_norm, float decay, std::uint64_t index) {
    expect(index > 0 && lr > 0 && lr <= 1 && max_norm > 0 && decay >= 0 && decay <= 1 &&
               state->cfg.training && !state->log_probs && !state->params.empty(),
           "invalid AdamW step");
    finish();
    Array<double> total(1);
    total.clear();
    Array<float> m_tile, v_tile, param_tile, grad_tile;
    int size = 0;
    for (auto &p : state->params)
        size = std::max(size, p.value->size);
    Array<float> partial(blocks(size));
    if (state->cfg.host_optimizer) {
        m_tile.alloc(std::min(size, State::moment_tile));
        v_tile.alloc(m_tile.n);
        if (state->cfg.offload && state->cfg.mode == Tune::full) {
            param_tile.alloc(m_tile.n);
            grad_tile.alloc(m_tile.n);
        }
    }
    for (auto &p : state->params) {
        auto w = p.value;
        int tile = w->grad.p ? w->size : grad_tile.n;
        expect(tile > 0, "missing gradient tile");
        for (int i = 0; i < w->size; i += tile) {
            int n = std::min(tile, w->size - i);
            auto g = w->grad.slice(i, n, grad_tile);
            k::norm_squared<<<blocks(n), block>>>(g, partial.p, n);
            k::finish_sum<<<1, block>>>(partial.p, blocks(n), total.p);
        }
    }
    DAPO_CALL(cudaGetLastError());
    Stats stats;
    stats.grad_norm = std::sqrt(total.download().front());
    expect(std::isfinite(stats.grad_norm), "non-finite gradients, optimizer skipped");
    stats.clip_scale = stats.grad_norm <= max_norm ? 1. : double(max_norm) / stats.grad_norm;
    float c1 = float(1. / (1. - std::pow(.9, double(index))));
    float c2 = float(1. / (1. - std::pow(.999, double(index))));
    total.clear();
    // Keep the kernel and arithmetic identical in both residency modes.
    // Transfer only the current slice, never two full copies of Adam state.
    for (auto &p : state->params) {
        auto w = p.value;
        int tile = state->cfg.host_optimizer ? m_tile.n : w->size;
        for (int i = 0; i < w->size; i += tile) {
            int n = std::min(tile, w->size - i);
            auto m = w->m.slice(i, n, m_tile);
            auto v = w->v.slice(i, n, v_tile);
            auto value = w->value.slice(i, n, param_tile);
            auto grad = w->grad.slice(i, n, grad_tile);
            k::adam<<<blocks(n), block>>>(value, grad, m, v, n, float(stats.clip_scale), lr, decay,
                                          c1, c2, partial.p);
            k::finish_sum<<<1, block>>>(partial.p, blocks(n), total.p);
            w->value.commit(i, n, param_tile);
            w->m.commit(i, n, m_tile);
            w->v.commit(i, n, v_tile);
        }
    }
    DAPO_CALL(cudaGetLastError());
    stats.delta_norm = std::sqrt(total.download().front());
    expect(std::isfinite(stats.delta_norm), "non-finite parameter update");
    return stats;
}

std::vector<ParamShape> Network::fields(bool optimizer) const {
    std::vector<ParamShape> result;
    state->visit(optimizer, [&](const ParamShape &s, const auto &) { result.push_back(s); });
    return result;
}
void Network::save(const Sink &write, bool optimizer) const {
    expect(!state->log_probs && (!optimizer || state->cfg.training),
           "invalid checkpoint save state");
    state->visit(optimizer, [&](const ParamShape &s, const auto &values) {
        auto host = values.download();
        expect(std::all_of(host.begin(), host.end(), [](float x) { return std::isfinite(x); }),
               "non-finite checkpoint data");
        write(s, host);
    });
}
void Network::restore(const Source &read, bool optimizer) {
    expect(!state->log_probs && (!optimizer || state->cfg.training),
           "invalid checkpoint restore state");
    finish();
    state->visit(optimizer, [&](const ParamShape &s, auto &values) {
        auto host = read(s);
        expect(host.size() == s.count(), "checkpoint shape mismatch");
        if (s.name.starts_with("optimizer.v."))
            expect(std::all_of(host.begin(), host.end(), [](float x) { return x >= 0; }),
                   "negative Adam variance");
        values.upload(host.data());
    });
}

std::vector<LayerError> Network::check_gradients() {
    expect(state->cfg.fp32 && state->a.width == 16 && state->a.vocab == 32 &&
               !state->params.empty(),
           "numerical checks require the miniature FP32 network");
    std::vector<int> ids = {1, 4, 5, 6, 3, 4, 8};
    std::vector<float> seed = {.35f, -.76f, .5f, .41f};
    auto loss = [&] {
        auto p = score(ids, 3, .9f, false);
        return std::inner_product(p.begin(), p.end(), seed.begin(), 0.);
    };
    zero_grad();
    score(ids, 3, .9f, true);
    backward(seed);
    std::vector<LayerError> result;
    for (auto &p : state->params) {
        auto g = p.value->grad.download();
        auto i = std::max_element(g.begin(), g.end(),
                                  [](float a, float b) { return std::fabs(a) < std::fabs(b); }) -
                 g.begin();
        auto &data = p.value->value;
        float current{};
        if (data.p)
            DAPO_CALL(cudaMemcpy(&current, data.p + i, sizeof(float), cudaMemcpyDeviceToHost));
        else
            current = data.resident.at(i);
        const float eps = .003f;
        auto put = [&](float v) {
            if (data.p)
                DAPO_CALL(cudaMemcpy(data.p + i, &v, sizeof(float), cudaMemcpyHostToDevice));
            else
                data.resident.at(i) = v;
        };
        put(current + eps);
        double plus = loss();
        put(current - eps);
        double minus = loss();
        put(current);
        double approx = (plus - minus) / (2 * eps);
        double rel = std::abs(g[i] - approx) / std::max(.01, std::abs(g[i]) + std::abs(approx));
        result.push_back({p.shape.name, g[i], approx, rel});
    }
    return result;
}
} // namespace dapo
