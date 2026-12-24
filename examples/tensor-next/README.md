# Tensor Graph example

This example allocates two F32 matrices, fills them with `write_f32`, binds them as graph inputs, computes matrix multiplication followed by ReLU, and reads the resulting 2×2 matrix with `read_f32`. Every fallible tensor and graph operation is checked before its value is used.

From the repository root, register the executable in the parent `CMakeLists.txt` with:

```cmake
add_executable(cx-tensor-example examples/tensor-next/main.cpp)
target_link_libraries(cx-tensor-example PRIVATE cx-tensor)
```

This assumes the parent project provides the `cx-tensor` target and exports its public headers. Build the target with `cmake --build <build-directory> --target cx-tensor-example`, then run the resulting `cx-tensor-example` executable.

`left` and `right` own the storage referenced by the graph's `InputBinding` views. Keep both tensors alive and unmoved through `graph.execute`; the views borrow their buffers. The returned output tensors own their result storage and remain alive while `read_f32` accesses their views.
The additional `training_and_gguf.cpp` source performs a CPU gradient step for a small linear model, applies CX Q8 quantization/dequantization, writes an owning GGUF image, releases the image after loading, and consumes the independently owned weights for inference. It uses the same public expected-returning APIs. This source was written without configuring, compiling or running it.
