// SPDX-License-Identifier: Apache-2.0
// Standard two-TU wrapper defining cx::fs::File cursor operations out of line.
#ifndef _WIN32
// Request POSIX large-file declarations and a 64-bit off_t where the platform
// supports it. Keep these implementation-only feature macros ahead of every
// system header in this translation unit.
#ifndef _LARGEFILE_SOURCE
#define _LARGEFILE_SOURCE 1
#endif
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#endif

#include <cx/fs/file.hpp>
#include <cx/fs/file_position.ipp>
