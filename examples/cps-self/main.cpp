// SPDX-License-Identifier: Apache-2.0
#include <cx/core.hpp>
#include <cx/model.hpp>
#include <cx/tensor/ops.hpp>
#include <cx/gpui/geometry.hpp>
#include <array>
#include <iostream>
#include <string>

struct Request {
    std::string label;
    int value{};
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Request::label>("label").length(1,40),
            cx::model::field<&Request::value>("value").range(0,100));
    }
};

int main() {
    auto request=cx::model::validate_json<Request>(R"({"label":"CX😀","value":3})");
    if(!request) { std::cerr<<request.error().json()<<'\n'; return 1; }
    auto label=cx::Text::from_utf8(request->label);
    if(!label || label->code_points()!=3) return 2;
    auto values=cx::tensor::full({2,2},static_cast<float>(request->value));
    if(!values) { std::cerr<<values.error().message<<'\n'; return 3; }
    auto doubled=cx::tensor::scale(values->view(),2.0f);
    if(!doubled) return 4;
    const std::array<std::size_t,2> index{1,1};
    auto selected=cx::tensor::read_f32(doubled->view(),index);
    if(!selected || *selected!=6.0f) return 5;
    const auto visible=cx::gpui::intersect({0,0,100,80},{20,10,120,100});
    if(!cx::gpui::contains(visible,{25,15}) || cx::gpui::contains(visible,{100,15})) return 6;
    auto json=cx::model::dump_json(*request);
    if(!json) return 7;
    std::cout<<*json<<" selected="<<*selected<<" visible="<<visible.width<<'x'<<visible.height<<'\n';
    return 0;
}
