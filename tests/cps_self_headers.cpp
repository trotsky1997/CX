// SPDX-License-Identifier: Apache-2.0
// Future installed-header/library API unit. Source only; not built or run here.
#include <cx/core.hpp>
#include <cx/model.hpp>
#include <cx/tensor/tensor.hpp>
#include <cx/gpui/geometry.hpp>
#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
namespace {
void require(bool value,const char* reason) { if(!value) throw std::runtime_error(reason); }
struct Item {
    std::string name;
    int count{};
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Item::name>("name").length(1,10),
            cx::model::field<&Item::count>("count").range(0,4));
    }
};
}
int main() {
    try {
        require(!cx::Text::from_utf8(std::string_view("\xff",1)),"Core Text rejects the actual invalid UTF-8 input");
        const auto model=cx::model::validate_json<Item>(R"({"name":"","count":-1})");
        require(!model && model.error().errors.size()==2,"Model explicit field rules return both actual field failures");
        const auto clipped=cx::gpui::intersect({0,0,10,10},{20,20,5,5});
        require(cx::gpui::empty(clipped) && !cx::gpui::contains(clipped,{0,0}),"GPUI geometry keeps disjoint core rectangles empty");
        const std::array<std::byte,3> bytes{};
        const auto tensor=cx::tensor::Tensor::from_bytes(cx::tensor::DType::f32,{1},bytes);
        require(!tensor && tensor.error().code==cx::tensor::ErrorCode::invalid_data,
            "Tensor installed implementation rejects a buffer whose bytes do not match the actual F32 shape");
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
