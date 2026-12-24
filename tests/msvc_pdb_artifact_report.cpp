// SPDX-License-Identifier: Apache-2.0
// Source-only unit plan: these cases are intended to be wired into the repository's
// existing test runner. This file does not execute planners, tools, or binaries.
#include "../src/msvc_pdb_artifact_report.hpp"

#include <cassert>

namespace cx::msvc::tests {

void msvc_pdb_artifact_report_source_cases() {
    // Case 1: Explicit compile and link planning must expose compiler and program
    // PDBs separately, along with the object and final executable output names.
    // Fixture setup should provide a valid cx-msvc-toolchain/1 descriptor with
    // explicit tools/environment, and a one-package app target with one unit.
    // Expected report fields: artifacts[*].type includes compiler-pdb, object,
    // program-pdb, executable; compilerPdb and programPdb come from their action
    // switches, and toolsetVersion/sdkVersion/runtime/configuration are retained.

    // Case 2: A shared target must report its declared DLL, link PDB, and import
    // library as distinct artifacts; no filename is inferred beyond the explicit
    // action outputs generated from target.output/importLibrary/pdb.

    // Case 3: A static target reports its archive and compile objects and has no
    // program PDB, since static archives are produced by lib.exe rather than link.exe.

    // Case 4: A debug-disabled link action has no program PDB. A compile action
    // only reports a compiler PDB when its generated arguments contain /Fd.

    // Case 5: Malformed package or toolchain data must be rejected through the
    // same MSVC planner validation path; the report must not fabricate outputs.
    (void)&pdb_artifact_report;
}

} // namespace cx::msvc::tests
