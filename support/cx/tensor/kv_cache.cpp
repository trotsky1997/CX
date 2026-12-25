// SPDX-License-Identifier: Apache-2.0
#include "kv_cache.hpp"
#include "cpu_detail.hpp"
namespace cx::tensor {
KvCache::KvCache(KvCache&& other) noexcept
    : keys_(std::move(other.keys_)), values_(std::move(other.values_)),
      capacity_(std::exchange(other.capacity_,0)),
      key_features_(std::exchange(other.key_features_,0)),
      value_features_(std::exchange(other.value_features_,0)),
      length_(std::exchange(other.length_,0)), max_bytes_(std::exchange(other.max_bytes_,0)) {}

KvCache& KvCache::operator=(KvCache&& other) noexcept {
    if(this == &other) return *this;
    keys_=std::move(other.keys_);values_=std::move(other.values_);
    capacity_=std::exchange(other.capacity_,0);
    key_features_=std::exchange(other.key_features_,0);
    value_features_=std::exchange(other.value_features_,0);
    length_=std::exchange(other.length_,0);
    max_bytes_=std::exchange(other.max_bytes_,0);
    return *this;
}

Result<KvCache> KvCache::create(std::size_t capacity,std::size_t key_features,std::size_t value_features,std::size_t max_bytes){return detail::guard([&]()->Result<KvCache>{
    if(!key_features||!value_features)return detail::fail(ErrorCode::invalid_shape,"KV cache feature widths must be positive");auto kl=contiguous_layout(DType::f32,{capacity,key_features}),vl=contiguous_layout(DType::f32,{capacity,value_features});if(!kl)return std::unexpected(kl.error());if(!vl)return std::unexpected(vl.error());auto kb=required_bytes(*kl),vb=required_bytes(*vl);if(!kb)return std::unexpected(kb.error());if(!vb)return std::unexpected(vb.error());if(*kb>max_bytes||*vb>max_bytes-*kb)return detail::fail(ErrorCode::allocation,"KV cache aggregate storage exceeds its byte budget");
    auto keys=Tensor::zeros(DType::f32,{capacity,key_features},max_bytes),values=Tensor::zeros(DType::f32,{capacity,value_features},max_bytes);if(!keys)return std::unexpected(keys.error());if(!values)return std::unexpected(values.error());return KvCache(std::move(*keys),std::move(*values),capacity,key_features,value_features,max_bytes);
});}
Result<void> KvCache::append(TensorView keys,TensorView values){return detail::guard([&]()->Result<void>{
    if(!key_features_)return detail::fail(ErrorCode::invalid_data,"KV cache was moved from");
    if(auto status=detail::f32_view(keys);!status)return std::unexpected(status.error());if(auto status=detail::f32_view(values);!status)return std::unexpected(status.error());if(auto status=detail::f32_view(keys_.view());!status)return std::unexpected(status.error());if(auto status=detail::f32_view(values_.view());!status)return std::unexpected(status.error());
    if(keys.layout.shape.size()!=2||values.layout.shape.size()!=2)return detail::fail(ErrorCode::invalid_shape,"KV append inputs must have rank two");const auto rows=keys.layout.shape[0];if(values.layout.shape[0]!=rows||keys.layout.shape[1]!=key_features_||values.layout.shape[1]!=value_features_)return detail::fail(ErrorCode::incompatible_shape,"KV append rows or feature widths differ");if(length_>capacity_||rows>capacity_-length_)return detail::fail(ErrorCode::bounds,"KV append exceeds cache capacity");
    auto staged_keys=pack(keys,max_bytes_),staged_values=pack(values,max_bytes_);if(!staged_keys)return std::unexpected(staged_keys.error());if(!staged_values)return std::unexpected(staged_values.error());auto kd=keys_.view(),vd=values_.view();
    for(std::size_t row=0;row<rows;++row){for(std::size_t f=0;f<key_features_;++f){auto value=read_f32(staged_keys->view(),Shape{row,f});if(!value)return std::unexpected(value.error());auto written=write_f32(kd,Shape{length_+row,f},*value);if(!written)return std::unexpected(written.error());}for(std::size_t f=0;f<value_features_;++f){auto value=read_f32(staged_values->view(),Shape{row,f});if(!value)return std::unexpected(value.error());auto written=write_f32(vd,Shape{length_+row,f},*value);if(!written)return std::unexpected(written.error());}}
    length_+=rows;return {};
});}
Result<TensorView> KvCache::keys()const &{return detail::guard([&]()->Result<TensorView>{if(!key_features_)return detail::fail(ErrorCode::invalid_data,"KV cache was moved from");auto layout=slice(keys_.layout(),0,0,length_);if(!layout)return std::unexpected(layout.error());auto extent=required_bytes(*layout);if(!extent)return std::unexpected(extent.error());auto view=keys_.view();if(*extent>view.storage.size())return detail::fail(ErrorCode::bounds,"KV key view exceeds live storage");return TensorView{std::move(*layout),view.storage.first(*extent)};});}
Result<TensorView> KvCache::values()const &{return detail::guard([&]()->Result<TensorView>{if(!key_features_)return detail::fail(ErrorCode::invalid_data,"KV cache was moved from");auto layout=slice(values_.layout(),0,0,length_);if(!layout)return std::unexpected(layout.error());auto extent=required_bytes(*layout);if(!extent)return std::unexpected(extent.error());auto view=values_.view();if(*extent>view.storage.size())return detail::fail(ErrorCode::bounds,"KV value view exceeds live storage");return TensorView{std::move(*layout),view.storage.first(*extent)};});}
}
