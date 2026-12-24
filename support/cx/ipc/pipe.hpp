// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/app/pipe.hpp>

namespace cx::ipc {
using ::cx::app::Pipe;
using ::cx::app::PipeReader;
using ::cx::app::PipeWriter;
using ::cx::app::PipeOptions;
using ::cx::app::PipeInheritance;
using ::cx::app::PipeError;
using ::cx::app::PipeErrorKind;
using ::cx::app::PipeEndpointState;
using ::cx::app::make_pipe;
} // namespace cx::ipc
