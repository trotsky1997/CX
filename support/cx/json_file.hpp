// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "json_bytes.hpp"
#include <filesystem>

namespace cx {
// Explicit binary file ownership; caller checks path/containment policy.
// Close succeeds before result publication; exceptions release the FILE.
inline JsonBytesStatus read_json_file_bytes(const std::filesystem::path& path,std::size_t limit,
                                            std::string& output,JsonBytesWork& work) {
    work={};
#ifdef _WIN32
    FILE* file=::_wfopen(path.c_str(),L"rb");
#else
    FILE* file=::fopen(path.c_str(),"rb");
#endif
    if(!file)return JsonBytesStatus::open_error;
    struct Owner { FILE* ptr; ~Owner(){if(ptr)::fclose(ptr);} } owner{file};
    std::string staged;
    auto status=read_json_bytes(file,limit,staged,work);
    const int closed=::fclose(file);owner.ptr=nullptr;
    if(status!=JsonBytesStatus::ok)return status;
    if(closed!=0)return JsonBytesStatus::close_error;
    output.swap(staged);return JsonBytesStatus::ok;
}
}
