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
#include "fs/region.hpp"
#include "fs/glob.hpp"
#include "fs/temporary.hpp"
#include "fs/copy.hpp"
#include "fs/atomic_stream.hpp"
#include "fs/durable.hpp"
#include "fs/tree.hpp"
#include "cx/fs/watch.hpp"
#include "fs/mapped_file.hpp"
#include "fs/mapped_write.hpp"
#include "fs/file_transaction.hpp"
#include "fs/watch_changes.hpp"
