#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "scalar_matrix_storage.hpp"
#include "scalar_numeric_bounds.hpp"

namespace cx {
// Owning row-major Native scalar matrix. A default value is empty (0x0).
// Nonempty shapes have at most four rows and columns; no allocation or
// borrowed reference escapes the object. Runtime wrapper is ordinary Native.
class ScalarMatrix {
    ScalarMatrixStorage cells_;
    unsigned int rows_;
    unsigned int columns_;

    bool offset(unsigned int row,unsigned int column,unsigned int& result) const noexcept {
        if(row>=rows_||column>=columns_)return false;
        // Private invariant: 1..4 x 1..4. Checked row/column imply
        // row * columns + column <= 3 * 4 + 3 < 16, without overflow.
        unsigned int index=row*columns_+column;
        if(index>=16u)return false;
        result=index;return true;
    }
public:
    ScalarMatrix() noexcept : rows_(0u),columns_(0u) {
        for(unsigned int i=0u;i<16u;++i)cells_[i]=0;
    }
    ScalarMatrix(const ScalarMatrix&)=delete;
    ScalarMatrix& operator=(const ScalarMatrix&)=delete;
    unsigned int rows() const noexcept {return rows_;}
    unsigned int columns() const noexcept {return columns_;}
    unsigned int size() const noexcept {return rows_*columns_;}
    unsigned int capacity() const noexcept {return 16u;}

    bool reset(unsigned int rows,unsigned int columns,int initial) noexcept {
        if(!scalar_u32_in_range(rows,1u,4u)||!scalar_u32_in_range(columns,1u,4u))return false;
        // Shape bounds prove the product is 1..16; no unchecked large
        // dimension product is ever formed. Fill only the new active range.
        unsigned int count=rows*columns;
        for(unsigned int i=0u;i<count;++i)cells_[i]=initial;
        rows_=rows;columns_=columns;return true;
    }
    bool get(unsigned int row,unsigned int column,int& out) const noexcept {
        unsigned int index=0u;
        if(!offset(row,column,index))return false;
        out=cells_[index];return true;
    }
    bool set(unsigned int row,unsigned int column,int value) noexcept {
        unsigned int index=0u;
        if(!offset(row,column,index))return false;
        cells_[index]=value;return true;
    }
    // Physical row-major transpose. It commits one write per active cell
    // from a local fixed scratch permutation, then swaps the dimensions.
    // Return the actual number of committed cell writes (0 for empty).
    unsigned int transpose() noexcept {
        if(rows_==0u)return 0u;
        ScalarMatrixStorage scratch={0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
        for(unsigned int row=0u;row<rows_;++row){
            for(unsigned int column=0u;column<columns_;++column){
                // Both products are bounded by the same private 4x4 shape.
                unsigned int before=row*columns_+column;
                unsigned int after=column*rows_+row;
                scratch[after]=cells_[before];
            }
        }
        unsigned int written=0u,count=size();
        while(written<count){cells_[written]=scratch[written];++written;}
        unsigned int previous_rows=rows_;rows_=columns_;columns_=previous_rows;
        return written;
    }

    // Do not allow narrowing at the exact concrete unsigned/i32 boundary.
    template<class R,class C,class V> bool reset(R,C,V)=delete;
    template<class R,class C,class V> bool get(R,C,V&) const=delete;
    template<class R,class C,class V> bool set(R,C,V)=delete;
};
} // namespace cx

