// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_ascii.hpp"
int main() {
    using namespace cx::fmt::detail;
    unsigned spaces=0, lowers=0, uppers=0, digits=0, alphas=0, alnums=0, folds=0;
    for(unsigned i=0;i<256u;++i) {
        const auto c=static_cast<unsigned char>(i);
        const bool space=i==9u||i==10u||i==11u||i==12u||i==13u||i==32u;
        const bool lower=i>=97u&&i<=122u;
        const bool upper=i>=65u&&i<=90u;
        const bool digit=i>=48u&&i<=57u;
        const auto folded=static_cast<unsigned char>(upper?i+32u:i);
        if(formatter_ascii_space(c)!=space||formatter_ascii_lower(c)!=lower||
           formatter_ascii_upper(c)!=upper||formatter_ascii_digit(c)!=digit||
           formatter_ascii_alpha(c)!=(lower||upper)||formatter_ascii_alnum(c)!=(lower||upper||digit)||
           formatter_ascii_fold_lower(c)!=folded)return 1;
        if(space)++spaces;
        if(lower)++lowers;
        if(upper)++uppers;
        if(digit)++digits;
        if(formatter_ascii_alpha(c))++alphas;
        if(formatter_ascii_alnum(c))++alnums;
        if(formatter_ascii_fold_lower(c)!=c)++folds;
    }
    if(spaces!=6||lowers!=26||uppers!=26||digits!=10||alphas!=52||alnums!=62||folds!=26)return 2;
    if(formatter_ascii_space(0)||formatter_ascii_alpha(255)||formatter_ascii_alnum(128)||
       formatter_ascii_fold_lower(255)!=255||formatter_ascii_fold_lower(0)!=0)return 3;
    return 42;
}
