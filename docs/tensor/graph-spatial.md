# CPU convolution, shape transforms and mean in a graph

The normal `Graph::operation` and `Graph::execute` paths support F32 `conv2d`,
`transpose`, `reshape` and `mean`. `differentiate` propagates a scalar F32 loss
through those same nodes, including convolution input, weights and optional bias.
Outputs and gradients own independent CPU tensor storage. Existing operations
retain their previous behavior; in particular `sum` remains an all-dimension
scalar graph reduction.

| Graph operation | Inputs | `GraphParameters` | Output |
| --- | --- | --- | --- |
| `conv2d` | NCHW input, OIHW weights, optional `[O]` bias | `convolution` is the existing `Conv2DOptions` | Real `conv2d_shape` with stride, asymmetric padding, dilation and groups |
| `transpose` | One tensor | Explicit `permutation` | Permuted shape and logical values, packed into owning storage |
| `reshape` | One tensor | Exact `reshape_shape` | Same logical row-major sequence, with unchanged element count |
| `mean` | One tensor | Optional `axis`, `keep_dims` | An axis reduction or whole-tensor mean |

Transpose permutations must be rank-matching bijections; they are not inferred.
Reshape accepts exact nonnegative extents, including `{}` for a scalar when the
input has one element. It has no negative or inferred-extent sentinel. Graph
inputs may be valid strided views: the normal execution path first owns their
logical values. Transformation nodes also return owning packed results, so a
later reshape after a transpose uses that transposed logical sequence.

Mean follows the existing CPU reducer: no axis means all dimensions; keeping
dimensions retains ones in the reduced positions. A mean of a nonempty output
group with zero samples is an error. Empty outputs remain valid. Convolution
likewise preserves the existing floor-extent rule and returns zero spatial
extents when its effective kernel exceeds the padded input.

`conv2d_backward(input, weights, output_gradient, options, compute_bias, stop)`
is also public in `<cx/tensor/convolution_backward.hpp>`. It accepts valid strided
F32 operands and requires the exact forward output-gradient shape. Its
`Conv2DGradients` owns `input`, `weights` and optional `[O]` `bias` tensors. It
uses the forward operator's cross-correlation coordinates; padding contributes
no input sample, grouped channels stay within their group, and overlapping
contributions accumulate. Bias values themselves are unnecessary for the
derivative. A requested stop token returns `ErrorCode::cancelled`.

The normal JSON command uses the same implementation:

```sh
cx tensor graph --backend cpu --from examples/tensor/spatial-graph.json
```

This example contains a small NCHW convolution, a transpose, reshape, row means
and scalar mean. Its explicit gradient request is:

```json
"gradients": {"loss": "loss", "wrt": ["x", "w", "b"]}
```

`loss` must name a scalar F32 node. Every `wrt` ID must exist; requested order and
duplicates are preserved. The ordinary `cx-tensor-result/1` `outputs` array is
unchanged. When gradients are requested the response also contains:

```json
"gradients": {
  "loss": "loss",
  "values": [
    {"id": "x", "dtype": "f32", "shape": [1,1,3,3], "values": [0.25,0.75,0.5,0.25,0.5,0.25,0,-0.25,-0.25]},
    {"id": "w", "dtype": "f32", "shape": [1,1,2,2], "values": [3,4,6,7]},
    {"id": "b", "dtype": "f32", "shape": [1], "values": [1]}
  ]
}
```

These values describe the example's arithmetic; they are not a recorded run.
The node fields in this command are `stride: [h,w]`,
`padding: [top,bottom,left,right]`, `dilation: [h,w]`, `groups`, `permutation`,
reshape `shape`, and mean `axis`/`keepDims`. Existing bounded input rules still
apply. Valid empty result tensors are serialized with their zero extents and an
empty values array. Optional gradient requests currently require the CPU backend.

The CUDA graph entry explicitly returns `ErrorCode::unsupported` when a requested
subgraph needs one of these four CPU-only nodes. It does not claim a CUDA kernel
or silently execute a CPU fallback. Existing supported CUDA graph operations and
unused-node pruning retain their normal paths. Max/average pooling graph nodes
and their actual derivatives are described in [graph-pooling.md](graph-pooling.md).

Source tests are in `tests/tensor_convolution_backward.cpp`,
`tests/tensor_graph_spatial.cpp` and `tests/tensor_graph_spatial_cli.py`; the
existing CUDA graph source tests include the explicit new-node boundary. They
cover fixed analytic gradients, noncontiguous operands, groups/stride/dilation/
padding, multiple batches, inverse permutations, keep-dimension means, empty
outputs and actual CLI requests. No compilation or test execution was performed
while authoring this change.
