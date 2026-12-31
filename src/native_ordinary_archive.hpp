// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_dag_transaction.hpp"

namespace cx {
// The CPU linker builds its symbol index by decoding every ELF member.
// Short ordinal names are independent of generation paths and source basenames.
inline void native_ordinary_archive(const Strings& objects,const Path& output) {
    if(objects.empty() || objects.size()>4096 || output.extension()!=".a")
        fail("dag-archive","invalid Native package archive request");
    std::ofstream out(output,std::ios::binary|std::ios::noreplace);
    if(!out)fail("dag-archive","cannot create exclusive Native package archive");
    try {
        out.write("!<arch>\n",8);
        std::uint64_t total=8;
        std::size_t index=0;
        char buffer[65536];
        for(const auto& file:objects) {
            const auto member=path(file);
            const auto bytes=require_native_dag_object(member);
            total+=60+bytes+(bytes&1);
            if(total>native_dag_object_limit)
                fail("dag-archive","Native package archive exceeds the link input limit");
            auto header="m"+std::to_string(index++)+".o/";
            header.resize(16,' ');
            header+="0           0     0     100644  ";
            header+=std::to_string(bytes);
            header.resize(58,' ');
            header+="`\n";
            out.write(header.data(),60);
            std::ifstream in(member,std::ios::binary);
            for(std::uint64_t left=bytes;left;) {
                const auto count=left<sizeof(buffer)?left:sizeof(buffer);
                if(!in.read(buffer,static_cast<std::streamsize>(count)))
                    fail("dag-archive","short read of Native package object");
                out.write(buffer,static_cast<std::streamsize>(count));
                left-=count;
            }
            if(in.peek()!=std::char_traits<char>::eof() || in.bad())
                fail("dag-archive","Native package object changed while archiving");
            if(bytes&1)out.write("\n",1);
            if(!out)fail("dag-archive","cannot write Native package member");
        }
        out.close();
        if(!out || native_dag_regular_bytes(output)!=total)
            fail("dag-archive","incomplete Native package archive");
    } catch(...) {
        out.close();
        std::error_code ignored;
        fs::remove(output,ignored);
        throw;
    }
}
} // namespace cx
