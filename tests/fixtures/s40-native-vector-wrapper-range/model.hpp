// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <vector>
#include <string>
#include <utility>
#include <stdexcept>
struct Wrapper;
inline unsigned live=0, attempts=0, completed=0, released=0, borrowed_copies=0, owned_transfers=0;
struct Value {
    std::string text;
    bool destination=false;
    Value(const char* bytes,std::size_t count):text(bytes,count){++live;}
    Value(const Value& v):text(v.text),destination(v.destination){++live;}
    Value(Value&& v) noexcept:text(std::move(v.text)),destination(v.destination){++live;}
    explicit Value(const Wrapper&);
    ~Value() noexcept {if(destination)++released;--live;}
};
struct Wrapper {
    using value_type=Value;
    mutable Value owned;
    const Value* borrowed;
    bool fail;
    Wrapper(const char* bytes,std::size_t count,bool refuse=false):owned(bytes,count),borrowed(nullptr),fail(refuse){}
    explicit Wrapper(const Value& source):owned("",0),borrowed(&source),fail(false){}
    Wrapper(const Wrapper&)=delete;
    Wrapper(Wrapper&&)=default;
};
inline Value::Value(const Wrapper& source) {
    ++attempts;
    if(source.fail) throw std::length_error("wrapper rejected");
    if(source.borrowed) {text=source.borrowed->text;++borrowed_copies;}
    else {text=std::move(source.owned.text);++owned_transfers;}
    destination=true;++completed;++live;
}
