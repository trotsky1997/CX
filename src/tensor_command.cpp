#include "cx.hpp"
#include <iostream>
#include "output.hpp"
#include "tensor_graph_command.hpp"
#include <cx/tensor.hpp>
#if defined(CX_WITH_TENSOR_GGML)
#include <cx/tensor/ggml_backend.hpp>
#endif
#if defined(CX_WITH_TENSOR_CUDA)
#include <cx/tensor/cuda_ops.hpp>
#include <cx/tensor/cuda_matmul.hpp>
#include <cx/tensor/cuda_reduce.hpp>
#include <cx/tensor/cuda_buffer.hpp>
#include <cx/tensor/cuda_activation.hpp>
#include <cx/tensor/cuda_softmax.hpp>
#include <cx/tensor/cuda_norm.hpp>
#endif

#include <array>
#include <cmath>
#include <type_traits>

namespace cx {
namespace {
namespace t = cx::tensor;

template<class T> T take(t::Result<T> result) {
    if (!result) fail("tensor", result.error().message);
    return std::move(*result);
}

t::Tensor read_matrix(const Json& value) {
    if (!value.is_array()) fail("tensor-input", "expected an array of matrix rows");
    const auto rows = value.size();
    if (rows && !value[0].is_array()) fail("tensor-input", "expected an array of matrix rows");
    const auto columns = rows ? value[0].size() : std::size_t{0};
    auto result = take(t::Tensor::allocate(t::DType::f32, {rows, columns}));
    for (std::size_t row = 0; row < rows; ++row) {
        if (!value[row].is_array() || value[row].size() != columns)
            fail("tensor-input", "matrix rows must have equal lengths");
        for (std::size_t column = 0; column < columns; ++column) {
            const auto& input = value[row][column];
            if (!input.is_number()) fail("tensor-input", "matrix elements must be numbers");
            const auto number = input.get<float>();
            if (!std::isfinite(number)) fail("tensor-input", "matrix element is outside finite F32");
            auto stored = t::write_f32(result.view(), std::array<std::size_t, 2>{row, column}, number);
            if (!stored) fail("tensor-input", stored.error().message);
        }
    }
    return result;
}

Json matrix_json(const t::Tensor& result) {
    Json values = Json::array();
    const auto& shape = result.shape();
    for (std::size_t row = 0; row < shape[0]; ++row) {
        Json line = Json::array();
        for (std::size_t column = 0; column < shape[1]; ++column) {
            const auto value = take(t::read_f32(result.view(), std::array<std::size_t, 2>{row, column}));
            line.push_back(std::isfinite(value) ? Json(value) : Json(nullptr));
        }
        values.push_back(std::move(line));
    }
    return {{"dtype", "f32"}, {"shape", shape}, {"values", std::move(values)}};
}

Json reduction_json(const t::Tensor& result) {
    const auto& shape = result.shape();
    if (shape.size() == 2) return matrix_json(result);
    Json values = Json::array();
    if (shape.empty()) {
        const auto value = take(t::read_f32(result.view(), std::span<const std::size_t>{}));
        values = std::isfinite(value) ? Json(value) : Json(nullptr);
    } else {
        for (std::size_t i = 0; i < shape[0]; ++i) {
            const auto value = take(t::read_f32(result.view(), std::array<std::size_t, 1>{i}));
            values.push_back(std::isfinite(value) ? Json(value) : Json(nullptr));
        }
    }
    return {{"dtype", "f32"}, {"shape", shape}, {"values", std::move(values)}};
}

Json execute_reduce(const Options& options, const Json& request) {
    if (!request.is_object() || !request.contains("a") || !request.contains("op") || !request["op"].is_string())
        fail("tensor-input", "reduce requires a matrix a and op sum, mean, minimum or maximum");
    const auto name = request["op"].get<string>();
    t::ReduceOp op;
    if (name == "sum") op = t::ReduceOp::sum;
    else if (name == "mean") op = t::ReduceOp::mean;
    else if (name == "minimum") op = t::ReduceOp::minimum;
    else if (name == "maximum") op = t::ReduceOp::maximum;
    else fail("tensor-input", "unknown reduce operation");
    std::optional<std::size_t> axis;
    if (request.contains("axis") && !request["axis"].is_null()) {
        if (!request["axis"].is_number_integer() || request["axis"] < 0 || request["axis"] > 1)
            fail("tensor-input", "matrix axis must be 0 or 1");
        axis = request["axis"].get<std::size_t>();
    }
    if (request.contains("keepDims") && !request["keepDims"].is_boolean())
        fail("tensor-input", "keepDims must be a boolean");
    const auto keep_dims = request.value("keepDims", false);
    auto a = read_matrix(request["a"]);
    if (options.tensor_backend == "cpu") return reduction_json(take(t::reduce(a.view(), op, axis, keep_dims)));
#if defined(CX_WITH_TENSOR_CUDA)
    if (options.tensor_backend == "cuda") return reduction_json(take(t::cuda_reduce(a.view(), op, axis, keep_dims)));
#endif
    fail("tensor-backend", "selected backend does not provide reductions");
}

std::size_t matrix_axis(const Json& request) {
    if (!request.contains("axis") || !request["axis"].is_number_integer() ||
        request["axis"] < 0 || request["axis"] > 1)
        fail("tensor-input", "matrix axis must be 0 or 1");
    return request["axis"].get<std::size_t>();
}

Json execute_unary_tensor(const Options& options, const Json& request) {
    if (!request.is_object() || !request.contains("a"))
        fail("tensor-input", "expected a matrix a");
    auto a=read_matrix(request["a"]);
    const auto view=a.view();
    const auto operation=options.tensor_operation;
    if (operation=="softmax") {
        auto axis=matrix_axis(request);
        if (options.tensor_backend=="cpu") return matrix_json(take(t::softmax(view,axis)));
#if defined(CX_WITH_TENSOR_CUDA)
        if (options.tensor_backend=="cuda") return matrix_json(take(t::cuda_softmax(view,axis)));
#endif
    } else if (operation=="normalize") {
        auto axis=matrix_axis(request);
        if (!request.contains("op") || !request["op"].is_string()) fail("tensor-input","normalize requires op layer or rms");
        const auto kind=request["op"].get<string>();
        if (kind!="layer" && kind!="rms") fail("tensor-input","normalize requires op layer or rms");
        if (request.contains("epsilon") && !request["epsilon"].is_number()) fail("tensor-input","epsilon must be a number");
        const float epsilon=request.value("epsilon",1e-5f);
        if (options.tensor_backend=="cpu")
            return matrix_json(take(kind=="layer"?t::layer_norm(view,axis,epsilon):t::rms_norm(view,axis,epsilon)));
#if defined(CX_WITH_TENSOR_CUDA)
        if (options.tensor_backend=="cuda")
            return matrix_json(take(kind=="layer"?t::cuda_layer_norm(view,axis,epsilon):t::cuda_rms_norm(view,axis,epsilon)));
#endif
    } else {
        if (!request.contains("op") || !request["op"].is_string()) fail("tensor-input","activate requires op");
        const auto name=request["op"].get<string>();
        t::ActivationOp cpu=t::ActivationOp::sigmoid;
        if (name=="silu") cpu=t::ActivationOp::silu;
        else if (name=="gelu") cpu=t::ActivationOp::gelu;
        else if (name=="tanh") cpu=t::ActivationOp::tanh;
        else if (name!="relu" && name!="sigmoid") fail("tensor-input","unknown activation");
        if (options.tensor_backend=="cpu")
            return matrix_json(take(name=="relu"?t::unary(t::UnaryOp::relu,view):t::activate(view,cpu)));
#if defined(CX_WITH_TENSOR_CUDA)
        if (options.tensor_backend=="cuda") {
            t::CudaActivationOp gpu=t::CudaActivationOp::sigmoid;
            if(name=="relu") gpu=t::CudaActivationOp::relu;
            else if(name=="silu") gpu=t::CudaActivationOp::silu;
            else if(name=="gelu") gpu=t::CudaActivationOp::gelu;
            else if(name=="tanh") gpu=t::CudaActivationOp::tanh;
            return matrix_json(take(t::cuda_activate(view,gpu)));
        }
#endif
    }
    fail("tensor-backend","selected backend does not provide the requested operation");
}

Json gguf_shards_info(const Options& options) {
    std::vector<std::filesystem::path> pieces;
    if (!options.tensor_input.empty()) pieces.push_back(path(options.tensor_input));
    for (const auto& shard:options.tensor_shards) pieces.push_back(path(shard));
    if (pieces.empty()) fail("tensor-input","provide one or more explicit GGUF paths with --from or --shard");
    auto shards=t::gguf::GgufShards::from_paths(pieces);
    if (!shards) fail("tensor-gguf-shards",shards.error().detail);
    Json tensors=Json::array();
    for(const auto& item:shards->directory())
        tensors.push_back({{"name",item.name},{"shard",item.shard},{"tensor",item.tensor}});
    return {{"format","cx-gguf-shards/1"},{"shardCount",shards->shard_count()},{"tensors",std::move(tensors)}};
}

Json capabilities() {
    Json backends = {{"cpu", {{"matmul", true}, {"binary", true}, {"reduce", true}, {"activation",true}, {"softmax",true}, {"normalize",true}, {"graph",true}}}};
#if defined(CX_WITH_TENSOR_GGML)
    backends["ggml"] = {{"matmul", true},{"graph",true},{"graphScope","f32-scalar-vector-matrix"}};
#endif
#if defined(CX_WITH_TENSOR_CUDA)
    backends["cuda"] = {{"binary", true}, {"matmul", true}, {"reduce", true}, {"matmulScope", "rank2-f32"}, {"transfer", "host-device-host"}, {"owningDeviceBuffer",true},{"quantizedRowsMatmul",true},{"indexSelect",true},{"adamw",true},{"scatterAdd",true},{"activation",true},{"softmax",true},{"normalize",true},{"graph",true},{"streamEvent",true}};
    const auto count=t::cuda_device_count();
    if (count) { backends["cuda"]["deviceCount"]=*count; backends["cuda"]["available"]=*count>0; }
    else { backends["cuda"]["deviceCount"]=nullptr; backends["cuda"]["error"]=count.error().message; }
#endif
    return {{"format", "cx-tensor-capabilities/1"}, {"backends", backends},
            {"matmul", "f32"}, {"gguf", {{"read", true}, {"write", true},{"shards",true},{"vocabulary",true},{"byteBpe",true}}}};
}

Json gguf_info(const string& raw) {
    auto bytes = std::as_bytes(std::span(raw.data(), raw.size()));
    auto document = take(t::gguf::read(bytes));
    Json metadata = Json::array(), tensors = Json::array();
    for (const auto& entry : document.metadata) {
        Json value = std::visit([](const auto& data) -> Json {
            using V = std::decay_t<decltype(data)>;
            if constexpr (std::is_same_v<V, t::gguf::Array>)
                return {{"elementType", data.element_type}, {"count", data.count}};
            else
                return Json(data);
        }, entry.value);
        metadata.push_back({{"key", entry.key}, {"type", entry.type}, {"value", value}});
    }
    for (const auto& item : document.tensors) {
        tensors.push_back({{"name", item.name}, {"ggmlType", item.type},
                           {"dimensionsFastestFirst", item.dimensions}, {"offset", item.offset}});
    }
    Json result={{"format", "cx-gguf-info/1"}, {"version", document.version},
            {"alignment", document.alignment}, {"dataOffset", document.data_offset},
            {"metadata", std::move(metadata)}, {"tensors", std::move(tensors)}};
    const bool has_tokens=std::any_of(document.metadata.begin(),document.metadata.end(),
        [](const auto& item){return item.key=="tokenizer.ggml.tokens";});
    if(has_tokens){
        auto vocabulary=t::gguf::Vocabulary::from_document(document);
        if(vocabulary){
            result["vocabulary"]={{"size",vocabulary->size()}};
            if(auto id=vocabulary->bos_id())result["vocabulary"]["bosTokenId"]=*id;
            if(auto id=vocabulary->eos_id())result["vocabulary"]["eosTokenId"]=*id;
            if(auto id=vocabulary->unknown_id())result["vocabulary"]["unknownTokenId"]=*id;
        }else result["vocabulary"]={{"error",vocabulary.error().message}};
    }
    return result;
}

Json execute_tensor(const Options& options) {
    if (options.tensor_operation == "capabilities") return capabilities();
    if (options.tensor_operation == "gguf-shards-info") return gguf_shards_info(options);
    if (options.tensor_input.empty()) fail("tensor-input", "--from requires an explicit local input file");
    const auto input = path(options.tensor_input);
    const auto limit = options.tensor_operation == "gguf-info"
        ? t::gguf::Limits{}.max_document_bytes : std::size_t{16 * 1024 * 1024};
    std::error_code error;
    const auto size = fs::file_size(input, error);
    if (error || size > limit || !fs::is_regular_file(input))
        fail("tensor-input", "input is unavailable, is not a regular file or exceeds the input budget");
    auto raw = read(input);
    if (options.tensor_operation == "gguf-info") return gguf_info(raw);

    const auto request = Json::parse(raw, nullptr, false);
    if (options.tensor_operation == "graph") return tensor_graph_request(options,request);
    if (options.tensor_operation == "reduce") return execute_reduce(options, request);
    if (options.tensor_operation == "activate" || options.tensor_operation == "softmax" || options.tensor_operation == "normalize") return execute_unary_tensor(options,request);
    if (!request.is_object() || !request.contains("a") || !request.contains("b"))
        fail("tensor-input", "expected a JSON object containing matrices a and b");
    auto a = read_matrix(request.at("a"));
    auto b = read_matrix(request.at("b"));
    if (options.tensor_operation == "matmul") {
        if (options.tensor_backend == "cpu")
            return matrix_json(take(t::matmul(a.view(), b.view())));
#if defined(CX_WITH_TENSOR_GGML)
        if (options.tensor_backend == "ggml")
            return matrix_json(take(t::ggml_matmul(a.view(), b.view())));
#endif
#if defined(CX_WITH_TENSOR_CUDA)
        if (options.tensor_backend == "cuda")
            return matrix_json(take(t::cuda_matmul(a.view(), b.view())));
#endif
        fail("tensor-backend", "selected backend does not provide matrix multiplication");
    }
    if (options.tensor_operation == "add" || options.tensor_operation == "mul") {
        const bool multiply = options.tensor_operation == "mul";
        if (options.tensor_backend == "cpu")
            return matrix_json(take(t::binary(multiply ? t::BinaryOp::mul : t::BinaryOp::add,
                                              a.view(), b.view())));
#if defined(CX_WITH_TENSOR_CUDA)
        if (options.tensor_backend == "cuda")
            return matrix_json(take(t::cuda_binary(a.view(), b.view(),
                       multiply ? t::CudaBinaryOp::mul : t::CudaBinaryOp::add)));
#endif
        fail("tensor-backend", "selected backend does not provide the requested binary operation");
    }
    fail("tensor-operation", "unknown tensor operation");
}
} // namespace

int tensor_command(const Options& options) {
    auto result = execute_tensor(options);
    if (options.tensor_operation != "capabilities" && options.tensor_operation != "gguf-info" && options.tensor_operation != "gguf-shards-info" && options.tensor_operation != "graph") {
        result["format"] = "cx-tensor-result/1";
        result["backend"] = options.tensor_backend;
    }
    const auto output = json_text(result);
    if (options.out.empty()) std::cout << output;
    else write(path(options.out), output);
    return 0;
}
} // namespace cx
