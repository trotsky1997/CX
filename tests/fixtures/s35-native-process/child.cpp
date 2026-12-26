// SPDX-License-Identifier: Apache-2.0
#include <cxc/system.h>

static bool same(const char* a,const char* b) noexcept {
    if (!a || !b) return false;
    int i=0;
    while (a[i] && b[i]) {
        if (a[i]!=b[i]) return false;
        ++i;
    }
    return a[i]==b[i];
}

int main(int argc,char** argv,char** envp) {
    if (!argv || !envp || !argv[0] ||
        !same(envp[0],"CX_TASK=owned") || !same(envp[1],"CX_EMPTY=") || envp[2])
        return 90;
    if (argc==1) {
        const unsigned char marker[1]={'N'};
        if (cx_sys_fs_write(1,marker,1u)!=1) return 91;
        return 0;
    }
    if (argc!=2 || !argv[1] || argv[2]) return 92;
    if (same(argv[1],"literal ; $x")) {
        const unsigned char out[3]={'A',0,'B'};
        const unsigned char err[2]={'C','D'};
        if (cx_sys_fs_write(1,out,3u)!=3 || cx_sys_fs_write(2,err,2u)!=2) return 93;
        return 42;
    }
    if (same(argv[1],"nonzero")) {
        const unsigned char out[1]={'F'};
        if (cx_sys_fs_write(1,out,1u)!=1) return 94;
        return 7;
    }
    if (same(argv[1],"overflow")) {
        const unsigned char out[8]={'O','V','E','R','F','L','O','W'};
        cx_sys_fs_write(1,out,8u);
        return 5;
    }
    if (same(argv[1],"timeout")) {
        for (;;) {}
    }
    return 95;
}
