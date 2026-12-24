# CPU pooling in the normal graph

`GraphOp::max_pool2d` and `GraphOp::average_pool2d` accept one NCHW F32 input.
Their `GraphParameters::pooling` is the actual `Pool2dOptions` from
`<cx/tensor/pool.hpp>`, including separate height/width kernel and stride,
asymmetric padding and optional `count_include_pad`. Shape inference calls
`pool2d_shape`; execution calls the corresponding existing CPU operator.

The default kernel and stride are 1×1. Output extents use floor division; a
kernel larger than the padded spatial input yields zero output extents. Any
requested nonempty output window without valid input samples is an invalid
shape, matching these forward operators. This API has no dilation or ceil-mode
option.

`differentiate` now propagates scalar F32 losses through both nodes. Public
`max_pool2d_backward` and `average_pool2d_backward` in
`<cx/tensor/pool_backward.hpp>` also return owning contiguous input-gradient
tensors. They accept valid strided inputs and upstream gradients, require the
exact forward output-gradient shape and honor a stop token. Their returned
storage is independent of every borrowed operand.

Max pooling assigns the upstream value to the **first valid maximum** in kernel
row-major order (height, then width). Equal values, including equal infinities,
use that same first-max rule. Overlapping windows accumulate into the selected
input positions. Padding is never a maximum candidate. Forward NaN propagation
remains the forward operator's behavior; the derivative of a window containing
NaN returns an explicit `ErrorCode::unsupported` rather than choosing a made-up
argmax.

Average pooling distributes the upstream value equally to each valid input
sample. By default, and with `count_include_pad = false`, its divisor is the
number of valid samples in that window. With `true`, its divisor is the full
kernel area. Padded positions never receive a gradient. Contributions from
overlapping windows and multiple graph branches accumulate through the normal
autograd path.

The regular JSON graph entry accepts the same operations:

```json
{
  "id": "average",
  "op": "average_pool2d",
  "inputs": ["x"],
  "kernel": [2, 2],
  "stride": [1, 1],
  "padding": [1, 0, 1, 0],
  "countIncludePad": false
}
```

The fields are `[height,width]` for kernel and stride, and
`[top,bottom,left,right]` for padding. An omitted or null `countIncludePad` uses
the forward default of excluding padding. It affects average pooling only.
An explicit pooling `dilation` field is rejected because this operator does not
implement it. Zero kernels/strides, invalid field types and padding-only windows
return ordinary graph/input errors.

`examples/tensor/pool-graph.json` joins max and average branches and requests the
actual gradient with respect to their shared input:

```sh
cx tensor graph --backend cpu --from examples/tensor/pool-graph.json
```

Its arithmetic gives maximum values `[1,2,3,4]`, valid-count averages
`[1,1.5,2,2.5]`, loss `4.25` and input gradient
`[0.8125,0.4375,0.4375,0.3125]`. Changing its average branch to include padding
gives averages `[0.25,0.75,1,2.5]`, loss `3.625` and gradient
`[0.5,0.375,0.375,0.3125]`. These values explain the fixture; they are not a
recorded execution result.

CUDA graph execution explicitly returns unsupported for a requested subgraph
containing either pooling node. It neither launches an unfinished device graph
nor silently substitutes a CPU kernel. Unused pooling nodes do not block an
otherwise supported requested subgraph. JSON gradient requests continue to use
the explicit CPU-only gradient entry described in [graph-spatial.md](graph-spatial.md).

Source tests are `tests/tensor_pool_backward.cpp`, `tests/tensor_graph_pool.cpp`,
the pooling cases in `tests/tensor_graph_spatial_cli.py` and the existing CUDA
graph test's new-node boundary cases. They cover first-max ties, negative
infinities, padding, overlapping and strided operands, average divisors,
batch/channel isolation, branch accumulation, empty outputs, NaN diagnostics,
cancellation and normal CLI requests. No compilation or test execution was
performed while authoring them.
