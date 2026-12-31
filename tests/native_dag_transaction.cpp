// SPDX-License-Identifier: Apache-2.0
#include "../src/native_dag_transaction.hpp"
#include <cassert>
#include <iostream>

namespace {
using namespace cx;
// A tiny controlled ELF metadata shape. This is not a usable executable,
// and is never executed or supplied to a real linker. Public CLI tests
// separately observe actual compiler objects and the real internal linker.
using Bytes=std::vector<unsigned char>;
void put(Bytes& b,std::size_t offset,std::uint64_t v,unsigned count) {
    for(unsigned i=0;i<count;++i)b[offset+i]=static_cast<unsigned char>(v>>(8*i));
}
Bytes sample() {
    Bytes b(88+3*64,0);
    b[0]=0x7f;b[1]='E';b[2]='L';b[3]='F';b[4]=2;b[5]=1;b[6]=1;
    put(b,16,1,2);put(b,18,62,2);put(b,20,1,4);put(b,40,88,8);
    put(b,52,64,2);put(b,58,64,2);put(b,60,3,2);put(b,62,2,2);
    // one content byte and a real section-name string table
    b[64]=1;
    const char names[]="\0.text\0.shstrtab";
    for(std::size_t i=0;i<sizeof(names);++i)b[65+i]=names[i];
    auto text=88+64, strings=88+128;
    put(b,text,1,4);put(b,text+4,1,4);put(b,text+24,64,8);put(b,text+32,1,8);put(b,text+48,1,8);
    put(b,strings,7,4);put(b,strings+4,3,4);put(b,strings+24,65,8);put(b,strings+32,sizeof(names),8);put(b,strings+48,1,8);
    return b;
}
void write_bytes(const Path& file,const Bytes& value) {
    std::ofstream out(file,std::ios::binary);
    out.write(reinterpret_cast<const char*>(value.data()),value.size());
    assert(out.good());
}
template<class F> void refuses(F fn) {
    try {fn();assert(false);}
    catch(const internal::Failure& e){assert(e.code=="dag-artifact");}
}
}
int main(int argc,char** argv) {
    assert(argc==2);
    using namespace cx;
    const Path parent=fs::canonical(argv[1]);
    const auto probe=parent/"probe.bin";
    auto bytes=sample();
    write_bytes(probe,bytes);
    assert(require_native_dag_object(probe)==bytes.size());
    auto bad=bytes;put(bad,18,183,2);write_bytes(probe,bad);refuses([&]{require_native_dag_object(probe);});
    bad=bytes;put(bad,16,2,2);write_bytes(probe,bad);refuses([&]{require_native_dag_object(probe);});
    bad=bytes;put(bad,40,UINT64_MAX,8);write_bytes(probe,bad);refuses([&]{require_native_dag_object(probe);});
    bad=bytes;put(bad,88+64+32,UINT64_MAX,8);write_bytes(probe,bad);refuses([&]{require_native_dag_object(probe);});
    bad=bytes;put(bad,88+64,123,4);write_bytes(probe,bad);refuses([&]{require_native_dag_object(probe);});
    bad=bytes;put(bad,88+64+48,3,8);write_bytes(probe,bad);refuses([&]{require_native_dag_object(probe);});
    bad=bytes;bad.resize(63);write_bytes(probe,bad);refuses([&]{require_native_dag_object(probe);});
    // Cross several read batches and the former small-table cutoff. Keep
    // one real names section. Empty PROGBITS sections have no payload.
    auto many=bytes;
    many.resize(88+0xff00*64);
    for(std::size_t i=3;i<0xff00;++i)put(many,88+64*i+4,1,4);
    put(many,60,0xff00,2);write_bytes(probe,many);
    refuses([&]{require_native_dag_object(probe);});
    many.resize(88+0xfeff*64);
    put(many,60,0xfeff,2);write_bytes(probe,many);
    assert(require_native_dag_object(probe)==many.size());
    put(many,88 + 64 * 0xfefe + 40,0xfeff,4);write_bytes(probe,many);
    refuses([&]{require_native_dag_object(probe);});
    put(many,60,0,2);write_bytes(probe,many);
    refuses([&]{require_native_dag_object(probe);});
    write_bytes(probe,bytes);
    {
        NativeDagTransaction attempt(parent,"failed");
        const auto target=attempt.product("unit.o");
        write_bytes(target,bytes);
        assert(fs::is_regular_file(target));
        refuses([&]{attempt.product("../escape");});
        refuses([&]{attempt.product("unfinished.pending");});
        refuses([&]{attempt.published(target);});
        assert(!fs::exists(parent/"failed"));
    }
    assert(!fs::exists(parent/".pending-failed")&&!fs::exists(parent/"failed"));
    {
        NativeDagTransaction attempt(parent,"committed");
        auto target=attempt.product("unit.o");
        auto second=attempt.product("second.o");
        write_bytes(target,bytes);write_bytes(second,bytes);
        assert(!fs::exists(parent/"committed"));
        attempt.commit();
        assert(attempt.published(target)==parent/"committed"/"unit.o");
        assert(fs::is_regular_file(attempt.published(second)));
        assert(!fs::exists(attempt.directory()));
        refuses([&]{attempt.commit();});
        refuses([&]{attempt.published(parent/"probe.bin");});
    }
    refuses([&]{NativeDagTransaction duplicate(parent,"committed");});
    assert(require_native_dag_object(parent/"committed"/"unit.o")==bytes.size());
    {
        NativeDagTransaction attempt(parent,"missing");
        write_bytes(attempt.product("one.o"),bytes);
        (void)attempt.product("two.o");
        refuses([&]{attempt.commit();});
    }
    assert(!fs::exists(parent/".pending-missing")&&!fs::exists(parent/"missing"));
    {
        NativeDagTransaction attempt(parent,"extra");
        write_bytes(attempt.product("one.o"),bytes);
        write_bytes(attempt.directory()/"extra.bin",bytes);
        refuses([&]{attempt.commit();});
    }
    assert(!fs::exists(parent/".pending-extra")&&!fs::exists(parent/"extra"));
    {
        NativeDagTransaction attempt(parent,"empty");
        refuses([&]{attempt.commit();});
    }
    {
        NativeDagTransaction attempt(parent,"symlink");
        fs::create_symlink(probe,attempt.product("alias.o"));
        refuses([&]{attempt.commit();});
        refuses([&]{require_native_dag_object(attempt.directory()/"alias.o");});
    }
    assert(fs::is_regular_file(probe)&&!fs::exists(parent/"symlink"));
    std::cout<<"Native DAG staged generation and ELF extent checks passed\n";
}
