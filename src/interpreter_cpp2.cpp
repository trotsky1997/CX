// SPDX-License-Identifier: Apache-2.0
#include "interpreter_cpp2.hpp"
#include "diagnostic.hpp"
#include <algorithm>
#include <charconv>
#include <sstream>

namespace cx {
namespace {
bool include_argument(const string &arg) {
    return arg == "-I" || arg == "-isystem" || arg == "-iquote";
}

Strings frontend_arguments(const InterpreterCpp2Request &request,
                           const Cpp2Translation &translation) {
    Strings args;
    for (size_t i = 0; i < request.frontend_arguments.size(); ++i) {
        const auto &arg = request.frontend_arguments[i];
        if (arg == "-fcx-safety=strict")
            continue;
        if (arg.starts_with("-fcx-safety="))
            fail("safety", "Cpp2 interpreter preparation requires Strict safety");
        if (arg == "-std" || arg.starts_with("-std=") || arg == "-fsyntax-only" ||
            arg == "--backend=native" || arg == "interpret" || arg == "plan")
            fail("interpreter", "compiler mode and language standard are controlled by preparation");
        if (arg.empty() || arg == "--" || arg.find('\0') != string::npos)
            fail("interpreter", "invalid Cpp2 frontend argument");
        args.push_back(arg);
        if (include_argument(arg)) {
            if (++i == request.frontend_arguments.size())
                fail("interpreter", "missing include directory");
            const auto &value = request.frontend_arguments[i];
            if (value.empty() || value.find('\0') != string::npos)
                fail("interpreter", "invalid include directory");
            auto dir = path(value);
            args.push_back(u8((dir.is_absolute() ? dir : request.cwd / dir).lexically_normal()));
        } else if (arg.starts_with("-I") && arg.size() > 2) {
            auto dir = path(arg.substr(2));
            args.back() = "-I" + u8((dir.is_absolute() ? dir : request.cwd / dir).lexically_normal());
        }
    }
    // Generated files can include each other and the frontend support header.
    // Source-relative C++ includes must also remain visible to the compiler.
    for (const auto &dir : {translation.generated.parent_path(), translation.include,
                            request.source.parent_path()}) {
        if (!dir.empty())
            args.insert(args.end(), {"-I", u8(dir)});
    }
    return args;
}

void map_diagnostics(Json &messages, const Cpp2Translation &translation, const Path &cwd) {
    if (!messages.is_array())
        return;
    for (auto &message : messages) {
        if (!message.is_object())
            continue;
        Json *location = &message;
        if (message.contains("location") && message.at("location").is_object())
            location = &message["location"];
        const char *file_field = location->contains("file") ? "file" : "source";
        if (!location->contains(file_field) || !location->at(file_field).is_string() ||
            !location->contains("line") || !location->at("line").is_number_integer())
            continue;
        auto file = path(location->at(file_field).get<string>());
        file = (file.is_absolute() ? file : cwd / file).lexically_normal();
        auto mapping = translation.locations.find(file);
        if (mapping == translation.locations.end())
            continue;
        auto line = location->at("line").get<unsigned>();
        auto original = mapping->second.lines.find(line);
        if (original == mapping->second.lines.end())
            continue;
        (*location)["generatedLocation"] = *location;
        (*location)[file_field] = u8(mapping->second.source);
        (*location)["line"] = original->second;
        (*location)["column"] = 1;
        (*location)["locationPrecision"] = "line";
    }
}
} // namespace

Strings interpreter_cpp2_arguments(const InterpreterCpp2Request &request,
                                  const Cpp2Translation &translation) {
    auto args = frontend_arguments(request, translation);
    args.insert(args.begin(), "-std=c++" + std::to_string(request.cpp));
    return args;
}

Strings interpreter_cpp2_check_arguments(const InterpreterCpp2Request &request,
                                        const Cpp2Translation &translation) {
    auto args = interpreter_cpp2_arguments(request, translation);
    args.insert(args.end(), {"--backend=gcc", "-fcx-safety=strict", "-fsyntax-only",
                             u8(translation.generated)});
    return args;
}

InterpreterCpp2Prepared prepare_interpreter_cpp2(const Compiler &compiler,
                                                  const InterpreterCpp2Request &request) {
    if (compiler.family != "cxc" || !compiler.target_root.empty() || compiler.freestanding())
        fail("interpreter", "Cpp2 preparation requires a local hosted CXC compiler");
    if (request.cpp < 20)
        fail("cppfront", "Cpp2 needs C++20 or later");
    if (!request.config.is_object())
        fail("interpreter", "expected package configuration");
    if (request.source.extension() != ".cpp2" && request.source.extension() != ".h2")
        fail("cppfront", "expected a Cpp2 source or header");

    Node node{};
    node.id = u8(request.package.lexically_relative(request.root));
    node.alias = node.id;
    node.dir = request.package;
    node.cfg = request.config;
    node.cfg["cpp"] = request.cpp;
    auto flags = request.frontend_arguments;
    // Translation itself enforces the safety requirement and verifies the SDK.
    // Validate mode ownership before invoking it.
    Cpp2Translation empty;
    (void)interpreter_cpp2_arguments(request, empty);
    flags.push_back("-fcx-safety=strict");
    Cppfront frontend(&compiler);
    auto translation = frontend.translate(request.root, request.scratch, node, request.source,
                                           request.cwd, flags, false);
    InterpreterCpp2Prepared result;
    result.translation = std::move(translation);
    result.generated = result.translation->generated;
    result.frontend_arguments = interpreter_cpp2_arguments(request, *result.translation);
    auto args = interpreter_cpp2_check_arguments(request, *result.translation);
    auto check = run_process(compiler.exe, args, request.cwd);
    result.diagnostic_text = check.err + check.out;
    result.diagnostics = compiler_messages(result.diagnostic_text);
    map_diagnostics(result.diagnostics, *result.translation, request.cwd);
    if (check.status != 0) {
        internal::Failure error("interpreter", "Strict CXC syntax check of translated Cpp2 failed\n" +
                                              trim(result.diagnostic_text));
        error.diagnostics = result.diagnostics;
        throw error;
    }
    return result;
}
} // namespace cx
