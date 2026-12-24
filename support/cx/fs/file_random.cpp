// SPDX-License-Identifier: Apache-2.0
// Standard two-TU wrapper for File::read_at.
#ifndef _WIN32
#ifndef _LARGEFILE_SOURCE
#define _LARGEFILE_SOURCE 1
#endif
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#endif
#include <cx/fs/file.hpp>
#include <cx/fs/file_random.ipp>
