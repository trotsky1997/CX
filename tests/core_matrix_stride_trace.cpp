// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cassert>
#include <cstdio>
#include <span>
#include <limits>
#if defined(CX_TEST_IMPORT_CORE)
import cx.core;
#else
#include <cx/core.hpp>
#endif
int main() {
    // Independent physical address model for padding, transposition, composing
    // non-unit steps and zero-stride broadcast memory.
    unsigned examined=0,accepted=0;
    constexpr std::size_t R=5,C=4,P=7;
    std::array<int,35> values{};
    auto matrix=cx::BoundedMatrixView<int>::make(values,R,C,P,1);assert(matrix);
    for(std::size_t row=0;row<=R;++row)
      for(std::size_t col=0;col<=C;++col)
        for(std::size_t nr=0;nr<=R;++nr)
          for(std::size_t nc=0;nc<=C;++nc)
            for(std::size_t rs=1;rs<=3;++rs)
              for(std::size_t cs=1;cs<=3;++cs){
                bool valid=row<=R&&col<=C;
                for(std::size_t i=0;i<nr;++i)if(row+i*rs>=R)valid=false;
                for(std::size_t j=0;j<nc;++j)if(col+j*cs>=C)valid=false;
                auto sub=matrix->subview(row,col,nr,nc,rs,cs);++examined;
                assert(bool(sub)==valid);
                if(!sub)continue;
                ++accepted;
                assert(sub->rows()==nr&&sub->columns()==nc);
                auto trans=sub->transposed();
                for(std::size_t i=0;i<nr;++i)
                    for(std::size_t j=0;j<nc;++j){
                        auto expected=values.data()+(row+i*rs)*P+(col+j*cs);
                        assert(&sub->at(i,j)->get()==expected);
                        assert(&trans.at(j,i)->get()==expected);
                    }
              }
    auto sub=matrix->subview(0,1,3,2,2,2);assert(sub);
    auto child=sub->subview(0,0,2,2,2,1);assert(child);
    for(std::size_t i=0;i<2;++i)for(std::size_t j=0;j<2;++j)
        child->at(i,j)->get()=9;
    unsigned touched=0;
    for(std::size_t n=0;n<values.size();++n){
        bool expected=(n==1||n==3||n==29||n==31);
        assert((values[n]==9)==expected);if(expected)++touched;
    }
    auto broadcast=cx::BoundedMatrixView<int>::make(values,4,4,0,0);assert(broadcast);
    auto pick=broadcast->subview(1,1,2,2,2,2);assert(pick);
    pick->at(1,1)->get()=123;
    assert(values.front()==123&&broadcast->at(0,0)->get()==123);
    std::printf("matrix stride trace: cases=%u accepted=%u touched=%u broadcast=1\n",examined,accepted,touched);
}
