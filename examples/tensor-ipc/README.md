# Local Tensor IPC

The server owns a local listener and handles one matrix multiplication request. The client sends two row-major f32 matrices and prints the owning JSON result. Both roles use `cx::ipc::MessageStream` and the same request and reply model.

Run the built `cx-tensor-ipc` executable in two terminals:

```text
cx-tensor-ipc server
cx-tensor-ipc client
```

The server must start first. Windows uses the logical named pipe `cx-tensor-ipc-example`. Unix uses `/tmp/cx-tensor-ipc-example.sock`. No endpoint or command is accepted from the caller. Use a private local environment, since the fixed endpoint can collide with other processes. The example never manually deletes an existing socket path.

## Protocol

A request contains `rows`, `inner`, `cols`, `left`, and `right`. Dimensions are integers from 1 through 32. The vectors must contain exactly `rows * inner` and `inner * cols` finite f32-compatible numbers. JSON frames are limited to 64 KiB.

The response contains `rows`, `cols`, and `values`. The server allocates tensors, writes each input element, calls `matmul`, and copies the result into an owning vector. Frame IDs correlate requests with responses and errors. Errors contain `code` and `message`; transport errors are reported locally as JSON on stderr.

The included client sends a 2×3 matrix and a 3×2 matrix. Its expected response is `{"rows":2,"cols":2,"values":[5.5,1.0,7.0,3.5]}`.

## Model test source

`tests/tensor_ipc_model.cpp` exercises shape checks, numeric limits, serialization and pure reference arithmetic without opening an endpoint. It includes the example's model section with `CX_TENSOR_IPC_MODEL_ONLY` defined.
