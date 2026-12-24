# Native Tensor training and LFM2 interoperability

The native CPU Tensor library exposes `gated_transformer_block`,
`cached_decoder_step`, `GgufDecoderLayerMap`,
`sequence_token_log_probabilities`, `ParameterGroupAdamW` and
`dapo_policy_objective` through `<cx/tensor.hpp>` and `import cx.tensor`.
The CMake `CX::Tensor` target and native `cx-tensor` package contain their
implementation sources.

`sequence_token_log_probabilities` consumes F32 `[batch,time,vocab]` logits,
row-major target labels and a response mask. It returns owning selected log
probabilities and the gradient of their weighted sum with respect to logits.
Masked positions remain zero and do not read their labels or weights. Active
labels, masks and weights have explicit typed error paths. Non-finite logits
use the existing log-softmax distribution convention: positive infinities
share probability and all-negative-infinity rows are uniform.

`ParameterGroupAdamW` owns named parameters and moments with separate rates
and decay for each declared group. A step stages every parameter and its
moments before committing the group. `checkpoint()` produces independent
owners; `restore(configs, state)` adopts the named parameters and moments.
Group configuration must be retained alongside that state. Its constructor,
named lookup and step keep their documented C++ exception boundary; the
underlying Tensor operators use `Result<T>`.

`examples/tensor-next/policy_training.cpp` is a small trainable categorical
policy, using real rollout batching, native DAPO derivatives, token-logit
gradients, grouped AdamW and a native checkpoint round trip. It is available
as CMake target `cx-tensor-policy-training` and native package
`cx-tensor-policy-training`. It requires no CUDA or downloaded model.

The existing LFM2 CUDA trainer has an explicit interoperability build. CMake
option `CX_LFM2_NATIVE_TENSOR=ON` adds target `cx-lfm2-dapo`, linking the current
`engine.cu`, cuBLAS, cuDNN and `CX::LFM2TensorInterop`. The CPU adapter also has
native package `cx-lfm2-tensor-bridge`. That library owns retained rollout
batches and host Tensor losses; CUDA still supplies the real model forward,
backward and parameter update.
Its CPU data/bridge headers install under `include/cx/examples/lfm2`, alongside
the `cx-lfm2-tensor-interop` archive. These headers do not include the Network,
tokenizer, command parser or model-file implementation.

In that trainer:

- `--tensor-training` retains explicit problem/group boundaries, creates an
  owning causal Tensor batch, computes response-only native DAPO `dlogp`, and
  passes that gradient to the existing `Network::backward`. The normalization
  count covers the complete optimizer minibatch. Prompt positions participate
  in causal input lengths and contribute no policy loss.
- `--tensor-checkpoints` additionally writes `step-XXXXXXXX.cx.gguf` at the
  existing save cadence. It uses actual `Network::save` callbacks to capture
  parameters, first moments and second moments, copying each download before
  the callback's temporary storage expires. The native image stores the
  completed optimizer step. `tensor_checkpoint_bridge::load` restores owning
  named Tensor collections for native consumers.
- `--tensor-bytes N` supplies the explicit native payload allowance. The
  initial allowance is 512 MiB; larger full-parameter exports require a larger
  caller-selected allowance. Each file is published through a closed sibling
  temporary and a non-replacing hard link.

Safetensors remains the trainer's full CLI resume format, including its setup,
schedule and RNG contract. The additional native image is parameter/moment
state, not a replacement for that complete resume metadata. The established
CUDA package route can still build without `CX_LFM2_NATIVE_TENSOR`; its new
adapter translation units are then empty, and explicitly selecting native
flags reports that the build lacks the feature. No native dependency is
silently injected into the older CUDA source-set planner.

The decoder components are useful independent CPU building blocks. The gated
block is bias-free, pre-RMSNorm grouped-query attention followed by a gated
feed-forward residual. The GGUF map requires all nine names and compatible
fastest-first matrix dimensions explicitly, owns loaded weights, and reuses
that block. It has no architecture inference, rotary step or convolutional
hybrid support. The cached decoder accepts already projected four-dimensional
Q/K/V, performs optional per-head RoPE at the absolute cache position, merges
query heads before projection, and publishes cache changes only after success.
These components do not replace LFM2's full hybrid architecture.

Feature unit sources cover the native operators, checkpoint ownership and
download-buffer reuse, response-mask alignment, complete-update gradients,
clipping, cache publication, RoPE positions and GGUF ownership. They are
registered in `cmake/CXAdditionalUnitTests.cmake`; native package
`cx-tensor-training-tests` provides the training-consumer source entry. Only
source implementation and test sources were authored for this batch. No
configuration, build, test or program execution was performed.
