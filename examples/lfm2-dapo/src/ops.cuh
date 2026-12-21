// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cuda_bf16.h>
#include <cuda_runtime.h>
#include <math_constants.h>

namespace dapo::kernels {
using Bf = __nv_bfloat16;
inline constexpr int block = 128;
inline int blocks(int count) { return (count + block - 1) / block; }
__device__ int index() { return int(blockIdx.x) * blockDim.x + threadIdx.x; }

// All lanes participate in the reduction, even on partially populated rows.
template <bool maximum = false> __device__ float reduce(float x) {
    __shared__ float partial[block];
    int lane = threadIdx.x;
    partial[lane] = x;
    __syncthreads();
    for (int d = block / 2; d > 0; d >>= 1) {
        if (lane < d)
            partial[lane] = maximum ? fmaxf(partial[lane], partial[lane + d])
                                    : partial[lane] + partial[lane + d];
        __syncthreads();
    }
    float result = partial[0];
    __syncthreads();
    return result;
}

__global__ void cast_bf(Bf *out, const float *in, int n) {
    auto i = index();
    if (i < n)
        out[i] = __float2bfloat16(in[i]);
}

__global__ void add(float *out, const float *a, const float *b, float scale, int n) {
    int i = index();
    if (i < n)
        out[i] = a[i] + scale * b[i];
}

__global__ void accumulate(float *a, const float *b, float scale, int n) {
    int i = index();
    if (i < n)
        a[i] += scale * b[i];
}

__global__ void embed(float *out, const int *tokens, const float *w, const Bf *bf, int width,
                      int n) {
    int i = index();
    if (i < n) {
        int at = tokens[i / width] * width + i % width;
        out[i] = w ? w[at] : __bfloat162float(bf[at]);
    }
}

__global__ void d_embed(float *dw, const float *dy, const int *tokens, int width, int n) {
    // Assign each column to a single lane, even when several tokens share an id.
    int j = index();
    if (j < width)
        for (int i = j; i < n; i += width)
            dw[tokens[i / width] * width + j] += dy[i];
}

__global__ void rms(float *out, const float *x, const float *weight, int width, float eps) {
    int i = blockIdx.x * width;
    float sq = 0.f;
    for (int j = threadIdx.x; j < width; j += block)
        sq += x[i + j] * x[i + j];
    float inv = rsqrtf(reduce(sq) / width + eps);
    for (int j = threadIdx.x; j < width; j += block)
        out[i + j] = x[i + j] * inv * weight[j];
}

__global__ void d_rms(float *dx, float *row_inverse, const float *dy, const float *x,
                      const float *w, int width, float eps) {
    int i = blockIdx.x * width;
    float sq = 0.f, dot = 0.f;
    for (int j = threadIdx.x; j < width; j += block) {
        sq += x[i + j] * x[i + j];
        dot += x[i + j] * w[j] * dy[i + j];
    }
    float inv = rsqrtf(reduce(sq) / width + eps);
    float proj = reduce(dot) * inv * inv / width;
    if (row_inverse && !threadIdx.x)
        row_inverse[blockIdx.x] = inv;
    for (int j = threadIdx.x; j < width; j += block)
        dx[i + j] += inv * (dy[i + j] * w[j] - x[i + j] * proj);
}

// Visit rows in input order. One writer owns each shared normalization weight.
__global__ void d_rms_weight(float *dw, const float *row_inverse, const float *dy, const float *x,
                             int width, int rows) {
    int j = index();
    if (j >= width)
        return;
    float sum = dw[j];
    for (int r = 0; r < rows; ++r) {
        int i = r * width + j;
        sum += row_inverse[r] * x[i] * dy[i];
    }
    dw[j] = sum;
}

__global__ void swiglu(float *out, const float *gate, const float *up, int n) {
    int i = index();
    if (i < n)
        out[i] = gate[i] * up[i] / (1.f + expf(-gate[i]));
}
__global__ void d_swiglu(float *dg, float *du, const float *dy, const float *gate, const float *up,
                         int n) {
    int i = index();
    if (i < n) {
        auto z = gate[i];
        auto s = 1.f / (1.f + expf(-z));
        dg[i] += dy[i] * up[i] * s * (1.f + z * (1.f - s));
        du[i] += dy[i] * z * s;
    }
}

// The convolution is a depthwise cross-correlation with left padding.
// The three input slices contain B, C, and x, in this order.
__global__ void conv(float *out, const float *p, const float *w, int width, int taps, int n,
                     int history = 0) {
    int i = index();
    if (i >= n)
        return;
    int t = i / width + history, c = i % width, r = 3 * t * width + c;
    float sum = 0.f;
    for (int j = 0; j < taps && j <= t; j++) {
        int b = r - j * 3 * width;
        sum += w[(c + 1) * taps - 1 - j] * p[b] * p[b + 2 * width];
    }
    out[i] = p[r + width] * sum;
}
__global__ void d_conv(float *dp, const float *dy, const float *p, const float *w, int width,
                       int taps, int n) {
    int i = index();
    if (i >= n)
        return;
    int t = i / width, c = i % width, r = 3 * t * width + c;
    float sum = 0.f, dx = 0.f;
    for (int j = 0; j < taps; j++) {
        int k = (c + 1) * taps - 1 - j;
        if (j <= t) {
            int b = r - j * 3 * width;
            float v = p[b] * p[b + 2 * width];
            sum += w[k] * v;
        }
        if (i + j * width < n)
            dx += dy[i + j * width] * p[r + j * 3 * width + width] * w[k];
    }
    dp[r] += dx * p[r + 2 * width];
    dp[r + width] += dy[i] * sum;
    dp[r + 2 * width] += dx * p[r];
}

__global__ void d_conv_weight(float *dw, const float *dy, const float *p, int width, int taps,
                              int n) {
    int j = index() / width;
    if (j >= taps)
        return;
    int c = index() % width;
    int k = (c + 1) * taps - 1 - j;
    float sum = dw[k];
    for (int i = j * width + c; i < n; i += width) {
        int r = 3 * (i / width) * width + c;
        int b = r - j * 3 * width;
        sum += dy[i] * p[r + width] * (p[b] * p[b + 2 * width]);
    }
    dw[k] = sum;
}

__global__ void rope(float *y, const float *x, int heads, int dim, float theta, int pairs,
                     bool grad, int offset) {
    int i = index();
    if (i >= pairs)
        return;
    int half_dim = dim / 2;
    int k = i % half_dim;
    int t = i / half_dim / heads + offset;
    float angle = float(t) * powf(theta, -float(k) / half_dim);
    float s, c;
    sincosf(grad ? -angle : angle, &s, &c);
    int left = (i / half_dim) * dim + k, right = left + half_dim;
    float u = x[left], v = x[right];
    y[left] = (grad ? y[left] : 0.f) + u * c - v * s;
    y[right] = (grad ? y[right] : 0.f) + u * s + v * c;
}

// A block is one query and one query head. Grouped query heads share K/V.
__global__ void attention_scores(float *scores, const float *q, const float *k, int rows, int heads,
                                 int kv, int width, int offset = 0) {
    int e = blockIdx.x, t = e / heads + offset, h = e % heads, kh = h / (heads / kv);
    int base = e * rows;
    float scale = rsqrtf(float(width)), maximum = -CUDART_INF_F;
    for (int j = threadIdx.x; j <= t; j += block) {
        float sum = 0;
        for (int d = 0; d < width; d++)
            sum += q[e * width + d] * k[(j * kv + kh) * width + d];
        scores[base + j] = sum * scale;
        maximum = fmaxf(maximum, sum * scale);
    }
    maximum = reduce<true>(maximum);
    float denom = 0;
    for (int j = threadIdx.x; j <= t; j += block) {
        float p = expf(scores[base + j] - maximum);
        scores[base + j] = p;
        denom += p;
    }
    denom = reduce(denom);
    for (int j = threadIdx.x; j <= t; j += block)
        scores[base + j] /= denom;
}

__global__ void attention_values(float *output, const float *p, const float *v, int rows, int heads,
                                 int kv, int width, int offset = 0) {
    int i = index();
    if (i >= (rows - offset) * heads * width)
        return;
    int e = i / width, t = e / heads + offset, h = (e % heads) / (heads / kv);
    float sum = 0;
    for (int j = 0; j <= t; j++)
        sum += p[e * rows + j] * v[(j * kv + h) * width + i % width];
    output[i] = sum;
}

__global__ void attention_derivative(float *ds, const float *p, const float *dy, const float *v,
                                     int rows, int heads, int kv, int width) {
    int e = blockIdx.x, t = e / heads, h = (e % heads) / (heads / kv), base = e * rows;
    float mean = 0;
    for (int j = threadIdx.x; j <= t; j += block) {
        float dp = 0;
        for (int d = 0; d < width; ++d)
            dp += dy[e * width + d] * v[(j * kv + h) * width + d];
        ds[base + j] = dp;
        mean += dp * p[base + j];
    }
    mean = reduce(mean);
    float scale = rsqrtf(float(width));
    for (int j = threadIdx.x; j <= t; j += block)
        ds[base + j] = scale * p[base + j] * (ds[base + j] - mean);
}

__global__ void d_query(float *dq, const float *ds, const float *k, int rows, int heads, int kv,
                        int width) {
    int i = index();
    if (i >= rows * heads * width)
        return;
    int e = i / width, t = e / heads, h = (e % heads) / (heads / kv);
    float sum = 0;
    for (int j = 0; j <= t; j++)
        sum += ds[e * rows + j] * k[(j * kv + h) * width + i % width];
    dq[i] += sum;
}

__global__ void d_kv(float *dk, float *dv, const float *ds, const float *p, const float *q,
                     const float *dy, int rows, int heads, int kv, int width) {
    int i = index();
    if (i >= rows * kv * width)
        return;
    int e = i / width, j = e / kv, h = e % kv, group = heads / kv;
    float key = 0, value = 0;
    for (int t = j; t < rows; ++t)
        for (int a = 0; a < group; ++a) {
            int row = t * heads + h * group + a;
            key += ds[row * rows + j] * q[row * width + i % width];
            value += p[row * rows + j] * dy[row * width + i % width];
        }
    dk[i] += key;
    dv[i] += value;
}

__global__ void temperature(float *logits, int vocab, int valid, float temp, int n) {
    int i = index();
    if (i < n)
        logits[i] = i % vocab < valid ? logits[i] / temp : -CUDART_INF_F;
}

__global__ void select_log(float *selected, const float *lp, const int *ids, int vocab, int n) {
    int i = index();
    if (i < n)
        selected[i] = lp[i * vocab + ids[i]];
}
__global__ void seed_log(float *g, const float *signal, const int *ids, int vocab, int n,
                         float temp) {
    int i = index();
    if (i < n)
        g[i * vocab + ids[i]] = signal[i] / temp;
}

__global__ void norm_squared(const float *x, float *partial, int count) {
    int i = index();
    float val = i < count ? x[i] : 0.f;
    float sum = reduce(val * val);
    if (threadIdx.x == 0)
        partial[blockIdx.x] = sum;
}

__global__ void adam(float *param, const float *grad, float *m, float *v, int count, float scale,
                     float lr, float wd, float corr1, float corr2, float *partial) {
    int i = index();
    float delta = 0;
    if (i < count) {
        float g = grad[i] * scale;
        m[i] = .9f * m[i] + .1f * g;
        v[i] = .999f * v[i] + .001f * g * g;
        // Require the same binary32 rounding on both CUDA toolchains.
        // A one-ulp change here can perturb later on-policy samples.
        float sigma = __fsqrt_rn(__fmul_rn(v[i], corr2));
        float next = __fdiv_rn(__fmul_rn(m[i], corr1), __fadd_rn(sigma, 1.e-8f));
        // Round the update once. The norm must see the same delta as the
        // parameter addition, even when the compiler can contract an FMA.
        delta = __fmul_rn(-lr, __fmaf_rn(wd, param[i], next));
        param[i] = __fadd_rn(param[i], delta);
    }
    float sum = reduce(delta * delta);
    if (threadIdx.x == 0)
        partial[blockIdx.x] = sum;
}

// A second pass makes clipping independent of the order in which blocks finish.
// One block accumulates the partials of each tile on the same stream as AdamW.
__global__ void finish_sum(const float *partial, int count, double *total) {
    __shared__ double values[block];
    int lane = threadIdx.x;
    double sum = 0.;
    for (int i = lane; i < count; i += block)
        sum += partial[i];
    values[lane] = sum;
    __syncthreads();
    for (int d = block / 2; d > 0; d >>= 1) {
        if (lane < d)
            values[lane] += values[lane + d];
        __syncthreads();
    }
    if (lane == 0)
        *total += values[0];
}

} // namespace dapo::kernels
