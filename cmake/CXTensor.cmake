# SPDX-License-Identifier: Apache-2.0
add_library(cx-tensor STATIC EXCLUDE_FROM_ALL
  support/cx/tensor/pool.cpp
  support/cx/tensor/sort.cpp
  support/cx/tensor/pad.cpp
  support/cx/tensor/repeat.cpp
  support/cx/tensor/where.cpp
  support/cx/tensor/group_norm.cpp
  support/cx/tensor/log_softmax.cpp
  support/cx/tensor/distance.cpp
  support/cx/tensor/optimizers.cpp
  support/cx/tensor/random.cpp
  support/cx/tensor/linalg.cpp
  support/cx/tensor/convolution_transpose.cpp
  support/cx/tensor/pool_backward.cpp
  support/cx/tensor/norm_backward.cpp
  support/cx/tensor/group_norm_backward.cpp
  support/cx/tensor/batch_norm.cpp
  support/cx/tensor/convolution_transpose_backward.cpp
  support/cx/tensor/tensordot.cpp
  support/cx/tensor/scatter_reduce.cpp
  support/cx/tensor/dropout.cpp
  support/cx/tensor/resize2d.cpp
  support/cx/tensor/batch_norm_backward.cpp
  support/cx/tensor/resize2d_backward.cpp
  support/cx/tensor/tensordot_backward.cpp
  support/cx/tensor/loss_more.cpp
  support/cx/tensor/recurrent.cpp
  support/cx/tensor/embedding_backward.cpp
  support/cx/tensor/adaptive_pool.cpp
  support/cx/tensor/pixel_shuffle.cpp
  support/cx/tensor/gradient_accumulation.cpp
  support/cx/tensor/cross_entropy_backward.cpp
  support/cx/tensor/optimizer_schedule.cpp
  support/cx/tensor/grouped_attention.cpp
  support/cx/tensor/training_checkpoint.cpp
  support/cx/tensor/device_budget.cpp
  support/cx/tensor/compile_device_budget.cpp
  support/cx/tensor/ggml_graph_bridge.cpp
  support/cx/tensor/ggml_quant_bridge.cpp
  support/cx/tensor/attention_mask.cpp
  support/cx/tensor/training_batch.cpp
  support/cx/tensor/gguf_model_loader.cpp
  support/cx/tensor/gguf_vocabulary.cpp
  support/cx/tensor/gguf_bpe_tokenizer.cpp
  support/cx/tensor/tensor_gated_feed_forward.cpp
  support/cx/tensor/layout.cpp
  support/cx/tensor/tensor.cpp
  support/cx/tensor/ops.cpp
  support/cx/tensor/reduce.cpp
  support/cx/tensor/matmul.cpp
  support/cx/tensor/half.cpp
  support/cx/tensor/nn.cpp
  support/cx/tensor/quantize.cpp
  support/cx/tensor/gguf.cpp
  support/cx/tensor/gguf_write.cpp
  support/cx/tensor/gguf_shards.cpp
  support/cx/tensor/graph_build.cpp
  support/cx/tensor/graph_execute.cpp
  support/cx/tensor/autograd.cpp
  support/cx/tensor/attention.cpp
  support/cx/tensor/multihead_attention.cpp
  support/cx/tensor/multihead_attention_backward.cpp
  support/cx/tensor/multihead_kv_cache.cpp
  support/cx/tensor/transformer_block.cpp
  support/cx/tensor/gated_transformer_block.cpp
  support/cx/tensor/cached_decoder_step.cpp
  support/cx/tensor/gguf_decoder_layer_map.cpp
  support/cx/tensor/sequence_token_logprobs.cpp
  support/cx/tensor/parameter_group_adamw.cpp
  support/cx/tensor/dapo_policy_objective.cpp
  support/cx/tensor/rope.cpp
  support/cx/tensor/kv_cache.cpp
  support/cx/tensor/sampling.cpp
  support/cx/tensor/optimizer.cpp
  support/cx/tensor/tensor_masked_sequence_loss.cpp
  support/cx/tensor/loss.cpp
  support/cx/tensor/activation.cpp
  support/cx/tensor/activation_backward.cpp
  support/cx/tensor/masked_mse_loss.cpp
  support/cx/tensor/gradient_clip_value.cpp
  support/cx/tensor/gguf_tensor_view_info.cpp
  support/cx/tensor/log_softmax_backward.cpp
  support/cx/tensor/cosine_similarity_backward.cpp
  support/cx/tensor/l2_norm_backward.cpp
  support/cx/tensor/scatter_reduce_backward.cpp
  support/cx/tensor/label_smoothed_cross_entropy.cpp
  support/cx/tensor/masked_huber_loss.cpp
  support/cx/tensor/gru_cell_backward.cpp
  support/cx/tensor/join.cpp
  support/cx/tensor/quantized_matmul.cpp
  support/cx/tensor/ggml_quant.cpp
  support/cx/tensor/checkpoint.cpp
  support/cx/tensor/model.cpp
  support/cx/tensor/index_ops.cpp
  support/cx/tensor/convolution.cpp
  support/cx/tensor/convolution_backward.cpp
  support/cx/tensor/compare.cpp)
add_library(CX::Tensor ALIAS cx-tensor)

add_library(cx-tensor-model STATIC EXCLUDE_FROM_ALL support/cx/tensor/model_tensor_metadata.cpp)
add_library(CX::TensorModel ALIAS cx-tensor-model)
target_compile_features(cx-tensor-model PUBLIC cxx_std_23)
target_link_libraries(cx-tensor-model PUBLIC CX::Tensor CX::ModelNative)
install(TARGETS cx-tensor-model ARCHIVE DESTINATION lib COMPONENT TensorModel)
install(FILES support/cx/tensor/model_tensor_metadata.hpp DESTINATION include/cx/tensor COMPONENT TensorModel)
install(FILES support/cx/tensor_model.hpp DESTINATION include/cx COMPONENT TensorModel)
target_compile_features(cx-tensor PUBLIC cxx_std_23)
target_link_libraries(cx-tensor PUBLIC CX::Core)
set_target_properties(cx-tensor PROPERTIES POSITION_INDEPENDENT_CODE ON)

option(CX_TENSOR_USE_GGML "Build the optional ggml CPU backend" OFF)
if(CX_TENSOR_USE_GGML)
  find_package(ggml CONFIG REQUIRED)
  add_library(cx-tensor-ggml STATIC support/cx/tensor/ggml_backend.cpp)
  target_compile_definitions(cx-tensor PRIVATE CX_TENSOR_GGML_BACKEND_ENABLED=1)
  add_library(CX::TensorGGML ALIAS cx-tensor-ggml)
  target_link_libraries(cx-tensor-ggml PUBLIC CX::Tensor)
  if(TARGET ggml::ggml)
    target_link_libraries(cx-tensor-ggml PRIVATE ggml::ggml)
    target_link_libraries(cx-tensor PRIVATE ggml::ggml)
  elseif(TARGET ggml)
    target_link_libraries(cx-tensor-ggml PRIVATE ggml)
    target_link_libraries(cx-tensor PRIVATE ggml)
  else()
    message(FATAL_ERROR "The ggml package must export ggml::ggml or ggml")
  endif()
  if(TARGET ggml::ggml-cpu)
    target_link_libraries(cx-tensor-ggml PRIVATE ggml::ggml-cpu)
    target_link_libraries(cx-tensor PRIVATE ggml::ggml-cpu)
  elseif(TARGET ggml-cpu)
    target_link_libraries(cx-tensor-ggml PRIVATE ggml-cpu)
    target_link_libraries(cx-tensor PRIVATE ggml-cpu)
  endif()
  install(TARGETS cx-tensor-ggml ARCHIVE DESTINATION lib COMPONENT Tensor)
endif()

option(CX_TENSOR_CUDA "Build the CUDA tensor execution backend" OFF)
if(CX_TENSOR_CUDA)
  enable_language(CUDA)
  find_package(CUDAToolkit REQUIRED)
  add_library(cx-tensor-cuda STATIC support/cx/tensor/cuda_ops.cpp support/cx/tensor/cuda_ops.cu
    support/cx/tensor/cuda_matmul.cpp support/cx/tensor/cuda_matmul.cu
    support/cx/tensor/cuda_reduce.cpp support/cx/tensor/cuda_reduce.cu
    support/cx/tensor/cuda_quantized_rows.cpp support/cx/tensor/cuda_quantized_q8_matmul.cu
    support/cx/tensor/cuda_index_select.cpp support/cx/tensor/cuda_index_select.cu
    support/cx/tensor/cuda_adamw.cpp support/cx/tensor/cuda_adamw.cu
    support/cx/tensor/cuda_attention.cpp support/cx/tensor/cuda_attention.cu
    support/cx/tensor/cuda_scatter_add.cpp support/cx/tensor/cuda_scatter_add.cu
    support/cx/tensor/cuda_buffer.cpp
    support/cx/tensor/cuda_activation.cpp support/cx/tensor/cuda_activation.cu
    support/cx/tensor/cuda_activation_backward.cpp support/cx/tensor/cuda_activation_backward.cu
    support/cx/tensor/cuda_rmsnorm_backward.cpp support/cx/tensor/cuda_rmsnorm_backward.cu
    support/cx/tensor/cuda_softmax.cpp support/cx/tensor/cuda_softmax.cu
    support/cx/tensor/cuda_norm.cpp support/cx/tensor/cuda_norm.cu
    support/cx/tensor/cuda_dropout.cpp support/cx/tensor/cuda_dropout.cu
    support/cx/tensor/device_budget_cuda.cpp
    support/cx/tensor/cuda_batch_norm.cpp support/cx/tensor/cuda_batch_norm.cu
    support/cx/tensor/cuda_group_norm.cpp support/cx/tensor/cuda_group_norm.cu
    support/cx/tensor/cuda_log_softmax.cpp support/cx/tensor/cuda_log_softmax.cu
    support/cx/tensor/cuda_dropout_backward.cpp support/cx/tensor/cuda_dropout_backward.cu
    support/cx/tensor/cuda_log_softmax_backward.cpp support/cx/tensor/cuda_log_softmax_backward.cu
    support/cx/tensor/cuda_resize2d.cpp support/cx/tensor/cuda_resize2d.cu
    support/cx/tensor/cuda_pool2d.cpp support/cx/tensor/cuda_pool2d.cu
    support/cx/tensor/cuda_embedding.cpp support/cx/tensor/cuda_embedding.cu
    support/cx/tensor/cuda_rope.cpp support/cx/tensor/cuda_rope.cu
    support/cx/tensor/cuda_graph.cpp support/cx/tensor/cuda_stream.cpp)
  add_library(CX::TensorCUDA ALIAS cx-tensor-cuda)
  add_executable(cx-tensor-cuda-native-example EXCLUDE_FROM_ALL examples/cx-tensor-cuda-native/main.cpp)
  target_link_libraries(cx-tensor-cuda-native-example PRIVATE CX::TensorCUDA)
  set_target_properties(cx-tensor-cuda PROPERTIES CUDA_STANDARD 17 CUDA_STANDARD_REQUIRED YES)
  target_link_libraries(cx-tensor-cuda PUBLIC CX::Tensor CUDA::cudart)
  install(TARGETS cx-tensor-cuda ARCHIVE DESTINATION lib COMPONENT Tensor)
endif()

option(CX_ENABLE_TENSOR_COMMAND "Include the CPU tensor command in CX" ON)
if(CX_ENABLE_TENSOR_COMMAND)
  target_sources(cx PRIVATE src/tensor_command.cpp src/tensor_graph_command.cpp)
  target_compile_definitions(cx PRIVATE CX_WITH_TENSOR=1)
  target_link_libraries(cx PRIVATE CX::Tensor)
  if(CX_TENSOR_USE_GGML)
    target_compile_definitions(cx PRIVATE CX_WITH_TENSOR_GGML=1)
    target_link_libraries(cx PRIVATE CX::TensorGGML)
  endif()
  if(CX_TENSOR_CUDA)
    target_compile_definitions(cx PRIVATE CX_WITH_TENSOR_CUDA=1)
    target_link_libraries(cx PRIVATE CX::TensorCUDA)
  endif()
endif()

add_executable(cx-tensor-next EXCLUDE_FROM_ALL examples/tensor-next/main.cpp)
target_link_libraries(cx-tensor-next PRIVATE CX::Tensor)
add_executable(cx-tensor-training EXCLUDE_FROM_ALL examples/tensor-next/training_and_gguf.cpp)
target_link_libraries(cx-tensor-training PRIVATE CX::Tensor)
add_executable(cx-tensor-inference EXCLUDE_FROM_ALL examples/tensor-next/model_inference.cpp)
target_link_libraries(cx-tensor-inference PRIVATE CX::Tensor)

add_library(cx-lfm2-tensor-interop STATIC EXCLUDE_FROM_ALL
  examples/lfm2-dapo/src/rollout_tensor_batch.cpp
  examples/lfm2-dapo/src/tensor_checkpoint_bridge.cpp
  examples/lfm2-dapo/src/tensor_training.cpp)
add_library(CX::LFM2TensorInterop ALIAS cx-lfm2-tensor-interop)
target_compile_features(cx-lfm2-tensor-interop PUBLIC cxx_std_23)
target_compile_definitions(cx-lfm2-tensor-interop PUBLIC CX_LFM2_NATIVE_TENSOR=1)
target_link_libraries(cx-lfm2-tensor-interop PUBLIC CX::Tensor)
install(TARGETS cx-lfm2-tensor-interop ARCHIVE DESTINATION lib COMPONENT Tensor)
install(FILES
  examples/lfm2-dapo/src/objective.hpp
  examples/lfm2-dapo/src/rollout_types.hpp
  examples/lfm2-dapo/src/rollout_tensor_batch.hpp
  examples/lfm2-dapo/src/tensor_checkpoint_bridge.hpp
  examples/lfm2-dapo/src/tensor_training.hpp
  DESTINATION include/cx/examples/lfm2 COMPONENT Tensor)
add_executable(cx-tensor-policy-training EXCLUDE_FROM_ALL examples/tensor-next/policy_training.cpp)
target_link_libraries(cx-tensor-policy-training PRIVATE CX::LFM2TensorInterop)

option(CX_LFM2_NATIVE_TENSOR "Build the existing CUDA LFM2 trainer with native Tensor loss/checkpoint interop" OFF)
if(CX_LFM2_NATIVE_TENSOR)
  enable_language(CUDA)
  find_package(CUDAToolkit REQUIRED)
  find_path(CX_LFM2_CUDNN_INCLUDE_DIR cudnn.h REQUIRED)
  find_library(CX_LFM2_CUDNN_LIBRARY NAMES cudnn REQUIRED)
  add_executable(cx-lfm2-dapo EXCLUDE_FROM_ALL
    examples/lfm2-dapo/src/main.cpp examples/lfm2-dapo/src/engine.cu)
  set_target_properties(cx-lfm2-dapo PROPERTIES CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED YES
    CUDA_ARCHITECTURES "80;89")
  target_include_directories(cx-lfm2-dapo PRIVATE "${CX_LFM2_CUDNN_INCLUDE_DIR}")
  target_link_libraries(cx-lfm2-dapo PRIVATE CX::LFM2TensorInterop CUDA::cudart CUDA::cublas "${CX_LFM2_CUDNN_LIBRARY}")
endif()
install(TARGETS cx-tensor ARCHIVE DESTINATION lib COMPONENT Tensor)
add_library(cx-tensor-capnp STATIC EXCLUDE_FROM_ALL support/cx/tensor/model_capnp.cpp support/cx/tensor/capnp_payload.cpp)
add_library(CX::TensorCapnp ALIAS cx-tensor-capnp)
target_link_libraries(cx-tensor-capnp PUBLIC CX::Tensor CX::ModelCapnpBinding)
install(TARGETS cx-tensor-capnp ARCHIVE DESTINATION lib COMPONENT Tensor OPTIONAL)
if(TARGET CX::IPCModel)
  add_executable(cx-tensor-ipc-example EXCLUDE_FROM_ALL examples/tensor-ipc/main.cpp)
  target_link_libraries(cx-tensor-ipc-example PRIVATE CX::Tensor CX::IPCModel)
endif()

if(TARGET CX::IPC)
  add_library(cx-tensor-ipc STATIC EXCLUDE_FROM_ALL support/cx/tensor/ipc_service.cpp)
  add_library(CX::TensorIPC ALIAS cx-tensor-ipc)
  target_link_libraries(cx-tensor-ipc PUBLIC CX::TensorCapnp CX::IPC)
  install(TARGETS cx-tensor-ipc ARCHIVE DESTINATION lib COMPONENT Tensor OPTIONAL)
  add_executable(cx-tensor-ipc-capnp-example EXCLUDE_FROM_ALL examples/tensor-ipc-capnp/main.cpp)
  target_link_libraries(cx-tensor-ipc-capnp-example PRIVATE CX::TensorIPC)
endif()

add_executable(cx-tensor-compile-budget-example EXCLUDE_FROM_ALL examples/cx-tensor-compile-budget/main.cpp)
target_link_libraries(cx-tensor-compile-budget-example PRIVATE CX::Tensor CX::CoreApp CX::Model)
