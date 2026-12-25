// SPDX-License-Identifier: Apache-2.0
#include <cx/core/error_cause_chain.hpp>
#include <cx/core/error_accumulation.hpp>
#include <cassert>
#include <type_traits>
#include <utility>
#include <iostream>
#define TEMP_BORROW(Name, Expression) template<class T> concept Name = requires(T&& value) { std::forward<T>(value).Expression; };
TEMP_BORROW(PathBorrow,path())
TEMP_BORROW(FieldsBorrow,fields())
TEMP_BORROW(CauseBorrow,causes())
TEMP_BORROW(AccumulatorBorrow,errors())
TEMP_BORROW(ChainBorrow,at(0))
static_assert(PathBorrow<cx::ErrorReport&> && PathBorrow<const cx::ErrorReport&>);
static_assert(!PathBorrow<cx::ErrorReport> && !PathBorrow<const cx::ErrorReport>);
static_assert(!FieldsBorrow<cx::ErrorReport> && !CauseBorrow<const cx::ErrorReport>);
static_assert(AccumulatorBorrow<cx::ErrorAccumulator&> && !AccumulatorBorrow<cx::ErrorAccumulator>);
static_assert(ChainBorrow<const cx::ErrorCauseChain&> && !ChainBorrow<cx::ErrorCauseChain>);
#undef TEMP_BORROW
int main() {
    using namespace cx;
    ErrorCauseChain chain;
    {
        ErrorReport source(Error::out_of_range(),"borrowed value","local","path");
        assert(source.add_cause(Error::overflow(),"owned inner"));
        chain=ErrorCauseChain(source);
        auto path=std::string(source.path());assert(path=="path");
        source.set_path("new path");assert(path=="path");
    }
    assert(chain.size()==2 && chain.at(1).message=="owned inner");
    ErrorAccumulator accumulator;
    assert(accumulator.add("second",Error::overflow()) && accumulator.add("first",Error::out_of_range()));
    std::string owned=accumulator.errors()[0].path;
    accumulator.clear();assert(owned=="first");
    std::cout<<"owned_causes="<<chain.size()<<" temporary_borrow_rejected=1 retained_path="<<owned<<'\n';
}
