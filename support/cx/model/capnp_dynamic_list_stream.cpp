// SPDX-License-Identifier: Apache-2.0
#include "capnp_dynamic_list_stream.hpp"
#include <algorithm>
#include <limits>
#include <utility>
namespace cx::model::capnp::dynamic {
namespace {
using W=schema::WireType;
[[noreturn]] void invalid(std::string reason){throw std::runtime_error(std::move(reason));}
template<class T>T take(impl::Result<T> value){if(!value)invalid(std::string(value.error().message));return std::move(*value);}
const schema::StructureLayout* structure(const schema::LayoutDocument& layout,std::string_view name){
    const schema::StructureLayout* found=nullptr;
    for(const auto& item:layout.structures)if(item.name==name){if(found)invalid("ambiguous list cursor structure");found=&item;}
    if(!found)invalid("unknown list cursor structure");return found;
}
std::size_t depth_limit(std::size_t prefix,std::size_t depth){
    return depth>std::numeric_limits<std::size_t>::max()-prefix?std::numeric_limits<std::size_t>::max():prefix+depth;
}
}
struct DynamicListStream::State {
    std::vector<std::byte> bytes;
    std::shared_ptr<const schema::LayoutDocument> layout;
    std::string root;
    std::vector<PathElement> path;
    Options options;
    ListStreamLimits limits;
    schema::ResolvedType element;
    const schema::DefaultValue* default_list=nullptr;
    std::size_t index=0,count=0,inline_words=0;
    std::uint64_t path_words=0;
    ::cx::Bytes view()const{return bytes;}
    State(::cx::Bytes message,std::shared_ptr<const schema::LayoutDocument> schema,
        std::string name,std::span<const ListPathStep> steps,Options opts,ListStreamLimits bounds)
        :layout(std::move(schema)),root(std::move(name)),options(opts),limits(bounds){
        if(!layout)invalid("null list cursor schema");
        if(message.size()>options.wire.max_message_bytes)invalid("list cursor message limit exceeded");
        if(steps.empty()||steps.size()>std::min(options.max_depth,options.wire.max_depth))invalid("invalid list cursor path depth");
        bytes.assign(message.begin(),message.end());
        auto reader=take(impl::Reader::parse(view(),options.wire));
        auto* record_type=structure(*layout,root);
        std::optional<impl::StructReader> record=take(reader.root().as_struct());
        std::optional<impl::ListReader> list;
        const schema::ResolvedType* list_type=nullptr;
        for(std::size_t i=0;i<steps.size();++i){
            const bool last=i+1==steps.size();
            const schema::ResolvedType* type=nullptr;
            const schema::DefaultValue* defaults=nullptr;
            impl::PointerReader pointer;
            path.push_back(steps[i].path);
            if(const auto* field_name=std::get_if<std::string>(&steps[i].path)){
                if(!record||!record_type)invalid("list cursor field requires a structure");
                auto field=std::find_if(record_type->fields.begin(),record_type->fields.end(),[&](const auto& f){return f.name==*field_name;});
                if(field==record_type->fields.end())invalid("unknown list cursor field");
                if(field->storage!=schema::FieldStorage::pointer||field->pointer_index!=steps[i].pointer_slot)
                    invalid("list cursor pointer slot disagrees with compiled schema");
                if(field->discriminant){
                    if(!record_type->discriminant_bit_offset)invalid("list cursor union lacks discriminator");
                    auto tag=take(record->scalar<std::uint16_t>(*record_type->discriminant_bit_offset));
                    if(tag!=*field->discriminant)invalid("list cursor union arm is inactive");
                }
                type=&field->type;defaults=&field->default_value;pointer=record->pointer(field->pointer_index);
            }else{
                if(!list||!list_type||list_type->arguments.size()!=1)invalid("list cursor index requires a declared list");
                const auto selected=std::get<std::size_t>(steps[i].path);
                if(selected>=list->size())invalid("list cursor path index outside list");
                type=&list_type->arguments.front();
                if(type->kind==W::structure){
                    if(last)invalid("selected cursor path must end at a list");
                    record=take(list->structure(selected));record_type=structure(*layout,type->declaration);list.reset();continue;
                }
                if(!type->is_pointer())invalid("cannot descend through a scalar list element");
                pointer=take(list->pointer(selected));
            }
            if(last){
                if(type->kind!=W::list||type->arguments.size()!=1)invalid("selected schema field is not a list");
                element=type->arguments.front();
                if(pointer.is_null()){
                    if(defaults&&defaults->explicit_value){default_list=defaults;count=defaults->elements.size();}
                    if(count>options.wire.max_list_elements||count>options.max_values)invalid("default list count exceeds limits");
                    return;
                }
                auto selected=take(pointer.as_list());
                if(selected.size()>std::numeric_limits<std::size_t>::max())invalid("list size exceeds host range");
                count=static_cast<std::size_t>(selected.size());
                if(selected.element_size()==impl::ElementSize::composite){
                    auto sections=selected.structure_layout();inline_words=std::size_t(sections.data_words)+sections.pointer_count;
                }else if(selected.element_size()!=impl::ElementSize::empty)inline_words=1;
                path_words=options.wire.traversal_words-reader.remaining_traversal_words();
                return;
            }
            if(pointer.is_null())invalid("cannot descend through a null list cursor path");
            if(type->kind==W::structure){record=take(pointer.as_struct());record_type=structure(*layout,type->declaration);list.reset();}
            else if(type->kind==W::list){list=take(pointer.as_list());list_type=type;record.reset();record_type=nullptr;}
            else invalid("list cursor path requires structure or list descendants");
        }
    }
};
DynamicListStream::DynamicListStream(::cx::Bytes message,std::shared_ptr<const schema::LayoutDocument> layout,
    std::string root,std::span<const ListPathStep> path,Options options,ListStreamLimits limits)
    :state_(std::make_unique<State>(message,std::move(layout),std::move(root),path,options,limits)){}
DynamicListStream::~DynamicListStream()=default;
DynamicListStream::DynamicListStream(DynamicListStream&&) noexcept=default;
DynamicListStream& DynamicListStream::operator=(DynamicListStream&&) noexcept=default;
std::size_t DynamicListStream::position()const noexcept{return state_?state_->index:0;}
std::size_t DynamicListStream::size()const noexcept{return state_?state_->count:0;}
std::optional<Result<::cx::json::value>> DynamicListStream::next(std::stop_token stop){
    if(stop.stop_requested())throw ListStreamCancelled();
    if(!state_||state_->index==state_->count)return std::nullopt;
    auto& state=*state_;
    auto options=state.options;
    const auto depth=depth_limit(state.path.size()+1,state.limits.max_depth);
    options.max_depth=std::min(options.max_depth,depth);
    options.wire.max_depth=std::min(options.wire.max_depth,depth);
    Result<::cx::json::value> decoded=std::unexpected(Error{ErrorCode::limit,"$","List element word budget exceeded"});
    if(state.default_list){
        options.max_depth=std::min(state.options.max_depth,state.limits.max_depth);
        options.wire.max_depth=std::min(state.options.wire.max_depth,state.limits.max_depth);
        decoded=detail::decode_default(state.element,state.default_list->elements[state.index],*state.layout,options);
    }else if(state.inline_words<=state.limits.max_element_words){
        const auto extra=state.limits.max_element_words-state.inline_words;
        const auto budget=extra>std::numeric_limits<std::uint64_t>::max()-state.path_words?
            std::numeric_limits<std::uint64_t>::max():state.path_words+extra;
        options.wire.traversal_words=std::min(options.wire.traversal_words,budget);
        state.path.emplace_back(state.index);
        try{decoded=decode_path(state.view(),*state.layout,state.root,state.path,options);state.path.pop_back();}
        catch(...){state.path.pop_back();throw;}
    }
    if(stop.stop_requested())throw ListStreamCancelled();
    ++state.index;
    return std::optional<Result<::cx::json::value>>{std::move(decoded)};
}
} // namespace cx::model::capnp::dynamic
