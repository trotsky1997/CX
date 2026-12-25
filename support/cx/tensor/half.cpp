// SPDX-License-Identifier: Apache-2.0
#include "half.hpp"
#include "cpu_detail.hpp"
#include <bit>
#include <cstdint>
#include <cstring>
namespace cx::tensor {
namespace {
constexpr std::uint32_t f32_exp=0x7f800000u,f32_frac=0x007fffffu;
constexpr std::uint32_t round_shift_even(std::uint32_t value,unsigned shift)noexcept{
    if(!shift)return value;if(shift>=32)return 0;const auto base=value>>shift,mask=(std::uint32_t(1)<<shift)-1,remainder=value&mask,half=std::uint32_t(1)<<(shift-1);return base+(remainder>half||(remainder==half&&(base&1)));
}
}
std::uint16_t float_to_half_bits(float value) noexcept {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    const std::uint16_t sign = static_cast<std::uint16_t>((bits >> 16u) & 0x8000u);
    const std::uint32_t exp = (bits >> 23u) & 0xffu;
    const std::uint32_t frac = bits & f32_frac;
    if (exp == 0xffu) {
        if (frac == 0) return static_cast<std::uint16_t>(sign | 0x7c00u);
        std::uint16_t payload = static_cast<std::uint16_t>(frac >> 13u);
        payload = static_cast<std::uint16_t>(payload | 0x0200u);
        return static_cast<std::uint16_t>(sign | 0x7c00u | payload);
    }
    if (exp == 0 && frac == 0) return sign;

    const int unbiased = exp ? static_cast<int>(exp) - 127 : -126;
    const std::uint32_t significand = exp ? (0x800000u | frac) : frac;
    if (unbiased > 15) return static_cast<std::uint16_t>(sign | 0x7c00u);
    if (unbiased >= -14) {
        std::uint32_t rounded = round_shift_even(significand, 13);
        int half_exp = unbiased + 15;
        if (rounded == 0x800u) { rounded >>= 1u; ++half_exp; }
        if (half_exp >= 31) return static_cast<std::uint16_t>(sign | 0x7c00u);
        return static_cast<std::uint16_t>(sign | (static_cast<std::uint16_t>(half_exp) << 10u) |
                                          static_cast<std::uint16_t>(rounded & 0x3ffu));
    }
    const int shift = -unbiased - 1;
    if (shift >= 32) return sign;
    const std::uint32_t rounded = round_shift_even(significand, static_cast<unsigned>(shift));
    if (rounded >= 0x400u) return static_cast<std::uint16_t>(sign | 0x0400u);
    return static_cast<std::uint16_t>(sign | rounded);
}

float half_bits_to_float(std::uint16_t bits) noexcept {
    const std::uint32_t sign = (std::uint32_t{bits & 0x8000u}) << 16u;
    const std::uint32_t exp = (bits >> 10u) & 0x1fu;
    const std::uint32_t frac = bits & 0x03ffu;
    std::uint32_t out{};
    if (exp == 0) {
        if (frac == 0) out = sign;
        else {
            std::uint32_t mantissa = frac;
            int e = -14;
            while ((mantissa & 0x400u) == 0) { mantissa <<= 1u; --e; }
            mantissa &= 0x3ffu;
            out = sign | (std::uint32_t(e + 127) << 23u) | (mantissa << 13u);
        }
    } else if (exp == 31) {
        out = sign | f32_exp | (frac << 13u);
        if (frac) out |= 0x00400000u;
    } else {
        out = sign | (std::uint32_t(static_cast<int>(exp) - 15 + 127) << 23u) | (frac << 13u);
    }
    return std::bit_cast<float>(out);
}

std::uint16_t float_to_bfloat16_bits(float value) noexcept {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    const std::uint16_t upper = static_cast<std::uint16_t>(bits >> 16u);
    const std::uint32_t exp = bits & f32_exp;
    const std::uint32_t frac = bits & f32_frac;
    if (exp == f32_exp && frac != 0) {
        std::uint16_t payload = static_cast<std::uint16_t>(upper & 0x007fu);
        payload = static_cast<std::uint16_t>(payload | 0x0040u);
        return static_cast<std::uint16_t>((upper & 0x8000u) | 0x7f80u | payload);
    }
    const std::uint32_t lsb = (bits >> 16u) & 1u;
    return static_cast<std::uint16_t>((bits + 0x7fffu + lsb) >> 16u);
}

float bfloat16_bits_to_float(std::uint16_t bits) noexcept {
    std::uint32_t out = std::uint32_t{bits} << 16u;
    if ((bits & 0x7f80u) == 0x7f80u && (bits & 0x007fu) != 0)
        out |= 0x00400000u;
    return std::bit_cast<float>(out);
}


Result<Tensor> convert_float(TensorView source,DType target,std::size_t max_bytes){return detail::guard([&]()->Result<Tensor>{
    auto supported=[](DType value){return value==DType::f32||value==DType::f16||value==DType::bf16;};
    if(!supported(source.layout.dtype)||!supported(target))return detail::fail(ErrorCode::dtype,"Float conversion supports f32, f16 and bf16");
    if(auto r=detail::view_status(source);!r)return std::unexpected(r.error());
    // Same dtype is an owning bit-preserving copy, not a floating-point
    // round trip that can quiet a signaling NaN in half/bfloat16.
    if(source.layout.dtype==target)return pack(source,max_bytes);
    auto output=Tensor::allocate(target,source.layout.shape,max_bytes);if(!output)return std::unexpected(output.error());auto destination=output->view();
    auto count=elements(source.layout.shape);if(!count)return std::unexpected(count.error());
    for(std::size_t i=0;i<*count;++i){auto index=index_from_linear(source.layout.shape,i);auto at=locate(source.layout,index,source.storage.size());if(!at)return std::unexpected(at.error());float value=0;
        if(source.layout.dtype==DType::f32)std::memcpy(&value,source.storage.data()+*at,4);else{std::uint16_t bits;std::memcpy(&bits,source.storage.data()+*at,2);value=source.layout.dtype==DType::f16?half_bits_to_float(bits):bfloat16_bits_to_float(bits);}
        if(target==DType::f32)std::memcpy(destination.storage.data()+i*4,&value,4);else{const auto bits=target==DType::f16?float_to_half_bits(value):float_to_bfloat16_bits(value);std::memcpy(destination.storage.data()+i*2,&bits,2);}}
    return std::move(*output);
});}
}
