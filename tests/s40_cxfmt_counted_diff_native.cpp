// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_unified_diff.hpp"

using cx::fmt::detail::unified_diff_bytes;
using cx::fmt::detail::borrow_format_bytes;
using cx::fmt::detail::append_diff_decimal;
using std::string_view;
bool check(string_view before,string_view after,string_view filename,string_view expected,std::size_t& total){
    const auto got=unified_diff_bytes(before,after,filename);
    total+=got.size();
    return borrow_format_bytes(got)==expected;
}
int main(){
    std::size_t total=0;
    if(!check("same","same","a.cpp","",total))return 1;
    if(!check("","x\n","a.cpp","--- a/a.cpp\n+++ b/a.cpp\n@@ -0,0 +1,1 @@\n+x\n",total))return 2;
    if(!check("x\n","","a.cpp","--- a/a.cpp\n+++ b/a.cpp\n@@ -1,1 +0,0 @@\n-x\n",total))return 3;
    if(!check("int x=1;","int x = 1;\n","a.cpp",
        "--- a/a.cpp\n+++ b/a.cpp\n@@ -1,1 +1,1 @@\n-int x=1;\n\\ No newline at end of file\n+int x = 1;\n",total))return 4;
    if(!check("a","b","a.cpp",
        "--- a/a.cpp\n+++ b/a.cpp\n@@ -1,1 +1,1 @@\n-a\n\\ No newline at end of file\n+b\n\\ No newline at end of file\n",total))return 5;
    if(!check("a\r\nx\r\n","a\r\ny\r\n","a.cpp",
        "--- a/a.cpp\n+++ b/a.cpp\n@@ -1,2 +1,2 @@\n a\r\n-x\r\n+y\r\n",total))return 6;
    if(!check("0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\nold\n14\n15\n16\n17\n18\n",
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\nnew\n14\n15\n16\n17\n18\n","a.cpp",
        "--- a/a.cpp\n+++ b/a.cpp\n@@ -11,7 +11,7 @@\n 10\n 11\n 12\n-old\n+new\n 14\n 15\n 16\n",total))return 7;
    constexpr char counted[]="--- a/f\0\xff\n+++ b/f\0\xff\n@@ -1,1 +1,1 @@\n-a\0\xff\n+a\0\xfe\n";
    if(!check(string_view("a\0\xff\n",4),string_view("a\0\xfe\n",4),string_view("f\0\xff",3),
        string_view(counted,sizeof(counted)-1),total))return 8;
    if(total!=452)return 9;
    static_assert(sizeof(std::size_t)==8);
    std::string number;
    append_diff_decimal(number,0);number.push_back(',');
    append_diff_decimal(number,(std::numeric_limits<std::size_t>::max)());
    if(borrow_format_bytes(number)!="0,18446744073709551615")return 10;
    return 42;
}
