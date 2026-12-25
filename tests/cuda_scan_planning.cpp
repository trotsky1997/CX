// SPDX-License-Identifier: Apache-2.0
#include "cuda.hpp"
#include <cassert>

using namespace cx;

int main() {
    Options opt;
    assert(!cuda_requested(opt));
    opt.cudnn = true;
    assert(cuda_requested(opt));
    opt.cudnn = false;
    opt.cublas = true;
    assert(cuda_requested(opt));
    opt.cublas = false;
    opt.cuda_arch = {"80"};
    assert(cuda_requested(opt));
    opt.cuda_arch.clear();
    assert(!cuda_requested(opt));

    const Strings args{"-Iproject", "--cuda-gpu-arch=sm_80", "-DLOCAL=1",
                       "--cuda-gpu-arch=sm_90"};
    CudaBackend backend;
    auto nvcc = backend.scans(args);
    auto expected = args;
    expected.push_back("-Xcompiler=-Wdate-time");
    assert(nvcc.size() == 1 && nvcc[0] == expected);
    backend.clang = true;
    const auto passes = backend.scans(args);
    const Strings common{"-Iproject", "-DLOCAL=1", "-Wdate-time", "-Wno-error=date-time"};
    assert(passes.size() == 3);
    auto host = common; host.insert(host.end(), {"--cuda-host-only", "--cuda-gpu-arch=sm_80"});
    auto first = common; first.insert(first.end(), {"--cuda-device-only", "--cuda-gpu-arch=sm_80"});
    auto second = common; second.insert(second.end(), {"--cuda-device-only", "--cuda-gpu-arch=sm_90"});
    assert(passes[0] == host && passes[1] == first && passes[2] == second);
    bool rejected = false;
    try { (void)backend.scans({"-Iproject", "-DLOCAL=1"}); }
    catch (const internal::Failure& e) {
        rejected = e.code == "cuda" && string(e.what()).find("architecture") != string::npos;
    }
    assert(rejected);
}
