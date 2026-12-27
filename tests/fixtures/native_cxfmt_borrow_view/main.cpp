// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_owned_view.hpp"
using cx::fmt::detail::borrow_format_bytes;
int main(){
    const std::string empty;
    const auto nil=borrow_format_bytes(empty);
    if(nil.data()!=empty.data()||nil.size()!=0||!nil.empty())return 1;
    const char bytes[5]={'a','\0',static_cast<char>(255),'\r','\n'};
    std::string owner(bytes,5);
    {
        const std::string& readonly=owner;
        const auto view=borrow_format_bytes(readonly);
        if(view.data()!=owner.data()||view.size()!=owner.size()||view.size()!=5||
           view[0]!='a'||view[1]!=0||view[2]!=static_cast<char>(255)||
           view[3]!='\r'||view[4]!='\n')return 2;
        if(view.data()==bytes||view.find_last_of("\r\n")!=4)return 3;
    } // Do not retain a view over any mutation.
    owner[0]='b';
    owner.append(" \t",2);
    {
        // Real fresh borrow of the current owner (including possibly
        // reallocated storage), just as after format_declaration.
        const auto fresh=borrow_format_bytes(owner);
        if(fresh.data()!=owner.data()||fresh.size()!=7||fresh[0]!='b'||
           fresh[1]!=0||fresh[2]!=static_cast<char>(255)||
           fresh.find_last_of("\r\n")!=4)return 4;
        const auto tail=fresh.substr(5);
        if(tail.data()!=owner.data()+5||tail.size()!=2||
           tail.find_first_not_of(" \t")!=std::string_view::npos)return 5;
    }
    const std::string immutable("xyz",3);
    const auto last=borrow_format_bytes(immutable);
    if(last.data()!=immutable.data()||last.size()!=3||last[2]!='z')return 6;
    return 42;
}
