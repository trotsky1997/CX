// SPDX-License-Identifier: Apache-2.0
#include "capnp_data_binding.hpp"
#include <charconv>
#include <cmath>
#include <type_traits>
#include <utility>

namespace cx::gpui {
namespace dynamic = cx::model::capnp::dynamic;
namespace {
using Error = CapnpDataBinding::Error;
using Code = CapnpDataBinding::ErrorCode;
std::string display(const cx::json::value& value) {
    return value.is<std::string>() ? value.as<std::string>() : cx::json::stringify(value);
}
bool scalar(const cx::json::value& value) {
    return value.is<std::string>() || value.is<bool>() || value.is<std::int64_t>() ||
           value.is<std::uint64_t>() || value.is<double>();
}
std::string field_path_text(std::string_view root,const std::vector<CapnpDataBinding::PathElement>& path) {
    std::string result(root);
    for(const auto& item:path) {
        if(const auto* field=std::get_if<std::string>(&item)) result+="."+*field;
        else result+="["+std::to_string(std::get<std::size_t>(item))+"]";
    }
    return result;
}
template<class T>
std::expected<cx::json::value,Error> number(std::string_view text,const std::string& path) {
    T result{};
    const auto parsed=std::from_chars(text.data(),text.data()+text.size(),result);
    if(parsed.ec!=std::errc{} || parsed.ptr!=text.data()+text.size())
        return std::unexpected(Error{Code::invalid_text,path,"Expected a complete number in range"});
    if constexpr(std::is_floating_point_v<T>)
        if(!std::isfinite(result))
            return std::unexpected(Error{Code::invalid_text,path,"Expected a finite number"});
    return cx::json::value(result);
}
}
struct CapnpDataBinding::Owner {
    cx::Buffer bytes;
    cx::model::capnp::schema::LayoutDocument layout;
    std::string root,path_text;
    std::vector<PathElement> path;
    State<std::string> state{std::string{}};
    std::optional<Error> error;
    Owner(cx::Bytes input,cx::model::capnp::schema::LayoutDocument schema,
          std::string type,std::vector<PathElement> selected)
        :bytes(cx::Buffer::copy(input)),layout(std::move(schema)),root(std::move(type)),
         path_text(field_path_text(root,selected)),path(std::move(selected)) {
        if(path.empty()) {
            error=Error{Code::disconnected,path_text,"A field or list element path is required"}; return;
        }
        auto value=dynamic::decode_path(bytes.bytes(),layout,root,path);
        if(!value) error=Error{Code::path_not_found,path_text,value.error().message};
        else if(!scalar(*value))
            error=Error{Code::unsupported_field_type,path_text,"Select a non-null scalar field"};
        else state.set(display(*value));
    }
};
CapnpDataBinding::CapnpDataBinding(cx::Bytes message,
    cx::model::capnp::schema::LayoutDocument layout,std::string root,std::vector<PathElement> path)
    :owner_(std::make_shared<Owner>(message,std::move(layout),std::move(root),std::move(path))) {}
State<std::string>& CapnpDataBinding::state() noexcept { return owner_->state; }
const State<std::string>& CapnpDataBinding::state() const noexcept { return owner_->state; }
cx::Bytes CapnpDataBinding::message() const noexcept { return owner_->bytes.bytes(); }
const std::string& CapnpDataBinding::root_name() const noexcept { return owner_->root; }
const std::vector<CapnpDataBinding::PathElement>& CapnpDataBinding::field_path() const noexcept { return owner_->path; }
std::string CapnpDataBinding::path_string() const { return owner_->path_text; }
const std::optional<CapnpDataBinding::Error>& CapnpDataBinding::initial_error() const noexcept { return owner_->error; }

std::expected<std::string,Error> CapnpDataBinding::patch(Owner& owner,std::string_view text) {
    if(owner.error) return std::unexpected(*owner.error);
    if(text.size()>64*1024)
        return std::unexpected(Error{Code::invalid_text,owner.path_text,"Field text exceeds 64 KiB"});
    auto current=dynamic::decode_path(owner.bytes.bytes(),owner.layout,owner.root,owner.path);
    if(!current) return std::unexpected(Error{Code::path_not_found,owner.path_text,current.error().message});
    std::expected<cx::json::value,Error> value=std::unexpected(
        Error{Code::unsupported_field_type,owner.path_text,"Select a non-null scalar field"});
    if(current->is<std::string>()) value=cx::json::value(std::string(text));
    else if(current->is<bool>()) {
        if(text=="true" || text=="false") value=cx::json::value(text=="true");
        else return std::unexpected(Error{Code::invalid_text,owner.path_text,"Expected true or false"});
    } else if(current->is<std::int64_t>()) value=number<std::int64_t>(text,owner.path_text);
    else if(current->is<std::uint64_t>()) value=number<std::uint64_t>(text,owner.path_text);
    else if(current->is<double>()) value=number<double>(text,owner.path_text);
    if(!value) return std::unexpected(value.error());
    auto updated=dynamic::patch(owner.bytes.bytes(),owner.layout,owner.root,owner.path,*value);
    if(!updated)
        return std::unexpected(Error{Code::dynamic_model_error,owner.path_text,updated.error().message});
    auto canonical=dynamic::decode_path(updated->bytes(),owner.layout,owner.root,owner.path);
    if(!canonical)
        return std::unexpected(Error{Code::dynamic_model_error,owner.path_text,canonical.error().message});
    auto result=display(*canonical);
    owner.bytes=std::move(*updated);
    return result;
}
CapnpDataBinding::Result CapnpDataBinding::edit(std::string_view text) {
    auto result=patch(*owner_,text);
    if(!result) return std::unexpected(result.error());
    owner_->state.set(std::move(*result)); return {};
}
ModelBinding<std::string> CapnpDataBinding::binding() {
    auto owner=owner_;
    return ModelBinding<std::string>(owner->state,
        [owner](std::string_view text)->ModelBinding<std::string>::DecodeResult {
            auto result=patch(*owner,text);
            if(!result) return std::unexpected(result.error().path+": "+result.error().message);
            return std::move(*result);
        },
        [](const std::string& value)->ModelBinding<std::string>::EncodeResult { return value; },owner);
}
}
