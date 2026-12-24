// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cx::debug::pdb {

enum class DbiStatus { ok, invalid, unsupported_version };

struct SectionContribution {
    std::uint16_t section = 0;
    std::int32_t offset = 0;
    std::int32_t size = 0;
    std::uint32_t characteristics = 0;
    std::uint16_t module_index = 0;
    std::uint32_t data_crc = 0;
    std::uint32_t relocation_crc = 0;
};

struct DbiModule {
    std::string module_name;
    std::string object_name;
    SectionContribution contribution;
    std::uint16_t flags = 0;
    std::optional<std::uint16_t> symbol_stream;
    std::uint32_t symbol_bytes = 0;
    std::uint32_t c11_bytes = 0;
    std::uint32_t c13_bytes = 0;
    std::uint16_t source_file_count = 0;
    std::uint32_t source_name_index = 0;
    std::uint32_t pdb_name_index = 0;
};

struct DbiHeader {
    std::uint32_t version = 0;
    std::uint32_t age = 0;
    std::optional<std::uint16_t> global_stream;
    std::optional<std::uint16_t> public_stream;
    std::optional<std::uint16_t> symbol_record_stream;
    std::uint16_t build = 0;
    std::uint16_t pdb_dll_version = 0;
    std::uint16_t pdb_dll_rebuild = 0;
    std::uint16_t flags = 0;
    std::uint16_t machine = 0;
    std::uint32_t module_info_size = 0;
    std::uint32_t section_contribution_size = 0;
    std::uint32_t section_map_size = 0;
    std::uint32_t file_info_size = 0;
    std::uint32_t type_server_size = 0;
    std::uint32_t mfc_type_server_index = 0;
    std::uint32_t optional_debug_size = 0;
    std::uint32_t ec_size = 0;
};

struct DbiResult {
    DbiStatus status = DbiStatus::invalid;
    std::string error;
    std::size_t error_offset = 0;
    std::optional<DbiHeader> header;
    std::vector<DbiModule> modules;
    // Entries retain their on-disk positions; 0xffff denotes an absent stream.
    std::vector<std::optional<std::uint16_t>> debug_streams;
};

// Reads an already supplied DBI stream (PDB stream 3), in little-endian order.
// Names are copied as bytes. Paths and referenced streams are never opened.
// On failure modules and debug_streams are empty. An available header may be
// returned for unsupported versions. CRC fields are reported without checking.
DbiResult read_dbi(const std::uint8_t* bytes, std::size_t size);

inline DbiResult read_dbi(const std::vector<std::uint8_t>& bytes) {
    return read_dbi(bytes.data(), bytes.size());
}

} // namespace cx::debug::pdb
