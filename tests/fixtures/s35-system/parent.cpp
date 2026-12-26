#include <cx/system/filesystem.hpp>
#include <cx/system/process.hpp>
#include <cx/system/environment.hpp>

static bool literal(cx::ByteBuffer& b,const char* s) {
    b.clear();
    for(int i=0;s[i];++i)
        if(!b.try_append(static_cast<unsigned>(static_cast<unsigned char>(s[i]))))return false;
    return true;
}
static bool equal(const cx::ByteBuffer& b,const char* s,int n) {
    if(b.size()!=n)return false;
    for(int i=0;i<n;++i) {
        unsigned value=0;
        if(!b.try_read(i,value)||value!=static_cast<unsigned>(static_cast<unsigned char>(s[i])))return false;
    }
    return true;
}
static bool leaf(cx::LeafName& out,const char* name) {
    cx::ByteBuffer data;
    return literal(data,name)&&out.assign(data);
}
static bool filesystem() {
    cx::LeafName target,temp,occupied,missing,invalid;
    if(!leaf(target,"data.bin") || !leaf(temp,"transaction.tmp") ||
       !leaf(occupied,"occupied.tmp") || !leaf(missing,"absent.bin") ||
       leaf(invalid,"../not-a-leaf") || invalid.valid())return false;
    cx::LocalDirectory dir;
    int error=-1;
    if(dir.open_current(error)!=cx::FsStatus::ok || !dir.valid() || error!=0)return false;
    cx::FsWork work{};
    cx::ByteBuffer payload,output;
    for(int round=0;round<16;++round) {
        payload.clear();
        for(int i=0;i<64;++i)if(!payload.try_append(static_cast<unsigned>((round*11+i*7)&255)))return false;
        if(dir.atomic_replace(target,temp,payload,work)!=cx::FsStatus::ok ||
           !work.published || !work.durable || work.bytes_written!=64 || work.write_calls!=1 ||
           work.sync_calls!=2 || work.rename_calls!=1 || work.cleanup_calls!=0 || work.system_error!=0)return false;
        if(dir.read(target,output,work)!=cx::FsStatus::ok || output.size()!=64 ||
           work.bytes_read!=64 || work.read_calls!=2 || work.system_error!=0)return false;
        for(int i=0;i<64;++i) {
            unsigned value=0;
            if(!output.try_read(i,value)||value!=static_cast<unsigned>((round*11+i*7)&255))return false;
        }
    }
    // Existing task file collision cannot replace targets or remove somebody
    // else's temporary file. No write should begin in this refusal.
    cx::ByteBuffer new_payload;
    if(!literal(new_payload,"do-not-publish"))return false;
    if(dir.atomic_replace(target,occupied,new_payload,work)!=cx::FsStatus::already_exists ||
       work.system_error!=17 || work.published || work.bytes_written!=0 || work.cleanup_calls!=0)return false;
    if(dir.read(target,output,work)!=cx::FsStatus::ok || output.size()!=64)return false;
    for(int i=0;i<64;++i) {
        unsigned value=0;
        if(!output.try_read(i,value)||value!=static_cast<unsigned>((15*11+i*7)&255))return false;
    }
    cx::ByteBuffer short_output;
    if(!short_output.try_set_capacity(8) || !literal(short_output,"keep"))return false;
    if(dir.read(target,short_output,work)!=cx::FsStatus::capacity ||
       work.bytes_read!=9 || work.read_calls!=2 || !equal(short_output,"keep",4))return false;
    if(dir.read(missing,short_output,work)!=cx::FsStatus::not_found ||
       !equal(short_output,"keep",4))return false;
    if(dir.read(invalid,short_output,work)!=cx::FsStatus::invalid_path ||
       !equal(short_output,"keep",4))return false;
    if(dir.close(error)!=cx::FsStatus::ok || dir.valid() || error!=0)return false;
    return true;
}

static bool processes() {
    cx::system::Environment env;
    cx::ByteBuffer key,value,out;
    using ES=cx::system::EnvironmentStatus;
    using PS=cx::system::ProcessStatus;
    using ST=cx::system::ProcessStage;
    if(!literal(key,"TRACE_TOKEN") || !literal(value,"fixture=42") ||
       env.set(key,value)!=ES::ok || !literal(key,"TRACE_MODE") || !literal(value,"normal") ||
       env.set(key,value)!=ES::ok || env.count()!=2)return false;
    if(!literal(key,"BAD=KEY") || env.set(key,value)!=ES::invalid_key || env.count()!=2)return false;
    if(!literal(out,"previous"))return false;
    cx::system::ProcessResult result{};
    if(cx::system::run_task(".","task-child","n",env,out,result)!=PS::exited ||
       result.stage!=ST::complete || result.exit_code!=42 || result.term_signal!=0 ||
       result.native_error!=0 || result.close_error!=0 || result.captured!=5 || !equal(out,"N42!\n",5))return false;
    if(!literal(key,"TRACE_MODE") || !literal(value,"error") ||
       env.set(key,value)!=ES::ok || env.count()!=2)return false;
    if(cx::system::run_task(".","task-child","e",env,out,result)!=PS::exited ||
       result.stage!=ST::complete || result.exit_code!=7 || result.term_signal!=0 ||
       result.native_error!=0 || result.close_error!=0 || result.captured!=4 || !equal(out,"E07\n",4))return false;
    // Malformed executable leaf and genuinely absent task executable.
    if(cx::system::run_task(".","../task-child","e",env,out,result)!=PS::invalid_input || result.stage!=ST::validate ||
       !equal(out,"E07\n",4))return false;
    if(cx::system::run_task(".","absent-child","e",env,out,result)!=PS::native_failure || result.native_error!=-2 || result.close_error!=0 ||
       !equal(out,"E07\n",4))return false;
    // A real 5-byte capture exceeds the caller-owned 4-byte output.
    cx::ByteBuffer tiny;
    if(!tiny.try_set_capacity(4) || !literal(tiny,"keep") || !literal(value,"normal") ||
       env.set(key,value)!=ES::ok)return false;
    if(cx::system::run_task(".","task-child","n",env,tiny,result)!=PS::native_failure ||
       result.native_error!=-75 || result.close_error!=0 || !equal(tiny,"keep",4))return false;
    return true;
}

int main() {
    if(!filesystem())return 1;
    if(!processes())return 2;
    return 42;
}
