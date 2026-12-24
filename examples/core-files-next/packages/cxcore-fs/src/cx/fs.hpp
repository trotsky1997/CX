#pragma once
// SPDX-License-Identifier: Apache-2.0
// Optional filesystem surface. Basic cx/core.hpp consumers keep a separate
// dependency boundary and do not acquire filesystem operations or native code.
#include "fs/file.hpp"
#include "fs/ref.hpp"
#include "fs/snapshot.hpp"
#include "fs/write.hpp"
#include "fs/atomic.hpp"
#include "fs/operations.hpp"
