#pragma once
// SPDX-License-Identifier: Apache-2.0
// Common value and synchronous stream declarations shared by header consumers
// and the global fragment of the named Core module.
#include "result.hpp"
#include "bounded.hpp"
#include "text.hpp"
#include "buffer.hpp"
#include "owned_text.hpp"
#ifndef CX_CORE_PRELUDE_OMIT_PATH
#include "path.hpp"
#endif
#include "stream.hpp"
#include "memory_stream.hpp"
#include "transfer.hpp"
#include "read.hpp"
#include "write.hpp"
#include "static_vec.hpp"
#include "ring.hpp"
