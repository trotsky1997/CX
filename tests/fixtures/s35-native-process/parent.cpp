// SPDX-License-Identifier: Apache-2.0
#include <cx/system/process.hpp>

using cx::ByteBuffer;
using namespace cx::system;

static bool put(ByteBuffer& bytes,const char* text) noexcept {
    bytes.clear();
    for(int i=0;text[i];++i)
        if(!bytes.try_append(static_cast<unsigned char>(text[i])))return false;
    return true;
}
static bool byte_at(const ByteBuffer& bytes,int pos,unsigned int expected) noexcept {
    unsigned int actual=256u;
    return bytes.try_read(pos,actual)&&actual==expected;
}
static bool binary_result(const ByteBuffer& bytes) noexcept {
    return bytes.size()==5&&byte_at(bytes,0,65u)&&byte_at(bytes,1,0u)&&
           byte_at(bytes,2,66u)&&byte_at(bytes,3,67u)&&byte_at(bytes,4,68u);
}
static bool complete(const ProcessResult& r,int code,unsigned int count) noexcept {
    return r.status==ProcessStatus::exited&&r.stage==ProcessStage::complete&&
           r.native_error==0&&r.close_error==0&&r.exit_code==code&&
           r.term_signal==0&&r.captured==count;
}
static bool failure(const ProcessResult& r,ProcessStage stage,int error) noexcept {
    return r.status==ProcessStatus::native_failure&&r.stage==stage&&
           r.native_error==error&&r.close_error==0&&r.exit_code==-1&&r.term_signal==0;
}
int main() {
    Environment environment;
    ByteBuffer key,value;
    if(!put(key,"CX_TASK")||!put(value,"owned")||
       environment.set(key,value)!=EnvironmentStatus::ok||
       !put(key,"CX_EMPTY")||!put(value,"")||
       environment.set(key,value)!=EnvironmentStatus::ok)return 1;
    ByteBuffer output;
    ProcessResult result;
    if(run_task(".","child","literal ; $x",environment,output,result)!=ProcessStatus::exited||
       !complete(result,42,5u)||!binary_result(output))return 2;

    // Invalid path or overlong argument cannot execute another process.
    if(run_task(".","../child",nullptr,environment,output,result)!=ProcessStatus::invalid_input||
       result.stage!=ProcessStage::validate||!binary_result(output))return 3;
    char long_argument[65];
    for(int i=0;i<64;++i)long_argument[i]='x';
    long_argument[64]=0;
    if(run_task(".","child",long_argument,environment,output,result)!=ProcessStatus::invalid_input||
       result.stage!=ProcessStage::validate||!binary_result(output))return 4;
    if(run_task("missingdir","child",nullptr,environment,output,result)!=ProcessStatus::native_failure||
       !failure(result,ProcessStage::open_directory,-2)||!binary_result(output))return 5;
    if(run_task(".","missingchild",nullptr,environment,output,result)!=ProcessStatus::native_failure||
       !failure(result,ProcessStage::run,-2)||!binary_result(output))return 6;

    ByteBuffer limited;
    if(!limited.try_set_capacity(4)||!limited.try_append(77u))return 7;
    if(run_task(".","child","overflow",environment,limited,result)!=ProcessStatus::native_failure||
       !failure(result,ProcessStage::run,-75)||limited.size()!=1||!byte_at(limited,0,77u))return 8;

    if(run_task(".","child","timeout",environment,output,result)!=ProcessStatus::native_failure||
       !failure(result,ProcessStage::run,-110)||!binary_result(output))return 9;

    // Recovery through the same public boundary, preserving nonzero exit as
    // an observed exit (not a spawn failure), then optional empty argv.
    if(run_task(".","child","nonzero",environment,output,result)!=ProcessStatus::exited||
       !complete(result,7,1u)||output.size()!=1||!byte_at(output,0,70u))return 10;
    if(run_task(".","child",nullptr,environment,output,result)!=ProcessStatus::exited||
       !complete(result,0,1u)||output.size()!=1||!byte_at(output,0,78u))return 11;
    if(run_task(".","child","literal ; $x",environment,output,result)!=ProcessStatus::exited||
       !complete(result,42,5u)||!binary_result(output))return 12;
    return 42;
}
