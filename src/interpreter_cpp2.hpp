// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cppfront.hpp"

namespace cx {
struct InterpreterCpp2Request {
    Path root, package, source, cwd, scratch;
    Json config;
    int cpp = 23;
    Strings frontend_arguments;
};

struct InterpreterCpp2Prepared {
    std::shared_ptr<Cpp2Translation> translation;
    Path generated;
    Strings frontend_arguments;
    Json diagnostics = Json::array();
    string diagnostic_text;
};

// The caller owns the scratch directory for the lifetime of the result.
// Arguments exclude the source operand and interpreter execution options.
Strings interpreter_cpp2_arguments(const InterpreterCpp2Request &, const Cpp2Translation &);
Strings interpreter_cpp2_check_arguments(const InterpreterCpp2Request &,
                                        const Cpp2Translation &);

// Translates through the built-in frontend and checks the resulting C++ with
// the selected hosted CXC compiler under Strict safety. No program is executed.
InterpreterCpp2Prepared prepare_interpreter_cpp2(const Compiler &,
                                                  const InterpreterCpp2Request &);
} // namespace cx
