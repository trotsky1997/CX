#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "model_arena.hpp"
#include <cx/core/bounded_utf8.hpp>

namespace cx {
enum class SchemaStatus {
    valid, invalid_schema, invalid_model, type_mismatch, integer_required,
    integer_range, string_length, array_length, missing_field, unknown_field,
    depth_exceeded, budget_exceeded
};
struct SchemaValidationResult {
    SchemaStatus status=SchemaStatus::valid;
    int node=-1,rule=-1,parent=-1,ordinal=-1,depth=-1;
    ByteBuffer key;
    bool has_expected=false,has_actual=false;
    ModelKind expected=ModelKind::null_value,actual=ModelKind::null_value;
    unsigned int node_checks=0,integer_checks=0,string_checks=0,container_checks=0;
    unsigned int child_probes=0,child_edges=0,key_reads=0,field_checks=0,key_byte_checks=0,required_checks=0;
    unsigned int work_steps=0,max_depth_reached=0;
    [[nodiscard]] bool valid() const noexcept{return status==SchemaStatus::valid;}
};

namespace schema_detail {class Validator;}

// Bounded typed schema graph, constructed bottom-up. Child rule IDs are
// strictly smaller than their containing array/object rule. This admits
// shared rules but no cycles, recursion or unresolved references.
class Schema {
    struct Rule {
        ModelKind kind=ModelKind::null_value;
        bool integer=false;
        int minimum=0,maximum=0,child=-1,first=-1,last=-1;
    };
    struct Field {
        ByteBuffer key;
        int rule=-1,next=-1;
        bool required=false;
    };
    Rule rules_[32]{};
    Field fields_[64]{};
    int rule_count_=0,field_count_=0;
    friend class schema_detail::Validator;

    int add(ModelKind kind,bool integral,int minimum,int maximum,int child=-1) noexcept{
        if(rule_count_==32)return -1;
        const int id=rule_count_++;
        Rule& rule=rules_[id];rule.kind=kind;rule.integer=integral;
        rule.minimum=minimum;rule.maximum=maximum;rule.child=child;
        return id;
    }
    static bool equal_key(const ByteBuffer& a,const ByteBuffer& b) noexcept{
        if(a.size()!=b.size())return false;
        for(int i=0;i<a.size();++i){
            unsigned int x=0,y=0;
            if(!a.try_read(i,x)||!b.try_read(i,y)||x!=y)return false;
        }
        return true;
    }
public:
    [[nodiscard]] int rule_count() const noexcept{return rule_count_;}
    [[nodiscard]] int field_count() const noexcept{return field_count_;}
    [[nodiscard]] int add_null() noexcept{return add(ModelKind::null_value,false,0,0);}
    [[nodiscard]] int add_bool() noexcept{return add(ModelKind::boolean,false,0,0);}
    [[nodiscard]] int add_number() noexcept{return add(ModelKind::number,false,0,0);}
    [[nodiscard]] int add_integer(int minimum,int maximum) noexcept{
        if(minimum>maximum)return -1;
        return add(ModelKind::number,true,minimum,maximum);
    }
    // Explicit UTF-8 byte length, not JSON Schema character-count minLength.
    [[nodiscard]] int add_string_bytes(int minimum,int maximum) noexcept{
        if(minimum<0||minimum>maximum||maximum>64)return -1;
        return add(ModelKind::string,false,minimum,maximum);
    }
    [[nodiscard]] int add_array(int item_rule,int minimum,int maximum) noexcept{
        if(item_rule<0||item_rule>=rule_count_||minimum<0||minimum>maximum||maximum>64)return -1;
        return add(ModelKind::array,false,minimum,maximum,item_rule);
    }
    [[nodiscard]] int add_object() noexcept{return add(ModelKind::object,false,0,0);}
    // Unknown fields are always rejected. Duplicate field rules and a child
    // rule not yet defined/lower than its parent leave the schema unchanged.
    [[nodiscard]] bool add_field(int object,const ByteBuffer& key,int child,bool required) noexcept{
        if(object<0||object>=rule_count_||child<0||child>=object||field_count_==64||
           rules_[object].kind!=ModelKind::object)return false;
        if(!validate_utf8(key).valid())return false;
        Rule& rule=rules_[object];
        for(int i=rule.first;i>=0;i=fields_[i].next)if(equal_key(fields_[i].key,key))return false;
        const int id=field_count_++;
        Field& field=fields_[id];field.key=key;field.rule=child;field.required=required;
        if(rule.last<0)rule.first=id;else fields_[rule.last].next=id;
        rule.last=id;return true;
    }
};

namespace schema_detail {
class Validator {
    struct Pending {
        ModelHandle handle;
        int rule,parent,ordinal,depth,field;
    };
    const ModelArena& model_;
    const Schema& schema_;
    SchemaValidationResult& result_;
    int max_depth_;
    unsigned int budget_;
    Pending queue_[64];
    int head_=0,tail_=0;
    bool seen_[64]{};
    int matched_[64]{};

    bool charge(unsigned int& count) noexcept{
        if(result_.work_steps>=budget_)return false;
        ++result_.work_steps;++count;return true;
    }
    bool fail(SchemaStatus status,const Pending& pending) noexcept{
        result_.status=status;result_.node=pending.handle.valid()?static_cast<int>(pending.handle.index()):-1;
        result_.rule=pending.rule;result_.parent=pending.parent;result_.ordinal=pending.ordinal;result_.depth=pending.depth;
        if(pending.field>=0)result_.key=schema_.fields_[pending.field].key;
        if(pending.rule>=0&&pending.rule<schema_.rule_count_){
            result_.has_expected=true;result_.expected=schema_.rules_[pending.rule].kind;
        }
        return false;
    }
    bool checked_failure(SchemaStatus status,const Pending& pending,ModelKind actual) noexcept{
        fail(status,pending);result_.actual=actual;result_.has_actual=true;return false;
    }
    bool expired(const Pending& pending) noexcept{return fail(SchemaStatus::budget_exceeded,pending);}
    bool valid_handle(ModelHandle handle) const noexcept{return handle.valid()&&handle.index()>=0&&handle.index()<64;}
    bool enqueue(const Pending& pending,bool child) noexcept{
        if(child&&!charge(result_.child_edges))return expired(pending);
        if(!valid_handle(pending.handle)||tail_==64)return fail(SchemaStatus::invalid_model,pending);
        const int index=static_cast<int>(pending.handle.index());
        if(seen_[index])return fail(SchemaStatus::invalid_model,pending);
        seen_[index]=true;queue_[tail_++]=pending;return true;
    }
    // Compare actual key octets once per candidate. No uncharged string
    // reparse, no hidden hash or lookup outside the bounded schema.
    bool match_key(const ByteBuffer& a,const ByteBuffer& b,bool& equal,const Pending& pending) noexcept{
        equal=false;
        if(a.size()!=b.size())return true;
        for(int i=0;i<a.size();++i){
            if(!charge(result_.key_byte_checks))return expired(pending);
            unsigned int x=0,y=0;
            if(!a.try_read(i,x)||!b.try_read(i,y))return fail(SchemaStatus::invalid_model,pending);
            if(x!=y)return true;
        }
        equal=true;return true;
    }
    bool children(const Pending& pending,int count,const Schema::Rule& rule) noexcept{
        const int parent=static_cast<int>(pending.handle.index());
        const bool object=rule.kind==ModelKind::object;
        const int generation=static_cast<int>(result_.node_checks); // unique checked parent
        ModelHandle child;
        for(int i=0;i<count;++i){
            if(!charge(result_.child_probes))return expired(pending);
            ModelStatus status;
            if(i==0)status=model_.first_child(pending.handle,child);
            else{
                ModelHandle next;
                status=model_.next_sibling(child,next);
                if(status==ModelStatus::ok)child=next;
            }
            if(status!=ModelStatus::ok)return fail(SchemaStatus::invalid_model,pending);
            Pending next{child,rule.child,parent,i,pending.depth+1,-1};
            if(object){
                ByteBuffer actual_key;
                if(!charge(result_.key_reads))return expired(next);
                if(model_.key(child,actual_key)!=ModelStatus::ok)return fail(SchemaStatus::invalid_model,next);
                int found=-1;
                for(int f=rule.first;f>=0;f=schema_.fields_[f].next){
                    if(!charge(result_.field_checks))return expired(next);
                    bool equal=false;
                    if(!match_key(actual_key,schema_.fields_[f].key,equal,next))return false;
                    if(equal){found=f;break;}
                }
                if(found<0){
                    fail(SchemaStatus::unknown_field,next);result_.key=actual_key;return false;
                }
                if(matched_[found]==generation)return fail(SchemaStatus::invalid_model,next);
                matched_[found]=generation;next.rule=schema_.fields_[found].rule;next.field=found;
            }
            if(!enqueue(next,true))return false;
        }
        if(object){
            for(int f=rule.first;f>=0;f=schema_.fields_[f].next){
                if(!charge(result_.required_checks))return expired(pending);
                const Schema::Field& field=schema_.fields_[f];
                if(field.required&&matched_[f]!=generation){
                    // There is no actual missing child identity. Keep the
                    // real parent and the requested schema key.
                    Pending absent{ModelHandle{},field.rule,parent,-1,pending.depth+1,f};
                    return fail(SchemaStatus::missing_field,absent);
                }
            }
        }
        return true;
    }
    bool check(const Pending& pending) noexcept{
        if(static_cast<unsigned int>(pending.depth)>result_.max_depth_reached)
            result_.max_depth_reached=static_cast<unsigned int>(pending.depth);
        if(pending.depth>max_depth_)return fail(SchemaStatus::depth_exceeded,pending);
        if(pending.rule<0||pending.rule>=schema_.rule_count_)return fail(SchemaStatus::invalid_schema,pending);
        const Schema::Rule& rule=schema_.rules_[pending.rule];
        ModelKind actual;
        if(!charge(result_.node_checks))return expired(pending);
        if(model_.kind(pending.handle,actual)!=ModelStatus::ok)return fail(SchemaStatus::invalid_model,pending);
        if(actual!=rule.kind){
            fail(SchemaStatus::type_mismatch,pending);result_.actual=actual;result_.has_actual=true;return false;
        }
        if(rule.kind==ModelKind::number&&rule.integer){
            int value=0;
            if(!charge(result_.integer_checks))return expired(pending);
            // Reuse the model's actual exact numeric conversion, including
            // decimal/exponent normalization. No float or lexeme reparse.
            ModelStatus status=model_.integer(pending.handle,value);
            if(status==ModelStatus::type_mismatch)return checked_failure(SchemaStatus::integer_required,pending,actual);
            if(status==ModelStatus::out_of_range)return checked_failure(SchemaStatus::integer_range,pending,actual);
            if(status!=ModelStatus::ok)return fail(SchemaStatus::invalid_model,pending);
            if(value<rule.minimum||value>rule.maximum)return checked_failure(SchemaStatus::integer_range,pending,actual);
        }else if(rule.kind==ModelKind::string){
            ByteBuffer value;
            if(!charge(result_.string_checks))return expired(pending);
            if(model_.string(pending.handle,value)!=ModelStatus::ok)return fail(SchemaStatus::invalid_model,pending);
            if(value.size()<rule.minimum||value.size()>rule.maximum)return checked_failure(SchemaStatus::string_length,pending,actual);
        }else if(rule.kind==ModelKind::array||rule.kind==ModelKind::object){
            int count=0;
            if(!charge(result_.container_checks))return expired(pending);
            if(model_.size(pending.handle,count)!=ModelStatus::ok||count<0||count>64)
                return fail(SchemaStatus::invalid_model,pending);
            if(rule.kind==ModelKind::array&&(count<rule.minimum||count>rule.maximum))
                return checked_failure(SchemaStatus::array_length,pending,actual);
            return children(pending,count,rule);
        }
        return true;
    }
public:
    Validator(const ModelArena& model,const Schema& schema,SchemaValidationResult& result,
        int max_depth,unsigned int budget) noexcept:model_(model),schema_(schema),result_(result),
        max_depth_(max_depth),budget_(budget>65536u?65536u:budget){}
    SchemaStatus run(int root_rule) noexcept{
        Pending initial{ModelHandle{},root_rule,-1,-1,0,-1};
        if(root_rule<0||root_rule>=schema_.rule_count_||max_depth_<0||max_depth_>16){
            fail(SchemaStatus::invalid_schema,initial);return result_.status;
        }
        if(model_.root(initial.handle)!=ModelStatus::ok){
            fail(SchemaStatus::invalid_model,initial);return result_.status;
        }
        if(!enqueue(initial,false))return result_.status;
        while(head_<tail_)if(!check(queue_[head_++]))return result_.status;
        return SchemaStatus::valid;
    }
};
} // namespace schema_detail

// Rooted typed validation, bounded iterative breadth-first work. Every
// charged operation corresponds to one reported check/probe/comparison;
// work is capped and exhaustion never masquerades as a valid instance.
// Model conversion and owned reads are each bounded by ModelArena's
// actual fixed extent; this does not claim a full JSON Schema vocabulary.
[[nodiscard]] inline SchemaStatus validate_schema(const ModelArena& model,const Schema& schema,
    int root_rule,SchemaValidationResult& result,int max_depth=16,unsigned int budget=65536u) noexcept{
    result=SchemaValidationResult{};
    schema_detail::Validator validator(model,schema,result,max_depth,budget);
    return validator.run(root_rule);
}
} // namespace cx
