// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
inline Path native_test_execution_directory(const Plan& plan,const Node& node) {
    const auto& model=node.cfg.at("native");
    if(!model.contains("directory")) return node.dir;
    const auto name=model.at("directory").get<string>();
    const auto result=name.empty()||name=="." ? plan.root : local(plan.root,name,"native test working directory");
    if(!fs::is_directory(result)) fail("native","missing directory "+name);
    return result;
}
inline Path compiled_run_directory(const Options& opt,const Path& caller) {
    if(opt.command!="run" || !opt.interpreter_overrides.contains("cwd")) return caller;
    if(opt.interpreter_cwd.empty()) fail("execution","run --cwd requires a directory");
    const auto raw=path(opt.interpreter_cwd);
    std::error_code error;
    const auto directory=fs::canonical(raw.is_absolute()?raw:caller/raw,error);
    if(error || !fs::is_directory(directory,error) || error)
        fail("execution","run working directory does not exist or is not a directory");
    return directory;
}
}
