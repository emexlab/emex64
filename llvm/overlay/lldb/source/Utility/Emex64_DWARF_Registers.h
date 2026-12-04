//===-- Emex64_DWARF_Registers.h --------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLDB_SOURCE_UTILITY_EMEX64_DWARF_REGISTERS_H
#define LLDB_SOURCE_UTILITY_EMEX64_DWARF_REGISTERS_H

#include "lldb/lldb-private.h"

namespace emex64_dwarf {

enum {
    dwarf_pc = 0,
    dwarf_sp = 1,
    dwarf_fp = 2,
    dwarf_cf = 3,
    dwarf_fpc = 4,
    dwarf_r0 = 5,
    dwarf_r1 = 6,
    dwarf_r2 = 7,
    dwarf_r3 = 8,
    dwarf_r4 = 9,
    dwarf_r5 = 10,
    dwarf_r6 = 11,
    dwarf_r7 = 12,
    dwarf_r8 = 13,
    dwarf_r9 = 14,
    dwarf_rr = 15,
    dwarf_er0 = 16,
    dwarf_er1 = 17,
    dwarf_er2 = 18,
    dwarf_er3 = 19,
    dwarf_er4 = 20,
    dwarf_er5 = 21,
    dwarf_er6 = 22,
    dwarf_er7 = 23,
    dwarf_er8 = 24,
    dwarf_er9 = 25,
    dwarf_er10 = 26,
    dwarf_er11 = 27,
    dwarf_er12 = 28,
    dwarf_er13 = 29,
    dwarf_er14 = 30,
    dwarf_er15 = 31,
    dwarf_fr0 = 32,
    dwarf_fr1 = 33,
    dwarf_fr2 = 34,
    dwarf_fr3 = 35,
    dwarf_fr4 = 36,
    dwarf_fr5 = 37,
    dwarf_fr6 = 38,
    dwarf_fr7 = 39,
    dwarf_fr8 = 40,
    dwarf_fr9 = 41,
    dwarf_fr10 = 42,
    dwarf_fr11 = 43,
    dwarf_fr12 = 44,
    dwarf_fr13 = 45,
    dwarf_fr14 = 46,
    dwarf_fr15 = 47,
};

} /* namespace(emex64_dwarf) */

#endif /* LLDB_SOURCE_UTILITY_EMEX64_DWARF_REGISTERS_H */
