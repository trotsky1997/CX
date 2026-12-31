// SPDX-License-Identifier: Apache-2.0
#include <iterator>
int main(int count,char**){int cells[4]={1,2,3,4};int* cursor=cells;std::advance(cursor,count);return *cursor;}
