// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_matrix_storage.hpp>
int main(){
    cx::ScalarMatrixStorage cells={0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    cells[0]=19;
    cells[15]=23;
    if(cells[0]!=19)return 1;
    if(cells[15]!=23)return 2;
    if(cells[7]!=0)return 3;
    return 42;
}

