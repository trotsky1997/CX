# Optional Tensor CUDA backend

Build the optional CUDA Tensor component to use `CX::TensorCUDA`. The CPU Tensor public interface stays available independently.

- `cuda_binary` performs F32 add and multiply, including the documented scalar RHS broadcast.
- `cuda_matmul` handles rank-2 F32 matrices, including packed views.
- `cuda_reduce` handles F32 sum, mean, minimum and maximum with whole-tensor or axis reductions.
- `CudaBuffer` owns a CUDA allocation on an explicit device and supports bounded host uploads/downloads and explicit release.
- `CudaTensor` uploads a packed owning typed layout to device storage and downloads an owning CPU Tensor.

Kernel wrappers report transfer and device errors; CUDA work requires an available device. Mathematical empty-group behavior is defined by each operation. The device buffer uses scoped device selection and restores the caller's host-thread device. The normal `cx tensor` CLI supports CUDA add/mul, rank-2 matmul and matrix reduction, and capabilities reports its built operations and the runtime device count or error. No runtime performance or platform result is implied by the source additions.
