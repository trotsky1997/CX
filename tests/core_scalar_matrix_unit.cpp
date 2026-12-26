// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_matrix.hpp>
int scalar_matrix_unit(){
    cx::ScalarMatrix m;
    int value=-1;
    if(m.capacity()!=16u||m.size()!=0u||m.rows()!=0u||m.columns()!=0u)return 1;
    if(m.get(0u,0u,value)||value!=-1||m.set(0u,0u,1)||m.transpose()!=0u)return 2;
    if(!m.reset(2u,3u,7)||m.rows()!=2u||m.columns()!=3u||m.size()!=6u)return 3;
    if(!m.set(0u,0u,19)||!m.set(1u,2u,23))return 4;
    if(m.reset(0u,3u,99)||m.reset(5u,1u,99)||m.reset(1u,4294967295u,99))return 5;
    if(m.rows()!=2u||m.columns()!=3u||m.size()!=6u)return 6;
    if(!m.get(0u,0u,value)||value!=19)return 7;
    if(!m.get(1u,2u,value)||value!=23)return 8;
    if(m.get(2u,0u,value)||value!=23||m.get(0u,3u,value)||value!=23)return 9;
    if(m.set(4294967295u,0u,0)||m.set(0u,4294967295u,0))return 10;
    if(m.transpose()!=6u||m.rows()!=3u||m.columns()!=2u||m.size()!=6u)return 11;
    if(!m.get(0u,0u,value)||value!=19||!m.get(2u,1u,value)||value!=23)return 12;
    if(!m.get(1u,1u,value)||value!=7)return 13;
    if(m.transpose()!=6u||m.rows()!=2u||m.columns()!=3u||!m.get(1u,2u,value)||value!=23)return 14;
    if(!m.reset(4u,4u,42)||m.size()!=16u||!m.get(3u,3u,value)||value!=42)return 15;
    if(!m.reset(1u,1u,9)||m.get(0u,1u,value)||value!=42||!m.get(0u,0u,value)||value!=9)return 16;
    return 0;
}

